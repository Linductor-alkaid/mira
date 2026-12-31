#include "../support/memory_session_scope.hpp"

#include "memory_agent_support.hpp"

#include <mira/context_retrieval.hpp>

#include <algorithm>

namespace mira {
using memory_agent_support::error;
namespace {} // namespace
SessionId memory_agent_support::control_partition() {
    return SessionId{*Id128::parse("c82afd01e69b47f4ac18a737d1c65036")};
}
namespace {
bool owns_scope(const MemoryWorkBinding &binding, const MemoryScope &scope) {
    return std::find(binding.scopes.begin(), binding.scopes.end(), scope) != binding.scopes.end();
}
} // namespace

std::string memory_agent_support::scope_key(const MemoryScope &scope) {
    return memory_erasure_scope_digest(scope).to_string();
}

Sha256Digest memory_erasure_scope_digest(const MemoryScope &scope) {
    return canonical_json_digest(JsonValue::Object{{"kind", memory_scope_kind_name(scope.kind)},
                                                   {"subject", scope.subject_id},
                                                   {"tenant", scope.tenant_id.value_or("")}});
}

MemoryScope memory_user_scope(const PrincipalContext &principal) {
    return {MemoryScopeKind::User,
            digest_string("mira.memory.user.v1/" + principal.tenant_id.to_string() + "/" +
                          principal.user_id.to_string())
                .to_string(),
            principal.tenant_id.to_string()};
}
MemoryScope memory_session_scope(const PrincipalContext &principal, SessionId session) {
    return memory_scope_detail::session_scope(principal.tenant_id, session);
}
MemoryScope memory_application_scope(const PrincipalContext &principal,
                                     std::string_view application_id) {
    return {MemoryScopeKind::Application,
            canonical_json_digest(JsonValue::Object{{"domain", "mira.memory.application.v1"},
                                                    {"tenant", principal.tenant_id.to_string()},
                                                    {"application", std::string(application_id)}})
                .to_string(),
            principal.tenant_id.to_string()};
}

Result<void> MemoryAgentService::State::validate() const {
    if (!memory || !events || runtime.is_nil() || config.max_works == 0 || config.max_works > 256 ||
        config.max_jobs == 0 || config.max_jobs > 256 || config.max_records == 0 ||
        config.max_records > 64 || config.max_events == 0 || config.max_events > 1024 ||
        config.max_history_items == 0 || config.max_history_items > 254 ||
        config.max_source_bytes == 0 || config.max_source_bytes > EventSliceQuery::max_byte_limit ||
        config.max_result_bytes == 0 || config.max_result_bytes > 64 * 1024 ||
        config.timeout.count() <= 0 || config.timeout > std::chrono::minutes(10) ||
        config.cache_ttl.count() <= 0 || config.cache_ttl > std::chrono::minutes(10) ||
        config.max_projection_artifacts == 0 || config.max_projection_artifacts > 4096 ||
        static_cast<bool>(config.plan_selection) != static_cast<bool>(config.selection_exists) ||
        (config.plan_selection && !config.artifacts) || !config.consolidation.validate())
        return error(ErrorCode::InvalidArgument, "invalid memory agent configuration");
    std::set<MemoryKind> kinds;
    std::size_t remaining_records = config.max_records;
    std::size_t remaining_bytes = config.max_result_bytes;
    for (const auto &group : config.recall_groups) {
        if (group.kinds.empty() || group.max_records == 0 ||
            group.max_records > remaining_records || group.max_bytes < 64 ||
            group.max_bytes > remaining_bytes)
            return error(ErrorCode::InvalidArgument, "invalid memory recall group limits");
        for (const auto kind : group.kinds) {
            if (memory_kind_policy(kind).kind != kind || !kinds.insert(kind).second)
                return error(ErrorCode::InvalidArgument, "invalid or repeated recall group kind");
        }
        remaining_records -= group.max_records;
        remaining_bytes -= group.max_bytes;
    }
    return {};
}

MemoryAgentService::MemoryAgentService(kairo::Executor &executor, std::shared_ptr<IMemory> memory,
                                       std::shared_ptr<IEventStore> events, RuntimeId runtime,
                                       MemoryAgentProcessor processor, MemoryAgentConfig config)
    : state_(std::make_shared<State>(executor, std::move(memory), std::move(events), runtime,
                                     std::move(processor), std::move(config))) {}
MemoryAgentService::~MemoryAgentService() { (void)close(); }

Result<void> MemoryAgentService::initialize() {
    auto &s = *state_;
    if (auto valid = s.validate(); !valid)
        return valid;
    const std::lock_guard serialize(s.commit_mutex);
    const std::lock_guard lock(s.mutex);
    if (s.closing)
        return error(ErrorCode::InvalidState, "memory agent is closing");
    if (s.initialized)
        return {};
    s.blocked_scopes.clear();
    s.record_forgets.clear();
    s.record_forget_holds.clear();
    s.scope_forgets.clear();
    s.projections.clear();
    s.selections.clear();
    s.selection_cleanup.clear();
    EventQuery query{memory_agent_support::control_partition(), std::nullopt, 256};
    std::set<std::string> conversation_erasure;
    do {
        auto page = s.events->read(query);
        if (!page)
            return page.error();
        for (const auto &event : page.value().events) {
            query.after_sequence = event.session_sequence;
            if (auto restored = s.restore_selection(event); !restored)
                return restored;
            auto forgotten = s.restore_record_forget(event);
            if (!forgotten)
                return forgotten.error();
            if (forgotten.value())
                continue;
            auto forgotten_scope = s.restore_scope_forget(event);
            if (!forgotten_scope)
                return forgotten_scope.error();
            if (forgotten_scope.value())
                continue;
            if (event.payload.type == "mira.memory-agent.projection-stored.v1") {
                auto payload = parse_json(event.payload.data);
                if (!payload)
                    return error(ErrorCode::DataLoss,
                                 "memory projection registration is malformed");
                if (auto restored = s.restore_projection(payload.value()); !restored)
                    return restored;
                continue;
            }
            if (event.payload.type != "mira.memory-agent.scope-erased.v1")
                continue;
            auto payload = parse_json(event.payload.data);
            const auto *key = payload ? payload.value().find("scope_digest") : nullptr;
            if (!key || !key->is_string() || !digest_from_hex(*key->as_string()))
                return error(ErrorCode::DataLoss, "memory erasure barrier is malformed");
            if (s.config.conversation_index) {
                const auto *kind = payload.value().find("scope_kind");
                if (kind && (!kind->is_string() || !memory_scope_kind_from(*kind->as_string())))
                    return error(ErrorCode::DataLoss, "memory erasure scope kind is malformed");
                if (!kind || *kind->as_string() == "session")
                    conversation_erasure.insert(*key->as_string());
            }
            s.blocked_scopes.insert(*key->as_string());
            if (auto erased = s.erase_projections(*key->as_string()); !erased)
                return erased;
            if (s.blocked_scopes.size() > s.config.max_works * 16)
                return error(ErrorCode::ResourceExhausted,
                             "memory erasure barrier capacity exceeded");
        }
        if (!page.value().has_more)
            break;
        if (page.value().events.empty())
            return error(ErrorCode::DataLoss, "memory erasure barrier scan made no progress");
    } while (true);
    if (s.config.conversation_index) {
        for (const auto &[id, entry] : s.scope_forgets) {
            (void)id;
            if (entry.session)
                conversation_erasure.insert(entry.scope);
        }
    }
    for (const auto &scope : conversation_erasure)
        if (auto erased = s.config.conversation_index->erase_scope(*digest_from_hex(scope));
            !erased)
            return erased;
    for (const auto &scope : s.blocked_scopes) {
        if (auto erased = s.erase_projections(scope); !erased)
            return erased;
    }
    if (auto resumed = s.resume_selections(); !resumed)
        return resumed;
    s.initialized = true;
    return {};
}

// DEC-111: the producer is frozen before initialize() so recall jobs never
// observe a mid-flight producer swap. Null refs are refused; un-setting is
// not a supported transition (reconfigure by restarting the service).
Result<void> MemoryAgentService::set_recall_embedder(std::shared_ptr<IEmbeddingProvider> embedder) {
    auto &s = *state_;
    if (embedder == nullptr) {
        return error(ErrorCode::InvalidArgument, "recall embedder must not be null");
    }
    if (embedder->embedder_id().is_nil()) {
        return error(ErrorCode::InvalidArgument, "recall embedder must carry an identity");
    }
    const std::lock_guard lock(s.mutex);
    if (s.initialized || s.closing) {
        return error(ErrorCode::InvalidState,
                     "recall embedder must be configured before initialize()");
    }
    s.recall_embedder = std::move(embedder);
    return {};
}

Result<void> MemoryAgentService::bind(MemoryWorkBinding binding) {
    return bind_work(std::move(binding), {});
}

bool MemoryAgentService::can_recover_settled_record(const IEventStore &source) const noexcept {
    return state_->config.durable_record_pages && state_->events.get() == &source;
}

Result<void> MemoryAgentService::bind_work(MemoryWorkBinding binding,
                                           std::optional<SessionSequence> record_through) {
    auto &s = *state_;
    if (auto valid = s.validate_binding(binding); !valid)
        return valid;
    const std::lock_guard serialize(s.commit_mutex);
    const std::lock_guard lock(s.mutex);
    if (!s.initialized || s.closing)
        return error(ErrorCode::InvalidState, "memory agent is not accepting bindings");
    for (const auto &scope : binding.scopes)
        if (s.blocked_scopes.contains(memory_agent_support::scope_key(scope)))
            return error(ErrorCode::PermissionDenied, "erased memory scope cannot be rebound");
    if (s.find_work(binding.work.task_id) != nullptr)
        return error(ErrorCode::AlreadyExists, "memory business task is already bound");
    if (s.works.contains(binding.work_id))
        return error(ErrorCode::AlreadyExists, "memory work id is already bound");
    if (s.works.size() >= s.config.max_works)
        return error(ErrorCode::ResourceExhausted, "memory work capacity exceeded");
    State::Work work;
    work.binding = std::move(binding);
    work.active = !record_through;
    work.record_through = record_through;
    s.works.emplace(work.binding.work_id, std::move(work));
    return {};
}

void MemoryAgentService::State::invalidate(Work &work, const Job *except) {
    ++work.revision;
    work.candidates.clear();
    work.memory_candidates.clear();
    work.prefix.clear();
    work.compacted.clear();
    work.captured.clear();
    for (const auto &[id, job] : jobs) {
        (void)id;
        if (job.get() != except && !job->done && job->request.work_id == work.binding.work_id)
            job->cancelled.store(true);
    }
}

Result<void> MemoryAgentService::revise(TaskId task, std::uint64_t epoch,
                                        std::uint64_t environment_epoch) {
    auto &s = *state_;
    const std::lock_guard serialize(s.commit_mutex);
    const std::lock_guard lock(s.mutex);
    auto *found = s.find_work(task);
    if (s.closing || found == nullptr || !found->active || found->revoked ||
        epoch < found->binding.work.task_epoch)
        return error(ErrorCode::InvalidState, "memory work cannot be revised");
    s.invalidate(*found);
    found->binding.work.task_epoch = epoch;
    found->binding.environment_epoch = environment_epoch;
    return {};
}

Result<void> MemoryAgentService::retire(TaskId task,
                                      std::optional<SessionSequence> record_through) {
    return retire_at(task, record_through);
}

Result<void> MemoryAgentService::retire_at(TaskId task,
                                           std::optional<SessionSequence> record_through) {
    auto &s = *state_;
    const std::lock_guard serialize(s.commit_mutex);
    const std::lock_guard lock(s.mutex);
    auto *found = s.find_work(task);
    if (found == nullptr)
        return error(ErrorCode::NotFound, "memory work is not bound");
    s.invalidate(*found);
    found->active = false;
    if (record_through)
        found->record_through = record_through;
    return {};
}
Result<void> MemoryAgentService::revoke(TaskId task) {
    auto &s = *state_;
    const std::lock_guard serialize(s.commit_mutex);
    const std::lock_guard lock(s.mutex);
    auto *found = s.find_work(task);
    if (found == nullptr)
        return error(ErrorCode::NotFound, "memory work is not bound");
    s.invalidate(*found);
    found->active = false;
    found->revoked = true;
    return {};
}

Result<MemoryWorkId> MemoryAgentService::work_id_for(TaskId task) const {
    return state_->work_id_for(task);
}

Result<MemoryWorkId> MemoryAgentService::State::work_id_for(TaskId task) const {
    const std::lock_guard lock(mutex);
    const auto *found = find_work(task);
    if (found == nullptr)
        return error(ErrorCode::NotFound, "memory work is not bound");
    return found->binding.work_id;
}

Result<void> MemoryAgentService::release_work(TaskId task) {
    auto &s = *state_;
    const std::lock_guard serialize(s.commit_mutex);
    const std::lock_guard lock(s.mutex);
    const auto *found = s.find_work(task);
    if (found == nullptr)
        return error(ErrorCode::NotFound, "memory work is not bound");
    const auto work_id = found->binding.work_id;
    if (found->active || std::any_of(s.jobs.begin(), s.jobs.end(), [&](const auto &entry) {
            return entry.second->request.work_id == work_id && !entry.second->done;
        }))
        return error(ErrorCode::InvalidState, "memory work has not retired and drained");
    s.works.erase(work_id);
    return {};
}

Result<void> MemoryAgentService::invalidate_scope(const MemoryScope &scope) {
    auto &s = *state_;
    const std::lock_guard serialize(s.commit_mutex);
    const auto key = memory_agent_support::scope_key(scope);
    if (s.scope_forget_owns(key))
        return make_memory_error(MemoryDomainCode::ErasurePending,
                                 "scope is owned by a durable forget operation");
    if (s.record_forget_holds.contains(key))
        return make_memory_error(MemoryDomainCode::ErasurePending,
                                 "scope has a pending record forget");
    const std::lock_guard lock(s.mutex);
    for (auto &[id, work] : s.works) {
        (void)id;
        if (owns_scope(work.binding, scope))
            s.invalidate(work);
    }
    return {};
}

Result<ErasureResult> MemoryAgentService::erase_scope(const MemoryScope &scope) {
    auto &s = *state_;
    const std::lock_guard serialize(s.commit_mutex);
    {
        const std::lock_guard lock(s.mutex);
        if (!s.initialized || s.closing)
            return error(ErrorCode::InvalidState, "memory agent is not initialized");
        if (std::none_of(s.works.begin(), s.works.end(), [&](const auto &entry) {
                return owns_scope(entry.second.binding, scope);
            }))
            return error(ErrorCode::PermissionDenied, "erasure scope has no host binding");
        const auto key = memory_agent_support::scope_key(scope);
        if (s.record_forget_holds.contains(key))
            return make_memory_error(MemoryDomainCode::ErasurePending,
                                     "scope has a pending record forget");
        if (s.scope_forget_owns(key))
            return make_memory_error(MemoryDomainCode::ErasurePending,
                                     "scope is owned by a durable forget operation");
    }
    if (auto blocked = s.block_scope(scope); !blocked)
        return blocked.error();
    AppendRequest barrier;
    barrier.event_id = EventId::generate();
    barrier.runtime_id = s.runtime;
    barrier.session_id = memory_agent_support::control_partition();
    barrier.payload = {
        "mira.memory-agent.scope-erased.v1",
        to_json_string(JsonValue::Object{{"scope_digest", memory_agent_support::scope_key(scope)},
                                         {"scope_kind", memory_scope_kind_name(scope.kind)}}),
        EventClass::Critical};
    barrier.required = Durability::ProcessCrash;
    auto stored = s.events->append(barrier);
    if (!stored || stored.value().achieved < Durability::ProcessCrash)
        return error(ErrorCode::DataLoss, "memory erasure barrier was not durably stored");
    Result<void> conversation_erasure;
    if (scope.kind == MemoryScopeKind::Session && s.config.conversation_index)
        conversation_erasure =
            s.config.conversation_index->erase_scope(memory_erasure_scope_digest(scope));
    if (auto erased = s.erase_projections(memory_agent_support::scope_key(scope)); !erased)
        return erased.error();
    ErasureRequest request;
    request.scope = scope;
    request.reason = "memory-agent-host-erasure";
    auto erased = s.memory->erase(request);
    if (!erased)
        return erased.error();
    if (!conversation_erasure)
        return conversation_erasure.error();
    return erased;
}

Result<void> MemoryAgentService::State::block_scope(const MemoryScope &scope) {
    const std::lock_guard lock(mutex);
    const auto key = memory_agent_support::scope_key(scope);
    if (!blocked_scopes.contains(key) && blocked_scopes.size() >= config.max_works * 16)
        return error(ErrorCode::ResourceExhausted, "memory erasure barrier capacity exceeded");
    blocked_scopes.insert(key);
    cancel_scores(scope);
    for (auto &[id, work] : works) {
        (void)id;
        if (owns_scope(work.binding, scope)) {
            invalidate(work);
            work.revoked = true;
        }
    }
    return {};
}

MemoryAgentService::State::Work *MemoryAgentService::State::find_work(MemoryWorkId id) noexcept {
    const auto found = works.find(id);
    return found == works.end() ? nullptr : &found->second;
}

MemoryAgentService::State::Work *MemoryAgentService::State::find_work(TaskId task) noexcept {
    for (auto &[id, work] : works) {
        (void)id;
        if (work.binding.work.task_id == task)
            return &work;
    }
    return nullptr;
}

const MemoryAgentService::State::Work *MemoryAgentService::State::find_work(
    MemoryWorkId id) const noexcept {
    const auto found = works.find(id);
    return found == works.end() ? nullptr : &found->second;
}

const MemoryAgentService::State::Work *MemoryAgentService::State::find_work(TaskId task) const noexcept {
    for (const auto &[id, work] : works) {
        (void)id;
        if (work.binding.work.task_id == task)
            return &work;
    }
    return nullptr;
}

bool MemoryAgentService::State::current(const Job &job) const {
    const auto *found = find_work(job.request.work_id);
    return !closing && found != nullptr && !found->revoked && !found->input_pending &&
           found->revision == job.revision && !record_forget_held(found->binding) &&
           (job.request.mode == MemoryAgentMode::Record ||
            (found->active && memory_agent_support::request_current(found->binding)));
}

Result<MemoryAgentHandle> MemoryAgentService::submit(MemoryAgentRequest request,
                                                     OperationContext context) {
    return state_->submit(std::move(request), std::move(context));
}
Result<std::optional<MemoryAgentResult>> MemoryAgentService::result(OperationId id) const {
    return state_->result(id);
}
Result<std::optional<MemoryAgentResult>> MemoryAgentService::State::result(OperationId id) const {
    std::shared_ptr<Job> job;
    {
        const std::lock_guard lock(mutex);
        const auto found = jobs.find(id);
        if (found == jobs.end())
            return error(ErrorCode::NotFound, "memory job is not owned by this service");
        job = found->second;
        if (!current(*job))
            return error(ErrorCode::InvalidState, "memory job result is stale");
    }
    if (job->future.wait_for(std::chrono::milliseconds{0}) != std::future_status::ready)
        return std::optional<MemoryAgentResult>{};
    const auto &value = job->future.get();
    if (!value)
        return value.error();
    return std::optional<MemoryAgentResult>{value.value()};
}
Result<void> MemoryAgentService::cancel(OperationId id) {
    const std::lock_guard lock(state_->mutex);
    const auto found = state_->jobs.find(id);
    if (found == state_->jobs.end())
        return error(ErrorCode::NotFound, "memory job is not owned by this service");
    found->second->cancelled.store(true);
    return {};
}

Result<std::size_t> MemoryAgentService::retry_pending_records(OperationContext context) {
    struct Pending final {
        TaskId task;
        MemoryWorkId work_id;
        MemoryScope scope;
        SessionSequence through;
        AgentLoopSpec owner;
    };

    std::vector<Pending> pending;
    {
        auto &s = *state_;
        const std::lock_guard serialize(s.commit_mutex);
        const std::lock_guard lock(s.mutex);
        if (s.closing)
            return error(ErrorCode::InvalidState, "memory agent is closing");
        for (auto &[work_id, work] : s.works) {
            if (work.active || work.revoked || !work.record_through || work.binding.scopes.empty())
                continue;
            if (work.record_retrying)
                continue;
            const bool busy = std::any_of(s.jobs.begin(), s.jobs.end(),
                                          [&](const auto &entry) {
                                              return !entry.second->done &&
                                                     entry.second->request.work_id == work_id;
                                          });
            if (busy)
                continue;
            work.record_retrying = true;
            pending.push_back(Pending{work.binding.work.task_id, work_id,
                                      work.binding.scopes.front(), *work.record_through,
                                      work.binding.work});
        }
    }

    std::size_t completed = 0;
    std::optional<Error> first_failure;
    for (const auto &entry : pending) {
        if (context.cancelled_or_expired(Timestamp::now())) {
            Error cancelled = context.cancelled()
                                  ? error(ErrorCode::Cancelled, "memory record retry cancelled")
                                  : error(ErrorCode::DeadlineExceeded,
                                          "memory record retry deadline exceeded");
            cancelled.retryable = true;
            first_failure = std::move(cancelled);
            break;
        }
        auto record_context = context;
        record_context.session = entry.owner.session_id;
        record_context.task = entry.owner.task_id;
        record_context.task_epoch = entry.owner.task_epoch;
        auto recorded = record_closed_prefix(entry.work_id, entry.scope, entry.through,
                                             std::move(record_context), {});
        if (recorded) {
            auto released = release_work(entry.task);
            if (released)
                ++completed;
            else if (!first_failure)
                first_failure = released.error();
        } else if (!first_failure) {
            first_failure = recorded.error();
        }
    }

    // Clear the in-memory overlap guard for every selected item, including
    // items not reached after cancellation/deadline. The guard is not durable
    // state: a failed or interrupted pass must remain eligible for a later
    // maintenance pass.
    {
        auto &s = *state_;
        const std::lock_guard lock(s.mutex);
        for (const auto &entry : pending) {
            if (auto *work = s.find_work(entry.task); work != nullptr &&
                work->binding.work_id == entry.work_id)
                work->record_retrying = false;
        }
    }
    if (first_failure)
        return *first_failure;
    return completed;
}

Result<std::size_t> MemoryAgentService::reap() { return state_->reap(false); }

Result<std::size_t> MemoryAgentService::State::reap(bool scores_only) {
    auto &s = *this;
    const std::lock_guard serialize(s.close_mutex);
    std::vector<std::shared_ptr<State::Job>> done;
    {
        const std::lock_guard lock(s.mutex);
        for (const auto &[id, job] : s.jobs) {
            (void)id;
            if (job->worker_id == std::this_thread::get_id())
                return error(ErrorCode::InvalidState, "memory reap requires an external owner");
            if (job->done && (!scores_only || job->score_job))
                done.push_back(job);
        }
    }
    for (const auto &job : done) {
        if (job->worker && job->worker->started())
            job->worker->stop();
        (void)job->future.get();
        const std::lock_guard lock(s.mutex);
        s.jobs.erase(job->id);
    }
    return done.size();
}

Result<void> MemoryAgentService::close(std::chrono::milliseconds timeout) {
    auto &s = *state_;
    {
        const std::lock_guard lock(s.mutex);
        for (const auto &[id, job] : s.jobs) {
            (void)id;
            if (job->worker_id == std::this_thread::get_id())
                return error(ErrorCode::InvalidState, "memory close requires an external owner");
        }
        s.closing = true;
        for (const auto &[id, job] : s.jobs) {
            (void)id;
            job->cancelled.store(true);
        }
    }
    {
        std::unique_lock lock(s.mutex);
        if (!s.cv.wait_for(lock, std::max(timeout, std::chrono::milliseconds{0}), [&] {
                return std::all_of(s.jobs.begin(), s.jobs.end(),
                                   [](const auto &entry) { return entry.second->done; });
            })) {
            auto pending = error(ErrorCode::DeadlineExceeded, "memory close awaits cooperative cleanup");
            pending.retryable = true;
            return pending;
        }
    }
    auto reaped = reap();
    if (!reaped)
        return reaped.error();
    const std::lock_guard lock(s.mutex);
    s.works.clear();
    if (s.audit_error) {
        auto failure = *s.audit_error;
        failure.retryable = false; // Jobs are drained; another close cannot redo the audit.
        return failure;
    }
    return {};
}
} // namespace mira

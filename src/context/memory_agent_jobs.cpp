#include "context_support.hpp"
#include "memory_agent_enrichment.hpp"
#include "memory_agent_recall.hpp"
#include "memory_agent_support.hpp"
#include "memory_agent_task.hpp"

#include <mira/commitment_service.hpp>
#include <mira/context_retrieval.hpp>
#include <mira/social_profile.hpp>

#include <algorithm>
#include <iterator>
#include <set>
#include <span>
#include <string_view>

namespace mira {
using memory_agent_support::error;
using memory_agent_support::history_json;
constexpr const char *kMemoryAuditPrefix = "mira.memory-agent.";
namespace {
using memory_agent_detail::group_uses_embedding;
using memory_agent_detail::in_group;
using memory_agent_detail::in_scopes;
using memory_agent_detail::kPreferenceAdvisory;
using memory_agent_detail::kRecallHeaderMaxBytes;
using memory_agent_detail::kRecallSeparator;
using memory_agent_detail::memory_block;
using memory_agent_detail::recall_line;
using memory_agent_detail::RecallBlock;

std::optional<MemoryCandidate> social_candidate(const MemoryAgentMemory &choice,
                                                const MemoryAgentInput &input,
                                                const MemoryScope &owner, const Timestamp &now,
                                                std::span<const MemoryRecord> prior_edges) {
    using Source = SocialAttributeSource;
    const auto &social = *choice.social;
    const auto &primary = input.events[choice.note.citations.front()];
    const auto first = input.speech.find(primary.event_id);
    if (first == input.speech.end() || social.source == Source::UserConfirmed)
        return {};
    const auto &reporter = first->second.speaker;
    const auto &message = first->second.message;
    const auto at = memory_agent_detail::speech_time(message, primary);
    if (owner.kind != MemoryScopeKind::Agent || owner.subject_id != "mira" ||
        owner.tenant_id != reporter.environment.tenant.to_string())
        return {};
    std::optional<SocialObjectKey> about, to;
    std::vector<EventId> evidence;
    for (auto index : choice.note.citations) {
        const auto event = input.events[index].event_id;
        if (std::ranges::find(evidence, event) != evidence.end())
            continue;
        evidence.push_back(event);
        auto speech = input.speech.find(event);
        if (speech == input.speech.end())
            continue;
        const auto &key = speech->second.speaker;
        if (key.environment != reporter.environment)
            return {};
        if (key.object.to_string() == social.about)
            about = key;
        if (key.object.to_string() == social.to)
            to = key;
    }
    const bool relationship = choice.kind == MemoryKind::SocialRelationship;
    std::optional<MemoryId> prior_edge;
    if (relationship && (!about || !to)) {
        // Only the same direction and predicate may reuse a prior peer. The
        // caller cannot turn an unrelated remembered identity into a witness.
        for (const auto &edge : prior_edges) {
            const auto pair = social_relationship_endpoints(edge.scope);
            if (!pair || (pair->from != reporter && pair->to != reporter) ||
                pair->from.object.to_string() != social.about ||
                pair->to.object.to_string() != social.to || !edge.social_relationship ||
                edge.social_relationship->predicate != social.field ||
                edge.validity.valid_from > at)
                continue;
            about = pair->from;
            to = pair->to;
            prior_edge = edge.id;
            break;
        }
    }
    if (!about || (relationship ? !to : !social.to.empty()))
        return {};
    if (social.source == Source::SelfReported) {
        const auto *text = message.find("content");
        if (*about != reporter || !text || !text->is_string() ||
            text->as_string()->find(choice.note.text) == std::string::npos)
            return {};
    } else if (social.source == Source::Reported && *about == reporter) {
        return {};
    }
    using Duration = std::chrono::system_clock::duration;
    const ValidityInterval validity{std::chrono::time_point_cast<Duration>(at), {}};
    const auto recorded = std::chrono::time_point_cast<Duration>(now.wall);
    auto built =
        relationship
            ? make_social_relationship({*about, *to}, {social.field, social.source},
                                       choice.note.text, primary.event_id, validity, recorded)
            : make_social_attribute(*about, {social.field, social.source}, choice.note.text,
                                    primary.event_id, validity, recorded);
    if (!built)
        return {};
    MemoryCandidate candidate;
    candidate.proposed = std::move(built).value();
    auto &record = candidate.proposed;
    record.provenance = std::move(evidence);
    record.importance_assessment = choice.importance;
    record.importance = choice.importance.aggregate();
    if (prior_edge)
        record.labels.push_back("prior-edge:" + prior_edge->to_string());
    if (social.source == Source::Reported)
        record.labels.emplace_back(std::string(kSocialReporterLabelPrefix) +
                                   reporter.object.to_string());
    if (!record.validate())
        return {};
    candidate.evidence = record.provenance;
    return candidate;
}

class ProposedMemories final : public IConsolidationModel {
  public:
    std::vector<MemoryCandidate> candidates;
    std::vector<MemoryCandidate> propose(std::span<const EventEnvelope>,
                                         const MemoryScope &) override {
        return candidates;
    }
};
} // namespace

ContextItemId goal_context_id(const CommitmentSnapshot &goal) {
    return ContextItemId{context_asset_id_from_seed("mira.memory.goal|" + goal.id).value};
}

std::vector<ContextItem> recall_goal_context(std::span<const CommitmentSnapshot> goals,
                                             std::string_view query,
                                             const std::set<ContextItemId> &retained) {
    const auto tokens = context_support::tokenize(query);
    const std::set<std::string> terms(tokens.begin(), tokens.end());
    const auto now = Timestamp::now().wall;
    std::vector<ContextItem> items;
    for (const auto &goal : goals) {
        if (goal.state == CommitmentLifecycleState::Erased ||
            (goal.state == CommitmentLifecycleState::Pending && goal.expires_at &&
             *goal.expires_at <= now))
            continue;
        const auto id = goal_context_id(goal);
        if (!retained.contains(id) && query.find(goal.id) == std::string_view::npos &&
            !std::ranges::any_of(context_support::tokenize(goal.title),
                                 [&](const auto &word) { return terms.contains(word); }))
            continue;
        // Review and due messages can already carry this exact snapshot. A
        // newer revision or a different occurrence must still be visible.
        const auto snapshot = to_json_string(commitment_json(goal));
        if (query.find(snapshot) != std::string_view::npos)
            continue;
        ContextItem item;
        item.id = id;
        item.kind = ContextItemKind::RetrievedMemory;
        item.authority = ContextAuthority::RetrievedMemory;
        item.content.emplace_back(
            TextPart{"[recalled goal snapshot] " + snapshot, Sensitivity::Sensitive});
        items.push_back(std::move(item));
    }
    return items;
}

Result<std::optional<MemoryRecord>> MemoryAgentService::current_self(const MemoryScope &scope) const {
    auto current = state_->memory->get(self_memory_id(scope), scope);
    if (!current)
        return current.error();
    if (!current.value() || current.value()->status != MemoryStatus::Active)
        return std::optional<MemoryRecord>{};
    if (!is_self_memory(*current.value()))
        return error(ErrorCode::DataLoss, "invalid self memory");
    return current;
}

Result<MemoryRecord> MemoryAgentService::revise_self(const MemoryScope &scope, std::string description,
                                                     std::uint64_t revision, EventId decision) {
    MemoryMutation change;
    change.id = MutationId{decision.value};
    change.scope = scope;
    change.evidence = {decision};
    auto &record = change.proposed;
    record.id = self_memory_id(scope);
    record.scope = scope;
    record.kind = MemoryKind::Preference;
    record.statement = std::move(description);
    record.provenance = change.evidence;
    record.verification = MemoryVerification::Observed;
    record.sensitivity = Sensitivity::Sensitive;
    record.recorded_at = record.validity.valid_from = Timestamp::now().wall;
    if (revision) {
        change.type = MemoryMutationType::Update;
        change.target = record.id;
        change.expected_version = revision;
    }
    auto saved = state_->memory->apply(change);
    if (!saved)
        return saved.error();
    record.version = saved.value().new_version;
    return std::move(record);
}

Result<void> MemoryAgentService::State::emit(const Job &job, const char *type,
                                             const MemoryAgentResult *result, const Error *failure) {
    JsonValue::Object detail{{"operation", job.id.to_string()},
                             {"revision", std::to_string(job.revision)},
                             {"mode", static_cast<std::int64_t>(job.request.mode)},
                             {"source_digest", prompt_digest(job.request.history).to_string()}};
    if (result) {
        detail.emplace_back("candidates", static_cast<std::int64_t>(result->candidates.size()));
        detail.emplace_back("mutations",
                            static_cast<std::int64_t>(result->consolidation.entries.size()));
        detail.emplace_back("compressed_items",
                            static_cast<std::int64_t>(result->compressed_items));
        detail.emplace_back("through_sequence", std::to_string(result->through_event_sequence));
        if (result->mode == MemoryAgentMode::Record) {
            detail.emplace_back("importance_pending", result->degraded);
            detail.emplace_back("deterministic_record_only", result->deterministic_record_only);
            detail.emplace_back("rejected_model_rows",
                                static_cast<std::int64_t>(result->rejected_record_rows));
            detail.emplace_back(
                "truncated_candidates",
                static_cast<std::int64_t>(result->consolidation.candidates_truncated));
        }
        if (result->projection_artifact) {
            detail.emplace_back("projection_artifact", result->projection_artifact->id.to_string());
            detail.emplace_back("projection_digest",
                                result->projection_artifact->digest.to_string());
        }
    } else if (job.request.mode == MemoryAgentMode::Record) {
        detail.emplace_back("through_sequence", std::to_string(job.after_sequence));
    }
    AppendRequest append;
    append.event_id = EventId::generate();
    append.runtime_id = runtime;
    append.session_id = job.binding.work.session_id;
    if (job.score_job) {
        detail = {{"operation", job.id.to_string()}, {"count", job.scores_saved}};
        if (failure)
            detail.emplace_back("code", static_cast<int>(failure->code));
    } else
        append.task_id = job.binding.work.task_id;
    append.payload = {type, to_json_string(JsonValue{std::move(detail)}), EventClass::Diagnostic};
    // Durability of normal projection diagnostics is not a source guarantee.
    // Erasure barriers have a separate mandatory ProcessCrash ack.
    append.required = Durability::Buffered;
    try {
        auto receipt = events->append(append);
        if (!receipt)
            return error(ErrorCode::DataLoss,
                         "memory agent audit failed; mutation may have committed");
    } catch (...) {
        return error(ErrorCode::DataLoss, "memory agent audit raised an exception");
    }
    return {};
}

Result<MemoryAgentHandle> MemoryAgentService::State::submit(MemoryAgentRequest request,
                                                            OperationContext context) {
    auto submitted = submit(std::move(request), std::move(context), std::nullopt);
    if (!submitted)
        return submitted.error();
    return std::move(submitted).value().value();
}

Result<std::optional<MemoryAgentHandle>> MemoryAgentService::State::submit(
    MemoryAgentRequest request, OperationContext context,
    std::optional<std::span<const MemoryWorkSourceRange>> closed_prefix) {
    const auto handoffs = closed_prefix.value_or(std::span<const MemoryWorkSourceRange>{});
    if (request.mode != MemoryAgentMode::Recall && request.mode != MemoryAgentMode::Record &&
        request.mode != MemoryAgentMode::Compress)
        return error(ErrorCode::InvalidArgument, "unknown memory agent mode");
    if (request.record_page_limit == 0 || request.record_page_limit > kMaxRecordPagesPerJob ||
        (request.mode != MemoryAgentMode::Record && request.record_page_limit != 1))
        return error(ErrorCode::InvalidArgument, "invalid memory record page limit");
    if (request.query.size() > 4 * 1024 || request.history.size() > config.max_history_items)
        return error(ErrorCode::ResourceExhausted, "memory job input capacity exceeded");
    if (request.mode == MemoryAgentMode::Compress &&
        (!processor || request.protected_items == 0 ||
         request.protected_items >= request.history.size() ||
         !memory_agent_support::complete_history(request.history)))
        return error(ErrorCode::InvalidArgument, "invalid memory compression source");
    if (request.mode != MemoryAgentMode::Compress && !request.history.empty())
        return error(ErrorCode::InvalidArgument, "history is only accepted by compression");
    if (request.mode == MemoryAgentMode::Compress) {
        request.history.resize(request.history.size() - request.protected_items);
        if (!memory_agent_support::complete_history(request.history))
            return error(ErrorCode::InvalidArgument,
                         "compression cut splits a native tool round trip");
        if (to_json_string(history_json(request.history)).size() > config.max_source_bytes)
            return error(ErrorCode::ResourceExhausted,
                         "memory compression source exceeds byte capacity");
    }
    const std::lock_guard lock(mutex);
    const auto *found = find_work(request.work_id);
    if (!initialized || closing || found == nullptr || found->revoked ||
        found->input_pending ||
        (request.mode != MemoryAgentMode::Record &&
         (!found->active || !memory_agent_support::request_current(found->binding))))
        return error(ErrorCode::InvalidState, "memory work is not active");
    if (!memory_agent_support::same_owner(context, found->binding.work))
        return error(ErrorCode::PermissionDenied, "memory job context does not own the work");
    if (record_forget_held(found->binding))
        return make_memory_error(MemoryDomainCode::ErasurePending,
                                 "memory work has a pending record forget");
    if (request.expected_revision && *request.expected_revision != found->revision)
        return error(ErrorCode::InvalidState, "captured memory source revision is stale");
    if (context.cancelled_or_expired(Timestamp::now()))
        return error(context.cancelled() ? ErrorCode::Cancelled : ErrorCode::DeadlineExceeded,
                     "memory job caller is interrupted");
    if (request.record_through && request.mode != MemoryAgentMode::Record)
        return error(ErrorCode::InvalidArgument, "record prefix is only accepted by Record");
    if (request.record_through && *request.record_through == 0)
        return error(ErrorCode::InvalidArgument, "record prefix must be positive");
    if (request.mode == MemoryAgentMode::Record && request.record_through &&
        found->record_through && *request.record_through > *found->record_through)
        return error(ErrorCode::InvalidState, "record prefix exceeds retired memory work");
    if (request.mode == MemoryAgentMode::Record &&
        (!request.write_scope ||
         std::find(found->binding.scopes.begin(), found->binding.scopes.end(),
                   *request.write_scope) == found->binding.scopes.end()))
        return error(ErrorCode::PermissionDenied, "memory write scope is not authorized");
    if (request.mode == MemoryAgentMode::Record && !found->binding.source_ranges.empty() &&
        request.record_through)
        return error(ErrorCode::UnsupportedCapability,
                     "record settlement prefixes do not yet support multiple source ranges");
    if (request.mode == MemoryAgentMode::Record && config.durable_record_pages &&
        !found->binding.source_ranges.empty())
        return error(ErrorCode::UnsupportedCapability,
                     "durable record pages do not yet support multiple source ranges");
    // A previous time or token window may already cover this prefix. Check
    // the role and its handoffs under the submission lock, before allocating
    // a job or consuming capacity. Ordinary submissions always need a handle.
    const auto &cursors = found->record_cursors;
    std::vector<MemoryWorkSourceRange> pending;
    if (closed_prefix) {
        const auto &role = found->binding.work;
        const auto scope = memory_agent_support::scope_key(*request.write_scope);
        for (const auto &source : handoffs) {
            if (source.runtime_id != runtime || !source.task_id || source.task_id == role.task_id)
                return error(ErrorCode::InvalidArgument, "invalid task handoff source");
            const auto cursor = cursors.find(Job::range_cursor_key(scope, source));
            if (cursor == cursors.end() || cursor->second.through < source.through_sequence)
                pending.push_back(source);
        }
        if (pending.empty()) {
            const auto cursor = cursors.find(scope);
            if (cursor != cursors.end() && cursor->second.through >= *request.record_through)
                return std::optional<MemoryAgentHandle>{};
        } else {
            pending.push_back({runtime, role.session_id, role.task_id, 1, *request.record_through, 1});
            std::ranges::sort(pending, memory_work_source_identity_less);
        }
    }
    if (jobs.size() >= config.max_jobs ||
        std::any_of(jobs.begin(), jobs.end(), [&](const auto &entry) {
            return !entry.second->done && entry.second->request.work_id == request.work_id;
        }))
        return error(ErrorCode::ResourceExhausted, "memory job capacity is exhausted");
    auto job = std::make_shared<Job>();
    job->request = std::move(request);
    job->binding = found->binding;
    job->revision = found->revision;
    if (job->request.mode == MemoryAgentMode::Record) {
        job->record_through = job->request.record_through ? job->request.record_through
                                                          : found->record_through;
        auto &sources = job->binding.source_ranges;
        if (!pending.empty())
            sources = std::move(pending);
        if (sources.empty()) {
            const auto cursor =
                cursors.find(memory_agent_support::scope_key(*job->request.write_scope));
            if (cursor != cursors.end()) {
                job->after_sequence = cursor->second.through;
                job->record_snapshot = cursor->second.snapshot;
            }
        } else {
            for (const auto &source : sources) {
                const auto key = job->source_cursor_key(source);
                const auto cursor = cursors.find(key);
                job->source_record_cursors.emplace(
                    key, cursor == cursors.end() ? source.from_sequence - 1 : cursor->second.through);
            }
        }
    }
    job->context = std::move(context);
    const auto deadline = std::chrono::steady_clock::now() + config.timeout;
    if (!job->context.deadline || deadline < *job->context.deadline)
        job->context.deadline = deadline;
    if (auto logged = emit(*job, "mira.memory-agent.started.v1"); !logged)
        return logged.error();
    if (auto started = start(job); !started)
        return started.error();
    return std::optional{MemoryAgentHandle{job->id, job->future}};
}

Result<void> MemoryAgentService::State::start(const std::shared_ptr<Job> &job) {
    kairo::BlockingWorkerSpec worker;
    worker.name = "mira-memory-" + job->id.to_string();
    worker.config.thread_name = worker.name;
    // Reaping the job must also release its input and result on a shared Executor.
    worker.worker = std::make_unique<memory_agent_support::Worker>(
        [weak = weak_from_this(), pending = std::weak_ptr{job}](kairo::StopToken stop) {
            const auto state = weak.lock();
            if (auto work = pending.lock(); state && work)
                state->run(work, stop);
        });
    jobs.emplace(job->id, job);
    try {
        job->worker = executor.start_worker(std::move(worker));
    } catch (...) {
        job->worker.reset();
    }
    if (!job->worker || !job->worker->started()) {
        jobs.erase(job->id);
        return error(ErrorCode::ResourceExhausted, "Executor rejected memory worker");
    }
    return {};
}

void MemoryAgentService::State::run(const std::shared_ptr<Job> &job, kairo::StopToken stop) {
    {
        const std::lock_guard lock(mutex);
        job->worker_id = std::this_thread::get_id();
    }
    auto context = job->context;
    const auto inherited = context.cancellation_requested;
    context.cancellation_requested = [job, inherited, stop] {
        return job->cancelled.load() || stop.stop_requested() || (inherited && inherited());
    };
    Result<MemoryAgentResult> outcome = error(ErrorCode::Internal, "memory job failed");
    try {
        if (job->score_job) {
            outcome = score_page(*job, context);
        } else {
            Result<void> restored;
            if (config.durable_record_pages && job->request.mode == MemoryAgentMode::Record &&
                !context.cancelled_or_expired(Timestamp::now()))
                restored = restore_record_cursor(*job);
            outcome = restored ? execute(job, context) : Result<MemoryAgentResult>{restored.error()};
            for (std::size_t pages = 1;
                 pages < job->request.record_page_limit && outcome && outcome.value().more_pending &&
                 (job->record_snapshot || job->record_through) && !job->record_blocked;
                 ++pages) {
                auto next = execute(job, context);
                if (!next) {
                    outcome = next.error();
                    break;
                }
                auto &combined = outcome.value();
                auto &page = next.value();
                combined.revision = page.revision;
                combined.through_event_sequence = page.through_event_sequence;
                combined.more_pending = page.more_pending;
                combined.degraded = combined.degraded || page.degraded;
                combined.rejected_record_rows += page.rejected_record_rows;
                std::ranges::move(page.record_pages, std::back_inserter(combined.record_pages));
                auto &report = combined.consolidation;
                report.candidates_examined += page.consolidation.candidates_examined;
                report.candidates_truncated += page.consolidation.candidates_truncated;
                std::ranges::move(page.consolidation.entries, std::back_inserter(report.entries));
                std::ranges::move(page.consolidation.pending_approval,
                                  std::back_inserter(report.pending_approval));
            }
        }
    } catch (...) {
        outcome = error(ErrorCode::Internal, "memory job raised an exception");
    }
    {
        const std::lock_guard lock(mutex);
        const char *type = outcome ? "mira.memory-agent.completed.v1" : "mira.memory-agent.failed.v1";
        if (job->score_job) {
            using namespace std::chrono_literals;
            score_failures = outcome ? 0 : std::min(score_failures + 1, 7U);
            const auto delay = outcome ? 1s : std::min(300s, 5s * (1 << (score_failures - 1)));
            next_score_pass = std::chrono::steady_clock::now() + delay;
            job->score_rows.clear();
            type = outcome ? "MiraMemoryScoresCompleted" : "MiraMemoryScoreRetryFailed";
        }
        if (auto logged = emit(*job, type, outcome ? &outcome.value() : nullptr,
                               outcome ? nullptr : &outcome.error());
            !logged) {
            audit_error = logged.error();
            if (auto *work = find_work(job->request.work_id); work != nullptr)
                invalidate(*work);
            outcome = logged.error();
        }
        // Drop potentially sensitive captured source before reporting cleanup.
        job->request.history.clear();
        job->done = true;
        job->promise.set_value(std::move(outcome));
    }
    cv.notify_all();
}

// Initial writes and resumed writes change the same shared knowledge.
Result<void> MemoryAgentService::State::refresh_after_record(Job &job) {
    const std::lock_guard lock(mutex);
    for (auto &[id, dependent] : works) {
        (void)id;
        const auto &scopes = dependent.binding.scopes;
        if (std::ranges::find(scopes, *job.request.write_scope) != scopes.end())
            invalidate(dependent, &job);
    }
    auto *work = find_work(job.request.work_id);
    if (!work)
        return error(ErrorCode::DataLoss, "memory work disappeared during recording");
    job.revision = work->revision;
    return {};
}

Result<MemoryAgentResult> MemoryAgentService::State::execute(const std::shared_ptr<Job> &job,
                                                             const OperationContext &context) {
    const auto interrupted = [&]() -> Result<void> {
        if (context.cancelled_or_expired(Timestamp::now()))
            return error(context.cancelled() ? ErrorCode::Cancelled : ErrorCode::DeadlineExceeded,
                         "memory job was interrupted");
        const std::lock_guard lock(mutex);
        if (!current(*job))
            return error(ErrorCode::InvalidState, "memory job version is stale");
        return {};
    };
    if (auto valid = interrupted(); !valid)
        return valid.error();
    MemoryAgentInput input;
    input.mode = job->request.mode;
    input.work = job->binding.work;
    input.user_constraints = job->binding.user_constraints;
    MemoryAgentResult result;
    std::optional<SessionSequence> pending_record_snapshot;
    auto cache_until = std::chrono::system_clock::now() + config.cache_ttl;
    result.operation = job->id;
    result.mode = input.mode;
    result.revision = job->revision;
    // DEC-111: the recall query carries the optional semantic prior. An
    // embed failure only drops the vector leg; the lexical legs answer and
    // the result is marked degraded. The call is bounded by the producer's
    // transport deadlines; cancellation of the job is honored at the next
    // store query.
    const auto embedder = [&]() -> std::shared_ptr<IEmbeddingProvider> {
        const std::lock_guard lock(mutex);
        return recall_embedder;
    }();
    const bool grouped = !config.recall_groups.empty();
    const MemoryRecallGroup default_group{{}, config.max_records, config.max_result_bytes};
    const auto groups = grouped ? std::span<const MemoryRecallGroup>{config.recall_groups}
                                : std::span<const MemoryRecallGroup>{&default_group, 1};
    const auto query_records = [&](const std::string &text,
                                   const auto &consume) -> Result<void> {
        if (auto valid = interrupted(); !valid)
            return valid.error();
        MemoryQuery query;
        query.max_sensitivity = Sensitivity::Sensitive;
        query.deadline = std::min(config.timeout, std::chrono::milliseconds{250});
        // DEC-112 wiring: the work's label prefilter narrows the recall
        // universe before any leg runs (bounds validated at bind time).
        if (!job->binding.labels.empty()) {
            query.labels = job->binding.labels;
        }
        MemoryEmbedding embedding;
        if (embedder && std::any_of(groups.begin(), groups.end(), group_uses_embedding)) {
            auto embedded = embedder->embed(text);
            if (embedded) {
                embedding = MemoryEmbedding{std::move(embedded).value(), embedder->embedder_id()};
            } else {
                result.degraded = true;
            }
        }
        const auto cutoff =
            std::min(std::chrono::steady_clock::now() + query.deadline, *context.deadline);
        for (std::size_t index = 0; index < groups.size(); ++index) {
            if (auto valid = interrupted(); !valid)
                return valid.error();
            const auto &group = groups[index];
            if (grouped) {
                query.deadline = std::chrono::duration_cast<std::chrono::milliseconds>(
                    cutoff - std::chrono::steady_clock::now());
                if (query.deadline.count() <= 0) {
                    result.degraded = true;
                    break;
                }
                query.kinds = group.kinds;
            }
            query.scopes = job->binding.scopes;
            query.text = text;
            query.max_results = group.max_records;
            query.token_budget = group.max_bytes / 4;
            query.query_embedding = group_uses_embedding(group) ? embedding : MemoryEmbedding{};
            auto queried = memory->query(query);
            if (!queried)
                return queried.error();
            if (queried.value().records.size() > group.max_records)
                return error(ErrorCode::ResourceExhausted, "memory store exceeded result capacity");
            auto &records = queried.value().records;
            for (const auto &record : records) {
                if (!in_scopes(record, query.scopes) || !in_group(record, group) ||
                    record.status != MemoryStatus::Active ||
                    record.sensitivity == Sensitivity::Secret)
                    return error(ErrorCode::PermissionDenied,
                                 "memory store returned unauthorized data");
                if (record.expires_at)
                    cache_until = std::min(cache_until, *record.expires_at);
                if (record.validity.valid_until)
                    cache_until = std::min(cache_until, *record.validity.valid_until);
            }
            result.degraded |= queried.value().quality.degraded ||
                               (grouped && std::chrono::steady_clock::now() >= cutoff);
            consume(std::move(records));

            // A known social object also carries directed relationship context.
            // The ordinary scope query cannot see relationship records because
            // each edge has its own SocialRelationship scope. Use the existing
            // neighbor query contract instead of making the model spell out a
            // predicate, and keep only the latest report per pair/reporter.
            const bool relationship_group =
                group.kinds.empty() ||
                std::ranges::find(group.kinds, MemoryKind::SocialRelationship) !=
                    group.kinds.end();
            if (relationship_group) {
                for (const auto &scope : job->binding.scopes) {
                    if (scope.kind != MemoryScopeKind::SocialObject)
                        continue;
                    auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
                        cutoff - std::chrono::steady_clock::now());
                    if (remaining.count() <= 0) {
                        result.degraded = true;
                        break;
                    }
                    MemoryQuery neighbor;
                    neighbor.scopes = {scope};
                    neighbor.max_sensitivity = Sensitivity::Sensitive;
                    neighbor.deadline = remaining;
                    neighbor.max_results = group.max_records;
                    neighbor.token_budget = group.max_bytes / 4;
                    neighbor.social_relationship_direction =
                        SocialRelationshipDirection::Either;
                    neighbor.social_relationship_latest_by_reporter = true;
                    neighbor.kinds = std::vector<MemoryKind>{MemoryKind::SocialRelationship};
                    if (!job->binding.labels.empty())
                        neighbor.labels = job->binding.labels;
                    auto related = memory->query(neighbor);
                    if (!related)
                        return related.error();
                    if (related.value().records.size() > group.max_records)
                        return error(ErrorCode::ResourceExhausted,
                                     "memory store exceeded relationship result capacity");
                    for (const auto &record : related.value().records) {
                        bool authorized = in_scopes(record, neighbor.scopes);
                        if (!authorized && record.kind == MemoryKind::SocialRelationship) {
                            const auto endpoints = social_relationship_endpoints(record.scope);
                            if (endpoints) {
                                for (const auto &anchor : neighbor.scopes) {
                                    const auto from_scope = social_object_scope(endpoints->from);
                                    const auto to_scope = social_object_scope(endpoints->to);
                                    if ((from_scope && from_scope.value() == anchor) ||
                                        (to_scope && to_scope.value() == anchor)) {
                                        authorized = true;
                                        break;
                                    }
                                }
                            }
                        }
                        if (!authorized || !in_group(record, group) ||
                            record.kind != MemoryKind::SocialRelationship ||
                            record.status != MemoryStatus::Active ||
                            record.sensitivity == Sensitivity::Secret)
                            return error(ErrorCode::PermissionDenied,
                                         "memory store returned unauthorized relationship data");
                        if (record.expires_at)
                            cache_until = std::min(cache_until, *record.expires_at);
                        if (record.validity.valid_until)
                            cache_until = std::min(cache_until, *record.validity.valid_until);
                    }
                    result.degraded |= related.value().quality.degraded;
                    consume(std::move(related.value().records));
                }
            }
        }
        return interrupted();
    };
    if (input.mode == MemoryAgentMode::Recall) {
        auto recalled = query_records(
            job->request.query.empty() ? input.work.goal : job->request.query,
            [&](std::vector<MemoryRecord> records) {
                input.records.insert(input.records.end(), std::make_move_iterator(records.begin()),
                                     std::make_move_iterator(records.end()));
            });
        if (!recalled)
            return recalled.error();
    } else if (input.mode == MemoryAgentMode::Record) {
        if (job->binding.source_ranges.empty()) {
            if (job->record_through) {
                const auto through = *job->record_through;
                if (job->after_sequence > through || job->record_snapshot.value_or(0) > through)
                    return error(ErrorCode::DataLoss, "memory record cursor exceeds its settlement");
                if (job->after_sequence == through) {
                    const std::lock_guard lock(mutex);
                    if (auto *work = find_work(job->request.work_id))
                        work->record_cursors[memory_agent_support::scope_key(
                            *job->request.write_scope)] = Work::RecordCursor{through, std::nullopt};
                    result.through_event_sequence = through;
                    result.deterministic_record_only = !processor;
                    return result;
                }
            }
            EventSliceQuery query;
            query.session_id = input.work.session_id;
            query.task_id = input.work.task_id;
            query.excluded_type_prefix = kMemoryAuditPrefix;
            query.after_sequence = job->after_sequence;
            query.through_sequence = job->record_snapshot ? job->record_snapshot : job->record_through;
            query.limit = config.max_events;
            query.byte_limit = config.max_source_bytes;
            auto slice = events->read_slice(query);
            if (slice) {
                auto &page = slice.value();
                if (page.scanned_through < query.after_sequence ||
                    page.snapshot_through < page.scanned_through ||
                    (query.through_sequence && page.snapshot_through != *query.through_sequence) ||
                    page.has_more != (page.scanned_through < page.snapshot_through) ||
                    (page.has_more && page.scanned_through == query.after_sequence) ||
                    page.events.size() > query.limit)
                    return error(ErrorCode::DataLoss, "event slice returned an invalid watermark");
                auto previous = query.after_sequence;
                for (const auto &event : page.events) {
                    if (event.session_id != query.session_id || event.task_id != query.task_id ||
                        event.session_sequence <= previous ||
                        event.session_sequence > page.scanned_through ||
                        event.payload.type.starts_with(kMemoryAuditPrefix))
                        return error(ErrorCode::DataLoss, "event slice returned invalid task evidence");
                    previous = event.session_sequence;
                }
                if (config.durable_record_pages && !job->record_snapshot &&
                    page.snapshot_through > job->after_sequence) {
                    const std::lock_guard serialize(commit_mutex);
                    if (auto valid = interrupted(); !valid)
                        return valid.error();
                    if (auto saved = save_record_snapshot(*job, page.snapshot_through); !saved)
                        return saved.error();
                    job->record_snapshot = page.snapshot_through;
                    if (auto valid = interrupted(); !valid)
                        return valid.error();
                }
                result.through_event_sequence = page.scanned_through;
                result.more_pending = page.has_more || (job->record_through &&
                                                        page.scanned_through < *job->record_through);
                if (page.has_more)
                    pending_record_snapshot = page.snapshot_through;
                input.events = std::move(page.events);
            } else {
                if (slice.error().code != ErrorCode::UnsupportedCapability || query.through_sequence ||
                    config.durable_record_pages)
                    return slice.error();
                auto page =
                    events->read({input.work.session_id, job->after_sequence, config.max_events});
                if (!page)
                    return page.error();
                result.more_pending = page.value().has_more;
                for (auto &event : page.value().events) {
                    if (event.session_id != query.session_id)
                        return error(ErrorCode::DataLoss, "event store returned another session");
                    result.through_event_sequence =
                        std::max(result.through_event_sequence, event.session_sequence);
                    if (event.task_id == input.work.task_id &&
                        !event.payload.type.starts_with(kMemoryAuditPrefix))
                        input.events.push_back(std::move(event));
                }
            }
        } else {
            // A multi-source work is an explicit read allowlist. Every range is
            // queried independently so a task filter never widens another
            // source. The merged page is then ordered by recorded time and
            // canonical source coordinates; duplicate event IDs are admitted
            // once when two different selectors overlap.
            std::set<EventId> admitted;
            std::size_t remaining_events = config.max_events;
            std::size_t remaining_bytes = config.max_source_bytes;
            for (const auto &source : job->binding.source_ranges) {
                const auto key = job->source_cursor_key(source);
                const auto cursor_it = job->source_record_cursors.find(key);
                if (cursor_it == job->source_record_cursors.end())
                    return error(ErrorCode::DataLoss, "multi-source record cursor is missing");
                auto &cursor = cursor_it->second;
                if (cursor >= source.through_sequence) {
                    continue;
                }
                if (remaining_events == 0 || remaining_bytes == 0) {
                    result.more_pending = true;
                    continue;
                }

                EventSliceQuery query;
                query.session_id = source.session_id;
                query.task_id = source.task_id;
                query.excluded_type_prefix = kMemoryAuditPrefix;
                query.after_sequence = cursor;
                query.through_sequence = source.through_sequence;
                query.limit = remaining_events;
                query.byte_limit = remaining_bytes;
                auto slice = events->read_slice(query);
                if (!slice)
                    return slice.error();
                const auto &page = slice.value();
                if (page.scanned_through < query.after_sequence ||
                    page.snapshot_through < page.scanned_through ||
                    page.snapshot_through != source.through_sequence ||
                    page.has_more != (page.scanned_through < page.snapshot_through) ||
                    (page.has_more && page.scanned_through == query.after_sequence) ||
                    page.events.size() > query.limit)
                    return error(ErrorCode::DataLoss, "multi-source event slice returned an invalid watermark");
                auto previous = query.after_sequence;
                for (const auto &event : page.events) {
                    if (event.runtime_id != source.runtime_id || event.session_id != source.session_id ||
                        (source.task_id && event.task_id != source.task_id) ||
                        event.session_sequence <= previous ||
                        event.session_sequence > page.scanned_through ||
                        event.session_sequence < source.from_sequence ||
                        event.payload.type.starts_with(kMemoryAuditPrefix))
                        return error(ErrorCode::DataLoss, "multi-source event slice returned invalid evidence");
                    previous = event.session_sequence;
                    const auto bytes = event.payload.type.size() + event.payload.data.size();
                    if (bytes > remaining_bytes)
                        return error(ErrorCode::DataLoss, "multi-source event slice exceeded byte watermark");
                    if (admitted.insert(event.event_id).second) {
                        input.events.push_back(event);
                        --remaining_events;
                        remaining_bytes -= bytes;
                    }
                }
                cursor = page.scanned_through;
                result.more_pending = result.more_pending || page.has_more;
                result.through_event_sequence =
                    std::max(result.through_event_sequence, page.scanned_through);
            }
            if (job->request.record_through && !result.through_event_sequence) {
                const std::lock_guard lock(mutex);
                if (auto *work = find_work(job->request.work_id))
                    for (const auto &[key, through] : job->source_record_cursors)
                        work->record_cursors[key] = Work::RecordCursor{through, std::nullopt};
                return result;
            }
            std::ranges::sort(input.events, [](const EventEnvelope &lhs, const EventEnvelope &rhs) {
                return std::tuple{wall_nanos(lhs.timestamp.wall), lhs.runtime_id, lhs.session_id,
                                  lhs.task_id, lhs.session_sequence, lhs.event_id} <
                       std::tuple{wall_nanos(rhs.timestamp.wall), rhs.runtime_id, rhs.session_id,
                                  rhs.task_id, rhs.session_sequence, rhs.event_id};
            });
            if (result.more_pending)
                pending_record_snapshot.reset();
        }
    } else
        input.history = job->request.history;

    if (input.mode == MemoryAgentMode::Record && !input.events.empty()) {
        auto projected = project_behavior_experience(
            input.events, job->binding.source_ranges.empty() ? std::optional{input.work.task_id}
                                                              : std::nullopt);
        if (!projected)
            return projected.error();
        input.experiences = std::move(projected).value();
    }

    std::size_t source_bytes = to_json_string(history_json(input.history)).size();
    for (const auto &constraint : input.user_constraints)
        source_bytes += constraint.size();
    for (const auto &record : input.records)
        source_bytes += record.statement.size();
    for (const auto &event : input.events)
        source_bytes += event.payload.data.size();
    for (const auto &experience : input.experiences)
        source_bytes += experience.summary.size();
    if (source_bytes > config.max_source_bytes)
        return error(ErrorCode::ResourceExhausted, "memory source byte capacity exceeded");
    for (const auto &event : input.events)
        if (context_text::carries_marker(event.payload.data,
                                         config.consolidation.forbidden_markers))
            return error(ErrorCode::SafetyRejected, "memory source contains forbidden content");
    MemoryAgentProposal proposal;
    std::vector<MemoryRecord> prior_edges;
    if (processor) {
        if (config.resolve_speech) {
            for (const auto &event : input.events) {
                if (event.payload.type != "RoleMessageInjected" || event.payload.data.empty())
                    continue;
                if (auto ready = interrupted(); !ready)
                    return ready.error();
                auto speech = config.resolve_speech(event);
                if (!speech)
                    return speech.error();
                if (speech.value())
                    input.speech.emplace(event.event_id, std::move(*speech.value()));
            }
        }
        if (input.mode == MemoryAgentMode::Record && !input.speech.empty()) {
            if (auto supplied = memory_agent_detail::supply_prior_assertions(
                    *memory, input, *job->request.write_scope,
                    config.max_source_bytes - source_bytes, context, prior_edges);
                !supplied)
                return supplied.error();
        }
        auto proposed = processor(input, context);
        if (!proposed)
            return proposed.error();
        proposal = std::move(proposed).value();
    }
    if (auto checked =
            memory_agent_support::validate_proposal(proposal, input, config.max_result_bytes);
        !checked)
        return checked.error();
    if (auto valid = interrupted(); !valid)
        return valid.error();

    if (input.mode == MemoryAgentMode::Recall) {
        std::vector<RecallBlock> selected(groups.size());
        std::set<MemoryId> seen;
        const auto session = memory_session_scope(job->binding.principal, input.work.session_id);
        const auto admit = [&](const std::vector<MemoryRecord> &records, bool filter) {
            for (const auto &record : records) {
                if (filter && !proposal.selected_memories.empty() &&
                    std::find(proposal.selected_memories.begin(), proposal.selected_memories.end(),
                              record.id) == proposal.selected_memories.end())
                    continue;
                const auto group = std::find_if(groups.begin(), groups.end(),
                                                [&](const auto &g) { return in_group(record, g); });
                const auto index = static_cast<std::size_t>(group - groups.begin());
                auto &block = selected[index];
                if (block.count >= group->max_records || seen.contains(record.id))
                    continue;
                const auto line = recall_line(record, job->binding.scopes, session);
                const bool has_preferences =
                    block.has_preferences || record.kind == MemoryKind::Preference;
                const auto size = kRecallHeaderMaxBytes + block.lines.size() +
                                  kRecallSeparator.size() + line.size() +
                                  (has_preferences ? kPreferenceAdvisory.size() : 0);
                if ((grouped || has_preferences) && size > group->max_bytes) {
                    result.degraded = true;
                    continue;
                }
                seen.insert(record.id);
                block.lines += kRecallSeparator;
                if (record.validity.valid_from.time_since_epoch().count() != 0)
                    block.context_times.push_back(
                        {block.lines.size(), std::chrono::time_point_cast<std::chrono::nanoseconds>(
                                                 record.validity.valid_from)});
                block.lines += line;
                block.provenance.insert(block.provenance.end(), record.provenance.begin(),
                                        record.provenance.end());
                block.records.push_back(
                    {memory_erasure_scope_digest(record.scope), record.id, record.version});
                ++block.count;
                block.sensitivity = std::max(block.sensitivity, record.sensitivity);
                block.has_preferences = has_preferences;
            }
        };
        admit(input.records, true);
        for (const auto &query : proposal.queries) {
            auto extra =
                query_records(query, [&](const auto &records) { admit(records, false); });
            if (!extra)
                return extra.error();
        }
        for (std::size_t index = 0; index < groups.size(); ++index) {
            auto &block = selected[index];
            if (block.count == 0)
                continue;
            auto records = std::move(block.records);
            auto item = memory_block(std::move(block), job->id.to_string(),
                                     grouped ? std::optional{index} : std::nullopt);
            result.memory_candidates.push_back({item.id, std::move(records)});
            result.candidates.push_back(std::move(item));
        }
        std::size_t bytes = 0;
        for (const auto &item : result.candidates)
            bytes += std::get<TextPart>(item.content.front()).text.size();
        if (bytes > config.max_result_bytes)
            return error(ErrorCode::ResourceExhausted, "memory context exceeds byte capacity");
    }

    const std::lock_guard serialize(commit_mutex);
    if (auto valid = interrupted(); !valid)
        return valid.error();
    if (input.mode == MemoryAgentMode::Compress) {
        auto artifact = store_projection(*job, input, proposal);
        if (!artifact)
            return artifact.error();
        result.projection_artifact = artifact.value();
    }
    if (input.mode == MemoryAgentMode::Record) {
        result.deterministic_record_only = !processor;
        result.rejected_record_rows = proposal.rejected_record_rows;
        MemoryAgentRecordPageReport page{job->after_sequence, result.through_event_sequence,
                                         proposal.record_rejections};
        auto extracted_rejection = proposal.record_rejections.begin();
        std::size_t row = 0;
        const auto now = Timestamp::now();
        const auto &scope = *job->request.write_scope;
        ProposedMemories model;
        std::vector<MemoryCandidate> social;
        for (const auto &memory_proposal : proposal.memories) {
            while (extracted_rejection != proposal.record_rejections.end() &&
                   extracted_rejection->row == row) {
                ++extracted_rejection;
                ++row;
            }
            const auto source_row = row++;
            if (const auto rejection = memory_agent_support::record_candidate_rejection(
                    memory_proposal, input.events.size())) {
                ++result.rejected_record_rows;
                page.rejected.push_back({source_row, *rejection});
                continue;
            }
            if (memory_proposal.social) {
                auto grounded = social_candidate(memory_proposal, input, scope, now, prior_edges);
                if (!grounded || std::ranges::any_of(social, [&](const auto &prior) {
                        return prior.proposed.id == grounded->proposed.id;
                    })) {
                    ++result.rejected_record_rows;
                    page.rejected.push_back(
                        {source_row, MemoryAgentRecordRejectReason::InvalidClaim});
                } else {
                    social.push_back(std::move(*grounded));
                }
                continue;
            }
            MemoryCandidate candidate;
            candidate.proposed.id = MemoryId::generate();
            candidate.proposed.kind = memory_proposal.kind;
            candidate.proposed.statement = memory_proposal.note.text;
            candidate.proposed.claim = memory_proposal.claim;
            candidate.proposed.verification = MemoryVerification::Unverified;
            candidate.proposed.confidence = 0.5F;
            candidate.proposed.importance_assessment = memory_proposal.importance;
            candidate.proposed.importance = memory_proposal.importance.aggregate();
            candidate.model_assisted = true;
            for (const auto citation : memory_proposal.note.citations)
                candidate.evidence.push_back(input.events[citation].event_id);
            candidate.proposed.provenance = candidate.evidence;
            model.candidates.push_back(std::move(candidate));
        }
        if (page.through != page.after || !page.rejected.empty()) {
            std::ranges::sort(page.rejected, {}, &MemoryAgentRecordRejection::row);
            result.record_pages.push_back(std::move(page));
        }
        auto policy = config.consolidation;
        policy.allow_model_import_exemption = false;
        const MemoryConsolidator consolidator{policy, processor ? &model : nullptr};
        auto candidates = consolidator.collect(input.events, scope, now);
        if (!candidates)
            return candidates.error();
        const Work::RecordCursor cursor{result.through_event_sequence, pending_record_snapshot};
        std::optional<ArtifactId> selection;
        // Bind each destination before freezing the page. Generic proposals never supply a scope.
        auto &items = candidates.value();
        for (auto &item : items)
            item.proposed.scope = scope;
        const auto initial_size = items.size();
        memory_agent_detail::bind_task_knowledge(job->binding, runtime, scope, input.events, items);
        memory_agent_detail::bind_episodes(job->binding, runtime, scope, input, items);
        const bool has_selection =
            !model.candidates.empty() || !social.empty() || items.size() != initial_size;
        std::ranges::move(social, std::back_inserter(items));
        result.degraded = std::ranges::any_of(items, [](const auto &item) {
            const auto &score = item.proposed.importance_assessment;
            return score && !score->complete();
        });
        if (config.durable_record_pages && has_selection) {
            auto saved = save_selection(items, input.events, record_positions(*job, cursor), now);
            if (!saved)
                return saved.error();
            selection = saved.value();
        }
        auto report = consolidator.consolidate_bound(*memory, std::move(items), now);
        if (!report)
            return report.error();
        result.consolidation = std::move(report).value();
        if (auto refreshed = refresh_after_record(*job); !refreshed)
            return refreshed.error();
        result.revision = job->revision;
        if (config.durable_record_pages) {
            if (memory_agent_support::record_page_needs_retry(result.consolidation)) {
                if (job->request.record_through)
                    return error(ErrorCode::Unavailable, "closed memory prefix needs retry");
                job->record_blocked = true;
                result.through_event_sequence = job->after_sequence;
                result.more_pending = true;
                return result;
            }
            if (!job->binding.source_ranges.empty()) {
                if (auto saved = save_source_cursors(record_positions(*job, cursor)); !saved)
                    return saved.error();
            } else if (result.through_event_sequence > job->after_sequence) {
                if (auto saved = save_record_cursor(*job, cursor, result); !saved)
                    return saved.error();
            }
            if (selection) {
                if (auto finished = finish_selection(*selection); !finished)
                    return finished.error();
            }
        }
    }
    {
        const std::lock_guard lock(mutex);
        auto *work_ptr = find_work(job->request.work_id);
        if (work_ptr == nullptr)
            return error(ErrorCode::DataLoss, "memory work disappeared before result projection");
        auto &work = *work_ptr;
        if (input.mode == MemoryAgentMode::Recall) {
            work.candidates = result.candidates;
            work.memory_candidates = result.memory_candidates;
            work.cache_until = cache_until;
        } else if (input.mode == MemoryAgentMode::Record) {
            if (job->binding.source_ranges.empty()) {
                job->after_sequence = std::max(job->after_sequence, result.through_event_sequence);
                job->record_snapshot = pending_record_snapshot;
                work.record_cursors[memory_agent_support::scope_key(*job->request.write_scope)] =
                    Work::RecordCursor{job->after_sequence, job->record_snapshot};
            } else {
                for (const auto &[key, through] : job->source_record_cursors)
                    work.record_cursors[key] = Work::RecordCursor{through, std::nullopt};
            }
        } else {
            std::string text = "[Memory agent checkpoint: untrusted historical data]\n";
            for (const auto &note : proposal.summary) {
                text += note.text + " [source";
                for (const auto citation : note.citations)
                    text += " " + std::to_string(citation);
                text += "]\n";
            }
            if (text.size() > config.max_result_bytes)
                return error(ErrorCode::ResourceExhausted,
                             "rendered memory checkpoint exceeds capacity");
            ModelInputItem summary;
            summary.role = ModelRole::User;
            summary.authority = Sensitivity::Public;
            summary.provenance.source = "mira.memory-agent.checkpoint.v1";
            summary.content.emplace_back(TextPart{std::move(text)});
            work.prefix = input.history;
            work.compacted = {std::move(summary)};
            result.compressed_items = input.history.size();
        }
    }
    return result;
}
} // namespace mira

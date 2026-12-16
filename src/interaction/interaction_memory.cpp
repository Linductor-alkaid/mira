#include "interaction_coordinator_support.hpp"

#include <algorithm>
#include <set>

namespace mira {
namespace {
Error memory_error(ErrorCode code, const char *text, bool retryable = false) {
    Error error;
    error.code = code;
    error.domain = "mira.memory_agent";
    error.safe_message = text;
    error.retryable = retryable;
    return error;
}
bool owns_memory_settlement(const LedgerEntry &entry, const PrincipalContext &principal) {
    return entry.stage == InputStage::TaskSettled && entry.settled_memory &&
           entry.tenant_id == principal.tenant_id && entry.user_id == principal.user_id;
}
OperationContext work_context(const MemoryWorkBinding &binding) {
    auto context = make_control_context();
    context.task = binding.work.task_id;
    context.session = binding.work.session_id;
    context.task_epoch = binding.work.task_epoch;
    return context;
}
} // namespace

Result<void>
InteractionCoordinator::set_memory_service(std::shared_ptr<MemoryAgentService> memory) {
    const std::lock_guard serialize(impl_->submit_mutex);
    if (impl_->initialized || impl_->stopping.load() || !memory)
        return memory_error(ErrorCode::InvalidState,
                            "configure memory service before coordinator initialization");
    impl_->memory = std::move(memory);
    return {};
}

std::shared_ptr<MemoryAgentService> InteractionCoordinator::managed_memory_service() const {
    const std::lock_guard serialize(impl_->submit_mutex);
    return impl_->memory;
}

void InteractionCoordinator::Impl::stage_memory(
    const InputEnvelope &input, std::optional<ControlIngressId> ingress,
    const PrincipalTaskEntry &task, const std::optional<ArtifactDescriptor> &context_ref,
    std::shared_ptr<MemoryCompletion> completion) {
    if (!memory)
        return;
    // Record is consumed after settlement. On the next intake, release only
    // drained bindings without pending approvals. Slow jobs keep their slots.
    if (config.archive_settled_turns) {
        std::erase_if(memory_works, [&](const auto &entry) {
            const auto &previous = entry.second;
            const auto &job = previous.status.job;
            if (!previous.archived || !previous.settled_for_recording ||
                previous.recovered_for_batch || !job ||
                job->result.wait_for(std::chrono::seconds{0}) != std::future_status::ready)
                return false;
            try {
                const auto &result = job->result.get();
                if (!result || result.value().more_pending ||
                    !result.value().consolidation.pending_approval.empty())
                    return false;
            } catch (...) {
                // The receipt reports Record failures. Preserve the binding for recovery.
                return false;
            }
            const auto released = memory->release_work(entry.first);
            return released || released.error().code == ErrorCode::NotFound;
        });
    }
    auto &work = memory_works[task.task_id];
    if (completion)
        work.completion = std::move(completion);
    if (work.completion) {
        const std::lock_guard lock(work.completion->mutex);
        work.completion->acknowledged.reset();
    }
    const bool acknowledged_previous = !work.status.suspended && !work.status.terminal;
    work.prepared_importance.reset();
    work.settled_for_recording = false;
    work.context_ref = context_ref;
    work.status.suspended = true;
    work.status.job.reset();
    work.status.error.reset();
    const auto snapshot = runtime.task_snapshot(task.task_id);
    if (!snapshot || task.historical || is_terminal(snapshot.value().state)) {
        revoke_memory(task.task_id);
        work.status.error = memory_error(ErrorCode::InvalidState, "memory work is not live");
        return;
    }
    MemoryWorkBinding binding;
    binding.principal = input.principal;
    binding.work.task_id = task.task_id;
    binding.work.session_id = task.session_id;
    binding.work.task_epoch = snapshot.value().epoch;
    binding.work.goal = task.goal;
    binding.input_source = ingress;
    binding.user_constraints = task.constraints;
    binding.environment_epoch = snapshot.value().environment_epoch;
    binding.scopes = {memory_user_scope(input.principal),
                      memory_session_scope(input.principal, task.session_id)};
    binding.request_current = [alive = memory_alive, owner = &runtime, task = task.task_id,
                               epoch = binding.work.task_epoch,
                               environment = binding.environment_epoch,
                               principal = binding.principal, authorization = config] {
        if (!alive->load(std::memory_order_acquire) ||
            !interaction_support::permitted(principal, authorization))
            return false;
        const auto current = owner->task_snapshot(task);
        return current && !is_terminal(current.value().state) && current.value().epoch == epoch &&
               current.value().environment_epoch == environment;
    };
    const auto &prior = work.binding;
    if (acknowledged_previous && binding.input_source && prior.input_source &&
        binding.input_source != prior.input_source && !work.input_id.empty() &&
        prior.scopes == binding.scopes &&
        prior.principal.identity_version == binding.principal.identity_version &&
        prior.work.task_epoch == binding.work.task_epoch &&
        prior.environment_epoch == binding.environment_epoch) {
        if (work.recent_inputs.size() == kMaxMemoryIntentHistory)
            work.recent_inputs.erase(work.recent_inputs.begin());
        work.recent_inputs.push_back(
            {std::move(work.input_id), *prior.input_source, work.input_digest});
    } else {
        work.recent_inputs.clear();
    }
    work.input_id = binding.input_source && input.input_id.size() <= kMaxMemoryIntentInputIdBytes
                        ? input.input_id
                        : std::string{};
    work.input_digest = binding.input_source ? digest_string(input.content) : Sha256Digest{};
    work.reply_to.reset();
    // An unavailable explicit reference still takes precedence over implicit selection.
    if (binding.input_source && input.reply_to)
        work.reply_to = input.reply_to->size() <= kMaxMemoryIntentInputIdBytes ? *input.reply_to
                                                                               : std::string{};
    work.binding = std::move(binding);
    try {
        auto staged = memory->stage_input(work.binding);
        if (staged) {
            work.revision = staged.value();
            return;
        }
        work.status.error = staged.error();
    } catch (...) {
        work.status.error = memory_error(ErrorCode::Unavailable, "memory input staging failed");
    }
    // A failed refresh cannot leave the previous request candidates usable.
    const auto failure = work.status.error;
    revoke_memory(task.task_id);
    work.status.error = failure;
}

void InteractionCoordinator::Impl::activate_memory(TaskId task) {
    const auto found = memory_works.find(task);
    if (!memory || found == memory_works.end() || found->second.status.error ||
        found->second.status.terminal || !found->second.status.suspended)
        return;
    auto &work = found->second;
    try {
        if (auto acknowledged = memory->acknowledge_input(task, work.revision); !acknowledged) {
            work.status.error = acknowledged.error();
            return;
        }
        work.status.suspended = false;
        if (work.completion && work.context_ref) {
            const std::lock_guard lock(work.completion->mutex);
            if (!work.completion->settlement)
                work.completion->acknowledged = MemoryCompletion::ConfirmedWork{
                    work.binding.principal, *work.context_ref, work.binding.work.task_epoch,
                    work.binding.environment_epoch};
        }
        if (auto reaped = memory->reap(); !reaped) {
            work.status.error = reaped.error();
            return;
        }
        MemoryAgentRequest request;
        request.task = task;
        request.mode = MemoryAgentMode::Recall;
        const auto latest = work.binding.user_constraints.empty()
                                ? std::string{}
                                : work.binding.user_constraints.back() + "\n";
        request.query = interaction_support::bound_text(latest + work.binding.work.goal, 4096);
        auto submitted = memory->submit(std::move(request), work_context(work.binding));
        if (submitted)
            work.status.job = std::move(submitted).value();
        else
            work.status.error = submitted.error();
    } catch (...) {
        work.status.error = memory_error(ErrorCode::Unavailable, "memory recall submission failed");
    }
}

void InteractionCoordinator::Impl::prepare_settled_memory(const LedgerEntry &entry,
                                                          const TaskSnapshot &snapshot,
                                                          LedgerTransition &transition) const {
    if (!memory || !events || !memory->can_recover_settled_record(*events) ||
        (snapshot.state != TaskState::Completed && snapshot.state != TaskState::Failed))
        return;
    const auto found = memory_works.find(snapshot.id);
    if (found == memory_works.end() || pending.contains(snapshot.id) ||
        uncertain.contains(snapshot.id))
        return;
    const auto &work = found->second;
    const auto &binding = work.binding;
    if (work.status.suspended || work.status.terminal || !work.context_ref ||
        binding.work.session_id != entry.session_id ||
        binding.work.session_id != snapshot.session_id ||
        binding.principal.tenant_id != entry.tenant_id ||
        binding.principal.user_id != entry.user_id ||
        snapshot.environment_epoch != binding.environment_epoch || snapshot.epoch == 0 ||
        snapshot.epoch - 1 != binding.work.task_epoch ||
        !interaction_support::permitted(binding.principal, config))
        return;
    transition.task_id = snapshot.id;
    transition.context_ref = work.context_ref;
    transition.settled_memory =
        SettledMemorySource{binding.principal.identity_version, binding.work.task_epoch, 0};
}

void InteractionCoordinator::Impl::settle_memory(TaskId task,
                                                 const std::optional<SettledMemorySource> &source,
                                                 bool submit_first) {
    const auto found = memory_works.find(task);
    if (!memory || found == memory_works.end() || found->second.status.terminal)
        return;
    auto &work = found->second;
    if (work.completion) {
        const std::lock_guard lock(work.completion->mutex);
        work.completion->acknowledged.reset();
    }
    work.status.terminal = true;
    work.status.suspended = true;
    work.recent_inputs.clear();
    work.status.job.reset();
    work.status.error.reset();
    try {
        if (auto retired =
                memory->retire_at(task, source ? std::optional{source->through} : std::nullopt);
            !retired) {
            work.status.error = retired.error();
            return;
        }
        // Retiring invalidates a staged input too. Never extract while an
        // input's delivery is unresolved; that requires host reconciliation.
        if (pending.contains(task) || uncertain.contains(task)) {
            work.status.error = memory_error(ErrorCode::InvalidState,
                                             "memory recording awaits input reconciliation");
            return;
        }
        work.settled_for_recording = true;
        if (submit_first)
            (void)start_settled_memory(work, work.binding.principal, work_context(work.binding));
    } catch (...) {
        work.status.error = memory_error(ErrorCode::Unavailable, "memory record submission failed");
    }
}

Result<MemoryAgentHandle> InteractionCoordinator::Impl::start_settled_memory(
    MemoryWork &work, const PrincipalContext &principal, OperationContext context) try {
    if (auto reaped = memory->reap(); !reaped) {
        work.status.error = reaped.error();
        return reaped.error();
    }
    context.cancellation_requested = [alive = memory_alive, principal, authorization = config,
                                      inherited = std::move(context.cancellation_requested)] {
        return !alive->load(std::memory_order_acquire) ||
               !interaction_support::permitted(principal, authorization) ||
               (inherited && inherited());
    };
    MemoryAgentRequest request;
    request.task = work.binding.work.task_id;
    request.mode = MemoryAgentMode::Record;
    request.write_scope =
        memory_session_scope(work.binding.principal, work.binding.work.session_id);
    request.record_page_limit = kMaxRecordPagesPerJob;
    auto submitted = memory->submit(std::move(request), std::move(context));
    if (submitted) {
        work.status.job = submitted.value();
        work.status.error.reset();
    } else {
        work.status.error = submitted.error();
    }
    return submitted;
} catch (...) {
    auto failure = memory_error(ErrorCode::Unavailable, "memory record submission failed");
    work.status.error = failure;
    return failure;
}

void InteractionCoordinator::Impl::revoke_memory(TaskId task) {
    const auto found = memory_works.find(task);
    if (!memory || found == memory_works.end())
        return;
    if (const auto &completion = found->second.completion) {
        const std::lock_guard lock(completion->mutex);
        completion->acknowledged.reset();
    }
    found->second.recent_inputs.clear();
    found->second.settled_for_recording = false;
    auto &status = found->second.status;
    status.suspended = true;
    status.terminal = true;
    try {
        if (auto revoked = memory->revoke(task); !revoked)
            status.error = revoked.error();
    } catch (...) {
        status.error = memory_error(ErrorCode::Unavailable, "memory revocation failed");
    }
}

Result<MemoryLifecycleStatus>
InteractionCoordinator::memory_status(const PrincipalContext &principal, TaskId task) const {
    const std::lock_guard serialize(impl_->submit_mutex);
    const auto found = impl_->memory_works.find(task);
    if (!interaction_support::permitted(principal, impl_->config) ||
        found == impl_->memory_works.end() ||
        found->second.binding.principal.tenant_id != principal.tenant_id ||
        found->second.binding.principal.user_id != principal.user_id ||
        found->second.binding.principal.identity_version != principal.identity_version)
        return memory_error(ErrorCode::PermissionDenied, "memory lifecycle receipt is unavailable");
    auto status = found->second.status;
    if (status.job) {
        // Revalidate before sharing a captured future: erase/revoke and
        // external reap must not turn this facade into an old-data backdoor.
        const auto current = impl_->memory->result(status.job->operation);
        if (!current) {
            status.error = current.error();
            status.job.reset();
        }
    }
    return status;
}

Result<PendingSettledMemoryPage>
InteractionCoordinator::pending_settled_memory(const PrincipalContext &principal,
                                               SessionSequence after, std::size_t limit,
                                               const OperationContext &operation) const {
    const std::unique_lock serialize(impl_->submit_mutex, std::try_to_lock);
    if (!serialize.owns_lock())
        return memory_error(ErrorCode::Unavailable, "memory settlement discovery is busy", true);
    return impl_->find_pending_settled_memory(principal, after, limit, operation);
}

Result<PendingSettledMemoryPage>
InteractionCoordinator::Impl::find_pending_settled_memory(const PrincipalContext &principal,
                                                          SessionSequence after, std::size_t limit,
                                                          const OperationContext &operation) const {
    if (!operation.deadline || limit == 0 || limit > config.max_replay_page)
        return memory_error(ErrorCode::InvalidArgument,
                            "memory settlement discovery requires a page limit and deadline");
    const auto current = [&]() -> Result<void> {
        if (!initialized || stopping.load(std::memory_order_acquire))
            return memory_error(ErrorCode::InvalidState,
                                "memory settlement discovery is unavailable");
        if (!interaction_support::permitted(principal, config))
            return memory_error(ErrorCode::PermissionDenied,
                                "memory settlement discovery is unavailable");
        if (operation.cancelled())
            return memory_error(ErrorCode::Cancelled, "memory settlement discovery was cancelled");
        if (operation.expired(Timestamp::now()))
            return memory_error(ErrorCode::DeadlineExceeded, "memory settlement discovery expired");
        return {};
    };
    if (const auto allowed = current(); !allowed)
        return allowed.error();
    if (!artifacts || !events || !memory || !memory->can_recover_settled_record(*events))
        return memory_error(ErrorCode::UnsupportedCapability,
                            "durable memory settlement discovery is unavailable");
    const auto recorded = ledger->records();
    if (!recorded)
        return recorded.error();
    if (recorded.value().size() > config.max_ledger_entries)
        return memory_error(ErrorCode::ResourceExhausted,
                            "memory settlement lookup exceeds its bound");

    std::set<std::pair<TaskId, SessionId>> works;
    std::vector<const LedgerEntry *> candidates;
    const auto now = Timestamp::now().wall;
    for (const auto &entry : recorded.value()) {
        if (!owns_memory_settlement(entry, principal) || now > entry.window_expires_at ||
            entry.settled_memory->identity_version != principal.identity_version)
            continue;
        if (!entry.task_id || !entry.session_id || entry.task_id->is_nil() ||
            entry.session_id->is_nil() || entry.updated_sequence == 0 ||
            entry.settled_memory->through == 0 || !entry.context_ref ||
            !works.emplace(*entry.task_id, *entry.session_id).second)
            return memory_error(ErrorCode::DataLoss,
                                "memory settlement source is ambiguous or invalid");
        if (entry.updated_sequence > after)
            candidates.push_back(&entry);
    }
    const auto ledger_sequence = [](const LedgerEntry *entry) { return entry->updated_sequence; };
    std::ranges::sort(candidates, {}, ledger_sequence);
    if (std::ranges::adjacent_find(candidates, {}, ledger_sequence) != candidates.end())
        return memory_error(ErrorCode::DataLoss, "memory settlement ledger sequence is ambiguous");

    PendingSettledMemoryPage page;
    page.next_sequence = after;
    page.has_more = candidates.size() > limit;
    for (std::size_t index = 0; index < std::min(limit, candidates.size()); ++index) {
        if (const auto allowed = current(); !allowed)
            return allowed.error();
        const auto &entry = *candidates[index];
        const auto &source = *entry.settled_memory;
        page.next_sequence = entry.updated_sequence;
        const auto progress = memory->pending_record_progress(
            principal, *entry.task_id, *entry.session_id, source.task_epoch, source.through);
        if (Timestamp::now().wall > entry.window_expires_at)
            continue;
        if (!progress)
            page.entries.push_back({*entry.task_id, *entry.session_id, source.task_epoch,
                                    source.through, progress.error()});
        else if (progress.value())
            page.entries.push_back({*entry.task_id, *entry.session_id, source.task_epoch,
                                    source.through, *progress.value()});
    }
    if (const auto allowed = current(); !allowed)
        return allowed.error();
    return page;
}

Result<MemoryAgentHandle>
InteractionCoordinator::continue_settled_memory(const PrincipalContext &principal,
                                                const OperationContext &operation) {
    const std::lock_guard serialize(impl_->submit_mutex);
    return impl_->continue_settled_memory(principal, operation, false);
}

Result<MemoryAgentHandle> InteractionCoordinator::Impl::continue_settled_memory(
    const PrincipalContext &principal, const OperationContext &operation, bool recovery_batch) {
    if (!operation.deadline || operation.task.is_nil() || operation.session.is_nil())
        return memory_error(ErrorCode::InvalidArgument,
                            "memory record continuation requires exact work and deadline");
    if (!initialized || stopping.load(std::memory_order_acquire) || !memory)
        return memory_error(ErrorCode::InvalidState, "memory record continuation is unavailable");
    if (!interaction_support::permitted(principal, config))
        return memory_error(ErrorCode::PermissionDenied,
                            "memory record continuation is unavailable");
    if (operation.cancelled())
        return memory_error(ErrorCode::Cancelled, "memory record continuation was cancelled");
    if (operation.expired(Timestamp::now()))
        return memory_error(ErrorCode::DeadlineExceeded, "memory record continuation expired");
    const auto found = memory_works.find(operation.task);
    const bool needs_binding = found == memory_works.end();
    auto bound = needs_binding ? restore_settled_memory(principal, operation)
                               : Result<MemoryWork *>{&found->second};
    if (!bound)
        return bound.error();
    auto &work = *bound.value();
    if (needs_binding)
        work.recovered_for_batch = recovery_batch;
    const auto &binding = work.binding;
    if (binding.principal.tenant_id != principal.tenant_id ||
        binding.principal.user_id != principal.user_id ||
        binding.principal.identity_version != principal.identity_version ||
        binding.work.session_id != operation.session ||
        binding.work.task_epoch != operation.task_epoch)
        return memory_error(ErrorCode::PermissionDenied,
                            "memory record continuation is unavailable");
    if (!work.settled_for_recording)
        return memory_error(ErrorCode::InvalidState, "memory work is not settled for recording");
    if (const auto &job = work.status.job) {
        bool needs_retry = false;
        if (job->result.wait_for(std::chrono::seconds{0}) == std::future_status::ready) {
            const auto &previous = job->result.get();
            needs_retry = !previous || previous.value().more_pending;
        }
        if (!needs_retry) {
            const auto visible = memory->result(job->operation);
            if (!visible)
                return visible.error();
            return *job;
        }
    }
    if (recovery_batch) {
        if (operation.cancelled())
            return memory_error(ErrorCode::Cancelled, "memory record admission was cancelled");
        if (operation.expired(Timestamp::now()))
            return memory_error(ErrorCode::DeadlineExceeded, "memory record admission expired");
        return start_settled_memory(work, principal, work_context(binding));
    }
    return start_settled_memory(work, principal, operation);
}

Result<InteractionCoordinator::Impl::MemoryWork *>
InteractionCoordinator::Impl::restore_settled_memory(const PrincipalContext &principal,
                                                     const OperationContext &operation) {
    const auto denied = [] {
        return memory_error(ErrorCode::PermissionDenied,
                            "memory record continuation is unavailable");
    };
    if (!artifacts || !events || !memory->can_recover_settled_record(*events))
        return denied();
    const auto recorded = ledger->records();
    if (!recorded)
        return recorded.error();
    if (recorded.value().size() > config.max_ledger_entries)
        return memory_error(ErrorCode::ResourceExhausted,
                            "memory settlement lookup exceeds its bound");
    const LedgerEntry *source = nullptr;
    for (const auto &entry : recorded.value()) {
        if (!owns_memory_settlement(entry, principal) || entry.task_id != operation.task ||
            entry.session_id != operation.session)
            continue;
        if (source)
            return memory_error(ErrorCode::DataLoss, "memory settlement source is ambiguous");
        source = &entry;
    }
    if (!source || source->settled_memory->identity_version != principal.identity_version ||
        source->settled_memory->task_epoch != operation.task_epoch)
        return denied();
    if (Timestamp::now().wall > source->window_expires_at)
        return memory_error(ErrorCode::InvalidState, "memory settlement recovery has expired");
    auto context = load_context(*source);
    if (!context)
        return context.error();

    MemoryWork recovered;
    recovered.binding.principal = principal;
    recovered.binding.work.task_id = operation.task;
    recovered.binding.work.session_id = operation.session;
    recovered.binding.work.task_epoch = operation.task_epoch;
    recovered.binding.work.goal = std::move(context.value().goal);
    recovered.binding.user_constraints = std::move(context.value().constraints);
    recovered.binding.scopes = {memory_user_scope(principal),
                                memory_session_scope(principal, operation.session)};
    recovered.status.terminal = true;
    auto bound = memory_works.emplace(operation.task, std::move(recovered)).first;
    if (auto installed = memory->bind_work(bound->second.binding, source->settled_memory->through);
        !installed) {
        memory_works.erase(bound);
        return installed.error();
    }
    bound->second.settled_for_recording = true;
    return &bound->second;
}

Result<std::shared_ptr<MemoryAgentService>>
InteractionCoordinator::Impl::memory_intent_owner(const PrincipalContext &principal) {
    const std::lock_guard serialize(submit_mutex);
    if (const auto allowed = check_memory_intent_access(principal); !allowed)
        return allowed.error();
    return memory;
}

Result<void>
InteractionCoordinator::Impl::check_memory_intent_access(const PrincipalContext &principal) const {
    if (!initialized || stopping.load() || !memory)
        return memory_error(ErrorCode::InvalidState, "memory intent owner is unavailable");
    if (!interaction_support::permitted(principal, config))
        return memory_error(ErrorCode::PermissionDenied, "memory intent is unavailable");
    return {};
}

Result<MemoryUseWriteResult>
InteractionCoordinator::record_admitted_memory_use(const PrincipalContext &principal,
                                                   const MemoryUseReceipt &receipt,
                                                   const OperationContext &operation) {
    const auto service = impl_->memory_intent_owner(principal);
    if (!service)
        return service.error();
    return service.value()->record_admitted_memory_use(
        principal, receipt, operation,
        [alive = impl_->memory_alive, &config = impl_->config, &principal] {
            return alive->load(std::memory_order_acquire) &&
                   interaction_support::permitted(principal, config);
        });
}

Result<std::optional<MemoryValueSignals>> InteractionCoordinator::read_memory_value(
    const PrincipalContext &principal, const MemoryScope &scope, MemoryId record,
    std::uint64_t version, const OperationContext &operation) const {
    const auto service = impl_->memory_intent_owner(principal);
    if (!service)
        return service.error();
    return service.value()->read_memory_value(
        principal, scope, record, version, operation,
        [alive = impl_->memory_alive, &config = impl_->config, &principal] {
            return alive->load(std::memory_order_acquire) &&
                   interaction_support::permitted(principal, config);
        });
}

Result<std::optional<MemoryIntentTarget>>
InteractionCoordinator::resolve_memory_target(const PrincipalContext &principal,
                                              const MemoryTargetSelector &selector,
                                              const OperationContext &operation) const {
    auto service = impl_->memory_intent_owner(principal);
    if (!service)
        return service.error();
    return service.value()->resolve_memory_target(principal, selector, operation);
}

Result<PreferenceProposal>
InteractionCoordinator::submit_preference_intent(const PrincipalContext &principal,
                                                 PreferenceIntentRequest request,
                                                 const OperationContext &operation) {
    auto service = impl_->memory_intent_owner(principal);
    if (!service)
        return service.error();
    return service.value()->propose_preference_intent(principal, std::move(request), operation);
}

Result<MemoryRecordErasureReceipt>
InteractionCoordinator::submit_forget_intent(const PrincipalContext &principal,
                                             const MemoryForgetRequest &request,
                                             const OperationContext &operation) {
    auto service = impl_->memory_intent_owner(principal);
    if (!service)
        return service.error();
    return service.value()->forget_record(principal, request, operation);
}
} // namespace mira

#include "interaction_coordinator_support.hpp"

namespace mira {
namespace {
Error memory_error(ErrorCode code, const char *text) {
    Error error;
    error.code = code;
    error.domain = "mira.memory_agent";
    error.safe_message = text;
    return error;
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

void InteractionCoordinator::Impl::stage_memory(
    const InputEnvelope &input, std::optional<ControlIngressId> ingress,
    const PrincipalTaskEntry &task, const std::optional<ArtifactDescriptor> &context_ref) {
    if (!memory)
        return;
    auto &work = memory_works[task.task_id];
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
    if (input.content.size() <= kMaxMemoryIntentInputBytes)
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

void InteractionCoordinator::Impl::attach_settled_memory(const LedgerEntry &entry,
                                                         const TaskSnapshot &snapshot,
                                                         SessionSequence through,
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
        SettledMemorySource{binding.principal.identity_version, binding.work.task_epoch, through};
}

void InteractionCoordinator::Impl::settle_memory(TaskId task,
                                                 const std::optional<SettledMemorySource> &source) {
    const auto found = memory_works.find(task);
    if (!memory || found == memory_works.end() || found->second.status.terminal)
        return;
    auto &work = found->second;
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

Result<MemoryAgentHandle>
InteractionCoordinator::continue_settled_memory(const PrincipalContext &principal,
                                                const OperationContext &operation) {
    const std::lock_guard serialize(impl_->submit_mutex);
    if (!operation.deadline || operation.task.is_nil() || operation.session.is_nil())
        return memory_error(ErrorCode::InvalidArgument,
                            "memory record continuation requires exact work and deadline");
    if (!impl_->initialized || impl_->stopping.load(std::memory_order_acquire) || !impl_->memory)
        return memory_error(ErrorCode::InvalidState, "memory record continuation is unavailable");
    if (!interaction_support::permitted(principal, impl_->config))
        return memory_error(ErrorCode::PermissionDenied,
                            "memory record continuation is unavailable");
    if (operation.cancelled())
        return memory_error(ErrorCode::Cancelled, "memory record continuation was cancelled");
    if (operation.expired(Timestamp::now()))
        return memory_error(ErrorCode::DeadlineExceeded, "memory record continuation expired");
    const auto found = impl_->memory_works.find(operation.task);
    auto bound = found == impl_->memory_works.end()
                     ? impl_->restore_settled_memory(principal, operation)
                     : Result<Impl::MemoryWork *>{&found->second};
    if (!bound)
        return bound.error();
    auto &work = *bound.value();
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
            const auto visible = impl_->memory->result(job->operation);
            if (!visible)
                return visible.error();
            return *job;
        }
    }
    return impl_->start_settled_memory(work, principal, operation);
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
        if (entry.stage != InputStage::TaskSettled || !entry.settled_memory ||
            entry.task_id != operation.task || entry.session_id != operation.session ||
            entry.tenant_id != principal.tenant_id || entry.user_id != principal.user_id)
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
    if (!initialized || stopping.load() || !memory)
        return memory_error(ErrorCode::InvalidState, "memory intent owner is unavailable");
    if (!interaction_support::permitted(principal, config))
        return memory_error(ErrorCode::PermissionDenied, "memory intent is unavailable");
    return memory;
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

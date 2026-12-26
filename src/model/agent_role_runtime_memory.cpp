#include <mira/agent_role_runtime.hpp>

#include <mutex>
#include <vector>

namespace mira {
namespace {

Error memory_role_error(ErrorCode code, std::string message) {
    Error error;
    error.code = code;
    error.domain = "mira.agent_role_runtime";
    error.safe_message = std::move(message);
    return error;
}

} // namespace

Result<void> AgentRoleRuntime::bind_memory_agent_service(
    std::shared_ptr<MemoryAgentService> memory_agent, PrincipalContext principal) {
    if (!memory_agent)
        return memory_role_error(ErrorCode::InvalidArgument, "memory agent service is required");
    if (principal.tenant_id.is_nil() || principal.user_id.is_nil())
        return memory_role_error(ErrorCode::InvalidArgument, "memory agent principal is incomplete");

    const MemoryScope scope{MemoryScopeKind::Agent, "mira", principal.tenant_id.to_string()};
    std::lock_guard lock(mutex_);
    if (closed_)
        return memory_role_error(ErrorCode::InvalidState, "agent role runtime is closed");
    if (memory_agent_)
        return memory_role_error(ErrorCode::AlreadyExists, "memory agent service is already bound");

    std::vector<TaskId> bound_tasks;
    const auto rollback = [&] {
        for (const auto task : bound_tasks) {
            (void)memory_agent->revoke(task);
            (void)memory_agent->release_work(task);
        }
    };
    for (auto *active : {&outward_active_, &decision_active_}) {
        MemoryWorkBinding binding;
        binding.principal = principal;
        binding.work = active->spec;
        binding.scopes = {scope};
        binding.request_current = [this] {
            std::lock_guard guard(mutex_);
            return !closed_;
        };
        if (auto bound = memory_agent->bind(std::move(binding)); !bound) {
            rollback();
            return bound.error();
        }
        bound_tasks.push_back(active->spec.task_id);
    }
    auto outward_work = memory_agent->work_id_for(outward_active_.spec.task_id);
    if (!outward_work) {
        rollback();
        return outward_work.error();
    }
    auto decision_work = memory_agent->work_id_for(decision_active_.spec.task_id);
    if (!decision_work) {
        rollback();
        return decision_work.error();
    }
    memory_agent_ = std::move(memory_agent);
    memory_principal_ = std::move(principal);
    memory_scope_ = scope;
    outward_active_.memory_work_id = outward_work.value();
    decision_active_.memory_work_id = decision_work.value();
    return {};
}

Result<void> AgentRoleRuntime::record_role_memory(AgentRole role,
                                                   SessionSequence through,
                                                   const OperationContext &context) {
    std::shared_ptr<MemoryAgentService> memory;
    MemoryWorkId work_id;
    AgentLoopSpec spec;
    MemoryScope scope;
    {
        const std::lock_guard lock(mutex_);
        const auto *active = active_role(role);
        if (!active || !memory_agent_ || !active->memory_work_id)
            return {};
        memory = memory_agent_;
        work_id = *active->memory_work_id;
        spec = active->spec;
        scope = memory_scope_;
    }

    OperationContext record_context = make_control_context();
    record_context.session = spec.session_id;
    record_context.task = spec.task_id;
    record_context.task_epoch = spec.task_epoch;
    record_context.deadline = context.deadline;

    bool more_pending = true;
    while (more_pending) {
        MemoryAgentRequest request;
        request.mode = MemoryAgentMode::Record;
        request.work_id = work_id;
        request.write_scope = scope;
        request.record_page_limit = kMaxRecordPagesPerJob;
        request.record_through = through;
        auto submitted = memory->submit(std::move(request), record_context);
        if (!submitted)
            return submitted.error();
        const auto result = submitted.value().result.get();
        auto reaped = memory->reap();
        if (!reaped)
            return reaped.error();
        if (!result)
            return result.error();
        more_pending = result.value().more_pending;
    }
    return {};
}


} // namespace mira

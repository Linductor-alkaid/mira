#include "support/test.hpp"
#include <mira/agent_role_runtime.hpp>
#include <mira/event_store.hpp>
#include <mira/memory_agent.hpp>
#include <mira/runtime.hpp>

#include <kairo/executor.hpp>

#include <memory>

namespace {
using namespace mira;
using namespace std::chrono_literals;

class SeamMemory final : public IMemory {
  public:
    Result<MemoryQueryResult> query(const MemoryQuery &) const override { return MemoryQueryResult{}; }
    Result<std::optional<MemoryRecord>> get(MemoryId, const MemoryScope &) const override {
        return std::optional<MemoryRecord>{};
    }
    Result<MemoryMutationResult> apply(const MemoryMutation &) override {
        return MemoryMutationResult{};
    }
    Result<MemoryCompactionResult> compact(const MemoryScope &) override {
        return MemoryCompactionResult{};
    }
    Result<ErasureResult> erase(const ErasureRequest &) override { return ErasureResult{}; }
};

MemoryAgentRuntimeConfig valid_config() {
    MemoryAgentRuntimeConfig config;
    config.memory = std::make_shared<SeamMemory>();
    config.events = std::make_shared<MemoryEventStore>();
    return config;
}

MemoryAgentRequest request() {
    MemoryAgentRequest request;
    request.mode = MemoryAgentMode::Recall;
    request.work_id = MemoryWorkId::generate();
    request.query = "find a relevant memory";
    return request;
}

int rejects_before_owner_and_after_shutdown() {
    MiraRuntime runtime;
    MIRA_CHECK(!runtime.submit_memory_work(request()));
    MIRA_CHECK(runtime.initialize());
    MIRA_CHECK(!runtime.submit_memory_work(request()));

    MIRA_CHECK(runtime.configure_memory_agent_service(valid_config()));
    MIRA_CHECK(!runtime.submit_memory_work(request()));
    MIRA_CHECK(runtime.finish_shutdown().clean);
    MIRA_CHECK(!runtime.submit_memory_work(request()));
    return 0;
}

int role_forwards_through_the_narrow_seam() {
    kairo::Executor executor;
    kairo::ExecutorConfig executor_config;
    executor_config.min_threads = 1;
    executor_config.max_threads = 1;
    executor_config.queue_capacity = 8;
    MIRA_CHECK(executor.initialize(executor_config));

    bool called = false;
    AgentRoleRuntimeConfig config(std::make_shared<MemoryEventStore>());
    config.loop.memory_submitter =
        [&called](MemoryAgentRequest request, const OperationContext &) -> Result<MemoryAgentHandle> {
            called = !request.work_id.is_nil();
            Error error;
            error.code = ErrorCode::InvalidState;
            error.safe_message = "test seam";
            return error;
        };
    AgentRoleRuntime roles(executor, RuntimeId::generate(), std::move(config));
    auto result = roles.submit_memory_work(request(), make_control_context());
    MIRA_CHECK(!result);
    MIRA_CHECK(called);
    MIRA_CHECK(roles.close(1s));
    MIRA_CHECK(!roles.submit_memory_work(request()));
    MIRA_CHECK(executor.shutdown(true) == kairo::ShutdownResult::Completed);
    return 0;
}

int accepts_only_the_runtime_owned_submitter_type() {
    MemoryWorkSubmitter submitter = [](MemoryAgentRequest request,
                                       const OperationContext &) -> Result<MemoryAgentHandle> {
        if (request.work_id.is_nil()) {
            Error error;
            error.code = ErrorCode::InvalidArgument;
            error.safe_message = "memory work id is nil";
            return error;
        }
        Error error;
        error.code = ErrorCode::InvalidState;
        error.safe_message = "test submitter does not own a service";
        return error;
        };
    auto result = submitter(request(), make_control_context());
    MIRA_CHECK(!result);
    MIRA_CHECK(result.error().code == ErrorCode::InvalidState);
    return 0;
}
} // namespace

int main() {
    if (rejects_before_owner_and_after_shutdown())
        return 1;
    if (role_forwards_through_the_narrow_seam())
        return 1;
    return accepts_only_the_runtime_owned_submitter_type();
}

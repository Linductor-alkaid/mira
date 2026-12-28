#include "support/runtime_executor.hpp"
#include "support/test.hpp"
#include <mira/event_store.hpp>
#include <mira/memory_agent.hpp>
#include <mira/runtime.hpp>

#include <memory>

namespace {
using namespace mira;

class OwnerMemory final : public IMemory {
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
    config.memory = std::make_shared<OwnerMemory>();
    config.events = std::make_shared<MemoryEventStore>();
    return config;
}

int requires_dependencies_and_running_runtime() {
    mira::testing::RuntimeExecutor owner;
    MiraRuntime runtime(owner.executor);
    MIRA_CHECK(!runtime.configure_memory_agent_service({}));
    MIRA_CHECK(runtime.initialize());

    MIRA_CHECK(!runtime.configure_memory_agent_service({}));
    MIRA_CHECK(runtime.configure_memory_agent_service(valid_config()));
    MIRA_CHECK(runtime.memory_agent_service_configured());
    MIRA_CHECK(!runtime.configure_memory_agent_service(valid_config()));
    MIRA_CHECK(runtime.finish_shutdown().clean);
    return 0;
}

int rejects_configuration_after_shutdown() {
    mira::testing::RuntimeExecutor owner;
    MiraRuntime runtime(owner.executor);
    MIRA_CHECK(runtime.initialize());
    MIRA_CHECK(runtime.finish_shutdown().clean);
    MIRA_CHECK(!runtime.configure_memory_agent_service(valid_config()));
    return 0;
}
} // namespace

int main() {
    if (requires_dependencies_and_running_runtime())
        return 1;
    return rejects_configuration_after_shutdown();
}

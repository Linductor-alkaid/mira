#include "support/m36_support.hpp"
#include "support/subagent_test_support.hpp"
#include "support/test.hpp"

#include <mira/adapters/simulator/simulator_environment.hpp>
#include <mira/runtime.hpp>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace {
using namespace mira;
using namespace mira::testing;
using namespace std::chrono_literals;

class TimeWindowTailEventStore final : public IEventStore {
  public:
    explicit TimeWindowTailEventStore(std::shared_ptr<SubagentTestLog> delegate)
        : delegate_(std::move(delegate)) {}

    Result<AppendReceipt> append(const AppendRequest &request) override {
        auto result = delegate_->append(request);
        if (result && request.payload.type == "MiraAgentRoleLoopSettled" &&
            !tail_appended_.exchange(true)) {
            AppendRequest tail = request;
            tail.event_id = EventId::generate();
            tail.payload = {"MiraTestEventAfterSettlement", "{}", EventClass::State};
            if (auto appended = delegate_->append(tail); !appended)
                return appended.error();
        }
        return result;
    }

    Result<std::vector<AppendReceipt>>
    append_batch(std::span<const AppendRequest> requests) override {
        return delegate_->append_batch(requests);
    }
    Result<EventPage> read(const EventQuery &query) const override { return delegate_->read(query); }
    Result<EventSlicePage> read_slice(const EventSliceQuery &query) const override {
        return delegate_->read_slice(query);
    }
    Result<EventSourcePage> read_sources(const EventSourceQuery &query) const override {
        return delegate_->read_sources(query);
    }
    Result<StoreRecoveryReport> recover(const RecoveryOptions &options) override {
        return delegate_->recover(options);
    }
    Result<void> flush(Durability durability) override { return delegate_->flush(durability); }

    std::atomic_bool tail_appended_{false};

  private:
    std::shared_ptr<SubagentTestLog> delegate_;
};

int settled_prefix_enters_memory_from_the_time_window_scan() {
    MemoryAgentFixture memory_fixture;
    ConversationFixture model;
    model.profile_->capabilities.limits.max_context_tokens = 128'000;
    model.profile_->capabilities.limits.max_output_tokens = 512;

    auto outward = std::make_shared<SubagentProbe>();
    auto events = std::make_shared<SubagentTestLog>();
    auto event_store = std::make_shared<TimeWindowTailEventStore>(events);
    std::mutex processor_mutex;
    std::condition_variable processor_cv;
    bool processor_called = false;
    std::vector<std::vector<EventEnvelope>> recorded_pages;

    PrincipalContext principal;
    principal.tenant_id = TenantId::generate();
    principal.user_id = UserId::generate();
    principal.identity_version = 1;

    MemoryAgentRuntimeConfig memory_config;
    memory_config.memory = memory_fixture.memory;
    memory_config.events = event_store;
    memory_config.processor = [&](const MemoryAgentInput &input,
                                  const OperationContext &) -> Result<MemoryAgentProposal> {
        if (input.mode == MemoryAgentMode::Record) {
            {
                const std::lock_guard lock(processor_mutex);
                processor_called = true;
                recorded_pages.push_back(input.events);
            }
            processor_cv.notify_all();
        }
        return MemoryAgentProposal{};
    };

    MiraRuntime runtime;
    MIRA_CHECK(runtime.initialize(std::make_shared<adapters::simulator::SimulatorEnvironment>(),
                                  3s, principal));
    MIRA_CHECK(runtime.configure_memory_agent_service(std::move(memory_config)));

    outward->resolve_tool_names = true;
    outward->script = {text_response("answer from outward role")};
    AgentRoleRuntimeConfig roles(event_store);
    roles.loop.router = model.router_;
    roles.loop.providers = {std::make_shared<SubagentProbeProvider>(*model.profile_, outward)};
    roles.loop.profile = model.profile_->id;
    roles.loop.tools = model.registry_;
    roles.loop.memory_time_window = 1ms;
    roles.loop.memory_time_scan_interval = 10ms;
    MIRA_CHECK(runtime.configure_agent_role_runtime(std::move(roles)));

    MIRA_CHECK(runtime.accept_external_agent_message({"memory-time-window-0", "record this"}));
    MIRA_CHECK(events->wait("MiraAgentRoleLoopSettled"));
    {
        const std::lock_guard lock(processor_mutex);
        MIRA_CHECK(!processor_called);
    }
    {
        std::unique_lock lock(processor_mutex);
        MIRA_CHECK(processor_cv.wait_for(lock, 3s, [&] { return processor_called; }));
    }

    bool saw_settlement = false;
    bool saw_tail = false;
    for (const auto &page : recorded_pages)
        for (const auto &event : page) {
            saw_settlement = saw_settlement || event.payload.type == "MiraAgentRoleLoopSettled";
            saw_tail = saw_tail || event.payload.type == "MiraTestEventAfterSettlement";
        }
    MIRA_CHECK(event_store->tail_appended_.load());
    MIRA_CHECK(saw_settlement);
    MIRA_CHECK(!saw_tail);

    MIRA_CHECK(runtime.finish_shutdown().clean);
    return 0;
}

class OpenMessageBeforeSettlementEventStore final : public IEventStore {
  public:
    explicit OpenMessageBeforeSettlementEventStore(std::shared_ptr<SubagentTestLog> delegate)
        : delegate_(std::move(delegate)) {}

    Result<AppendReceipt> append(const AppendRequest &request) override {
        if (request.payload.type == "MiraAgentRoleLoopSettled" &&
            !injected_.exchange(true)) {
            AppendRequest open = request;
            open.event_id = EventId::generate();
            open.payload = {"MiraAgentMessageScheduled",
                            R"({"message_id":"mira-test-open-message","sender":"outward",)"
                            R"("recipient_kind":"role","recipient":"decision",)"
                            R"("content":"wait","send_at_unix_nanos":1})",
                            EventClass::State};
            if (auto appended = delegate_->append(open); !appended)
                return appended.error();
        }
        return delegate_->append(request);
    }

    Result<std::vector<AppendReceipt>>
    append_batch(std::span<const AppendRequest> requests) override {
        return delegate_->append_batch(requests);
    }
    Result<EventPage> read(const EventQuery &query) const override { return delegate_->read(query); }
    Result<EventSlicePage> read_slice(const EventSliceQuery &query) const override {
        return delegate_->read_slice(query);
    }
    Result<EventSourcePage> read_sources(const EventSourceQuery &query) const override {
        return delegate_->read_sources(query);
    }
    Result<StoreRecoveryReport> recover(const RecoveryOptions &options) override {
        return delegate_->recover(options);
    }
    Result<void> flush(Durability durability) override { return delegate_->flush(durability); }

    std::atomic_bool injected_{false};

  private:
    std::shared_ptr<SubagentTestLog> delegate_;
};

int open_internal_message_defers_time_window_recording() {
    MemoryAgentFixture memory_fixture;
    ConversationFixture model;
    model.profile_->capabilities.limits.max_context_tokens = 128'000;
    model.profile_->capabilities.limits.max_output_tokens = 512;

    auto outward = std::make_shared<SubagentProbe>();
    auto events = std::make_shared<SubagentTestLog>();
    auto event_store = std::make_shared<OpenMessageBeforeSettlementEventStore>(events);
    std::mutex processor_mutex;
    std::condition_variable processor_cv;
    bool processor_called = false;

    PrincipalContext principal;
    principal.tenant_id = TenantId::generate();
    principal.user_id = UserId::generate();
    principal.identity_version = 1;

    MemoryAgentRuntimeConfig memory_config;
    memory_config.memory = memory_fixture.memory;
    memory_config.events = event_store;
    memory_config.processor = [&](const MemoryAgentInput &input,
                                  const OperationContext &) -> Result<MemoryAgentProposal> {
        if (input.mode == MemoryAgentMode::Record) {
            const std::lock_guard lock(processor_mutex);
            processor_called = true;
            processor_cv.notify_all();
        }
        return MemoryAgentProposal{};
    };

    MiraRuntime runtime;
    MIRA_CHECK(runtime.initialize(std::make_shared<adapters::simulator::SimulatorEnvironment>(),
                                  3s, principal));
    MIRA_CHECK(runtime.configure_memory_agent_service(std::move(memory_config)));

    outward->resolve_tool_names = true;
    outward->script = {text_response("answer from outward role")};
    AgentRoleRuntimeConfig roles(event_store);
    roles.loop.router = model.router_;
    roles.loop.providers = {std::make_shared<SubagentProbeProvider>(*model.profile_, outward)};
    roles.loop.profile = model.profile_->id;
    roles.loop.tools = model.registry_;
    roles.loop.memory_time_window = 1ms;
    roles.loop.memory_time_scan_interval = 10ms;
    MIRA_CHECK(runtime.configure_agent_role_runtime(std::move(roles)));

    MIRA_CHECK(runtime.accept_external_agent_message({"open-message-0", "record this"}));
    MIRA_CHECK(events->wait("MiraAgentRoleLoopSettled"));
    {
        std::unique_lock lock(processor_mutex);
        MIRA_CHECK(!processor_cv.wait_for(lock, 300ms, [&] { return processor_called; }));
    }
    MIRA_CHECK(event_store->injected_.load());
    MIRA_CHECK(runtime.finish_shutdown().clean);
    return 0;
}

} // namespace

int main() {
    if (const auto result = settled_prefix_enters_memory_from_the_time_window_scan(); result != 0)
        return result;
    return open_internal_message_defers_time_window_recording();
}

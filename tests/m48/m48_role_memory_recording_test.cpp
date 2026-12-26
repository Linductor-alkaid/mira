#include "support/m36_support.hpp"
#include "support/subagent_test_support.hpp"
#include "support/test.hpp"

#include <mira/adapters/simulator/simulator_environment.hpp>
#include <mira/agent_role_runtime.hpp>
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

class SettlementTailEventStore final : public IEventStore {
  public:
    explicit SettlementTailEventStore(std::shared_ptr<SubagentTestLog> delegate)
        : delegate_(std::move(delegate)) {}

    Result<AppendReceipt> append(const AppendRequest &request) override {
        auto result = delegate_->append(request);
        if (result && request.payload.type == "MiraAgentRoleLoopSettled" &&
            !tail_appended_.exchange(true)) {
            AppendRequest tail = request;
            tail.event_id = EventId::generate();
            tail.payload = {"MiraTestEventAfterSettlement", "{}", EventClass::State};
            auto appended = delegate_->append(tail);
            if (!appended)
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

int role_settlement_is_recorded_by_the_runtime_memory_agent() {
    MemoryAgentFixture memory_fixture;
    ConversationFixture model;
    auto outward = std::make_shared<SubagentProbe>();
    auto events = std::make_shared<SubagentTestLog>();
    auto event_store = std::make_shared<SettlementTailEventStore>(events);
    std::mutex processor_mutex;
    std::condition_variable processor_cv;
    bool processor_called = false;
    std::vector<EventEnvelope> recorded_events;

    const auto principal = [&] {
        PrincipalContext value;
        value.tenant_id = TenantId::generate();
        value.user_id = UserId::generate();
        value.identity_version = 1;
        return value;
    }();

    MemoryAgentRuntimeConfig memory_config;
    memory_config.memory = memory_fixture.memory;
    memory_config.events = event_store;
    memory_config.processor = [&](const MemoryAgentInput &input,
                                  const OperationContext &) -> Result<MemoryAgentProposal> {
        if (input.mode == MemoryAgentMode::Record) {
            {
                const std::lock_guard lock(processor_mutex);
                processor_called = true;
                recorded_events = input.events;
            }
            processor_cv.notify_all();
            return MemoryAgentProposal{};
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
    MIRA_CHECK(runtime.configure_agent_role_runtime(std::move(roles)));

    MIRA_CHECK(runtime.accept_external_agent_message({"memory-e2e-1", "remember this turn"}));
    MIRA_CHECK(events->wait("MiraAgentRoleLoopSettled"));
    {
        std::unique_lock lock(processor_mutex);
        MIRA_CHECK(processor_cv.wait_for(lock, 3s, [&] { return processor_called; }));
    }

    MIRA_CHECK(!recorded_events.empty());
    bool saw_settlement = false;
    for (const auto &event : recorded_events)
        saw_settlement = saw_settlement || event.payload.type == "MiraAgentRoleLoopSettled";
    MIRA_CHECK(saw_settlement);
    MIRA_CHECK(event_store->tail_appended_.load());
    bool saw_tail = false;
    for (const auto &event : recorded_events)
        saw_tail = saw_tail || event.payload.type == "MiraTestEventAfterSettlement";
    MIRA_CHECK(!saw_tail);

    MIRA_CHECK(events->wait("mira.memory-agent.completed.v1"));
    const MemoryScope scope{MemoryScopeKind::Agent, "mira", principal.tenant_id.to_string()};
    MemoryQuery query;
    query.scopes = {scope};
    query.text = "conversation answered";
    const auto recalled = memory_fixture.memory->query(query);
    MIRA_CHECK(recalled && recalled.value().records.size() == 1);
    MIRA_CHECK(recalled.value().records.front().kind == MemoryKind::Episode);
    MIRA_CHECK(recalled.value().records.front().statement.find("conversation answered") !=
               std::string::npos);

    MIRA_CHECK(runtime.finish_shutdown().clean);
    return 0;
}
} // namespace

int main() { return role_settlement_is_recorded_by_the_runtime_memory_agent(); }

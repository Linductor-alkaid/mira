#include "support/m36_support.hpp"
#include "support/subagent_test_support.hpp"
#include "support/test.hpp"

#include <mira/adapters/simulator/simulator_environment.hpp>
#include <mira/agent_role_runtime.hpp>
#include <mira/runtime.hpp>

#include <algorithm>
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
            ++settlement_count_ == tail_after_settlement_) {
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

    std::atomic_size_t settlement_count_{0};
    static constexpr std::size_t tail_after_settlement_ = 130;

  private:
    std::shared_ptr<SubagentTestLog> delegate_;
};

class OpenTaskHandoffEventStore final : public IEventStore {
  public:
    explicit OpenTaskHandoffEventStore(std::shared_ptr<SubagentTestLog> delegate)
        : delegate_(std::move(delegate)), open_task_(TaskId::generate()) {}

    Result<AppendReceipt> append(const AppendRequest &request) override {
        if (request.payload.type == "MiraAgentRoleLoopSettled" &&
            !handoff_appended_.exchange(true)) {
            AppendRequest scheduled = request;
            scheduled.event_id = EventId::generate();
            scheduled.task_id = open_task_;
            scheduled.payload = {"MiraAgentMessageScheduled",
                                 R"({"message_id":"open-task","sender":"outward","recipient_kind":"task","recipient":"open-task"})",
                                 EventClass::State};
            auto scheduled_result = delegate_->append(scheduled);
            if (!scheduled_result)
                return scheduled_result.error();
            AppendRequest handoff = request;
            handoff.event_id = EventId::generate();
            handoff.task_id = open_task_;
            handoff.payload = {"MiraAgentMessageDelivered", R"({"message_id":"open-task"})",
                               EventClass::State};
            auto appended = delegate_->append(handoff);
            if (!appended)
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

    std::atomic_bool handoff_appended_{false};

  private:
    std::shared_ptr<SubagentTestLog> delegate_;
    TaskId open_task_;
};

int cross_task_handoff_blocks_memory_recording_until_task_settles() {
    MemoryAgentFixture memory_fixture;
    ConversationFixture model;
    model.profile_->capabilities.limits.max_context_tokens = 4096;
    model.profile_->capabilities.limits.max_output_tokens = 512;
    auto outward = std::make_shared<SubagentProbe>();
    auto events = std::make_shared<SubagentTestLog>();
    auto event_store = std::make_shared<OpenTaskHandoffEventStore>(events);
    std::mutex processor_mutex;
    bool processor_called = false;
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
            const std::lock_guard lock(processor_mutex);
            processor_called = true;
        }
        return MemoryAgentProposal{};
    };

    MiraRuntime runtime(memory_fixture.executor);
    MIRA_CHECK(runtime.initialize(std::make_shared<adapters::simulator::SimulatorEnvironment>(),
                                  3s, principal));
    MIRA_CHECK(runtime.configure_memory_agent_service(std::move(memory_config)));

    outward->resolve_tool_names = true;
    outward->script = {text_response("answer from outward role")};
    AgentRoleRuntimeConfig roles(event_store);
    roles.loop.outward = roles.loop.decision = std::make_shared<AgentModels>(
        model.profile_, mira::testing::scripted_provider(
                            std::make_shared<SubagentProbeProvider>(*model.profile_, outward)));
    roles.loop.tools = model.registry_;
    MIRA_CHECK(runtime.configure_agent_role_runtime(std::move(roles)));

    for (std::size_t index = 0; index < 130; ++index) {
        MIRA_CHECK(runtime.accept_external_agent_message(
            {"open-task-" + std::to_string(index), "remember turn " + std::to_string(index)}));
        MIRA_CHECK(events->wait("MiraAgentRoleLoopSettled", index + 1));
    }

    {
        const std::lock_guard lock(processor_mutex);
        MIRA_CHECK(!processor_called);
    }
    MIRA_CHECK(event_store->handoff_appended_.load());
    MIRA_CHECK(events->wait("MiraAgentRoleMemoryDeferred"));
    MIRA_CHECK(runtime.finish_shutdown().clean);
    return 0;
}

int history_window_keeps_the_latest_exchange(bool large_first) {
    MemoryAgentFixture memory_fixture;
    ConversationFixture model;
    model.profile_->capabilities.limits.max_context_tokens = 4700;
    model.profile_->capabilities.limits.max_output_tokens = 512;
    auto events = std::make_shared<SubagentTestLog>();
    PrincipalContext principal;
    principal.tenant_id = TenantId::generate();
    principal.user_id = UserId::generate();
    principal.identity_version = 1;
    MemoryAgentRuntimeConfig memory;
    memory.memory = memory_fixture.memory;
    memory.events = events;
    memory.processor = [](const MemoryAgentInput &, const OperationContext &)
        -> Result<MemoryAgentProposal> { return MemoryAgentProposal{}; };
    MiraRuntime runtime(memory_fixture.executor);
    MIRA_CHECK(runtime.initialize(std::make_shared<adapters::simulator::SimulatorEnvironment>(),
                                  3s, principal));
    MIRA_CHECK(runtime.configure_memory_agent_service(std::move(memory)));
    auto probe = std::make_shared<SubagentProbe>();
    probe->script = {text_response("old answer"), text_response("recent answer"),
                     text_response("continued")};
    AgentRoleRuntimeConfig roles(events);
    roles.loop.outward = roles.loop.decision = std::make_shared<AgentModels>(
        model.profile_, mira::testing::scripted_provider(
                            std::make_shared<SubagentProbeProvider>(*model.profile_, probe)));
    roles.loop.tools = model.registry_;
    MIRA_CHECK(runtime.configure_agent_role_runtime(std::move(roles)));

    // Both layouts cross the checkpoint watermark on the second request.
    // Removing one large input would orphan either the old or the latest answer.
    const std::string payload(1100, 'x');
    MIRA_CHECK(runtime.accept_external_agent_message(
        {"first", large_first ? "old question" + payload : "old question"}));
    MIRA_CHECK(events->wait("MiraAgentRoleCheckpoint"));
    MIRA_CHECK(events->count("MiraAgentRoleHistoryWindowReleased") == 0);
    MIRA_CHECK(runtime.accept_external_agent_message(
        {"second", large_first ? "recent question" : "recent question" + payload}));
    MIRA_CHECK(events->wait("MiraAgentRoleCheckpoint", 2));
    MIRA_CHECK(events->count("MiraAgentRoleHistoryWindowReleased") == 1);
    MIRA_CHECK(runtime.accept_external_agent_message({"next", "continue"}));
    MIRA_CHECK(events->wait("MiraAgentRoleCheckpoint", 3));
    MIRA_CHECK(runtime.finish_shutdown().clean);
    const auto requests = probe->recorded();
    MIRA_CHECK(requests.size() == 3);
    std::vector<std::string> history;
    for (const auto &item : requests.back().input)
        if (item.provenance.source == "mira.role.message.v1" ||
            item.provenance.source == "mira.role.output.v1")
            history.push_back(std::get<TextPart>(item.content.front()).text);
    MIRA_CHECK(history.size() == 3);
    MIRA_CHECK(history[0].find("recent question") != std::string::npos);
    MIRA_CHECK(history[1] == "recent answer");
    MIRA_CHECK(history[2].find("continue") != std::string::npos);
    return 0;
}

int length_window_records_only_turns_before_a_scheduled_message() {
    MemoryAgentFixture fixture;
    ConversationFixture model;
    // Include the three working-context tools in the actual request watermark.
    model.profile_->capabilities.limits.max_context_tokens = 4700;
    model.profile_->capabilities.limits.max_output_tokens = 512;
    auto events = std::make_shared<SubagentTestLog>();
    std::vector<std::string> recorded;
    MemoryAgentRuntimeConfig memory;
    memory.memory = fixture.memory;
    memory.events = events;
    memory.processor = [&](const MemoryAgentInput &input,
                           const OperationContext &) -> Result<MemoryAgentProposal> {
        if (input.mode == MemoryAgentMode::Record)
            for (const auto &event : input.events)
                recorded.push_back(event.payload.type);
        return MemoryAgentProposal{};
    };
    MiraRuntime runtime(fixture.executor);
    MIRA_CHECK(runtime.initialize(std::make_shared<adapters::simulator::SimulatorEnvironment>(), 3s,
                                  fixture.principal));
    MIRA_CHECK(runtime.configure_memory_agent_service(std::move(memory)));
    auto probe = std::make_shared<SubagentProbe>();
    probe->resolve_tool_names = true;
    BuiltinToolSpec send;
    send.wire_name = "send_message";
    const auto due = Timestamp::now().wall + 1h;
    const auto args = to_json_string(JsonValue::Object{
        {"recipient", "self"},
        {"content", "later"},
        {"send_at_unix_nanos",
         std::chrono::duration_cast<std::chrono::nanoseconds>(due.time_since_epoch()).count()}});
    probe->script = {text_response("old answer"),
                     tool_call_response(send, args, OperationId::generate().to_string()),
                     text_response("scheduled"), text_response("recent answer"),
                     text_response("continued")};
    AgentRoleRuntimeConfig roles(events);
    roles.loop.outward = roles.loop.decision = std::make_shared<AgentModels>(
        model.profile_, mira::testing::scripted_provider(
                            std::make_shared<SubagentProbeProvider>(*model.profile_, probe)));
    roles.loop.tools = model.registry_;
    MIRA_CHECK(runtime.configure_agent_role_runtime(std::move(roles)));

    MIRA_CHECK(runtime.accept_external_agent_message({"first", "old question"}));
    MIRA_CHECK(events->wait("MiraAgentRoleCheckpoint"));
    MIRA_CHECK(events->count("mira.memory-agent.started.v1") == 0);
    MIRA_CHECK(runtime.accept_external_agent_message({"second", "remind me"}));
    MIRA_CHECK(events->wait("MiraAgentRoleCheckpoint", 2));
    MIRA_CHECK(events->count("MiraAgentMessageScheduled") == 1);
    MIRA_CHECK(events->count("mira.memory-agent.started.v1") == 0);
    // The third request crosses the watermark. Its previous turn has a final
    // answer and a complete tool exchange, but the message is still pending.
    MIRA_CHECK(runtime.accept_external_agent_message(
        {"third", "recent question" + std::string(700, 'x')}));
    MIRA_CHECK(events->wait("MiraAgentRoleCheckpoint", 3));
    MIRA_CHECK(events->count("MiraAgentRoleMemoryDeferred") > 0);
    MIRA_CHECK(events->count("MiraAgentRoleHistoryWindowReleased") == 1);
    MIRA_CHECK(runtime.accept_external_agent_message({"next", "continue"}));
    MIRA_CHECK(events->wait("MiraAgentRoleCheckpoint", 4));
    MIRA_CHECK(runtime.finish_shutdown().clean);
    MIRA_CHECK(events->count("mira.memory-agent.started.v1") == 1);
    MIRA_CHECK(events->count("MiraAgentRoleHistoryWindowReleased") == 1);
    MIRA_CHECK(std::ranges::count(recorded, "MiraAgentRoleLoopSettled") == 1);
    MIRA_CHECK(recorded.back() == "MiraAgentRoleLoopSettled");
    MIRA_CHECK(std::ranges::count(recorded, "MiraAgentMessageScheduled") == 0);
    const auto requests = probe->recorded();
    MIRA_CHECK(requests.size() == 5);
    std::vector<std::string> history;
    for (const auto &item : requests.back().input) {
        if (item.provenance.source == "mira.role.message.v1" ||
            item.provenance.source == "mira.role.output.v1")
            history.push_back(std::get<TextPart>(item.content.front()).text);
        for (const auto &part : item.content) {
            if (std::holds_alternative<ToolCallPart>(part))
                history.push_back("call");
            if (std::holds_alternative<ToolResultPart>(part))
                history.push_back("result");
        }
    }
    MIRA_CHECK(history.size() == 7);
    MIRA_CHECK(history[0].find("remind me") != std::string::npos);
    MIRA_CHECK(history[1] == "call" && history[2] == "result");
    MIRA_CHECK(history[3] == "scheduled");
    MIRA_CHECK(history[4].find("recent question") != std::string::npos);
    MIRA_CHECK(history[5] == "recent answer");
    MIRA_CHECK(history[6].find("continue") != std::string::npos);
    return 0;
}

int role_settlement_is_recorded_by_the_runtime_memory_agent() {
    MemoryAgentFixture memory_fixture;
    ConversationFixture model;
    // Keep the provider context deliberately small so this test exercises the
    // real ModelContextAdmission checkpoint watermark rather than a message
    // count or serialized-byte threshold.
    model.profile_->capabilities.limits.max_context_tokens = 4096;
    model.profile_->capabilities.limits.max_output_tokens = 512;
    auto outward = std::make_shared<SubagentProbe>();
    auto events = std::make_shared<SubagentTestLog>();
    auto event_store = std::make_shared<SettlementTailEventStore>(events);
    std::mutex processor_mutex;
    std::condition_variable processor_cv;
    bool processor_called = false;
    std::vector<std::vector<EventEnvelope>> recorded_pages;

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
                recorded_pages.push_back(input.events);
            }
            processor_cv.notify_all();
            return MemoryAgentProposal{};
        }
        return MemoryAgentProposal{};
    };

    MiraRuntime runtime(memory_fixture.executor);
    MIRA_CHECK(runtime.initialize(std::make_shared<adapters::simulator::SimulatorEnvironment>(),
                                  3s, principal));
    MIRA_CHECK(runtime.configure_memory_agent_service(std::move(memory_config)));

    outward->resolve_tool_names = true;
    outward->script = {text_response("answer from outward role")};
    AgentRoleRuntimeConfig roles(event_store);
    roles.loop.outward = roles.loop.decision = std::make_shared<AgentModels>(
        model.profile_, mira::testing::scripted_provider(
                            std::make_shared<SubagentProbeProvider>(*model.profile_, outward)));
    roles.loop.tools = model.registry_;
    MIRA_CHECK(runtime.configure_agent_role_runtime(std::move(roles)));

    MIRA_CHECK(runtime.accept_external_agent_message({"memory-e2e-0", "remember turn 0"}));
    MIRA_CHECK(events->wait("MiraAgentRoleLoopSettled"));
    {
        const std::lock_guard lock(processor_mutex);
        MIRA_CHECK(!processor_called);
    }
    for (std::size_t index = 1; index < 130; ++index) {
        MIRA_CHECK(runtime.accept_external_agent_message(
            {"memory-e2e-" + std::to_string(index), "remember turn " + std::to_string(index)}));
        MIRA_CHECK(events->wait("MiraAgentRoleLoopSettled", index + 1));
    }
    // The delegate notifies on settlement before the wrapper appends the
    // synthetic tail. Wait for the actual append and read pages under their lock.
    MIRA_CHECK(events->wait("MiraTestEventAfterSettlement"));
    {
        std::unique_lock lock(processor_mutex);
        MIRA_CHECK(processor_cv.wait_for(lock, 3s, [&] { return processor_called; }));
        MIRA_CHECK(!recorded_pages.empty());
        bool saw_settlement = false;
        for (const auto &page : recorded_pages)
            for (const auto &event : page) {
                saw_settlement = saw_settlement || event.payload.type == "MiraAgentRoleLoopSettled";
                MIRA_CHECK(event.payload.type != "MiraTestEventAfterSettlement");
            }
        MIRA_CHECK(saw_settlement);
    }
    MIRA_CHECK(events->wait("MiraAgentRoleHistoryWindowReleased"));

    MIRA_CHECK(events->wait("mira.memory-agent.completed.v1"));
    const MemoryScope scope{MemoryScopeKind::Agent, "mira", principal.tenant_id.to_string()};
    MemoryQuery query;
    query.scopes = {scope};
    query.text = "conversation answered";
    const auto recalled = memory_fixture.memory->query(query);
    MIRA_CHECK(recalled && !recalled.value().records.empty());
    bool saw_episode = false;
    for (const auto &record : recalled.value().records) {
        saw_episode = saw_episode ||
                      (record.kind == MemoryKind::Episode &&
                       record.statement.find("conversation answered") != std::string::npos);
    }
    MIRA_CHECK(saw_episode);

    MIRA_CHECK(runtime.finish_shutdown().clean);
    return 0;
}
} // namespace

int main() {
    MIRA_CHECK(length_window_records_only_turns_before_a_scheduled_message() == 0);
    for (const bool large_first : {true, false})
        MIRA_CHECK(history_window_keeps_the_latest_exchange(large_first) == 0);
    if (cross_task_handoff_blocks_memory_recording_until_task_settles())
        return 1;
    return role_settlement_is_recorded_by_the_runtime_memory_agent();
}

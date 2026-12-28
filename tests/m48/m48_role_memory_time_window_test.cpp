#include "support/m36_support.hpp"
#include "support/subagent_test_support.hpp"
#include "support/test.hpp"

#include <mira/adapters/simulator/simulator_environment.hpp>
#include <mira/conversation_log.hpp>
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
    roles.loop.memory_time_window = 1ms;
    roles.loop.memory_time_scan_interval = 10ms;
    MIRA_CHECK(runtime.configure_agent_role_runtime(std::move(roles)));

    const auto before = Timestamp::now().wall;
    MIRA_CHECK(runtime.accept_external_agent_message({"memory-time-window-0", "record this"}));
    const auto after = Timestamp::now().wall;
    MIRA_CHECK(events->wait("MiraAgentRoleLoopSettled"));
    {
        const std::lock_guard lock(processor_mutex);
        MIRA_CHECK(!processor_called);
    }
    {
        std::unique_lock lock(processor_mutex);
        MIRA_CHECK(processor_cv.wait_for(lock, 3s, [&] { return processor_called; }));
    }

    MIRA_CHECK(runtime.finish_shutdown().clean);
    std::vector<std::string> messages;
    bool saw_settlement = false;
    bool saw_tail = false;
    for (const auto &page : recorded_pages)
        for (const auto &event : page) {
            if (event.payload.type == "RoleMessageInjected") {
                const auto entry = project_conversation_entry(event);
                MIRA_CHECK(entry && entry.value());
                MIRA_CHECK(entry.value()->recorded_at.wall >= before &&
                           entry.value()->recorded_at.wall <= after);
                messages.push_back(entry.value()->text);
            }
            saw_settlement = saw_settlement || event.payload.type == "MiraAgentRoleLoopSettled";
            saw_tail = saw_tail || event.payload.type == "MiraTestEventAfterSettlement";
        }
    MIRA_CHECK(messages.size() == 1);
    MIRA_CHECK(messages.front() == R"({"sender":"external","content":"record this"})");
    MIRA_CHECK(event_store->tail_appended_.load());
    MIRA_CHECK(saw_settlement);
    MIRA_CHECK(!saw_tail);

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
    const auto sources = events->read_sources({"MiraAgentRoleLoopSettled"});
    MIRA_CHECK(sources && sources.value().sources.size() == 1);
    AppendRequest skipped;
    skipped.runtime_id = sources.value().sources.front().runtime;
    skipped.session_id = sources.value().sources.front().session;
    skipped.event_id = EventId::generate();
    skipped.payload = {"MiraAgentMessageSkipped", R"({"message_id":"mira-test-open-message"})",
                       EventClass::State};
    MIRA_CHECK(events->append(skipped));
    MIRA_CHECK(events->wait("MiraAgentRoleMemoryTimeWindowRecorded"));
    MIRA_CHECK(runtime.finish_shutdown().clean);
    MIRA_CHECK(processor_called);
    MIRA_CHECK(outward->recorded().size() == 1);
    return 0;
}

int time_window_records_closed_turn_before_pending_task_then_catches_up() {
    MemoryAgentFixture memory_fixture;
    ConversationFixture model;
    auto outward = std::make_shared<SubagentProbe>();
    auto events = std::make_shared<SubagentTestLog>();
    const auto target = TaskId::generate();
    const auto finished = TaskId::generate();
    const auto task_session = SessionId::generate();
    PrincipalContext principal;
    principal.tenant_id = TenantId::generate();
    principal.user_id = UserId::generate();
    principal.identity_version = 1;
    std::mutex mutex;
    std::condition_variable cv;
    std::vector<EventId> recorded;
    std::vector<EventId> task_events;
    std::vector<std::string> target_summaries;
    MemoryAgentRuntimeConfig memory_config;
    memory_config.memory = memory_fixture.memory;
    memory_config.events = events;
    memory_config.service.max_events = 2; // Exercise per-source progress across pages.
    memory_config.processor = [&](const MemoryAgentInput &input,
                                  const OperationContext &) -> Result<MemoryAgentProposal> {
        if (input.mode == MemoryAgentMode::Record) {
            const std::lock_guard lock(mutex);
            for (const auto &event : input.events) {
                if (event.payload.type == "MiraAgentRoleLoopSettled")
                    recorded.push_back(event.event_id);
                if (event.session_id == task_session)
                    task_events.push_back(event.event_id);
            }
            for (const auto &experience : input.experiences)
                if (experience.task == target)
                    target_summaries.push_back(experience.summary);
            cv.notify_all();
        }
        return MemoryAgentProposal{};
    };

    MiraRuntime runtime(memory_fixture.executor);
    MIRA_CHECK(runtime.initialize(std::make_shared<adapters::simulator::SimulatorEnvironment>(),
                                  3s, principal));
    BuiltinToolSpec send;
    send.wire_name = "send_message";
    outward->resolve_tool_names = true;
    outward->script = {
        tool_call_response(send, R"({"recipient":"self","content":"follow up"})"),
        text_response("first turn"), text_response("second turn"), text_response("third turn")};
    AgentRoleRuntimeConfig roles(events);
    roles.loop.outward = roles.loop.decision = std::make_shared<AgentModels>(
        model.profile_, mira::testing::scripted_provider(
                            std::make_shared<SubagentProbeProvider>(*model.profile_, outward)));
    roles.loop.tools = model.registry_;
    roles.loop.memory_time_window = 1ms;
    roles.loop.memory_time_scan_interval = 30ms;
    MIRA_CHECK(runtime.configure_agent_role_runtime(std::move(roles)));
    MIRA_CHECK(runtime.accept_external_agent_message({"turn-1", "send to self"}));
    MIRA_CHECK(events->wait("MiraAgentMessageDelivered"));
    MIRA_CHECK(events->wait("MiraAgentRoleLoopSettled"));

    const auto sources = events->read_sources({"MiraAgentRoleLoopSettled"});
    MIRA_CHECK(sources && sources.value().sources.size() == 1);
    AppendRequest entry;
    entry.runtime_id = sources.value().sources.front().runtime;
    entry.session_id = sources.value().sources.front().session;
    const auto schedule = [&](TaskId task, std::string id) {
        entry.task_id = task;
        entry.event_id = EventId::generate();
        entry.payload = {"MiraAgentMessageScheduled",
                         to_json_string(JsonValue::Object{{"message_id", id}, {"sender", "outward"},
                                                          {"recipient_kind", "task"},
                                                          {"recipient", task.to_string()}}),
                         EventClass::State};
        return events->append(entry).has_value();
    };
    const auto deliver = [&](TaskId task, std::string id) {
        entry.task_id = task;
        entry.event_id = EventId::generate();
        entry.payload = {"MiraAgentMessageDelivered", to_json_string(JsonValue::Object{{"message_id", id}}),
                         EventClass::State};
        return events->append(entry).has_value();
    };
    MIRA_CHECK(schedule(finished, "ready") && deliver(finished, "ready"));
    MIRA_CHECK(schedule(finished, "same-task") && deliver(finished, "same-task"));
    MIRA_CHECK(schedule(target, "handoff"));
    MIRA_CHECK(runtime.accept_external_agent_message({"turn-2", "wait for task"}));
    MIRA_CHECK(events->wait("MiraAgentRoleLoopSettled", 2));
    // The receipt follows the turn; the task still has to settle separately.
    MIRA_CHECK(deliver(target, "handoff"));

    EventSliceQuery query;
    query.session_id = entry.session_id;
    query.event_type = "MiraAgentRoleLoopSettled";
    const auto turns = events->read_slice(query);
    MIRA_CHECK(turns && turns.value().events.size() == 2);
    const auto first = turns.value().events.front().event_id;
    const auto second = turns.value().events.back().event_id;

    // One task is already closed. It belongs to the second turn, not the
    // first. Its session also contains another task and a post-settlement tail.
    entry.session_id = task_session;
    entry.task_id = TaskId::generate();
    entry.event_id = EventId::generate();
    entry.payload = {"UnrelatedTask", "{}", EventClass::State};
    MIRA_CHECK(events->append(entry));
    entry.task_id = finished;
    entry.event_id = EventId::generate();
    const auto ready = entry.event_id;
    entry.payload = {"MiraTaskAgentSettled",
                     to_json_string(JsonValue::Object{{"task_id", finished.to_string()},
                                                      {"outcome", "completed"}}), EventClass::State};
    MIRA_CHECK(events->append(entry));
    entry.event_id = EventId::generate();
    entry.payload = {"AfterSettlement", "{}", EventClass::State};
    MIRA_CHECK(events->append(entry));

    // The loop stopped without verifying its action. Neither this event nor
    // the failed settlement attempt proves that the task has settled.
    entry.task_id = target;
    const auto action = ActionId::generate().to_string();
    entry.event_id = EventId::generate();
    const auto loop = entry.event_id;
    const JsonValue::Object pending{{"action_id", action}, {"reason", "verification observation failed"}};
    const JsonValue::Object detail{{"outcome", "Failed"}, {"unverified_action", pending}};
    entry.payload = {"LoopSettled",
                     to_json_string(JsonValue::Object{{"task_id", target.to_string()},
                                                      {"task_epoch", 1}, {"detail", detail}}),
                     EventClass::State};
    MIRA_CHECK(events->append(entry));
    entry.event_id = EventId::generate();
    const auto diagnostic = entry.event_id;
    entry.payload = {"MiraTaskAgentSettled",
                     to_json_string(JsonValue::Object{{"task_id", target.to_string()},
                                                      {"outcome", "Failed"},
                                                      {"settlement_error", "command timed out"}}),
                     EventClass::State};
    MIRA_CHECK(events->append(entry));

    // Start the timer only once both turns exist. The first scan must choose
    // the first turn, not discard it just because the second handoff is open.
    MIRA_CHECK(events->wait("MiraAgentRoleCheckpoint", 2));
    events->fail_on("MiraAgentRoleCheckpoint");
    MIRA_CHECK(runtime.configure_memory_agent_service(std::move(memory_config)));
    MIRA_CHECK(events->wait("MiraAgentRoleMemoryDeferred"));
    {
        std::unique_lock lock(mutex);
        MIRA_CHECK(cv.wait_for(lock, 3s, [&] { return !recorded.empty(); }));
        MIRA_CHECK(recorded == std::vector<EventId>{first});
        MIRA_CHECK(task_events.empty());
    }

    // Later scans still see the open handoff, but the first turn is already
    // drained. Check job starts, not just the processor (empty jobs skip it).
    MIRA_CHECK(events->wait("MiraAgentRoleMemoryTimeWindowRecorded"));
    // A failed checkpoint must leave the prefix available for a later scan,
    // without submitting the memory job a second time.
    MIRA_CHECK(events->wait("MiraAgentRoleMemoryTimeWindowFailed"));
    MIRA_CHECK(events->count("MiraAgentRoleHistoryWindowReleased") == 0);
    const auto starts = events->count("mira.memory-agent.started.v1");
    events->fail_on("");
    MIRA_CHECK(events->wait("MiraAgentRoleHistoryWindowReleased"));
    MIRA_CHECK(events->count("MiraAgentRoleCheckpoint") == 3);
    const auto deferred = events->count("MiraAgentRoleMemoryDeferred");
    MIRA_CHECK(events->wait("MiraAgentRoleMemoryDeferred", deferred + 3));
    MIRA_CHECK(events->count("mira.memory-agent.started.v1") == starts);
    MIRA_CHECK(events->count("MiraAgentRoleMemoryTimeWindowRecorded") == 1);

    // The first turn (including its tool exchange) is recorded. The second
    // and everything after it must stay intact until the handoff closes.
    MIRA_CHECK(runtime.accept_external_agent_message({"turn-3", "still waiting"}));
    MIRA_CHECK(events->wait("MiraAgentRoleLoopSettled", 3));
    const auto scans = events->count("MiraAgentRoleMemoryDeferred");
    MIRA_CHECK(events->wait("MiraAgentRoleMemoryDeferred", scans + 2));
    MIRA_CHECK(runtime.accept_external_agent_message({"turn-4", "check again"}));
    MIRA_CHECK(events->wait("MiraAgentRoleLoopSettled", 4));
    const auto requests = outward->recorded();
    MIRA_CHECK(requests.size() == 5);
    const auto history = [](const ModelRequest &request) {
        std::vector<std::string> texts;
        for (const auto &item : request.input)
            if (item.provenance.source == "mira.role.message.v1" ||
                item.provenance.source == "mira.role.output.v1")
                texts.push_back(std::get<TextPart>(item.content.front()).text);
        return texts;
    };
    const auto waiting = history(requests.back());
    MIRA_CHECK(waiting.size() == 5);
    MIRA_CHECK(waiting[0].find("wait for task") != std::string::npos);
    MIRA_CHECK(waiting[1] == "second turn");
    MIRA_CHECK(waiting[2].find("still waiting") != std::string::npos);
    MIRA_CHECK(waiting[3] == "third turn");
    MIRA_CHECK(waiting[4].find("check again") != std::string::npos);
    MIRA_CHECK(requests.back().input.size() == 2 + waiting.size());

    entry.event_id = EventId::generate();
    const auto terminal = entry.event_id;
    entry.payload = {"MiraTaskAgentSettled",
                     to_json_string(JsonValue::Object{{"task_id", target.to_string()},
                                                      {"outcome", "failed"}}),
                     EventClass::State};
    MIRA_CHECK(events->append(entry));
    {
        std::unique_lock lock(mutex);
        MIRA_CHECK(cv.wait_for(lock, 3s, [&] {
            return recorded.size() >= 4 && task_events.size() >= 4;
        }));
    }
    MIRA_CHECK(events->wait("MiraAgentRoleMemoryTimeWindowRecorded", 2));
    MIRA_CHECK(events->wait("MiraAgentRoleHistoryWindowReleased", 2));
    MIRA_CHECK(runtime.accept_external_agent_message({"turn-5", "new work"}));
    {
        std::unique_lock lock(mutex);
        MIRA_CHECK(cv.wait_for(lock, 3s, [&] { return recorded.size() >= 5; }));
    }
    MIRA_CHECK(runtime.finish_shutdown().clean);
    const auto all = events->read_slice(query);
    MIRA_CHECK(all && all.value().events.size() == 5);
    const auto &settlements = all.value().events;
    MIRA_CHECK((recorded == std::vector<EventId>{first, second, settlements[2].event_id,
                                                 settlements[3].event_id, settlements[4].event_id}));
    const auto recent = history(outward->recorded().back());
    MIRA_CHECK(recent.size() == 3);
    MIRA_CHECK(recent.front().find("check again") != std::string::npos);
    MIRA_CHECK(recent.back().find("new work") != std::string::npos);
    const std::vector<EventId> expected{ready, loop, diagnostic, terminal};
    MIRA_CHECK(std::ranges::is_permutation(task_events, expected));
    MIRA_CHECK((target_summaries == std::vector<std::string>{
        "loop settled: Failed; unverified action: " + action + " (verification observation failed)",
        "task settlement failed; loop outcome: Failed", "task settled: failed"}));
    return 0;
}

} // namespace

int main() {
    if (const auto result = settled_prefix_enters_memory_from_the_time_window_scan(); result != 0)
        return result;
    if (open_internal_message_defers_time_window_recording())
        return 1;
    return time_window_records_closed_turn_before_pending_task_then_catches_up();
}

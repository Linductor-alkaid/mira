#include "commitment_delivery_events.hpp"
#include "support/conversation_loop_support.hpp"
#include "support/subagent_test_support.hpp"
#include "support/test.hpp"

#include <mira/sqlite_goal_store.hpp>

#include <algorithm>
#include <atomic>
#include <filesystem>

namespace {
using namespace mira;
using namespace mira::testing;

struct TestDirectory {
    std::filesystem::path path = std::filesystem::temp_directory_path() /
                                 ("mira-m47-effects-" + Id128::generate().to_string());
    ~TestDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

int run_tool(bool effect, bool durable) {
    TestDirectory root;
    ConversationFixture fixture;
    const auto &spec = fixture.spec_;
    GoalDispatchReceipt dispatch;
    dispatch.key.operation = OperationId::generate();
    dispatch.submission = GoalDispatchSubmission{spec.session_id, spec.task_id};
    std::shared_ptr<IEventStore> store = fixture.events_;
    if (durable)
        store = std::make_shared<FileEventStore>(root.path);
    MIRA_CHECK(store->append(
        {EventId::generate(),
         fixture.runtime_,
         spec.session_id,
         spec.task_id,
         {detail::kEvaluationStarted, dispatch.key.operation.to_string(), EventClass::Critical}}));
    auto tool = fixture.echo_spec();
    tool.tool_id = ToolId::generate();
    tool.wire_name = effect ? "write_status" : "read_status";
    tool.has_side_effects = effect;
    OperationId invoked;
    int calls = 0;
    bool safe_at_dispatch = false;
    MIRA_CHECK(fixture.registry_->register_tool(
        tool, [&](const JsonValue &, const OperationContext &context) {
            ++calls;
            invoked = context.operation;
            // At this point a crash could lose the result but not the effect.
            const auto restart = detail::can_restart_evaluation(*store, dispatch);
            safe_at_dispatch = restart && restart.value() == !effect;
            return JsonValue{"ok"};
        }));
    fixture.use_provider(
        {tool_call_response(tool, R"({"message":"sensitive_argument"})"), text_response("done")});
    ConversationLoopConfig config;
    config.require_durable_tool_intent = true;
    auto loop = fixture.make_loop(config);
    loop.set_event_store(store, fixture.runtime_, spec.session_id);
    const auto result = loop.run(spec, conversation_context());
    MIRA_CHECK(result);
    if (!durable) {
        MIRA_CHECK(result.value().outcome == ConversationOutcome::Failed && calls == 0);
        MIRA_CHECK(result.value().safe_summary.find("intent") != std::string::npos);
        const auto types = session_event_types(*fixture.events_, spec.session_id);
        MIRA_CHECK(std::ranges::count(types, "ToolExecuted") == 0);
        return 0;
    }
    MIRA_CHECK(result.value().outcome == ConversationOutcome::Answered);
    MIRA_CHECK(calls == 1 && safe_at_dispatch);
    FileEventStore reopened(root.path);
    const auto restart = detail::can_restart_evaluation(reopened, dispatch);
    MIRA_CHECK(restart && restart.value() == !effect);
    const auto page = reopened.read({spec.session_id, std::nullopt});
    MIRA_CHECK(page);
    std::string operation;
    int executed = 0;
    for (const auto &event : page.value().events) {
        const auto &payload = event.payload;
        if (payload.type != "ToolEffectIntent" && payload.type != "ToolExecuted")
            continue;
        MIRA_CHECK(payload.data.find("sensitive_argument") == std::string::npos);
        const auto data = parse_json(payload.data);
        const auto *record = data ? data.value().find("detail") : nullptr;
        MIRA_CHECK(record && record->find("has_side_effects") &&
                   record->find("has_side_effects")->as_boolean() == effect);
        const auto *id = record->find("operation_id");
        MIRA_CHECK(id && id->as_string() && !id->as_string()->empty());
        if (payload.type == "ToolEffectIntent") {
            MIRA_CHECK(effect && operation.empty() && !executed);
            MIRA_CHECK(payload.classification == EventClass::Critical);
            operation = *id->as_string();
            MIRA_CHECK(operation == invoked.to_string());
        } else {
            MIRA_CHECK(!effect || operation == *id->as_string());
            ++executed;
        }
    }
    MIRA_CHECK(executed == 1);
    return 0;
}

int cancel_during_intent() {
    ConversationFixture fixture;
    std::atomic<bool> cancelled = false;
    auto log = std::make_shared<SubagentTestLog>();
    log->acknowledge_durability = true;
    log->on_append = [&](const AppendRequest &request) {
        if (request.payload.type == "ToolEffectIntent")
            cancelled = true;
    };
    auto tool = fixture.echo_spec();
    tool.tool_id = ToolId::generate();
    tool.wire_name = "write_status";
    tool.has_side_effects = true;
    int calls = 0;
    MIRA_CHECK(
        fixture.registry_->register_tool(tool, [&](const JsonValue &, const OperationContext &) {
            ++calls;
            return JsonValue{"ok"};
        }));
    fixture.use_provider({tool_call_response(tool, R"({"message":"cancel"})")});
    ConversationLoopConfig config;
    config.require_durable_tool_intent = true;
    auto loop = fixture.make_loop(config);
    loop.set_event_store(log, fixture.runtime_, fixture.spec_.session_id);
    auto context = conversation_context([&] { return cancelled.load(); });
    const auto result = loop.run(fixture.spec_, context);
    MIRA_CHECK(result && result.value().outcome == ConversationOutcome::Cancelled);
    MIRA_CHECK(log->count("ToolEffectIntent") == 1 && log->count("ToolExecuted") == 0);
    MIRA_CHECK(calls == 0);
    return 0;
}

int ambiguous_history() {
    MemoryEventStore store;
    const auto runtime = RuntimeId::generate();
    const auto session = SessionId::generate();
    for (const char *data : {"bad json", "{}", R"({"detail":{"has_side_effects":"false"}})",
                             R"({"detail":{"has_side_effects":true}})"}) {
        GoalDispatchReceipt dispatch;
        dispatch.key.operation = OperationId::generate();
        const auto task = TaskId::generate();
        dispatch.submission = GoalDispatchSubmission{session, task};
        MIRA_CHECK(store.append({EventId::generate(),
                                 runtime,
                                 session,
                                 task,
                                 {detail::kEvaluationStarted, dispatch.key.operation.to_string(),
                                  EventClass::Critical}}));
        MIRA_CHECK(store.append({EventId::generate(),
                                 runtime,
                                 session,
                                 task,
                                 {"ToolExecuted", data, EventClass::State}}));
        const auto restart = detail::can_restart_evaluation(store, dispatch);
        MIRA_CHECK(restart && !restart.value());
    }
    return 0;
}
} // namespace

int main() {
    MIRA_CHECK(run_tool(true, false) == 0);
    MIRA_CHECK(run_tool(true, true) == 0);
    MIRA_CHECK(run_tool(false, true) == 0);
    MIRA_CHECK(cancel_during_intent() == 0);
    return ambiguous_history();
}

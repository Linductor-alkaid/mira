#include "support/subagent_test_support.hpp"
#include "../m28/m28_support.hpp"
#include "support/test.hpp"

#include <mira/adapters/simulator/simulator_environment.hpp>
#include <mira/runtime.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <memory>
#include <set>

namespace {
using namespace mira;
using namespace std::chrono_literals;
using mira::testing::SubagentProbe;
using mira::testing::SubagentProbeProvider;
using mira::testing::text_response;

int interaction_entry_does_not_activate_task_agent() {
    m28::CoordinatorFixture fixture;
    auto profile = std::make_shared<ModelProfile>(
        mira::testing::make_profile(ProtocolDialect::OpenAIResponsesV1, "https://api.test"));
    ModelRouter router;
    router.register_profile(profile);
    auto probe = std::make_shared<SubagentProbe>();
    auto provider = std::make_shared<SubagentProbeProvider>(*profile, probe);

    TaskAgentRuntimeConfig config;
    config.router = std::move(router);
    config.providers = {provider};
    config.profile = profile->id;
    config.events = fixture.events_;
    config.artifacts = std::make_shared<MemoryArtifactStore>();
    MIRA_CHECK(fixture.runtime_->configure_task_agent_runtime(std::move(config)));
    MIRA_CHECK(fixture.start());

    auto principal = m28::make_principal();
    auto input = fixture.envelope("external-entry", "Inspect the environment", principal);
    input.requested_intent = RouteIntent::NewTask;
    const auto submitted = fixture.submit(input);
    MIRA_CHECK(submitted && submitted.value().task_id);

    // Historical M28 admission is not a task-agent activation or a product entry.
    const auto task = fixture.runtime_->task_snapshot(*submitted.value().task_id);
    MIRA_CHECK(task && task.value().state == TaskState::Idle);
    MIRA_CHECK(probe->recorded().empty());
    MIRA_CHECK(fixture.runtime_->close_task_agent_runtime(3s));
    return 0;
}

AgentRoleRuntimeConfig role_config(mira::testing::ConversationFixture &fixture,
                                   const std::shared_ptr<IEventStore> &events) {
    AgentRoleRuntimeConfig config{events};
    auto &loop = config.loop.emplace();
    loop.router = fixture.router_;
    loop.providers = {fixture.provider_};
    loop.profile = fixture.profile_->id;
    loop.tools = fixture.registry_;
    return config;
}

TaskAgentRuntimeConfig task_config(mira::testing::ConversationFixture &fixture,
                                   const std::shared_ptr<IEventStore> &log) {
    TaskAgentRuntimeConfig config;
    config.router = fixture.router_;
    config.providers = {fixture.provider_};
    config.profile = fixture.profile_->id;
    config.tools = fixture.registry_;
    config.events = log;
    config.artifacts = std::make_shared<MemoryArtifactStore>();
    return config;
}

ModelResponse create_task_call(
    std::string arguments =
        R"({"goal":"Review the release","constraints":["Check the archive","Keep the originals"]})") {
    BuiltinToolSpec tool;
    tool.wire_name = "create_task";
    return mira::testing::tool_call_response(tool, arguments);
}

bool offers_creation(const ModelRequest &request) {
    return std::ranges::any_of(request.tools, [](const auto &tool) {
        return tool.wire_name == "create_task" && tool.has_side_effects;
    });
}

struct DecisionRun {
    mira::testing::ConversationFixture task;
    std::shared_ptr<SubagentProbe> roles = std::make_shared<SubagentProbe>();
    std::shared_ptr<mira::testing::SubagentTestLog> log =
        std::make_shared<mira::testing::SubagentTestLog>();
    MiraRuntime runtime;
    SessionId session;

    int wire(std::vector<ModelResponse> script, bool with_tasks = true,
             std::shared_ptr<IEventStore> role_events = {}) {
        const auto bound =
            runtime.initialize(std::make_shared<adapters::simulator::SimulatorEnvironment>(), 3s);
        MIRA_CHECK(bound);
        session = bound.value();
        roles->resolve_tool_names = true;
        roles->script = std::move(script);
        auto config = role_config(task, role_events ? role_events : log);
        config.loop->providers = {std::make_shared<SubagentProbeProvider>(*task.profile_, roles)};
        MIRA_CHECK(runtime.configure_agent_role_runtime(std::move(config)));
        if (with_tasks)
            MIRA_CHECK(runtime.configure_task_agent_runtime(task_config(task, log)));
        return 0;
    }

    int decide(std::string id, const OperationContext &context = {}) {
        MIRA_CHECK(runtime.offer_agent_signal_to_decision({id, "relevant external fact"}));
        const auto turn = runtime.advance_decision_agent(id, context);
        MIRA_CHECK(turn && turn.value().wait_for(3s) == std::future_status::ready);
        const auto &result = turn.value().get();
        MIRA_CHECK(result && result.value().outcome == ConversationOutcome::Answered);
        return 0;
    }

    int send(TaskId target, std::string content, AgentRole sender = AgentRole::Decision,
             bool accepted = true) {
        BuiltinToolSpec tool;
        tool.wire_name = "send_message";
        auto arguments = to_json_string(JsonValue{
            JsonValue::Object{{"recipient", target.to_string()}, {"content", std::move(content)}}});
        {
            const std::lock_guard lock(roles->mutex);
            roles->script.push_back(mira::testing::tool_call_response(tool, arguments));
            roles->script.push_back(text_response("notified"));
        }
        const auto key = OperationId::generate().to_string();
        if (sender == AgentRole::Decision) {
            MIRA_CHECK(decide(key) == 0);
        } else {
            MIRA_CHECK(runtime.accept_external_agent_message({key, "new quote"}));
            const auto turn = runtime.advance_outward_agent(key);
            MIRA_CHECK(turn && turn.value().wait_for(3s) == std::future_status::ready);
            MIRA_CHECK(turn.value().get());
        }
        const auto result = receipt();
        MIRA_CHECK(result && result->failed == !accepted);
        if (accepted) {
            const auto *flag = result->result.find("accepted");
            MIRA_CHECK(flag && flag->as_boolean().value_or(false));
        }
        return 0;
    }

    std::optional<ToolResultPart> receipt() const {
        const auto requests = roles->recorded();
        if (requests.empty())
            return {};
        for (const auto &item : requests.back().input)
            for (const auto &part : item.content)
                if (const auto *result = std::get_if<ToolResultPart>(&part))
                    return *result;
        return {};
    }

    std::string outcome(TaskId task_id) const {
        const auto detail = mira::testing::settled_detail(log->store, session, task_id);
        const auto *value = detail ? detail->find("outcome") : nullptr;
        return value && value->is_string() ? *value->as_string() : std::string{};
    }

    std::optional<TaskId> created() const {
        const auto result = receipt();
        if (!result || result->failed)
            return {};
        const auto *id = result->result.find("task_id");
        return id && id->is_string() ? TaskId::parse(*id->as_string()) : std::nullopt;
    }
};

int only_a_decision_tool_call_creates_work() {
    DecisionRun run;
    auto &runtime = run.runtime;
    run.task.use_provider({mira::testing::tool_call_response(run.task.echo_spec(),
                                                             R"({"message":"private tool data"})"),
                           text_response("task finding")});
    const auto original_size = run.task.registry_->size();
    MIRA_CHECK(run.wire({text_response("create_task"), text_response("I will create a task"),
                         create_task_call(), text_response("dispatched")}) == 0);
    const auto accepted = runtime.accept_external_agent_message({"m-1", "please start a task"});
    MIRA_CHECK(accepted && !accepted.value().offered_to_decision);
    const auto outward = runtime.advance_outward_agent("m-1");
    MIRA_CHECK(outward && outward.value().wait_for(3s) == std::future_status::ready);
    MIRA_CHECK(outward.value().get() &&
               runtime.agent_role_context(AgentRole::Decision).message_count == 0);
    MIRA_CHECK(run.decide("decline") == 0);
    MIRA_CHECK(run.log->count("SubagentParentStarting") == 0 &&
               run.task.provider_->requests().empty());
    MIRA_CHECK(run.decide("accept") == 0);
    const auto id = run.created();
    MIRA_CHECK(id && run.log->wait("SubagentParentSettled"));
    MIRA_CHECK(run.outcome(*id) == "Answered");
    const auto roles = run.roles->recorded();
    MIRA_CHECK(roles.size() == 4 && !offers_creation(roles[0]) && offers_creation(roles[1]) &&
               offers_creation(roles[2]));
    MIRA_CHECK(run.task.registry_->size() == original_size);
    MIRA_CHECK(roles[0].tools.size() == original_size + 1);
    MIRA_CHECK(roles[2].tools.size() == original_size + 2);
    for (const auto &request : roles)
        MIRA_CHECK(std::ranges::any_of(request.tools, [](const auto &tool) {
            return tool.wire_name == "send_message" && tool.has_side_effects;
        }));
    MIRA_CHECK(runtime.agent_role_context(AgentRole::Outward).message_count == 1);
    MIRA_CHECK(runtime.agent_role_context(AgentRole::Decision).message_count == 2);
    MIRA_CHECK(run.log->count("MiraAgentRoleDecisionOffered") == 2);
    MIRA_CHECK(run.log->count("SubagentParentStarting") == 1 &&
               run.log->count("ToolExecuted") == 2);
    const auto requests = run.task.provider_->requests();
    MIRA_CHECK(requests.size() == 2 && requests[0].task_id == *id && !offers_creation(requests[0]));
    const auto &identity = std::get<TextPart>(requests.front().input.front().content.front()).text;
    MIRA_CHECK(identity == "Mira: task agent.");
    const auto prompt = run.task.provider_->request_text(0);
    MIRA_CHECK(prompt.find("Request: Review the release") != std::string::npos);
    MIRA_CHECK(prompt.find("Task constraint: Check the archive") != std::string::npos);
    MIRA_CHECK(prompt.find("Task constraint: Keep the originals") != std::string::npos);
    MIRA_CHECK(prompt.find("relevant external fact") == std::string::npos);
    const auto actual = runtime.task_snapshot(*id);
    MIRA_CHECK(actual && actual.value().state == TaskState::Observing);
    MIRA_CHECK(actual.value().session_id == run.session && actual.value().admission_operation);
    MIRA_CHECK(!actual.value().terminal_outcome && !actual.value().completion_evidence);
    MIRA_CHECK(runtime.finish_shutdown().clean);
    return 0;
}

int task_failure_is_independent_of_decision_inbox() {
    DecisionRun run;
    run.task.use_provider({mira::testing::refused_response()});
    MIRA_CHECK(run.wire({create_task_call(R"({"goal":"Check the archive"})"),
                         text_response("started")}) == 0);
    MIRA_CHECK(run.decide("create") == 0);
    const auto id = run.created();
    MIRA_CHECK(id && run.log->wait("SubagentParentSettled"));
    MIRA_CHECK(run.outcome(*id) == "Failed");
    MIRA_CHECK(run.log->count("SubagentParentSettled") == 1);
    MIRA_CHECK(run.task.provider_->requests().size() == 1);
    MIRA_CHECK(run.runtime.agent_role_context(AgentRole::Decision).message_count == 1);
    const auto actual = run.runtime.task_snapshot(*id);
    MIRA_CHECK(actual && actual.value().state == TaskState::Observing);
    MIRA_CHECK(run.runtime.finish_shutdown().clean);
    return 0;
}

int cancelled_decision_does_not_create_late_work() {
    DecisionRun run;
    run.task.use_provider({text_response("must not run")});
    run.roles->blocked = true;
    run.roles->ignore_cancel = true;
    MIRA_CHECK(run.wire({create_task_call()}) == 0);
    MIRA_CHECK(run.runtime.offer_agent_signal_to_decision({"cancel", "consider a task"}));
    const auto turn = run.runtime.advance_decision_agent("cancel");
    const bool entered = turn && run.roles->wait_entered();
    const auto stop = run.runtime.cancel_agent_role_turns();
    run.roles->release();
    MIRA_CHECK(entered && stop && turn.value().wait_for(3s) == std::future_status::ready);
    const auto &result = turn.value().get();
    MIRA_CHECK(result && result.value().outcome == ConversationOutcome::Cancelled);
    MIRA_CHECK(run.log->count("ToolExecuted") == 0 &&
               run.log->count("SubagentParentStarting") == 0);
    MIRA_CHECK(run.task.provider_->requests().empty());
    MIRA_CHECK(run.runtime.finish_shutdown().clean);
    return 0;
}

int creation_rejection_is_not_a_start_receipt() {
    DecisionRun run;
    run.task.use_provider({text_response("must not run")});
    MIRA_CHECK(
        run.wire({text_response("no task service"),
                  create_task_call(R"({"goal":"x","task_id":"existing"})"),
                  text_response("invalid"), create_task_call(), text_response("start failed"),
                  create_task_call(), text_response("admission failed"), create_task_call(),
                  text_response("closed")},
                 false) == 0);
    MIRA_CHECK(run.decide("missing") == 0);
    MIRA_CHECK(!offers_creation(run.roles->recorded().front()));
    MIRA_CHECK(run.runtime.configure_task_agent_runtime(task_config(run.task, run.log)));
    MIRA_CHECK(run.decide("invalid") == 0);
    MIRA_CHECK(run.receipt() && run.receipt()->failed && !run.created());
    MIRA_CHECK(run.log->count("SubagentParentStarting") == 0);
    std::optional<TaskId> rejected;
    run.log->on_append = [&](const AppendRequest &request) {
        if (request.payload.type == "SubagentParentStarting")
            rejected = request.task_id;
    };
    run.log->fail_on("SubagentParentStarting");
    MIRA_CHECK(run.decide("failure") == 0);
    MIRA_CHECK(rejected && run.receipt() && run.receipt()->failed && !run.created());
    const auto actual = run.runtime.task_snapshot(*rejected);
    MIRA_CHECK(actual && actual.value().state == TaskState::Failed &&
               actual.value().terminal_outcome);
    const auto closed = run.runtime.close_session(run.session);
    MIRA_CHECK(closed && closed.value().outcome(3s));
    MIRA_CHECK(run.decide("no-session") == 0);
    MIRA_CHECK(run.receipt() && run.receipt()->failed && !run.created());
    MIRA_CHECK(run.receipt()->safe_error_summary.find("session") != std::string::npos);
    MIRA_CHECK(run.runtime.close_task_agent_runtime(3s));
    MIRA_CHECK(run.decide("closed") == 0);
    MIRA_CHECK(run.receipt() && run.receipt()->failed && !run.created());
    MIRA_CHECK(run.receipt()->safe_error_summary.find("closed") != std::string::npos);
    MIRA_CHECK(run.runtime.close_agent_role_runtime(3s));
    MIRA_CHECK(!run.runtime.advance_decision_agent("closed"));
    MIRA_CHECK(run.task.provider_->requests().empty());
    MIRA_CHECK(run.runtime.finish_shutdown().clean);
    return 0;
}

int cancellation_during_parent_settlement_discards_answer() {
    mira::testing::ConversationFixture fixture;
    fixture.use_provider({text_response("late finding")});
    std::atomic<bool> cancelled{false};
    mira::testing::AdmittedTask task(fixture);
    auto log = std::make_shared<mira::testing::SubagentTestLog>();
    log->on_append = [&](const AppendRequest &request) {
        if (request.payload.type == "SubagentParentSettled")
            cancelled.store(true);
    };
    SubagentCoordinator owner(fixture.executor_, task.snapshot, log,
                              std::make_shared<MemoryArtifactStore>(), fixture.runtime_);
    OperationContext context;
    context.cancellation_requested = [&] { return cancelled.load(); };
    const auto activated = task.start(owner, context);
    MIRA_CHECK(activated && activated.value().wait_for(3s) == std::future_status::ready);
    MIRA_CHECK(cancelled.load() && fixture.provider_->requests().size() == 1);
    const auto result = activated.value().get();
    MIRA_CHECK(result && result.value().outcome == ConversationOutcome::Cancelled);
    MIRA_CHECK(result.value().answer.empty());
    MIRA_CHECK(owner.close(3s));
    return 0;
}

int role_turns_are_explicit_and_share_conversation_loop() {
    MiraRuntime runtime;
    MIRA_CHECK(runtime.initialize());
    auto events = std::make_shared<MemoryEventStore>();

    auto profile = std::make_shared<ModelProfile>(
        mira::testing::make_profile(ProtocolDialect::OpenAIResponsesV1, "https://api.test"));
    ModelRouter router;
    router.register_profile(profile);
    auto probe = std::make_shared<SubagentProbe>();
    probe->script = {text_response("outward answer"), text_response("decision answer")};
    auto provider = std::make_shared<SubagentProbeProvider>(*profile, probe);

    AgentRoleLoopConfig loop;
    loop.router = std::move(router);
    loop.providers = {provider};
    loop.profile = profile->id;
    AgentRoleRuntimeConfig role_config{events};
    role_config.loop = std::move(loop);
    MIRA_CHECK(runtime.configure_agent_role_runtime(std::move(role_config)));

    const auto accepted = runtime.accept_external_agent_message({"m-loop", "hello"});
    MIRA_CHECK(accepted);
    MIRA_CHECK(probe->recorded().empty());

    const auto outward = runtime.advance_outward_agent("m-loop");
    MIRA_CHECK(outward);
    MIRA_CHECK(outward.value().wait_for(3s) == std::future_status::ready);
    const auto outward_result = outward.value().get();
    MIRA_CHECK(outward_result &&
              outward_result.value().outcome == ConversationOutcome::Answered);

    MIRA_CHECK(runtime.offer_agent_signal_to_decision({"m-loop", "decision input"}));
    const auto decision = runtime.advance_decision_agent("m-loop");
    MIRA_CHECK(decision);
    MIRA_CHECK(decision.value().wait_for(3s) == std::future_status::ready);
    const auto decision_result = decision.value().get();
    MIRA_CHECK(decision_result &&
              decision_result.value().outcome == ConversationOutcome::Answered);
    MIRA_CHECK(probe->recorded().size() == 2);

    MIRA_CHECK(runtime.close_agent_role_runtime(3s));
    MIRA_CHECK(runtime.finish_shutdown().clean);
    return 0;
}

int role_turn_cancel_discards_late_answers_without_closing() {
    MiraRuntime runtime;
    MIRA_CHECK(runtime.initialize());
    auto events = std::make_shared<MemoryEventStore>();

    auto profile = std::make_shared<ModelProfile>(
        mira::testing::make_profile(ProtocolDialect::OpenAIResponsesV1, "https://api.test"));
    ModelRouter router;
    router.register_profile(profile);
    auto probe = std::make_shared<SubagentProbe>();
    probe->blocked = true;
    auto provider = std::make_shared<SubagentProbeProvider>(*profile, probe);

    AgentRoleLoopConfig loop;
    loop.router = std::move(router);
    loop.providers = {provider};
    loop.profile = profile->id;
    AgentRoleRuntimeConfig role_config{events};
    role_config.loop = std::move(loop);
    MIRA_CHECK(runtime.configure_agent_role_runtime(std::move(role_config)));

    MIRA_CHECK(runtime.accept_external_agent_message({"m-cancel", "cancel me"}));
    const auto cancellation = runtime.advance_outward_agent("m-cancel");
    MIRA_CHECK(cancellation && probe->wait_entered());
    MIRA_CHECK(runtime.cancel_agent_role_turns());
    MIRA_CHECK(cancellation.value().wait_for(3s) == std::future_status::ready);
    const auto cancelled = cancellation.value().get();
    MIRA_CHECK(cancelled && cancelled.value().outcome == ConversationOutcome::Cancelled);

    {
        const std::lock_guard lock(probe->mutex);
        probe->entered = false;
        probe->ignore_cancel = true;
    }
    MIRA_CHECK(runtime.accept_external_agent_message({"m-late", "late answer"}));
    const auto late = runtime.advance_outward_agent("m-late");
    const bool entered = late && probe->wait_entered();
    const auto stop = runtime.cancel_agent_role_turns();
    // Release even on a failed assertion: this provider deliberately ignores cancellation.
    probe->release();
    MIRA_CHECK(entered && stop);
    MIRA_CHECK(late.value().wait_for(3s) == std::future_status::ready);
    const auto discarded = late.value().get();
    MIRA_CHECK(discarded && discarded.value().outcome == ConversationOutcome::Cancelled);

    MIRA_CHECK(runtime.accept_external_agent_message({"m-next", "continue"}));
    const auto resumed = runtime.advance_outward_agent("m-next");
    MIRA_CHECK(resumed);
    MIRA_CHECK(resumed.value().wait_for(3s) == std::future_status::ready);
    const auto resumed_result = resumed.value().get();
    MIRA_CHECK(resumed_result &&
              resumed_result.value().outcome == ConversationOutcome::Answered);

    MIRA_CHECK(runtime.close_agent_role_runtime(3s));
    const auto after_close = runtime.advance_outward_agent("m-next");
    MIRA_CHECK(!after_close && after_close.error().code == ErrorCode::InvalidState);
    MIRA_CHECK(runtime.finish_shutdown().clean);
    return 0;
}

int role_worker_reuse_and_real_executor_rejection() {
    mira::testing::ConversationFixture fixture;
    fixture.use_provider({text_response("first"), text_response("second"),
                          text_response("decision"), text_response("unrecorded")});
    auto log = std::make_shared<mira::testing::SubagentTestLog>();
    AgentRoleRuntime owner(fixture.executor_, fixture.runtime_, role_config(fixture, log));
    const auto initial = fixture.executor_.get_blocking_io_worker_list().size();
    MIRA_CHECK(owner.accept_external({"a", "expired-only"}));
    OperationContext expired;
    expired.deadline = std::chrono::steady_clock::now();
    const auto timed_out = owner.advance_outward("a", expired);
    MIRA_CHECK(timed_out && timed_out.value().wait_for(3s) == std::future_status::ready);
    const auto result = timed_out.value().get();
    MIRA_CHECK(result && result.value().outcome == ConversationOutcome::Failed);
    MIRA_CHECK(fixture.provider_->requests().empty());
    for (const auto *id : {"b", "c"}) {
        MIRA_CHECK(owner.accept_external({id, "current"}));
        const auto next = owner.advance_outward(id);
        MIRA_CHECK(next && next.value().wait_for(3s) == std::future_status::ready);
        const auto answer = next.value().get();
        MIRA_CHECK(answer && answer.value().outcome == ConversationOutcome::Answered);
        MIRA_CHECK(fixture.executor_.get_blocking_io_worker_list().size() == initial + 1);
    }
    MIRA_CHECK(fixture.provider_->request_text(0).find("expired-only") == std::string::npos);
    MIRA_CHECK(log->count("UserMessageInjected") == 2);
    MIRA_CHECK(owner.close(3s));

    // stop() joins but does not unregister. A second owner claiming the same
    // runtime/role on the same Executor must actually be refused by Kairo.
    auto other_log = std::make_shared<mira::testing::SubagentTestLog>();
    AgentRoleRuntime other(fixture.executor_, fixture.runtime_, role_config(fixture, other_log));
    MIRA_CHECK(other.accept_external({"b", "rejected-only"}));
    for (int attempt = 0; attempt < 2; ++attempt) {
        const auto refused = other.advance_outward("b");
        MIRA_CHECK(!refused && refused.error().code == ErrorCode::ResourceExhausted);
    }
    MIRA_CHECK(other_log->count("MiraAgentRoleLoopRejected") == 2);
    MIRA_CHECK(other_log->count("MiraAgentRoleLoopSettled") == 0);
    MIRA_CHECK(other_log->count("UserMessageInjected") == 0);
    MIRA_CHECK(fixture.provider_->requests().size() == 2);
    MIRA_CHECK(other.offer_to_decision({"b", "decision-only"}));
    const auto decision = other.advance_decision("b");
    MIRA_CHECK(decision && decision.value().wait_for(3s) == std::future_status::ready);
    const auto answer = decision.value().get();
    MIRA_CHECK(answer && answer.value().answer == "decision");
    MIRA_CHECK(fixture.provider_->request_text(2).find("rejected-only") == std::string::npos);
    other_log->on_append = [](const AppendRequest &request) {
        if (request.payload.type == "MiraAgentRoleLoopSettled")
            throw std::runtime_error("settlement store unavailable");
    };
    MIRA_CHECK(other.offer_to_decision({"d", "another decision"}));
    const auto failed = other.advance_decision("d");
    MIRA_CHECK(failed && failed.value().wait_for(3s) == std::future_status::ready);
    const auto error = failed.value().get();
    MIRA_CHECK(!error && error.error().code == ErrorCode::Internal);
    MIRA_CHECK(other.close(3s));
    return 0;
}

struct LateAction {
    std::promise<void> entered, release;
    int executions = 0;

    int install(mira::testing::ConversationFixture &fixture) {
        auto tool = fixture.echo_spec();
        tool.tool_id = ToolId::generate();
        tool.wire_name = "record_action";
        tool.has_side_effects = true;
        auto resume = release.get_future().share();
        MIRA_CHECK(fixture.registry_->register_tool(
            tool, [this, resume](const JsonValue &, const OperationContext &) {
                ++executions;
                if (executions == 1)
                    entered.set_value();
                (void)resume.wait_for(5s); // Deliberately return success after cancellation.
                return JsonValue(std::string("late-receipt"));
            }));
        auto batch = mira::testing::tool_call_response(tool, R"({"message":"one"})");
        batch.output.push_back(
            mira::testing::tool_call_response(tool, R"({"message":"two"})", "call-2")
                .output.front());
        fixture.use_provider({batch, text_response("fresh answer")});
        return 0;
    }
};

int late_tool_receipt_preserves_execution_without_resuming(bool closing) {
    LateAction action;
    mira::testing::ConversationFixture fixture;
    MIRA_CHECK(action.install(fixture) == 0);
    MiraRuntime runtime;
    MIRA_CHECK(runtime.initialize());
    auto log = std::make_shared<mira::testing::SubagentTestLog>();
    MIRA_CHECK(runtime.configure_agent_role_runtime(role_config(fixture, log)));
    MIRA_CHECK(runtime.accept_external_agent_message({"action", "run action"}));
    const auto turn = runtime.advance_outward_agent("action");
    const bool started =
        turn && action.entered.get_future().wait_for(3s) == std::future_status::ready;
    const auto busy = runtime.advance_outward_agent("action");
    const auto stop =
        closing ? runtime.close_agent_role_runtime(0ms) : runtime.cancel_agent_role_turns();
    action.release.set_value();
    MIRA_CHECK(started && !busy && busy.error().code == ErrorCode::AlreadyExists);
    if (closing)
        MIRA_CHECK(!stop && stop.error().code == ErrorCode::DeadlineExceeded);
    else
        MIRA_CHECK(stop);
    MIRA_CHECK(turn.value().wait_for(3s) == std::future_status::ready);
    const auto result = turn.value().get();
    MIRA_CHECK(result && result.value().outcome == ConversationOutcome::Cancelled);
    MIRA_CHECK(result.value().answer.empty() && result.value().tool_executions == 1);
    MIRA_CHECK(action.executions == 1 && log->count("ToolExecuted") == 1);
    MIRA_CHECK(log->count("MiraAgentRoleLoopSettled") == 1);
    MIRA_CHECK(fixture.provider_->requests().size() == 1);
    if (closing) {
        MIRA_CHECK(runtime.close_agent_role_runtime(3s));
        MIRA_CHECK(!runtime.advance_outward_agent("action"));
        MIRA_CHECK(runtime.finish_shutdown().clean);
        return 0;
    }
    MIRA_CHECK(runtime.accept_external_agent_message({"fresh", "new input"}));
    const auto next = runtime.advance_outward_agent("fresh");
    MIRA_CHECK(next && next.value().wait_for(3s) == std::future_status::ready);
    const auto answer = next.value().get();
    MIRA_CHECK(answer && answer.value().answer == "fresh answer");
    MIRA_CHECK(action.executions == 1 && fixture.provider_->requests().size() == 2);
    const auto requests = fixture.provider_->requests();
    for (const auto &item : requests.back().input)
        for (const auto &part : item.content)
            MIRA_CHECK(!std::holds_alternative<ToolResultPart>(part));
    MIRA_CHECK(runtime.finish_shutdown().clean);
    return 0;
}

int decision_does_not_wait_for_or_own_task_actions(bool cancel_task) {
    LateAction action;
    std::atomic<bool> cancelled{false};
    DecisionRun run;
    MIRA_CHECK(action.install(run.task) == 0);
    MIRA_CHECK(run.wire({create_task_call(), text_response("started")}) == 0);
    OperationContext context;
    context.cancellation_requested = [&] { return cancelled.load(); };
    MIRA_CHECK(run.decide("start", context) == 0);
    const auto id = run.created();
    MIRA_CHECK(id && action.entered.get_future().wait_for(3s) == std::future_status::ready);
    MIRA_CHECK(run.log->count("SubagentParentSettled") == 0);
    cancelled.store(true);
    MIRA_CHECK(run.runtime.close_agent_role_runtime(3s));
    if (cancel_task) {
        const auto cancel = run.runtime.cancel_task(*id);
        MIRA_CHECK(cancel);
        const auto settled = cancel.value().outcome(3s);
        MIRA_CHECK(settled && settled.value().task &&
                   settled.value().task->state == TaskState::Cancelled);
    }
    action.release.set_value();
    MIRA_CHECK(run.log->wait("SubagentParentSettled"));
    MIRA_CHECK(run.runtime.close_task_agent_runtime(3s));
    MIRA_CHECK(run.outcome(*id) == (cancel_task ? "Cancelled" : "Answered"));
    const auto after = run.runtime.task_snapshot(*id);
    MIRA_CHECK(after &&
               after.value().state == (cancel_task ? TaskState::Cancelled : TaskState::Observing));
    MIRA_CHECK(run.task.provider_->requests().size() == (cancel_task ? 1 : 2));
    MIRA_CHECK(action.executions == (cancel_task ? 1 : 2));
    // One decision tool receipt in addition to the task actions, including late effects.
    MIRA_CHECK(run.log->count("ToolExecuted") == (cancel_task ? 2 : 3));
    MIRA_CHECK(run.runtime.agent_role_context(AgentRole::Decision).message_count == 1);
    MIRA_CHECK(run.runtime.finish_shutdown().clean);
    return 0;
}

int idle_task_resumes_with_the_same_work() {
    std::atomic<bool> exposed = false;
    DecisionRun run;
    run.log->on_append = [&](const AppendRequest &event) {
        if (event.payload.data.find("second price") != std::string::npos)
            exposed = true;
    };
    run.task.use_provider(
        {mira::testing::tool_call_response(run.task.echo_spec(), R"({"message":"first quote"})"),
         text_response("waiting for second quote"), text_response("new summary"),
         text_response("final check")});
    MIRA_CHECK(run.wire({create_task_call(), text_response("started")}) == 0);
    MIRA_CHECK(run.decide("create") == 0);
    const auto id = run.created();
    MIRA_CHECK(id && run.log->wait("SubagentParentSettled"));
    const auto before = run.runtime.task_snapshot(*id);
    MIRA_CHECK(before && before.value().state == TaskState::Observing);
    run.log->fail_on("SubagentParentStarting");
    MIRA_CHECK(run.send(*id, "rejected-only", AgentRole::Decision, false) == 0);
    run.log->fail_on("");
    MIRA_CHECK(run.send(*id, "second price", AgentRole::Outward) == 0);
    MIRA_CHECK(run.log->wait("SubagentParentSettled", 2));
    MIRA_CHECK(run.send(*id, "check the second one") == 0);
    MIRA_CHECK(run.log->wait("SubagentParentSettled", 3));
    const auto after = run.runtime.task_snapshot(*id);
    MIRA_CHECK(after && after.value().session_id == before.value().session_id &&
               after.value().epoch == before.value().epoch &&
               after.value().control_sequence == before.value().control_sequence &&
               after.value().admission_operation == before.value().admission_operation &&
               !after.value().terminal_outcome && !after.value().completion_evidence);
    const auto requests = run.task.provider_->requests();
    MIRA_CHECK(requests.size() == 4 && run.task.seen_arguments().size() == 1);
    for (const auto &request : requests) {
        MIRA_CHECK(request.task_id == *id && request.task_epoch == before.value().epoch);
        MIRA_CHECK(validate_model_request(request));
    }
    const auto text = run.task.provider_->request_text(3);
    MIRA_CHECK(text.find("Request: Review the release") != std::string::npos);
    MIRA_CHECK(text.find("Task constraint: Keep the originals") != std::string::npos);
    MIRA_CHECK(text.find("rejected-only") == std::string::npos);
    std::size_t position = 0;
    for (const auto *part :
         {"waiting for second quote", "second price", "new summary", "check the second one"}) {
        const auto next = text.find(part);
        MIRA_CHECK(next != std::string::npos && next > position && next == text.rfind(part));
        position = next;
    }
    MIRA_CHECK(text.find(R"("sender":"outward")") != std::string::npos);
    MIRA_CHECK(text.find(R"("sender":"decision")") != std::string::npos);
    int receipts = 0;
    for (const auto &item : requests.back().input)
        for (const auto &part : item.content)
            if (const auto *receipt = std::get_if<ToolResultPart>(&part)) {
                MIRA_CHECK(to_json_string(receipt->result).find("first quote") !=
                           std::string::npos);
                ++receipts;
            }
    MIRA_CHECK(receipts == 1);
    EventQuery query;
    query.session_id = run.session;
    const auto page = run.log->read(query);
    MIRA_CHECK(page);
    std::set<std::string> executions;
    for (const auto &event : page.value().events) {
        if (event.payload.type != "SubagentParentSettled")
            continue;
        const auto detail = parse_json(event.payload.data);
        MIRA_CHECK(detail && event.task_id == *id);
        executions.insert(*detail.value().find("parent_execution_id")->as_string());
    }
    MIRA_CHECK(executions.size() == 3);
    MIRA_CHECK(!exposed && run.log->count("RoleMessageInjected") == 2);
    const auto cancel = run.runtime.cancel_task(*id);
    MIRA_CHECK(cancel && cancel.value().outcome(3s));
    MIRA_CHECK(run.send(*id, "late", AgentRole::Decision, false) == 0);
    MIRA_CHECK(run.send(TaskId::generate(), "unknown", AgentRole::Outward, false) == 0);
    MIRA_CHECK(run.runtime.task_snapshot(*id).value().state == TaskState::Cancelled);
    MIRA_CHECK(run.task.provider_->requests().size() == 4);
    MIRA_CHECK(run.runtime.finish_shutdown().clean);
    return 0;
}

int messages_wait_for_the_selected_tool_batch() {
    LateAction action;
    DecisionRun run;
    MIRA_CHECK(action.install(run.task) == 0);
    MIRA_CHECK(run.wire({create_task_call(), text_response("started")}) == 0);
    MIRA_CHECK(run.decide("create") == 0);
    const auto id = run.created();
    MIRA_CHECK(id && action.entered.get_future().wait_for(3s) == std::future_status::ready);
    MIRA_CHECK(run.send(*id, "first update") == 0);
    MIRA_CHECK(run.send(*id, "second update", AgentRole::Outward) == 0);
    action.release.set_value();
    MIRA_CHECK(run.log->wait("SubagentParentSettled"));
    const auto requests = run.task.provider_->requests();
    MIRA_CHECK(requests.size() == 2 && action.executions == 2);
    MIRA_CHECK(run.log->count("ToolSkipped") == 0 && run.log->count("SubagentParentStarting") == 1);
    int receipts = 0, messages = 0;
    for (const auto &item : requests.back().input)
        for (const auto &part : item.content) {
            if (std::holds_alternative<ToolResultPart>(part))
                ++receipts;
            if (item.provenance.source == "mira.role.message.v1") {
                MIRA_CHECK(receipts == 2);
                const auto &text = std::get<TextPart>(part).text;
                MIRA_CHECK(text.find(messages == 0 ? "first update" : "second update") !=
                           std::string::npos);
                ++messages;
            }
        }
    MIRA_CHECK(messages == 2 && run.runtime.finish_shutdown().clean);
    return 0;
}

int message_during_output_preserves_the_answer(bool settling) {
    std::promise<void> entered, release;
    DecisionRun run;
    run.task.use_provider({text_response("first finding"), text_response("after update")});
    auto block = [&, ready = release.get_future().share()] {
        entered.set_value();
        (void)ready.wait_for(5s);
    };
    if (settling) {
        // Block after the last answer, while the sender has a separate event store.
        run.log->on_append = [block, first = true](const AppendRequest &request) mutable {
            if (first && request.payload.type == "ConversationSettled") {
                first = false;
                block();
            }
        };
    } else {
        run.task.provider_->on_after_response(0, block);
    }
    MIRA_CHECK(run.wire({create_task_call(), text_response("started")}, true,
                        std::make_shared<MemoryEventStore>()) == 0);
    MIRA_CHECK(run.decide("create") == 0);
    const auto id = run.created();
    MIRA_CHECK(id && entered.get_future().wait_for(3s) == std::future_status::ready);
    const auto count = settling ? 1U : ConversationLoopConfig{}.max_pending_user_messages;
    for (std::size_t i = 0; i < count; ++i)
        MIRA_CHECK(run.send(*id, "incoming update " + std::to_string(i) + ".") == 0);
    if (!settling)
        MIRA_CHECK(run.send(*id, "overflow", AgentRole::Decision, false) == 0);
    release.set_value();
    MIRA_CHECK(run.log->wait("SubagentParentSettled"));
    MIRA_CHECK(run.task.provider_->requests().size() == 2);
    const auto text = run.task.provider_->request_text(1);
    auto previous = text.find("first finding");
    for (std::size_t i = 0; i < count; ++i) {
        const auto message = "incoming update " + std::to_string(i) + ".";
        const auto next = text.find(message);
        MIRA_CHECK(previous < next && next != std::string::npos && next == text.rfind(message));
        previous = next;
    }
    MIRA_CHECK(text.find("overflow") == std::string::npos);
    MIRA_CHECK(run.log->count("SubagentParentStarting") == 1);
    MIRA_CHECK(run.runtime.finish_shutdown().clean);
    return 0;
}

int duplicate_claim_is_rejected_by_runtime() {
    mira::testing::ConversationFixture fixture;
    fixture.use_provider({text_response("one answer")});
    mira::testing::AdmittedTask task(fixture);
    auto log = std::make_shared<mira::testing::SubagentTestLog>();
    auto artifacts = std::make_shared<MemoryArtifactStore>();
    SubagentCoordinator owner(fixture.executor_, task.snapshot, log, artifacts, fixture.runtime_);
    SubagentCoordinator other(fixture.executor_, task.snapshot, log, artifacts, fixture.runtime_);
    const auto started = task.start(owner);
    MIRA_CHECK(started && started.value().wait_for(3s) == std::future_status::ready);
    MIRA_CHECK(started.value().get());
    const auto workers = fixture.executor_.get_blocking_io_worker_list();
    const auto worker = std::ranges::find_if(
        workers, [](const auto &name) { return name.starts_with("mira-parent-"); });
    MIRA_CHECK(worker != workers.end());
    const auto until = std::chrono::steady_clock::now() + 3s;
    auto status = fixture.executor_.get_blocking_io_worker_status(*worker);
    while (status.is_running && std::chrono::steady_clock::now() < until) {
        std::this_thread::yield();
        status = fixture.executor_.get_blocking_io_worker_status(*worker);
    }
    MIRA_CHECK(!status.is_running &&
               status.stop_reason == kairo::BlockingIoStopReason::WorkerReturned);
    const auto duplicate = task.start(other);
    MIRA_CHECK(!duplicate && duplicate.error().code == ErrorCode::InvalidState);
    MIRA_CHECK(fixture.provider_->requests().size() == 1);
    MIRA_CHECK(owner.close(3s) && other.close(3s));
    return 0;
}
} // namespace

int main() {
    if (const auto result = interaction_entry_does_not_activate_task_agent(); result != 0)
        return result;
    if (const auto result = only_a_decision_tool_call_creates_work(); result != 0)
        return result;
    if (const auto result = cancellation_during_parent_settlement_discards_answer(); result != 0)
        return result;
    if (const auto result = cancelled_decision_does_not_create_late_work(); result != 0)
        return result;
    if (const auto result = creation_rejection_is_not_a_start_receipt(); result != 0)
        return result;
    if (const auto result = task_failure_is_independent_of_decision_inbox(); result != 0)
        return result;
    if (const auto result = role_turns_are_explicit_and_share_conversation_loop(); result != 0)
        return result;
    if (const auto result = role_turn_cancel_discards_late_answers_without_closing(); result != 0)
        return result;
    if (const auto result = role_worker_reuse_and_real_executor_rejection(); result != 0)
        return result;
    for (bool closing : {false, true})
        if (const auto result = late_tool_receipt_preserves_execution_without_resuming(closing);
            result != 0)
            return result;
    for (bool cancel : {false, true})
        if (const auto result = decision_does_not_wait_for_or_own_task_actions(cancel); result != 0)
            return result;
    if (const auto result = idle_task_resumes_with_the_same_work(); result != 0)
        return result;
    if (const auto result = messages_wait_for_the_selected_tool_batch(); result != 0)
        return result;
    for (bool settling : {false, true})
        if (const auto result = message_during_output_preserves_the_answer(settling); result != 0)
            return result;
    return duplicate_claim_is_rejected_by_runtime();
}

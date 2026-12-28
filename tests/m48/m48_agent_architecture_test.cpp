#include "support/m36_support.hpp"
#include "support/subagent_test_support.hpp"
#include "support/test.hpp"

#include <mira/adapters/simulator/simulator_environment.hpp>
#include <mira/commitment_service.hpp>
#include <mira/context_retrieval.hpp>
#include <mira/runtime.hpp>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {
using namespace mira;
using namespace std::chrono_literals;
using mira::testing::SubagentProbe;
using mira::testing::SubagentProbeProvider;
using mira::testing::SubagentTestLog;
using mira::testing::text_response;

class StaticContextRetriever final : public IContextRetriever {
  public:
    explicit StaticContextRetriever(std::vector<ContextCandidate> candidates)
        : candidates_(std::move(candidates)) {}

    Result<ContextRetrievalResult> retrieve(const ContextQuery &query,
                                            const RetrievalBudget &) override {
        const std::lock_guard lock(mutex_);
        queries.push_back(query);
        ContextRetrievalResult result;
        result.candidates = candidates_;
        return result;
    }

    std::vector<ContextQuery> recorded_queries() const {
        const std::lock_guard lock(mutex_);
        return queries;
    }

  private:
    std::vector<ContextCandidate> candidates_;
    mutable std::mutex mutex_;
    std::vector<ContextQuery> queries;
};

ContextCandidate context_candidate(std::string text, std::uint64_t sequence) {
    ContextCandidate candidate;
    candidate.asset_id = ContextAssetId::generate();
    candidate.kind = ContextAssetKind::WorkflowEpisode;
    candidate.text = std::move(text);
    candidate.through_event_sequence = sequence;
    return candidate;
}

BuiltinToolSpec tool_spec(std::string wire_name) {
    BuiltinToolSpec tool;
    tool.wire_name = std::move(wire_name);
    return tool;
}

ModelResponse context_remove_call(std::string context_id,
                                  std::string call_id = OperationId::generate().to_string()) {
    const auto arguments = to_json_string(
        JsonValue{JsonValue::Object{{"context_id", std::move(context_id)}}});
    return mira::testing::tool_call_response(tool_spec("context_remove"), arguments, call_id);
}

class RoleProvider final : public IModelProvider {
  public:
    RoleProvider(ModelProfile profile, std::shared_ptr<SubagentProbe> outward,
                 std::shared_ptr<SubagentProbe> decision)
        : profile_(std::move(profile)), outward_(std::move(outward)),
          decision_(std::move(decision)), outward_provider_(profile_, outward_),
          decision_provider_(profile_, decision_) {}

    const ModelProfile &profile() const override { return profile_; }

    Result<ModelResponse> infer(const ModelRequest &request, const OperationContext &context,
                                const ProviderInferOptions &options) override {
        bool outward = false;
        for (const auto &item : request.input) {
            for (const auto &part : item.content) {
                if (const auto *text = std::get_if<TextPart>(&part)) {
                    if (text->text.find("Mira: outward agent.") != std::string::npos)
                        outward = true;
                    if (text->text.find("Mira: decision agent.") != std::string::npos)
                        outward = false;
                }
            }
        }
        return (outward ? static_cast<IModelProvider &>(outward_provider_)
                        : static_cast<IModelProvider &>(decision_provider_))
            .infer(request, context, options);
    }

  private:
    ModelProfile profile_;
    std::shared_ptr<SubagentProbe> outward_;
    std::shared_ptr<SubagentProbe> decision_;
    SubagentProbeProvider outward_provider_;
    SubagentProbeProvider decision_provider_;
};

ModelResponse send_message_call(std::string recipient, std::string content,
                                std::string call_id = OperationId::generate().to_string()) {
    const auto arguments = to_json_string(JsonValue{
        JsonValue::Object{{"recipient", std::move(recipient)}, {"content", std::move(content)}}});
    return mira::testing::tool_call_response(tool_spec("send_message"), arguments, call_id);
}

ModelResponse publish_external_call(std::string destination, std::string content,
                                    std::string call_id = OperationId::generate().to_string()) {
    const auto arguments = to_json_string(JsonValue{JsonValue::Object{
        {"destination", std::move(destination)}, {"content", std::move(content)}}});
    return mira::testing::tool_call_response(tool_spec("publish_external"), arguments, call_id);
}

ModelResponse send_message_call_at(std::string recipient, std::string content,
                                   WallTimePoint send_at,
                                   std::string call_id = OperationId::generate().to_string()) {
    const auto nanos = std::chrono::duration_cast<std::chrono::nanoseconds>(
                           send_at.time_since_epoch())
                           .count();
    const auto arguments = to_json_string(JsonValue{JsonValue::Object{
        {"recipient", std::move(recipient)},
        {"content", std::move(content)},
        {"send_at_unix_nanos", nanos}}});
    return mira::testing::tool_call_response(tool_spec("send_message"), arguments, call_id);
}

ModelResponse create_task_call(std::string goal = "Review the release") {
    const auto args = to_json_string(
        JsonValue::Object{{"goal", std::move(goal)}, {"constraints", JsonValue::Array{}}});
    return mira::testing::tool_call_response(tool_spec("create_task"), args,
                                             OperationId::generate().to_string());
}

ModelResponse commitment_tool_call(std::string wire_name, std::string arguments,
                                   std::string call_id = OperationId::generate().to_string()) {
    return mira::testing::tool_call_response(tool_spec(std::move(wire_name)),
                                             std::move(arguments), std::move(call_id));
}

std::string request_text(const ModelRequest &request) {
    std::string result;
    for (const auto &item : request.input) {
        for (const auto &part : item.content) {
            if (const auto *text = std::get_if<TextPart>(&part)) {
                result += text->text;
                result += '\n';
            }
        }
    }
    return result;
}

struct RoleFixture final {
    mira::testing::ConversationFixture model;
    std::shared_ptr<SubagentProbe> outward = std::make_shared<SubagentProbe>();
    std::shared_ptr<SubagentProbe> decision = std::make_shared<SubagentProbe>();
    std::shared_ptr<SubagentProbe> task = std::make_shared<SubagentProbe>();
    std::shared_ptr<SubagentTestLog> roles_log;
    PrincipalContext principal;
    std::unique_ptr<MiraRuntime> runtime = std::make_unique<MiraRuntime>();

    explicit RoleFixture(std::shared_ptr<SubagentTestLog> shared_log = {},
                         std::optional<RuntimeId> stable_runtime_id = {})
        : roles_log(shared_log ? std::move(shared_log) : std::make_shared<SubagentTestLog>()) {
        if (stable_runtime_id) {
            RuntimeConfig config;
            config.stable_runtime_id = *stable_runtime_id;
            runtime = std::make_unique<MiraRuntime>(config);
        }
    }

    Result<void> configure(bool with_tasks = false, std::shared_ptr<IEventStore> task_events = {},
                           std::shared_ptr<IContextRetriever> context_retriever = {},
                           std::shared_ptr<ICommitmentService> commitments = {},
                           ExternalPublisher external_publisher = {}) {
        const auto initialized = runtime->initialize(
            std::make_shared<adapters::simulator::SimulatorEnvironment>(), 3s, principal);
        if (!initialized)
            return initialized.error();

        outward->resolve_tool_names = true;
        decision->resolve_tool_names = true;
        AgentRoleRuntimeConfig roles(roles_log);
        if (!principal.tenant_id.is_nil()) {
            roles.loop.memory_time_window = 1ms;
            roles.loop.memory_time_scan_interval = 50ms;
        }
        roles.loop.router = model.router_;
        roles.loop.providers = {std::make_shared<RoleProvider>(*model.profile_, outward, decision)};
        roles.loop.profile = model.profile_->id;
        roles.loop.tools = model.registry_;
        roles.loop.context_retriever = std::move(context_retriever);
        roles.loop.external_publisher = std::move(external_publisher);
        roles.commitments = std::move(commitments);
        if (auto configured = runtime->configure_agent_role_runtime(std::move(roles)); !configured)
            return configured.error();

        if (with_tasks) {
            if (!task_events)
                task_events = std::make_shared<SubagentTestLog>();
            task->resolve_tool_names = true;
            if (task->script.empty())
                task->script = {text_response(R"({"action":"done","reason":"task verified"})")};
            TaskAgentRuntimeConfig tasks;
            tasks.router = model.router_;
            tasks.providers = {std::make_shared<SubagentProbeProvider>(*model.profile_, task)};
            tasks.profile = model.profile_->id;
            tasks.tools = model.registry_;
            tasks.events = std::move(task_events);
            tasks.artifacts = std::make_shared<MemoryArtifactStore>();
            tasks.verifier_factory = [](const TaskSnapshot &) -> Result<std::shared_ptr<ILoopVerifier>> {
                return std::shared_ptr<ILoopVerifier>(std::make_shared<ModelDoneVerifier>());
            };
            if (auto configured = runtime->configure_task_agent_runtime(std::move(tasks));
                !configured)
                return configured.error();
        }
        return {};
    }

    ~RoleFixture() {
        if (runtime)
            (void)runtime->finish_shutdown();
    }
};

class FakeCommitmentService final : public ICommitmentService {
  public:
    std::vector<CommitmentSnapshot> records{{"commitment-1", 1,
                                             CommitmentLifecycleState::Pending,
                                             "send the report", std::nullopt, std::nullopt}};
    int list_calls = 0;
    int due_calls = 0;
    int notify_calls = 0;
    int adjust_calls = 0;
    int settle_calls = 0;
    std::map<std::string, EventId> notification_evidence;
    CommitmentLifecycleState last_settlement = CommitmentLifecycleState::Pending;

    Result<std::vector<CommitmentSnapshot>> list(const OperationContext &) const override {
        ++const_cast<FakeCommitmentService *>(this)->list_calls;
        return records;
    }

    Result<std::vector<CommitmentSnapshot>> due(WallTimePoint cutoff,
                                                const OperationContext &) const override {
        ++const_cast<FakeCommitmentService *>(this)->due_calls;
        std::vector<CommitmentSnapshot> result;
        for (const auto &record : records) {
            if (record.state == CommitmentLifecycleState::Pending && record.due_at &&
                *record.due_at <= cutoff)
                result.push_back(record);
        }
        return result;
    }

    Result<CommitmentDueNotificationReceipt>
    notify_due(std::string id, std::uint64_t, WallTimePoint, EventId evidence,
               WallTimePoint notified_at, const OperationContext &) override {
        ++notify_calls;
        const auto found = notification_evidence.find(id);
        if (found != notification_evidence.end())
            return CommitmentDueNotificationReceipt{records.front(), found->second, notified_at, true};
        notification_evidence.emplace(id, evidence);
        for (const auto &record : records)
            if (record.id == id)
                return CommitmentDueNotificationReceipt{record, evidence, notified_at, false};
        return failure(ErrorCode::NotFound, "commitment not found");
    }

    Result<CommitmentMutationReceipt> adjust(const CommitmentAdjustment &adjustment,
                                             EventId evidence,
                                             const OperationContext &) override {
        ++adjust_calls;
        for (auto &record : records) {
            if (record.id != adjustment.id)
                continue;
            if (record.revision != adjustment.expected_revision)
                return failure(ErrorCode::InvalidState, "commitment revision conflict");
            if (adjustment.title)
                record.title = *adjustment.title;
            if (adjustment.due_at)
                record.due_at = *adjustment.due_at;
            if (adjustment.expires_at)
                record.expires_at = *adjustment.expires_at;
            ++record.revision;
            return CommitmentMutationReceipt{record, evidence};
        }
        return failure(ErrorCode::NotFound, "commitment not found");
    }

    Result<CommitmentMutationReceipt> settle(std::string id, std::uint64_t expected_revision,
                                             CommitmentLifecycleState state, EventId evidence,
                                             const OperationContext &) override {
        ++settle_calls;
        for (auto &record : records) {
            if (record.id != id)
                continue;
            if (record.revision != expected_revision)
                return failure(ErrorCode::InvalidState, "commitment revision conflict");
            record.state = state;
            ++record.revision;
            last_settlement = state;
            return CommitmentMutationReceipt{record, evidence};
        }
        return failure(ErrorCode::NotFound, "commitment not found");
    }

  private:
    static Error failure(ErrorCode code, std::string message) {
        Error error;
        error.code = code;
        error.domain = "test.commitment_service";
        error.safe_message = std::move(message);
        return error;
    }
};

int outward_text_does_not_publish_implicitly() {
    RoleFixture fixture;
    std::vector<ExternalPublicationRequest> publications;
    fixture.outward->script = {text_response("ordinary internal answer")};
    const auto publisher = [&publications](const ExternalPublicationRequest &request,
                                           const OperationContext &) -> Result<JsonValue> {
        publications.push_back(request);
        return JsonValue{JsonValue::Object{{"state", "delivered"}}};
    };
    MIRA_CHECK(fixture.configure(false, {}, {}, {}, publisher));
    MIRA_CHECK(fixture.runtime->accept_external_agent_message({"text-only-1", "say hello"}));
    MIRA_CHECK(fixture.roles_log->wait("MiraAgentRoleLoopSettled"));
    MIRA_CHECK(publications.empty());
    return 0;
}

int outward_publishes_only_through_explicit_tool() {
    RoleFixture fixture;
    std::vector<ExternalPublicationRequest> publications;
    fixture.outward->script = {publish_external_call("contact-1", "hello from Mira"),
                               text_response("published")};
    fixture.decision->script = {text_response("decision idle")};
    const auto publisher = [&publications](const ExternalPublicationRequest &request,
                                           const OperationContext &) -> Result<JsonValue> {
        publications.push_back(request);
        return JsonValue{JsonValue::Object{{"state", "delivered"}}};
    };
    MIRA_CHECK(fixture.configure(false, {}, {}, {}, publisher));
    MIRA_CHECK(fixture.runtime->accept_external_agent_message({"publish-1", "please answer"}));
    MIRA_CHECK(fixture.roles_log->wait("MiraAgentRoleLoopSettled"));
    MIRA_CHECK(publications.size() == 1);
    MIRA_CHECK(publications.front().destination == "contact-1");
    MIRA_CHECK(publications.front().content == "hello from Mira");
    const auto requests = fixture.outward->recorded();
    MIRA_CHECK(!requests.empty());
    MIRA_CHECK(std::ranges::any_of(requests.front().tools, [](const auto &tool) {
        return tool.wire_name == "publish_external" && tool.has_side_effects;
    }));
    return 0;
}

int outward_publication_failure_reaches_memory(ErrorCode code) {
    mira::testing::MemoryAgentFixture memory;
    std::size_t attempts = 0;
    std::vector<std::string> tool_summaries;
    std::string tool_event;
    std::string speech_event;
    RoleFixture fixture;
    fixture.principal = memory.principal;
    fixture.outward->script = {publish_external_call("contact-1", "private publication"),
                               text_response("delivery was not confirmed")};
    const auto publisher = [&](const ExternalPublicationRequest &,
                               const OperationContext &) -> Result<JsonValue> {
        ++attempts;
        Error error;
        error.code = code;
        error.domain = "mira.test.publisher";
        // Identical descriptions: only the executor's code distinguishes the outcomes.
        error.safe_message = "channel did not confirm delivery";
        return error;
    };
    MIRA_CHECK(fixture.configure(false, {}, {}, {}, publisher));
    MemoryAgentRuntimeConfig config;
    config.memory = memory.memory;
    config.events = fixture.roles_log;
    config.processor = [&](const MemoryAgentInput &input,
                           const OperationContext &) -> Result<MemoryAgentProposal> {
        if (input.mode == MemoryAgentMode::Record) {
            for (const auto &entry : input.experiences)
                if (entry.kind == BehaviorExperienceKind::Tool)
                    tool_summaries.push_back(entry.summary);
            for (const auto &event : input.events) {
                if (event.payload.type == "ToolExecuted")
                    tool_event = event.payload.data;
                if (event.payload.type == "AssistantSpeech" && speech_event.empty())
                    speech_event = event.payload.data;
            }
        }
        return MemoryAgentProposal{};
    };
    MIRA_CHECK(fixture.runtime->configure_memory_agent_service(std::move(config)));
    MIRA_CHECK(fixture.runtime->accept_external_agent_message({"publish-failure-1", "send it"}));
    MIRA_CHECK(fixture.roles_log->wait("MiraAgentRoleMemoryTimeWindowRecorded"));
    MIRA_CHECK(fixture.runtime->finish_shutdown().clean);
    MIRA_CHECK(attempts == 1);
    MIRA_CHECK(fixture.roles_log->count("ToolExecuted") == 1);

    const bool uncertain = code == ErrorCode::ExecutionUncertain;
    MIRA_CHECK(tool_summaries.size() == 1);
    MIRA_CHECK(tool_summaries.front() == (uncertain ? "tool execution uncertain: publish_external"
                                                    : "tool executed (failed): publish_external"));
    const auto event = parse_json(tool_event);
    MIRA_CHECK(event);
    const auto *detail = event.value().find("detail");
    MIRA_CHECK(detail != nullptr);
    const auto *failed = detail->find("failed");
    MIRA_CHECK(failed && failed->as_boolean() == true);
    const auto *flag = detail->find("execution_uncertain");
    MIRA_CHECK(uncertain ? flag && flag->as_boolean() == true : !flag);
    const auto speech = parse_json(speech_event);
    MIRA_CHECK(speech && speech.value().find("detail"));
    const auto *calls = speech.value().find("detail")->find("tool_calls");
    MIRA_CHECK(calls && calls->as_array() && calls->as_array()->size() == 1);
    const auto *status = calls->as_array()->front().find("status");
    MIRA_CHECK(status && status->as_string() &&
               *status->as_string() == (uncertain ? "uncertain" : "failed"));
    for (const auto *payload : {&tool_event, &speech_event}) {
        MIRA_CHECK(payload->find("private publication") == std::string::npos);
        MIRA_CHECK(payload->find("contact-1") == std::string::npos);
        MIRA_CHECK(payload->find("channel did not confirm delivery") == std::string::npos);
    }

    const auto requests = fixture.outward->recorded();
    MIRA_CHECK(requests.size() == 2);
    bool failed_receipt_replayed = false;
    for (const auto &item : requests.back().input)
        for (const auto &part : item.content)
            if (const auto *result = std::get_if<ToolResultPart>(&part)) {
                MIRA_CHECK(result->failed);
                MIRA_CHECK(result->safe_error_summary.starts_with("ExecutionUncertain: ") ==
                           uncertain);
                failed_receipt_replayed = true;
            }
    MIRA_CHECK(failed_receipt_replayed);
    return 0;
}

int publish_external_is_not_available_to_decision_role() {
    RoleFixture fixture;
    fixture.outward->script = {send_message_call("decision", "request review"),
                               text_response("forwarded")};
    fixture.decision->script = {text_response("reviewed")};
    const auto publisher = [](const ExternalPublicationRequest &,
                              const OperationContext &) -> Result<JsonValue> {
        return JsonValue{JsonValue::Object{{"state", "delivered"}}};
    };
    MIRA_CHECK(fixture.configure(false, {}, {}, {}, publisher));
    MIRA_CHECK(fixture.runtime->accept_external_agent_message({"publish-role-1", "start"}));
    MIRA_CHECK(fixture.roles_log->wait("MiraAgentRoleLoopSettled", 2));
    const auto requests = fixture.decision->recorded();
    MIRA_CHECK(!requests.empty());
    MIRA_CHECK(std::ranges::none_of(requests.front().tools, [](const auto &tool) {
        return tool.wire_name == "publish_external";
    }));
    return 0;
}

int external_input_wakes_outward_and_outward_notifies_decision() {
    RoleFixture fixture;
    fixture.outward->script = {send_message_call("decision", "relevant external fact"),
                               text_response("notified decision")};
    fixture.decision->script = {text_response("decision observed")};
    MIRA_CHECK(fixture.configure());

    const auto receipt =
        fixture.runtime->accept_external_agent_message({"external-1", "hello Mira"});
    MIRA_CHECK(receipt && receipt.value().input_id == "external-1" &&
               receipt.value().outward_sequence == 1);
    MIRA_CHECK(fixture.roles_log->wait("MiraAgentRoleLoopSettled", 2));
    MIRA_CHECK(fixture.outward->recorded().size() == 2);
    MIRA_CHECK(fixture.decision->recorded().size() == 1);
    MIRA_CHECK(request_text(fixture.decision->recorded().front()).find("relevant external fact") !=
               std::string::npos);
    return 0;
}

int role_messages_use_one_path_in_both_directions() {
    RoleFixture fixture;
    fixture.outward->script = {send_message_call("decision", "first fact"),
                               text_response("outward received decision")};
    fixture.decision->script = {send_message_call("outward", "approved action"),
                                text_response("decision complete")};
    MIRA_CHECK(fixture.configure());
    MIRA_CHECK(fixture.runtime->accept_external_agent_message({"external-2", "start"}));
    MIRA_CHECK(fixture.roles_log->wait("MiraAgentRoleLoopSettled", 3));
    MIRA_CHECK(fixture.outward->recorded().size() >= 3);
    MIRA_CHECK(fixture.decision->recorded().size() >= 2);
    MIRA_CHECK(request_text(fixture.outward->recorded().back()).find("approved action") !=
               std::string::npos);
    MIRA_CHECK(fixture.roles_log->count("MiraAgentRoleMessageOffered") == 3);
    return 0;
}

int decision_role_receives_create_task_only_when_task_service_is_configured() {
    std::string settlement;
    RoleFixture fixture;
    auto task_log = std::make_shared<SubagentTestLog>();
    task_log->on_append = [&](const AppendRequest &event) {
        if (event.payload.type == "MiraTaskAgentSettled")
            settlement = event.payload.data;
    };
    fixture.outward->script = {send_message_call("decision", "please create work"),
                               text_response("requested")};
    fixture.decision->script = {create_task_call("Check Secret=test-value"), text_response("task dispatched")};
    MIRA_CHECK(fixture.configure(true, task_log));
    MIRA_CHECK(fixture.runtime->accept_external_agent_message({"external-3", "start task"}));
    MIRA_CHECK(fixture.roles_log->wait("MiraAgentRoleLoopSettled", 2));
    const auto decision_requests = fixture.decision->recorded();
    MIRA_CHECK(decision_requests.size() >= 2);
    MIRA_CHECK(std::ranges::any_of(decision_requests.front().tools, [](const auto &tool) {
        return tool.wire_name == "create_task" && tool.has_side_effects;
    }));
    MIRA_CHECK(task_log->wait("MiraTaskAgentSettled"));
    const auto data = parse_json(settlement);
    MIRA_CHECK(data && data.value().find("outcome") && !data.value().find("goal"));
    return 0;
}

int settled_task_enters_memory_with_or_without_handoff(bool handoff) {
    mira::testing::MemoryAgentFixture memory;
    std::mutex mutex;
    std::vector<AgentRole> turns;
    std::vector<std::string> task_events;
    std::vector<std::string> task_experiences;
    bool combined_with_outward_turn = false;
    EventId loop_settlement, task_settlement;
    RoleFixture fixture;
    fixture.principal = memory.principal;
    fixture.outward->script = {send_message_call("decision", "create work"), text_response("requested")};
    const std::string goal = handoff ? "Review the changelog" : "Review the release";
    fixture.decision->script = {create_task_call(goal), text_response("created")};
    fixture.task->blocked = true;
    const auto done = text_response(R"({"action":"done","reason":"reviewed"})");
    fixture.task->script = {done, done};
    auto events = fixture.roles_log;
    MIRA_CHECK(fixture.configure(true, events));
    MIRA_CHECK(fixture.runtime->accept_external_agent_message({"start", "review"}));
    MIRA_CHECK(events->wait("MiraAgentRoleLoopSettled", 2));
    MIRA_CHECK(fixture.task->wait_entered());

    // Address the live task using the actual create_task tool receipt.
    const auto requests = fixture.decision->recorded();
    MIRA_CHECK(requests.size() == 2);
    std::string target;
    for (const auto &item : requests.back().input)
        for (const auto &part : item.content)
            if (const auto *receipt = std::get_if<ToolResultPart>(&part))
                if (const auto *id = receipt->result.find("task_id"); id && id->as_string())
                    target = *id->as_string();
    const auto task_id = TaskId::parse(target);
    MIRA_CHECK(task_id);
    if (handoff) {
        {
            const std::lock_guard lock(fixture.outward->mutex);
            fixture.outward->script.push_back(send_message_call(target, "include release notes"));
            fixture.outward->script.push_back(text_response("sent"));
        }
        MIRA_CHECK(fixture.runtime->accept_external_agent_message({"adjust", "update scope"}));
        MIRA_CHECK(events->wait("MiraAgentMessageDelivered", 2));
        MIRA_CHECK(events->wait("MiraAgentRoleLoopSettled", 3));
    }

    MemoryAgentRuntimeConfig config;
    config.memory = memory.memory;
    config.events = events;
    config.processor = [&](const MemoryAgentInput &input,
                           const OperationContext &) -> Result<MemoryAgentProposal> {
        const std::lock_guard lock(mutex);
        const auto before = turns.size();
        MemoryAgentProposal proposal;
        for (std::size_t i = 0; i < input.events.size(); ++i) {
            const auto &event = input.events[i];
            if (event.task_id == task_id && event.payload.type == "MiraTaskAgentSettled") {
                task_settlement = event.event_id;
                const auto data = parse_json(event.payload.data);
                const auto *intent = data ? data.value().find("goal") : nullptr;
                const auto *outcome = data ? data.value().find("outcome") : nullptr;
                if (intent && intent->as_string() && outcome && *outcome == JsonValue{"Completed"})
                    proposal.memories.push_back(
                        {MemoryKind::Episode, {"Completed: " + *intent->as_string(), {i}}});
            }
            if (event.task_id == task_id && event.payload.type == "LoopSettled")
                loop_settlement = event.event_id;
            if (event.payload.type == "MiraAgentRoleLoopSettled")
                turns.push_back(input.work.role);
            if (event.task_id == task_id)
                task_events.push_back(event.payload.type);
        }
        for (const auto &entry : input.experiences)
            if (entry.task == task_id) {
                task_experiences.push_back(entry.event_type);
                if (entry.event_type == "MiraTaskAgentSettled")
                    combined_with_outward_turn =
                        turns.size() > before && input.work.role == AgentRole::Outward;
            }
        return proposal;
    };
    MIRA_CHECK(fixture.runtime->configure_memory_agent_service(std::move(config)));
    if (handoff)
        MIRA_CHECK(events->wait("MiraAgentRoleMemoryDeferred"));
    MIRA_CHECK(events->wait("MiraAgentRoleMemoryTimeWindowRecorded", 2));
    {
        const std::lock_guard lock(mutex);
        MIRA_CHECK(std::ranges::count(turns, AgentRole::Outward) == 1);
        MIRA_CHECK(std::ranges::count(turns, AgentRole::Decision) == 1);
        MIRA_CHECK(task_events.empty());
    }
    fixture.task->release();
    MIRA_CHECK(events->wait("MiraTaskAgentSettled"));
    const auto snapshot = fixture.runtime->task_snapshot(*task_id);
    MIRA_CHECK(snapshot && snapshot.value().state == TaskState::Completed);
    const auto task_requests = fixture.task->recorded();
    MIRA_CHECK(task_requests.size() == (handoff ? 2U : 1U));
    if (handoff)
        MIRA_CHECK(request_text(task_requests.back()).find("include release notes") != std::string::npos);
    MIRA_CHECK(events->wait("MiraAgentRoleMemoryTimeWindowRecorded", 3));
    MIRA_CHECK(fixture.runtime->finish_shutdown().clean);
    MIRA_CHECK(turns.size() == (handoff ? 3U : 2U));
    MIRA_CHECK(!handoff || turns.back() == AgentRole::Outward);
    MIRA_CHECK(combined_with_outward_turn == handoff);
    MIRA_CHECK(events->count("MiraAgentRoleLoopSettled") == turns.size());
    MIRA_CHECK(std::ranges::count(task_events, "UserMessageInjected") == (handoff ? 1 : 0));
    MIRA_CHECK(std::ranges::count(task_experiences, "LoopSettled") == 1);
    MIRA_CHECK(std::ranges::count(task_experiences, "MiraTaskAgentSettled") == 1);
    MemoryQuery query;
    query.scopes = {{MemoryScopeKind::Agent, "mira", memory.principal.tenant_id.to_string()}};
    query.kinds = std::vector{MemoryKind::Episode};
    query.exact_terms = {"task completed"};
    const auto recalled = memory.memory->query(query);
    MIRA_CHECK(recalled && recalled.value().records.size() == 1);
    MIRA_CHECK(recalled.value().records.front().provenance == std::vector<EventId>{loop_settlement});
    MIRA_CHECK(recalled.value().records.front().verification == MemoryVerification::Observed);
    query.exact_terms = {goal};
    const auto summaries = memory.memory->query(query);
    MIRA_CHECK(summaries && summaries.value().records.size() == 1);
    const auto &summary = summaries.value().records.front();
    MIRA_CHECK(summary.verification == MemoryVerification::Unverified);
    MIRA_CHECK(summary.provenance == std::vector<EventId>{task_settlement});
    return 0;
}

int decision_role_uses_the_commitment_service_tools() {
    RoleFixture fixture;
    auto commitments = std::make_shared<FakeCommitmentService>();
    fixture.outward->script = {send_message_call("decision", "review the commitment"),
                               text_response("requested")};
    fixture.decision->script = {
        commitment_tool_call("commitment_list", R"({})"),
        commitment_tool_call("commitment_adjust",
                             R"({"id":"commitment-1","revision":1,"title":"send the revised report"})"),
        commitment_tool_call("commitment_fulfill",
                             R"({"id":"commitment-1","revision":2})"),
        text_response("commitment handled")};
    MIRA_CHECK(fixture.configure(false, {}, {}, commitments));
    MIRA_CHECK(fixture.runtime->accept_external_agent_message({"commitment-1", "handle it"}));
    MIRA_CHECK(fixture.roles_log->wait("MiraAgentRoleLoopSettled", 2));
    MIRA_CHECK(commitments->list_calls >= 1);
    MIRA_CHECK(commitments->adjust_calls == 1);
    MIRA_CHECK(commitments->settle_calls == 1);
    MIRA_CHECK(commitments->last_settlement == CommitmentLifecycleState::Fulfilled);
    MIRA_CHECK(commitments->records.front().title == "send the revised report");
    MIRA_CHECK(commitments->records.front().state == CommitmentLifecycleState::Fulfilled);
    const auto requests = fixture.decision->recorded();
    MIRA_CHECK(!requests.empty());
    MIRA_CHECK(std::ranges::any_of(requests.front().tools, [](const auto &tool) {
        return tool.wire_name == "commitment_list" && !tool.has_side_effects;
    }));
    MIRA_CHECK(std::ranges::any_of(requests.front().tools, [](const auto &tool) {
        return tool.wire_name == "commitment_adjust" && tool.has_side_effects;
    }));
    return 0;
}


int commitment_due_wakes_decision_without_creating_task() {
    RoleFixture fixture;
    auto commitments = std::make_shared<FakeCommitmentService>();
    commitments->records.front().due_at =
        WallTimePoint{std::chrono::system_clock::now().time_since_epoch()} - 100ms;
    fixture.decision->script = {text_response("decision handled due commitment")};
    MIRA_CHECK(fixture.configure(false, {}, {}, commitments));
    MIRA_CHECK(fixture.roles_log->wait("MiraAgentMessageDelivered"));
    MIRA_CHECK(fixture.roles_log->wait("MiraAgentRoleLoopSettled"));
    MIRA_CHECK(commitments->due_calls == 1);
    MIRA_CHECK(commitments->notify_calls == 1);
    const auto requests = fixture.decision->recorded();
    MIRA_CHECK(requests.size() == 1);
    MIRA_CHECK(request_text(requests.front()).find("commitment-1") != std::string::npos);
    MIRA_CHECK(fixture.roles_log->count("MiraAgentMessageScheduled") == 1);
    return 0;
}


int commitment_due_restart_reuses_delivery_evidence() {
    auto events = std::make_shared<SubagentTestLog>();
    const auto owner = RuntimeId::generate();
    auto commitments = std::make_shared<FakeCommitmentService>();
    commitments->records.front().due_at =
        WallTimePoint{std::chrono::system_clock::now().time_since_epoch()} - 100ms;
    {
        RoleFixture first(events, owner);
        first.decision->script = {text_response("first due decision")};
        MIRA_CHECK(first.configure(false, {}, {}, commitments));
        MIRA_CHECK(events->wait("MiraAgentMessageDelivered"));
        MIRA_CHECK(first.runtime->close_agent_role_runtime(3s));
    }
    const auto delivered_before = events->count("MiraAgentMessageDelivered");
    RoleFixture second(events, owner);
    second.decision->script = {text_response("must not duplicate due decision")};
    MIRA_CHECK(second.configure(false, {}, {}, commitments));
    std::this_thread::sleep_for(100ms);
    MIRA_CHECK(commitments->notify_calls >= 2);
    MIRA_CHECK(events->count("MiraAgentMessageDelivered") == delivered_before);
    MIRA_CHECK(second.decision->recorded().empty());
    return 0;
}

int self_message_wakes_the_same_role() {
    RoleFixture fixture;
    fixture.outward->script = {send_message_call("self", "wake outward"),
                               text_response("initial turn"), text_response("self turn")};
    MIRA_CHECK(fixture.configure());
    MIRA_CHECK(fixture.runtime->accept_external_agent_message({"self-1", "start"}));
    MIRA_CHECK(fixture.roles_log->wait("MiraAgentRoleLoopSettled"));
    const auto requests = fixture.outward->recorded();
    MIRA_CHECK(requests.size() >= 2);
    MIRA_CHECK(request_text(requests.back()).find("wake outward") != std::string::npos);
    MIRA_CHECK(fixture.roles_log->count("MiraAgentMessageScheduled") == 1);
    MIRA_CHECK(fixture.roles_log->count("MiraAgentMessageDelivered") == 1);
    return 0;
}

int delayed_message_waits_then_wakes_and_records_delivery() {
    RoleFixture fixture;
    const auto due = WallTimePoint{std::chrono::system_clock::now().time_since_epoch()} + 500ms;
    fixture.outward->script = {send_message_call_at("self", "delayed wake", due),
                               text_response("scheduled"), text_response("delivered")};
    MIRA_CHECK(fixture.configure());
    MIRA_CHECK(fixture.runtime->accept_external_agent_message({"timer-1", "start"}));
    MIRA_CHECK(fixture.roles_log->wait("MiraAgentRoleLoopSettled"));
    MIRA_CHECK(fixture.outward->recorded().size() == 2);
    MIRA_CHECK(fixture.roles_log->count("MiraAgentMessageScheduled") == 1);
    MIRA_CHECK(fixture.roles_log->wait("MiraAgentRoleLoopSettled", 2));
    MIRA_CHECK(fixture.outward->recorded().size() == 3);
    MIRA_CHECK(request_text(fixture.outward->recorded().back()).find("delayed wake") !=
               std::string::npos);
    MIRA_CHECK(fixture.roles_log->count("MiraAgentMessageDelivered") == 1);
    return 0;
}

int delayed_message_wakes_the_decision_role() {
    mira::testing::MemoryAgentFixture memory;
    std::mutex mutex;
    std::vector<AgentRole> turns;
    std::vector<std::string> outward_events;
    RoleFixture fixture;
    fixture.principal = memory.principal;
    const auto due = WallTimePoint{std::chrono::system_clock::now().time_since_epoch()} + 500ms;
    fixture.outward->script = {send_message_call_at("decision", "delayed fact", due),
                               text_response("scheduled")};
    fixture.decision->script = {text_response("decision received")};
    MIRA_CHECK(fixture.configure());
    MemoryAgentRuntimeConfig config;
    config.memory = memory.memory;
    config.events = fixture.roles_log;
    config.processor = [&](const MemoryAgentInput &input,
                           const OperationContext &) -> Result<MemoryAgentProposal> {
        if (input.mode == MemoryAgentMode::Record) {
            const std::lock_guard lock(mutex);
            for (const auto &event : input.events) {
                if (event.payload.type == "MiraAgentRoleLoopSettled")
                    turns.push_back(input.work.role);
                if (input.work.role == AgentRole::Outward)
                    outward_events.push_back(event.payload.type);
            }
        }
        return MemoryAgentProposal{};
    };
    MIRA_CHECK(fixture.runtime->configure_memory_agent_service(std::move(config)));
    MIRA_CHECK(fixture.runtime->accept_external_agent_message({"timer-decision-1", "start"}));
    MIRA_CHECK(fixture.roles_log->wait("MiraAgentRoleLoopSettled"));
    MIRA_CHECK(fixture.roles_log->wait("MiraAgentRoleMemoryDeferred"));
    MIRA_CHECK(fixture.roles_log->count("MiraAgentRoleMemoryTimeWindowRecorded") == 0);
    MIRA_CHECK(fixture.decision->recorded().empty());
    MIRA_CHECK(fixture.roles_log->wait("MiraAgentMessageDelivered"));
    MIRA_CHECK(fixture.roles_log->wait("MiraAgentRoleLoopSettled", 2));
    MIRA_CHECK(fixture.roles_log->wait("MiraAgentRoleMemoryTimeWindowRecorded", 2));
    MIRA_CHECK(fixture.runtime->finish_shutdown().clean);
    MIRA_CHECK(std::ranges::count(turns, AgentRole::Outward) == 1);
    MIRA_CHECK(std::ranges::count(turns, AgentRole::Decision) == 1);
    MIRA_CHECK(std::ranges::count(outward_events, "MiraAgentMessageScheduled") == 1);
    MIRA_CHECK(outward_events.back() == "MiraAgentRoleLoopSettled");
    MIRA_CHECK(fixture.outward->recorded().size() == 2);
    MIRA_CHECK(fixture.decision->recorded().size() == 1);
    MIRA_CHECK(request_text(fixture.decision->recorded().front()).find("delayed fact") !=
               std::string::npos);
    MIRA_CHECK(fixture.roles_log->count("MiraAgentMessageScheduled") == 1);
    MIRA_CHECK(fixture.roles_log->count("MiraAgentMessageDelivered") == 1);
    return 0;
}

int delayed_message_is_restored_without_duplicate_delivery() {
    auto events = std::make_shared<SubagentTestLog>();
    const auto owner = RuntimeId::generate();
    {
        RoleFixture first(events, owner);
        const auto due = WallTimePoint{std::chrono::system_clock::now().time_since_epoch()} + 2s;
        first.outward->script = {send_message_call_at("self", "restore me", due),
                                 text_response("scheduled")};
        MIRA_CHECK(first.configure());
        MIRA_CHECK(first.runtime->accept_external_agent_message({"restore-1", "start"}));
        MIRA_CHECK(events->wait("MiraAgentMessageScheduled"));
        MIRA_CHECK(first.runtime->close_agent_role_runtime(3s));
    }
    RoleFixture second(events, owner);
    second.outward->script = {text_response("restored delivery")};
    const auto settled_before = events->count("MiraAgentRoleLoopSettled");
    MIRA_CHECK(second.configure());
    MIRA_CHECK(events->wait("MiraAgentMessageDelivered"));
    MIRA_CHECK(events->wait("MiraAgentRoleLoopSettled", settled_before + 1));
    const auto restored_requests = second.outward->recorded();
    MIRA_CHECK(restored_requests.size() == 1);
    MIRA_CHECK(request_text(second.outward->recorded().front()).find("restore me") !=
               std::string::npos);
    MIRA_CHECK(events->count("MiraAgentMessageScheduled") == 1);
    MIRA_CHECK(events->count("MiraAgentMessageDelivered") == 1);
    return 0;
}

int task_role_uses_the_same_message_tool() {
    RoleFixture fixture;
    fixture.outward->script = {send_message_call("decision", "create work"),
                               text_response("requested"), text_response("task update")};
    fixture.decision->script = {create_task_call(), text_response("created")};
    fixture.task->script = {send_message_call("outward", "task update"),
                            text_response(R"({"action":"done","reason":"task finished"})")};
    auto task_log = std::make_shared<SubagentTestLog>();
    MIRA_CHECK(fixture.configure(true, task_log));
    MIRA_CHECK(fixture.runtime->accept_external_agent_message({"task-msg-1", "start"}));
    MIRA_CHECK(task_log->wait("MiraTaskAgentSettled"));
    MIRA_CHECK(fixture.roles_log->wait("MiraAgentRoleLoopSettled", 3));
    MIRA_CHECK(fixture.task->recorded().size() >= 1);
    MIRA_CHECK(fixture.outward->recorded().size() >= 3);
    MIRA_CHECK(request_text(fixture.outward->recorded().back()).find("task update") !=
               std::string::npos);
    return 0;
}

int delayed_message_to_settled_task_is_skipped_without_revival() {
    RoleFixture fixture;
    fixture.outward->script = {send_message_call("decision", "create work"),
                               text_response("requested")};
    fixture.decision->script = {create_task_call(), text_response("created")};
    const auto due = WallTimePoint{std::chrono::system_clock::now().time_since_epoch()} + 500ms;
    fixture.task->script = {send_message_call_at("self", "late task wake", due),
                            text_response(R"({"action":"done","reason":"task finished"})"),
                            text_response(R"({"action":"done","reason":"must not revive"})")};
    auto task_log = std::make_shared<SubagentTestLog>();
    MIRA_CHECK(fixture.configure(true, task_log));
    MIRA_CHECK(fixture.runtime->accept_external_agent_message({"terminal-task", "start"}));
    MIRA_CHECK(task_log->wait("MiraTaskAgentSettled"));
    MIRA_CHECK(fixture.roles_log->wait("MiraAgentMessageScheduled"));
    MIRA_CHECK(fixture.roles_log->wait("MiraAgentMessageSkipped"));
    std::this_thread::sleep_for(100ms);
    MIRA_CHECK(fixture.task->recorded().size() == 2);
    // The immediate outward->decision message is delivered; the late task
    // message must remain skipped and must not produce a second task turn.
    MIRA_CHECK(fixture.roles_log->count("MiraAgentMessageDelivered") == 1);
    return 0;
}

int scheduled_messages_are_scoped_to_stable_runtime_identity() {
    auto events = std::make_shared<SubagentTestLog>();
    const auto owner = RuntimeId::generate();
    {
        RoleFixture first(events, owner);
        const auto due = WallTimePoint{std::chrono::system_clock::now().time_since_epoch()} + 500ms;
        first.outward->script = {send_message_call_at("self", "owner only", due),
                                 text_response("scheduled")};
        MIRA_CHECK(first.configure());
        MIRA_CHECK(first.runtime->accept_external_agent_message({"owner", "start"}));
        MIRA_CHECK(events->wait("MiraAgentMessageScheduled"));
        MIRA_CHECK(first.runtime->close_agent_role_runtime(3s));
    }
    RoleFixture other(events, RuntimeId::generate());
    other.outward->script = {text_response("unrelated")};
    MIRA_CHECK(other.configure());
    std::this_thread::sleep_for(700ms);
    MIRA_CHECK(events->count("MiraAgentMessageDelivered") == 0);
    MIRA_CHECK(other.outward->recorded().empty());
    return 0;
}

int cancellation_stops_current_role_turn_and_allows_a_later_turn() {
    RoleFixture fixture;
    fixture.outward->blocked = true;
    fixture.outward->script = {text_response("cancelled answer"), text_response("second answer")};
    fixture.decision->script = {text_response("unused")};
    MIRA_CHECK(fixture.configure());
    MIRA_CHECK(fixture.runtime->accept_external_agent_message({"external-4", "cancelled input"}));
    MIRA_CHECK(fixture.outward->wait_entered());
    MIRA_CHECK(fixture.runtime->cancel_agent_role_turns());
    fixture.outward->release();
    MIRA_CHECK(fixture.roles_log->wait("MiraAgentRoleLoopSettled"));
    MIRA_CHECK(fixture.roles_log->count("MiraAgentRoleCheckpoint") == 0);
    fixture.outward->blocked = false;
    MIRA_CHECK(fixture.runtime->accept_external_agent_message({"external-5", "resume"}));
    MIRA_CHECK(fixture.roles_log->wait("MiraAgentRoleLoopSettled", 2));
    const auto requests = fixture.outward->recorded();
    MIRA_CHECK(requests.size() == 2);
    const auto resumed = request_text(requests.back());
    MIRA_CHECK(resumed.find("cancelled input") == std::string::npos);
    MIRA_CHECK(resumed.find("cancelled answer") == std::string::npos);
    return 0;
}

std::size_t occurrences(std::string_view haystack, std::string_view needle) {
    if (needle.empty())
        return 0;
    std::size_t count = 0;
    for (std::size_t offset = 0;;) {
        const auto found = haystack.find(needle, offset);
        if (found == std::string_view::npos)
            return count;
        ++count;
        offset = found + needle.size();
    }
}

int role_context_keeps_history_and_orders_recall_without_duplicates() {
    const auto older = context_candidate("older environment fact", 10);
    const auto newer = context_candidate("newer environment fact", 20);
    auto retriever = std::make_shared<StaticContextRetriever>(
        std::vector<ContextCandidate>{newer, older});
    RoleFixture fixture;
    fixture.outward->script = {text_response("first answer"), text_response("second answer")};
    MIRA_CHECK(fixture.configure(false, {}, retriever));
    MIRA_CHECK(fixture.runtime->accept_external_agent_message({"context-1", "first question"}));
    MIRA_CHECK(fixture.roles_log->wait("MiraAgentRoleLoopSettled"));
    MIRA_CHECK(fixture.runtime->accept_external_agent_message({"context-2", "second question"}));
    MIRA_CHECK(fixture.roles_log->wait("MiraAgentRoleLoopSettled", 2));

    const auto requests = fixture.outward->recorded();
    MIRA_CHECK(requests.size() == 2);
    const auto first_text = request_text(requests[0]);
    const auto second_text = request_text(requests[1]);
    MIRA_CHECK(first_text.find("older environment fact") <
               first_text.find("newer environment fact"));
    MIRA_CHECK(second_text.find("first question") != std::string::npos);
    MIRA_CHECK(second_text.find("first answer") != std::string::npos);
    MIRA_CHECK(second_text.find("second question") != std::string::npos);
    MIRA_CHECK(occurrences(second_text, "older environment fact") == 1);
    MIRA_CHECK(occurrences(second_text, "newer environment fact") == 1);
    const auto queries = retriever->recorded_queries();
    MIRA_CHECK(queries.size() == 2);
    MIRA_CHECK(queries[0].session.has_value() && queries[1].session.has_value());
    return 0;
}

int context_remove_blocks_same_generation_and_recall_can_restore_later() {
    const auto candidate = context_candidate("removable remembered fact", 1);
    const auto context_id = candidate.asset_id.to_string();
    auto retriever = std::make_shared<StaticContextRetriever>(
        std::vector<ContextCandidate>{candidate});
    RoleFixture fixture;
    fixture.outward->script = {context_remove_call(context_id), text_response("removed"),
                               text_response("recalled again")};
    MIRA_CHECK(fixture.configure(false, {}, retriever));
    MIRA_CHECK(fixture.runtime->accept_external_agent_message({"context-remove-1", "remove it"}));
    MIRA_CHECK(fixture.roles_log->wait("MiraAgentRoleLoopSettled"));
    const auto after_remove = fixture.outward->recorded();
    MIRA_CHECK(after_remove.size() >= 2);
    MIRA_CHECK(after_remove[0].input.size() > 0);
    MIRA_CHECK(request_text(after_remove[0]).find("removable remembered fact") !=
               std::string::npos);
    MIRA_CHECK(request_text(after_remove[1]).find("removable remembered fact") ==
               std::string::npos);

    MIRA_CHECK(fixture.runtime->accept_external_agent_message({"context-remove-2", "look again"}));
    MIRA_CHECK(fixture.roles_log->wait("MiraAgentRoleLoopSettled", 2));
    const auto after_recall = fixture.outward->recorded();
    MIRA_CHECK(after_recall.size() >= 3);
    MIRA_CHECK(request_text(after_recall.back()).find("removable remembered fact") !=
               std::string::npos);
    return 0;
}

int role_checkpoint_restores_continuous_history_after_reconstruction(bool stop_during_write) {
    auto events = std::make_shared<SubagentTestLog>();
    const auto owner = RuntimeId::generate();
    {
        std::promise<void> settling, resume;
        auto released = resume.get_future();
        RoleFixture first(events, owner);
        if (stop_during_write) {
            events->on_append = [&](const AppendRequest &request) {
                if (request.payload.type == "MiraAgentRoleLoopSettled") {
                    settling.set_value();
                    released.wait();
                }
            };
        }
        first.outward->script = {text_response("checkpoint answer")};
        MIRA_CHECK(first.configure());
        MIRA_CHECK(first.runtime->accept_external_agent_message({"checkpoint-1", "remember this"}));
        if (stop_during_write) {
            // Stop after the answer was retained but before the worker can checkpoint it.
            const auto ready = settling.get_future().wait_for(3s);
            const auto stopping = first.runtime->close_agent_role_runtime(0ms);
            resume.set_value();
            MIRA_CHECK(ready == std::future_status::ready);
            MIRA_CHECK(!stopping && stopping.error().code == ErrorCode::DeadlineExceeded);
        } else {
            MIRA_CHECK(events->wait("MiraAgentRoleLoopSettled"));
        }
        MIRA_CHECK(first.runtime->close_agent_role_runtime(3s));
        events->on_append = {};
        MIRA_CHECK(events->count("MiraAgentRoleCheckpoint") == 1);
    }
    RoleFixture second(events, owner);
    second.outward->script = {text_response("followup answer")};
    MIRA_CHECK(second.configure());
    MIRA_CHECK(second.runtime->accept_external_agent_message({"checkpoint-2", "what next"}));
    MIRA_CHECK(events->wait("MiraAgentRoleLoopSettled", 2));
    const auto requests = second.outward->recorded();
    MIRA_CHECK(requests.size() == 1);
    const auto text = request_text(requests.front());
    MIRA_CHECK(text.find("remember this") != std::string::npos);
    MIRA_CHECK(text.find("checkpoint answer") != std::string::npos);
    MIRA_CHECK(text.find("what next") != std::string::npos);
    return 0;
}

int close_reports_checkpoint_write_failure() {
    RoleFixture fixture;
    fixture.roles_log->fail_on("MiraAgentRoleCheckpoint");
    fixture.outward->script = {text_response("answer")};
    MIRA_CHECK(fixture.configure());
    MIRA_CHECK(fixture.runtime->accept_external_agent_message({"checkpoint-error", "hello"}));
    MIRA_CHECK(fixture.roles_log->wait("MiraAgentRoleLoopSettled"));
    const auto closed = fixture.runtime->close_agent_role_runtime(3s);
    MIRA_CHECK(!closed && closed.error().code == ErrorCode::DataLoss);
    return 0;
}

int close_rejects_new_external_input() {
    RoleFixture fixture;
    fixture.outward->script = {text_response("answer")};
    MIRA_CHECK(fixture.configure());
    MIRA_CHECK(fixture.runtime->close_agent_role_runtime(3s));
    const auto rejected = fixture.runtime->accept_external_agent_message({"closed", "hello"});
    MIRA_CHECK(!rejected && rejected.error().code == ErrorCode::InvalidState);
    return 0;
}

int queued_role_events_match_the_messages_seen_by_the_model() {
    std::vector<std::string> injected;
    RoleFixture fixture;
    fixture.roles_log->on_append = [&](const AppendRequest &request) {
        if (request.payload.type == "RoleMessageInjected")
            injected.push_back(request.payload.data);
    };
    fixture.outward->blocked = true;
    fixture.outward->script = {text_response("first answer"), text_response("batch answer")};
    MIRA_CHECK(fixture.configure());
    MIRA_CHECK(fixture.runtime->accept_external_agent_message({"first", "start"}));
    MIRA_CHECK(fixture.outward->wait_entered());
    MIRA_CHECK(fixture.runtime->accept_external_agent_message({"second", "second message"}));
    MIRA_CHECK(fixture.runtime->accept_external_agent_message({"third", "第三条"}));
    fixture.outward->release();
    MIRA_CHECK(fixture.roles_log->wait("MiraAgentRoleLoopSettled", 2));
    MIRA_CHECK(fixture.runtime->close_agent_role_runtime(3s));

    const auto requests = fixture.outward->recorded();
    MIRA_CHECK(requests.size() == 2 && injected.size() == 3);
    std::vector<std::string> messages;
    for (const auto &item : requests.back().input)
        if (item.provenance.source == "mira.role.message.v1")
            for (const auto &part : item.content)
                messages.push_back(std::get<TextPart>(part).text);
    MIRA_CHECK(messages.size() == injected.size());
    MIRA_CHECK(messages[1].find("second message") != std::string::npos);
    MIRA_CHECK(messages[2].find("第三条") != std::string::npos);
    for (std::size_t i = 0; i < messages.size(); ++i) {
        const auto &message = messages[i];
        const auto event = parse_json(injected[i]);
        MIRA_CHECK(event && event.value().find("detail"));
        const auto &detail = *event.value().find("detail");
        MIRA_CHECK(detail.find("text") && *detail.find("text") == message);
        MIRA_CHECK(detail.find("bytes") && *detail.find("bytes") == message.size());
        MIRA_CHECK(detail.find("digest") &&
                   *detail.find("digest") == digest_string(message).to_string());
    }
    return 0;
}

int reconstructed_roles_keep_separate_histories() {
    auto events = std::make_shared<SubagentTestLog>();
    const auto owner = RuntimeId::generate();
    {
        RoleFixture first(events, owner);
        first.outward->script = {send_message_call("decision", "first report"),
                                 text_response("outward history")};
        first.decision->script = {text_response("decision history")};
        MIRA_CHECK(first.configure());
        MIRA_CHECK(first.runtime->accept_external_agent_message({"first", "external detail"}));
        MIRA_CHECK(events->wait("MiraAgentRoleCheckpoint", 2));
        MIRA_CHECK(first.runtime->close_agent_role_runtime(3s));
    }
    RoleFixture next(events, owner);
    next.outward->script = {send_message_call("decision", "second report"), text_response("done")};
    next.decision->script = {text_response("received")};
    MIRA_CHECK(next.configure());
    MIRA_CHECK(next.runtime->accept_external_agent_message({"next", "continue"}));
    MIRA_CHECK(events->wait("MiraAgentRoleCheckpoint", 4));
    MIRA_CHECK(next.runtime->close_agent_role_runtime(3s));
    const auto outward = next.outward->recorded();
    const auto decision = next.decision->recorded();
    MIRA_CHECK(outward.size() == 2 && decision.size() == 1);
    const auto external = request_text(outward.front());
    const auto internal = request_text(decision.front());
    MIRA_CHECK(external.find("outward history") != std::string::npos);
    MIRA_CHECK(external.find("decision history") == std::string::npos);
    MIRA_CHECK(internal.find("decision history") != std::string::npos);
    MIRA_CHECK(internal.find("external detail") == std::string::npos);
    return 0;
}

int incomplete_role_checkpoint_is_not_an_empty_history() {
    auto events = std::make_shared<SubagentTestLog>();
    AppendRequest checkpoint;
    checkpoint.event_id = EventId::generate();
    checkpoint.runtime_id = RuntimeId::generate();
    checkpoint.session_id = SessionId::generate();
    checkpoint.payload = {"MiraAgentRoleCheckpoint", R"({"role":"outward","context_items":[]})",
                          EventClass::State};
    MIRA_CHECK(events->append(checkpoint));
    RoleFixture fixture(events, checkpoint.runtime_id);
    const auto configured = fixture.configure();
    MIRA_CHECK(!configured && configured.error().code == ErrorCode::DataLoss);
    MIRA_CHECK(!fixture.runtime->accept_external_agent_message({"new", "continue"}));
    MIRA_CHECK(events->count("MiraAgentRoleCheckpoint") == 1);
    return 0;
}
} // namespace

int main() {
    MIRA_CHECK(queued_role_events_match_the_messages_seen_by_the_model() == 0);
    MIRA_CHECK(outward_text_does_not_publish_implicitly() == 0);
    MIRA_CHECK(outward_publishes_only_through_explicit_tool() == 0);
    for (const auto code : {ErrorCode::ExecutionUncertain, ErrorCode::PermissionDenied})
        MIRA_CHECK(outward_publication_failure_reaches_memory(code) == 0);
    MIRA_CHECK(publish_external_is_not_available_to_decision_role() == 0);
    MIRA_CHECK(external_input_wakes_outward_and_outward_notifies_decision() == 0);
    MIRA_CHECK(role_messages_use_one_path_in_both_directions() == 0);
    MIRA_CHECK(decision_role_receives_create_task_only_when_task_service_is_configured() == 0);
    MIRA_CHECK(settled_task_enters_memory_with_or_without_handoff(false) == 0);
    MIRA_CHECK(settled_task_enters_memory_with_or_without_handoff(true) == 0);
    MIRA_CHECK(decision_role_uses_the_commitment_service_tools() == 0);
    MIRA_CHECK(commitment_due_wakes_decision_without_creating_task() == 0);
    MIRA_CHECK(commitment_due_restart_reuses_delivery_evidence() == 0);
    MIRA_CHECK(self_message_wakes_the_same_role() == 0);
    MIRA_CHECK(delayed_message_waits_then_wakes_and_records_delivery() == 0);
    MIRA_CHECK(delayed_message_wakes_the_decision_role() == 0);
    MIRA_CHECK(delayed_message_is_restored_without_duplicate_delivery() == 0);
    MIRA_CHECK(task_role_uses_the_same_message_tool() == 0);
    MIRA_CHECK(delayed_message_to_settled_task_is_skipped_without_revival() == 0);
    MIRA_CHECK(scheduled_messages_are_scoped_to_stable_runtime_identity() == 0);
    MIRA_CHECK(cancellation_stops_current_role_turn_and_allows_a_later_turn() == 0);
    MIRA_CHECK(role_context_keeps_history_and_orders_recall_without_duplicates() == 0);
    MIRA_CHECK(context_remove_blocks_same_generation_and_recall_can_restore_later() == 0);
    for (const bool stop_during_write : {true, false}) {
        MIRA_CHECK(role_checkpoint_restores_continuous_history_after_reconstruction(
                       stop_during_write) == 0);
    }
    MIRA_CHECK(reconstructed_roles_keep_separate_histories() == 0);
    MIRA_CHECK(incomplete_role_checkpoint_is_not_an_empty_history() == 0);
    MIRA_CHECK(close_reports_checkpoint_write_failure() == 0);
    return close_rejects_new_external_input();
}

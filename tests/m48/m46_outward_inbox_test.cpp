#include "deployment_fixture.hpp"

namespace {
const ToolResultPart *last_result(const ModelRequest &request) {
    for (auto it = request.input.rbegin(); it != request.input.rend(); ++it)
        for (const auto &part : it->content)
            if (const auto *result = std::get_if<ToolResultPart>(&part))
                return result;
    return nullptr;
}

int explicit_channel_publication() {
    Deployment deployment;
    auto &config = deployment.config;
    DeploymentScript script;
    config.environment = std::make_shared<adapters::simulator::SimulatorEnvironment>();
    config.models = {scripted_entry("main", script)};
    config.routes = {{"first", "chat", "room"},          {"second", "chat", "room"},
                     {"second", "mail", "room"},         {"third", "chat", "denied"},
                     {"third", "mail", "broken"},        {"first", "mail", "room"},
                     {"third", "mail", "private-target"}};
    const InboundMessage input{{config.routes.front(), "1"}, "incoming", {}};
    config.channel.authorized = [](const HostRoute &route, HostAccess access) {
        if (access == HostAccess::Receive)
            return route.source == "first";
        if (route.destination == "broken")
            throw std::runtime_error("private-exception");
        return access == HostAccess::Send && route.destination != "denied";
    };
    script.outward->resolve_tool_names = true;
    script.outward->script = {
        publish_external_call("room", "ambiguous"),
        publish_external_call("missing", "unknown route"),
        publish_external_call("denied", "no permission"),
        publish_external_call("broken", "authorization throws"),
        commitment_tool_call(
            "publish_external",
            R"({"source":"second","channel":"mail","destination":"room","content":"private-body"})"),
        publish_external_call("private-target", "not sent"),
        publish_external_call("private-target", "uncertain-body"),
        publish_external_call("private-target", "unknown"),
        publish_external_call("private-target", "throws"),
        text_response("not a publication"),
        text_response("reviewed")};
    std::vector<OperationId> sent;
    bool matched = true;
    for (bool restart : {false, true}) {
        auto opened = ServiceStorage::open(config);
        MIRA_CHECK(opened);
        auto &storage = opened.value();
        config.channel.send = [&](const HostRoute &route, std::string_view content,
                                  const OperationContext &context,
                                  const PublicationHandoff &handoff) {
            if (!handoff())
                return DeliveryState::NotSent;
            auto prior = storage.events->find(EventId{context.operation.value});
            const auto encoded =
                to_json_string(JsonValue::Array{route.source, route.channel, route.destination});
            matched &= prior && prior.value() &&
                       prior.value()->payload.type == "MiraExternalPublicationPrepared" &&
                       prior.value()->task_id == context.task &&
                       prior.value()->payload.data.find(digest_string(encoded).to_string()) !=
                           std::string::npos &&
                       prior.value()->payload.data.find(digest_string(content).to_string()) !=
                           std::string::npos;
            sent.push_back(context.operation);
            if (content == "private-body") {
                matched &= route == config.routes[2];
                return DeliveryState::Delivered;
            }
            matched &= route == config.routes.back();
            if (content == "not sent")
                return DeliveryState::NotSent;
            if (content == "uncertain-body")
                return DeliveryState::Uncertain;
            if (content == "unknown")
                return DeliveryState::Unknown;
            throw std::runtime_error("private-exception");
        };
        auto agents = ServiceAgents::assemble(config, storage);
        MIRA_CHECK(agents && agents.value().roles.loop.external_publisher);
        if (restart) {
            auto original = make_control_context();
            original.operation = sent.back();
            auto repeat = agents.value().roles.loop.external_publisher({"private-target", "throws"},
                                                                       original);
            MIRA_CHECK(!repeat && repeat.error().code == ErrorCode::ExecutionUncertain);
        }
        MiraRuntime runtime(config.executor, storage.runtime_id);
        MIRA_CHECK(runtime.initialize(config.environment, 3s, storage.principal));
        MIRA_CHECK(agents && std::move(agents).value().configure(runtime));
        const auto receipt =
            storage.receive(config, runtime, input, {std::chrono::steady_clock::now() + 5s, {}});
        MIRA_CHECK(receipt.acceptance && !receipt.reason);
        if (restart) {
            const auto review =
                storage.receive(config, runtime, {{config.routes.front(), "2"}, "review", {}},
                                {std::chrono::steady_clock::now() + 5s, {}});
            MIRA_CHECK(review.acceptance && !review.reason);
        }
        MIRA_CHECK(wait_for_events(*storage.events, storage.runtime_id, "MiraAgentRoleCheckpoint",
                                   restart ? 2 : 1));
        MIRA_CHECK(runtime.close_agent_role_runtime(3s));
        MIRA_CHECK(runtime.finish_shutdown().clean);
        MIRA_CHECK(matched && sent.size() == 5);
        if (!restart)
            continue;
        auto page = storage.events->read({agent_role_session(storage.runtime_id), {}, 1024});
        MIRA_CHECK(page);
        std::size_t executions = 0;
        for (const auto &event : page.value().events) {
            const auto &data = event.payload.data;
            if (event.payload.type == "MiraAgentRoleCheckpoint") {
                MIRA_CHECK(data.find("private-body") == std::string::npos);
                MIRA_CHECK(data.find("unknown route") == std::string::npos);
                MIRA_CHECK(data.find("authorization throws") == std::string::npos);
                MIRA_CHECK(data.find("uncertain-body") == std::string::npos);
            }
            if (event.payload.type == "ToolExecuted") {
                if (executions >= 4) {
                    MIRA_CHECK(executions < 9 &&
                               data.find(sent[executions - 4].to_string()) != std::string::npos);
                    MIRA_CHECK((data.find("\"execution_uncertain\":true") != std::string::npos) ==
                               (executions >= 6));
                }
                ++executions;
            }
            if (event.payload.type == "MiraExternalPublicationPrepared" ||
                event.payload.type == "ToolExecuted" || event.payload.type == "AssistantSpeech") {
                MIRA_CHECK(data.find("private-target") == std::string::npos);
                MIRA_CHECK(data.find("private-body") == std::string::npos);
                MIRA_CHECK(data.find("private-exception") == std::string::npos);
            }
        }
        MIRA_CHECK(executions == 9);
    }
    const auto requests = script.outward->recorded();
    MIRA_CHECK(requests.size() == 11);
    const auto calls = [](const ModelRequest &request) {
        std::vector<ToolCallPart> result;
        for (const auto &item : request.input)
            for (const auto &part : item.content)
                if (const auto *call = std::get_if<ToolCallPart>(&part))
                    result.push_back(*call);
        return result;
    };
    const auto live = calls(requests[9]), restored = calls(requests.back());
    MIRA_CHECK(live.size() == 9 && restored.size() == live.size());
    for (std::size_t i = 0; i < live.size(); ++i) {
        auto expected = live[i].arguments;
        if (i < 2) // No route was selected, so there was no preparation or original.
            expected.set("content", nullptr);
        MIRA_CHECK(restored[i].provider_call_id == live[i].provider_call_id &&
                   restored[i].arguments == expected &&
                   restored[i].arguments_digest == digest_string(to_json_string(expected)));
    }
    MIRA_CHECK(last_result(requests[9]) && last_result(requests.back()) &&
               last_result(requests.back())->failed &&
               last_result(requests.back())->safe_error_summary ==
                   last_result(requests[9])->safe_error_summary);
    const std::vector<std::string> failures{
        "ambiguous", "not found",          "not authorized",     "authorization failed", "",
        "not sent",  "ExecutionUncertain", "ExecutionUncertain", "ExecutionUncertain"};
    for (std::size_t i = 0; i < failures.size(); ++i) {
        const auto *result = last_result(requests[i + 1]);
        MIRA_CHECK(result && result->failed == !failures[i].empty());
        MIRA_CHECK(result->safe_error_summary.find("private-exception") == std::string::npos);
        if (result->failed) {
            MIRA_CHECK(result->safe_error_summary.find(failures[i]) != std::string::npos);
        } else {
            MIRA_CHECK(result->result.find("state") &&
                       *result->result.find("state") == JsonValue{"delivered"});
            MIRA_CHECK(result->result.find("operation_id") &&
                       *result->result.find("operation_id") == JsonValue{sent.front().to_string()});
        }
    }
    return 0;
}

int reconcile_channel_publications() {
    Deployment deployment;
    auto &config = deployment.config;
    DeploymentScript script;
    config.environment = std::make_shared<adapters::simulator::SimulatorEnvironment>();
    config.models = {scripted_entry("main", script)};
    const HostRoute target{"second", "mail", "private-room"};
    config.routes = {{"first", "chat", "inbox"}, target};
    script.outward->resolve_tool_names = true;
    script.outward->script = {publish_external_call(target.destination, "confirmed"),
                              publish_external_call(target.destination, "refused"),
                              publish_external_call(target.destination, "same body"),
                              publish_external_call(target.destination, "same body"),
                              publish_external_call(target.destination, "private-body"),
                              text_response("done")};
    bool matched = true, cancelled = false;
    std::vector<OperationId> sent, queried;
    const auto check_memory = [&](ServiceStorage &storage, std::size_t confirmed) {
        const MemoryScope scope{MemoryScopeKind::Agent, "mira", config.agent_id.to_string()};
        for (std::size_t i = 0; i < sent.size(); ++i) {
            const auto operation = sent[i];
            const auto stored = storage.memory->get(MemoryId{operation.value}, scope);
            MIRA_CHECK(stored && stored.value().has_value() == (i < confirmed));
            if (i >= confirmed)
                continue;
            const auto &record = *stored.value();
            MIRA_CHECK(record.kind == MemoryKind::Episode && record.version == 1 &&
                       record.verification == MemoryVerification::Verified);
            const auto *state = i % 2 == 0 ? "delivered" : "not_sent";
            MIRA_CHECK(record.statement == std::string("publish_external confirmed: ") + state +
                                               " (operation " + operation.to_string() + ")");
            MIRA_CHECK(record.provenance.size() == 2 &&
                       record.provenance.front() == EventId{operation.value});
            const auto prep = storage.events->find(record.provenance.front());
            const auto result = storage.events->find(record.provenance.back());
            MIRA_CHECK(prep && prep.value() && result && result.value());
            MIRA_CHECK(std::chrono::time_point_cast<std::chrono::milliseconds>(record.recorded_at) ==
                       std::chrono::time_point_cast<std::chrono::milliseconds>(
                           result.value()->timestamp.wall));
            const auto &receipt = result.value()->payload;
            MIRA_CHECK(receipt.type ==
                       (i < 4 ? "ToolExecuted" : "MiraExternalPublicationResolved"));
            MIRA_CHECK(receipt.data.find(operation.to_string()) != std::string::npos &&
                       receipt.data.find("private-") == std::string::npos);
            if (i >= 4)
                MIRA_CHECK(receipt.data.find(state) != std::string::npos);
            const auto fields = parse_json(prep.value()->payload.data);
            MIRA_CHECK(fields && fields.value().find("body"));
            const auto ref = sensitive_json_artifact(*fields.value().find("body"));
            MIRA_CHECK(ref && record.evidence && record.evidence->id == ref->id &&
                       record.evidence->digest == ref->digest &&
                       record.evidence->sensitivity == Sensitivity::Sensitive);
        }
        return 0;
    };
    std::size_t inspections = 0;
    config.channel.authorized = [&](const HostRoute &route, HostAccess access) {
        if (access == HostAccess::Inspect) {
            ++inspections;
            matched &= route == target;
        }
        return true;
    };
    config.channel.send = [&](const HostRoute &route, std::string_view content,
                              const OperationContext &context, const PublicationHandoff &handoff) {
        if (!handoff())
            return DeliveryState::NotSent;
        sent.push_back(context.operation);
        matched &= route == target;
        if (content == "confirmed")
            return DeliveryState::Delivered;
        if (content == "refused")
            return DeliveryState::NotSent;
        if (content == "private-body")
            throw std::runtime_error("private-send-error");
        if (content == "interrupted")
            cancelled = true;
        return DeliveryState::Unknown;
    };
    config.channel.lookup = [&](const HostRoute &route, OperationId id, const HostWait &wait) {
        queried.push_back(id);
        matched &= id == sent.back() && route == target &&
                   wait.deadline > std::chrono::steady_clock::now();
        if (sent.size() == 3)
            return DeliveryState::Delivered;
        if (sent.size() == 4)
            return DeliveryState::NotSent;
        throw std::runtime_error("private-lookup-error");
    };
    {
        auto opened = ServiceStorage::open(config);
        MIRA_CHECK(opened);
        auto &storage = opened.value();
        auto agents = ServiceAgents::assemble(config, storage);
        MIRA_CHECK(agents);
        auto publish = agents.value().roles.loop.external_publisher;
        MiraRuntime runtime(config.executor, storage.runtime_id);
        MIRA_CHECK(runtime.initialize(config.environment, 3s, storage.principal));
        MIRA_CHECK(std::move(agents).value().configure(runtime));
        const InboundMessage input{{config.routes.front(), "1"}, "incoming", {}};
        MIRA_CHECK(
            storage.receive(config, runtime, input, {std::chrono::steady_clock::now() + 5s, {}})
                .acceptance);
        MIRA_CHECK(
            wait_for_events(*storage.events, storage.runtime_id, "MiraAgentRoleCheckpoint", 1));
        MIRA_CHECK(sent.size() == 5 && check_memory(storage, 4) == 0);
        MIRA_CHECK(script.memory_calls == 0);
        MIRA_CHECK(runtime.close_agent_role_runtime(3s));
        MIRA_CHECK(runtime.finish_shutdown().clean);
        MIRA_CHECK(matched && sent.size() == 5 && sent[2] != sent[3] && inspections == 3 &&
                   queried == std::vector<OperationId>(sent.begin() + 2, sent.end()));
        const auto requests = script.outward->recorded();
        MIRA_CHECK(requests.size() == 6);
        const auto *delivered = last_result(requests[3]);
        const auto *not_sent = last_result(requests[4]);
        const auto *unknown = last_result(requests[5]);
        MIRA_CHECK(delivered && !delivered->failed && delivered->result.find("operation_id") &&
                   *delivered->result.find("operation_id") == JsonValue{sent[2].to_string()});
        MIRA_CHECK(not_sent && not_sent->failed &&
                   not_sent->safe_error_summary.find("not sent") != std::string::npos);
        MIRA_CHECK(unknown && unknown->failed &&
                   unknown->safe_error_summary.find("ExecutionUncertain") != std::string::npos &&
                   unknown->safe_error_summary.find("private-") == std::string::npos);

        // Stop after the channel takes the operation, before the loop can log ToolExecuted.
        auto context = make_control_context();
        context.task = TaskId::generate();
        context.cancellation_requested = [&] { return cancelled; };
        auto interrupted = publish({target.destination, "interrupted"}, context);
        MIRA_CHECK(!interrupted && interrupted.error().code == ErrorCode::ExecutionUncertain &&
                   cancelled && sent.size() == 6 && inspections == 3 && queried.size() == 3);
    }

    config.channel.send = {};
    config.routes = {{"first", "mail", target.destination}, {"second", "chat", target.destination}};
    const auto inferences = script.inferred.load();
    bool allowed = true;
    auto late = DeliveryState::Uncertain;
    const auto reopen = [&](std::size_t expected_checks, std::vector<OperationId> expected_queries,
                            std::size_t remaining) {
        inspections = 0;
        queried.clear();
        config.channel.authorized = [&](const HostRoute &route, HostAccess access) {
            ++inspections;
            matched &= route == target && access == HostAccess::Inspect;
            return allowed;
        };
        config.channel.lookup = [&](const HostRoute &route, OperationId id, const HostWait &wait) {
            queried.push_back(id);
            matched &= route == target && wait.deadline > std::chrono::steady_clock::now() &&
                       wait.stop_requested && !wait.stop_requested();
            if (id == sent[4])
                return DeliveryState::Delivered;
            return late;
        };
        auto opened = ServiceStorage::open(config);
        MIRA_CHECK(opened);
        auto &storage = opened.value();
        auto agents = ServiceAgents::assemble(config, storage);
        MIRA_CHECK(agents && !agents.value().roles.loop.external_publisher &&
                   agents.value().unstarted.empty());
        MIRA_CHECK(matched && inspections == expected_checks &&
                   std::ranges::is_permutation(queried, expected_queries));
        auto pending = storage.pending_work();
        MIRA_CHECK(pending && pending.value().publications.size() == remaining &&
                   pending.value().unrecorded_publications.empty());
        MIRA_CHECK(sent.size() == 6 && script.inferred == inferences);
        MIRA_CHECK(check_memory(storage, sent.size() - remaining) == 0);
        return 0;
    };
    MIRA_CHECK(reopen(0, {}, 2) == 0); // Same name, wrong source or channel.
    config.routes.push_back(target);
    allowed = false;
    MIRA_CHECK(reopen(2, {}, 2) == 0);
    allowed = true;
    MIRA_CHECK(reopen(2, {sent[4], sent[5]}, 1) == 0);
    late = DeliveryState::NotSent;
    MIRA_CHECK(reopen(1, {sent[5]}, 0) == 0);
    MIRA_CHECK(reopen(0, {}, 0) == 0);
    return 0;
}

int resume_publication_memory() {
    Deployment deployment;
    auto &config = deployment.config;
    DeploymentScript script;
    config.environment = std::make_shared<adapters::simulator::SimulatorEnvironment>();
    config.models = {scripted_entry("main", script)};
    config.routes = {{"first", "mail", "room"}};
    config.channel.authorized = [](const HostRoute &, HostAccess) { return true; };
    auto context = make_control_context();
    context.task = TaskId::generate();
    const auto operation = context.operation;
    const auto id = MemoryId{operation.value};
    const MemoryScope scope{MemoryScopeKind::Agent, "mira", config.agent_id.to_string()};
    const auto log = config.data_directory / config.agent_id.to_string() / "events" / "events.log";
    int sends = 0, checks = 0;
    config.channel.send = [&](const HostRoute &, std::string_view, const OperationContext &,
                              const PublicationHandoff &handoff) {
        if (!handoff())
            return DeliveryState::NotSent;
        ++sends;
        return DeliveryState::Unknown;
    };
    {
        auto opened = ServiceStorage::open(config);
        MIRA_CHECK(opened);
        auto agents = ServiceAgents::assemble(config, opened.value());
        MIRA_CHECK(agents);
        auto result =
            agents.value().roles.loop.external_publisher({"room", "private-body"}, context);
        MIRA_CHECK(!result && result.error().code == ErrorCode::ExecutionUncertain);
    }
    config.channel.lookup = [&](const HostRoute &, OperationId op, const HostWait &) {
        ++checks;
        return op == operation ? DeliveryState::Delivered : DeliveryState::Unknown;
    };
    {
        // The channel can confirm, but the memory store cannot accept the result yet.
        auto opened = ServiceStorage::open(config);
        MIRA_CHECK(opened && opened.value().memory->close());
        MIRA_CHECK(!ServiceAgents::assemble(config, opened.value()));
        auto pending = opened.value().pending_work();
        MIRA_CHECK(pending && pending.value().publications.empty() &&
                   pending.value().unrecorded_publications.size() == 1);
    }
    const auto through_resolution = std::filesystem::file_size(log);
    config.channel.lookup = {};
    {
        auto opened = ServiceStorage::open(config);
        MIRA_CHECK(opened && ServiceAgents::assemble(config, opened.value()));
        auto stored = opened.value().memory->get(id, scope);
        MIRA_CHECK(stored && stored.value() && stored.value()->version == 1);
    }
    // Keep the committed SQLite write but remove the later acknowledgement from the log.
    MIRA_CHECK(std::filesystem::file_size(log) > through_resolution);
    std::filesystem::resize_file(log, through_resolution);
    {
        auto opened = ServiceStorage::open(config);
        MIRA_CHECK(opened);
        auto &storage = opened.value();
        auto agents = ServiceAgents::assemble(config, storage);
        auto pending = storage.pending_work();
        MIRA_CHECK(agents && pending && pending.value().unrecorded_publications.empty());
        auto stored = storage.memory->get(id, scope);
        MIRA_CHECK(stored && stored.value() && stored.value()->version == 1);
        MiraRuntime runtime(config.executor, storage.runtime_id);
        MIRA_CHECK(runtime.initialize(config.environment, 3s, storage.principal));
        MIRA_CHECK(std::move(agents).value().configure(runtime));
        MIRA_CHECK(script.inferred == 0 && sends == 1 && checks == 1);
        script.outward->script = {text_response("seen")};
        const InboundMessage question{
            {config.routes.front(), "question"}, operation.to_string(), {}};
        auto received =
            storage.receive(config, runtime, question, {std::chrono::steady_clock::now() + 5s, {}});
        MIRA_CHECK(received.acceptance && !received.reason);
        MIRA_CHECK(
            wait_for_events(*storage.events, storage.runtime_id, "MiraAgentRoleLoopSettled", 1));
        MIRA_CHECK(runtime.close_agent_role_runtime(3s) && runtime.finish_shutdown().clean);
        const auto requests = script.outward->recorded();
        MIRA_CHECK(requests.size() == 1 && sends == 1 && checks == 1);
        const auto text = request_text(requests.front());
        const auto recall = text.find("[recalled memory v1|count=1]");
        MIRA_CHECK(recall != std::string::npos &&
                   text.find(stored.value()->statement, recall) != std::string::npos &&
                   text.find("private-body") == std::string::npos);

        MemoryMutation expire;
        expire.id = MutationId::generate();
        expire.type = MemoryMutationType::Tombstone;
        expire.reason = MutationReasonCode::RetentionExpiry;
        expire.scope = scope;
        expire.target = id;
        expire.expected_version = 1;
        expire.proposed = *stored.value();
        MIRA_CHECK(storage.memory->apply(expire));
    }
    auto reopened = ServiceStorage::open(config);
    MIRA_CHECK(reopened && ServiceAgents::assemble(config, reopened.value()));
    const auto forgotten = reopened.value().memory->get(id, scope);
    MIRA_CHECK(forgotten && forgotten.value() &&
               forgotten.value()->status == MemoryStatus::Tombstoned);
    MIRA_CHECK(sends == 1 && checks == 1 && script.outward->recorded().size() == 1);
    return 0;
}

int choose_inputs(bool overflow) {
    Deployment deployment;
    auto &config = deployment.config;
    DeploymentScript script;
    if (overflow)
        script.profile.capabilities.limits.max_context_tokens = 40000;
    config.environment = std::make_shared<adapters::simulator::SimulatorEnvironment>();
    config.models = {scripted_entry("main", script)};
    config.routes = {{"first", "chat", "room"}, {"second", "mail", "inbox"}};
    config.channel.authorized = [](const HostRoute &, HostAccess) { return true; };
    script.outward->resolve_tool_names = true;
    script.outward->blocked = true;
    const std::string body = std::string(511, 'a') + "中文" + std::string(3900, 'b') + "end-marker";
    std::vector<std::string> ids;
    std::vector<std::string> expected;
    {
        auto opened = ServiceStorage::open(config);
        MIRA_CHECK(opened);
        auto &storage = opened.value();
        auto agents = ServiceAgents::assemble(config, storage);
        MIRA_CHECK(agents && !agents.value().roles.loop.external_publisher);
        MiraRuntime runtime(config.executor, storage.runtime_id);
        MIRA_CHECK(runtime.initialize(config.environment, 3s, storage.principal));
        const auto configured = std::move(agents).value().configure(runtime);
        if (!configured)
            std::cerr << configured.error().safe_message << '\n';
        MIRA_CHECK(configured);
        const auto submit = [&](std::size_t n, std::string content) {
            return storage.receive(
                config, runtime,
                {{config.routes[n % 2], std::to_string(n)}, std::move(content), {}},
                {std::chrono::steady_clock::now() + 5s, {}});
        };
        MIRA_CHECK(!submit(17, "prior-batch").reason && script.outward->wait_entered());
        const std::size_t count = overflow ? 12 : 3;
        for (std::size_t n = 1; n <= count; ++n) {
            auto receipt = submit(n, n == 2 ? body
                                            : "short-" + std::to_string(n) + ";" +
                                                  std::string(overflow ? 3500 : 0, 's'));
            MIRA_CHECK(receipt.acceptance && !receipt.reason);
            ids.push_back(receipt.acceptance->to_string());
        }
        const auto read = to_json_string(JsonValue::Object{{"input_reference", ids[1]}});
        const auto ignore = to_json_string(
            JsonValue::Object{{"input_reference", ids[0]}, {"same_source", overflow}});
        {
            std::lock_guard lock(script.outward->mutex);
            script.outward->script = {
                text_response("initial"), commitment_tool_call("context_recall", read),
                commitment_tool_call("context_remove", ignore), text_response("done")};
        }
        script.outward->release();
        MIRA_CHECK(
            wait_for_events(*storage.events, storage.runtime_id, "MiraAgentRoleCheckpoint", 2));
        auto requests = script.outward->recorded();
        MIRA_CHECK(requests.size() == 4);
        const auto display = request_text(requests[1]);
        MIRA_CHECK(display.find("end-marker") == std::string::npos);
        MIRA_CHECK(display.find("\"content_bytes\":" + std::to_string(body.size())) !=
                   std::string::npos);
        for (const auto &id : ids)
            MIRA_CHECK(display.find(id) != std::string::npos);
        if (!overflow) {
            MIRA_CHECK(display.find("short-1;") < display.find(std::string(511, 'a')));
            MIRA_CHECK(display.find(std::string(511, 'a')) < display.find("short-3;"));
            MIRA_CHECK(display.find("\"preview\":true") != std::string::npos &&
                       display.find("中文") == std::string::npos);
        } else {
            MIRA_CHECK(display.find("\"source\":\"first\",\"inputs\":[{\"order\":2") !=
                       std::string::npos);
            MIRA_CHECK(display.find(ids[2]) < display.find(ids[1]));
            MIRA_CHECK(display.find(std::string(100, 's')) == std::string::npos);
        }
        const auto *selected = last_result(requests[2]);
        MIRA_CHECK(selected && !selected->failed && selected->result.find("content") &&
                   *selected->result.find("content") == JsonValue{body});
        const auto *removed = last_result(requests[3]);
        MIRA_CHECK(removed && !removed->failed && removed->result.find("ignored") &&
                   *removed->result.find("ignored") == JsonValue{overflow ? 6 : 1});
        const auto remaining = request_text(requests[3]);
        for (std::size_t n = 0; n < count; ++n) {
            const bool ignored = overflow ? n % 2 == 0 : n == 0;
            MIRA_CHECK((remaining.find(ids[n]) == std::string::npos) == ignored);
        }
        MIRA_CHECK(remaining.find("prior-batch") != std::string::npos);
        for (const auto &item : requests[3].input)
            if (item.provenance.source == "mira.role.message.v1")
                for (const auto &part : item.content)
                    expected.push_back(std::get<TextPart>(part).text);
        MIRA_CHECK(expected.size() > 1);
        MIRA_CHECK(!submit(15, "new-same-source").reason);
        MIRA_CHECK(
            wait_for_events(*storage.events, storage.runtime_id, "MiraAgentRoleCheckpoint", 3));
        MIRA_CHECK(runtime.close_agent_role_runtime(3s));
        MIRA_CHECK(request_text(script.outward->recorded().back()).find("new-same-source") !=
                   std::string::npos);
        MIRA_CHECK(runtime.finish_shutdown().clean);
    }
    auto reopened = ServiceStorage::open(config);
    MIRA_CHECK(reopened);
    auto pending = reopened.value().pending_work();
    MIRA_CHECK(pending && pending.value().inputs.empty());
    auto read = reopened.value().role_config().loop.read_input;
    auto ignored = read(*EventId::parse(ids.front()));
    MIRA_CHECK(ignored && ignored.value().find("short-1;") != std::string::npos);
    auto &storage = reopened.value();
    auto page = storage.events->read({agent_role_session(storage.runtime_id), {}, 4096});
    MIRA_CHECK(page);
    for (const auto &event : page.value().events)
        if (event.payload.type == "MiraAgentRoleCheckpoint") {
            MIRA_CHECK(event.payload.data.find("short-") == std::string::npos);
            MIRA_CHECK(event.payload.data.find("prior-batch") == std::string::npos);
            MIRA_CHECK(event.payload.data.find("end-marker") == std::string::npos);
        }
    auto agents = ServiceAgents::assemble(config, storage);
    MiraRuntime runtime(config.executor, storage.runtime_id);
    MIRA_CHECK(agents && runtime.initialize(config.environment, 3s, storage.principal));
    MIRA_CHECK(std::move(agents).value().configure(runtime));
    auto next = storage.receive(config, runtime, {{config.routes.front(), "18"}, "continue", {}},
                                {std::chrono::steady_clock::now() + 5s, {}});
    MIRA_CHECK(next.acceptance && !next.reason);
    MIRA_CHECK(wait_for_events(*storage.events, storage.runtime_id, "MiraAgentRoleCheckpoint", 4));
    MIRA_CHECK(runtime.close_agent_role_runtime(3s) && runtime.finish_shutdown().clean);
    const auto requests = script.outward->recorded();
    MIRA_CHECK(requests.size() == 6);
    const auto restored = request_text(requests.back());
    MIRA_CHECK(restored.find(ids.front()) == std::string::npos);
    std::size_t offset = 0;
    for (const auto &part : expected) {
        const auto found = restored.find(part, offset);
        MIRA_CHECK(found != std::string::npos);
        offset = found + part.size();
    }
    return 0;
}

int pages_after_reopen() {
    Deployment deployment;
    auto &config = deployment.config;
    DeploymentScript script;
    config.environment = std::make_shared<adapters::simulator::SimulatorEnvironment>();
    config.models = {scripted_entry("main", script)};
    config.routes = {{"source", "chat", "room"}};
    config.channel.authorized = [](const HostRoute &, HostAccess) { return true; };
    script.outward->resolve_tool_names = true;
    const auto split = script.profile.capabilities.limits.max_context_tokens / 4 - 1;
    const auto body = std::string(split, 'p') + "末尾";
    std::string reference;
    for (int restart : {0, 1, 2}) {
        if (restart == 2) // A different page size must not change what was already read.
            script.profile.capabilities.limits.max_context_tokens *= 2;
        auto opened = ServiceStorage::open(config);
        MIRA_CHECK(opened);
        auto &storage = opened.value();
        auto agents = ServiceAgents::assemble(config, storage);
        MiraRuntime runtime(config.executor, storage.runtime_id);
        MIRA_CHECK(runtime.initialize(config.environment, 3s, storage.principal));
        MIRA_CHECK(agents && std::move(agents).value().configure(runtime));
        if (restart == 1) {
            const auto page = [&](std::size_t offset) {
                return commitment_tool_call("context_recall", to_json_string(JsonValue::Object{
                                                                  {"input_reference", reference},
                                                                  {"offset_bytes", offset}}));
            };
            script.outward->script = {text_response("first"), page(0), page(split),
                                      text_response("done")};
        }
        auto receipt = storage.receive(config, runtime,
                                       {{config.routes.front(), std::to_string(restart)},
                                        restart ? "read previous" : body,
                                        {}},
                                       {std::chrono::steady_clock::now() + 5s, {}});
        MIRA_CHECK(receipt.acceptance && !receipt.reason);
        if (!restart)
            reference = receipt.acceptance->to_string();
        MIRA_CHECK(wait_for_events(*storage.events, storage.runtime_id, "MiraAgentRoleCheckpoint",
                                   restart + 1));
        MIRA_CHECK(runtime.close_agent_role_runtime(3s));
        MIRA_CHECK(runtime.finish_shutdown().clean);
        if (restart == 2) {
            auto log = storage.events->read({agent_role_session(storage.runtime_id), {}, 4096});
            MIRA_CHECK(log);
            for (const auto &event : log.value().events)
                if (event.payload.type == "MiraAgentRoleCheckpoint") {
                    MIRA_CHECK(event.payload.data.find(std::string(48, 'p')) == std::string::npos);
                    MIRA_CHECK(event.payload.data.find("末尾") == std::string::npos);
                }
        }
    }
    const auto requests = script.outward->recorded();
    MIRA_CHECK(requests.size() == 5 &&
               request_text(requests[1]).find(reference) != std::string::npos);
    const auto *first = last_result(requests[2]);
    const auto *last = last_result(requests[3]);
    MIRA_CHECK(first && last && !first->failed && !last->failed);
    MIRA_CHECK(first->result.find("next_offset_bytes") &&
               *first->result.find("next_offset_bytes") == JsonValue{split});
    MIRA_CHECK(!last->result.find("next_offset_bytes") && first->result.find("content") &&
               last->result.find("content"));
    MIRA_CHECK(*first->result.find("content")->as_string() +
                   *last->result.find("content")->as_string() ==
               body);
    std::vector<const ToolResultPart *> restored;
    for (const auto &item : requests[4].input)
        for (const auto &part : item.content)
            if (const auto *result = std::get_if<ToolResultPart>(&part))
                restored.push_back(result);
    MIRA_CHECK(restored.size() == 2);
    MIRA_CHECK(restored[0]->provider_call_id.value == first->provider_call_id.value &&
               restored[0]->result == first->result);
    MIRA_CHECK(restored[1]->provider_call_id.value == last->provider_call_id.value &&
               restored[1]->result == last->result);
    return 0;
}

int overview_cannot_fit() {
    Deployment deployment;
    auto &config = deployment.config;
    DeploymentScript script;
    script.profile.capabilities.limits.max_context_tokens = 40000;
    config.environment = std::make_shared<adapters::simulator::SimulatorEnvironment>();
    config.models = {scripted_entry("main", script)};
    config.routes = {{std::string(41000, 's'), "chat", "room"}};
    config.channel.authorized = [](const HostRoute &, HostAccess) { return true; };
    auto opened = ServiceStorage::open(config);
    MIRA_CHECK(opened);
    auto &storage = opened.value();
    auto agents = ServiceAgents::assemble(config, storage);
    MiraRuntime runtime(config.executor, storage.runtime_id);
    MIRA_CHECK(runtime.initialize(config.environment, 3s, storage.principal));
    MIRA_CHECK(agents && std::move(agents).value().configure(runtime));
    auto receipt = storage.receive(config, runtime, {{config.routes.front(), "1"}, "original", {}},
                                   {std::chrono::steady_clock::now() + 5s, {}});
    MIRA_CHECK(receipt.acceptance && !receipt.reason);
    MIRA_CHECK(wait_for_events(*storage.events, storage.runtime_id, "MiraAgentRoleLoopSettled", 1));
    const auto closed = runtime.close_agent_role_runtime(3s);
    MIRA_CHECK(!closed && closed.error().domain == "mira.context" &&
               closed.error().domain_code ==
                   static_cast<std::int32_t>(ContextDomainCode::MinimumSetTooLarge));
    auto pending = storage.pending_work();
    MIRA_CHECK(pending && pending.value().inputs.size() == 1 &&
               pending.value().inputs[0].input_id == receipt.acceptance->to_string());
    MIRA_CHECK(script.outward->recorded().empty() && !runtime.finish_shutdown().clean);
    return 0;
}

// A reminder goes through the real send_message tool, timer, inbox and model gateway.
int revisit_input(bool restart) {
    Deployment deployment;
    auto &config = deployment.config;
    DeploymentScript script;
    config.environment = std::make_shared<adapters::simulator::SimulatorEnvironment>();
    config.models = {scripted_entry("main", script)};
    config.routes = {{"source", "chat", "room"}};
    config.channel.authorized = [](const HostRoute &, HostAccess) { return true; };
    auto &probe = *script.outward;
    probe.resolve_tool_names = true;
    probe.blocked = true;
    const auto body = restart ? std::string("original") : "long-original" + std::string(5000, 'a');
    std::string reference;
    WallTimePoint due;
    for (int pass = 0; pass <= (restart ? 3 : 0); ++pass) {
        if (pass == 1)
            std::this_thread::sleep_until(due + 20ms);
        auto opened = ServiceStorage::open(config);
        MIRA_CHECK(opened);
        auto &storage = opened.value();
        auto agents = ServiceAgents::assemble(config, storage);
        MIRA_CHECK(agents && agents.value().unstarted.empty());
        if (restart && pass == 0) {
            agents.value().roles.loop.memory_time_window = 1ms;
            agents.value().roles.loop.memory_time_scan_interval = 50ms;
        }
        MiraRuntime runtime(config.executor, storage.runtime_id);
        MIRA_CHECK(runtime.initialize(config.environment, 3s, storage.principal));
        MIRA_CHECK(std::move(agents).value().configure(runtime));
        const auto submit = [&](std::string name, std::string text) {
            return storage.receive(config, runtime,
                                   {{config.routes.front(), name}, std::move(text), {}},
                                   {std::chrono::steady_clock::now() + 5s, {}});
        };
        const auto wait = [&](std::string type, int count) {
            return wait_for_events(*storage.events, storage.runtime_id, std::move(type), count);
        };
        const auto count = [&](std::string type) {
            auto events = storage.events->read({agent_role_session(storage.runtime_id), {}, 4096});
            if (!events)
                return -1;
            return static_cast<int>(
                std::ranges::count_if(events.value().events, [&](const auto &event) {
                    return event.payload.type == type;
                }));
        };
        if (pass == 0) {
            auto receipt = submit("first", body);
            MIRA_CHECK(receipt.acceptance && !receipt.reason && probe.wait_entered());
            reference = receipt.acceptance->to_string();
            due = Timestamp::now().wall + 1200ms;
            JsonValue args{JsonValue::Object{
                {"recipient", "self"},
                {"input_reference", reference},
                {"send_at_unix_nanos",
                 std::chrono::duration_cast<std::chrono::nanoseconds>(due.time_since_epoch())
                     .count()}}};
            if (!restart)
                args.set("content", "follow up");
            {
                std::lock_guard lock(probe.mutex);
                probe.script = {commitment_tool_call("send_message", to_json_string(args)),
                                text_response("later")};
                if (!restart) {
                    probe.script.push_back(commitment_tool_call(
                        "context_recall",
                        to_json_string(JsonValue::Object{{"input_reference", reference}})));
                    probe.script.push_back(text_response("revisited"));
                    probe.script.push_back(text_response("ordinary"));
                }
            }
            probe.release();
            MIRA_CHECK(wait("MiraAgentRoleCheckpoint", 1));
            auto requests = probe.recorded();
            MIRA_CHECK(requests.size() == 2);
            const auto *result = last_result(requests.back());
            MIRA_CHECK(result && !result->failed && result->result.find("pending_input") &&
                       *result->result.find("pending_input") == JsonValue{reference});
            MIRA_CHECK(count("MiraAgentMessageScheduled") == 1 &&
                       count("MiraAgentMessageDelivered") == 0);
            auto events = storage.events->read({agent_role_session(storage.runtime_id), {}, 4096});
            MIRA_CHECK(events);
            for (const auto &event : events.value().events)
                if (event.payload.type == "MiraAgentMessageScheduled") {
                    MIRA_CHECK(event.payload.data.find(reference) != std::string::npos);
                    MIRA_CHECK(event.payload.data.find("original") == std::string::npos);
                }
            {
                std::lock_guard lock(probe.mutex);
                probe.released = probe.entered = false;
            }
            if (restart) {
                // The original may leave working history while its reminder is pending.
                MIRA_CHECK(wait("MiraAgentRoleMemoryTimeWindowRecorded", 1));
                MIRA_CHECK(Timestamp::now().wall < due);
            } else {
                MIRA_CHECK(!submit("busy", "busy input").reason && probe.wait_entered());
                MIRA_CHECK(!submit("a", "ordinary-a").reason && !submit("b", "ordinary-b").reason);
                MIRA_CHECK(Timestamp::now().wall < due);
                MIRA_CHECK(wait("MiraAgentRoleMessageOffered", 5));
                MIRA_CHECK(probe.recorded().size() == 3 && count("MiraAgentMessageDelivered") == 0);
                probe.release();
                MIRA_CHECK(wait("MiraAgentRoleCheckpoint", 3));
                requests = probe.recorded();
                MIRA_CHECK(requests.size() == 5);
                const auto *read = last_result(requests[3]);
                MIRA_CHECK(read && !read->failed && read->result.find("content") &&
                           *read->result.find("content") == JsonValue{body});
                const auto &part = std::get<TextPart>(requests[3].input.back().content.front());
                auto reminder = parse_json(part.text);
                MIRA_CHECK(reminder && reminder.value().find("reminder") &&
                           *reminder.value().find("reminder") == JsonValue{"follow up"});
                MIRA_CHECK(reminder.value().find("preview") &&
                           reminder.value().find("input_reference") &&
                           *reminder.value().find("input_reference") == JsonValue{reference});
                MIRA_CHECK(request_text(requests[3]).find("ordinary-a") == std::string::npos);
                const auto normal = request_text(requests[4]);
                MIRA_CHECK(normal.find("ordinary-a") < normal.find("ordinary-b") &&
                           normal.find("ordinary-b") != std::string::npos);
                MIRA_CHECK(count("MiraAgentMessageDelivered") == 1 &&
                           count("MiraExternalInputAccepted") == 4);
                MIRA_CHECK(count("RoleMessageInjected") == 4 &&
                           count("MiraAgentReminderInjected") == 1);
            }
        } else if (pass == 1) {
            // Closing during inference must not settle an enqueued or injected reminder.
            MIRA_CHECK(probe.wait_entered());
            MIRA_CHECK(count("MiraAgentMessageDelivered") == 0);
        } else {
            if (pass == 2)
                MIRA_CHECK(wait("MiraAgentMessageDelivered", 1));
            MIRA_CHECK(count("MiraAgentMessageDelivered") == 1 &&
                       count("MiraExternalInputAccepted") == 1);
            MIRA_CHECK(count("MiraAgentRoleMessageOffered") == 3);
            MIRA_CHECK(count("RoleMessageInjected") == 1 &&
                       count("MiraAgentReminderInjected") == 2);
            auto requests = probe.recorded();
            MIRA_CHECK(requests.size() == 4);
            const auto &text =
                std::get<TextPart>(requests.back().input.back().content.front()).text;
            MIRA_CHECK(text.find("\"reminder\":\"\"") != std::string::npos &&
                       text.find(reference) != std::string::npos &&
                       text.find(body) != std::string::npos);
        }
        MIRA_CHECK(runtime.close_agent_role_runtime(3s));
        if (pass == 1) {
            MIRA_CHECK(count("MiraAgentMessageDelivered") == 0);
            probe.release();
        }
        MIRA_CHECK(runtime.finish_shutdown().clean);
    }
    return 0;
}

int forget_live_originals(bool invalid_erasure) {
    Deployment deployment;
    auto &config = deployment.config;
    DeploymentScript script;
    auto &probe = *script.outward;
    probe.resolve_tool_names = probe.blocked = true;
    config.environment = std::make_shared<adapters::simulator::SimulatorEnvironment>();
    config.models = {scripted_entry("main", script)};
    config.routes = {{"first", "chat", "room"}};
    config.channel.authorized = [](const HostRoute &, HostAccess) { return true; };
    std::vector<OperationId> sent;
    config.channel.send = [&](const HostRoute &, std::string_view, const OperationContext &ctx,
                              const PublicationHandoff &handoff) {
        if (!handoff())
            return DeliveryState::NotSent;
        sent.push_back(ctx.operation);
        return DeliveryState::Delivered;
    };
    auto opened = ServiceStorage::open(config);
    MIRA_CHECK(opened);
    auto &storage = opened.value();
    auto agents = ServiceAgents::assemble(config, storage);
    MiraRuntime runtime(config.executor, storage.runtime_id);
    MIRA_CHECK(runtime.initialize(config.environment, 3s, storage.principal));
    MIRA_CHECK(agents && std::move(agents).value().configure(runtime));
    const auto submit = [&](std::string id, std::string body) {
        return storage.receive(config, runtime, {{config.routes.front(), id}, std::move(body), {}},
                               {std::chrono::steady_clock::now() + 5s, {}});
    };
    const auto settled = [&](int n) {
        return wait_for_events(*storage.events, storage.runtime_id, "MiraAgentRoleCheckpoint", n);
    };
    std::string body = "preview713";
    body.resize(5000, 'a');
    const auto first = submit("1", body + "page942");
    MIRA_CHECK(first.acceptance && probe.wait_entered());
    {
        std::lock_guard lock(probe.mutex);
        const auto read = to_json_string(JsonValue::Object{
            {"input_reference", first.acceptance->to_string()}, {"offset_bytes", 5000}});
        probe.script = {commitment_tool_call("context_recall", read),
                        publish_external_call("room", "outbound381"), text_response("noted620"),
                        text_response("continued"), text_response("done")};
    }
    probe.release();
    MIRA_CHECK(settled(1) && sent.size() == 1);
    if (invalid_erasure) {
        // A wrong erasure reason is data loss, not permission to reuse the old copy.
        auto accepted = storage.events->find(EventId{*first.acceptance});
        MIRA_CHECK(accepted && accepted.value());
        auto data = parse_json(accepted.value()->payload.data);
        auto ref = data ? sensitive_json_artifact(data.value()) : std::nullopt;
        MIRA_CHECK(ref && storage.artifacts->erase({ref->id, "unrelated"}));
        auto next = submit("2", "pending");
        MIRA_CHECK(!next.reason && next.acceptance && settled(2));
        auto closed = runtime.close_agent_role_runtime(3s);
        MIRA_CHECK(!closed && closed.error().code == ErrorCode::DataLoss);
        auto pending = storage.pending_work();
        MIRA_CHECK(pending && pending.value().inputs.size() == 1 &&
                   pending.value().inputs.front().input_id == next.acceptance->to_string());
        MIRA_CHECK(probe.recorded().size() == 3 && !runtime.finish_shutdown().clean);
        return 0;
    }
    const auto events = storage.events->read({agent_role_session(storage.runtime_id), {}, 4096});
    MIRA_CHECK(events);
    std::vector<EventId> injected;
    for (const auto &event : events.value().events)
        if (event.payload.type == "RoleMessageInjected")
            injected.push_back(event.event_id);
    MIRA_CHECK(injected.size() == 1);

    // Erase independently while the same role still owns its working history.
    const auto source = storage.events->find(injected.front());
    MIRA_CHECK(source && source.value());
    const auto &event = *source.value();
    MIRA_CHECK(storage.events->append(
        {EventId::generate(),
         storage.runtime_id,
         event.session_id,
         event.task_id,
         {"mira.memory-agent.completed.v1",
          to_json_string(JsonValue::Object{
              {"mode", 1}, {"through_sequence", std::to_string(event.session_sequence)}}),
          EventClass::State}}));
    auto erased = storage.memory->expire_input(event.event_id, EventId{*first.acceptance}, make_control_context());
    MIRA_CHECK(erased && erased.value());
    MIRA_CHECK(!submit("2", "survivor857").reason && settled(2));
    ErasureRequest erase;
    erase.record = MemoryId{sent.front().value};
    erase.reason = "retention";
    const auto removed = storage.memory->erase(erase);
    MIRA_CHECK(removed && removed.value().counts.artifacts_erased == 1);
    MIRA_CHECK(!submit("3", "follow up").reason && settled(3));
    MIRA_CHECK(runtime.close_agent_role_runtime(3s) && runtime.finish_shutdown().clean);
    const auto requests = probe.recorded();
    MIRA_CHECK(requests.size() == 5 && sent.size() == 1);
    const auto full = [&](std::size_t i) {
        return to_json_string(model_request_to_json(requests[i]));
    };
    const auto before = full(2), middle = full(3), after = full(4);
    MIRA_CHECK(before.find("preview713") != std::string::npos &&
               before.find("page942") != std::string::npos &&
               before.find("outbound381") != std::string::npos);
    MIRA_CHECK(middle.find("preview713") == std::string::npos &&
               middle.find("page942") == std::string::npos &&
               middle.find("forgotten") != std::string::npos &&
               middle.find("outbound381") != std::string::npos);
    MIRA_CHECK(after.find("preview713") == std::string::npos &&
               after.find("page942") == std::string::npos &&
               after.find("outbound381") == std::string::npos &&
               after.find("survivor857") != std::string::npos &&
               after.find("noted620") != std::string::npos &&
               after.find(sent.front().to_string()) != std::string::npos);
    return 0;
}
} // namespace

int main() {
    MIRA_CHECK(forget_live_originals(false) == 0);
    MIRA_CHECK(forget_live_originals(true) == 0);
    MIRA_CHECK(explicit_channel_publication() == 0);
    MIRA_CHECK(reconcile_channel_publications() == 0);
    MIRA_CHECK(resume_publication_memory() == 0);
    MIRA_CHECK(revisit_input(false) == 0);
    MIRA_CHECK(revisit_input(true) == 0);
    MIRA_CHECK(choose_inputs(false) == 0);
    MIRA_CHECK(choose_inputs(true) == 0);
    MIRA_CHECK(pages_after_reopen() == 0);
    MIRA_CHECK(overview_cannot_fit() == 0);
    return 0;
}

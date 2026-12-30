#include "managed_fixture.hpp"

#include <mira/social_profile.hpp>

namespace {
ModelResponse done() { return text_response(R"({"action":"done","reason":"checked"})"); }
int parent_child() {
    PublicDeployment d;
    d.script.outward->script = {send_message_call("decision", "delegate"), text_response("noted")};
    auto &decision = *d.script.decision;
    auto &task = *d.script.task;
    decision.resolve_tool_names = task.resolve_tool_names = true;
    decision.script = {create_task_call(), text_response("started")};
    task.script = {
        commitment_tool_call("spawn_agent", R"({"profile":"task","prompt":"check inventory"})")};
    task.continuation = [](const ModelRequest &request) {
        return request.output_contract.mode == OutputMode::StrictJsonSchema
                   ? done()
                   : text_response("inventory-713");
    };
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened);
    MIRA_CHECK(completed(*opened.value(), opened.value()->receive(d.first, wait_limit())));
    MIRA_CHECK(wait_logged(d, "MiraTaskAgentSettled"));
    MIRA_CHECK(opened.value()->close(wait_limit()));
    const auto requests = task.recorded();
    MIRA_CHECK(requests.size() >= 3);
    MIRA_CHECK(request_text(requests.back()).find("inventory-713") != std::string::npos);
    MIRA_CHECK(in_order(d, {"SubagentSpawned", "SubagentSettled", "SubagentResultClaimed",
                            "SubagentResultUsedForJudgment", "MiraTaskAgentSettled"}));
    for (const auto &request : requests)
        if (request.output_contract.mode != OutputMode::StrictJsonSchema)
            for (const auto &tool : request.tools)
                MIRA_CHECK(tool.wire_name != "spawn_agent" && tool.wire_name != "publish_external");
    return 0;
}
bool reached(SubagentProbe &probe, size_t n) {
    std::unique_lock lock(probe.mutex);
    return probe.cv.wait_for(lock, 5s, [&] { return probe.requests.size() >= n; });
}
int register_goal(PublicDeployment &d, JsonValue &goal, bool autonomous, bool recurring = false) {
    auto &decision = *d.script.decision;
    decision.resolve_tool_names = true;
    d.script.outward->script = {send_message_call("decision", "review"), text_response("noted")};
    JsonValue::Object args{{"title", "restock inventory"}, {"autonomous", autonomous}};
    if (recurring) {
        args.emplace_back("due_at_unix_nanos", wall_nanos(Timestamp::now().wall + 1s));
        args.emplace_back("interval_ms", 1500);
    } else if (!autonomous)
        args.emplace_back("due_at_unix_nanos", wall_nanos(Timestamp::now().wall + 1h));
    decision.script = {commitment_tool_call("commitment_create", to_json_string(args)),
                       commitment_tool_call("commitment_list", "{}"), text_response("saved")};
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened);
    MIRA_CHECK(completed(*opened.value(), opened.value()->receive(d.first, wait_limit())));
    MIRA_CHECK(reached(decision, 3));
    MIRA_CHECK(opened.value()->close(wait_limit()));
    const auto requests = decision.recorded();
    auto *list = receipt(requests.back());
    MIRA_CHECK(list && list->result.find("commitments"));
    auto *items = list->result.find("commitments")->as_array();
    MIRA_CHECK(items && items->size() == 1);
    goal = items->front();
    MIRA_CHECK(goal.find("autonomous") && *goal.find("autonomous") == JsonValue{autonomous});
    return 0;
}
ModelResponse bound(const JsonValue &goal, std::string tool, JsonValue::Object args) {
    args.emplace_back(tool == "create_task" || tool == "publish_external" ? "commitment_id" : "id",
                      *goal.find("id"));
    args.emplace_back("revision", *goal.find("revision"));
    return commitment_tool_call(tool, to_json_string(args));
}
int check_change(PublicDeployment &d, bool notify, bool task_cancelled = false) {
    auto storage = ServiceStorage::open(d.config);
    MIRA_CHECK(storage);
    auto &events = *storage.value().events;
    for (auto type : {"MiraGoalNotificationDecision", "MiraTaskAgentSettled"}) {
        const bool decision = std::string_view{type} == "MiraGoalNotificationDecision";
        if (!decision && !task_cancelled)
            continue;
        auto sources = events.read_sources({type, storage.value().runtime_id});
        MIRA_CHECK(sources && sources.value().sources.size() == 1);
        auto page = events.read({sources.value().sources.front().session, {}, 4096});
        MIRA_CHECK(page);
        int count = 0;
        for (const auto &event : page.value().events) {
            if (event.payload.type != type)
                continue;
            ++count;
            auto data = parse_json(event.payload.data);
            MIRA_CHECK(data && !data.value().find("settlement_error"));
            auto *value = data.value().find(decision ? "notify" : "outcome");
            MIRA_CHECK(value && *value == (decision ? JsonValue{notify} : JsonValue{"Cancelled"}));
        }
        MIRA_CHECK(count == 1);
    }
    return 0;
}
int cancel_delegation() {
    PublicDeployment d;
    JsonValue goal;
    MIRA_CHECK(register_goal(d, goal, true) == 0);
    auto &decision = *d.script.decision;
    auto &task = *d.script.task;
    task.resolve_tool_names = true;
    std::promise<void> entered;
    auto ready = entered.get_future();
    decision.script.push_back(bound(goal, "create_task", {{"goal", "check supplies"}}));
    bool requested = false, late = false;
    decision.continuation = [&](const ModelRequest &) {
        if (requested || ready.wait_for(4s) != std::future_status::ready)
            return text_response("reviewed");
        requested = true;
        return bound(goal, "commitment_cancel", {{"notify", false}});
    };
    task.script = {
        commitment_tool_call("spawn_agent", R"({"profile":"task","prompt":"check inventory"})")};
    task.continuation = [&](const ModelRequest &request) {
        if (request.output_contract.mode == OutputMode::StrictJsonSchema)
            return done();
        entered.set_value();
        late = wait_logged(d, "MiraGoalNotificationDecision");
        return text_response("late inventory");
    };
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened && wait_logged(d, "MiraTaskAgentSettled"));
    MIRA_CHECK(opened.value()->close(wait_limit()));
    MIRA_CHECK(requested && late);
    MIRA_CHECK(check_change(d, false, true) == 0);
    MIRA_CHECK(in_order(d, {"SubagentSpawned", "MiraGoalNotificationDecision", "SubagentSettled",
                            "MiraTaskAgentSettled"}));
    MIRA_CHECK(!logged(journal(d), "SubagentResultUsedForJudgment"));
    const auto count = decision.recorded().size();
    opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened && opened.value()->close(wait_limit()));
    MIRA_CHECK(decision.recorded().size() == count);
    return 0;
}
int resume_goal(bool interrupted) {
    PublicDeployment d;
    JsonValue goal;
    MIRA_CHECK(register_goal(d, goal, true) == 0);
    auto &decision = *d.script.decision;
    auto &task = *d.script.task;
    task.resolve_tool_names = true;
    decision.script.push_back(
        bound(goal, "create_task",
              {{"goal", "inspect stock"}, {"constraints", JsonValue::Array{"keep tags"}}}));
    decision.script.push_back(text_response("started"));
    task.script = {
        text_response(R"({"action":"tap","x":0.4,"y":0.6,"reason":"open stock"})"),
        commitment_tool_call("spawn_agent", R"({"profile":"task","prompt":"check inventory"})")};
    task.continuation = [](const ModelRequest &request) {
        return request.output_contract.mode == OutputMode::StrictJsonSchema
                   ? text_response(
                         R"({"action":"done","effect_confirmed":true,"reason":"checked"})")
                   : text_response("inventory-713");
    };
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened && reached(decision, 5));
    MIRA_CHECK(wait_logged(d, "MiraTaskAgentSettled"));
    MIRA_CHECK(opened.value()->close(wait_limit()));
    auto requests = decision.recorded();
    MIRA_CHECK(request_text(requests[3]).find("Review pending goal:") != std::string::npos);
    auto *created = receipt(requests[4]);
    MIRA_CHECK(created && created->result.find("task_id"));
    auto prior = *created->result.find("task_id");
    auto count = task.recorded().size();
    if (interrupted) {
        MIRA_CHECK(interrupt_after(d, "SubagentResultClaimed"));
        MIRA_CHECK(!logged(journal(d), "SubagentResultUsedForJudgment"));
    }
    decision.script.push_back(bound(goal, "create_task", {{"resume_task_id", prior}}));
    decision.script.push_back(text_response("resumed"));
    auto before = std::filesystem::file_size(journal(d));
    opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened && reached(decision, 7));
    requests = decision.recorded();
    MIRA_CHECK(request_text(requests[5]).find(*prior.as_string()) != std::string::npos);
    auto *resumed = receipt(requests[6]);
    MIRA_CHECK(resumed && !resumed->failed && resumed->result.find("task_id") &&
               *resumed->result.find("task_id") != prior);
    MIRA_CHECK(wait_logged(d, "MiraTaskAgentSettled", before));
    MIRA_CHECK(opened.value()->close(wait_limit()));
    auto attempts = task.recorded();
    MIRA_CHECK(attempts.size() == count + 1);
    const auto text = request_text(attempts.back());
    for (auto token : {"inspect stock", "keep tags", "inventory-713", "ActionReceipt", "completed"})
        MIRA_CHECK(text.find(token) != std::string::npos);
    if (!interrupted)
        MIRA_CHECK(text.find("VerificationResult") != std::string::npos);
    MIRA_CHECK(
        std::static_pointer_cast<adapters::simulator::SimulatorEnvironment>(d.config.environment)
            ->executed_inputs()
            .size() == 1);
    return 0;
}
bool memory_sql(const PublicDeployment &d, const char *statement) {
    const auto path = d.config.data_directory / d.config.agent_id.to_string() / "memory.db";
    sqlite3 *db = nullptr;
    const bool ok = sqlite3_open(path.string().c_str(), &db) == SQLITE_OK &&
                    sqlite3_exec(db, statement, nullptr, nullptr, nullptr) == SQLITE_OK;
    return sqlite3_close(db) == SQLITE_OK && ok;
}
int expire_publication(const PublicDeployment &d, OperationId operation) {
    const auto sql = "UPDATE memory_records SET expires_at = recorded_at + 1 WHERE id = '" +
                     operation.to_string() + "'";
    MIRA_CHECK(memory_sql(d, sql.c_str()));
    auto storage = ServiceStorage::open(d.config);
    MIRA_CHECK(storage);
    auto &store = storage.value();
    const auto prior = store.events->find(EventId{operation.value});
    MIRA_CHECK(prior && prior.value());
    const auto prepared = parse_json(prior.value()->payload.data);
    MIRA_CHECK(prepared && prepared.value().find("body"));
    const auto ref = sensitive_json_artifact(*prepared.value().find("body"));
    MIRA_CHECK(ref);
    const auto swept = store.memory->sweep({});
    MIRA_CHECK(swept && swept.value().expired_records_purged == 1);
    const auto state = store.artifacts->inspect_commit(*ref);
    MIRA_CHECK(state && state.value() == FileArtifactCommitState::Erased);
    const auto work = store.pending_work();
    MIRA_CHECK(work && work.value().publications.empty() &&
               work.value().unrecorded_publications.empty());
    if (auto goal = GoalVersion::parse(prepared.value())) {
        const auto &deliveries = work.value().deliveries;
        MIRA_CHECK(deliveries.contains(*goal) && deliveries.at(*goal).delivered &&
                   deliveries.at(*goal).operation == operation);
    }
    MIRA_CHECK(store.close());
    return 0;
}
int reconcile_delivery() {
    PublicDeployment d;
    JsonValue goal;
    MIRA_CHECK(register_goal(d, goal, false) == 0);
    auto &decision = *d.script.decision;
    auto &outward = *d.script.outward;
    int sends = 0, checks = 0;
    OperationId operation;
    d.config.channel.send = [&](const HostRoute &, std::string_view, const OperationContext &ctx,
                                const PublicationHandoff &handoff) {
        if (!handoff())
            return DeliveryState::NotSent;
        ++sends;
        operation = ctx.operation;
        return DeliveryState::Uncertain;
    };
    d.config.channel.lookup = [&](const HostRoute &, OperationId id, const HostWait &) {
        if (id != operation)
            return DeliveryState::Unknown;
        return ++checks < 3 ? DeliveryState::Uncertain : DeliveryState::Delivered;
    };
    for (int i = 0; i < 2; ++i)
        outward.script.push_back(
            bound(goal, "publish_external", {{"destination", "room"}, {"content", "inventory"}}));
    outward.script.push_back(text_response("review"));
    decision.script.push_back(text_response("do not resend"));
    decision.script.push_back(bound(goal, "commitment_fulfill", {{"notify", false}}));
    decision.script.push_back(text_response("settled"));
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened &&
               completed(*opened.value(), opened.value()->receive(d.second, wait_limit())));
    auto report = opened.value()->close(wait_limit());
    MIRA_CHECK(report && sends == 1 && checks == 1 &&
               report.value().pending_effects == std::vector{operation});
    MIRA_CHECK(interrupt_after(d, "MiraExternalPublicationPrepared"));
    opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened && reached(decision, 4));
    MIRA_CHECK(opened.value()->close(wait_limit()));
    MIRA_CHECK(request_text(decision.recorded().back()).find("unresolved") != std::string::npos);
    opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened && reached(decision, 6));
    report = opened.value()->close(wait_limit());
    MIRA_CHECK(report && report.value().pending_effects.empty());
    auto requests = decision.recorded();
    MIRA_CHECK(request_text(requests[4]).find(operation.to_string()) != std::string::npos);
    MIRA_CHECK(request_text(requests[4]).find("delivered") != std::string::npos);
    MIRA_CHECK(receipt(requests[5]) && !receipt(requests[5])->failed);
    MIRA_CHECK(logged(journal(d), "MiraExternalPublicationResolved") &&
               logged(journal(d), "MiraExternalPublicationRemembered"));
    MIRA_CHECK(expire_publication(d, operation) == 0);
    opened = ManagedConversation::open(d.config);
    if (!opened)
        std::cerr << opened.error().safe_message << '\n';
    MIRA_CHECK(opened && opened.value()->close(wait_limit()));
    MIRA_CHECK(sends == 1 && checks == 3 && decision.recorded().size() == 6);
    return 0;
}
int change_at_handoff(bool already_sent) {
    PublicDeployment d;
    JsonValue goal;
    MIRA_CHECK(register_goal(d, goal, false) == 0);
    auto &decision = *d.script.decision;
    auto &outward = *d.script.outward;
    std::promise<void> entered;
    auto ready = entered.get_future();
    int sends = 0;
    bool changed = false;
    d.config.channel.send = [&](const HostRoute &, std::string_view, const OperationContext &,
                                const PublicationHandoff &handoff) {
        if (already_sent && handoff())
            ++sends;
        entered.set_value();
        changed = wait_logged(d, "MiraGoalNotificationDecision");
        if (!already_sent && handoff())
            ++sends;
        return sends ? DeliveryState::Delivered : DeliveryState::NotSent;
    };
    outward.script.push_back(send_message_call("decision", "change plan"));
    outward.script.push_back(
        bound(goal, "publish_external", {{"destination", "room"}, {"content", "inventory"}}));
    outward.script.push_back(text_response("noted"));
    decision.continuation = [&](const ModelRequest &request) {
        if (receipt(request) || ready.wait_for(4s) != std::future_status::ready)
            return text_response("reviewed");
        if (already_sent)
            return bound(goal, "commitment_cancel", {{"notify", true}});
        return bound(goal, "commitment_adjust", {{"title", "new inventory"}, {"notify", false}});
    };
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened &&
               completed(*opened.value(), opened.value()->receive(d.second, wait_limit())));
    MIRA_CHECK(opened.value()->close(wait_limit()));
    MIRA_CHECK(changed && sends == int(already_sent));
    MIRA_CHECK(check_change(d, already_sent) == 0);
    auto requests = outward.recorded();
    auto *result = receipt(requests.back());
    MIRA_CHECK(result && result->failed != already_sent);
    opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened && opened.value()->close(wait_limit()));
    MIRA_CHECK(decision.recorded().size() == 5 && sends == int(already_sent));
    return 0;
}
// Two exchanges, without copying either working stream to decision.
int direct_replies() {
    PublicDeployment d;
    auto &decision = *d.script.decision;
    auto &task = *d.script.task;
    auto &outward = *d.script.outward;
    decision.resolve_tool_names = task.resolve_tool_names = true;
    constexpr int greetings = 12;
    for (int i = 0; i < greetings; ++i)
        outward.script.push_back(text_response("hello"));
    outward.script.push_back(send_message_call("decision", "stock review requested"));
    outward.script.push_back(text_response("noted"));
    decision.script = {create_task_call("ask outward for two stock readings"),
                       text_response("started"), text_response("reviewed")};
    std::string recipient;
    int stage = 0;
    outward.continuation = [&](const ModelRequest &request) {
        const auto text = request_text(request);
        const auto step = stage++;
        if (step % 3 == 0) {
            constexpr std::string_view prefix = R"("sender_task_id":")";
            const auto pos = text.rfind(prefix);
            if (pos == std::string::npos)
                return text_response("no recipient");
            recipient = text.substr(pos + prefix.size(), 32);
            return commitment_tool_call("read", R"({"path":"stock.csv"})");
        }
        if (step % 3 == 1) {
            const auto *row = receipt(request);
            const auto value = step == 1 ? "stock:23" : "stock:42";
            if (row && !row->failed && to_json_string(row->result).find(value) != std::string::npos)
                return send_message_call(recipient, value);
        }
        return text_response("noted");
    };
    int samples = 0;
    d.config.basic_tools.snapshot = [&](std::string_view path,
                                        const OperationContext &) -> std::optional<TextSnapshot> {
        if (path == "stock.csv")
            return TextSnapshot{{"stock", std::to_string(++samples)},
                                std::string(samples == 1 ? "stock:23" : "stock:42") +
                                    std::string(1500, 'x')};
        return {};
    };
    task.script = {send_message_call("outward", "first sample")};
    bool second = false, reported = false;
    task.continuation = [&](const ModelRequest &request) {
        const auto text = request_text(request);
        if (reported)
            return done();
        if (text.find("stock:42") != std::string::npos) {
            reported = true;
            return send_message_call("decision", "both samples checked; decide reorder");
        }
        if (!second && text.find("stock:23") != std::string::npos) {
            second = true;
            return send_message_call("outward", "second sample");
        }
        // Model is still producing its answer when outward queues the reply.
        // The loop must refresh rather than let this provisional done win.
        (void)reached(outward, greetings + 2 + (second ? 6 : 3));
        return done();
    };
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened);
    auto &service = *opened.value();
    for (int i = 0; i < greetings; ++i)
        MIRA_CHECK(completed(
            service, service.receive({{i % 2 ? d.chat : d.other, "hello" + std::to_string(i)},
                                      "greeting-only-" + std::string(512, 'z'),
                                      {}},
                                     wait_limit())));
    MIRA_CHECK(decision.recorded().empty());
    MIRA_CHECK(completed(service, service.receive(d.first, wait_limit())));
    MIRA_CHECK(wait_logged(d, "MiraTaskAgentSettled"));
    MIRA_CHECK(reached(decision, 3));
    MIRA_CHECK(service.close(wait_limit()));
    MIRA_CHECK(samples == 2 && reported);
    const auto decisions = decision.recorded();
    MIRA_CHECK(decisions.size() == 3 &&
               request_text(decisions.back()).find("both samples checked") != std::string::npos);
    for (auto &request : decisions) {
        auto text = request_text(request);
        MIRA_CHECK(text.find("greeting-only-") == std::string::npos &&
                   text.find(std::string(500, 'x')) == std::string::npos);
    }
    auto text = request_text(task.recorded().back());
    MIRA_CHECK(text.find("stock:23") != std::string::npos &&
               text.find("stock:42") != std::string::npos);
    return 0;
}
// Consecutive occurrences retain the plan revision. A previous delivery must not
// suppress the next occurrence, or allow the first to be resent after reopen.
int recurring_delivery() {
    PublicDeployment d;
    JsonValue plan;
    MIRA_CHECK(register_goal(d, plan, false, true) == 0);
    auto &decision = *d.script.decision;
    auto &outward = *d.script.outward;
    decision.continuation = [](const ModelRequest &) { return text_response("reviewed"); };
    std::vector<std::string> sent;
    d.config.channel.send = [&](const HostRoute &, std::string_view body, const OperationContext &,
                                const PublicationHandoff &handoff) {
        if (!handoff())
            return DeliveryState::NotSent;
        sent.emplace_back(body);
        return DeliveryState::Delivered;
    };
    const auto first = *plan.find("due_at_unix_nanos")->as_integer();
    const auto publish = [&](std::int64_t at, std::string content) {
        return bound(
            plan, "publish_external",
            {{"destination", "room"}, {"content", content}, {"occurrence_at_unix_nanos", at}});
    };
    outward.script.push_back(publish(first, "first"));
    outward.script.push_back(publish(first + 1000000, "not an occurrence"));
    outward.script.push_back(publish(first, "repeat"));
    outward.script.push_back(publish(first + 1500000000, "second"));
    outward.script.push_back(text_response("review"));
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened && reached(decision, 5));
    MIRA_CHECK(completed(*opened.value(), opened.value()->receive(d.second, wait_limit())));
    MIRA_CHECK(opened.value()->close(wait_limit()));
    MIRA_CHECK((sent == std::vector<std::string>{"first", "second"}));
    outward.script.push_back(publish(first, "replayed"));
    outward.script.push_back(text_response("noted"));
    opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened &&
               completed(*opened.value(),
                         opened.value()->receive({{d.other, "third"}, "check", {}}, wait_limit())));
    MIRA_CHECK(opened.value()->close(wait_limit()));
    MIRA_CHECK(sent.size() == 2);
    const auto requests = outward.recorded();
    MIRA_CHECK(receipt(requests.back()) && receipt(requests.back())->failed);
    return 0;
}

int check_publication_original(const PublicDeployment &d, OperationId operation) {
    auto storage = ServiceStorage::open(d.config);
    MIRA_CHECK(storage);
    const MemoryScope scope{MemoryScopeKind::Agent, "mira", d.config.agent_id.to_string()};
    auto stored = storage.value().memory->get(MemoryId{operation.value}, scope);
    MIRA_CHECK(stored && stored.value() && stored.value()->version == 1 &&
               stored.value()->evidence);
    const auto &ref = *stored.value()->evidence;
    auto raw = storage.value().artifacts->open({ref.id,
                                                ref.digest,
                                                ref.byte_size,
                                                ref.media_type,
                                                ArtifactEncoding::Utf8,
                                                ref.sensitivity,
                                                {1, 0}});
    MIRA_CHECK(raw);
    const auto &bytes = raw.value().bytes();
    auto original = parse_json({reinterpret_cast<const char *>(bytes.data()), bytes.size()});
    const JsonValue expected{JsonValue::Object{{"operation_id", operation.to_string()},
                                               {"source", d.other.source},
                                               {"channel", d.other.channel},
                                               {"destination", d.other.destination},
                                               {"content", "private-reply"}}};
    MIRA_CHECK(original && original.value() == expected);

    // An accidental loss has no tombstone and must not look like an empty history.
    const auto digest = ref.digest.to_string();
    const auto file = d.config.data_directory / d.config.agent_id.to_string() / "artifacts" /
                      "objects" / digest.substr(0, 2) / digest.substr(2, 2) / digest;
    const auto hidden = file.string() + ".hidden";
    std::filesystem::rename(file, hidden);
    const auto missing = storage.value().history(d.config, d.other, "", wait_limit());
    std::filesystem::rename(hidden, file);
    MIRA_CHECK(!missing && missing.error().code == ErrorCode::DataLoss);
    return 0;
}

// An incoming message is not the address of the action the outward agent chooses.
int remember_direct_delivery() {
    PublicDeployment d;
    d.script.outward->script = {publish_external_call("other", "private-reply"),
                                text_response("not a publication"),
                                publish_external_call("other", "private-reply"),
                                text_response("published again")};
    OperationId operation;
    int sends = 0, lookups = 0;
    d.config.channel.send = [&](const HostRoute &route, std::string_view body,
                                const OperationContext &ctx, const PublicationHandoff &handoff) {
        ++sends;
        if (route != d.other || body != "private-reply" || !handoff())
            return DeliveryState::NotSent;
        operation = ctx.operation;
        return DeliveryState::Delivered;
    };
    d.config.channel.lookup = [&](const HostRoute &, OperationId, const HostWait &) {
        ++lookups;
        return DeliveryState::Unknown;
    };
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened &&
               completed(*opened.value(), opened.value()->receive(d.first, wait_limit())));
    MIRA_CHECK(wait_logged(d, "MiraExternalPublicationRemembered"));
    auto alice = opened.value()->history(d.chat, "", wait_limit());
    auto bob = opened.value()->history(d.other, "", wait_limit());
    MIRA_CHECK(alice && alice.value().entries.size() == 1 &&
               alice.value().entries.front().find(d.first.text) != std::string::npos);
    MIRA_CHECK(bob && bob.value().entries.size() == 1 &&
               bob.value().entries.front().find("private-reply") != std::string::npos);
    MIRA_CHECK(opened.value()->close(wait_limit()));
    MIRA_CHECK(!operation.is_nil());
    MIRA_CHECK(!logged(journal(d), "private-reply"));

    // The memory write survived, its acknowledgement did not.
    MIRA_CHECK(interrupt_after(d, "ToolExecuted"));
    MIRA_CHECK(!logged(journal(d), "MiraExternalPublicationRemembered"));
    opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened && logged(journal(d), "MiraExternalPublicationRemembered"));
    MIRA_CHECK(opened.value()->close(wait_limit()));
    MIRA_CHECK(sends == 1 && lookups == 0 && d.script.inferred == 2);
    MIRA_CHECK(check_publication_original(d, operation) == 0);
    MIRA_CHECK(expire_publication(d, operation) == 0);
    opened = ManagedConversation::open(d.config);
    if (!opened)
        std::cerr << opened.error().safe_message << '\n';
    MIRA_CHECK(opened);
    bob = opened.value()->history(d.other, "", wait_limit());
    alice = opened.value()->history(d.chat, "", wait_limit());
    MIRA_CHECK(bob && bob.value().entries.empty());
    MIRA_CHECK(alice && alice.value().entries.size() == 1 &&
               alice.value().entries.front().find(d.first.text) != std::string::npos);
    auto closed = opened.value()->close(wait_limit());
    MIRA_CHECK(closed && closed.value().pending_effects.empty());
    MIRA_CHECK(sends == 1 && lookups == 0 && d.script.inferred == 2);

    // A new action with the same destination and text is not a replay.
    const auto previous = operation;
    opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened &&
               completed(*opened.value(), opened.value()->receive(d.second, wait_limit())));
    bob = opened.value()->history(d.other, "", wait_limit());
    MIRA_CHECK(bob && bob.value().entries.size() == 1 &&
               bob.value().entries.front().find(operation.to_string()) != std::string::npos);
    MIRA_CHECK(opened.value()->close(wait_limit()));
    MIRA_CHECK(operation != previous && sends == 2 && lookups == 0);
    // Keep the second checkpoint intact across forgetting and a new outward wake.
    MIRA_CHECK(expire_publication(d, operation) == 0);
    opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened &&
               completed(*opened.value(),
                         opened.value()->receive({{d.chat, "3"}, "review", {}}, wait_limit())));
    MIRA_CHECK(opened.value()->close(wait_limit()) && sends == 2 && lookups == 0);
    const auto requests = d.script.outward->recorded();
    MIRA_CHECK(requests.size() == 5);
    const auto &review = requests.back();
    MIRA_CHECK(to_json_string(model_request_to_json(review)).find("private-reply") ==
               std::string::npos);
    const auto *result = receipt(review);
    MIRA_CHECK(result && !result->failed && result->result.find("operation_id") &&
               *result->result.find("operation_id") == JsonValue{operation.to_string()});
    return 0;
}

int social_window() {
    PublicDeployment d;
    d.script.outward->script = {text_response("noted"), text_response("noted"),
                                text_response("noted")};
    const std::string preference = "我不喜欢吃辣。";
    const std::string hearsay = "Alice 很喜欢猫。";
    const std::string connection = "Bob may collaborate with Alice";
    // Close the three turns together, independent of scheduler timing.
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened);
    for (const auto &message :
         std::vector<InboundMessage>{{{d.chat, "1"}, preference + "能推荐摄影镜头吗？", {}},
                                     {{d.other, "1"}, hearsay + "我们在一起拍摄。", {}},
                                     {{d.chat, "2"}, "能推荐一台相机吗？", {}}})
        MIRA_CHECK(completed(*opened.value(), opened.value()->receive(message, wait_limit())));
    MIRA_CHECK(opened.value()->close(wait_limit()) && d.script.memory_calls == 0);
    MIRA_CHECK(memory_sql(
        d, "CREATE TRIGGER fail_relation BEFORE INSERT ON memory_records "
           "WHEN NEW.kind='social-relationship' BEGIN SELECT RAISE(ABORT,'test'); END;"));
    d.script.record_page = [&](const JsonValue::Array &events) -> JsonValue {
        JsonValue::Array rows, citations, speakers;
        for (const auto &event : events) {
            const auto *speaker = event.find("data")->find("speaker");
            if (!speaker)
                continue;
            citations.push_back(*event.find("index"));
            speakers.push_back(*speaker);
        }
        if (citations.size() != 3 || speakers[0] != speakers[2] || speakers[0] == speakers[1])
            return JsonValue::Object{{"memories", rows}};
        const auto &alice = speakers[0];
        const auto &bob = speakers[1];
        const auto &a = citations[0], &b = citations[1], &c = citations[2];
        const auto add = [&](std::string text, JsonValue::Array evidence, std::string field,
                             std::string source, JsonValue about, JsonValue to = "") {
            JsonValue row = JsonValue::Object{
                {"text", text},
                {"subject", ""},
                {"value", ""},
                {"citations", evidence},
                {"importance", JsonValue::Object{{"uniqueness", 0.9}, {"mira_relevance", 0.7}}}};
            if (field.empty()) {
                row.set("kind", "episode");
            } else {
                row.set("kind", to == JsonValue{""} ? "social-attribute" : "social-relationship");
                row.set("social",
                        JsonValue::Object{
                            {"field", field}, {"source", source}, {"about", about}, {"to", to}});
            }
            rows.push_back(std::move(row));
        };
        add(preference, {a}, "food", "self-reported", alice);
        add("photographymarker", {a, c}, "", "", "");
        add(hearsay, {b, a}, "cats", "reported", alice);
        add("可能喜欢摄影", {c, a}, "interest", "inferred", alice);
        add(connection, {b, c, a}, "collaborates", "inferred", bob, alice);
        // Neither a guessed identity nor a quote from a different person can be self-report.
        add(preference, {a}, "forged", "self-reported", bob);
        add(hearsay, {b, a}, "forged", "self-reported", alice);
        add("made up", {a}, "forged", "self-reported", alice);
        add(preference, {a}, "forged", "user-confirmed", alice);
        add("unknown", {a}, "forged", "inferred", "Alice");
        return JsonValue::Object{{"memories", std::move(rows)}};
    };
    d.config.memory_time_window = 1ms;
    d.config.memory_time_scan_interval = 50ms;
    opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened && wait_logged(d, "MiraAgentRoleMemoryTimeWindowFailed"));
    MIRA_CHECK(opened.value()->close(wait_limit()));
    MIRA_CHECK(d.script.memory_calls == 1 && logged(journal(d), "mira.memory-agent.selected.v1") &&
               !logged(journal(d), "selection-settled.v1"));
    // On restart only the missing relationship may be inserted.
    MIRA_CHECK(memory_sql(
        d, "DROP TRIGGER fail_relation;"
           "CREATE TRIGGER only_relation BEFORE INSERT ON memory_records "
           "WHEN NEW.kind!='social-relationship' BEGIN SELECT RAISE(ABORT,'test'); END;"));
    d.config.memory_time_window = d.config.memory_time_scan_interval = 0ms;
    d.script.record_page = {};
    opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened && logged(journal(d), "mira.memory-agent.selection-settled.v1"));
    MIRA_CHECK(opened.value()->close(wait_limit()) && d.script.memory_calls == 1);

    auto storage = ServiceStorage::open(d.config);
    MIRA_CHECK(storage);
    auto &store = storage.value();
    const auto page = store.events->read({agent_role_session(store.runtime_id), {}, 4096});
    MIRA_CHECK(page);
    std::vector<EventId> ids;
    std::vector<SocialObjectKey> speakers;
    for (const auto &event : page.value().events) {
        if (event.payload.type != "RoleMessageInjected")
            continue;
        const auto bound = store.memory_config().service.resolve_speech(event);
        MIRA_CHECK(bound && bound.value());
        ids.push_back(event.event_id);
        speakers.push_back(bound.value()->speaker);
    }
    MIRA_CHECK(ids.size() == 3);
    MemoryQuery query;
    query.scopes = {{MemoryScopeKind::Agent, "mira", d.config.agent_id.to_string()}};
    query.exact_terms = {"photographymarker"};
    const auto episode = store.memory->query(query);
    MIRA_CHECK(episode && episode.value().records.size() == 1);
    query.exact_terms.clear();
    query.scopes = {social_object_scope(speakers[0]).value()};
    const auto attribute = [&](std::string field) {
        query.social_attribute_field = field;
        return store.memory->query(query).value().records;
    };
    using Source = SocialAttributeSource;
    const auto food = attribute("food"), cats = attribute("cats"), interest = attribute("interest");
    MIRA_CHECK(food.size() == 1 && food[0].statement == preference && food[0].version == 1 &&
               food[0].verification == MemoryVerification::Observed &&
               food[0].social_attribute->source == Source::SelfReported &&
               food[0].provenance == std::vector{ids[0]});
    MIRA_CHECK(cats.size() == 1 && cats[0].statement == hearsay &&
               cats[0].social_attribute->source == Source::Reported &&
               cats[0].verification == MemoryVerification::Unverified &&
               social_relationship_reporter(cats[0]) == speakers[1].object.to_string() &&
               (cats[0].provenance == std::vector{ids[1], ids[0]}));
    MIRA_CHECK(interest.size() == 1 && interest[0].importance > 0.79F &&
               interest[0].importance < 0.81F &&
               interest[0].social_attribute->source == Source::Inferred &&
               interest[0].verification == MemoryVerification::Unverified &&
               (interest[0].provenance == std::vector{ids[2], ids[0]}));
    MIRA_CHECK(attribute("forged").empty());
    query.scopes = {social_object_scope(speakers[1]).value()};
    MIRA_CHECK(attribute("cats").empty() && attribute("forged").empty());
    query.social_attribute_field.reset();
    query.social_relationship_predicate = "collaborates";
    query.scopes = {social_relationship_scope({speakers[1], speakers[0]}).value()};
    const auto edge = store.memory->query(query).value().records;
    MIRA_CHECK(edge.size() == 1 && edge[0].statement == connection && edge[0].version == 1 &&
               edge[0].social_relationship->source == Source::Inferred &&
               edge[0].verification == MemoryVerification::Unverified &&
               (edge[0].provenance == std::vector{ids[1], ids[2], ids[0]}));
    return 0;
}
int resume_selected_memory() {
    PublicDeployment d;
    {
        auto storage = ServiceStorage::open(d.config);
        MIRA_CHECK(storage && storage.value().close());
    }
    MIRA_CHECK(
        memory_sql(d, "CREATE TRIGGER fail_second BEFORE INSERT ON memory_records "
                      "WHEN NEW.statement='cobaltsecond' BEGIN SELECT RAISE(ABORT,'test'); END;"));
    d.config.memory_time_window = 1ms;
    d.config.memory_time_scan_interval = 50ms;
    d.script.outward->script = {text_response("noted")};
    d.script.memory_reply = R"({"memories":[
        {"kind":"episode","text":"cobaltfirst","subject":"","value":"","citations":[0],"importance":{"uniqueness":0.9,"mira_relevance":0.8}},
        {"kind":"episode","text":"cobaltsecond","subject":"","value":"","citations":[0],"importance":{"uniqueness":0.7,"mira_relevance":0.5}}]})";
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened &&
               completed(*opened.value(), opened.value()->receive(d.first, wait_limit())));
    MIRA_CHECK(wait_logged(d, "MiraAgentRoleMemoryTimeWindowFailed"));
    MIRA_CHECK(opened.value()->close(wait_limit()));
    MIRA_CHECK(d.script.memory_calls == 1 && logged(journal(d), "mira.memory-agent.selected.v1"));
    MIRA_CHECK(!logged(journal(d), "cobalt") && !logged(journal(d), "selection-settled.v1"));
    MemoryQuery query;
    query.scopes = {{MemoryScopeKind::Agent, "mira", d.config.agent_id.to_string()}};
    query.exact_terms = {"cobalt"};
    MemoryRecord first;
    {
        auto storage = ServiceStorage::open(d.config);
        MIRA_CHECK(storage);
        auto rows = storage.value().memory->query(query);
        MIRA_CHECK(rows && rows.value().records.size() == 1);
        first = rows.value().records.front();
        MIRA_CHECK(first.statement == "cobaltfirst" && first.version == 1);
        auto receipt =
            storage.value().memory->mutation_receipt(MutationId{first.id.value}, first.scope);
        MIRA_CHECK(receipt && receipt.value() && receipt.value()->record == first.id &&
                   receipt.value()->new_version == first.version);
        auto other = first.scope;
        other.subject_id = "other";
        MIRA_CHECK(!storage.value().memory->mutation_receipt(MutationId{first.id.value}, other));
        MIRA_CHECK(storage.value().close());
    }
    // No fresh input, timer tick or new proposal is needed to finish this page.
    MIRA_CHECK(memory_sql(d, "DROP TRIGGER fail_second"));
    d.config.memory_time_window = 0ms;
    d.config.memory_time_scan_interval = 0ms;
    d.script.memory_reply = R"({"memories":[]})";
    const auto calls = d.script.inferred.load();
    for (int i = 0; i < 2; ++i) {
        opened = ManagedConversation::open(d.config);
        MIRA_CHECK(opened && logged(journal(d), "mira.memory-agent.selection-settled.v1"));
        MIRA_CHECK(opened.value()->close(wait_limit()));
    }
    MIRA_CHECK(d.script.inferred == calls && d.script.memory_calls == 1);
    auto storage = ServiceStorage::open(d.config);
    MIRA_CHECK(storage);
    auto rows = storage.value().memory->query(query);
    MIRA_CHECK(rows && rows.value().records.size() == 2);
    MIRA_CHECK(std::ranges::find(rows.value().records, first.id, &MemoryRecord::id) !=
               rows.value().records.end());
    for (const auto &row : rows.value().records) {
        MIRA_CHECK(row.version == 1 && row.provenance == first.provenance &&
                   !row.provenance.empty());
        if (row.id != first.id)
            MIRA_CHECK(row.statement == "cobaltsecond" && row.importance > 0.59F &&
                       row.importance < 0.61F);
        else
            MIRA_CHECK(row.statement == first.statement && row.recorded_at == first.recorded_at);
    }
    return 0;
}
int shared_self_memory() {
    PublicDeployment d;
    auto &outward = *d.script.outward;
    auto &decision = *d.script.decision;
    decision.resolve_tool_names = true;
    const MemoryScope scope{MemoryScopeKind::Agent, "mira", d.config.agent_id.to_string()};
    const auto id = self_memory_id(scope).to_string();
    outward.script = {send_message_call("decision", "Alice likes spicy food"),
                      text_response("noted"),
                      commitment_tool_call("context_recall", R"({"query":"jasmine"})"),
                      context_remove_call(id),
                      commitment_tool_call("context_retain",
                                           to_json_string(JsonValue::Object{{"context_id", id}})),
                      context_remove_call(id),
                      text_response("done"),
                      text_response("hello")};
    decision.script = {
        commitment_tool_call("revise_self", R"({"revision":0,"description":"I prefer mint"})"),
        commitment_tool_call("revise_self", R"({"revision":1,"description":"I prefer jasmine"})"),
        commitment_tool_call("revise_self", R"({"revision":1,"description":"stale"})"),
        text_response("noted"), text_response("reviewed")};
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened);
    auto &service = *opened.value();
    MIRA_CHECK(completed(service,
                         service.receive({{d.chat, "1"}, "I like spicy food", {}}, wait_limit())));
    MIRA_CHECK(reached(decision, 4));
    MIRA_CHECK(completed(service, service.receive({{d.other, "2"}, "jasmine", {}}, wait_limit())));
    MIRA_CHECK(completed(service, service.receive(d.second, wait_limit())));
    MIRA_CHECK(service.close(wait_limit()));
    const auto external = outward.recorded();
    const auto choices = decision.recorded();
    MIRA_CHECK(external.size() == 8 && choices.size() == 4);
    const auto can_revise = [](const ModelRequest &request) {
        return std::ranges::any_of(request.tools, [](const auto &tool) {
            return tool.wire_name == "revise_self" && tool.has_side_effects;
        });
    };
    MIRA_CHECK(!can_revise(external.front()) && can_revise(choices.front()));
    MIRA_CHECK(request_text(choices.front()).find("[Mira self]") == std::string::npos);
    MIRA_CHECK(request_text(choices[1]).find("I prefer mint") != std::string::npos);
    const auto current =
        "[Mira self] " + to_json_string(JsonValue::Object{{"context_id", id},
                                                          {"revision", 2},
                                                          {"description", "I prefer jasmine"}});
    const auto has_current = [&](const ModelRequest &request) {
        const auto text = request_text(request);
        return text.find(current) != std::string::npos &&
               text.find("I prefer mint") == std::string::npos &&
               text.find("I prefer jasmine") == text.rfind("I prefer jasmine") &&
               std::ranges::any_of(request.input, [&](const auto &item) {
                   return item.role == ModelRole::User &&
                          std::ranges::any_of(item.content, [&](const auto &part) {
                              auto *value = std::get_if<TextPart>(&part);
                              return value && value->text == current;
                          });
               });
    };
    MIRA_CHECK(has_current(choices[2]) && has_current(choices[3]));
    MIRA_CHECK(receipt(choices[3]) && receipt(choices[3])->failed);
    MIRA_CHECK(has_current(external[2]) && has_current(external[3]));
    MIRA_CHECK(receipt(external[3]) && receipt(external[3])->result.find("recalled") &&
               *receipt(external[3])->result.find("recalled") == JsonValue{JsonValue::Array{}});
    MIRA_CHECK(request_text(external[4]).find("[Mira self]") == std::string::npos);
    MIRA_CHECK(has_current(external[5]) && receipt(external[5]) && !receipt(external[5])->failed);
    MIRA_CHECK(request_text(external[6]).find("[Mira self]") == std::string::npos);
    MIRA_CHECK(has_current(external[7]));
    {
        auto storage = ServiceStorage::open(d.config);
        MIRA_CHECK(storage);
        auto &store = storage.value();
        auto row = store.memory->get(self_memory_id(scope), scope);
        MIRA_CHECK(row && row.value() && row.value()->version == 2 && !row.value()->expires_at &&
                   row.value()->statement == "I prefer jasmine" &&
                   row.value()->provenance.size() == 1);
        MIRA_CHECK(logged(journal(d), row.value()->provenance.front().to_string()));
        MemoryQuery history;
        history.scopes = {scope};
        history.max_sensitivity = Sensitivity::Sensitive;
        history.as_of_valid = row.value()->validity.valid_from - 1us;
        auto previous = store.memory->query(history);
        MIRA_CHECK(previous && previous.value().records.size() == 1 &&
                   previous.value().records.front().statement == "I prefer mint");
        const GoalOwner owner{store.principal.tenant_id, store.principal.user_id};
        const auto now =
            std::chrono::time_point_cast<std::chrono::milliseconds>(Timestamp::now().wall);
        MIRA_CHECK(store.goals->create({owner, Id128::generate()},
                                       {GoalKind::Commitment, "order tea", EventId::generate(),
                                        now - 1h, now - 1min, now + 1h}));
        MIRA_CHECK(store.close());
    }
    opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened && reached(decision, 5));
    MIRA_CHECK(opened.value()->close(wait_limit()));
    const auto resumed = decision.recorded();
    MIRA_CHECK(resumed.size() == 5 && has_current(resumed.back()));
    MIRA_CHECK(request_text(resumed.back()).find("Commitment due notification") !=
               std::string::npos);
    MIRA_CHECK(outward.recorded().size() == 8 && d.script.memory_calls == 0);
    return 0;
}

int recall_goal(bool autonomous) {
    PublicDeployment d;
    JsonValue original;
    MIRA_CHECK(register_goal(d, original, autonomous) == 0);
    auto &outward = *d.script.outward;
    auto &decision = *d.script.decision;
    const auto recall = commitment_tool_call("context_recall", R"({"query":"INVENTORY"})");
    if (!autonomous) {
        outward.script.push_back(recall);
        outward.script.push_back(send_message_call("decision", "Check inventory please"));
        outward.script.push_back(text_response("noted"));
    }
    decision.script.push_back(recall);
    decision.continuation = [](const ModelRequest &request) {
        auto *last = receipt(request);
        const auto *items = last ? last->result.find("recalled") : nullptr;
        if (items && items->as_array() && items->as_array()->size() == 1) {
            const auto *id = items->as_array()->front().find("context_id");
            if (id)
                return commitment_tool_call("context_retain",
                                            to_json_string(JsonValue::Object{{"context_id", *id}}));
        }
        return text_response("noted");
    };
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened);
    if (!autonomous)
        MIRA_CHECK(completed(*opened.value(), opened.value()->receive(d.second, wait_limit())));
    MIRA_CHECK(reached(decision, 6));
    MIRA_CHECK(opened.value()->close(wait_limit()));
    const auto first = decision.recorded();
    const auto initial = "[recalled goal snapshot] " + to_json_string(original);
    if (!autonomous) {
        const auto external = outward.recorded();
        MIRA_CHECK(external.size() >= 4 && receipt(external[3]) &&
                   receipt(external[3])->result.find("recalled") &&
                   *receipt(external[3])->result.find("recalled") == JsonValue{JsonValue::Array{}});
        MIRA_CHECK(request_text(first[3]).find(initial) != std::string::npos);
    } else {
        MIRA_CHECK(request_text(first[3]).find("Review pending goal:") != std::string::npos);
        MIRA_CHECK(request_text(first[3]).find(initial) == std::string::npos);
    }
    const auto *hit = receipt(first[4]);
    MIRA_CHECK(hit && hit->result.find("recalled") && hit->result.find("recalled")->as_array());
    const auto &items = *hit->result.find("recalled")->as_array();
    MIRA_CHECK(items.size() == 1 && items.front().find("text") &&
               *items.front().find("text") == JsonValue{initial});
    MIRA_CHECK(receipt(first[5]) && !receipt(first[5])->failed);

    // Change the owner while the service is closed. Replaying the retained text
    // instead of resolving the reference would now give the wrong title and revision.
    JsonValue changed;
    {
        auto storage = ServiceStorage::open(d.config);
        MIRA_CHECK(storage);
        auto owner = SqliteCommitmentService::for_deployment(*storage.value().goals)(
            storage.value().principal);
        CommitmentAdjustment edit;
        edit.id = *original.find("id")->as_string();
        edit.expected_revision = 1;
        edit.title = "核对仓库";
        auto result = owner->adjust(edit, EventId::generate(), {});
        MIRA_CHECK(result && result.value().commitment.revision == 2);
        changed = commitment_json(result.value().commitment);
        MemoryQuery query;
        query.scopes = {{MemoryScopeKind::Agent, "mira", d.config.agent_id.to_string()}};
        auto rows = storage.value().memory->query(query);
        MIRA_CHECK(rows && rows.value().records.empty());
        MIRA_CHECK(storage.value().close());
    }
    decision.continuation = {};
    decision.script.resize(6);
    decision.script.push_back(commitment_tool_call("context_recall", R"({"query":"inventory"})"));
    decision.script.push_back(bound(changed, "commitment_cancel", {{"notify", false}}));
    decision.script.push_back(commitment_tool_call("context_recall", R"({"query":"查看仓库"})"));
    decision.script.push_back(text_response("checked"));
    if (!autonomous) {
        outward.script.push_back(send_message_call("decision", "anything else?"));
        outward.script.push_back(text_response("noted"));
    }
    opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened);
    if (!autonomous)
        MIRA_CHECK(completed(*opened.value(), opened.value()->receive({{d.chat, "3"}, "hello", {}},
                                                                     wait_limit())));
    MIRA_CHECK(reached(decision, 10));
    MIRA_CHECK(opened.value()->close(wait_limit()));
    const auto after = decision.recorded();
    const auto current = "[recalled goal snapshot] " + to_json_string(changed);
    MIRA_CHECK(request_text(after[6]).find(initial) == std::string::npos);
    MIRA_CHECK((request_text(after[6]).find(current) != std::string::npos) == !autonomous);
    MIRA_CHECK(receipt(after[7]) && receipt(after[7])->result.find("recalled") &&
               *receipt(after[7])->result.find("recalled") == JsonValue{JsonValue::Array{}});
    MIRA_CHECK(request_text(after[8]).find(current) == std::string::npos);
    auto *cancelled = receipt(after[8]);
    MIRA_CHECK(cancelled && !cancelled->failed && cancelled->result.find("commitment"));
    const auto &terminal = *cancelled->result.find("commitment");
    MIRA_CHECK(terminal.find("state") && *terminal.find("state") == JsonValue{"cancelled"});
    MIRA_CHECK(request_text(after[9]).find("[recalled goal snapshot] " + to_json_string(terminal)) !=
               std::string::npos);
    MIRA_CHECK(!logged(journal(d), "MiraGoalTaskStarted") && d.script.memory_calls == 0);
    return 0;
}
int expire_incoming(bool revisit) {
    PublicDeployment d;
    const HostRoute elsewhere{d.chat.source, d.chat.channel, "elsewhere"};
    d.config.routes.push_back(elsewhere);
    d.script.outward->blocked = revisit;
    d.script.outward->script = {text_response("noted"), text_response("noted")};
    const std::string prefix(5000, 'a');
    const InboundMessage first{{d.chat, "1"}, (revisit ? "old-tag" : "") + prefix + "old-tail", {}};
    const InboundMessage other{{d.other, "1"}, prefix + "live-tail", {}};
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened);
    const auto received = opened.value()->receive(first, wait_limit());
    if (revisit) {
        auto &probe = *d.script.outward;
        MIRA_CHECK(received.acceptance && probe.wait_entered());
        auto args = to_json_string(
            JsonValue::Object{{"recipient", "self"},
                              {"input_reference", received.acceptance->to_string()},
                              {"send_at_unix_nanos", wall_nanos(Timestamp::now().wall + 2s)}});
        {
            std::lock_guard lock(probe.mutex);
            probe.script.insert(probe.script.begin(), commitment_tool_call("send_message", args));
            probe.script.push_back(commitment_tool_call(
                "context_recall", to_json_string(JsonValue::Object{
                                      {"input_reference", received.acceptance->to_string()},
                                      {"offset_bytes", 5000}})));
            probe.script.push_back(text_response("revisited"));
        }
        probe.release();
    }
    MIRA_CHECK(completed(*opened.value(), received));
    const auto live = opened.value()->receive(other, wait_limit());
    MIRA_CHECK(completed(*opened.value(), live));
    MIRA_CHECK(opened.value()->close(wait_limit()));

    d.script.record_page = [](const JsonValue::Array &events) -> JsonValue {
        for (const auto &event : events) {
            if (!event.find("data")->find("speaker"))
                continue;
            JsonValue episode = JsonValue::Object{
                {"kind", "episode"},
                {"text", "ambermarker"},
                {"subject", ""},
                {"value", ""},
                {"citations", JsonValue::Array{*event.find("index")}},
                {"importance", JsonValue::Object{{"uniqueness", 0.9}, {"mira_relevance", 0.8}}}};
            return JsonValue::Object{{"memories", JsonValue::Array{episode}}};
        }
        return JsonValue::Object{{"memories", JsonValue::Array{}}};
    };
    d.config.memory_time_window = 1ms;
    d.config.memory_time_scan_interval = 50ms;
    opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened && wait_logged(d, "MiraAgentRoleMemoryTimeWindowRecorded"));
    MIRA_CHECK(opened.value()->close(wait_limit()) && d.script.memory_calls == 1);
    d.config.memory_time_window = d.config.memory_time_scan_interval = 0ms;
    MIRA_CHECK(memory_sql(d, "UPDATE memory_records SET expires_at=recorded_at+1 "
                             "WHERE statement='ambermarker'"));
    auto storage = ServiceStorage::open(d.config);
    MIRA_CHECK(storage);
    const auto accepted = storage.value().events->find(EventId{*received.acceptance});
    MIRA_CHECK(accepted && accepted.value());
    const auto ref = sensitive_json_artifact(parse_json(accepted.value()->payload.data).value());
    MIRA_CHECK(ref);
    const auto digest = ref->digest.to_string();
    const auto file = journal(d).parent_path().parent_path() / "artifacts" / "objects" /
                      digest.substr(0, 2) / digest.substr(2, 2) / digest;
    std::filesystem::rename(file, file.string() + ".hidden");
    const auto missing = storage.value().history(d.config, d.chat, "", wait_limit());
    std::filesystem::rename(file.string() + ".hidden", file);
    MIRA_CHECK(!missing && missing.error().code == ErrorCode::DataLoss);
    const auto swept = storage.value().memory->sweep({});
    MIRA_CHECK(swept && swept.value().expired_records_purged == 1);
    if (revisit) {
        MIRA_CHECK(storage.value().artifacts->open(*ref) && storage.value().close());
        const auto before = std::filesystem::file_size(journal(d));
        opened = ManagedConversation::open(d.config);
        MIRA_CHECK(opened && wait_logged(d, "MiraAgentRoleCheckpoint", before));
        MIRA_CHECK(opened.value()->close(wait_limit()));
        const auto requests = d.script.outward->recorded();
        MIRA_CHECK(requests.size() == 5);
        MIRA_CHECK(request_text(requests[3]).find(received.acceptance->to_string()) !=
                   std::string::npos);
        const auto *read = receipt(requests.back());
        MIRA_CHECK(read && !read->failed && read->result.find("content") &&
                   *read->result.find("content") == JsonValue{first.text.substr(5000)});
        storage = ServiceStorage::open(d.config);
        MIRA_CHECK(storage);
        auto retry = storage.value().memory->sweep({});
        MIRA_CHECK(retry && retry.value().expired_records_purged == 0);
    }
    const auto page =
        storage.value().events->read({agent_role_session(storage.value().runtime_id), {}, 4096});
    MIRA_CHECK(page);
    std::vector<bool> removed;
    int reminders = 0;
    for (const auto &event : page.value().events) {
        if (event.payload.type == "MiraAgentRoleCheckpoint")
            MIRA_CHECK(event.payload.data.find(std::string(48, 'a')) == std::string::npos &&
                       event.payload.data.find("old-tail") == std::string::npos);
        if (event.payload.type == "RoleMessageInjected")
            removed.push_back(event.payload.data.empty());
        if (event.payload.type == "MiraAgentReminderInjected") {
            ++reminders;
            auto data = parse_json(event.payload.data);
            const auto *detail = data ? data.value().find("detail") : nullptr;
            MIRA_CHECK(detail && !detail->find("text"));
            MIRA_CHECK(detail->find("input_reference") &&
                       *detail->find("input_reference") ==
                           JsonValue{received.acceptance->to_string()});
            MIRA_CHECK(detail->find("original_digest") &&
                       *detail->find("original_digest") == JsonValue{digest});
        }
    }
    MIRA_CHECK(reminders == (revisit ? 1 : 0));
    MIRA_CHECK((removed == std::vector<bool>{true, false}));
    auto pending = storage.value().pending_work();
    MIRA_CHECK(pending && pending.value().inputs.empty());
    MIRA_CHECK(!std::filesystem::exists(file));
    MIRA_CHECK(storage.value().artifacts->inspect_commit(*ref).value() ==
               FileArtifactCommitState::Erased);
    MIRA_CHECK(storage.value().close());

    const auto calls = d.script.inferred.load();
    opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened);
    auto &service = *opened.value();
    const auto history = service.history(d.chat, "", wait_limit());
    const auto kept = service.history(d.other, "", wait_limit());
    MIRA_CHECK(history && history.value().entries.empty());
    MIRA_CHECK(kept && kept.value().entries.size() == 1 &&
               kept.value().entries[0].find("live-tail") != std::string::npos &&
               completed(service, live));
    const auto inspected = service.inspect(first.input, wait_limit());
    const auto progress = service.progress(d.chat, *received.acceptance, wait_limit());
    MIRA_CHECK(!inspected && inspected.error().code == ErrorCode::NotFound);
    MIRA_CHECK(!progress && progress.error().code == ErrorCode::NotFound);
    const auto duplicate = service.receive(first, wait_limit());
    MIRA_CHECK(duplicate.state == IntakeState::Accepted &&
               duplicate.acceptance == received.acceptance);
    for (const auto &conflict : {InboundMessage{first.input, prefix + "new-tail", {}},
                                 InboundMessage{{elsewhere, "1"}, first.text, {}},
                                 InboundMessage{first.input, first.text, other.input}}) {
        const auto changed = service.receive(conflict, wait_limit());
        MIRA_CHECK(changed.state == IntakeState::Rejected && changed.reason &&
                   changed.reason->code == ErrorCode::AlreadyExists);
    }
    MIRA_CHECK(service.history(d.chat, "", wait_limit()).value().entries.empty());
    MIRA_CHECK(d.script.inferred == calls);
    MIRA_CHECK(completed(service, service.receive(d.second, wait_limit())));
    MIRA_CHECK(service.close(wait_limit()));
    const auto requests = d.script.outward->recorded();
    if (revisit) {
        const auto *read = receipt(requests.back());
        const JsonValue forgotten = JsonValue::Object{{"forgotten", true}};
        MIRA_CHECK(read && !read->failed && read->result == forgotten);
        // The next checkpoint must not try to read the placeholder as a new page.
        opened = ManagedConversation::open(d.config);
        MIRA_CHECK(opened && opened.value()->close(wait_limit()));
    }
    const auto next = request_text(requests.back());
    MIRA_CHECK(next.find("correction") != next.npos && next.find("old-tag") == next.npos);
    MIRA_CHECK(next.find(std::string(512, 'a')) != std::string::npos);
    return 0;
}
} // namespace
int main() {
    MIRA_CHECK(expire_incoming(false) == 0);
    MIRA_CHECK(expire_incoming(true) == 0);
    MIRA_CHECK(social_window() == 0);
    MIRA_CHECK(shared_self_memory() == 0);
    MIRA_CHECK(recall_goal(false) == 0);
    MIRA_CHECK(recall_goal(true) == 0);
    MIRA_CHECK(resume_selected_memory() == 0);
    MIRA_CHECK(direct_replies() == 0);
    MIRA_CHECK(parent_child() == 0);
    MIRA_CHECK(cancel_delegation() == 0);
    MIRA_CHECK(resume_goal(false) == 0);
    MIRA_CHECK(resume_goal(true) == 0);
    MIRA_CHECK(remember_direct_delivery() == 0);
    MIRA_CHECK(reconcile_delivery() == 0);
    MIRA_CHECK(recurring_delivery() == 0);
    MIRA_CHECK(change_at_handoff(false) == 0);
    MIRA_CHECK(change_at_handoff(true) == 0);
    return 0;
}

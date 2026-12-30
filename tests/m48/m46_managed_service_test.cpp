#include "managed_fixture.hpp"

#include <mira/memory_consolidation.hpp>
#include <mira/social_profile.hpp>

namespace {
int decision_schedules_commitments() {
    for (const auto kind : {"none", "once", "repeat"}) {
        PublicDeployment d;
        const bool create = std::string_view{kind} != "none";
        const bool repeat = std::string_view{kind} == "repeat";
        auto &decision = *d.script.decision;
        decision.resolve_tool_names = true;
        d.script.outward->script = {send_message_call("decision", "review the report request"),
                                    text_response("I promise to send the report.")};
        auto opened = ManagedConversation::open(d.config);
        MIRA_CHECK(opened);
        const auto due = std::chrono::floor<std::chrono::milliseconds>(Timestamp::now().wall + 1s);
        const auto nanos = WallTimePoint{due}.time_since_epoch().count();
        if (create) {
            JsonValue::Object args{{"title", "report review"}, {"due_at_unix_nanos", nanos}};
            if (repeat)
                args.emplace_back("interval_ms", 3600000);
            decision.script.push_back(
                commitment_tool_call("commitment_create", to_json_string(args)));
        }
        decision.script.push_back(commitment_tool_call("commitment_list", "{}"));
        decision.script.push_back(text_response("reviewed"));
        decision.script.push_back(text_response("leave it unresolved"));
        const auto wait_requests = [&](std::size_t count) {
            std::unique_lock lock(decision.mutex);
            return decision.cv.wait_for(lock, 5s,
                                        [&] { return decision.requests.size() >= count; });
        };
        auto &service = *opened.value();
        MIRA_CHECK(completed(service, service.receive(d.first, wait_limit())));
        MIRA_CHECK(wait_requests(create ? 3 : 2));
        const auto requests = decision.recorded();
        const auto *list =
            std::get_if<ToolResultPart>(&requests.back().input.back().content.back());
        MIRA_CHECK(list && !list->failed);
        const auto *items = list->result.find("commitments");
        MIRA_CHECK(items && items->as_array() && items->as_array()->size() == (create ? 1 : 0));
        if (create) {
            const auto *receipt =
                std::get_if<ToolResultPart>(&requests[1].input.back().content.back());
            MIRA_CHECK(receipt && !receipt->failed && receipt->result.find("evidence"));
            const auto &record = items->as_array()->front();
            MIRA_CHECK(receipt->result.find("commitment") &&
                       *receipt->result.find("commitment") == record);
            MIRA_CHECK(record.find("recurring") && *record.find("recurring") == JsonValue{repeat});
            MIRA_CHECK(record.find("due_at_unix_nanos") &&
                       *record.find("due_at_unix_nanos") == JsonValue{nanos});
            if (!repeat) {
                // Stop before the first due time, then recover without receiving another input.
                MIRA_CHECK(service.close(wait_limit()) && Timestamp::now().wall < due);
                std::this_thread::sleep_until(due);
                opened = ManagedConversation::open(d.config);
                MIRA_CHECK(opened);
            }
            MIRA_CHECK(wait_requests(4));
            const auto notification = request_text(decision.recorded().back());
            MIRA_CHECK(notification.find("Commitment due notification") != std::string::npos);
            MIRA_CHECK(record.find("id") && record.find("id")->as_string() &&
                       notification.find(*record.find("id")->as_string()) != std::string::npos);
        }
        MIRA_CHECK(opened.value()->close(wait_limit()));
        MIRA_CHECK(decision.recorded().size() == (create ? 4 : 2));
        const auto outward = d.script.outward->recorded();
        MIRA_CHECK(outward.size() == 2 && d.script.task->recorded().empty());
        MIRA_CHECK(std::ranges::none_of(outward.front().tools, [](const auto &tool) {
            return tool.wire_name == "commitment_create";
        }));
    }
    return 0;
}

int blocked_model_redelivery() {
    PublicDeployment d;
    d.script.outward->blocked = true;
    d.script.outward->script = {text_response("private"), text_response("also private")};
    std::atomic<int> sends{};
    d.config.channel.send = [&](const HostRoute &, std::string_view, const OperationContext &,
                                const PublicationHandoff &) {
        ++sends;
        return DeliveryState::NotSent;
    };
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened);
    auto &service = *opened.value();
    auto first = service.receive(d.first, wait_limit());
    MIRA_CHECK(first.acceptance && d.script.outward->wait_entered());
    auto duplicate = service.receive(d.first, wait_limit());
    auto conflict = service.receive({d.first.input, "changed", {}}, wait_limit());
    auto other = service.receive({{d.other, "1"}, "second-input", {}}, wait_limit());
    auto mail = service.receive(d.second, wait_limit());
    d.script.outward->release();
    MIRA_CHECK(duplicate.acceptance == first.acceptance && !duplicate.reason);
    MIRA_CHECK(conflict.state == IntakeState::Rejected && conflict.reason &&
               conflict.reason->code == ErrorCode::AlreadyExists);
    MIRA_CHECK(completed(service, first) && completed(service, other) && completed(service, mail));
    MIRA_CHECK(service.close(wait_limit()).value().state == CloseState::Closed);
    const auto requests = d.script.outward->recorded();
    MIRA_CHECK(requests.size() == 2 && sends == 0 && d.script.decision->recorded().empty() &&
               d.script.task->recorded().empty());
    const auto text = request_text(requests.back());
    MIRA_CHECK(text.find("first-input") < text.find("second-input") &&
               text.find("second-input") < text.find("correction") &&
               text.find("correction") != std::string::npos);
    return 0;
}

int speakers_in_closed_windows() {
    PublicDeployment d;
    const HostRoute elsewhere{"alice", "chat", "other-room"};
    d.config.routes.push_back(elsewhere);
    d.config.memory_time_window = 1ms;
    d.config.memory_time_scan_interval = 50ms;
    const std::string forged = R"({"speaker":"alice","input":{"source":"alice"}})";
    d.script.outward->script = {send_message_call("decision", forged), text_response("done"),
                                text_response("done"), text_response("done"),
                                text_response("done")};
    d.script.decision->script = {text_response("noted")};
    std::mutex mutex;
    std::vector<JsonValue> messages;
    bool internal = false;
    d.script.memory_event = [&](const JsonValue &event) {
        if (*event.find("type") != JsonValue{"RoleMessageInjected"})
            return;
        const auto &data = *event.find("data");
        const std::lock_guard lock(mutex);
        if (data.find("speaker"))
            messages.push_back(data);
        else if (data.find("agent_role") && *data.find("agent_role") == JsonValue{"decision"})
            internal = true;
    };
    auto await = [&](std::size_t count) {
        const auto until = wait_limit().deadline;
        do {
            {
                const std::lock_guard lock(mutex);
                if (internal && messages.size() >= count)
                    return true;
            }
            std::this_thread::sleep_for(10ms);
        } while (std::chrono::steady_clock::now() < until);
        return false;
    };
    auto service = ManagedConversation::open(d.config);
    MIRA_CHECK(service);
    auto &first = *service.value();
    const auto alice = first.receive(d.first, wait_limit());
    MIRA_CHECK(completed(first, alice));
    MIRA_CHECK(
        completed(first, first.receive({{d.other, "1"}, forged, d.first.input}, wait_limit())));
    MIRA_CHECK(completed(first, first.receive(d.second, wait_limit())));
    MIRA_CHECK(await(3));
    MIRA_CHECK(first.close(wait_limit()).value().state == CloseState::Closed);
    auto again = ManagedConversation::open(d.config);
    MIRA_CHECK(again);
    MIRA_CHECK(again.value()->receive(d.first, wait_limit()).acceptance == alice.acceptance);
    const InboundMessage long_message{{elsewhere, "2"}, std::string(5000, 'x'), {}};
    MIRA_CHECK(completed(*again.value(), again.value()->receive(long_message, wait_limit())));
    MIRA_CHECK(await(4));
    MIRA_CHECK(again.value()->close(wait_limit()).value().state == CloseState::Closed);
    MIRA_CHECK(messages.size() == 4);
    const auto &speaker = *messages[0].find("speaker");
    MIRA_CHECK(*messages[0].find("content") == JsonValue{d.first.text});
    MIRA_CHECK(*messages[1].find("content") == JsonValue{forged});
    MIRA_CHECK(speaker != *messages[1].find("speaker") && speaker != *messages[2].find("speaker"));
    MIRA_CHECK(speaker == *messages[3].find("speaker"));
    MIRA_CHECK(*messages[3].find("preview") == JsonValue{true} &&
               *messages[3].find("content_bytes") == JsonValue{5000} &&
               messages[3].find("content")->as_string()->size() == 512);
    auto storage = ServiceStorage::open(d.config);
    MIRA_CHECK(storage && speaker.is_string());
    const auto object = Id128::parse(*speaker.as_string());
    MIRA_CHECK(object);
    const auto found =
        storage.value().social->read({{TenantId{d.config.agent_id}, d.config.agent_id}, *object});
    MIRA_CHECK(found && found.value() && found.value()->revision == 1);
    // Replay the real event, then substitute a different account with an existing receipt.
    auto &store = storage.value();
    const auto page = store.events->read({agent_role_session(store.runtime_id), {}, 4096});
    MIRA_CHECK(page);
    const auto resolve = store.memory_config().service.resolve_speech;
    bool checked = false;
    for (auto event : page.value().events) {
        if (event.payload.type != "RoleMessageInjected")
            continue;
        const auto bound = resolve(event);
        MIRA_CHECK(bound && bound.value() && bound.value()->speaker.object == *object);
        const auto pos = event.payload.data.find("alice");
        MIRA_CHECK(pos != std::string::npos);
        event.payload.data.replace(pos, 5, "bob");
        const auto mismatch = resolve(event);
        MIRA_CHECK(!mismatch && mismatch.error().code == ErrorCode::DataLoss);
        checked = true;
        break;
    }
    MIRA_CHECK(checked);
    MIRA_CHECK(storage.value().close());
    return 0;
}

int task_memory_after_reopen() {
    PublicDeployment d;
    // An earlier scan may have recorded both roles before the task finished.
    // Wait for the scan containing the specific task, not a count of requests.
    const auto log = d.config.data_directory / d.config.agent_id.to_string() / "events/events.log";
    std::atomic<std::uintmax_t> proposed_at{};
    d.script.episode_proposed = [&] { proposed_at = std::filesystem::file_size(log); };
    d.config.memory_time_window = 1ms;
    d.config.memory_time_scan_interval = 50ms;
    d.script.decision->resolve_tool_names = true;
    d.script.outward->script = {send_message_call("decision", "create work"), text_response("sent"),
                                text_response("recalled")};
    d.script.decision->script = {create_task_call("quartzproject"), text_response("created")};
    d.script.task->script = {text_response(R"({"action":"done","reason":"task verified"})")};
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened);
    auto &service = *opened.value();
    MIRA_CHECK(completed(service, service.receive(d.first, wait_limit())));
    const auto recorded = [&] {
        const auto start = proposed_at.load();
        return start && logged(log, "MiraAgentRoleMemoryTimeWindowRecorded", start);
    };
    const auto until = wait_limit().deadline;
    while (!recorded() && std::chrono::steady_clock::now() < until)
        std::this_thread::sleep_for(10ms);
    MIRA_CHECK(recorded());
    MIRA_CHECK(d.script.memory_calls > 0 && !d.script.task->recorded().empty());
    MIRA_CHECK(service.close(wait_limit()).value().state == CloseState::Closed);
    auto again = ManagedConversation::open(d.config);
    MIRA_CHECK(again);
    auto next = again.value()->receive({{d.other, "2"}, "quartzproject", {}}, wait_limit());
    MIRA_CHECK(completed(*again.value(), next));
    MIRA_CHECK(again.value()->close(wait_limit()));
    const auto requests = d.script.outward->recorded();
    MIRA_CHECK(requests.size() == 3 &&
               request_text(requests.back()).find("cobaltmarker") != std::string::npos);
    return 0;
}

int tools_and_history() {
    PublicDeployment d;
    std::atomic<int> commands{}, hints{}, local{}, writes{}, sends{};
    std::atomic<bool> inspect{true};
    d.config.changed = [&] {
        ++hints;
        throw std::runtime_error("hint");
    };
    d.config.channel.authorized = [&](const HostRoute &, HostAccess a) {
        return a != HostAccess::Inspect || inspect.load();
    };
    d.config.channel.send = [&](const HostRoute &route, std::string_view text,
                                const OperationContext &, const PublicationHandoff &handoff) {
        if (route != d.chat || text != "visible" || !handoff() || handoff())
            return DeliveryState::NotSent;
        ++sends;
        return DeliveryState::Delivered;
    };
    auto &ops = d.config.basic_tools;
    ops.exec = [&](std::string_view cmd, std::string_view, const OperationContext &) {
        if (cmd == "status")
            ++commands;
        return CommandOutput{0, "command-output", false};
    };
    TextSnapshot file{{"file", "initial"}, "alpha"};
    ops.snapshot = [&](std::string_view, const OperationContext &) { return std::optional{file}; };
    ops.commit = [&](std::string_view, const std::optional<FileRevision> &expected,
                     std::string_view content, const OperationContext &) -> Result<FileRevision> {
        if (expected != file.revision)
            return service_error(ErrorCode::InvalidState, "wrong revision");
        file.text = content;
        file.revision.version = std::to_string(++writes);
        return file.revision;
    };
    d.config.tools = {
        {"local_status", "Read local status.",
         JsonSchema{parse_json(R"({"type":"object","properties":{},"additionalProperties":false})")
                        .value()},
         [&](const JsonValue &, const OperationContext &) {
             ++local;
             return JsonValue{"local-output"};
         },
         false}};
    auto bad = d.config;
    bad.tools[0].name = "send_message";
    MIRA_CHECK(!ManagedConversation::open(bad));
    bad.tools[0].name = "exec";
    MIRA_CHECK(!ManagedConversation::open(bad));
    bad.tools[0].name = "missing";
    bad.tools[0].invoke = {};
    MIRA_CHECK(!ManagedConversation::open(bad));
    d.script.outward->script = {
        commitment_tool_call("exec", R"({"command":"status"})"),
        commitment_tool_call("local_status", "{}"),
        commitment_tool_call("grep", R"({"path":"f","pattern":"alpha"})"),
        commitment_tool_call("read", R"({"path":"f"})"),
        commitment_tool_call("edit", R"({"path":"f","old":"alpha","new":"beta"})"),
        commitment_tool_call("read", R"({"path":"f"})"),
        commitment_tool_call("write", R"({"path":"f","content":"gamma"})"),
        publish_external_call("room", "visible"),
        text_response("never publish this")};
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened && !ManagedConversation::open(d.config));
    auto &service = *opened.value();
    auto receipt = service.receive(d.first, wait_limit());
    MIRA_CHECK(completed(service, receipt));
    MIRA_CHECK(commands == 1 && local == 1 && writes == 2 && sends == 1 && file.text == "gamma");
    const auto requests = d.script.outward->recorded();
    MIRA_CHECK(requests.size() == 9);
    for (std::size_t n = 1; n < requests.size(); ++n) {
        const auto &last = requests[n].input.back().content.back();
        auto *feedback = std::get_if<ToolResultPart>(&last);
        MIRA_CHECK(feedback && !feedback->failed);
    }
    MIRA_CHECK(service.receive(d.first, wait_limit()).acceptance == receipt.acceptance);
    MIRA_CHECK(service.receive({d.first.input, "different", {}}, wait_limit()).state ==
               IntakeState::Rejected);
    MIRA_CHECK(!service.progress(d.other, *receipt.acceptance, wait_limit()));
    MIRA_CHECK(!service.history(d.chat, "invalid", wait_limit()));
    MIRA_CHECK(!service.history(d.chat, "", {wait_limit().deadline, [] { return true; }}));
    inspect = false;
    MIRA_CHECK(!service.history(d.chat, "", wait_limit()) &&
               !service.inspect(d.first.input, wait_limit()) &&
               !service.progress(d.chat, *receipt.acceptance, wait_limit()));
    inspect = true;
    MIRA_CHECK(service.close(wait_limit()).value().state == CloseState::Closed);
    MIRA_CHECK(service.close(wait_limit()).value().state == CloseState::Closed && hints >= 2);
    MIRA_CHECK(!service.inspect(d.first.input, wait_limit()) &&
               service.receive(d.first, wait_limit()).state == IntakeState::Rejected);
    auto reopened = ManagedConversation::open(d.config);
    MIRA_CHECK(reopened);
    auto &again = *reopened.value();
    MIRA_CHECK(again.inspect(d.first.input, wait_limit()).value().acceptance == receipt.acceptance);
    MIRA_CHECK(completed(again, receipt));
    auto page = again.history(d.chat, "", wait_limit());
    MIRA_CHECK(page && page.value().entries.size() == 2 && !page.value().next_cursor);
    MIRA_CHECK(page.value().entries[0].find(d.first.text) != std::string::npos &&
               page.value().entries[1].find("visible") != std::string::npos);
    MIRA_CHECK(again.history(d.other, "", wait_limit()).value().entries.empty());
    MIRA_CHECK(again.close(wait_limit()) && d.script.inferred == 9 && sends == 1);
    return 0;
}

int ordered_handoff(bool first_committed, bool related) {
    PublicDeployment d;
    std::promise<void> ready, resume;
    auto proceed = resume.get_future();
    std::atomic<int> sends{}, lookups{};
    OperationId operation;
    d.config.channel.send = [&](const HostRoute &, std::string_view, const OperationContext &ctx,
                                const PublicationHandoff &handoff) {
        bool taken = first_committed && handoff();
        ready.set_value();
        if (proceed.wait_for(5s) != std::future_status::ready)
            return DeliveryState::NotSent;
        if (!taken && !handoff())
            return DeliveryState::NotSent;
        ++sends;
        operation = ctx.operation;
        return DeliveryState::Uncertain;
    };
    d.config.channel.lookup = [&](const HostRoute &route, OperationId id, const HostWait &) {
        if (route != d.chat || id != operation)
            return DeliveryState::Unknown;
        return ++lookups == 1 ? DeliveryState::Uncertain : DeliveryState::Delivered;
    };
    d.script.outward->script = {publish_external_call("room", "attachment"),
                                text_response("not public"), text_response("done")};
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened);
    auto &service = *opened.value();
    auto receipt = service.receive(d.first, wait_limit());
    MIRA_CHECK(receipt.acceptance && ready.get_future().wait_for(3s) == std::future_status::ready);
    auto active = service.progress(d.chat, *receipt.acceptance, wait_limit());
    MIRA_CHECK(active && active.value().size() == 1 &&
               active.value()[0].state == TaskState::Reasoning);
    const auto next = service.receive(
        related ? d.second : InboundMessage{{d.other, "2"}, "hello", {}}, wait_limit());
    MIRA_CHECK(next.acceptance &&
               service.progress(next.input.route, *next.acceptance, wait_limit()).value().empty());
    resume.set_value();
    MIRA_CHECK(completed(service, receipt) && completed(service, next));
    const int expected = first_committed || !related ? 1 : 0;
    auto report = service.close(wait_limit());
    MIRA_CHECK(report && sends == expected && lookups == expected);
    MIRA_CHECK(report.value().state ==
               (expected ? CloseState::ClosedWithPendingEffects : CloseState::Closed));
    if (expected)
        MIRA_CHECK(report.value().pending_effects == std::vector{operation});
    const auto count = d.script.inferred.load();
    for (int i = 0; i < 2; ++i) {
        auto again = ManagedConversation::open(d.config);
        MIRA_CHECK(again);
        auto page = again.value()->history(d.chat, "", wait_limit());
        MIRA_CHECK(page && page.value().entries.size() == static_cast<std::size_t>(1 + expected));
        MIRA_CHECK(again.value()->close(wait_limit()).value().state == CloseState::Closed);
        MIRA_CHECK(sends == expected && lookups == expected * 2 && d.script.inferred == count);
    }
    return 0;
}

int drain_and_resume() {
    PublicDeployment d;
    std::promise<void> ready, resume;
    auto proceed = resume.get_future();
    d.config.channel.send = [&](const HostRoute &, std::string_view, const OperationContext &,
                                const PublicationHandoff &handoff) {
        ready.set_value();
        (void)proceed.wait_for(5s);
        return handoff() ? DeliveryState::Delivered : DeliveryState::NotSent;
    };
    d.script.outward->script = {publish_external_call("room", "cancelled"), text_response("done")};
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened);
    auto &service = *opened.value();
    auto receipt = service.receive(d.first, wait_limit());
    MIRA_CHECK(receipt.acceptance && ready.get_future().wait_for(3s) == std::future_status::ready);
    IntakeReceipt last;
    for (int i = 0; i < 67; ++i) {
        last = service.receive({{d.mail, std::to_string(i)}, "waiting", {}}, wait_limit());
        MIRA_CHECK(last.acceptance);
    }
    auto page = service.history(d.mail, "", wait_limit());
    MIRA_CHECK(page && page.value().entries.size() == 64 && page.value().next_cursor);
    auto tail = service.history(d.mail, *page.value().next_cursor, wait_limit());
    MIRA_CHECK(tail && tail.value().entries.size() == 3 && !tail.value().next_cursor);
    auto closing = service.close({std::chrono::steady_clock::now() + 10ms, {}});
    MIRA_CHECK(closing && closing.value().state == CloseState::Draining);
    MIRA_CHECK(service.receive(d.first, wait_limit()).state == IntakeState::Rejected);
    resume.set_value();
    auto report = service.close(wait_limit());
    MIRA_CHECK(report && report.value().pending_work == 67);
    auto again = ManagedConversation::open(d.config);
    MIRA_CHECK(again && completed(*again.value(), last));
    MIRA_CHECK(again.value()->close(wait_limit()).value().pending_work == 0);
    return 0;
}

// The clock wakes decision, not the task. Both branches must go through create_task.
int report_task(bool scheduled, bool exported) {
    PublicDeployment d;
    const auto env =
        std::static_pointer_cast<adapters::simulator::SimulatorEnvironment>(d.config.environment);
    SessionId session;
    TaskId reader;
    int reads = 0;
    d.config.basic_tools.snapshot =
        [&](std::string_view path, const OperationContext &ctx) -> std::optional<TextSnapshot> {
        ++reads;
        session = ctx.session;
        reader = ctx.task;
        if (path != "report.csv" || env->executed_inputs().size() != 1)
            return {};
        return TextSnapshot{{"report", exported ? "2" : "1"},
                            exported ? "today,42" : "yesterday,9"};
    };
    const std::string goal = "Export today's report and check report.csv";
    d.script.outward->script = {send_message_call("decision", goal), text_response("noted")};
    auto &decision = *d.script.decision;
    auto &task = *d.script.task;
    decision.resolve_tool_names = task.resolve_tool_names = true;
    task.script = {
        text_response(R"({"action":"tap","x":0.4,"y":0.6,"reason":"export report"})"),
        commitment_tool_call("read", R"({"path":"report.csv"})"),
        text_response(
            exported ? R"({"action":"done","effect_confirmed":true,"reason":"current report"})"
                     : R"({"action":"done","effect_confirmed":false,"reason":"stale report"})")};
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened);
    const auto due = std::chrono::floor<std::chrono::milliseconds>(Timestamp::now().wall + 1s);
    if (scheduled) {
        decision.script = {
            commitment_tool_call("commitment_create",
                                 to_json_string(JsonValue::Object{
                                     {"title", goal}, {"due_at_unix_nanos", wall_nanos(due)}})),
            text_response("scheduled")};
    }
    decision.script.push_back(create_task_call(goal));
    decision.script.push_back(text_response("started"));
    auto &service = *opened.value();
    MIRA_CHECK(completed(service, service.receive({d.first.input, goal, {}}, wait_limit())));
    const auto log = d.config.data_directory / d.config.agent_id.to_string() / "events/events.log";
    const auto settled = [&] { return logged(log, "MiraTaskAgentSettled"); };
    const auto until = wait_limit().deadline;
    while (!settled() && std::chrono::steady_clock::now() < until)
        std::this_thread::sleep_for(10ms);
    MIRA_CHECK(settled());
    {
        std::unique_lock lock(decision.mutex);
        MIRA_CHECK(decision.cv.wait_until(
            lock, until, [&] { return decision.requests.size() >= decision.script.size(); }));
    }
    MIRA_CHECK(service.close(wait_limit()).value().state == CloseState::Closed);
    const auto decisions = decision.recorded();
    MIRA_CHECK(decisions.size() == (scheduled ? 4 : 2));
    MIRA_CHECK(d.script.outward->recorded().size() == 2);
    if (scheduled) {
        const auto *creation =
            std::get_if<ToolResultPart>(&decisions[1].input.back().content.back());
        MIRA_CHECK(creation && !creation->failed && creation->result.find("commitment"));
        const auto *id = creation->result.find("commitment")->find("id");
        const auto text = request_text(decisions[2]);
        const auto notice = text.find("Commitment due notification");
        MIRA_CHECK(notice != std::string::npos && id && id->as_string());
        MIRA_CHECK(text.find(*id->as_string(), notice) != std::string::npos);
    }
    const auto *created =
        std::get_if<ToolResultPart>(&decisions.back().input.back().content.back());
    MIRA_CHECK(created && !created->failed && created->result.find("task_id") && reads == 1);
    MIRA_CHECK(*created->result.find("task_id") == JsonValue{reader.to_string()});
    const auto requests = task.recorded();
    MIRA_CHECK(requests.size() == 3 &&
               request_text(requests.front()).find(goal) != std::string::npos);
    const auto check = request_text(requests.back());
    MIRA_CHECK(check.find("Previous input (completed)") != std::string::npos);
    MIRA_CHECK(check.find(exported ? "today,42" : "yesterday,9") != std::string::npos);
    const auto inputs = env->executed_inputs();
    MIRA_CHECK(inputs.size() == 1 && env->observation_count() == requests.size());

    // Reopen the journal for evidence only. No host dispatch or direct task injection.
    auto storage = ServiceStorage::open(d.config);
    MIRA_CHECK(storage);
    const auto page = storage.value().events->read({session, {}, 4096});
    MIRA_CHECK(page);
    std::vector<std::string> trace;
    for (const auto &event : page.value().events) {
        const auto &[type, data, classification] = event.payload;
        if (type != "ActionReceipt" && type != "ToolExecuted" && type != "VerificationResult" &&
            type != "MiraTaskAgentSettled")
            continue;
        MIRA_CHECK(event.task_id == reader);
        trace.push_back(type);
        if (type == "ActionReceipt") {
            MIRA_CHECK(!scheduled || event.timestamp.wall >= due);
            MIRA_CHECK(data.starts_with(inputs.front().action_id.to_string() + "|"));
            continue;
        }
        const auto payload = parse_json(data);
        MIRA_CHECK(payload);
        if (type == "MiraTaskAgentSettled") {
            const auto &body = payload.value();
            MIRA_CHECK(!body.find("settlement_error") && body.find("outcome"));
            MIRA_CHECK(*body.find("outcome") == JsonValue{exported ? "Completed" : "Failed"});
            continue;
        }
        const auto *detail = payload.value().find("detail");
        MIRA_CHECK(detail);
        if (type == "ToolExecuted") {
            MIRA_CHECK(detail->find("wire_name") &&
                       *detail->find("wire_name") == JsonValue{"read"});
            MIRA_CHECK(detail->find("failed") && *detail->find("failed") == JsonValue{false});
        } else {
            MIRA_CHECK(detail->find("action_id") && detail->find("verdict"));
            MIRA_CHECK(*detail->find("action_id") ==
                       JsonValue{inputs.front().action_id.to_string()});
            MIRA_CHECK(*detail->find("verdict") == JsonValue{"satisfied"});
        }
    }
    std::vector<std::string> expected{"ActionReceipt", "ToolExecuted"};
    if (exported)
        expected.emplace_back("VerificationResult");
    expected.emplace_back("MiraTaskAgentSettled");
    MIRA_CHECK(trace == expected);
    return 0;
}

int due_report_delivery(DeliveryState channel_state) {
    PublicDeployment d;
    const std::string report = "today,42";
    const std::string goal = "Export report.csv and send it to room";
    const std::string job = "Export report.csv and return the checked row to outward";
    const auto env =
        std::static_pointer_cast<adapters::simulator::SimulatorEnvironment>(d.config.environment);
    SessionId session;
    TaskId reader;
    d.config.basic_tools.snapshot =
        [&](std::string_view path, const OperationContext &ctx) -> std::optional<TextSnapshot> {
        if (path != "report.csv" || env->executed_inputs().size() != 1)
            return {};
        session = ctx.session;
        reader = ctx.task;
        return TextSnapshot{{"report", "2"}, report};
    };
    std::vector<OperationId> attempts;
    d.config.channel.send = [&](const HostRoute &route, std::string_view body,
                                const OperationContext &ctx, const PublicationHandoff &handoff) {
        attempts.push_back(ctx.operation);
        if (route != d.chat || body != report || !handoff())
            return DeliveryState::Unknown;
        return channel_state;
    };
    auto &task = *d.script.task;
    auto &outward = *d.script.outward;
    auto &decision = *d.script.decision;
    task.resolve_tool_names = decision.resolve_tool_names = true;
    task.script = {text_response(R"({"action":"tap","x":0.4,"y":0.6,"reason":"export"})"),
                   commitment_tool_call("read", R"({"path":"report.csv"})")};
    task.continuation = [report](const ModelRequest &request) {
        const auto text = request_text(request);
        if (text.find("sender_task_id") != std::string::npos)
            return text_response(
                R"({"action":"done","effect_confirmed":true,"reason":"report ready"})");
        if (text.find(report) != std::string::npos)
            return send_message_call("outward", report);
        return text_response(R"({"action":"fail","reason":"missing report or handoff"})");
    };
    // Only the channel knows its configured outcome. The scripts see model inputs, not host state.
    outward.script = {send_message_call("decision", goal), text_response("noted")};
    outward.continuation = [report](const ModelRequest &request) {
        const auto *receipt = std::get_if<ToolResultPart>(&request.input.back().content.back());
        if (!receipt && request_text(request).find(report) != std::string::npos)
            return publish_external_call("room", report);
        if (receipt && receipt->failed &&
            receipt->safe_error_summary.find("not sent") != std::string::npos)
            return send_message_call("decision", receipt->safe_error_summary);
        const auto *operation = receipt ? receipt->result.find("operation_id") : nullptr;
        if (operation && operation->as_string() && !receipt->failed &&
            receipt->result.find("state") &&
            *receipt->result.find("state") == JsonValue{"delivered"})
            return send_message_call("decision", "report delivered: " + *operation->as_string());
        return text_response("recorded");
    };
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened);
    const auto due = std::chrono::floor<std::chrono::milliseconds>(Timestamp::now().wall + 1s);
    decision.script = {
        commitment_tool_call("commitment_create",
                             to_json_string(JsonValue::Object{
                                 {"title", goal}, {"due_at_unix_nanos", wall_nanos(due)}})),
        text_response("scheduled"), create_task_call(job), text_response("started"),
        commitment_tool_call("commitment_list", "{}")};
    decision.continuation = [](const ModelRequest &request) {
        const auto *last = receipt(request);
        const auto *items = last ? last->result.find("commitments") : nullptr;
        if (items && items->as_array() && items->as_array()->size() == 1 &&
            request_text(request).find("report delivered: ") != std::string::npos) {
            const auto &item = items->as_array()->front();
            if (item.find("id") && item.find("revision"))
                return commitment_tool_call(
                    "commitment_fulfill",
                    to_json_string(JsonValue::Object{{"id", *item.find("id")},
                                                     {"revision", *item.find("revision")}}));
        }
        return text_response("reviewed");
    };
    auto &service = *opened.value();
    MIRA_CHECK(completed(service, service.receive({d.first.input, goal, {}}, wait_limit())));
    const bool sent = channel_state == DeliveryState::Delivered;
    const auto until = wait_limit().deadline;
    const auto reached = [&](SubagentProbe &probe, std::size_t count) {
        std::unique_lock lock(probe.mutex);
        return probe.cv.wait_until(lock, until, [&] { return probe.requests.size() >= count; });
    };
    MIRA_CHECK(reached(decision, sent ? 7 : 6) && reached(outward, 5));
    const auto log = d.config.data_directory / d.config.agent_id.to_string() / "events/events.log";
    while (!logged(log, "MiraTaskAgentSettled") && std::chrono::steady_clock::now() < until)
        std::this_thread::sleep_for(10ms);
    MIRA_CHECK(service.close(wait_limit()).value().state == CloseState::Closed);
    const auto work = task.recorded(), external = outward.recorded(), choices = decision.recorded();
    MIRA_CHECK(work.size() == 4 && request_text(work.front()).find(job) != std::string::npos &&
               request_text(work[2]).find(report) != std::string::npos);
    MIRA_CHECK(external.size() == 5 && request_text(external[2]).find(report) != std::string::npos);
    MIRA_CHECK(attempts.size() == 1 && choices.size() == (sent ? 7u : 6u));
    const auto operation = attempts.front().to_string();
    MIRA_CHECK(request_text(choices[4])
                   .find(sent ? "report delivered: " + operation : "publication not sent") !=
               std::string::npos);
    const auto *created = std::get_if<ToolResultPart>(&choices[3].input.back().content.back());
    MIRA_CHECK(created && created->result.find("task_id") &&
               *created->result.find("task_id") == JsonValue{reader.to_string()});

    // Inspect durable evidence after shutdown, without issuing another turn or a settlement.
    auto storage = ServiceStorage::open(d.config);
    MIRA_CHECK(storage);
    auto &store = storage.value();
    auto page = store.events->read({session, {}, 4096});
    MIRA_CHECK(page);
    MIRA_CHECK(std::ranges::count_if(page.value().events, [&](const auto &event) {
                   if (event.task_id != reader || event.payload.type != "MiraTaskAgentSettled")
                       return false;
                   const auto data = parse_json(event.payload.data);
                   return data && data.value().find("outcome") &&
                          *data.value().find("outcome") == JsonValue{"Completed"} &&
                          !data.value().find("settlement_error");
               }) == 1);
    auto history = store.history(d.config, d.chat, "", wait_limit());
    MIRA_CHECK(history && history.value().entries.size() == (sent ? 2u : 1u));
    if (sent) {
        const auto &entry = history.value().entries.back();
        MIRA_CHECK(entry.find(operation) != std::string::npos &&
                   entry.find(report) != std::string::npos);
    }
    const auto goals = store.goals->list(
        {{store.principal.tenant_id, store.principal.user_id}, {}, 2, {}, GoalKind::Commitment});
    MIRA_CHECK(goals && goals.value().records.size() == 1);
    const auto &goal_record = goals.value().records.front();
    const auto notice = request_text(choices[2]);
    const auto start = notice.find("Commitment due notification");
    MIRA_CHECK(start != std::string::npos &&
               notice.find(goal_record.key.id.to_string(), start) != std::string::npos);
    const auto *list = receipt(choices[5]);
    const auto *items = list ? list->result.find("commitments") : nullptr;
    MIRA_CHECK(items && items->as_array() && items->as_array()->size() == 1);
    const auto &pending = items->as_array()->front();
    MIRA_CHECK(pending.find("id") &&
               *pending.find("id") == JsonValue{goal_record.key.id.to_string()});
    MIRA_CHECK(pending.find("state") && *pending.find("state") == JsonValue{"pending"});
    MIRA_CHECK(pending.find("revision") &&
               *pending.find("revision") ==
                   JsonValue{static_cast<std::int64_t>(goal_record.revision) - (sent ? 1 : 0)});
    MIRA_CHECK(goal_record.state == (sent ? GoalState::Fulfilled : GoalState::Pending));
    MIRA_CHECK(goal_record.resolution.has_value() == sent);
    if (sent) {
        const auto *settled =
            std::get_if<ToolResultPart>(&choices.back().input.back().content.back());
        MIRA_CHECK(settled && !settled->failed && settled->result.find("evidence") &&
                   *settled->result.find("evidence") ==
                       JsonValue{goal_record.resolution->evidence.to_string()});
    }
    return 0;
}

int recurring_task_after_reopen() {
    PublicDeployment d;
    const auto env =
        std::static_pointer_cast<adapters::simulator::SimulatorEnvironment>(d.config.environment);
    const std::string goal = "Refresh the dashboard";
    d.script.outward->script = {send_message_call("decision", goal), text_response("noted")};
    auto &decision = *d.script.decision;
    decision.resolve_tool_names = true;
    for (int i = 0; i < 2; ++i) {
        d.script.task->script.push_back(
            text_response(R"({"action":"tap","x":0.4,"y":0.6,"reason":"refresh"})"));
        d.script.task->script.push_back(
            text_response(R"({"action":"done","effect_confirmed":true,"reason":"refreshed"})"));
    }
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened);
    const auto first = std::chrono::floor<std::chrono::milliseconds>(Timestamp::now().wall + 1s);
    constexpr auto interval = 1500ms;
    decision.script = {
        commitment_tool_call("commitment_create", to_json_string(JsonValue::Object{
                                                      {"title", goal},
                                                      {"due_at_unix_nanos", wall_nanos(first)},
                                                      {"interval_ms", interval.count()}})),
        text_response("scheduled"),
        create_task_call(goal),
        text_response("first started"),
        text_response("skip this occurrence"),
        create_task_call(goal),
        text_response("third started")};
    MIRA_CHECK(completed(*opened.value(),
                         opened.value()->receive({d.first.input, goal, {}}, wait_limit())));

    // Restart after the first task. Only Mira's timer can deliver the next two occurrences.
    const auto log = d.config.data_directory / d.config.agent_id.to_string() / "events/events.log";
    for (const bool reopen : {false, true}) {
        const auto offset = reopen ? std::filesystem::file_size(log) : 0;
        if (reopen) {
            opened = ManagedConversation::open(d.config);
            MIRA_CHECK(opened);
        }
        const auto until = wait_limit().deadline;
        {
            std::unique_lock lock(decision.mutex);
            MIRA_CHECK(decision.cv.wait_until(
                lock, until, [&] { return decision.requests.size() >= (reopen ? 7u : 4u); }));
        }
        while (!logged(log, "MiraTaskAgentSettled", offset) &&
               std::chrono::steady_clock::now() < until)
            std::this_thread::sleep_for(10ms);
        MIRA_CHECK(logged(log, "MiraTaskAgentSettled", offset));
        MIRA_CHECK(opened.value()->close(wait_limit()).value().state == CloseState::Closed);
        MIRA_CHECK(env->executed_inputs().size() == (reopen ? 2u : 1u));
    }
    const auto choices = decision.recorded();
    MIRA_CHECK(choices.size() == 7 && d.script.outward->recorded().size() == 2 &&
               d.script.task->recorded().size() == 4);
    auto storage = ServiceStorage::open(d.config);
    MIRA_CHECK(storage);
    auto &store = storage.value();
    const auto plans = store.goals->list_active_plans(
        {{store.principal.tenant_id, store.principal.user_id}, 2, {}});
    MIRA_CHECK(plans && plans.value().records.size() == 1);
    const auto &plan = plans.value().records.front();
    MIRA_CHECK(plan.next_at == first + 3 * interval);
    const auto history = store.goals->list_occurrence_history({plan.key});
    MIRA_CHECK(history && history.value().records.size() == 3);
    auto due = first;
    auto occurrence = history.value().records.begin();
    for (const auto request : {2u, 4u, 5u}) {
        const auto &entry = *occurrence++;
        MIRA_CHECK(entry.recorded && !entry.dispatch && entry.key.plan_revision == plan.revision &&
                   entry.key.scheduled_at == due);
        const auto text = request_text(choices[request]);
        const auto notice = text.rfind("Commitment due notification");
        MIRA_CHECK(notice != std::string::npos &&
                   text.find("plan:" + plan.key.id.to_string(), notice) != std::string::npos &&
                   text.find(std::to_string(wall_nanos(due)), notice) != std::string::npos);
        due += interval;
    }
    // One outward handoff and three distinct notifications, even if inbox items are batched.
    const auto messages = store.events->read({agent_role_session(store.runtime_id), {}, 4096});
    MIRA_CHECK(messages);
    std::set<std::string> delivered;
    for (const auto &event : messages.value().events) {
        if (event.payload.type != "MiraAgentMessageDelivered")
            continue;
        const auto data = parse_json(event.payload.data);
        const auto *id = data ? data.value().find("message_id") : nullptr;
        MIRA_CHECK(id && id->as_string() && delivered.insert(*id->as_string()).second);
    }
    MIRA_CHECK(delivered.size() == 4);
    // Neither the skipped occurrence nor replaying the first on open may add a task.
    std::set<std::string> started;
    for (const auto request : {3u, 6u}) {
        const auto *result = receipt(choices[request]);
        const auto *id = result ? result->result.find("task_id") : nullptr;
        MIRA_CHECK(id && id->as_string() && started.insert(*id->as_string()).second);
    }
    const auto sources = store.events->read_sources({"MiraTaskAgentSettled", store.runtime_id});
    MIRA_CHECK(sources);
    for (const auto &source : sources.value().sources) {
        const auto page = store.events->read({source.session, {}, 4096});
        MIRA_CHECK(page);
        for (const auto &event : page.value().events) {
            if (event.payload.type != "MiraTaskAgentSettled")
                continue;
            const auto data = parse_json(event.payload.data);
            MIRA_CHECK(event.task_id && started.erase(event.task_id->to_string()) == 1 && data &&
                       data.value().find("outcome") &&
                       *data.value().find("outcome") == JsonValue{"Completed"} &&
                       !data.value().find("settlement_error"));
        }
    }
    MIRA_CHECK(started.empty());
    return 0;
}

auto adjust_next_occurrence(bool skip, WallTimePoint moved) {
    return [skip, moved](const ModelRequest &request) {
        const auto *result = std::get_if<ToolResultPart>(&request.input.back().content.back());
        const auto *plan = result ? result->result.find("commitment") : nullptr;
        const auto *list = result ? result->result.find("commitments") : nullptr;
        if (list && list->as_array() && list->as_array()->size() == 1)
            plan = &list->as_array()->front();
        if (plan && plan->find("revision") && *plan->find("revision") == JsonValue{1} &&
            plan->find("id") && plan->find("due_at_unix_nanos")) {
            return commitment_tool_call(
                "commitment_adjust",
                to_json_string(JsonValue::Object{
                    {"id", *plan->find("id")},
                    {"revision", *plan->find("revision")},
                    {"occurrence_at_unix_nanos", *plan->find("due_at_unix_nanos")},
                    {"due_at_unix_nanos", skip ? JsonValue{} : JsonValue{wall_nanos(moved)}}}));
        }
        return text_response("reviewed");
    };
}

int change_next_occurrence(bool skip) {
    PublicDeployment d;
    d.script.outward->script = {send_message_call("decision", "review dashboard schedule"),
                                text_response("noted")};
    auto &decision = *d.script.decision;
    decision.resolve_tool_names = true;
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened);
    const auto first = std::chrono::floor<std::chrono::milliseconds>(Timestamp::now().wall + 1s);
    constexpr auto interval = 1500ms;
    const auto moved = first + 500ms;
    decision.script = {commitment_tool_call(
        "commitment_create",
        to_json_string(JsonValue::Object{{"title", "dashboard"},
                                         {"due_at_unix_nanos", wall_nanos(first)},
                                         {"interval_ms", interval.count()}}))};
    decision.continuation = adjust_next_occurrence(skip, moved);
    MIRA_CHECK(completed(*opened.value(), opened.value()->receive(d.first, wait_limit())));
    const auto reached = [&](std::size_t count) {
        std::unique_lock lock(decision.mutex);
        return decision.cv.wait_for(lock, 5s, [&] { return decision.requests.size() >= count; });
    };
    MIRA_CHECK(reached(3));
    MIRA_CHECK(opened.value()->close(wait_limit()).value().state == CloseState::Closed);
    MIRA_CHECK(Timestamp::now().wall < first);
    opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened && reached(skip ? 4 : 5));
    MIRA_CHECK(opened.value()->close(wait_limit()).value().state == CloseState::Closed);
    const auto requests = decision.recorded();
    MIRA_CHECK(requests.size() == (skip ? 4u : 5u) && d.script.task->recorded().empty() &&
               d.script.outward->recorded().size() == 2);
    const auto *result = std::get_if<ToolResultPart>(&requests[2].input.back().content.back());
    const auto *changed = result ? result->result.find("commitment") : nullptr;
    MIRA_CHECK(changed && changed->find("due_at_unix_nanos") &&
               *changed->find("due_at_unix_nanos") ==
                   JsonValue{wall_nanos(skip ? first + interval : moved)});
    auto storage = ServiceStorage::open(d.config);
    MIRA_CHECK(storage);
    auto &store = storage.value();
    const auto plans = store.goals->list_active_plans(
        {{store.principal.tenant_id, store.principal.user_id}, 2, {}});
    MIRA_CHECK(plans && plans.value().records.size() == 1);
    const auto &plan = plans.value().records.front();
    MIRA_CHECK(plan.revision == 2 && plan.definition->first_at == first && !plan.original_at &&
               plan.next_at == first + 2 * interval);
    const auto history = store.goals->list_occurrence_history({plan.key});
    MIRA_CHECK(history && history.value().records.size() == requests.size() - 3);
    std::size_t index = 3;
    for (const auto &entry : history.value().records) {
        const auto expected = !skip && index == 3 ? moved : first + interval;
        const auto text = request_text(requests[index++]);
        const auto notice = text.rfind("Commitment due notification");
        MIRA_CHECK(entry.recorded && !entry.dispatch && entry.key.scheduled_at == expected &&
                   notice != std::string::npos &&
                   text.find(std::to_string(wall_nanos(expected)), notice) != std::string::npos);
    }
    return 0;
}

enum class WeeklyChange { None, Move, Skip };

int weekly_commitment_from_decision(WeeklyChange change) {
    using namespace std::chrono;
    PublicDeployment d;
    const auto today = floor<days>(Timestamp::now().wall);
    const auto monday = today + (Monday - weekday{today}) + days{7};
    const auto first = monday + 14h + 15min;
    const auto second = first + 167h;
    const auto third = second + 169h;
    d.config.time_zones["Test/Eastern"] = {"rules-v1",
                                           today - days{3},
                                           monday + days{15},
                                           -5h,
                                           {{monday + days{6}, -4h}, {monday + days{13}, -5h}}};
    d.script.outward->script = {send_message_call("decision", "weekly at 09:15"),
                                text_response("noted")};
    auto &decision = *d.script.decision;
    decision.resolve_tool_names = true;
    const auto weekly = [&](std::string zone, bool interval) {
        JsonValue::Object args{{"title", "weekly review"},
                               {"time_zone", std::move(zone)},
                               {"weekday", 1},
                               {"local_hour", 9},
                               {"local_minute", 15},
                               {"due_at_unix_nanos", wall_nanos(monday)}};
        if (interval)
            args.emplace_back("interval_ms", 604800000);
        return commitment_tool_call("commitment_create", to_json_string(args));
    };
    decision.script = {weekly("Test/Missing", false), weekly("Test/Eastern", true),
                       weekly("Test/Eastern", false),
                       commitment_tool_call("commitment_list", "{}")};
    const auto moved = first + 24h;
    const bool adjust = change != WeeklyChange::None;
    const auto count = adjust ? 6u : 5u;
    if (adjust)
        decision.continuation = adjust_next_occurrence(change == WeeklyChange::Skip, moved);
    else
        decision.script.push_back(text_response("scheduled"));
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened &&
               completed(*opened.value(), opened.value()->receive(d.first, wait_limit())));
    {
        std::unique_lock lock(decision.mutex);
        MIRA_CHECK(
            decision.cv.wait_for(lock, 5s, [&] { return decision.requests.size() >= count; }));
    }
    MIRA_CHECK(opened.value()->close(wait_limit()).value().state == CloseState::Closed);
    const auto requests = decision.recorded();
    MIRA_CHECK(requests.size() == count &&
               std::ranges::any_of(requests.front().tools, [](const auto &tool) {
                   return tool.wire_name == "commitment_create" &&
                          tool.description.find("Test/Eastern") != std::string::npos;
               }));
    const auto result = [&](std::size_t i) {
        return std::get_if<ToolResultPart>(&requests[i].input.back().content.back());
    };
    MIRA_CHECK(result(1) && result(1)->failed && result(2) && result(2)->failed);
    MIRA_CHECK(result(3) && !result(3)->failed && result(4) && !result(4)->failed);
    const auto *record = result(3)->result.find("commitment");
    const auto *list = result(4)->result.find("commitments");
    MIRA_CHECK(record && list && list->as_array() && list->as_array()->size() == 1 &&
               list->as_array()->front() == *record);
    MIRA_CHECK(record->find("time_zone") &&
               *record->find("time_zone") == JsonValue{"Test/Eastern"} && record->find("weekday") &&
               *record->find("weekday") == JsonValue{1} && record->find("due_at_unix_nanos") &&
               *record->find("due_at_unix_nanos") == JsonValue{wall_nanos(first)});

    if (adjust) {
        MIRA_CHECK(result(5) && !result(5)->failed);
        const auto *changed = result(5)->result.find("commitment");
        MIRA_CHECK(changed && changed->find("due_at_unix_nanos") &&
                   *changed->find("due_at_unix_nanos") ==
                       JsonValue{wall_nanos(change == WeeklyChange::Skip ? second : moved)});
    }

    // Reopen the same plan without supplying any new rules. Use explicit state-service cutoffs
    // rather than waiting three weeks or changing the process clock.
    d.config.time_zones.clear();
    auto storage = ServiceStorage::open(d.config);
    MIRA_CHECK(storage);
    auto &store = storage.value();
    SqliteCommitmentService service(*store.goals,
                                    {store.principal.tenant_id, store.principal.user_id});
    std::vector<WallTimePoint> expected{second, third};
    if (change != WeeklyChange::Skip)
        expected.insert(expected.begin(), adjust ? moved : first);
    for (const auto at : expected) {
        MIRA_CHECK(service.due(at - 1ms, {}).value().empty());
        const auto due = service.due(at, {});
        MIRA_CHECK(due && due.value().size() == 1);
        const auto &item = due.value().front();
        MIRA_CHECK(item.calendar && item.calendar->rules_version == "rules-v1" &&
                   item.due_at == at && item.revision == (adjust ? 2u : 1u));
        MIRA_CHECK(service.notify_due(item.id, item.revision, at, EventId::generate(), at, {}));
    }
    const auto paused = service.list({});
    MIRA_CHECK(paused && paused.value().size() == 1 && !paused.value().front().due_at &&
               paused.value().front().calendar && service.due(third + days{7}, {}).value().empty());
    const auto plans = store.goals->list_active_plans(
        {{store.principal.tenant_id, store.principal.user_id}, 2, {}});
    MIRA_CHECK(plans && plans.value().records.size() == 1);
    const auto &plan = plans.value().records.front();
    MIRA_CHECK(!plan.original_at && !plan.next_at);
    const auto history = store.goals->list_occurrence_history({plan.key});
    MIRA_CHECK(history && history.value().records.size() == expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i)
        MIRA_CHECK(history.value().records[i].key.scheduled_at == expected[i]);
    return 0;
}

int weekly_due_on_open(bool extend) {
    using namespace std::chrono;
    PublicDeployment d;
    // The deployment went offline after the first Monday, before the offset changed.
    const auto today = floor<days>(Timestamp::now().wall);
    const auto monday = today - (weekday{today} - Monday) - days{14};
    const auto second = monday + days{7} + 13h;
    const GoalCalendarRule rule{"Test/Eastern",
                                "rules-v1",
                                monday - days{3},
                                extend ? second : monday + days{9},
                                -5h,
                                {{monday + days{6}, -4h}},
                                9h,
                                1};
    const GoalKey key{{TenantId{d.config.agent_id}, UserId{d.config.agent_id}}, Id128::generate()};
    {
        auto storage = ServiceStorage::open(d.config);
        MIRA_CHECK(storage && storage.value().goals->create_plan(
                                  key, {"weekly", EventId::generate(), monday, 0ms, rule}));
        MIRA_CHECK(storage.value().goals->record_occurrence({key, 1, monday + 14h}, monday + 14h));
    }
    if (extend) {
        // The second Monday is exactly the old exclusive end. It must not be lost on restart.
        d.config.time_zones[rule.time_zone] = {
            "rules-v2", second - days{2}, monday + days{9}, -5h, {{monday + days{6}, -4h}}};
    }
    auto &decision = *d.script.decision;
    decision.resolve_tool_names = true;
    decision.script = {commitment_tool_call("commitment_list", "{}"),
                       text_response("review the paused schedule")};
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened);
    {
        std::unique_lock lock(decision.mutex);
        MIRA_CHECK(decision.cv.wait_for(lock, 5s, [&] { return decision.requests.size() >= 2; }));
    }
    MIRA_CHECK(opened.value()->close(wait_limit()).value().state == CloseState::Closed);
    const auto requests = decision.recorded();
    MIRA_CHECK(requests.size() == 2 && d.script.task->recorded().empty() &&
               d.script.outward->recorded().empty());
    const auto *result = receipt(requests.back());
    const auto *list = result ? result->result.find("commitments") : nullptr;
    MIRA_CHECK(list && list->as_array() && list->as_array()->size() == 1);
    const auto *paused = list->as_array()->front().find("calendar_paused");
    MIRA_CHECK(paused && *paused == JsonValue{true});
    // The notification describes the elapsed occurrence, not the now-paused plan.
    const auto current = "[recalled goal snapshot] " + to_json_string(list->as_array()->front());
    MIRA_CHECK(request_text(requests.front()).find(current) != std::string::npos);
    if (extend) {
        auto reopened = ManagedConversation::open(d.config);
        MIRA_CHECK(reopened &&
                   reopened.value()->close(wait_limit()).value().state == CloseState::Closed);
        MIRA_CHECK(decision.recorded().size() == 2);
    }
    auto storage = ServiceStorage::open(d.config);
    MIRA_CHECK(storage);
    const auto plan = storage.value().goals->read_plan(key);
    MIRA_CHECK(plan && plan.value() && !plan.value()->next_at &&
               plan.value()->revision == (extend ? 2u : 1u));
    if (extend) {
        const auto &definition = *plan.value()->definition;
        MIRA_CHECK(definition.title == "weekly" && definition.first_at == second &&
                   definition.calendar && definition.calendar->rules_version == "rules-v2" &&
                   definition.calendar->weekdays == 1 &&
                   definition.calendar->local_time_of_day == 9h);
    }
    const auto history = storage.value().goals->list_occurrence_history({key});
    MIRA_CHECK(history && history.value().records.size() == 2);
    for (const auto i : {0u, 1u}) {
        const auto at = monday + 14h + i * 167h;
        const auto &entry = history.value().records[i];
        MIRA_CHECK(entry.recorded && !entry.dispatch && entry.key.scheduled_at == at &&
                   entry.key.plan_revision == (extend && i == 1 ? 2u : 1u));
    }
    const auto text = request_text(requests.front());
    const auto start = text.find("Commitment due notification");
    MIRA_CHECK(start != std::string::npos &&
               text.find("Commitment due notification", start + 1) == std::string::npos &&
               text.find(std::to_string(wall_nanos(monday + 14h + 167h)), start) !=
                   std::string::npos);
    return 0;
}

int extend_after_skipping_last_week() {
    using namespace std::chrono;
    PublicDeployment d;
    const auto today = floor<days>(Timestamp::now().wall);
    const auto monday = today + (Monday - weekday{today}) + days{7};
    const GoalCalendarRule rule{
        "Test/Eastern", "v1", today - days{3}, monday + days{1}, -5h, {}, 9h, 1};
    const GoalKey key{{TenantId{d.config.agent_id}, UserId{d.config.agent_id}}, Id128::generate()};
    {
        auto storage = ServiceStorage::open(d.config);
        MIRA_CHECK(storage && storage.value().goals->create_plan(
                                  key, {"weekly", EventId::generate(), monday, 0ms, rule}));
    }
    d.config.time_zones[rule.time_zone] = {
        "v2", rule.valid_from, monday + days{9}, -5h, {{monday + days{6}, -4h}}};
    d.script.outward->script = {send_message_call("decision", "skip this Monday"),
                                text_response("noted")};
    auto &decision = *d.script.decision;
    decision.resolve_tool_names = true;
    decision.script = {commitment_tool_call("commitment_list", "{}")};
    decision.continuation = adjust_next_occurrence(true, {});
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened &&
               completed(*opened.value(), opened.value()->receive(d.first, wait_limit())));
    {
        std::unique_lock lock(decision.mutex);
        MIRA_CHECK(decision.cv.wait_for(lock, 5s, [&] { return decision.requests.size() >= 3; }));
    }
    MIRA_CHECK(opened.value()->close(wait_limit()).value().state == CloseState::Closed);
    const auto requests = decision.recorded();
    const auto *result = std::get_if<ToolResultPart>(&requests.back().input.back().content.back());
    const auto *plan = result ? result->result.find("commitment") : nullptr;
    const auto next = monday + days{7} + 13h;
    // The tool matched v1, skipped to v2, and the extension returned v3, not a stale pause.
    MIRA_CHECK(plan && plan->find("revision") && *plan->find("revision") == JsonValue{3} &&
               plan->find("due_at_unix_nanos") &&
               *plan->find("due_at_unix_nanos") == JsonValue{wall_nanos(next)});
    d.config.time_zones.clear();
    auto storage = ServiceStorage::open(d.config);
    MIRA_CHECK(storage);
    const auto persisted = storage.value().goals->read_plan(key);
    MIRA_CHECK(persisted && persisted.value() && persisted.value()->next_at == next &&
               persisted.value()->revision == 3 &&
               storage.value().goals->list_occurrence_history({key}).value().records.empty());
    return 0;
}
} // namespace
int main() {
    for (auto change : {WeeklyChange::None, WeeklyChange::Move, WeeklyChange::Skip})
        MIRA_CHECK(weekly_commitment_from_decision(change) == 0);
    MIRA_CHECK(weekly_due_on_open(false) == 0);
    MIRA_CHECK(weekly_due_on_open(true) == 0);
    MIRA_CHECK(extend_after_skipping_last_week() == 0);
    MIRA_CHECK(change_next_occurrence(false) == 0);
    MIRA_CHECK(change_next_occurrence(true) == 0);
    MIRA_CHECK(recurring_task_after_reopen() == 0);
    MIRA_CHECK(due_report_delivery(DeliveryState::Delivered) == 0);
    MIRA_CHECK(due_report_delivery(DeliveryState::NotSent) == 0);
    MIRA_CHECK(report_task(false, true) == 0);
    MIRA_CHECK(report_task(true, true) == 0);
    MIRA_CHECK(report_task(true, false) == 0);
    MIRA_CHECK(decision_schedules_commitments() == 0);
    MIRA_CHECK(blocked_model_redelivery() == 0);
    MIRA_CHECK(speakers_in_closed_windows() == 0);
    MIRA_CHECK(task_memory_after_reopen() == 0);
    MIRA_CHECK(tools_and_history() == 0);
    MIRA_CHECK(ordered_handoff(false, true) == 0);
    MIRA_CHECK(ordered_handoff(true, true) == 0);
    MIRA_CHECK(ordered_handoff(false, false) == 0);
    MIRA_CHECK(drain_and_resume() == 0);
    return 0;
}

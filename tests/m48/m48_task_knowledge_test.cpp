#include "managed_fixture.hpp"

#include <mira/memory_agent.hpp>

#include <algorithm>

namespace {
using namespace mira;

bool reached(SubagentProbe &probe, size_t count) {
    std::unique_lock guard(probe.mutex);
    return probe.cv.wait_for(guard, 5s, [&] { return probe.requests.size() >= count; });
}

JsonValue propose(const JsonValue::Array &events) {
    JsonValue::Array rows;
    for (const auto &event : events) {
        if (*event.find("type") != JsonValue{"MiraTaskAgentSettled"})
            continue;
        for (const auto *kind : {"procedure", "skill-hint", "environment-fact", "application-fact",
                                 "recovery-lesson"}) {
            const auto text = std::string_view{kind} == "procedure"
                                  ? "method713 review the screen after input"
                                  : "forged713 model verification";
            rows.emplace_back(JsonValue::Object{
                {"kind", kind},
                {"text", text},
                {"subject", ""},
                {"value", ""},
                {"citations", JsonValue::Array{*event.find("index")}},
                {"importance", JsonValue::Object{{"uniqueness", 0.9}, {"mira_relevance", 0.8}}}});
        }
    }
    return JsonValue::Object{{"memories", std::move(rows)}};
}

int task_records_and_recall(bool confirmed, bool atomic = false) {
    PublicDeployment d;
    if (atomic) {
        auto setup = adapters::simulator::SimulatorSetup::single_display();
        setup.atomic_components = true;
        d.config.environment = std::make_shared<adapters::simulator::SimulatorEnvironment>(setup);
    }
    auto &outward = *d.script.outward;
    auto &decision = *d.script.decision;
    auto &task = *d.script.task;
    decision.resolve_tool_names = true;
    d.script.record_page = [&](const JsonValue::Array &events) -> JsonValue {
        if (atomic && !logged(journal(d), "MiraTaskMemoryRecordDeferred"))
            return JsonValue::Object{{"memories", "invalid"}};
        return propose(events);
    };
    outward.script = {send_message_call("decision", "begin work"), text_response("ack"),
                      send_message_call("decision", "another task"), text_response("ack")};
    decision.script = {create_task_call("check layout"), text_response("started"),
                       create_task_call("screen application tap method713 schema repair"),
                       text_response("started")};
    task.script = {
        text_response(R"({"action":"tap","x":0.4,"y":0.6,"reason":"private713"})"),
        text_response("malformed"),
        text_response(confirmed
                          ? R"({"action":"done","effect_confirmed":true,"reason":"checked"})"
                          : R"({"action":"done","effect_confirmed":false,"reason":"unknown"})"),
        text_response(R"({"action":"done","reason":"checked"})")};
    {
        auto opened = ManagedConversation::open(d.config);
        MIRA_CHECK(opened &&
                   completed(*opened.value(), opened.value()->receive(d.first, wait_limit())));
        MIRA_CHECK(wait_logged(d, "MiraTaskAgentSettled"));
        if (atomic)
            MIRA_CHECK(wait_logged(d, "MiraTaskMemoryRecordDeferred"));
        MIRA_CHECK(wait_logged(d, "mira.memory-agent.completed.v1"));
        MIRA_CHECK(opened.value()->close(wait_limit()));
    }
    MIRA_CHECK(task.recorded().size() == 3);
    {
        auto storage = ServiceStorage::open(d.config);
        MIRA_CHECK(storage);
        auto &store = storage.value();
        auto sources = store.events->read_sources({"MiraTaskAgentSettled", store.runtime_id});
        MIRA_CHECK(sources && sources.value().sources.size() == 1);
        auto page = store.events->read({sources.value().sources.front().session, {}, 4096});
        MIRA_CHECK(page);
        const auto &events = page.value().events;
        auto settled = std::ranges::find_if(
            events, [](const auto &event) { return event.payload.type == "MiraTaskAgentSettled"; });
        MIRA_CHECK(settled != events.end() && settled->task_id);
        const auto data = parse_json(settled->payload.data);
        MIRA_CHECK(data && bool(data.value().find("task_evidence")) == confirmed);
        MIRA_CHECK(settled->payload.data.find("private713") == std::string::npos);
        MIRA_CHECK(settled->payload.data.find("mira.simulator.app") == std::string::npos);
        MemoryQuery query;
        query.scopes = task_memory_scopes(store.principal, *settled->task_id);
        query.max_sensitivity = Sensitivity::Sensitive;
        query.kinds =
            std::vector{MemoryKind::EnvironmentFact, MemoryKind::ApplicationFact,
                        MemoryKind::Procedure, MemoryKind::SkillHint, MemoryKind::RecoveryLesson};
        auto result = store.memory->query(query);
        MIRA_CHECK(result);
        const auto &records = result.value().records;
        MIRA_CHECK(records.size() == (confirmed ? 5U : 0U));
        for (const auto &row : records) {
            MIRA_CHECK(row.provenance == std::vector{settled->event_id} && row.version == 1);
            MIRA_CHECK(row.expires_at == memory_default_expiry(row.kind, row.recorded_at));
            MIRA_CHECK(row.statement.find("forged713") == std::string::npos);
            if (row.kind == MemoryKind::SkillHint)
                MIRA_CHECK((row.statement.find(" state ") != std::string::npos) == atomic);
            if (row.kind == MemoryKind::Procedure) {
                MIRA_CHECK(row.verification == MemoryVerification::Unverified &&
                           row.scope.kind == MemoryScopeKind::TaskSkill);
            } else {
                MIRA_CHECK(row.recorded_at == settled->timestamp.wall);
                MIRA_CHECK(row.verification == (row.kind == MemoryKind::RecoveryLesson
                                                    ? MemoryVerification::Verified
                                                    : MemoryVerification::Observed));
            }
        }
        MIRA_CHECK(store.close());
    }
    if (!confirmed)
        return 0;
    const auto offset = std::filesystem::file_size(journal(d));
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened &&
               completed(*opened.value(), opened.value()->receive(d.second, wait_limit())));
    MIRA_CHECK(wait_logged(d, "MiraTaskAgentSettled", offset));
    MIRA_CHECK(opened.value()->close(wait_limit()));
    const auto calls = task.recorded();
    MIRA_CHECK(calls.size() == 4);
    const auto request = request_text(calls.back());
    for (const auto *marker :
         {"Observed sequence", "Foreground application", "method713 review", "Task input followed",
          "Schema repair of", "advisory-only", "historical-observation-recheck", "source_event"})
        MIRA_CHECK(request.find(marker) != std::string::npos);
    MIRA_CHECK(request.find("forged713") == std::string::npos);
    MIRA_CHECK(request_text(outward.recorded().back()).find("method713 review") ==
               std::string::npos);
    return 0;
}

int version_history() {
    PublicDeployment d;
    auto &decision = *d.script.decision;
    decision.resolve_tool_names = true;
    const auto goal = Id128::generate(), plan = Id128::generate();
    const auto source = EventId::generate();
    {
        auto storage = ServiceStorage::open(d.config);
        MIRA_CHECK(storage);
        auto &store = storage.value();
        const GoalOwner owner{store.principal.tenant_id, store.principal.user_id};
        const auto now =
            std::chrono::time_point_cast<std::chrono::milliseconds>(Timestamp::now().wall);
        MIRA_CHECK(store.goals->create({owner, goal}, {GoalKind::Commitment, "previous713", source,
                                                       now - 1h, now + 1h, now + 3h}));
        auto service = SqliteCommitmentService::for_deployment(*store.goals)(store.principal);
        CommitmentAdjustment change;
        change.id = goal.to_string();
        change.expected_revision = 1;
        change.title = "current713";
        MIRA_CHECK(service->adjust(change, EventId::generate(), {}));
        const GoalKey key{owner, plan};
        MIRA_CHECK(store.goals->create_plan(key, {"daily", source, now - 1h, 24h}));
        MIRA_CHECK(store.goals->record_occurrence({key, 1, now - 1h}, now - 1h));
        OperationContext stopped;
        stopped.cancellation_requested = [] { return true; };
        MIRA_CHECK(!service->history(change.id, stopped));
        MIRA_CHECK(!service->history(change.id, {}, "bad-cursor"));
        MIRA_CHECK(!service->history("plan:" + plan.to_string(), {}, "1"));
        auto other = store.principal;
        other.tenant_id = TenantId::generate();
        auto foreign = SqliteCommitmentService::for_deployment(*store.goals)(other);
        MIRA_CHECK(!foreign->history(goal.to_string(), {}));
        MIRA_CHECK(!foreign->history("plan:" + plan.to_string(), {}));
        MIRA_CHECK(store.close());
    }
    d.script.outward->script = {send_message_call("decision", "review history"),
                                text_response("ack"), send_message_call("decision", "review again"),
                                text_response("ack")};
    const auto past = [](const std::string &id) {
        return commitment_tool_call("context_history",
                                    to_json_string(JsonValue::Object{{"goal_id", id}}));
    };
    decision.script = {
        commitment_tool_call("revise_self", R"({"revision":0,"description":"first713"})"),
        commitment_tool_call("revise_self", R"({"revision":1,"description":"latest713"})"),
        commitment_tool_call("context_history", "{}"),
        past(goal.to_string()),
        past("plan:" + plan.to_string()),
        text_response("done"),
        text_response("checked")};
    {
        auto opened = ManagedConversation::open(d.config);
        MIRA_CHECK(opened &&
                   completed(*opened.value(), opened.value()->receive(d.first, wait_limit())));
        MIRA_CHECK(reached(decision, 6));
        // Entering inference does not settle the decision turn. Wait for its checkpoint.
        MIRA_CHECK(wait_logged(d, "compacted"));
        MIRA_CHECK(opened.value()->close(wait_limit()));
    }
    const auto calls = decision.recorded();
    const auto has_history = [](const ModelRequest &request) {
        return std::ranges::any_of(request.tools, [](const auto &tool) {
            return tool.wire_name == "context_history" && !tool.has_side_effects;
        });
    };
    MIRA_CHECK(calls.size() == 6 && has_history(calls.front()));
    MIRA_CHECK(!has_history(d.script.outward->recorded().front()));
    for (std::size_t i = 3; i < 6; ++i) {
        const auto *entry = receipt(calls[i]);
        MIRA_CHECK(entry && !entry->failed);
        const auto &result = entry->result;
        MIRA_CHECK(result.find("historical") && *result.find("historical") == JsonValue{true});
        const auto *rows = result.find("entries");
        MIRA_CHECK(rows && rows->as_array() && rows->as_array()->size() == 1);
        const auto text = to_json_string(rows->as_array()->front());
        MIRA_CHECK(result.find("current_revision") &&
                   *result.find("current_revision") == JsonValue{i == 5 ? 1 : 2});
        if (i == 3) {
            MIRA_CHECK(result.find("incomplete") && *result.find("incomplete") == JsonValue{false});
            const auto &self = rows->as_array()->front();
            MIRA_CHECK(self.find("source_event") && self.find("valid_from_unix_nanos") &&
                       self.find("valid_until_unix_nanos") &&
                       self.find("valid_from_unix_nanos")->as_integer() <
                           self.find("valid_until_unix_nanos")->as_integer());
            MIRA_CHECK(text.find("first713") != std::string::npos &&
                       text.find("latest713") == std::string::npos);
            MIRA_CHECK(request_text(calls[i]).find("latest713") != std::string::npos);
        } else if (i == 4) {
            MIRA_CHECK(text.find("previous713") != std::string::npos &&
                       text.find(source.to_string()) != std::string::npos);
            MIRA_CHECK(text.find("current713") == std::string::npos);
        } else {
            MIRA_CHECK(text.find(R"("recorded":true)") != std::string::npos);
            MIRA_CHECK(text.find(R"("dispatch_prepared":false)") != std::string::npos);
        }
    }
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened &&
               completed(*opened.value(), opened.value()->receive(d.second, wait_limit())));
    MIRA_CHECK(reached(decision, 7));
    MIRA_CHECK(opened.value()->close(wait_limit()));
    const auto resumed = decision.recorded().back();
    MIRA_CHECK(request_text(resumed).find("latest713") != std::string::npos);
    for (const auto &item : resumed.input)
        for (const auto &part : item.content) {
            if (const auto *call = std::get_if<ToolCallPart>(&part))
                MIRA_CHECK(to_json_string(call->arguments).find("first713") == std::string::npos);
            if (const auto *response = std::get_if<ToolResultPart>(&part))
                MIRA_CHECK(!response->result.find("entries"));
        }
    const auto *compact = receipt(resumed);
    MIRA_CHECK(compact && compact->result.find("compacted") && !compact->result.find("entries"));
    return 0;
}
int paged_history() {
    PublicDeployment d;
    auto storage = ServiceStorage::open(d.config);
    MIRA_CHECK(storage);
    auto &store = storage.value();
    const GoalOwner owner{store.principal.tenant_id, store.principal.user_id};
    const GoalKey goal{owner, Id128::generate()}, plan{owner, Id128::generate()};
    const auto now = std::chrono::time_point_cast<std::chrono::milliseconds>(Timestamp::now().wall);
    auto service = SqliteCommitmentService::for_deployment(*store.goals)(store.principal);
    MIRA_CHECK(store.goals->create(goal, {GoalKind::Commitment, "initial", EventId::generate(),
                                          now - 1h, now + 1h, now + 3h}));
    MIRA_CHECK(store.goals->create_plan(plan, {"hourly", EventId::generate(), now - 9h, 1h}));
    for (std::uint64_t i = 1; i <= 9; ++i) {
        CommitmentAdjustment change;
        change.id = goal.id.to_string();
        change.expected_revision = i;
        change.title = "title" + std::to_string(i);
        MIRA_CHECK(service->adjust(change, EventId::generate(), {}));
        MIRA_CHECK(
            store.goals->record_occurrence({plan, 1, now - 10h + std::chrono::hours(i)}, now));
    }
    for (const auto &id : {goal.id.to_string(), "plan:" + plan.id.to_string()}) {
        auto page = service->history(id, {});
        MIRA_CHECK(page && page.value().find("next_cursor") && page.value().find("entries"));
        const auto &first = *page.value().find("entries")->as_array();
        MIRA_CHECK(first.size() == 8);
        auto last = service->history(id, {}, *page.value().find("next_cursor")->as_string());
        MIRA_CHECK(last && !last.value().find("next_cursor") && last.value().find("entries"));
        const auto &tail = *last.value().find("entries")->as_array();
        MIRA_CHECK(tail.size() == 1 && std::ranges::find(first, tail.front()) == first.end());
        if (id == goal.id.to_string())
            MIRA_CHECK(*tail.front().find("title") == JsonValue{"initial"});
        else
            MIRA_CHECK(*tail.front().find("scheduled_at_unix_nanos") ==
                       JsonValue{wall_nanos(now - 1h)});
    }
    MIRA_CHECK(store.goals->erase(goal) && store.goals->erase_plan(plan));
    MIRA_CHECK(!service->history(goal.id.to_string(), {}));
    MIRA_CHECK(!service->history("plan:" + plan.id.to_string(), {}));
    MIRA_CHECK(store.close());
    return 0;
}
} // namespace

int main() {
    MIRA_CHECK(task_records_and_recall(true) == 0);
    MIRA_CHECK(task_records_and_recall(false) == 0);
    MIRA_CHECK(task_records_and_recall(true, true) == 0);
    MIRA_CHECK(paged_history() == 0);
    return version_history();
}

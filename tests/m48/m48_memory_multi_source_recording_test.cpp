#include "support/m36_support.hpp"
#include "support/test.hpp"

#include <algorithm>
#include <set>
#include <string>
#include <vector>

using namespace mira;
using namespace mira::testing;

namespace {

bool append_event(const MemoryAgentFixture &fixture, SessionId session, std::optional<TaskId> task,
                  std::string value) {
    AppendRequest request;
    request.event_id = EventId::generate();
    request.runtime_id = fixture.runtime;
    request.session_id = session;
    request.task_id = task;
    request.payload = {"UnprojectedMemoryEvidence", std::move(value), EventClass::State};
    return fixture.events->append(request).has_value();
}

MemoryWorkSourceRange source(const MemoryAgentFixture &fixture, SessionId session,
                             std::optional<TaskId> task, SessionSequence from,
                             SessionSequence through) {
    MemoryWorkSourceRange result;
    result.runtime_id = fixture.runtime;
    result.session_id = session;
    result.task_id = task;
    result.from_sequence = from;
    result.through_sequence = through;
    result.source_revision = 1;
    return result;
}

int reads_and_merges_explicit_source_ranges() {
    MemoryAgentFixture fixture;
    std::vector<EventEnvelope> received;
    fixture.start([&](const MemoryAgentInput &input,
                      const OperationContext &) -> Result<MemoryAgentProposal> {
        if (input.mode == MemoryAgentMode::Record)
            received = input.events;
        return MemoryAgentProposal{};
    });

    const auto first_session = SessionId::generate();
    const auto first_task = TaskId::generate();
    const auto unrelated_task = TaskId::generate();
    MIRA_CHECK(append_event(fixture, first_session, first_task, "first-before-range"));
    MIRA_CHECK(append_event(fixture, first_session, first_task, "first-in-range"));
    MIRA_CHECK(append_event(fixture, first_session, unrelated_task, "first-other-task"));

    const auto second_session = SessionId::generate();
    const auto second_task = TaskId::generate();
    MIRA_CHECK(append_event(fixture, second_session, second_task, "second-task"));
    MIRA_CHECK(append_event(fixture, second_session, std::nullopt, "second-session-event"));

    auto binding = fixture.binding("multi-source memory recording");
    binding.source_ranges = {
        source(fixture, first_session, first_task, 2, 3),
        source(fixture, second_session, std::nullopt, 1, 2),
    };
    std::ranges::sort(binding.source_ranges, memory_work_source_identity_less);
    MIRA_CHECK(fixture.service->bind(binding));

    MemoryAgentRequest request;
    request.work_id = binding.work_id;
    request.mode = MemoryAgentMode::Record;
    request.write_scope = binding.scopes.front();
    auto unsupported_prefix = request;
    unsupported_prefix.record_through = 3;
    const auto rejected = fixture.service->submit(unsupported_prefix, memory_context(binding.work));
    MIRA_CHECK(!rejected && rejected.error().code == ErrorCode::UnsupportedCapability);
    const auto submitted = fixture.service->submit(request, memory_context(binding.work));
    MIRA_CHECK(submitted);
    const auto result = submitted.value().result.get();
    MIRA_CHECK(result);
    MIRA_CHECK(received.size() == 3);

    std::set<std::string> values;
    for (const auto &event : received)
        values.insert(event.payload.data);
    const std::set<std::string> expected{"first-in-range", "second-task",
                                         "second-session-event"};
    MIRA_CHECK(values == expected);
    return 0;
}

int failed_closed_record_remains_for_internal_retry() {
    MemoryAgentFixture fixture;
    std::size_t attempts = 0;
    fixture.start([&](const MemoryAgentInput &input,
                      const OperationContext &) -> Result<MemoryAgentProposal> {
        if (input.mode != MemoryAgentMode::Record)
            return MemoryAgentProposal{};
        ++attempts;
        if (attempts == 1)
            return make_memory_error(MemoryDomainCode::IndexDegraded,
                                     "record processor temporarily unavailable");
        MemoryAgentProposal proposal;
        proposal.memories = {{MemoryKind::Episode, {"retryable task record", {0}}}};
        return proposal;
    });

    auto binding = fixture.binding("retry closed task record");
    MIRA_CHECK(fixture.service->bind(binding));
    MIRA_CHECK(append_event(fixture, binding.work.session_id, binding.work.task_id,
                            "completed task evidence"));
    MIRA_CHECK(fixture.service->retire(binding.work.task_id, 1));

    const auto first = fixture.service->record_closed_prefix(
        binding.work_id, binding.scopes.front(), 1, memory_context(binding.work), {});
    MIRA_CHECK(!first);
    MIRA_CHECK(attempts == 1);
    MIRA_CHECK(fixture.service->work_id_for(binding.work.task_id));

    const auto retried = fixture.service->retry_pending_records(memory_context(binding.work));
    MIRA_CHECK(retried && retried.value() == 1);
    MIRA_CHECK(attempts == 2);
    const auto released = fixture.service->work_id_for(binding.work.task_id);
    MIRA_CHECK(!released && released.error().code == ErrorCode::NotFound);

    MemoryQuery query;
    query.scopes = binding.scopes;
    query.text = "retryable task record";
    const auto records = fixture.memory->query(query);
    MIRA_CHECK(records && records.value().records.size() == 1);
    return 0;
}

int recorded_role_prefix_still_drains_unread_handoffs() {
    MemoryAgentFixture fixture;
    std::vector<std::string> received;
    fixture.start([&](const MemoryAgentInput &input,
                      const OperationContext &) -> Result<MemoryAgentProposal> {
        for (const auto &event : input.events)
            received.push_back(event.payload.data);
        return MemoryAgentProposal{};
    });
    auto binding = fixture.binding();
    MIRA_CHECK(fixture.service->bind(binding));
    const auto &role = binding.work;
    MIRA_CHECK(append_event(fixture, role.session_id, role.task_id, "first"));
    MIRA_CHECK(append_event(fixture, role.session_id, role.task_id, "second"));
    const auto record = [&](SessionSequence through, std::span<const MemoryWorkSourceRange> tasks) {
        return fixture.service->record_closed_prefix(binding.work_id, binding.scopes.front(),
                                                      through, memory_context(role), tasks);
    };
    const auto initial = record(2, {});
    MIRA_CHECK(initial && initial.value());
    const auto older = record(1, {});
    MIRA_CHECK(older && !older.value());

    const auto task = TaskId::generate();
    const auto session = SessionId::generate();
    MIRA_CHECK(append_event(fixture, session, task, "handoff"));
    const std::vector tasks{source(fixture, session, task, 1, 1)};
    const auto caught_up = record(2, tasks);
    MIRA_CHECK(caught_up && caught_up.value());
    const auto repeated = record(2, tasks);
    MIRA_CHECK(repeated && !repeated.value());
    MIRA_CHECK((received == std::vector<std::string>{"first", "second", "handoff"}));
    return 0;
}

int resume_only_items_with_all_sources(bool reopen) {
    MemoryAgentFixture fixture;
    auto binding = fixture.binding();
    const auto &role = binding.work;
    const auto session = SessionId::generate();
    const auto task = TaskId::generate();
    const std::vector tasks{source(fixture, session, task, 1, 1)};
    MIRA_CHECK(append_event(fixture, role.session_id, role.task_id, "role"));
    MIRA_CHECK(append_event(fixture, session, task, "handoff"));
    int calls = 0;
    const auto select = [&](const MemoryAgentInput &input,
                            const OperationContext &) -> Result<MemoryAgentProposal> {
        ++calls;
        MemoryAgentProposal proposal;
        if (input.events.size() == 2) {
            const std::size_t role_index =
                input.events.front().session_id == role.session_id ? 0 : 1;
            proposal.memories = {
                {MemoryKind::Episode, {"indigoone", {1 - role_index}}},
                {MemoryKind::Episode, {"indigopair", {role_index, 1 - role_index}}},
                {MemoryKind::Episode, {"indigothree", {role_index}}},
                {MemoryKind::Episode, {"password=forbidden", {role_index}}}};
        }
        return proposal;
    };
    const auto record = [&] {
        return fixture.service->record_closed_prefix(binding.work_id, binding.scopes.front(), 1,
                                                     memory_context(role), tasks);
    };
    MemoryQuery query;
    query.scopes = binding.scopes;
    query.exact_terms = {"indigo"};
    MemoryAgentConfig config;
    config.durable_record_pages = true;
    config.consolidation.max_candidates_per_run = 1;
    fixture.start(select, config);
    MIRA_CHECK(fixture.service->bind(binding));
    const auto partial = record();
    MIRA_CHECK(!partial && partial.error().code == ErrorCode::Unavailable && calls == 1);
    MIRA_CHECK(fixture.service->close());
    auto rows = fixture.memory->query(query);
    MIRA_CHECK(rows && rows.value().records.size() == 1 &&
               rows.value().records.front().statement == "indigoone");
    const auto first = rows.value().records.front();

    // Reopen the same memory and artifacts with the control and role logs available,
    // but without the handoff source. A missing citation blocks only the pair.
    auto original = fixture.events;
    const auto controls =
        original->read_sources({"mira.memory-agent.selected.v1", fixture.runtime});
    MIRA_CHECK(controls && controls.value().sources.size() == 1);
    const auto control = controls.value().sources.front().session;
    auto entries = original->read({control, 0});
    MIRA_CHECK(entries);
    const auto selected = std::ranges::find_if(entries.value().events, [](const auto &e) {
        return e.payload.type == "mira.memory-agent.selected.v1";
    });
    MIRA_CHECK(selected != entries.value().events.end());
    const auto ref = sensitive_json_artifact(parse_json(selected->payload.data).value());
    MIRA_CHECK(ref);
    FileArtifactStore artifacts(fixture.root / "artifacts");
    {
        auto artifact = artifacts.open(*ref);
        MIRA_CHECK(artifact);
        const auto &bytes = artifact.value().bytes();
        const std::string_view body(reinterpret_cast<const char *>(bytes.data()), bytes.size());
        MIRA_CHECK(body.find("indigopair") != std::string_view::npos);
        MIRA_CHECK(body.find("password=") == std::string_view::npos);
    }
    fixture.events = std::make_shared<FileEventStore>(fixture.root / "partial");
    const auto restore = [&](SessionId id) {
        auto page = original->read({id, 0});
        if (!page || page.value().has_more || page.value().events.empty())
            return false;
        for (const auto &e : page.value().events)
            if (!fixture.events->append({e.event_id, e.runtime_id, e.session_id, e.task_id,
                                         e.payload, e.cause_control_sequence}))
                return false;
        return true;
    };
    MIRA_CHECK(restore(role.session_id));
    if (reopen) {
        // Simulate a checkpoint that survived for only one of the two sources.
        // Its position does not prove that the remaining items were written.
        fixture.start({}, config);
        MIRA_CHECK(fixture.service->bind(binding));
        auto advanced = fixture.service->record_closed_prefix(
            binding.work_id, binding.scopes.front(), 1, memory_context(role), {});
        MIRA_CHECK(advanced && advanced.value() && fixture.service->close());
    }
    MIRA_CHECK(restore(control));
    fixture.start(select, config);
    rows = fixture.memory->query(query);
    MIRA_CHECK(rows && rows.value().records.size() == 2);
    for (const auto &row : rows.value().records)
        MIRA_CHECK(row.version == 1 && (row.id == first.id || row.statement == "indigothree"));
    MIRA_CHECK(fixture.service->bind(binding));
    const auto pending = record();
    MIRA_CHECK(!pending && pending.error().code == ErrorCode::Unavailable && calls == 1);
    if (reopen)
        MIRA_CHECK(fixture.service->close());
    MIRA_CHECK(restore(session));
    if (reopen) {
        fixture.start(select, config);
        MIRA_CHECK(fixture.service->bind(binding));
    } else {
        MIRA_CHECK(record());
    }
    MIRA_CHECK(!artifacts.open(*ref));
    rows = fixture.memory->query(query);
    MIRA_CHECK(rows && rows.value().records.size() == 3);
    const auto role_events = original->read({role.session_id, 0});
    MIRA_CHECK(role_events && !role_events.value().events.empty() && first.provenance.size() == 1);
    const std::vector expected{role_events.value().events.front().event_id,
                               first.provenance.front()};
    const auto pair =
        std::ranges::find(rows.value().records, "indigopair", &MemoryRecord::statement);
    MIRA_CHECK(pair != rows.value().records.end() && pair->provenance == expected);
    const auto repeated = record();
    MIRA_CHECK(repeated && !repeated.value() && calls == 1);
    return 0;
}
} // namespace

int main() {
    if (resume_only_items_with_all_sources(true) || resume_only_items_with_all_sources(false) ||
        reads_and_merges_explicit_source_ranges() || failed_closed_record_remains_for_internal_retry())
        return 1;
    return recorded_role_prefix_still_drains_unread_handoffs();
}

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

} // namespace

int main() {
    if (reads_and_merges_explicit_source_ranges())
        return 1;
    return recorded_role_prefix_still_drains_unread_handoffs();
}

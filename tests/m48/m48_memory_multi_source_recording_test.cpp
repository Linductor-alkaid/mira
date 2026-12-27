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

} // namespace

int main() { return reads_and_merges_explicit_source_ranges(); }

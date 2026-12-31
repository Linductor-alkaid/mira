#include "memory_agent_task.hpp"

#include "context_support.hpp"

#include <algorithm>

namespace mira::memory_agent_detail {
namespace {
std::string field(const JsonValue &value, const char *name) {
    const auto *v = value.find(name);
    return v && v->is_string() ? *v->as_string() : std::string{};
}

std::int64_t number(const JsonValue &value, const char *name) {
    const auto *v = value.find(name);
    return v ? v->as_integer().value_or(-1) : -1;
}

bool identifier(const JsonValue &value, const char *name) {
    const auto id = Id128::parse(field(value, name));
    return id && !id->is_nil();
}

bool screen(const JsonValue &value) {
    return identifier(value, "observation_id") && identifier(value, "display_id") &&
           identifier(value, "frame_id") && number(value, "environment_epoch") >= 0 &&
           number(value, "width") > 0 && number(value, "height") > 0 &&
           digest_from_hex(field(value, "provider")).has_value();
}

bool application(const JsonValue &value) {
    return digest_from_hex(field(value, "application")) && digest_from_hex(field(value, "state"));
}

std::string describe(const JsonValue &value) {
    auto text = "screen " + std::to_string(number(value, "width")) + "x" +
                std::to_string(number(value, "height"));
    const auto *aligned = value.find("aligned");
    if (aligned && aligned->as_boolean().value_or(false) && application(value))
        text += " state " + field(value, "state");
    return text;
}

bool comparable(const JsonValue &before, const JsonValue &after) {
    const auto action = field(after, "action");
    return screen(before) && identifier(after, "action_id") &&
           (action == "tap" || action == "long_press" || action == "swipe" || action == "back" ||
            action == "home" || action == "type") &&
           number(before, "environment_epoch") == number(after, "environment_epoch") &&
           field(before, "provider") == field(after, "provider") &&
           field(before, "display_id") == field(after, "display_id") &&
           field(before, "frame_id") != field(after, "frame_id") &&
           field(before, "observation_id") != field(after, "observation_id");
}
} // namespace

void bind_task_knowledge(const MemoryWorkBinding &binding, RuntimeId runtime,
                         const MemoryScope &scope, std::span<const EventEnvelope> events,
                         std::vector<MemoryCandidate> &items) {
    const auto &work = binding.work;
    if (work.role != AgentRole::Task || scope.kind != MemoryScopeKind::Task)
        return;
    const auto destinations = task_memory_scopes(binding.principal, work.task_id);
    if (scope != destinations.front() ||
        !std::ranges::all_of(destinations, [&](const auto &target) {
            return std::ranges::find(binding.scopes, target) != binding.scopes.end();
        }))
        return;
    const auto target = [&](MemoryScopeKind kind) {
        return *std::ranges::find(destinations, kind, &MemoryScope::kind);
    };
    for (const auto &event : events) {
        if (event.payload.type != "MiraTaskAgentSettled" ||
            event.payload.classification != EventClass::State || event.runtime_id != runtime ||
            event.session_id != work.session_id || event.task_id != work.task_id ||
            event.event_id.is_nil() ||
            event.timestamp_origin == EventTimestampOrigin::UnavailableLegacy)
            continue;
        const auto parsed = parse_json(event.payload.data);
        if (!parsed)
            continue;
        const auto &data = parsed.value();
        const auto *state = data.find("task_evidence");
        const auto epoch = number(data, "task_epoch");
        if (number(data, "schema_version") != 1 || field(data, "outcome") != "Completed" ||
            data.find("settlement_error") || field(data, "task_id") != work.task_id.to_string() ||
            epoch < 0 || static_cast<std::uint64_t>(epoch) != work.task_epoch || !state ||
            !screen(*state))
            continue;

        const auto add = [&](MemoryKind kind, MemoryScopeKind partition, std::string statement,
                             MemoryVerification verification = MemoryVerification::Observed) {
            MemoryCandidate candidate;
            auto &record = candidate.proposed;
            const auto seed = "mira.task.observation.v1|" + event.event_id.to_string() + "|" +
                              memory_kind_name(kind);
            record.id = MemoryId{context_asset_id_from_seed(seed).value};
            record.kind = kind;
            record.scope = target(partition);
            record.statement = std::move(statement);
            record.provenance = candidate.evidence = {event.event_id};
            record.validity.valid_from = record.recorded_at =
                std::chrono::time_point_cast<std::chrono::system_clock::duration>(
                    event.timestamp.wall);
            record.verification = verification;
            record.confidence = 1.0F;
            candidate.selection_id = MutationId{record.id.value};
            items.push_back(std::move(candidate));
        };
        // A suggested method remains unverified. Do not export a different task's citations.
        for (auto &item : items) {
            if (item.model_assisted && item.proposed.kind == MemoryKind::Procedure &&
                std::ranges::find(item.evidence, event.event_id) != item.evidence.end() &&
                std::ranges::all_of(item.evidence, [&](EventId id) {
                    return std::ranges::any_of(events, [&](const auto &source) {
                        return source.event_id == id && source.runtime_id == runtime &&
                               source.session_id == work.session_id &&
                               source.task_id == work.task_id;
                    });
                }))
                item.proposed.scope = target(MemoryScopeKind::TaskSkill);
        }
        auto environment = "Observed " + describe(*state) + " display " +
                           field(*state, "display_id") + " epoch " +
                           std::to_string(number(*state, "environment_epoch"));
        if (const auto *before = state->find("before"); before && comparable(*before, *state)) {
            const auto edge =
                describe(*before) + " -> " + field(*state, "action") + " -> " + describe(*state);
            environment += ". Observed sequence " + edge;
            add(MemoryKind::SkillHint, MemoryScopeKind::TaskSkill,
                "Task input followed by a fresh check: " + edge);
        }
        add(MemoryKind::EnvironmentFact, MemoryScopeKind::Environment, std::move(environment));
        if (application(*state))
            add(MemoryKind::ApplicationFact, MemoryScopeKind::Application,
                "Foreground application " + field(*state, "application") + " state " +
                    field(*state, "state"));
        if (const auto *repair = state->find("schema_repaired");
            repair && repair->as_boolean().value_or(false) && number(data, "repairs") > 0)
            add(MemoryKind::RecoveryLesson, MemoryScopeKind::Agent,
                "Schema repair of a malformed task decision produced a valid structured decision.",
                MemoryVerification::Verified);
    }
}
} // namespace mira::memory_agent_detail

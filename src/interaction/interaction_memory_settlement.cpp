#include "interaction_coordinator_support.hpp"

#include <algorithm>
#include <charconv>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace mira {
namespace {
using interaction_support::artifact_from_json;
using interaction_support::artifact_json;
using interaction_support::recovery_error;
constexpr std::size_t kSettlementEvidenceBytes = 2048;

EventId settlement_event_id(RuntimeId runtime, TaskId task, SessionId session) {
    const auto digest =
        digest_string(std::string(kRecordSettlementSourceEvent) + ':' + runtime.to_string() + ':' +
                      task.to_string() + ':' + session.to_string());
    Id128::Bytes bytes{};
    std::copy_n(digest.bytes.begin(), bytes.size(), bytes.begin());
    return EventId{Id128{bytes}};
}

std::optional<std::uint64_t> sequence_field(const JsonValue &json, const char *name) {
    const auto *field = json.find(name);
    const auto *text = field ? field->as_string() : nullptr;
    if (!text)
        return {};
    std::uint64_t number = 0;
    const auto *end = text->data() + text->size();
    const auto parsed = std::from_chars(text->data(), end, number);
    if (parsed.ec != std::errc{} || parsed.ptr != end)
        return {};
    return number;
}

struct SettlementSource final {
    ControlIngressId ingress;
    TenantId tenant;
    UserId user;
    LedgerTransition transition;
};

Result<SettlementSource> parse_source(const EventEnvelope &event, TaskId task, SessionId session) {
    const auto invalid = [] {
        return recovery_error(ErrorCode::DataLoss, "invalid durable memory settlement source");
    };
    if (event.runtime_id.is_nil() || event.session_id != session || event.task_id != task ||
        event.payload.type != kRecordSettlementSourceEvent ||
        event.payload.classification != EventClass::Critical || event.session_sequence == 0 ||
        event.payload.data.size() > kSettlementEvidenceBytes || !event.task_sequence ||
        *event.task_sequence == 0 ||
        event.event_id != settlement_event_id(event.runtime_id, task, session))
        return invalid();
    const auto payload = parse_json(event.payload.data);
    if (!payload || !payload.value().is_object())
        return invalid();
    const auto &json = payload.value();
    const auto text = [&](const char *name) -> std::string_view {
        const auto *field = json.find(name);
        const auto *value = field ? field->as_string() : nullptr;
        return value ? std::string_view(*value) : std::string_view{};
    };
    const auto ingress = ControlIngressId::parse(text("ingress"));
    const auto tenant = TenantId::parse(text("tenant"));
    const auto user = UserId::parse(text("user"));
    const auto state = task_state_from_name(text("to"));
    const auto identity = sequence_field(json, "identity_version");
    const auto epoch = sequence_field(json, "task_epoch");
    const auto *context = json.find("context_ref");
    if (!ingress || ingress->is_nil() || !tenant || tenant->is_nil() || !user || user->is_nil() ||
        (state != TaskState::Completed && state != TaskState::Failed) || !identity || !epoch ||
        !context)
        return invalid();
    const auto ref = artifact_from_json(*context);
    if (!ref)
        return ref.error();
    LedgerTransition transition;
    transition.stage = InputStage::TaskSettled;
    transition.task_id = task;
    transition.note = std::string("terminal: ") + std::string(task_state_name(*state));
    transition.context_ref = ref.value();
    transition.settled_memory = SettledMemorySource{*identity, *epoch, event.session_sequence};
    return SettlementSource{*ingress, *tenant, *user, std::move(transition)};
}
} // namespace

Result<SessionSequence>
InteractionCoordinator::Impl::append_memory_settlement(const LedgerEntry &entry, TaskState terminal,
                                                       const LedgerTransition &transition) {
    const auto &source = *transition.settled_memory;
    const AppendRequest request{settlement_event_id(runtime_id, *entry.task_id, *entry.session_id),
                                runtime_id,
                                *entry.session_id,
                                entry.task_id,
                                {std::string(kRecordSettlementSourceEvent),
                                 to_json_string(JsonValue::Object{
                                     {"to", std::string(task_state_name(terminal))},
                                     {"ingress", entry.ingress_id.to_string()},
                                     {"tenant", entry.tenant_id.to_string()},
                                     {"user", entry.user_id.to_string()},
                                     {"identity_version", std::to_string(source.identity_version)},
                                     {"task_epoch", std::to_string(source.task_epoch)},
                                     {"context_ref", artifact_json(*transition.context_ref)}}),
                                 EventClass::Critical},
                                0,
                                Durability::ProcessCrash};
    const auto saved = events->append(request);
    if (!saved)
        return saved.error();
    const auto &receipt = saved.value();
    if (receipt.achieved < Durability::ProcessCrash || receipt.event_id != request.event_id ||
        receipt.session_sequence == 0 || !receipt.task_sequence || *receipt.task_sequence == 0)
        return recovery_error(ErrorCode::DataLoss, "memory settlement source was not confirmed");
    return receipt.session_sequence;
}

Result<void> InteractionCoordinator::Impl::repair_memory_settlements() {
    if (!memory || !memory->can_recover_settled_record(*events))
        return {};
    const auto records = ledger->records();
    if (!records)
        return records.error();
    if (records.value().size() > config.max_ledger_entries)
        return recovery_error(ErrorCode::ResourceExhausted,
                              "memory settlement repair exceeds the ledger bound");

    const auto now = Timestamp::now().wall;
    std::vector<const LedgerEntry *> candidates;
    std::unordered_map<ControlIngressId, const LedgerEntry *, StrongIdHash<ControlIngressId>>
        inputs;
    std::unordered_set<TaskId, StrongIdHash<TaskId>> settled;
    for (const auto &entry : records.value()) {
        if (!entry.task_id || !entry.session_id || now > entry.window_expires_at)
            continue;
        if (entry.stage == InputStage::TaskSettled) {
            settled.insert(*entry.task_id);
        } else if (entry.stage != InputStage::Rejected) {
            if (!inputs.emplace(entry.ingress_id, &entry).second)
                return recovery_error(ErrorCode::DataLoss, "ambiguous memory settlement ingress");
            candidates.push_back(&entry);
        }
    }

    std::set<std::pair<TaskId, SessionId>> queried;
    for (const auto *entry : candidates) {
        const auto task = *entry->task_id;
        const auto session = *entry->session_id;
        if (settled.contains(task) || !queried.emplace(task, session).second)
            continue;
        EventSliceQuery query;
        query.session_id = session;
        query.task_id = task;
        query.event_type = kRecordSettlementSourceEvent;
        query.limit = 2;
        query.scan_limit = 4096;
        query.byte_limit = kSettlementEvidenceBytes;
        const auto page = events->read_slice(query);
        if (!page)
            return page.error();
        if (page.value().events.size() > 1)
            return recovery_error(ErrorCode::DataLoss, "ambiguous durable memory settlement");
        if (page.value().has_more)
            return recovery_error(ErrorCode::ResourceExhausted,
                                  "memory settlement evidence exceeds the scan bound");
        if (page.value().events.empty())
            continue;
        const auto decoded = parse_source(page.value().events.front(), task, session);
        if (!decoded)
            return decoded.error();
        const auto &source = decoded.value();
        const auto target = inputs.find(source.ingress);
        // The exact input can have expired while another input for this task remains retained.
        if (target == inputs.end() || Timestamp::now().wall > target->second->window_expires_at)
            continue;
        const auto &original = *target->second;
        if (original.task_id != task || original.session_id != session ||
            original.tenant_id != source.tenant || original.user_id != source.user)
            return recovery_error(ErrorCode::DataLoss, "memory settlement source owner changed");
        if (const auto confirmed = events->flush(Durability::ProcessCrash); !confirmed)
            return confirmed.error();
        if (const auto repaired = ledger->advance(original.input_id, source.transition); !repaired)
            return repaired.error();
        settled.insert(task);
    }
    return {};
}
} // namespace mira

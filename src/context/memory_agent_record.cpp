#include "memory_agent_support.hpp"

#include <algorithm>
#include <array>
#include <charconv>

namespace mira {

MemoryRecordingCounts MemoryAgentResult::recording_counts() const {
    auto counts = consolidation.recording_counts();
    counts.rejected += rejected_record_rows;
    return counts;
}

namespace {
constexpr std::string_view kRecordPage = "mira.memory-agent.record-page.v1";
constexpr std::string_view kRecordSnapshot = "mira.memory-agent.record-snapshot.v1";
constexpr std::size_t kRecordCheckpointPayloadMax = 1024;

Id128 digest_id(std::string_view text) {
    const auto digest = digest_string(text);
    Id128::Bytes bytes{};
    std::copy_n(digest.bytes.begin(), bytes.size(), bytes.begin());
    return Id128{bytes};
}

SessionId receipt_partition(const MemoryWorkBinding &binding, const MemoryScope &scope) {
    return SessionId{digest_id(
        "mira.memory-agent.record-partition.v1:" + binding.principal.tenant_id.to_string() + ':' +
        binding.principal.user_id.to_string() + ':' + binding.work.session_id.to_string() + ':' +
        binding.work.task_id.to_string() + ':' + memory_agent_support::scope_key(scope))};
}

EventId checkpoint_id(std::string_view type, SessionId partition, SessionSequence position) {
    return EventId{digest_id(std::string(type) + ':' + partition.to_string() + ':' +
                             std::to_string(position))};
}

std::optional<SessionSequence> read_sequence(const JsonValue &value, std::string_view name) {
    const auto *field = value.find(name);
    if (!field || !field->is_string())
        return {};
    const auto &text = *field->as_string();
    SessionSequence sequence = 0;
    const auto *end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, sequence);
    if (parsed.ec != std::errc{} || parsed.ptr != end)
        return {};
    return sequence;
}

Error invalid_receipt() {
    return memory_agent_support::error(ErrorCode::DataLoss, "memory record checkpoint is invalid");
}

Result<void> append_record_checkpoint(IEventStore &events, RuntimeId runtime, SessionId partition,
                                      std::string_view type, SessionSequence position,
                                      JsonValue::Object payload) {
    const AppendRequest request{
        checkpoint_id(type, partition, position),
        runtime,
        partition,
        {},
        {std::string(type), to_json_string(JsonValue{std::move(payload)}), EventClass::Critical},
        0,
        Durability::ProcessCrash};
    const auto saved = events.append(request);
    if (!saved)
        return saved.error();
    if (saved.value().event_id != request.event_id || saved.value().session_sequence == 0 ||
        saved.value().task_sequence || saved.value().achieved < Durability::ProcessCrash)
        return invalid_receipt();
    return {};
}
} // namespace

Result<void> MemoryAgentService::State::restore_record_cursor(Job &job) {
    EventSliceQuery query;
    query.session_id = receipt_partition(job.binding, *job.request.write_scope);
    query.limit = 1;
    query.scan_limit = 1;
    query.byte_limit = kRecordCheckpointPayloadMax + kRecordSnapshot.size();
    const auto first = events->read_slice(query);
    if (!first)
        return first.error();
    const auto head = first.value().snapshot_through;
    if (head == 0) {
        if (job.after_sequence != 0 || !first.value().events.empty() || first.value().has_more ||
            first.value().scanned_through != 0)
            return invalid_receipt();
        return events->flush(Durability::ProcessCrash);
    }
    query.after_sequence = head - 1;
    query.through_sequence = head;
    const auto latest = events->read_slice(query);
    if (!latest)
        return latest.error();
    const auto &page = latest.value();
    if (page.snapshot_through != head || page.scanned_through != head || page.has_more ||
        page.events.size() != 1)
        return invalid_receipt();
    const auto &event = page.events.front();
    const auto &type = event.payload.type;
    if (event.session_id != query.session_id || event.session_sequence != head || event.task_id ||
        event.task_sequence || event.runtime_id.is_nil() ||
        (type != kRecordSnapshot && type != kRecordPage) ||
        event.payload.classification != EventClass::Critical ||
        event.payload.data.size() > kRecordCheckpointPayloadMax)
        return invalid_receipt();
    const auto decoded = parse_json(event.payload.data);
    if (!decoded)
        return invalid_receipt();
    const auto after = read_sequence(decoded.value(), "after");
    const auto snapshot = read_sequence(decoded.value(), "snapshot");
    if (!after || !snapshot)
        return invalid_receipt();
    // A snapshot checkpoint carries the previous committed position only.
    const bool begins_snapshot = type == kRecordSnapshot;
    const auto through = begins_snapshot ? after : read_sequence(decoded.value(), "through");
    if (!through || *through < job.after_sequence ||
        (begins_snapshot ? *snapshot == 0 : *after >= *through) ||
        (*snapshot != 0 && *snapshot <= *through) ||
        event.event_id != checkpoint_id(type, query.session_id, *through))
        return invalid_receipt();
    if (const auto durable = events->flush(Durability::ProcessCrash); !durable)
        return durable.error();
    job.after_sequence = *through;
    job.record_snapshot = *snapshot == 0 ? std::nullopt : snapshot;
    return {};
}

Result<void> MemoryAgentService::State::save_record_snapshot(const Job &job,
                                                             SessionSequence snapshot) {
    const auto partition = receipt_partition(job.binding, *job.request.write_scope);
    return append_record_checkpoint(
        *events, runtime, partition, kRecordSnapshot, job.after_sequence,
        {{"after", std::to_string(job.after_sequence)}, {"snapshot", std::to_string(snapshot)}});
}

Result<void> MemoryAgentService::State::save_record_cursor(const Job &job,
                                                           const Work::RecordCursor &cursor,
                                                           const MemoryAgentResult &result) {
    const auto partition = receipt_partition(job.binding, *job.request.write_scope);
    const auto &report = result.consolidation;
    std::map<std::string, std::array<std::int64_t, 2>> counts;
    std::size_t applied = 0;
    for (const auto &entry : report.entries) {
        const bool accepted = entry.disposition == CandidateDisposition::Applied;
        ++counts[memory_kind_name(entry.kind)][accepted ? 0 : 1];
        applied += accepted ? 1U : 0U;
    }
    JsonValue::Object by_kind;
    for (const auto &[kind, count] : counts)
        by_kind.emplace_back(kind,
                             JsonValue::Object{{"applied", count[0]}, {"rejected", count[1]}});
    JsonValue::Object payload{
        {"after", std::to_string(job.after_sequence)},
        {"through", std::to_string(cursor.through)},
        {"snapshot", std::to_string(cursor.snapshot.value_or(0))},
        {"examined", static_cast<std::int64_t>(report.candidates_examined)},
        {"applied", static_cast<std::int64_t>(applied)},
        {"rejected", static_cast<std::int64_t>(report.entries.size() - applied)},
        {"rejected_model_rows", static_cast<std::int64_t>(result.rejected_record_rows)},
        {"by_kind", std::move(by_kind)},
    };
    return append_record_checkpoint(*events, runtime, partition, kRecordPage, cursor.through,
                                    std::move(payload));
}
} // namespace mira

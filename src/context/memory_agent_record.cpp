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

SessionId receipt_partition(const PrincipalContext &principal, TaskId task, SessionId session,
                            const MemoryScope &scope) {
    return SessionId{
        digest_id("mira.memory-agent.record-partition.v1:" + principal.tenant_id.to_string() + ':' +
                  principal.user_id.to_string() + ':' + session.to_string() + ':' +
                  task.to_string() + ':' + memory_agent_support::scope_key(scope))};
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

Result<MemoryAgentService::State::Work::RecordCursor>
MemoryAgentService::State::read_record_cursor(SessionId partition) const {
    EventSliceQuery query;
    query.session_id = partition;
    query.limit = 1;
    query.scan_limit = 1;
    query.byte_limit = kRecordCheckpointPayloadMax + kRecordSnapshot.size();
    const auto first = events->read_slice(query);
    if (!first)
        return first.error();
    const auto head = first.value().snapshot_through;
    if (head == 0) {
        if (!first.value().events.empty() || first.value().has_more ||
            first.value().scanned_through != 0)
            return invalid_receipt();
        return Work::RecordCursor{};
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
    if (!through || (begins_snapshot ? *snapshot == 0 : *after >= *through) ||
        (*snapshot != 0 && *snapshot <= *through) ||
        event.event_id != checkpoint_id(type, query.session_id, *through))
        return invalid_receipt();
    return Work::RecordCursor{*through, *snapshot == 0 ? std::nullopt : snapshot};
}

MemoryAgentService::State::Positions
MemoryAgentService::State::record_positions(const Job &job, Work::RecordCursor single) const {
    const auto partition = [&](TaskId task, SessionId session) {
        return receipt_partition(job.binding.principal, task, session, *job.request.write_scope);
    };
    Positions positions;
    if (job.binding.source_ranges.empty()) {
        const auto &work = job.binding.work;
        positions.emplace(partition(work.task_id, work.session_id), single);
    } else {
        for (const auto &source : job.binding.source_ranges) {
            const auto through = job.source_record_cursors.at(job.source_cursor_key(source));
            positions.emplace(partition(*source.task_id, source.session_id),
                              Work::RecordCursor{through, std::nullopt});
        }
    }
    return positions;
}

Result<void> MemoryAgentService::State::save_source_cursors(const Positions &positions) {
    for (const auto &[partition, cursor] : positions) {
        auto previous = read_record_cursor(partition);
        if (!previous)
            return previous.error();
        if (cursor.through <= previous.value().through)
            continue;
        auto saved =
            append_record_checkpoint(*events, runtime, partition, kRecordPage, cursor.through,
                                     {{"after", std::to_string(previous.value().through)},
                                      {"through", std::to_string(cursor.through)},
                                      {"snapshot", std::to_string(cursor.snapshot.value_or(0))}});
        if (!saved)
            return saved.error();
    }
    return {};
}

Result<void> MemoryAgentService::State::restore_record_cursor(Job &job) {
    const std::lock_guard serialize(commit_mutex);
    if (auto resumed = resume_selections(&job); !resumed)
        return resumed;
    if (!job.binding.source_ranges.empty()) {
        for (const auto &source : job.binding.source_ranges) {
            const auto partition = receipt_partition(job.binding.principal, *source.task_id,
                                                     source.session_id, *job.request.write_scope);
            auto restored = read_record_cursor(partition);
            if (!restored)
                return restored.error();
            job.source_record_cursors.at(job.source_cursor_key(source)) = restored.value().through;
        }
        return events->flush(Durability::ProcessCrash);
    }
    const auto partition = receipt_partition(job.binding.principal, job.binding.work.task_id,
                                             job.binding.work.session_id, *job.request.write_scope);
    const auto restored = read_record_cursor(partition);
    if (!restored)
        return restored.error();
    const auto &cursor = restored.value();
    if (cursor.through < job.after_sequence)
        return invalid_receipt();
    if (const auto durable = events->flush(Durability::ProcessCrash); !durable)
        return durable.error();
    job.after_sequence = cursor.through;
    job.record_snapshot = cursor.snapshot;
    return {};
}

Result<std::optional<SessionSequence>>
MemoryAgentService::pending_record_progress(const PrincipalContext &principal, TaskId task,
                                            SessionId session, std::uint64_t task_epoch,
                                            SessionSequence settlement_through) const {
    const auto busy = [] {
        auto error = memory_agent_support::error(ErrorCode::Unavailable, "memory progress is busy");
        error.retryable = true;
        return error;
    };
    auto &s = *state_;
    const std::unique_lock lifecycle(s.close_mutex, std::try_to_lock);
    if (!lifecycle.owns_lock())
        return busy();
    const std::unique_lock serialize(s.commit_mutex, std::try_to_lock);
    if (!serialize.owns_lock())
        return busy();
    const auto scope = memory_session_scope(principal, session);
    {
        const std::unique_lock lock(s.mutex, std::try_to_lock);
        if (!lock.owns_lock())
            return busy();
        if (!s.initialized || s.closing)
            return memory_agent_support::error(ErrorCode::InvalidState,
                                               "memory progress is unavailable");
        for (const auto &owned_scope : {memory_user_scope(principal), scope}) {
            const auto key = memory_agent_support::scope_key(owned_scope);
            if (s.blocked_scopes.contains(key) || s.record_forget_holds.contains(key))
                return std::optional<SessionSequence>{};
        }
        const auto *work = s.find_work(task);
        if (work != nullptr &&
            (work->active || work->revoked || work->input_pending ||
             work->binding.work.session_id != session ||
             work->binding.work.task_epoch != task_epoch ||
             work->binding.principal.tenant_id != principal.tenant_id ||
             work->binding.principal.user_id != principal.user_id ||
             work->binding.principal.identity_version != principal.identity_version))
            return std::optional<SessionSequence>{};
        if (work != nullptr &&
            std::ranges::any_of(s.jobs, [work_id = work->binding.work_id](const auto &entry) {
                return !entry.second->done && entry.second->request.work_id == work_id;
            }))
            return std::optional<SessionSequence>{};
    }
    const auto cursor = s.read_record_cursor(receipt_partition(principal, task, session, scope));
    if (!cursor)
        return cursor.error();
    if (cursor.value().through > settlement_through ||
        cursor.value().snapshot.value_or(0) > settlement_through)
        return invalid_receipt();
    if (cursor.value().through != 0 || cursor.value().snapshot) {
        if (const auto durable = s.events->flush(Durability::ProcessCrash); !durable)
            return durable.error();
    }
    if (cursor.value().through == settlement_through)
        return std::optional<SessionSequence>{};
    return std::optional{cursor.value().through};
}

Result<void> MemoryAgentService::State::save_record_snapshot(const Job &job,
                                                             SessionSequence snapshot) {
    const auto partition = receipt_partition(job.binding.principal, job.binding.work.task_id,
                                             job.binding.work.session_id, *job.request.write_scope);
    return append_record_checkpoint(
        *events, runtime, partition, kRecordSnapshot, job.after_sequence,
        {{"after", std::to_string(job.after_sequence)}, {"snapshot", std::to_string(snapshot)}});
}

Result<bool> MemoryAgentService::record_closed_prefix(
    MemoryWorkId work_id, MemoryScope write_scope, SessionSequence through,
    OperationContext context, std::span<const MemoryWorkSourceRange> handoffs) {
    if (through == 0)
        return memory_agent_support::error(ErrorCode::InvalidArgument,
                                           "closed memory prefix must be positive");

    bool recorded = false;
    bool more_pending = true;
    while (more_pending) {
        if (context.cancelled_or_expired(Timestamp::now()))
            return memory_agent_support::error(ErrorCode::Cancelled,
                                               "closed memory prefix recording was cancelled");

        MemoryAgentRequest request;
        request.mode = MemoryAgentMode::Record;
        request.work_id = work_id;
        request.write_scope = write_scope;
        request.record_page_limit = kMaxRecordPagesPerJob;
        request.record_through = through;

        auto submitted = state_->submit(std::move(request), context, handoffs);
        if (!submitted)
            return submitted.error();
        if (!submitted.value())
            return recorded;
        auto result = submitted.value()->result.get();
        if (auto reaped = reap(); !reaped)
            return reaped.error();
        if (!result)
            return result.error();
        recorded = recorded || !result.value().record_pages.empty();
        more_pending = result.value().more_pending;
    }
    return recorded;
}

Result<void> MemoryAgentService::State::save_record_cursor(const Job &job,
                                                           const Work::RecordCursor &cursor,
                                                           const MemoryAgentResult &result) {
    const auto partition = receipt_partition(job.binding.principal, job.binding.work.task_id,
                                             job.binding.work.session_id, *job.request.write_scope);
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

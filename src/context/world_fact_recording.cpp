#include <mira/detail/durable_source_cursor.hpp>
#include <mira/world_fact_recording.hpp>

#include <mira/json.hpp>
#include <mira/verified_fact.hpp>

namespace mira {
namespace {

constexpr std::string_view kVerifiedFactEvent = "TaskFactVerified";
constexpr std::string_view kWorldCursor = "mira.memory-agent.world-source-cursor.v1";
constexpr std::string_view kWorldSessionCursor = "mira.memory-agent.world-session-source-cursor.v1";
constexpr std::size_t kVerifiedFactBytes = 8192 + kVerifiedFactEvent.size();
constexpr std::size_t kMaxWorldPageSize = 32;

Error recording_error(ErrorCode code, const char *message) {
    Error error;
    error.code = code;
    error.domain = "mira.world_fact.recording";
    error.safe_message = message;
    return error;
}

Result<void> check_operation(const OperationContext &context) {
    if (context.cancelled())
        return recording_error(ErrorCode::Cancelled, "world fact recording cancelled");
    if (context.expired(Timestamp::now()))
        return recording_error(ErrorCode::DeadlineExceeded, "world fact recording expired");
    return {};
}

Result<EventEnvelope> read_source(const IEventStore &events, const WorldFactSource &source,
                                  const OperationContext &context) {
    EventSliceQuery query;
    query.session_id = context.session;
    query.after_sequence = source.sequence - 1;
    query.through_sequence = source.sequence;
    query.limit = 1;
    query.scan_limit = 1;
    query.byte_limit = kVerifiedFactBytes;
    auto page = events.read_slice(query);
    if (!page)
        return page.error();
    if (page.value().events.empty())
        return recording_error(ErrorCode::NotFound, "world fact source event is unavailable");
    if (page.value().events.size() != 1 || page.value().has_more ||
        page.value().snapshot_through != source.sequence ||
        page.value().scanned_through != source.sequence)
        return recording_error(ErrorCode::DataLoss, "world fact source page is inconsistent");
    auto &event = page.value().events.front();
    if (event.session_id != context.session || event.session_sequence != source.sequence ||
        event.event_id != source.event || event.task_id != context.task)
        return recording_error(ErrorCode::InvalidArgument, "world fact source identity disagrees");
    if (event.timestamp_origin == EventTimestampOrigin::UnavailableLegacy)
        return recording_error(ErrorCode::DataLoss, "world fact source time is unavailable");
    return std::move(event);
}

struct VerifiedWorldSource final {
    PublishedTaskFact fact;
    WallTimePoint recorded_at;
    std::unique_ptr<IWorldFactRecordingLease> lease;
};

Result<void> validate_binding(const WorldFactRecordingBinding &binding,
                              const OperationContext &context, bool session_source = false) {
    if (binding.runtime.is_nil() || binding.verified_key.empty() || context.operation.is_nil() ||
        context.session.is_nil() ||
        (session_source ? (!context.task.is_nil() || context.task_epoch != 0)
                        : context.task.is_nil()))
        return recording_error(ErrorCode::InvalidArgument, "world fact binding is incomplete");
    if (auto valid = WorldFactQuery{binding.world_scope, binding.property, {}, {}}.validate();
        !valid)
        return valid.error();
    if ((binding.verified_scope.kind != MemoryScopeKind::Environment &&
         binding.verified_scope.kind != MemoryScopeKind::Application) ||
        binding.verified_scope.tenant_id != binding.world_scope.tenant_id)
        return make_memory_error(MemoryDomainCode::ScopeDenied,
                                 "world fact source scope is incompatible");
    return {};
}

Result<VerifiedWorldSource> acquire_source(const IEventStore &events,
                                           const WorldFactRecordingBinding &binding,
                                           const WorldFactSource &source,
                                           const OperationContext &context,
                                           const WorldFactRecordingLeaseAcquirer &acquire) {
    if (!acquire || source.event.is_nil() || source.sequence == 0)
        return recording_error(ErrorCode::InvalidArgument, "world fact binding is incomplete");
    if (const auto valid = validate_binding(binding, context); !valid)
        return valid.error();

    if (auto active = check_operation(context); !active)
        return active.error();
    auto acquired = acquire(binding, source, context);
    if (!acquired)
        return acquired.error();
    auto lease = std::move(acquired).value();
    if (!lease)
        return recording_error(ErrorCode::InvalidState, "world fact lease is unavailable");
    if (auto active = check_operation(context); !active)
        return active.error();

    const auto event = read_source(events, source, context);
    if (!event)
        return event.error();
    auto fact = parse_published_task_fact(event.value());
    if (!fact)
        return fact.error();
    const auto &claim = fact.value().claim;
    if (fact.value().scope != binding.verified_scope)
        return make_memory_error(MemoryDomainCode::ScopeDenied, "world fact scope disagrees");
    const auto recorded_at = event.value().timestamp.wall;
    if (fact.value().runtime != binding.runtime || claim.task_epoch != context.task_epoch ||
        claim.key != binding.verified_key || !fact.value().valid_at(recorded_at))
        return recording_error(ErrorCode::InvalidArgument,
                               "verified world fact disagrees with binding");
    return VerifiedWorldSource{std::move(fact).value(), recorded_at, std::move(lease)};
}

Result<void> check_source_current(IWorldFactRecordingLease &lease,
                                  const OperationContext &context) {
    if (auto active = check_operation(context); !active)
        return active.error();
    if (auto allowed = lease.validate(); !allowed)
        return allowed.error();
    return check_operation(context);
}

SessionId cursor_partition(const WorldFactRecordingBinding &binding,
                           const OperationContext &context, std::string_view cursor_type) {
    const auto key = canonical_json_string(
        JsonValue::Object{{"namespace", std::string(cursor_type)},
                          {"runtime", binding.runtime.to_string()},
                          {"session", context.session.to_string()},
                          {"task", context.task.to_string()},
                          {"epoch", std::to_string(context.task_epoch)},
                          {"source_scope", memory_scope_to_json(binding.verified_scope)},
                          {"source_key", binding.verified_key},
                          {"world_scope", memory_scope_to_json(binding.world_scope)},
                          {"entity", binding.property.entity.to_string()},
                          {"property", binding.property.property}});
    return SessionId{memory_recording_detail::cursor_identity(key)};
}

bool legacy_world_source(const EventEnvelope &event) {
    const auto body = parse_json(event.payload.data);
    if (!body || body.value().find("schema"))
        return false;
    const auto *key = body.value().find("key");
    const auto *value = body.value().find("value");
    return key && key->is_string() && value && value->is_string();
}

} // namespace

Result<ConsolidationReport>
record_verified_world_fact(IMemory &memory, const IEventStore &events,
                           const WorldFactRecordingBinding &binding, const WorldFactSource &source,
                           const OperationContext &context,
                           const WorldFactRecordingLeaseAcquirer &acquire) try {
    auto verified = acquire_source(events, binding, source, context, acquire);
    if (!verified)
        return verified.error();
    const auto &claim = verified.value().fact.claim;
    using ClockDuration = std::chrono::system_clock::duration;
    auto record = make_world_observation(
        binding.world_scope, binding.property, claim.value, source.event,
        {std::chrono::time_point_cast<ClockDuration>(claim.valid_from),
         std::chrono::time_point_cast<ClockDuration>(claim.valid_until)},
        std::chrono::time_point_cast<ClockDuration>(verified.value().recorded_at));
    if (!record)
        return record.error();
    MemoryCandidate candidate;
    candidate.proposed = std::move(record).value();
    candidate.evidence = candidate.proposed.provenance;

    if (auto current = check_source_current(*verified.value().lease, context); !current)
        return current.error();
    return MemoryConsolidator{}.consolidate_candidates(memory, {std::move(candidate)},
                                                       binding.world_scope, Timestamp::now());
} catch (...) {
    return recording_error(ErrorCode::Internal, "world fact recording operation failed");
}

namespace {

Result<WorldFactRecordingPage>
advance_world_page(IMemory &memory, IEventStore &events, const WorldFactRecordingBinding &binding,
                   const OperationContext &context, const WorldFactRecordingLeaseAcquirer &acquire,
                   WorldFactRecordingPageOptions options, bool session_source) try {
    if (!acquire || !context.deadline || options.limit == 0 || options.limit > kMaxWorldPageSize)
        return recording_error(ErrorCode::InvalidArgument, "invalid world fact page operation");
    if (const auto valid = validate_binding(binding, context, session_source); !valid)
        return valid.error();
    if (const auto active = check_operation(context); !active)
        return active.error();
    if (const auto flushed = events.flush(Durability::ProcessCrash); !flushed)
        return flushed.error();

    const auto cursor_type = session_source ? kWorldSessionCursor : kWorldCursor;
    const memory_recording_detail::DurableSourceCursor ledger{
        cursor_type, binding.runtime, cursor_partition(binding, context, cursor_type),
        "mira.world_fact.recording"};
    const auto cursor = ledger.read(events);
    if (!cursor)
        return cursor.error();
    if (options.through_sequence && cursor.value() > *options.through_sequence)
        return recording_error(ErrorCode::InvalidState, "world source bound precedes its cursor");
    WorldFactRecordingPage result{.committed_through = cursor.value()};
    if (options.through_sequence == cursor.value())
        return result;

    EventSliceQuery query;
    query.session_id = context.session;
    if (!session_source)
        query.task_id = context.task;
    query.event_type = kVerifiedFactEvent;
    query.after_sequence = cursor.value();
    query.through_sequence = options.through_sequence;
    query.limit = options.limit;
    query.byte_limit = options.limit * kVerifiedFactBytes;
    const auto source = events.read_slice(query);
    if (!source)
        return source.error();
    const auto &page = source.value();
    if (!memory_recording_detail::valid_source_page(query, page))
        return recording_error(ErrorCode::DataLoss, "world fact source page is inconsistent");

    auto previous = cursor.value();
    for (const auto &event : page.events) {
        if (event.session_id != context.session ||
            (query.task_id && event.task_id != query.task_id) ||
            event.payload.type != kVerifiedFactEvent || event.session_sequence <= previous ||
            event.session_sequence > page.scanned_through)
            return recording_error(ErrorCode::DataLoss, "world fact source event is inconsistent");
        previous = event.session_sequence;
        if (event.runtime_id != binding.runtime)
            continue;
        if (event.payload.data.size() > kVerifiedFactBytes - kVerifiedFactEvent.size())
            return recording_error(ErrorCode::ResourceExhausted,
                                   "world source event exceeds byte limit");
        const auto fact = parse_published_task_fact(event);
        if (!fact) {
            if (legacy_world_source(event))
                continue;
            return fact.error();
        }
        if (fact.value().scope != binding.verified_scope ||
            fact.value().claim.key != binding.verified_key ||
            (!session_source && fact.value().claim.task_epoch != context.task_epoch))
            continue;
        const WorldFactSource locator{event.session_sequence, event.event_id};
        auto source_operation = context;
        if (session_source) {
            source_operation.task = fact.value().claim.task;
            source_operation.task_epoch = fact.value().claim.task_epoch;
        }
        auto outcome =
            record_verified_world_fact(memory, events, binding, locator, source_operation, acquire);
        if (!outcome)
            return outcome.error();
        if (outcome.value().count_of(CandidateDisposition::Applied) != 1)
            return recording_error(ErrorCode::InvalidState,
                                   "world fact source write was not accepted");
        result.outcomes.push_back({locator, std::move(outcome).value()});
    }
    if (const auto active = check_operation(context); !active)
        return active.error();
    if (page.scanned_through > cursor.value()) {
        if (const auto committed = ledger.commit(events, page.scanned_through); !committed)
            return committed.error();
    }
    result.committed_through = page.scanned_through;
    result.more_pending = page.has_more;
    return result;
} catch (...) {
    return recording_error(ErrorCode::Internal, "world fact page operation failed");
}

} // namespace

Result<WorldFactRecordingPage> advance_verified_world_facts(
    IMemory &memory, IEventStore &events, const WorldFactRecordingBinding &binding,
    const OperationContext &context, const WorldFactRecordingLeaseAcquirer &acquire,
    WorldFactRecordingPageOptions options) {
    return advance_world_page(memory, events, binding, context, acquire, options, false);
}

Result<WorldFactRecordingPage> advance_verified_world_session_facts(
    IMemory &memory, IEventStore &events, const WorldFactRecordingBinding &binding,
    const OperationContext &context, const WorldFactRecordingLeaseAcquirer &acquire,
    WorldFactRecordingPageOptions options) {
    return advance_world_page(memory, events, binding, context, acquire, options, true);
}

Result<WorldImportanceReceipt> confirm_verified_world_importance(
    IWorldImportanceStore &memory, const IEventStore &events,
    const WorldFactRecordingBinding &binding, const WorldFactSource &source,
    const WorldFactImportanceTarget &target, const OperationContext &context,
    const WorldFactRecordingLeaseAcquirer &acquire) try {
    if (target.record.is_nil() || target.version == 0 ||
        !(target.importance >= 0.0 && target.importance <= 1.0))
        return recording_error(ErrorCode::InvalidArgument, "world importance target is invalid");
    auto verified = acquire_source(events, binding, source, context, acquire);
    if (!verified)
        return verified.error();
    const auto &fact = verified.value().fact;
    if (auto current = check_source_current(*verified.value().lease, context); !current)
        return current.error();
    if (!fact.valid_at(Timestamp::now().wall))
        return recording_error(ErrorCode::InvalidState, "world importance evidence has expired");
    return memory.record_world_importance({binding.world_scope, binding.property, target,
                                           source.event, fact.claim.valid_until, fact.claim.value},
                                          context);
} catch (...) {
    return recording_error(ErrorCode::Internal, "world importance confirmation failed");
}

} // namespace mira

#include <mira/content_markers.hpp>
#include <mira/detail/durable_source_cursor.hpp>
#include <mira/memory_consolidation.hpp>
#include <mira/tool_module.hpp>
#include <mira/tool_skill.hpp>
#include <mira/workflow_runtime.hpp>

#include <algorithm>
#include <utility>

namespace mira {
namespace {

constexpr std::string_view kSkillHintSchema = "mira.skill.hint.v1";
constexpr std::string_view kSkillHintSourceSchema = "mira.workflow.skill-hint-source.v1";
constexpr std::string_view kSkillHintCursor = "mira.memory-agent.skill-hint-source-cursor.v1";
constexpr std::string_view kSkillHintDirectory = "mira.memory-agent.skill-hint-session.v1";
constexpr std::size_t kMaxHintBytes = 512;
constexpr std::size_t kMaxSkillSourceBytes = 1024;
constexpr std::size_t kMaxSkillSourcePage = 32;
constexpr std::size_t kDirectoryEntryBytes = 128;

Error hint_error(ErrorCode code, const char *message) {
    Error error;
    error.code = code;
    error.domain = "mira.workflow.skill_hint";
    error.safe_message = message;
    return error;
}

Result<void> check_hint_operation(const OperationContext &operation) {
    if (operation.cancelled())
        return hint_error(ErrorCode::Cancelled, "skill hint recording cancelled");
    if (operation.expired(Timestamp::now()))
        return hint_error(ErrorCode::DeadlineExceeded, "skill hint recording expired");
    return {};
}

bool hint_access_allowed(const WorkflowRuntime::SkillHintAuthorizer &authorize,
                         const MemoryScope &scope, std::string_view name,
                         WorkflowRuntime::SkillHintOperation operation) {
    try {
        return authorize && authorize(scope, name, operation);
    } catch (...) {
        return false;
    }
}

std::string hint_seed(const MemoryScope &scope, const Hash &descriptor, WorkflowRunId run) {
    return std::string(kSkillHintSchema) + "|" +
           canonical_json_digest(memory_scope_to_json(scope)).to_string() + "|" +
           descriptor.to_string() + "|" + run.to_string();
}

std::string hint_label(const Hash &descriptor) {
    return digest_string("mira.skill.hint.label|" + descriptor.to_string()).to_string();
}

bool valid_hint_text(std::string_view hint) {
    return hint.size() <= kMaxHintBytes &&
           hint.find_first_not_of(" \t\r\n") != std::string_view::npos &&
           hint.find('\0') == std::string_view::npos &&
           parse_json(canonical_json_string(JsonValue{std::string(hint)}));
}

std::string hint_statement(const Hash &descriptor, WorkflowRunId run, std::string_view hint) {
    return canonical_json_string(JsonValue::Object{{"schema", std::string(kSkillHintSchema)},
                                                   {"descriptor", descriptor.to_string()},
                                                   {"run_id", run.to_string()},
                                                   {"hint", std::string(hint)}});
}

struct SkillCompletion final {
    WorkflowRunId run;
    std::string skill;
    Hash descriptor;
    Hash scope;
    EventId settled;
};

EventId skill_source_id(WorkflowRunId run) {
    return EventId{
        learning_id_from_seed(std::string(kSkillHintSourceSchema) + "|" + run.to_string())};
}

EventPayload skill_source_payload(const SkillCompletion &completion) {
    return {
        std::string(WorkflowRuntime::kSkillHintSourceEvent),
        canonical_json_string(JsonValue::Object{{"schema", std::string(kSkillHintSourceSchema)},
                                                {"run_id", completion.run.to_string()},
                                                {"skill", completion.skill},
                                                {"descriptor", completion.descriptor.to_string()},
                                                {"scope", completion.scope.to_string()},
                                                {"settled", completion.settled.to_string()}}),
        EventClass::Critical};
}

Result<SessionSequence> verify_skill_settlement(const IEventStore &events, RuntimeId runtime,
                                                SessionId session, TaskId task,
                                                const SkillCompletion &completion,
                                                std::optional<SessionSequence> through = {}) {
    EventSliceQuery query;
    query.session_id = session;
    query.task_id = task;
    query.through_sequence = through;
    query.event_type = "WorkflowRunSettled";
    query.limit = 2;
    query.byte_limit = 4096;
    const auto page = events.read_slice(query);
    if (!page)
        return page.error();
    if (page.value().events.size() != 1 || page.value().has_more)
        return hint_error(ErrorCode::DataLoss, "skill source settlement is missing or ambiguous");
    const auto &event = page.value().events.front();
    if (event.runtime_id != runtime || event.session_id != session || event.task_id != task ||
        event.event_id != completion.settled || event.session_sequence == 0 ||
        !event.task_sequence || *event.task_sequence == 0 ||
        (through && event.session_sequence > *through) ||
        event.payload.classification != EventClass::Critical)
        return hint_error(ErrorCode::DataLoss, "skill source settlement does not match");
    const auto parsed = parse_workflow_run_settled(event.payload);
    if (!parsed || parsed.value().run_id != completion.run ||
        parsed.value().terminal_state != WorkflowRunState::Completed)
        return hint_error(ErrorCode::DataLoss, "skill source did not complete");
    return event.session_sequence;
}

Result<SkillCompletion> parse_skill_completion(const EventEnvelope &event) {
    if (!event.task_id || event.task_id->is_nil() || !event.task_sequence ||
        *event.task_sequence == 0 || event.session_sequence <= 1 ||
        event.payload.data.size() >
            kMaxSkillSourceBytes - WorkflowRuntime::kSkillHintSourceEvent.size() ||
        event.payload.type != WorkflowRuntime::kSkillHintSourceEvent ||
        event.payload.classification != EventClass::Critical)
        return hint_error(ErrorCode::DataLoss, "skill hint source envelope is invalid");
    const auto body = parse_json(event.payload.data);
    if (!body || !body.value().is_object() || body.value().as_object()->size() != 6)
        return hint_error(ErrorCode::DataLoss, "skill hint source schema is invalid");
    const auto field = [&](std::string_view key) -> std::string_view {
        const auto *value = body.value().find(key);
        return value && value->is_string() ? *value->as_string() : std::string_view{};
    };
    const auto run = WorkflowRunId::parse(field("run_id"));
    const auto skill = field("skill");
    const auto descriptor = digest_from_hex(field("descriptor"));
    const auto scope = digest_from_hex(field("scope"));
    const auto settled = EventId::parse(field("settled"));
    if (field("schema") != kSkillHintSourceSchema || !run || run->is_nil() ||
        skill_source_id(*run) != event.event_id || !is_valid_vocabulary_id(skill) || !descriptor ||
        !scope || !settled || settled->is_nil())
        return hint_error(ErrorCode::DataLoss, "skill hint source fields are invalid");
    return SkillCompletion{*run, std::string(skill), *descriptor, *scope, *settled};
}

Result<SkillCompletion> read_skill_completion(const IEventStore &events,
                                              const WorkflowRuntime::SkillHintSource &source) {
    EventSliceQuery query;
    query.session_id = source.session;
    query.task_id = source.task;
    query.event_type = WorkflowRuntime::kSkillHintSourceEvent;
    query.after_sequence = source.sequence - 1;
    query.through_sequence = source.sequence;
    query.limit = 1;
    query.scan_limit = 1;
    query.byte_limit = kMaxSkillSourceBytes;
    const auto page = events.read_slice(query);
    if (!page)
        return page.error();
    if (page.value().events.empty())
        return hint_error(ErrorCode::NotFound, "skill hint source was not found");
    const auto &event = page.value().events.front();
    if (page.value().events.size() != 1 || page.value().has_more ||
        page.value().snapshot_through != source.sequence ||
        page.value().scanned_through != source.sequence || event.event_id != source.event ||
        event.runtime_id != source.runtime || event.session_id != source.session ||
        event.task_id != source.task || event.session_sequence != source.sequence)
        return hint_error(ErrorCode::DataLoss, "skill hint source does not match");
    return parse_skill_completion(event);
}

bool current_skill(const SkillPublicationRegistry &skills,
                   const WorkflowRuntime::SettledSkillHintEvidence &evidence) {
    const auto published = skills.find(evidence.skill);
    return published && published->status == SkillPublicationStatus::Published &&
           published->descriptor.digest == evidence.descriptor;
}

SessionId skill_cursor_partition(RuntimeId runtime, SessionId session, const Hash &scope) {
    const auto key =
        canonical_json_string(JsonValue::Object{{"namespace", std::string(kSkillHintCursor)},
                                                {"runtime", runtime.to_string()},
                                                {"session", session.to_string()},
                                                {"scope", scope.to_string()}});
    return SessionId{memory_recording_detail::cursor_identity(key)};
}

memory_recording_detail::DurableSourceCursor
skill_cursor(const WorkflowRuntime::SkillHintRecoverySource &source, const Hash &scope) {
    return {kSkillHintCursor, source.runtime,
            skill_cursor_partition(source.runtime, source.session, scope),
            "mira.workflow.skill_hint"};
}

SessionId skill_directory(const Hash &scope) {
    return SessionId{memory_recording_detail::cursor_identity(std::string(kSkillHintDirectory) +
                                                              "|" + scope.to_string())};
}

EventId skill_directory_entry(SessionId directory,
                              const WorkflowRuntime::SkillHintRecoverySource &source) {
    return EventId{memory_recording_detail::cursor_identity(directory.to_string() + "|" +
                                                            source.runtime.to_string() + "|" +
                                                            source.session.to_string())};
}

Result<void> register_skill_session(IEventStore &events, const Hash &scope,
                                    const WorkflowRuntime::SkillHintRecoverySource &source) {
    const auto directory = skill_directory(scope);
    const auto id = skill_directory_entry(directory, source);
    const auto saved = events.append(
        {id,
         source.runtime,
         directory,
         {},
         {std::string(kSkillHintDirectory), source.session.to_string(), EventClass::Critical},
         0,
         Durability::ProcessCrash});
    if (!saved)
        return saved.error();
    if (saved.value().event_id != id || saved.value().session_sequence == 0 ||
        saved.value().task_sequence || saved.value().achieved < Durability::ProcessCrash)
        return hint_error(ErrorCode::DataLoss, "skill hint directory entry was not confirmed");
    return {};
}

bool skill_session_allowed(const WorkflowRuntime::SkillHintSessionAuthorizer &authorize,
                           const MemoryScope &scope,
                           const WorkflowRuntime::SkillHintRecoverySource &source) {
    try {
        return authorize(scope, source);
    } catch (...) {
        return false;
    }
}

Result<SessionSequence> pending_skill_window(const IEventStore &events,
                                             const WorkflowRuntime::SkillHintRecoverySource &source,
                                             const Hash &scope) {
    const auto cursor = skill_cursor(source, scope).read(events);
    if (!cursor)
        return cursor.error();
    EventSliceQuery query;
    query.session_id = source.session;
    query.event_type = WorkflowRuntime::kSkillHintSourceEvent;
    query.after_sequence = cursor.value();
    query.limit = 8;
    query.scan_limit = 32;
    query.byte_limit = query.limit * kMaxSkillSourceBytes;
    const auto result = events.read_slice(query);
    if (!result)
        return result.error();
    const auto &page = result.value();
    if (!memory_recording_detail::valid_source_page(query, page))
        return hint_error(ErrorCode::DataLoss, "skill hint source page is inconsistent");
    auto previous = cursor.value();
    for (const auto &event : page.events) {
        if (event.session_id != source.session || event.session_sequence <= previous ||
            event.session_sequence > page.scanned_through ||
            event.payload.type != WorkflowRuntime::kSkillHintSourceEvent)
            return hint_error(ErrorCode::DataLoss, "skill hint source event is inconsistent");
        previous = event.session_sequence;
        if (event.runtime_id != source.runtime)
            continue;
        const auto completion = parse_skill_completion(event);
        if (!completion)
            return completion.error();
        if (completion.value().scope == scope)
            return page.snapshot_through;
    }
    return page.has_more ? page.snapshot_through : SessionSequence{0};
}

Result<WorkflowRuntime::SkillHintRecordReport>
store_skill_hint(IMemory &memory, const MemoryScope &scope, const Hash &descriptor,
                 WorkflowRunId run, EventId evidence, std::string_view hint) {
    const auto seed = hint_seed(scope, descriptor, run);
    const auto id = MemoryId{learning_id_from_seed(seed)};
    MemoryCandidate candidate;
    candidate.proposed.id = id;
    candidate.proposed.scope = scope;
    candidate.proposed.kind = MemoryKind::SkillHint;
    candidate.proposed.statement = hint_statement(descriptor, run, hint);
    candidate.proposed.provenance = {evidence};
    candidate.proposed.verification = MemoryVerification::Observed;
    candidate.proposed.confidence = 0.3F;
    candidate.proposed.labels = {hint_label(descriptor)};
    candidate.evidence = candidate.proposed.provenance;
    candidate.immutable_add_id = MutationId{learning_id_from_seed(seed + "|mutation")};
    auto consolidated = MemoryConsolidator{}.consolidate_candidates(memory, {std::move(candidate)},
                                                                    scope, Timestamp::now());
    if (!consolidated)
        return consolidated.error();
    if (consolidated.value().entries.size() != 1)
        return hint_error(ErrorCode::Internal, "skill hint disposition is missing");
    return WorkflowRuntime::SkillHintRecordReport{id, std::move(consolidated).value()};
}

bool matches_hint(const MemoryRecord &record, const MemoryScope &scope, const Hash &descriptor,
                  std::chrono::system_clock::time_point now) {
    if (record.scope != scope || record.kind != MemoryKind::SkillHint ||
        record.status != MemoryStatus::Active ||
        record.verification != MemoryVerification::Observed || record.source_namespace ||
        record.provenance.size() != 1 || record.provenance.front().is_nil() ||
        record.recorded_at > now || record.validity.valid_from > now ||
        (record.validity.valid_until && *record.validity.valid_until <= now) ||
        (record.expires_at && *record.expires_at <= now))
        return false;
    const auto value = parse_json(record.statement);
    if (!value)
        return false;
    const auto *run_id = value.value().find("run_id");
    const auto *hint = value.value().find("hint");
    if (!run_id || !run_id->as_string() || !hint || !hint->as_string())
        return false;
    const auto run = WorkflowRunId::parse(*run_id->as_string());
    return run && !run->is_nil() && valid_hint_text(*hint->as_string()) &&
           record.id == MemoryId{learning_id_from_seed(hint_seed(scope, descriptor, *run))} &&
           record.statement == hint_statement(descriptor, *run, *hint->as_string());
}

} // namespace

void WorkflowRuntime::persist_skill_hint_source(IEventStore &events, TaskId task, WorkflowRunId run,
                                                std::string_view skill, const Hash &descriptor,
                                                const MemoryScope &scope,
                                                EventId settled) noexcept {
    try {
        const auto &allowed = memory_kind_policy(MemoryKind::SkillHint).allowed_scope_kinds;
        if (std::ranges::find(allowed, scope.kind) == allowed.end())
            return;
        const SkillCompletion completion{run, std::string(skill), descriptor,
                                         canonical_json_digest(memory_scope_to_json(scope)),
                                         settled};
        const auto anchor =
            verify_skill_settlement(events, runtime_id_, session_, task, completion);
        if (anchor && register_skill_session(events, completion.scope, {runtime_id_, session_})) {
            const auto id = skill_source_id(run);
            const auto saved =
                events.append({id, runtime_id_, session_, task, skill_source_payload(completion), 0,
                               Durability::ProcessCrash});
            if (saved && saved.value().event_id == id && saved.value().task_sequence &&
                *saved.value().task_sequence != 0 &&
                saved.value().session_sequence > anchor.value() &&
                saved.value().achieved >= Durability::ProcessCrash)
                return;
        }
    } catch (...) {
        // A completed tool call cannot be undone if the learning event fails.
    }
    ++event_emit_failures_;
}

Result<WorkflowRuntime::SkillHintContext> WorkflowRuntime::skill_hint_context() const {
    std::lock_guard lock(mutex_);
    if (shut_down_)
        return hint_error(ErrorCode::Unavailable, "workflow runtime is shut down");
    if (!learning_memory_)
        return hint_error(ErrorCode::InvalidState, "skill hint requires a learning context");
    return SkillHintContext{learning_memory_, skill_learning_scope_locked(), learning_limits_,
                            learning_revision_};
}

Result<void> WorkflowRuntime::check_skill_hint_binding(std::uint64_t revision) const {
    std::lock_guard lock(mutex_);
    if (shut_down_ || learning_revision_ != revision)
        return hint_error(ErrorCode::InvalidState, "settled skill hint binding changed");
    return {};
}

Result<WorkflowRuntime::SkillHintRecordReport> WorkflowRuntime::store_settled_skill_hint(
    const SkillPublicationRegistry &skills, const SkillHintContext &binding,
    const SettledSkillHintEvidence &evidence, std::string_view hint,
    const SkillHintAuthorizer &authorize, const OperationContext &operation) {
    if (!valid_hint_text(hint))
        return hint_error(ErrorCode::InvalidArgument, "invalid settled skill hint");
    if (!hint_access_allowed(authorize, binding.scope, evidence.skill, SkillHintOperation::Record))
        return hint_error(ErrorCode::PermissionDenied, "settled skill hint access denied");
    if (const auto current = check_skill_hint_binding(binding.revision); !current)
        return current.error();
    if (!current_skill(skills, evidence))
        return hint_error(ErrorCode::InvalidState, "settled skill publication changed");
    if (const auto active = check_hint_operation(operation); !active)
        return active.error();
    return store_skill_hint(*binding.memory, binding.scope, evidence.descriptor, evidence.run,
                            evidence.settled, hint);
}

Result<WorkflowRuntime::SkillHintRecordReport> WorkflowRuntime::record_skill_hint_candidate(
    const SkillPublicationRegistry &skills, std::string_view name, const WorkflowRunId &source_run,
    std::string_view hint, const SkillHintAuthorizer &authorize,
    const OperationContext &operation) {
    if (auto active = check_hint_operation(operation); !active)
        return active.error();
    if (!is_valid_vocabulary_id(name) || source_run.is_nil() || !valid_hint_text(hint))
        return hint_error(ErrorCode::InvalidArgument, "invalid skill hint");
    const auto context = skill_hint_context();
    if (!context)
        return context.error();
    const auto &binding = context.value();
    if (!hint_access_allowed(authorize, binding.scope, name, SkillHintOperation::Record))
        return hint_error(ErrorCode::PermissionDenied, "skill hint access denied");
    const auto published = skills.find(name);
    if (!published || published->status != SkillPublicationStatus::Published)
        return hint_error(ErrorCode::NotFound, "skill publication is unavailable");
    const auto &descriptor = published->descriptor.digest;
    const auto evidence = skill_hint_evidence(source_run, descriptor, binding.revision);
    if (!evidence)
        return evidence.error();

    if (auto active = check_hint_operation(operation); !active)
        return active.error();
    return store_skill_hint(*binding.memory, binding.scope, descriptor, source_run,
                            evidence.value(), hint);
}

Result<WorkflowRuntime::SkillHintRecordReport> WorkflowRuntime::record_settled_skill_hint_candidate(
    const SkillPublicationRegistry &skills, IEventStore &events, const SkillHintSource &source,
    std::string_view hint, const SkillHintAuthorizer &authorize,
    const OperationContext &operation) try {
    if (!authorize || !operation.deadline || operation.operation.is_nil() ||
        source.runtime.is_nil() || source.session.is_nil() || source.task.is_nil() ||
        source.event.is_nil() || source.sequence <= 1 || source.session != operation.session ||
        source.task != operation.task || !valid_hint_text(hint))
        return hint_error(ErrorCode::InvalidArgument, "invalid settled skill hint");
    if (const auto active = check_hint_operation(operation); !active)
        return active.error();

    const auto context = skill_hint_context();
    if (!context)
        return context.error();
    const auto &binding = context.value();
    if (const auto flushed = events.flush(Durability::ProcessCrash); !flushed)
        return flushed.error();
    const auto completion = read_skill_completion(events, source);
    if (!completion)
        return completion.error();
    const auto &evidence = completion.value();
    if (evidence.scope != canonical_json_digest(memory_scope_to_json(binding.scope)) ||
        !hint_access_allowed(authorize, binding.scope, evidence.skill, SkillHintOperation::Record))
        return hint_error(ErrorCode::PermissionDenied, "settled skill hint access denied");
    const auto settled = verify_skill_settlement(events, source.runtime, source.session,
                                                 source.task, evidence, source.sequence - 1);
    if (!settled)
        return settled.error();
    return store_settled_skill_hint(
        skills, binding,
        {source, evidence.run, evidence.skill, evidence.descriptor, evidence.settled}, hint,
        authorize, operation);
} catch (...) {
    return hint_error(ErrorCode::Internal, "settled skill hint operation failed");
}

Result<WorkflowRuntime::SkillHintPage> WorkflowRuntime::advance_settled_skill_hints(
    const SkillPublicationRegistry &skills, IEventStore &events, RuntimeId source_runtime,
    const OperationContext &operation, const SkillHintSourceAuthorizer &authorize,
    const SkillHintCandidateProvider &provide, SkillHintPageOptions options) try {
    if (!authorize || !provide || !operation.deadline || operation.operation.is_nil() ||
        source_runtime.is_nil() || operation.session.is_nil() || !operation.task.is_nil() ||
        options.limit == 0 || options.limit > kMaxSkillSourcePage)
        return hint_error(ErrorCode::InvalidArgument, "invalid skill hint page operation");
    if (const auto active = check_hint_operation(operation); !active)
        return active.error();
    const auto context = skill_hint_context();
    if (!context)
        return context.error();
    const auto &binding = context.value();
    if (options.expected_learning_revision &&
        binding.revision != *options.expected_learning_revision)
        return hint_error(ErrorCode::InvalidState, "settled skill hint binding changed");
    if (const auto flushed = events.flush(Durability::ProcessCrash); !flushed)
        return flushed.error();

    const auto scope = canonical_json_digest(memory_scope_to_json(binding.scope));
    const auto ledger = skill_cursor({source_runtime, operation.session}, scope);
    const auto cursor = ledger.read(events);
    if (!cursor)
        return cursor.error();
    if (options.through_sequence && cursor.value() > *options.through_sequence)
        return hint_error(ErrorCode::InvalidState, "skill source bound precedes its cursor");
    SkillHintPage result{.committed_through = cursor.value()};
    if (options.through_sequence == cursor.value())
        return result;

    EventSliceQuery query;
    query.session_id = operation.session;
    query.event_type = kSkillHintSourceEvent;
    query.after_sequence = cursor.value();
    query.through_sequence = options.through_sequence;
    query.limit = options.limit;
    query.byte_limit = options.limit * kMaxSkillSourceBytes;
    const auto slice = events.read_slice(query);
    if (!slice)
        return slice.error();
    const auto &page = slice.value();
    if (!memory_recording_detail::valid_source_page(query, page))
        return hint_error(ErrorCode::DataLoss, "skill hint source page is inconsistent");

    auto previous = cursor.value();
    for (const auto &event : page.events) {
        if (const auto active = check_hint_operation(operation); !active)
            return active.error();
        if (event.session_id != operation.session || event.session_sequence <= previous ||
            event.session_sequence > page.scanned_through ||
            event.payload.type != kSkillHintSourceEvent)
            return hint_error(ErrorCode::DataLoss, "skill hint source event is inconsistent");
        previous = event.session_sequence;
        if (event.runtime_id != source_runtime)
            continue;
        const auto completion = parse_skill_completion(event);
        if (!completion)
            return completion.error();
        const auto &fact = completion.value();
        if (fact.scope != scope)
            continue;
        const SkillHintSource source{source_runtime, operation.session, *event.task_id,
                                     event.session_sequence, event.event_id};
        const SkillHintAuthorizer allowed = [&](const MemoryScope &target, std::string_view skill,
                                                SkillHintOperation) {
            return authorize(source, target, skill);
        };
        if (!hint_access_allowed(allowed, binding.scope, fact.skill, SkillHintOperation::Record))
            return hint_error(ErrorCode::PermissionDenied, "settled skill hint access denied");
        const auto settled = verify_skill_settlement(events, source_runtime, operation.session,
                                                     source.task, fact, source.sequence - 1);
        if (!settled)
            return settled.error();
        const SettledSkillHintEvidence evidence{source, fact.run, fact.skill, fact.descriptor,
                                                fact.settled};
        if (!current_skill(skills, evidence)) {
            result.outcomes.push_back({source, SkillHintSourceDisposition::Obsolete});
            continue;
        }
        if (const auto current = check_skill_hint_binding(binding.revision); !current)
            return current.error();
        if (const auto active = check_hint_operation(operation); !active)
            return active.error();
        auto work = operation;
        work.task = source.task;
        const auto hint = provide(evidence, work);
        if (!hint)
            return hint.error();
        if (!hint.value()) {
            if (!hint_access_allowed(allowed, binding.scope, fact.skill,
                                     SkillHintOperation::Record))
                return hint_error(ErrorCode::PermissionDenied, "settled skill hint access denied");
            result.outcomes.push_back({source, SkillHintSourceDisposition::NoCandidate});
            continue;
        }
        auto report =
            store_settled_skill_hint(skills, binding, evidence, *hint.value(), allowed, work);
        if (!report)
            return report.error();
        const auto disposition = report.value().consolidation.entries.front().disposition;
        if (disposition == CandidateDisposition::RejectedConflict ||
            disposition == CandidateDisposition::PendingApproval)
            return hint_error(ErrorCode::InvalidState, "skill hint source write was not accepted");
        result.outcomes.push_back(
            {source, SkillHintSourceDisposition::Candidate, std::move(report).value()});
    }

    if (const auto current = check_skill_hint_binding(binding.revision); !current)
        return current.error();
    if (const auto active = check_hint_operation(operation); !active)
        return active.error();
    if (page.scanned_through > cursor.value()) {
        if (const auto saved = ledger.commit(events, page.scanned_through); !saved)
            return saved.error();
    }
    result.committed_through = page.scanned_through;
    result.more_pending = page.has_more;
    return result;
} catch (...) {
    return hint_error(ErrorCode::Internal, "skill hint page operation failed");
}

Result<WorkflowRuntime::PendingSkillHintPage>
WorkflowRuntime::pending_settled_skill_hints(IEventStore &events, const OperationContext &operation,
                                             const SkillHintSessionAuthorizer &authorize,
                                             SkillHintDiscoveryOptions options) const try {
    if (!authorize || !operation.deadline || operation.operation.is_nil() ||
        !operation.session.is_nil() || !operation.task.is_nil() || options.limit == 0 ||
        options.limit > kMaxSkillSourcePage)
        return hint_error(ErrorCode::InvalidArgument, "invalid skill hint discovery operation");
    if (const auto active = check_hint_operation(operation); !active)
        return active.error();
    const auto context = skill_hint_context();
    if (!context)
        return context.error();
    const auto &binding = context.value();
    if (options.expected_learning_revision &&
        binding.revision != *options.expected_learning_revision)
        return hint_error(ErrorCode::InvalidState, "settled skill hint binding changed");
    if (const auto durable = events.flush(Durability::ProcessCrash); !durable)
        return durable.error();

    const auto scope = canonical_json_digest(memory_scope_to_json(binding.scope));
    EventSliceQuery query;
    query.session_id = skill_directory(scope);
    query.event_type = kSkillHintDirectory;
    query.after_sequence = options.after_sequence;
    query.through_sequence = options.through_sequence;
    query.limit = options.limit;
    query.byte_limit = options.limit * kDirectoryEntryBytes;
    const auto read = events.read_slice(query);
    if (!read)
        return read.error();
    const auto &page = read.value();
    if (!memory_recording_detail::valid_source_page(query, page))
        return hint_error(ErrorCode::DataLoss, "skill hint directory page is inconsistent");

    PendingSkillHintPage result{page.snapshot_through, page.scanned_through, page.has_more};
    auto previous = query.after_sequence;
    for (const auto &event : page.events) {
        if (const auto active = check_hint_operation(operation); !active)
            return active.error();
        const auto session = SessionId::parse(event.payload.data);
        if (!session || session->is_nil() || event.runtime_id.is_nil() || event.task_id ||
            event.task_sequence || event.session_id != query.session_id ||
            event.session_sequence <= previous || event.session_sequence > page.scanned_through ||
            event.payload.type != kSkillHintDirectory ||
            event.payload.classification != EventClass::Critical)
            return hint_error(ErrorCode::DataLoss, "skill hint directory entry is invalid");
        const SkillHintRecoverySource source{event.runtime_id, *session};
        if (event.event_id != skill_directory_entry(query.session_id, source))
            return hint_error(ErrorCode::DataLoss, "skill hint directory entry does not match");
        previous = event.session_sequence;
        if (!skill_session_allowed(authorize, binding.scope, source))
            continue;
        const auto pending = pending_skill_window(events, source, scope);
        if (!pending)
            result.entries.push_back({source, 0, pending.error()});
        else if (pending.value() != 0)
            result.entries.push_back({source, pending.value()});
    }
    std::erase_if(result.entries, [&](const PendingSkillHintSource &entry) {
        return !skill_session_allowed(authorize, binding.scope, entry.source);
    });
    if (const auto active = check_hint_operation(operation); !active)
        return active.error();
    if (const auto current = check_skill_hint_binding(binding.revision); !current)
        return current.error();
    return result;
} catch (...) {
    return hint_error(ErrorCode::Internal, "skill hint session discovery failed");
}

Result<void> WorkflowRuntime::register_skill_hint_recovery_source(
    IEventStore &events, const SkillHintSource &source, const OperationContext &operation,
    const SkillHintSessionAuthorizer &authorize) const try {
    if (!authorize || !operation.deadline || operation.operation.is_nil() ||
        source.runtime.is_nil() || source.session.is_nil() || source.task.is_nil() ||
        source.event.is_nil() || source.sequence <= 1 || source.session != operation.session ||
        source.task != operation.task)
        return hint_error(ErrorCode::InvalidArgument, "invalid skill hint recovery source");
    if (const auto active = check_hint_operation(operation); !active)
        return active.error();
    const auto context = skill_hint_context();
    if (!context)
        return context.error();
    const auto &binding = context.value();
    const SkillHintRecoverySource recovery{source.runtime, source.session};
    if (!skill_session_allowed(authorize, binding.scope, recovery))
        return hint_error(ErrorCode::PermissionDenied, "skill hint session access denied");
    if (const auto durable = events.flush(Durability::ProcessCrash); !durable)
        return durable.error();
    const auto completion = read_skill_completion(events, source);
    if (!completion)
        return completion.error();
    const auto scope = canonical_json_digest(memory_scope_to_json(binding.scope));
    if (completion.value().scope != scope)
        return hint_error(ErrorCode::PermissionDenied, "skill hint learning scope does not match");
    const auto settled =
        verify_skill_settlement(events, source.runtime, source.session, source.task,
                                completion.value(), source.sequence - 1);
    if (!settled)
        return settled.error();
    if (!skill_session_allowed(authorize, binding.scope, recovery))
        return hint_error(ErrorCode::PermissionDenied, "skill hint session access denied");
    if (const auto current = check_skill_hint_binding(binding.revision); !current)
        return current.error();
    if (const auto active = check_hint_operation(operation); !active)
        return active.error();
    return register_skill_session(events, scope, recovery);
} catch (...) {
    return hint_error(ErrorCode::Internal, "skill hint session registration failed");
}

Result<MemoryMutationResult>
WorkflowRuntime::record_skill_hint(const SkillPublicationRegistry &skills, std::string_view name,
                                   const WorkflowRunId &source_run, std::string_view hint,
                                   const SkillHintAuthorizer &authorize) {
    const auto result = record_skill_hint_candidate(skills, name, source_run, hint, authorize,
                                                    make_control_context());
    if (!result)
        return result.error();
    const auto &entry = result.value().consolidation.entries.front();
    switch (entry.disposition) {
    case CandidateDisposition::Applied:
        return MemoryMutationResult{
            entry.idempotent_replay ? MemoryMutationType::Noop : MemoryMutationType::Add,
            result.value().record, entry.resulting_version, entry.idempotent_replay};
    case CandidateDisposition::RejectedForbidden:
    case CandidateDisposition::RejectedInjection:
        return hint_error(ErrorCode::SafetyRejected, "skill hint content was rejected");
    case CandidateDisposition::RejectedInvalid:
        return hint_error(ErrorCode::InvalidArgument,
                          "skill hint is invalid in this learning scope");
    case CandidateDisposition::PendingApproval:
    case CandidateDisposition::RejectedConflict:
        return hint_error(ErrorCode::InvalidState, "skill hint could not be stored");
    }
    return hint_error(ErrorCode::Internal, "unknown skill hint result");
}

Result<MemoryQueryResult>
WorkflowRuntime::recall_skill_hints(const SkillPublicationRegistry &skills, std::string_view name,
                                    const SkillHintAuthorizer &authorize,
                                    std::optional<Hash> expected_descriptor) const {
    if (!is_valid_vocabulary_id(name))
        return hint_error(ErrorCode::InvalidArgument, "invalid skill name");
    const auto context = skill_hint_context();
    if (!context)
        return context.error();
    const auto &binding = context.value();
    if (!hint_access_allowed(authorize, binding.scope, name, SkillHintOperation::Read))
        return hint_error(ErrorCode::PermissionDenied, "skill hint access denied");
    const auto published = skills.find(name);
    if (!published || published->status != SkillPublicationStatus::Published ||
        (expected_descriptor && published->descriptor.digest != *expected_descriptor))
        return MemoryQueryResult{};

    const auto &descriptor = published->descriptor.digest;
    MemoryQuery query;
    query.scopes = {binding.scope};
    query.kinds = std::vector{MemoryKind::SkillHint};
    query.labels = std::vector{hint_label(descriptor)};
    query.max_results = binding.limits.max_retrieval_results;
    query.token_budget = binding.limits.retrieval_token_budget;
    query.deadline = binding.limits.retrieval_deadline;
    auto recalled = binding.memory->query(query);
    if (!hint_access_allowed(authorize, binding.scope, name, SkillHintOperation::Read))
        return hint_error(ErrorCode::PermissionDenied, "skill hint access denied");
    {
        std::lock_guard lock(mutex_);
        if (shut_down_ || binding.revision != learning_revision_)
            return hint_error(ErrorCode::InvalidState, "skill hint learning context changed");
    }
    const auto current = skills.find(name);
    if (!current || current->status != SkillPublicationStatus::Published ||
        current->descriptor.digest != descriptor)
        return MemoryQueryResult{};
    if (!recalled)
        return recalled.error();
    const auto now = std::chrono::system_clock::now();
    if (recalled.value().records.size() > query.max_results ||
        recalled.value().tokens_estimate > query.token_budget ||
        !std::ranges::all_of(recalled.value().records, [&](const MemoryRecord &record) {
            return matches_hint(record, binding.scope, descriptor, now);
        }))
        return hint_error(ErrorCode::DataLoss, "skill hint query returned invalid data");
    return std::move(recalled).value();
}

} // namespace mira

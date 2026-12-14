#include "support/m36_support.hpp"
#include "support/test.hpp"

#include <mira/memory_recording_batch.hpp>
#include <mira/verified_fact.hpp>
#include <mira/world_fact.hpp>
#include <mira/world_fact_recovery_poller.hpp>

#include <sqlite3.h>

#include <atomic>
#include <thread>

namespace {
using namespace mira;
using namespace mira::testing;

Result<ConsolidationReport> write(MemoryAgentFixture &fixture, const MemoryRecord &record,
                                  bool model_assisted = false) {
    return fixture.executor
        .submit_auto([&] {
            MemoryCandidate candidate;
            candidate.proposed = record;
            candidate.evidence = record.provenance;
            candidate.model_assisted = model_assisted;
            return MemoryConsolidator{}.consolidate_candidates(*fixture.memory, {candidate},
                                                               record.scope, Timestamp::now());
        })
        .get();
}

bool reads(SqliteMemoryStore &memory, const WorldFactQuery &query, const MemoryRecord &record) {
    const auto lookup = memory.lookup_world_fact(query);
    return lookup && lookup.value().state == WorldFactState::Current && lookup.value().record &&
           memory_record_to_json(*lookup.value().record) == memory_record_to_json(record);
}

class NativeObservationLease final : public IVerifiedFactLease {
  public:
    Result<void> validate(const PublishedTaskFact &fact, const EventEnvelope &source,
                          const OperationContext &) override {
        const auto body = parse_json(source.payload.data);
        const auto *scale = body ? body.value().find("display_scale") : nullptr;
        if (!scale || !scale->is_string() || *scale->as_string() != fact.claim.value) {
            Error error;
            error.code = ErrorCode::InvalidObservation;
            return error;
        }
        return {};
    }
};

struct WorldRecordingAuthority final {
    bool allowed = true;
    bool cancel_on_validation = false;
    bool cancelled = false;
    unsigned entered = 0;
    unsigned released = 0;
};

class WorldRecordingLease final : public IWorldFactRecordingLease {
  public:
    explicit WorldRecordingLease(WorldRecordingAuthority &authority) : authority_(authority) {
        ++authority_.entered;
    }
    ~WorldRecordingLease() override { ++authority_.released; }

    Result<void> validate() override {
        if (!authority_.allowed)
            return make_memory_error(MemoryDomainCode::ScopeDenied, "fixture withdrew access");
        authority_.cancelled = authority_.cancel_on_validation;
        return {};
    }

  private:
    WorldRecordingAuthority &authority_;
};

class WorldCursorWriteFailure final : public IEventStore {
  public:
    explicit WorldCursorWriteFailure(IEventStore &source) : source_(source) {}

    Result<AppendReceipt> append(const AppendRequest &request) override {
        if (request.payload.type == "mira.memory-agent.world-source-cursor.v1") {
            Error error;
            error.code = ErrorCode::Unavailable;
            error.retryable = true;
            return error;
        }
        return source_.append(request);
    }
    Result<std::vector<AppendReceipt>>
    append_batch(std::span<const AppendRequest> requests) override {
        return source_.append_batch(requests);
    }
    Result<EventPage> read(const EventQuery &query) const override { return source_.read(query); }
    Result<EventSlicePage> read_slice(const EventSliceQuery &query) const override {
        return source_.read_slice(query);
    }
    Result<StoreRecoveryReport> recover(const RecoveryOptions &options) override {
        return source_.recover(options);
    }
    Result<void> flush(Durability durability) override { return source_.flush(durability); }

  private:
    IEventStore &source_;
};

int durable_world_source_pages(MemoryAgentFixture &fixture,
                               const WorldFactRecordingBinding &binding,
                               const OperationContext &context, WorldRecordingAuthority &authority,
                               const WorldFactRecordingLeaseAcquirer &acquire,
                               const WorldFactSource &first, SessionSequence legacy,
                               const WorldFactSource &last) {
    const auto advance = [&](IEventStore &events, const WorldFactRecordingBinding &target,
                             std::size_t limit) {
        auto operation = context;
        operation.operation = OperationId::generate();
        operation.deadline = std::chrono::steady_clock::now() + 3s;
        return fixture.executor
            .submit_auto([&] {
                return advance_verified_world_facts(*fixture.memory, events, target, operation,
                                                    acquire, {limit, last.sequence});
            })
            .get();
    };
    auto independent = binding;
    independent.property.entity = Id128::generate();
    const auto page = advance(*fixture.events, independent, 1);
    MIRA_CHECK(page && page.value().committed_through == first.sequence &&
               page.value().more_pending && page.value().outcomes.size() == 1 &&
               page.value().outcomes.front().source.event == first.event);

    fixture.events = std::make_shared<FileEventStore>(fixture.root / "events");
    const auto skipped = advance(*fixture.events, independent, 1);
    MIRA_CHECK(skipped && skipped.value().committed_through == legacy &&
               skipped.value().more_pending && skipped.value().outcomes.empty());
    authority.allowed = false;
    const auto denied = advance(*fixture.events, independent, 1);
    MIRA_CHECK(!denied && denied.error().code == ErrorCode::PermissionDenied);
    authority.allowed = true;
    authority.cancel_on_validation = true;
    const auto cancelled = advance(*fixture.events, independent, 1);
    MIRA_CHECK(!cancelled && cancelled.error().code == ErrorCode::Cancelled);
    authority.cancel_on_validation = false;
    authority.cancelled = false;

    const auto advance_without_receipt = [&](const WorldFactRecordingBinding &target,
                                             std::size_t limit) {
        WorldCursorWriteFailure stopped(*fixture.events);
        return advance(stopped, target, limit);
    };
    const auto interrupted = advance_without_receipt(independent, 1);
    MIRA_CHECK(!interrupted && interrupted.error().code == ErrorCode::Unavailable);
    const WorldFactQuery query{independent.world_scope, independent.property, {}, {}};
    const auto before_replay = fixture.memory->lookup_world_fact(query);
    MIRA_CHECK(before_replay && before_replay.value().record &&
               before_replay.value().record->provenance == std::vector{last.event});

    fixture.events = std::make_shared<FileEventStore>(fixture.root / "events");
    MIRA_CHECK(fixture.memory->close());
    SqliteMemoryStoreOptions options;
    options.path = fixture.root / "memory.db";
    auto reopened = SqliteMemoryStore::open(fixture.executor, options);
    MIRA_CHECK(reopened);
    fixture.memory = std::move(reopened).value();
    const auto resumed = advance(*fixture.events, independent, 1);
    MIRA_CHECK(resumed && resumed.value().committed_through == last.sequence &&
               !resumed.value().more_pending && resumed.value().outcomes.size() == 1 &&
               resumed.value().outcomes.front().source.event == last.event &&
               resumed.value().outcomes.front().report.entries.front().idempotent_replay);
    const auto after_replay = advance(*fixture.events, independent, 1);
    MIRA_CHECK(after_replay && after_replay.value().committed_through == last.sequence &&
               after_replay.value().outcomes.empty());
    MIRA_CHECK(reads(*fixture.memory, query, *before_replay.value().record));

    auto erased_binding = independent;
    erased_binding.world_scope = {MemoryScopeKind::WorldEnvironment, Id128::generate().to_string(),
                                  independent.world_scope.tenant_id};
    const auto before_erasure = advance_without_receipt(erased_binding, 32);
    MIRA_CHECK(!before_erasure && before_erasure.error().code == ErrorCode::Unavailable);
    ErasureRequest erase;
    erase.scope = erased_binding.world_scope;
    erase.reason = "test source revoked before recovery";
    MIRA_CHECK(fixture.memory->erase(erase));
    authority.allowed = false;
    const auto withheld = advance(*fixture.events, erased_binding, 32);
    MIRA_CHECK(!withheld && withheld.error().code == ErrorCode::PermissionDenied);
    authority.allowed = true;
    const auto absent = fixture.memory->lookup_world_fact(
        {erased_binding.world_scope, erased_binding.property, {}, {}});
    MIRA_CHECK(absent && absent.value().state == WorldFactState::Missing);
    return 0;
}

int consume_world_session(MemoryAgentFixture &fixture, const WorldFactRecordingBinding &binding,
                          const OperationContext &first_task, const WorldFactSource &first,
                          VerifiedFactClaim other,
                          const VerifiedFactLeaseAcquirer &publish_authority) {
    auto next_task = make_control_context();
    next_task.session = first_task.session;
    next_task.task = TaskId::generate();
    next_task.task_epoch = first_task.task_epoch + 2;
    other.task = next_task.task;
    other.task_epoch = next_task.task_epoch;
    other.publication_id = EventId::generate();
    other.evidence_event = EventId::generate();
    other.value = "175%";
    const auto observation = canonical_json_string(
        JsonValue::Object{{"observation_id", ObservationId::generate().to_string()},
                          {"observed_at", wall_nanos(Timestamp::now())},
                          {"task_epoch", static_cast<std::int64_t>(other.task_epoch)},
                          {"environment_epoch", static_cast<std::int64_t>(other.environment_epoch)},
                          {"display_scale", other.value}});
    other.evidence_digest = digest_string(observation);
    other.valid_from = Timestamp::now().wall;
    other.valid_until = other.valid_from + 1h;
    const auto last =
        fixture.executor
            .submit_auto([&]() -> Result<AppendReceipt> {
                if (auto saved = fixture.events->append({other.evidence_event,
                                                         binding.runtime,
                                                         next_task.session,
                                                         next_task.task,
                                                         {"ObservationRecorded", observation}});
                    !saved)
                    return saved.error();
                return VerifiedFactPublisher{binding.runtime, next_task.session,
                                             binding.verified_scope, fixture.events,
                                             publish_authority}
                    .publish(other, next_task);
            })
            .get();
    MIRA_CHECK(last);

    bool allow_next_task = false;
    WorldRecordingAuthority authority;
    const WorldFactRecordingLeaseAcquirer acquire = [&](const WorldFactRecordingBinding &,
                                                        const WorldFactSource &source,
                                                        const OperationContext &operation)
        -> Result<std::unique_ptr<IWorldFactRecordingLease>> {
        const bool next = source.event == other.publication_id;
        const auto &expected = next ? next_task : first_task;
        if ((next && !allow_next_task) || operation.session != expected.session ||
            operation.task != expected.task || operation.task_epoch != expected.task_epoch)
            return make_memory_error(MemoryDomainCode::ScopeDenied,
                                     "task source was not authorized");
        return std::unique_ptr<IWorldFactRecordingLease>{
            std::make_unique<WorldRecordingLease>(authority)};
    };
    const auto advance = [&](std::size_t limit) {
        auto session = make_control_context();
        session.session = first_task.session;
        session.deadline = session.started_at.monotonic + 3s;
        return fixture.executor
            .submit_auto([&] {
                return advance_verified_world_session_facts(*fixture.memory, *fixture.events,
                                                            binding, session, acquire,
                                                            {limit, last.value().session_sequence});
            })
            .get();
    };
    const auto page = advance(1);
    MIRA_CHECK(
        page && page.value().more_pending && page.value().committed_through == first.sequence &&
        page.value().outcomes.size() == 1 && page.value().outcomes[0].source.event == first.event &&
        page.value().outcomes[0].report.entries[0].idempotent_replay);
    const auto denied = advance(32);
    MIRA_CHECK(!denied && denied.error().code == ErrorCode::PermissionDenied);
    fixture.events = std::make_shared<FileEventStore>(fixture.root / "events");
    allow_next_task = true;
    const auto resumed = advance(32);
    MIRA_CHECK(resumed && !resumed.value().more_pending && !resumed.value().outcomes.empty() &&
               resumed.value().outcomes.back().source.event == other.publication_id &&
               resumed.value().committed_through == last.value().session_sequence);
    const auto current =
        fixture.memory->lookup_world_fact({binding.world_scope, binding.property, {}, {}});
    MIRA_CHECK(current && current.value().record &&
               current.value().record->provenance == std::vector{other.publication_id});
    fixture.events = std::make_shared<FileEventStore>(fixture.root / "events");
    const auto replay = advance(32);
    MIRA_CHECK(replay && replay.value().outcomes.empty() &&
               replay.value().committed_through == last.value().session_sequence);
    return 0;
}

int world_poller_lifecycle() {
    MemoryAgentFixture fixture;
    const auto tenant = fixture.principal.tenant_id;
    const WorldFactRecordingBinding binding{
        fixture.runtime,
        {MemoryScopeKind::Environment, "test-display", tenant.to_string()},
        "screen.display_scale",
        world_environment_scope(tenant, Id128::generate()).value(),
        {Id128::generate(), "display_scale"}};
    const auto session = SessionId::generate();
    const WorldFactRecordingLeaseAcquirer acquire =
        [](const auto &, const auto &,
           const auto &) -> Result<std::unique_ptr<IWorldFactRecordingLease>> {
        return make_memory_error(MemoryDomainCode::ScopeDenied, "no sources are authorized");
    };
    const auto start = [&](kairo::Executor &executor, WorldFactSessionAuthorizer authorize,
                           WorldFactRecoveryObserver observe = {},
                           std::chrono::milliseconds timeout = 2s) {
        return WorldFactRecoveryPoller::start(
            executor, *fixture.memory, *fixture.events, session, binding, std::move(authorize),
            acquire, std::move(observe), {.interval = 5ms, .scan_timeout = timeout});
    };
    const auto allow = [](const OperationContext &) -> Result<void> { return {}; };
    kairo::Executor unstarted;
    const auto rejected = start(unstarted, allow);
    MIRA_CHECK(!rejected && rejected.error().code == ErrorCode::InvalidState);

    std::promise<void> saw_deadline;
    auto expired = saw_deadline.get_future();
    bool reported = false;
    auto timeout = start(
        fixture.executor,
        [](const OperationContext &operation) -> Result<void> {
            std::this_thread::sleep_until(*operation.deadline);
            return {};
        },
        [&](const Result<WorldFactRecordingPage> &page) {
            if (!reported && !page && page.error().code == ErrorCode::DeadlineExceeded) {
                reported = true;
                saw_deadline.set_value();
            }
        },
        20ms);
    MIRA_CHECK(timeout && expired.wait_for(2s) == std::future_status::ready);
    MIRA_CHECK(timeout.value()->close() && timeout.value()->status().failures > 0);

    std::promise<void> entered, release;
    auto awaiting = entered.get_future();
    auto allow_return = release.get_future();
    std::atomic<bool> saw_cancel{false};
    auto draining = start(
        fixture.executor,
        [&](const OperationContext &operation) -> Result<void> {
            entered.set_value();
            (void)allow_return.wait_for(2s);
            saw_cancel = operation.cancelled();
            return {};
        },
        [](const Result<WorldFactRecordingPage> &) {
            throw std::runtime_error("test observer failure");
        });
    MIRA_CHECK(draining && awaiting.wait_for(2s) == std::future_status::ready);
    const auto early = draining.value()->close(0ms);
    release.set_value();
    MIRA_CHECK(!early && early.error().code == ErrorCode::DeadlineExceeded);
    MIRA_CHECK(draining.value()->close() && saw_cancel && !draining.value()->status().running);
    MIRA_CHECK(draining.value()->status().failures == 2 &&
               draining.value()->status().last_error->code == ErrorCode::Internal);
    return 0;
}

int records_committed_verification() {
    MemoryAgentFixture fixture;
    const auto work = fixture.binding();
    const auto tenant = fixture.principal.tenant_id;
    const auto environment = Id128::generate();
    const WorldFactRecordingBinding binding{
        fixture.runtime,
        {MemoryScopeKind::Environment, "test-display", tenant.to_string()},
        "screen.display_scale",
        world_environment_scope(tenant, environment).value(),
        {Id128::generate(), "display_scale"}};

    auto context = make_control_context();
    context.session = work.work.session_id;
    context.task = work.work.task_id;
    context.task_epoch = work.work.task_epoch;
    VerifiedFactClaim claim;
    claim.publication_id = EventId::generate();
    claim.task = context.task;
    claim.task_epoch = context.task_epoch;
    claim.environment_epoch = work.environment_epoch;
    claim.key = binding.verified_key;
    claim.value = "125%";
    claim.verifier = "fixture.display";
    claim.evidence_event = EventId::generate();
    const auto observation = canonical_json_string(
        JsonValue::Object{{"observation_id", ObservationId::generate().to_string()},
                          {"observed_at", wall_nanos(Timestamp::now())},
                          {"task_epoch", static_cast<std::int64_t>(claim.task_epoch)},
                          {"environment_epoch", static_cast<std::int64_t>(claim.environment_epoch)},
                          {"display_scale", claim.value}});
    const auto observed = fixture.events->append({claim.evidence_event,
                                                  fixture.runtime,
                                                  context.session,
                                                  context.task,
                                                  {"ObservationRecorded", observation}});
    MIRA_CHECK(observed);
    claim.evidence_digest = digest_string(observation);
    claim.valid_from = Timestamp::now().wall;
    claim.valid_until = claim.valid_from + 1h;
    const auto publish =
        [](const PublishedTaskFact &, const EventEnvelope &,
           const OperationContext &) -> Result<std::unique_ptr<IVerifiedFactLease>> {
        return std::unique_ptr<IVerifiedFactLease>{std::make_unique<NativeObservationLease>()};
    };
    const auto publish_claim = [&](const VerifiedFactClaim &verified) {
        return fixture.executor
            .submit_auto([&] {
                return VerifiedFactPublisher{fixture.runtime, context.session,
                                             binding.verified_scope, fixture.events, publish}
                    .publish(verified, context);
            })
            .get();
    };
    const auto published = publish_claim(claim);
    MIRA_CHECK(published);
    const WorldFactSource source{published.value().session_sequence, published.value().event_id};

    WorldRecordingAuthority authority;
    context.cancellation_requested = [&] { return authority.cancelled; };
    const WorldFactRecordingLeaseAcquirer acquire =
        [&](const WorldFactRecordingBinding &, const WorldFactSource &,
            const OperationContext &) -> Result<std::unique_ptr<IWorldFactRecordingLease>> {
        return std::unique_ptr<IWorldFactRecordingLease>{
            std::make_unique<WorldRecordingLease>(authority)};
    };
    const auto record = [&](const WorldFactRecordingBinding &target, const WorldFactSource &event) {
        return fixture.executor
            .submit_auto([&] {
                return record_verified_world_fact(*fixture.memory, *fixture.events, target, event,
                                                  context, acquire);
            })
            .get();
    };

    auto foreign = binding;
    foreign.world_scope = world_environment_scope(TenantId::generate(), environment).value();
    MIRA_CHECK(!record(foreign, source) && authority.entered == 0);
    auto wrong_key = binding;
    wrong_key.verified_key = "screen.rotation";
    MIRA_CHECK(!record(wrong_key, source));
    auto wrong_scope = binding;
    wrong_scope.verified_scope.subject_id = "unrelated-display";
    MIRA_CHECK(!record(wrong_scope, source));
    wrong_scope.verified_scope.kind = MemoryScopeKind::User;
    MIRA_CHECK(!record(wrong_scope, source));
    MIRA_CHECK(!record(binding, {source.sequence, EventId::generate()}));
    MIRA_CHECK(!record(binding, {observed.value().session_sequence, claim.evidence_event}));
    ++context.task_epoch;
    MIRA_CHECK(!record(binding, source));
    --context.task_epoch;
    context.deadline = context.started_at.monotonic;
    auto expired = record(binding, source);
    MIRA_CHECK(!expired && expired.error().code == ErrorCode::DeadlineExceeded);
    context.deadline.reset();

    authority.cancel_on_validation = true;
    const auto stopped = record(binding, source);
    MIRA_CHECK(!stopped && stopped.error().code == ErrorCode::Cancelled);
    authority.cancel_on_validation = false;
    authority.cancelled = false;
    const WorldFactQuery query{binding.world_scope, binding.property, {}, {}};
    MIRA_CHECK(fixture.memory->lookup_world_fact(query).value().state == WorldFactState::Missing);

    MemoryRecordingOwners owners{*fixture.events};
    owners.world_memory = fixture.memory.get();
    owners.acquire_world = acquire;
    const std::vector<MemoryRecordingCandidate> candidates{
        WorldFactRecordingCandidate{binding, source}};
    const auto batch =
        fixture.executor
            .submit_auto([&] { return record_memory_batch(owners, candidates, context); })
            .get();
    MIRA_CHECK(batch && batch.value().outcomes.size() == 1 &&
               batch.value().report.totals(MemoryRecordingSystem::World).applied == 1);
    const auto &applied = std::get<Result<ConsolidationReport>>(batch.value().outcomes.front());
    MIRA_CHECK(applied && applied.value().count_of(CandidateDisposition::Applied) == 1 &&
               !applied.value().entries.front().idempotent_replay);
    const auto current = fixture.memory->lookup_world_fact(query);
    MIRA_CHECK(current && current.value().record &&
               current.value().record->statement == claim.value &&
               current.value().record->kind == MemoryKind::EnvironmentFact &&
               current.value().record->verification == MemoryVerification::Observed &&
               current.value().record->provenance == std::vector<EventId>{claim.publication_id});

    const auto &fact = *current.value().record;
    const auto confirm = [&](const WorldFactRecordingBinding &owner, const WorldFactSource &proof,
                             const WorldFactImportanceTarget &target) {
        return fixture.executor
            .submit_auto([&] {
                return confirm_verified_world_importance(*fixture.memory, *fixture.events, owner,
                                                         proof, target, context, acquire);
            })
            .get();
    };
    const WorldFactImportanceTarget target{fact.id, fact.version, 0.8};
    const auto unknown = fixture.memory->memory_value(fact.scope, fact.id, fact.version);
    MIRA_CHECK(unknown && unknown.value() && !unknown.value()->importance &&
               unknown.value()->usage.use_count == 0);
    MIRA_CHECK(
        !confirm(binding, {observed.value().session_sequence, claim.evidence_event}, target));
    MIRA_CHECK(!confirm(wrong_key, source, target));
    MIRA_CHECK(!confirm(binding, source, {fact.id, fact.version + 1, target.importance}));
    MIRA_CHECK(!confirm(binding, source, {fact.id, fact.version, 2.0}));
    auto wrong_property = binding;
    wrong_property.property.property = "display_rotation";
    MIRA_CHECK(!confirm(wrong_property, source, target));
    auto unrelated = binding;
    unrelated.world_scope = world_environment_scope(tenant, Id128::generate()).value();
    MIRA_CHECK(!confirm(unrelated, source, target));
    MIRA_CHECK(!fixture.memory->memory_value(unrelated.world_scope, fact.id, fact.version).value());
    authority.cancel_on_validation = true;
    const auto cancelled = confirm(binding, source, target);
    MIRA_CHECK(!cancelled && cancelled.error().code == ErrorCode::Cancelled);
    authority.cancel_on_validation = false;
    authority.cancelled = false;

    fixture.events = std::make_shared<FileEventStore>(fixture.root / "events");
    MIRA_CHECK(fixture.memory->close());
    SqliteMemoryStoreOptions options;
    options.path = fixture.root / "memory.db";
    options.operation_timeout = 100ms;
    auto reopened = SqliteMemoryStore::open(fixture.executor, options);
    MIRA_CHECK(reopened);
    fixture.memory = std::move(reopened).value();
    const auto replay = record(binding, source);
    MIRA_CHECK(replay && replay.value().entries.front().idempotent_replay &&
               reads(*fixture.memory, query, fact));

    fixture.memory->set_worker_paused(true);
    const auto timeout = confirm(binding, source, target);
    fixture.memory->set_worker_paused(false);
    MIRA_CHECK(!timeout && timeout.error().code == ErrorCode::DeadlineExceeded);
    MIRA_CHECK(
        !fixture.memory->memory_value(fact.scope, fact.id, fact.version).value()->importance);
    std::promise<void> writer_entered;
    std::promise<void> release_writer;
    auto writer_entered_future = writer_entered.get_future();
    auto release_writer_future = release_writer.get_future();
    auto in_flight = fixture.executor.submit_auto([&] {
        auto pinned = context;
        pinned.cancellation_requested = [&, caller = std::this_thread::get_id()] {
            if (std::this_thread::get_id() == caller)
                return false;
            writer_entered.set_value();
            (void)release_writer_future.wait_for(5s);
            return true;
        };
        return confirm_verified_world_importance(*fixture.memory, *fixture.events, binding, source,
                                                 target, pinned, acquire);
    });
    const auto entered = writer_entered_future.wait_for(2s);
    const auto before_release = in_flight.wait_for(options.operation_timeout + 50ms);
    release_writer.set_value();
    const auto rolled_back = in_flight.get();
    MIRA_CHECK(entered == std::future_status::ready &&
               before_release == std::future_status::timeout && !rolled_back &&
               rolled_back.error().code == ErrorCode::Cancelled);
    MIRA_CHECK(
        !fixture.memory->memory_value(fact.scope, fact.id, fact.version).value()->importance);

    const auto written = confirm(binding, source, target);
    MIRA_CHECK(written && !written.value().idempotent_replay);
    MIRA_CHECK(fixture.memory->close());
    reopened = SqliteMemoryStore::open(fixture.executor, options);
    MIRA_CHECK(reopened);
    fixture.memory = std::move(reopened).value();
    const auto confirmation_replay = confirm(binding, source, target);
    MIRA_CHECK(confirmation_replay && confirmation_replay.value().idempotent_replay);
    const auto conflict = confirm(binding, source, {fact.id, fact.version, 0.2});
    MIRA_CHECK(!conflict && conflict.error().code == ErrorCode::AlreadyExists);
    const MemoryUseReceipt use{ModelRequestId::generate(),
                               ModelRequestId::generate(),
                               context.task,
                               digest_string("selected observation"),
                               Timestamp::now().wall,
                               {{memory_erasure_scope_digest(fact.scope), fact.id, fact.version}}};
    MIRA_CHECK(fixture.memory->record_memory_use(use).value().recorded == 1);
    const auto signals = fixture.memory->memory_value(fact.scope, fact.id, fact.version);
    MIRA_CHECK(signals && signals.value() && signals.value()->importance &&
               signals.value()->importance->value == target.importance &&
               signals.value()->importance->evidence == source.event &&
               signals.value()->usage.use_count == 1 &&
               signals.value()->usage.last_used == use.used_at &&
               reads(*fixture.memory, query, fact));

    const auto legacy = fixture.events->append(
        {EventId::generate(),
         fixture.runtime,
         context.session,
         context.task,
         {"TaskFactVerified", R"({"key":"screen.display_scale","value":"legacy"})"}});
    MIRA_CHECK(legacy);
    auto next_claim = claim;
    next_claim.publication_id = EventId::generate();
    const auto next_publication = publish_claim(next_claim);
    MIRA_CHECK(next_publication);
    const WorldFactSource next_source{next_publication.value().session_sequence,
                                      next_publication.value().event_id};
    MIRA_CHECK(record(binding, next_source));
    const auto newest = fixture.memory->lookup_world_fact(query);
    MIRA_CHECK(newest && newest.value().record && newest.value().record->id != fact.id);
    const auto &new_fact = *newest.value().record;
    const WorldFactImportanceTarget new_target{new_fact.id, new_fact.version, 0.0};
    MIRA_CHECK(!confirm(binding, source, new_target));
    const auto unconfirmed =
        fixture.memory->memory_value(new_fact.scope, new_fact.id, new_fact.version);
    MIRA_CHECK(unconfirmed && unconfirmed.value() && !unconfirmed.value()->importance);
    MIRA_CHECK(confirm(binding, next_source, new_target));
    const auto zero = fixture.memory->memory_value(new_fact.scope, new_fact.id, new_fact.version);
    MIRA_CHECK(zero && zero.value() && zero.value()->importance &&
               zero.value()->importance->value == 0.0);

    auto late = next_claim;
    late.publication_id = EventId::generate();
    MIRA_CHECK(publish_claim(late));
    MIRA_CHECK(durable_world_source_pages(fixture, binding, context, authority, acquire, source,
                                          legacy.value().session_sequence, next_source) == 0);
    MIRA_CHECK(consume_world_session(fixture, binding, context, source, next_claim, publish) == 0);

    authority.allowed = false;
    ErasureRequest erase;
    erase.scope = binding.world_scope;
    erase.reason = "test source retired";
    const auto erased = fixture.memory->erase(erase);
    MIRA_CHECK(erased && erased.value().status == ErasureStatus::Complete);
    MIRA_CHECK(!record(binding, source) && authority.entered == authority.released);
    MIRA_CHECK(!confirm(binding, next_source, new_target));
    MIRA_CHECK(fixture.memory->lookup_world_fact(query).value().state == WorldFactState::Missing);
    MIRA_CHECK(fixture.memory->close());
    sqlite3 *raw = nullptr;
    const int opened =
        sqlite3_open_v2(options.path.string().c_str(), &raw, SQLITE_OPEN_READONLY, nullptr);
    const std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db(raw, sqlite3_close);
    MIRA_CHECK(opened == SQLITE_OK);
    sqlite3_stmt *row = nullptr;
    const int prepared = sqlite3_prepare_v2(
        db.get(), "SELECT count(*) FROM memory_confirmed_importance", -1, &row, nullptr);
    const std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> stmt(row, sqlite3_finalize);
    MIRA_CHECK(prepared == SQLITE_OK && sqlite3_step(stmt.get()) == SQLITE_ROW &&
               sqlite3_column_int(stmt.get(), 0) == 0);
    return 0;
}

int exact_scope_and_freshness() {
    MemoryAgentFixture fixture;
    const auto tenant = fixture.principal.tenant_id;
    const auto room = Id128::generate();
    const auto app = Id128::generate();
    const auto entity = Id128::generate();
    const WorldProperty property{entity, "display_scale"};
    const auto environment = world_environment_scope(tenant, room).value();
    const auto other_environment = world_environment_scope(tenant, Id128::generate()).value();
    const auto application = world_application_scope(tenant, room, app).value();
    const auto other_app = world_application_scope(tenant, room, Id128::generate()).value();
    const auto foreign = world_application_scope(TenantId::generate(), room, app).value();
    const auto now = std::chrono::system_clock::now();
    const auto event = EventId::generate();
    const auto old = make_world_observation(environment, property, "100%", event,
                                            {now - 4h, now + 4h}, now - 3h);
    const auto expired = make_world_observation(environment, property, "125%", EventId::generate(),
                                                {now - 2h, now - 1h}, now - 90min);
    const auto delayed = make_world_observation(environment, property, "110%", EventId::generate(),
                                                {now - 3h, now + 4h}, now - 20min);
    const auto legacy_remote = make_world_observation(other_environment, property, "200%", event,
                                                      {now - 1h, now + 1h}, now - 1h);
    const auto local_app = make_world_observation(application, property, "150%", event,
                                                  {now - 1h, now + 1h}, now - 1h);
    const auto remote_app =
        make_world_observation(other_app, property, "175%", event, {now - 1h, now + 1h}, now - 1h);
    const auto remote_tenant =
        make_world_observation(foreign, property, "300%", event, {now - 1h, now + 1h}, now - 1h);
    for (const auto *record :
         {&old, &expired, &delayed, &legacy_remote, &local_app, &remote_app, &remote_tenant}) {
        MIRA_CHECK(*record);
        const auto written = write(fixture, record->value());
        MIRA_CHECK(written && written.value().count_of(CandidateDisposition::Applied) == 1);
    }
    MIRA_CHECK(old.value().id != legacy_remote.value().id &&
               local_app.value().id != remote_tenant.value().id);

    WorldFactQuery query{environment, property, {}, {}};
    auto stale = fixture.memory->lookup_world_fact(query);
    MIRA_CHECK(stale && stale.value().state == WorldFactState::Expired &&
               stale.value().requires_observation() && !stale.value().record);
    query.as_of_valid = now - 90min;
    MIRA_CHECK(reads(*fixture.memory, query, expired.value()));
    query.as_of_recorded = now - 100min;
    MIRA_CHECK(reads(*fixture.memory, query, old.value()));
    query.as_of_recorded.reset();
    query.as_of_valid = expired.value().validity.valid_until;
    MIRA_CHECK(fixture.memory->lookup_world_fact(query).value().state == WorldFactState::Expired);
    query.as_of_valid.reset();
    query.property.property = "color_scheme";
    MIRA_CHECK(fixture.memory->lookup_world_fact(query).value().state == WorldFactState::Missing);
    query.property = property;
    query.property.entity = Id128::generate();
    MIRA_CHECK(fixture.memory->lookup_world_fact(query).value().state == WorldFactState::Missing);
    query.property = property;
    for (const auto *record : {&legacy_remote, &local_app, &remote_app, &remote_tenant}) {
        query.scope = record->value().scope;
        MIRA_CHECK(reads(*fixture.memory, query, record->value()));
    }

    const auto refreshed = make_world_observation(
        environment, property, "125%", EventId::generate(), {now - 10min, now + 2h}, now - 5min);
    MIRA_CHECK(refreshed &&
               write(fixture, refreshed.value()).value().count_of(CandidateDisposition::Applied) ==
                   1);
    query.scope = environment;
    MIRA_CHECK(reads(*fixture.memory, query, refreshed.value()));
    const auto confirmed = write(fixture, refreshed.value());
    MIRA_CHECK(confirmed && confirmed.value().entries.front().idempotent_replay);
    auto conflicting = refreshed.value();
    conflicting.statement = "130%";
    auto rejection = write(fixture, conflicting);
    MIRA_CHECK(rejection &&
               rejection.value().count_of(CandidateDisposition::RejectedConflict) == 1);

    MIRA_CHECK(fixture.memory->close());
    SqliteMemoryStoreOptions options;
    options.path = fixture.root / "memory.db";
    auto reopened = SqliteMemoryStore::open(fixture.executor, options);
    MIRA_CHECK(reopened);
    fixture.memory = std::move(reopened).value();
    MIRA_CHECK(reads(*fixture.memory, query, refreshed.value()));

    ErasureRequest erase;
    erase.scope = environment;
    erase.reason = "fixture world erasure";
    const auto erased = fixture.memory->erase(erase);
    MIRA_CHECK(erased && erased.value().status == ErasureStatus::Complete &&
               erased.value().counts.records_removed == 4);
    query.as_of_valid = now - 90min;
    MIRA_CHECK(fixture.memory->lookup_world_fact(query).value().state == WorldFactState::Missing);
    query.as_of_valid.reset();
    query.scope = application;
    MIRA_CHECK(reads(*fixture.memory, query, local_app.value()));
    return 0;
}

int ambiguous_and_untrusted_observation() {
    MemoryAgentFixture fixture;
    const auto scope =
        world_environment_scope(fixture.principal.tenant_id, Id128::generate()).value();
    const WorldProperty property{Id128::generate(), "orientation"};
    const auto now = std::chrono::system_clock::now();
    const auto build = [&](std::string value, ValidityInterval validity = {}) {
        if (validity.valid_from == std::chrono::system_clock::time_point{})
            validity = {now - 1h, now + 1h};
        return make_world_observation(scope, property, std::move(value), EventId::generate(),
                                      validity, now);
    };
    MIRA_CHECK(!build("Portrait", {now - 1h, {}}));
    const auto fact = build("Portrait");
    const auto tie = build("Landscape");
    MIRA_CHECK(fact && tie);
    auto untrusted = write(fixture, fact.value(), true);
    MIRA_CHECK(untrusted && untrusted.value().count_of(CandidateDisposition::RejectedInvalid) == 1);
    auto unsafe = build(default_forbidden_content_markers().front());
    MIRA_CHECK(
        unsafe &&
        write(fixture, unsafe.value()).value().count_of(CandidateDisposition::RejectedForbidden) ==
            1);
    MIRA_CHECK(write(fixture, fact.value()).value().count_of(CandidateDisposition::Applied) == 1);
    MIRA_CHECK(write(fixture, tie.value()).value().count_of(CandidateDisposition::Applied) == 1);
    auto conflict = fixture.memory->lookup_world_fact({scope, property, {}, {}});
    MIRA_CHECK(conflict && conflict.value().state == WorldFactState::Ambiguous &&
               conflict.value().requires_observation() && !conflict.value().record);

    MemoryQuery raw;
    raw.scopes = {scope};
    MIRA_CHECK(!fixture.memory->query(raw));
    fixture.start();
    auto binding = fixture.binding();
    binding.scopes = {scope};
    MIRA_CHECK(!fixture.service->bind(binding));
    return 0;
}
} // namespace

int main() try {
    if (const int result = world_poller_lifecycle(); result != 0)
        return result;
    if (const int result = exact_scope_and_freshness(); result != 0)
        return result;
    if (const int result = ambiguous_and_untrusted_observation(); result != 0)
        return result;
    return records_committed_verification();
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
} catch (...) {
    std::cerr << "world fact test raised an unknown exception\n";
    return 1;
}

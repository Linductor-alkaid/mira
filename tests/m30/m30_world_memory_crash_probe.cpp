#include "support/test.hpp"

#include <mira/json.hpp>
#include <mira/sqlite_memory_store.hpp>
#include <mira/verified_fact.hpp>
#include <mira/world_fact_recording.hpp>
#include <mira/world_fact_recovery_poller.hpp>

#include <kairo/executor.hpp>

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <map>

namespace {
using namespace mira;
using namespace std::chrono_literals;

constexpr std::string_view kCursor = "mira.memory-agent.world-source-cursor.v1";
constexpr std::string_view kSealed = "WorldProbeSourceSealed";
constexpr std::string_view kRevoked = "WorldProbeSourceRevoked";
constexpr std::array<const char *, 4> kValues{"100%", "125%", "150%", "200%"};

enum class Boundary { MiddleOfPage, BeforeCursor, AfterCursor, AfterErasure };

Id128 fixture_id(std::uint8_t discriminator) { return Id128{Id128::Bytes{discriminator}}; }

EventId publication(std::size_t index) {
    return EventId{fixture_id(static_cast<std::uint8_t>(10 + index))};
}

WorldFactRecordingBinding world_binding() {
    const TenantId tenant{fixture_id(1)};
    return {RuntimeId{fixture_id(2)},
            {MemoryScopeKind::Environment, "test-display", tenant.to_string()},
            "screen.display_scale",
            world_environment_scope(tenant, fixture_id(3)).value(),
            {fixture_id(4), "display_scale"}};
}

OperationContext operation() {
    auto context = make_control_context();
    context.session = SessionId{fixture_id(5)};
    context.task = TaskId{fixture_id(6)};
    context.task_epoch = 1;
    context.deadline = context.started_at.monotonic + 5s;
    return context;
}

Error interrupted() {
    Error error;
    error.code = ErrorCode::Unavailable;
    error.retryable = true;
    error.safe_message = "injected world cursor interruption";
    return error;
}

// The marker is published by the owner only after the Executor's write reaches
// the selected boundary. CTest kills the process while that write is suspended.
class WorldBoundaryStore final : public IEventStore {
  public:
    WorldBoundaryStore(std::shared_ptr<FileEventStore> file, Boundary boundary)
        : file_(std::move(file)), boundary_(boundary) {}

    Result<AppendReceipt> append(const AppendRequest &request) override {
        if (request.payload.type != kCursor)
            return file_->append(request);
        if (boundary_ == Boundary::AfterErasure)
            return interrupted();
        if (boundary_ == Boundary::AfterCursor) {
            const auto saved = file_->append(request);
            if (!saved || saved.value().achieved < Durability::ProcessCrash)
                return saved;
        }
        return suspend();
    }

    Error suspend() {
        reached_.set_value();
        (void)release_.get_future().wait_for(15s);
        return interrupted();
    }

    bool reached() { return reached_.get_future().wait_for(5s) == std::future_status::ready; }
    void release() { release_.set_value(); }
    Result<std::vector<AppendReceipt>> append_batch(std::span<const AppendRequest> batch) override {
        return file_->append_batch(batch);
    }
    Result<EventPage> read(const EventQuery &query) const override { return file_->read(query); }
    Result<EventSlicePage> read_slice(const EventSliceQuery &query) const override {
        return file_->read_slice(query);
    }
    Result<StoreRecoveryReport> recover(const RecoveryOptions &options) override {
        return file_->recover(options);
    }
    Result<void> flush(Durability durability) override { return file_->flush(durability); }

  private:
    std::shared_ptr<FileEventStore> file_;
    const Boundary boundary_;
    std::promise<void> reached_;
    std::promise<void> release_;
};

class ObservationLease final : public IVerifiedFactLease {
  public:
    Result<void> validate(const PublishedTaskFact &fact, const EventEnvelope &source,
                          const OperationContext &) override {
        const auto body = parse_json(source.payload.data);
        const auto *scale = body ? body.value().find("display_scale") : nullptr;
        if (scale && scale->is_string() && *scale->as_string() == fact.claim.value)
            return {};
        Error error;
        error.code = ErrorCode::InvalidObservation;
        return error;
    }
};

class WorldLease final : public IWorldFactRecordingLease {
  public:
    Result<void> validate() override { return {}; }
};

Result<AppendReceipt> publish(const std::shared_ptr<FileEventStore> &events,
                              const WorldFactRecordingBinding &binding,
                              const OperationContext &context, std::size_t index,
                              WallTimePoint valid_from) {
    const EventId observed{fixture_id(static_cast<std::uint8_t>(20 + index))};
    constexpr EnvironmentEpoch environment_epoch = 1;
    const auto observation = canonical_json_string(
        JsonValue::Object{{"observation_id", ObservationId{observed.value}.to_string()},
                          {"observed_at", wall_nanos(valid_from)},
                          {"task_epoch", static_cast<std::int64_t>(context.task_epoch)},
                          {"environment_epoch", static_cast<std::int64_t>(environment_epoch)},
                          {"display_scale", kValues[index]}});
    if (const auto evidence = events->append({observed,
                                              binding.runtime,
                                              context.session,
                                              context.task,
                                              {"ObservationRecorded", observation},
                                              0,
                                              Durability::ProcessCrash});
        !evidence)
        return evidence.error();
    const auto authority =
        [](const PublishedTaskFact &, const EventEnvelope &,
           const OperationContext &) -> Result<std::unique_ptr<IVerifiedFactLease>> {
        return std::unique_ptr<IVerifiedFactLease>{std::make_unique<ObservationLease>()};
    };
    const VerifiedFactClaim claim{
        publication(index),   context.task,   context.task_epoch, environment_epoch,
        binding.verified_key, kValues[index], observed,           digest_string(observation),
        "probe.display",      valid_from,     valid_from + 1h};
    return VerifiedFactPublisher{binding.runtime, context.session, binding.verified_scope, events,
                                 authority}
        .publish(claim, context);
}

Result<AppendReceipt> mark_source(IEventStore &events, const WorldFactRecordingBinding &binding,
                                  const OperationContext &context, std::string_view type) {
    return events.append({EventId::generate(),
                          binding.runtime,
                          context.session,
                          context.task,
                          {std::string(type), "{}", EventClass::Critical},
                          0,
                          Durability::ProcessCrash});
}

Result<WorldFactRecordingPage> advance(SqliteMemoryStore &memory, IEventStore &events,
                                       WorldFactRecordingPageOptions options,
                                       WorldBoundaryStore *mid_page = nullptr) {
    const auto context = operation();
    const auto acquire =
        [&](const WorldFactRecordingBinding &, const WorldFactSource &source,
            const OperationContext &) -> Result<std::unique_ptr<IWorldFactRecordingLease>> {
        EventSliceQuery query;
        query.session_id = context.session;
        query.task_id = context.task;
        query.event_type = kRevoked;
        const auto authority = events.read_slice(query);
        if (!authority)
            return authority.error();
        if (!authority.value().events.empty())
            return make_memory_error(MemoryDomainCode::ScopeDenied,
                                     "world source was revoked by the host");
        if (mid_page && source.event == publication(2))
            return mid_page->suspend();
        return std::unique_ptr<IWorldFactRecordingLease>{std::make_unique<WorldLease>()};
    };
    return advance_verified_world_facts(memory, events, world_binding(), context, acquire, options);
}

int write(const std::filesystem::path &root, const std::string &stage, Boundary boundary,
          kairo::Executor &executor, SqliteMemoryStore &memory,
          const std::shared_ptr<FileEventStore> &events) {
    const auto prepared =
        executor
            .submit_auto([&]() -> Result<AppendReceipt> {
                const auto binding = world_binding();
                const auto context = operation();
                const auto origin = context.started_at.wall - 10min;
                for (std::size_t index = 0; index < 3; ++index) {
                    if (const auto fact = publish(events, binding, context, index,
                                                  origin + static_cast<int>(index) * 1min);
                        !fact)
                        return fact.error();
                }
                auto sealed = mark_source(*events, binding, context, kSealed);
                if (!sealed)
                    return sealed.error();
                if (const auto late = publish(events, binding, context, 3, origin + 3min); !late)
                    return late.error();
                return sealed;
            })
            .get();
    MIRA_CHECK(prepared && prepared.value().achieved >= Durability::ProcessCrash);
    const auto through = prepared.value().session_sequence;
    const auto first =
        executor.submit_auto([&] { return advance(memory, *events, {1, through}); }).get();
    MIRA_CHECK(first && first.value().more_pending && first.value().outcomes.size() == 1 &&
               first.value().outcomes.front().source.event == publication(0));

    WorldBoundaryStore page(events, boundary);
    auto finishing = executor.submit_auto([&] {
        return advance(memory, page, {8, through},
                       boundary == Boundary::MiddleOfPage ? &page : nullptr);
    });
    if (boundary == Boundary::AfterErasure) {
        const auto written = finishing.get();
        MIRA_CHECK(!written && written.error().code == ErrorCode::Unavailable);
        const auto erased = executor
                                .submit_auto([&]() -> Result<ErasureResult> {
                                    const auto binding = world_binding();
                                    const auto revoked =
                                        mark_source(*events, binding, operation(), kRevoked);
                                    if (!revoked)
                                        return revoked.error();
                                    ErasureRequest request;
                                    request.scope = binding.world_scope;
                                    request.reason = "external crash test after host revocation";
                                    return memory.erase(request);
                                })
                                .get();
        MIRA_CHECK(erased && erased.value().status == ErasureStatus::Complete &&
                   erased.value().counts.records_removed == 3);
    } else if (!page.reached()) {
        page.release();
        const auto result = finishing.get();
        if (!result)
            std::cerr << result.error().safe_message << '\n';
        MIRA_CHECK(false);
    }

    std::ofstream ready(root / "kill-ready", std::ios::binary);
    ready << stage << '\n';
    ready.close();
    if (!ready && finishing.valid()) {
        page.release();
        (void)finishing.get();
    }
    MIRA_CHECK(ready);
    std::string unexpected;
    std::getline(std::cin, unexpected);
    std::_Exit(98);
}

int verify(Boundary boundary, SqliteMemoryStore &memory, FileEventStore &events) {
    const auto binding = world_binding();
    const auto context = operation();
    EventSliceQuery query;
    query.session_id = context.session;
    query.task_id = context.task;
    query.event_type = kSealed;
    const auto seal = events.read_slice(query);
    MIRA_CHECK(seal && seal.value().events.size() == 1);
    const auto through = seal.value().events.front().session_sequence;
    query.event_type = "TaskFactVerified";
    const auto sources = events.read_slice(query);
    MIRA_CHECK(sources && sources.value().events.size() == kValues.size() &&
               sources.value().events.back().session_sequence > through);

    std::array<std::optional<MemoryRecord>, kValues.size() - 1> originals;
    std::array<WorldFactQuery, kValues.size() - 1> lookups;
    const bool erased = boundary == Boundary::AfterErasure;
    const bool partial = boundary == Boundary::MiddleOfPage;
    for (std::size_t index = 0; index < lookups.size(); ++index) {
        const auto &event = sources.value().events[index];
        MIRA_CHECK(event.event_id == publication(index));
        const auto fact = parse_published_task_fact(event);
        MIRA_CHECK(fact);
        lookups[index] = {binding.world_scope,
                          binding.property,
                          std::chrono::time_point_cast<std::chrono::system_clock::duration>(
                              fact.value().claim.valid_from),
                          {}};
        const auto before = memory.lookup_world_fact(lookups[index]);
        MIRA_CHECK(before);
        if (erased) {
            MIRA_CHECK(before.value().state == WorldFactState::Missing);
        } else {
            const auto expected = partial && index == 2 ? 1 : index;
            MIRA_CHECK(before.value().record && before.value().record->version == 1 &&
                       before.value().record->provenance == std::vector{publication(expected)} &&
                       before.value().record->statement == kValues[expected]);
            if (expected == index)
                originals[index] = before.value().record;
        }
    }

    const auto recovered = advance(memory, events, {8, through});
    if (erased) {
        MIRA_CHECK(!recovered && recovered.error().code == ErrorCode::PermissionDenied);
        for (const auto &lookup : lookups) {
            const auto missing = memory.lookup_world_fact(lookup);
            MIRA_CHECK(missing && missing.value().state == WorldFactState::Missing);
        }
        return 0;
    }
    MIRA_CHECK(recovered && recovered.value().committed_through == through &&
               !recovered.value().more_pending);
    const auto &outcomes = recovered.value().outcomes;
    if (boundary == Boundary::AfterCursor) {
        MIRA_CHECK(outcomes.empty());
    } else {
        MIRA_CHECK(outcomes.size() == 2);
        for (std::size_t index = 0; index < outcomes.size(); ++index) {
            const auto &outcome = outcomes[index];
            MIRA_CHECK(outcome.source.event == publication(index + 1) &&
                       outcome.report.entries.size() == 1 &&
                       outcome.report.entries.front().idempotent_replay ==
                           (!partial || index == 0));
        }
    }
    const auto again = advance(memory, events, {8, through});
    MIRA_CHECK(again && again.value().committed_through == through &&
               again.value().outcomes.empty());
    for (std::size_t index = 0; index < lookups.size(); ++index) {
        const auto after = memory.lookup_world_fact(lookups[index]);
        MIRA_CHECK(after && after.value().record && after.value().record->version == 1 &&
                   after.value().record->provenance == std::vector{publication(index)} &&
                   after.value().record->statement == kValues[index]);
        if (originals[index])
            MIRA_CHECK(memory_record_to_json(*after.value().record) ==
                       memory_record_to_json(*originals[index]));
    }
    const auto latest = memory.lookup_world_fact({binding.world_scope, binding.property, {}, {}});
    MIRA_CHECK(latest && latest.value().record &&
               latest.value().record->provenance == std::vector{publication(2)});
    return 0;
}
int write_directory(const std::filesystem::path &root, const std::string &stage,
                    kairo::Executor &executor, const std::shared_ptr<FileEventStore> &events) {
    const auto saved =
        executor
            .submit_auto([&]() -> Result<void> {
                auto binding = world_binding();
                auto context = operation();
                const auto origin = context.started_at.wall - 5min;
                for (std::size_t index = 0; index < 2; ++index) {
                    const auto fact = publish(events, binding, context, index,
                                              origin + static_cast<int>(index) * 1min);
                    if (!fact)
                        return fact.error();
                }
                binding.runtime = RuntimeId{fixture_id(8)};
                context.session = SessionId{fixture_id(7)};
                const auto fact = publish(events, binding, context, 2, origin + 2min);
                if (!fact)
                    return fact.error();
                return {};
            })
            .get();
    MIRA_CHECK(saved);
    std::ofstream ready(root / "kill-ready", std::ios::binary);
    ready << stage << '\n';
    ready.close();
    MIRA_CHECK(ready);
    std::string unexpected;
    std::getline(std::cin, unexpected);
    return 1;
}

int verify_directory(kairo::Executor &executor, SqliteMemoryStore &memory, FileEventStore &events) {
    auto binding = world_binding();
    const auto first_session = operation().session;
    const auto first_runtime = binding.runtime;
    const SessionId second_session{fixture_id(7)};
    const RuntimeId second_runtime{fixture_id(8)};
    binding.runtime = {};
    std::atomic<bool> allow_first = false;
    std::atomic<std::size_t> writes = 0;
    std::atomic<std::size_t> applied = 0;
    std::atomic<std::size_t> completed_pages = 0;
    const auto authorize = [&](const OperationContext &context) -> Result<void> {
        if (context.session == second_session || (allow_first && context.session == first_session))
            return {};
        return make_memory_error(MemoryDomainCode::ScopeDenied, "fixture withheld source access");
    };
    const auto acquire =
        [&](const WorldFactRecordingBinding &source, const WorldFactSource &event,
            const OperationContext &context) -> Result<std::unique_ptr<IWorldFactRecordingLease>> {
        if (context.task != operation().task || context.task_epoch != 1 || !context.deadline ||
            (event.event == publication(2)
                 ? (source.runtime != second_runtime || context.session != second_session)
                 : (!allow_first || source.runtime != first_runtime ||
                    context.session != first_session)))
            return make_memory_error(MemoryDomainCode::ScopeDenied, "fixture source disagrees");
        ++writes;
        return std::unique_ptr<IWorldFactRecordingLease>{std::make_unique<WorldLease>()};
    };
    const auto start = [&] {
        return WorldFactRecoveryPoller::start_discovering(
            executor, memory, events, binding, authorize, acquire,
            [&](const auto &page) {
                if (page) {
                    applied += page.value().outcomes.size();
                    ++completed_pages;
                }
            },
            {.interval = 10ms, .page_limit = 1, .directory_limit = 1});
    };
    const auto wait = [&](const auto &complete) {
        const auto until = std::chrono::steady_clock::now() + 3s;
        while (!complete() && std::chrono::steady_clock::now() < until)
            executor.submit_delayed(5, [] {}).future.get();
        return complete();
    };
    auto recovery = start();
    MIRA_CHECK(recovery &&
               wait([&] { return applied == 1 && recovery.value()->status().failures > 0; }));
    const auto current = memory.lookup_world_fact({binding.world_scope, binding.property, {}, {}});
    MIRA_CHECK(current && current.value().record &&
               current.value().record->provenance == std::vector{publication(2)} && writes == 1);
    allow_first = true;
    MIRA_CHECK(wait([&] { return applied == 3; }));
    MIRA_CHECK(recovery.value()->close());
    MIRA_CHECK(writes == 3);
    // The timer counts scans when they start. Wait for two full directory passes
    // before close() can cancel an in-flight read on the next tick.
    completed_pages = 0;
    recovery = start();
    MIRA_CHECK(recovery && wait([&] { return completed_pages >= 4; }));
    MIRA_CHECK(recovery.value()->status().failures == 0);
    MIRA_CHECK(recovery.value()->close());
    const auto stopped = recovery.value()->status();
    MIRA_CHECK(stopped.failures == 0 || (stopped.failures == 1 && stopped.last_error &&
                                         stopped.last_error->code == ErrorCode::Cancelled));
    MIRA_CHECK(writes == 3 && applied == 3);
    return 0;
}
} // namespace

int main(int argc, char **argv) try {
    if (argc != 4)
        return 2;
    const std::string_view mode = argv[1];
    const std::filesystem::path root = argv[2];
    const std::string stage = argv[3];
    const std::map<std::string_view, Boundary> boundaries{
        {"middle-of-page", Boundary::MiddleOfPage},
        {"before-cursor", Boundary::BeforeCursor},
        {"after-cursor", Boundary::AfterCursor},
        {"after-erasure", Boundary::AfterErasure}};
    const auto selected = boundaries.find(stage);
    const bool directory = stage == "discover-sessions";
    if ((mode != "write-kill" && mode != "verify") || (!directory && selected == boundaries.end()))
        return 2;
    if (mode == "write-kill")
        std::filesystem::create_directories(root);
    kairo::Executor executor;
    kairo::ExecutorConfig config;
    config.min_threads = 2;
    config.max_threads = 2;
    MIRA_CHECK(executor.initialize(config));
    auto events = std::make_shared<FileEventStore>(root / "events");
    const auto recovered = events->recover({});
    MIRA_CHECK(recovered && recovered.value().status == RecoveryStatus::Clean);
    SqliteMemoryStoreOptions options;
    options.path = root / "memory.db";
    auto memory = SqliteMemoryStore::open(executor, options);
    MIRA_CHECK(memory);
    const auto result = [&] {
        if (directory)
            return mode == "write-kill" ? write_directory(root, stage, executor, events)
                                        : verify_directory(executor, *memory.value(), *events);
        const auto boundary = selected->second;
        return mode == "write-kill"
                   ? write(root, stage, boundary, executor, *memory.value(), events)
                   : executor
                         .submit_auto([&] { return verify(boundary, *memory.value(), *events); })
                         .get();
    }();
    MIRA_CHECK(memory.value()->close());
    MIRA_CHECK(executor.shutdown(true) == kairo::ShutdownResult::Completed);
    return result;
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
}

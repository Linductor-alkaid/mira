#include "m28/m28_support.hpp"

#include <mira/settled_memory_recovery.hpp>
#include <mira/sqlite_memory_store.hpp>
#include <mira/task_checkpoint.hpp>

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <map>

namespace {
using namespace mira;
using namespace std::chrono_literals;

constexpr std::string_view kInput = "settled-crash-input";
constexpr std::string_view kSupplement = "settlement-supplement";
constexpr std::string_view kPage = "mira.memory-agent.record-page.v1";
enum class Boundary {
    BeforeHostSettlement,
    BeforeFailedSettlement,
    UndeliveredCompletion,
    BeforeSettlementLedger,
    BeforeReceipt,
    AfterReceipt,
    AfterErasure
};

bool finishes_before_host_settlement(Boundary boundary) {
    return boundary == Boundary::BeforeHostSettlement ||
           boundary == Boundary::BeforeFailedSettlement ||
           boundary == Boundary::UndeliveredCompletion;
}

TaskState terminal_state(Boundary boundary) {
    return boundary == Boundary::BeforeFailedSettlement ? TaskState::Failed : TaskState::Completed;
}

PrincipalContext fixture_principal() {
    auto principal = m28::make_principal();
    principal.tenant_id = TenantId{Id128{Id128::Bytes{31}}};
    principal.user_id = UserId{Id128{Id128::Bytes{42}}};
    return principal;
}

// Pauses only the writing process, before input settlement or around a Record cursor.
// The CTest driver kills the process once the main thread writes its marker.
class RecordBoundaryStore final : public IEventStore {
  public:
    RecordBoundaryStore(const std::filesystem::path &root, Boundary boundary)
        : file_(root), boundary_(boundary) {}

    Result<AppendReceipt> append(const AppendRequest &request) override {
        if (boundary_ == Boundary::BeforeHostSettlement &&
            request.payload.type == kRecordSettlementSourceEvent && !lost_ack_.exchange(true)) {
            auto saved = file_.append(request);
            if (!saved)
                return saved.error();
            return interaction_error(ErrorCode::Unavailable, InteractionDomainCode::Unknown,
                                     "injected loss of terminal evidence acknowledgement");
        }
        if (boundary_ == Boundary::BeforeSettlementLedger) {
            if (request.payload.type == "InputTaskSettled")
                return hold();
            return file_.append(request);
        }
        if (request.payload.type != kPage)
            return file_.append(request);
        if (boundary_ == Boundary::AfterErasure)
            return interaction_error(ErrorCode::Unavailable, InteractionDomainCode::Unknown,
                                     "injected Record receipt write failure");
        if (boundary_ == Boundary::AfterReceipt) {
            const auto saved = file_.append(request);
            if (!saved || saved.value().achieved < Durability::ProcessCrash)
                return saved;
        }
        return hold();
    }
    Result<std::vector<AppendReceipt>> append_batch(std::span<const AppendRequest> batch) override {
        return file_.append_batch(batch);
    }
    Result<EventPage> read(const EventQuery &query) const override { return file_.read(query); }
    Result<EventSlicePage> read_slice(const EventSliceQuery &query) const override {
        return file_.read_slice(query);
    }
    Result<StoreRecoveryReport> recover(const RecoveryOptions &options) override {
        return file_.recover(options);
    }
    Result<void> flush(Durability durability) override { return file_.flush(durability); }

    bool reached() { return reached_.get_future().wait_for(5s) == std::future_status::ready; }

  private:
    Result<AppendReceipt> hold() {
        reached_.set_value();
        (void)release_.get_future().wait_for(15s);
        return interaction_error(ErrorCode::DeadlineExceeded, InteractionDomainCode::Unknown,
                                 "external Record crash boundary was released");
    }

    FileEventStore file_;
    const Boundary boundary_;
    std::atomic<bool> lost_ack_{false};
    std::promise<void> reached_;
    std::promise<void> release_;
};

// External owner keeps the shared Executor alive until all host components close.
class Host final {
  public:
    explicit Host(kairo::Executor &owner) : executor(owner), coordinator({}, runtime, owner) {}

    bool start(const std::filesystem::path &root, const std::shared_ptr<IEventStore> &store) {
        const auto recovered = store->recover({});
        SqliteMemoryStoreOptions options;
        options.path = root / "memory.db";
        auto opened = SqliteMemoryStore::open(executor, options);
        if (!recovered || recovered.value().status != RecoveryStatus::Clean || !opened ||
            !runtime.initialize())
            return false;
        memory = std::move(opened).value();
        MemoryAgentConfig config;
        config.durable_record_pages = true;
        config.artifacts = std::make_shared<FileArtifactStore>(root / "artifacts");
        service = std::make_shared<MemoryAgentService>(executor, memory, store, runtime_id,
                                                       MemoryAgentProcessor{}, config);
        coordinator.set_event_store(store, runtime_id);
        coordinator.set_recovery_stores(config.artifacts,
                                        std::make_shared<MemoryCheckpointStore>());
        coordinator.set_environment_provider([]() -> Result<std::shared_ptr<IEnvironment>> {
            return std::shared_ptr<IEnvironment>{std::make_shared<test::FakeEnvironment>()};
        });
        return coordinator.set_memory_service(service) && coordinator.initialize();
    }

    bool close() {
        const auto stopped_coordinator = coordinator.close();
        const auto stopped_memory = service->close();
        const auto shutdown = runtime.request_shutdown();
        const auto stopped_runtime = shutdown && shutdown.value().outcome(5s);
        const auto finished = runtime.finish_shutdown();
        const auto stopped_store = memory->close();
        return stopped_coordinator && stopped_memory && stopped_runtime && finished.clean &&
               stopped_store;
    }

    kairo::Executor &executor;
    const RuntimeId runtime_id = RuntimeId::generate();
    MiraRuntime runtime;
    std::shared_ptr<SqliteMemoryStore> memory;
    std::shared_ptr<MemoryAgentService> service;
    InteractionCoordinator coordinator;
};

bool fact(IEventStore &store, const Host &host, const InputDisposition &input, std::string key) {
    return store
        .append({EventId::generate(),
                 host.runtime_id,
                 *input.session_id,
                 input.task_id,
                 {"TaskFactVerified",
                  to_json_string(JsonValue::Object{{"key", std::move(key)}, {"value", "ready"}}),
                  EventClass::State},
                 0,
                 Durability::ProcessCrash})
        .has_value();
}

int write(const std::filesystem::path &root, const std::string &stage, Boundary boundary,
          Host &host) {
    std::filesystem::create_directories(root);
    auto store = std::make_shared<RecordBoundaryStore>(root / "events", boundary);
    MIRA_CHECK(host.start(root, store));
    InputEnvelope input;
    input.principal = fixture_principal();
    input.input_id = kInput;
    input.content = "check the network";
    input.requested_intent = RouteIntent::NewTask;
    const auto routed = host.coordinator.submit_input(input);
    MIRA_CHECK(routed && routed.value().task_id && routed.value().session_id);
    const auto task = *routed.value().task_id;
    const bool delivered = boundary != Boundary::UndeliveredCompletion;
    const auto recall_finished = [&] {
        const auto recall = host.coordinator.memory_status(input.principal, task);
        return recall && recall.value().job &&
               recall.value().job->result.wait_for(5s) == std::future_status::ready &&
               recall.value().job->result.get();
    };
    if (delivered) {
        MIRA_CHECK(host.coordinator.register_sink(task, std::make_shared<m28::RecordingSink>()));
        MIRA_CHECK(recall_finished());
    }
    if (delivered &&
        (finishes_before_host_settlement(boundary) ||
         boundary == Boundary::BeforeSettlementLedger || boundary == Boundary::BeforeReceipt)) {
        auto additional = input;
        additional.input_id = kSupplement;
        additional.content = "also check whether the network is ready";
        additional.target_task = task;
        additional.requested_intent = RouteIntent::SupplementTask;
        const auto updated = host.coordinator.submit_input(additional);
        MIRA_CHECK(updated && updated.value().stage == InputStage::Routed &&
                   updated.value().task_id == task);
        MIRA_CHECK(recall_finished());
    }
    MIRA_CHECK(fact(*store, host, routed.value(), "network"));
    const auto terminal = terminal_state(boundary);
    const auto complete = [&](TaskState state) -> Result<CommandOutcome> {
        const auto command = host.runtime.complete_task(task, {state, std::nullopt});
        if (!command)
            return command.error();
        return command.value().outcome(5s);
    };
    if (boundary == Boundary::BeforeHostSettlement) {
        const auto lost = complete(terminal);
        MIRA_CHECK(lost && lost.value().status == SettlementStatus::Failed && lost.value().error &&
                   lost.value().error->code == ErrorCode::Unavailable);
        const auto snapshot = host.runtime.task_snapshot(task);
        MIRA_CHECK(snapshot && !is_terminal(snapshot.value().state));
        const auto premature = host.coordinator.record_settlement(kInput, terminal);
        MIRA_CHECK(!premature && premature.error().code == ErrorCode::InvalidState &&
                   premature.error().retryable);
        const auto conflict = complete(TaskState::Failed);
        MIRA_CHECK(conflict && conflict.value().status == SettlementStatus::Failed &&
                   conflict.value().error &&
                   conflict.value().error->code == ErrorCode::ExecutionUncertain);
    }
    const auto completed = complete(terminal);
    MIRA_CHECK(completed && completed.value().status == SettlementStatus::Applied &&
               completed.value().task && completed.value().task->state == terminal);
    std::future<Result<InputDisposition>> interrupted_settlement;
    if (finishes_before_host_settlement(boundary)) {
        const auto existing = host.coordinator.input_record(kInput);
        MIRA_CHECK(existing && existing.value().stage == InputStage::Routed &&
                   !existing.value().settled_memory);
    } else if (boundary == Boundary::BeforeSettlementLedger) {
        interrupted_settlement = host.executor.submit_auto(
            [&host] { return host.coordinator.record_settlement(kInput, TaskState::Completed); });
        MIRA_CHECK(store->reached());
    } else {
        const auto requested = boundary == Boundary::BeforeReceipt ? kSupplement : kInput;
        MIRA_CHECK(host.coordinator.record_settlement(requested, terminal));
        const auto receipt = host.coordinator.input_record(kInput);
        MIRA_CHECK(receipt && receipt.value().settled_memory);
    }
    if (boundary == Boundary::AfterErasure) {
        const auto status = host.coordinator.memory_status(input.principal, task);
        MIRA_CHECK(status && status.value().job &&
                   status.value().job->result.wait_for(5s) == std::future_status::ready);
        const auto &failed = status.value().job->result.get();
        MIRA_CHECK(!failed && failed.error().code == ErrorCode::Unavailable);
        const auto scope = memory_session_scope(input.principal, *routed.value().session_id);
        auto erase = host.executor.submit_auto([&] { return host.service->erase_scope(scope); });
        const auto erased = erase.get();
        MIRA_CHECK(erased && erased.value().status == ErasureStatus::Complete &&
                   erased.value().counts.records_removed == 1);
    } else if (boundary != Boundary::BeforeSettlementLedger &&
               !finishes_before_host_settlement(boundary)) {
        MIRA_CHECK(store->reached());
    }
    MIRA_CHECK(fact(*store, host, routed.value(), "late"));

    std::ofstream ready(root / "kill-ready", std::ios::binary);
    ready << stage << '\n';
    ready.close();
    MIRA_CHECK(ready);
    std::string unexpected;
    std::getline(std::cin, unexpected);
    std::_Exit(98);
}

int verify(const std::filesystem::path &root, Boundary boundary, Host &host) {
    auto events = std::make_shared<FileEventStore>(root / "events");
    MIRA_CHECK(host.start(root, events));
    const auto principal = fixture_principal();
    const auto ledger = host.coordinator.input_record(kInput);
    if (boundary == Boundary::UndeliveredCompletion) {
        MIRA_CHECK(ledger && ledger.value().task_id && ledger.value().session_id &&
                   ledger.value().stage == InputStage::Routed &&
                   ledger.value().delivery == InputDeliveryState::NotDispatched &&
                   !ledger.value().settled_memory);
        EventSliceQuery query;
        query.task_id = ledger.value().task_id;
        query.session_id = *ledger.value().session_id;
        query.event_type = kRecordSettlementSourceEvent;
        const auto evidence = events->read_slice(query);
        MIRA_CHECK(evidence && evidence.value().events.empty());
        auto operation = make_control_context();
        operation.deadline = operation.started_at.monotonic + 3s;
        const auto pending = host.coordinator.pending_settled_memory(principal, 0, 1, operation);
        MIRA_CHECK(pending && pending.value().entries.empty() && !pending.value().has_more);
        return 0;
    }
    MIRA_CHECK(ledger && ledger.value().settled_memory && ledger.value().task_id &&
               ledger.value().session_id);
    const auto &settled = ledger.value();
    const auto scope = memory_session_scope(principal, *settled.session_id);
    const bool erased = boundary == Boundary::AfterErasure;
    const bool first_record =
        boundary == Boundary::BeforeSettlementLedger || finishes_before_host_settlement(boundary);
    const std::size_t expected_submissions = boundary == Boundary::BeforeReceipt || first_record;
    const std::size_t expected_records = erased ? 0 : 1;
    if (first_record || boundary == Boundary::BeforeReceipt) {
        const auto additional = host.coordinator.input_record(kSupplement);
        const auto expected_stage = first_record ? InputStage::Routed : InputStage::TaskSettled;
        MIRA_CHECK(additional && additional.value().stage == expected_stage &&
                   !additional.value().settled_memory && additional.value().context_ref &&
                   settled.context_ref &&
                   settled.context_ref->digest == additional.value().context_ref->digest);
        EventSliceQuery query;
        query.task_id = settled.task_id;
        query.session_id = *settled.session_id;
        query.event_type = kRecordSettlementSourceEvent;
        const auto source = events->read_slice(query);
        MIRA_CHECK(source && source.value().events.size() == 1 &&
                   source.value().events.front().session_sequence ==
                       settled.settled_memory->through);
        const auto checkpoint =
            CheckpointBuilder{}.build(std::nullopt, source.value().events, Timestamp::now());
        MIRA_CHECK(checkpoint.checkpoint.terminal_state == terminal_state(boundary));
    }
    MemoryQuery query;
    query.scopes = {scope};
    const auto before = host.memory->query(query);
    MIRA_CHECK(before && before.value().records.size() == (first_record ? 0 : expected_records));
    std::atomic<bool> outcome_confirmed{false};
    auto poller = SettledMemoryRecoveryPoller::start(
        host.executor, host.coordinator, principal,
        [&](const OperationContext &) -> Result<std::optional<PrincipalContext>> {
            return std::optional{principal};
        },
        [&](const SettledMemoryRecoveryReport &report) {
            for (const auto &outcome : report.outcomes)
                if (outcome.task == *settled.task_id && !outcome.error && !outcome.more_pending &&
                    outcome.through == settled.settled_memory->through)
                    outcome_confirmed.store(true);
        },
        {.interval = 10ms, .scan_timeout = 2s, .batch_limit = 1});
    MIRA_CHECK(poller);
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while (true) {
        const auto observed = poller.value()->status();
        if (observed.failures || observed.executor_failures ||
            (observed.scans >= 5 && (expected_submissions == 0 || outcome_confirmed.load())))
            break;
        MIRA_CHECK(std::chrono::steady_clock::now() < deadline);
        auto interval = host.executor.submit_delayed(5, [] {});
        interval.future.get();
    }
    MIRA_CHECK(poller.value()->close());
    const auto status = poller.value()->status();
    if (status.last_error)
        std::cerr << status.last_error->safe_message << '\n';
    MIRA_CHECK(status.failures == 0 && status.executor_failures == 0 &&
               status.submitted == expected_submissions &&
               status.completed_batches == expected_submissions && status.in_flight == 0);
    MIRA_CHECK(!host.runtime.task_snapshot(*settled.task_id));

    const auto after = host.memory->query(query);
    MIRA_CHECK(after && after.value().records.size() == expected_records);
    if (!erased) {
        const auto &current = after.value().records.front();
        MIRA_CHECK(current.statement == "network=ready" && current.version == 1 &&
                   current.provenance.size() == 1);
        if (!first_record) {
            const auto &original = before.value().records.front();
            MIRA_CHECK(current.id == original.id && current.version == original.version &&
                       current.provenance == original.provenance &&
                       current.statement == original.statement);
        }
    }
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
        {"before-host-settlement", Boundary::BeforeHostSettlement},
        {"before-failed-settlement", Boundary::BeforeFailedSettlement},
        {"undelivered-completion", Boundary::UndeliveredCompletion},
        {"before-settlement-ledger", Boundary::BeforeSettlementLedger},
        {"before-receipt", Boundary::BeforeReceipt},
        {"after-receipt", Boundary::AfterReceipt},
        {"after-erasure", Boundary::AfterErasure}};
    const auto selected = boundaries.find(stage);
    if ((mode != "write-kill" && mode != "verify") || selected == boundaries.end())
        return 2;
    const auto boundary = selected->second;
    kairo::Executor executor;
    kairo::ExecutorConfig config;
    config.min_threads = 2;
    config.max_threads = 2;
    MIRA_CHECK(executor.initialize(config));
    {
        Host host(executor);
        if (mode == "write-kill")
            return write(root, stage, boundary, host);
        if (const auto result = verify(root, boundary, host); result != 0)
            return result;
        MIRA_CHECK(host.close());
    }
    MIRA_CHECK(executor.shutdown(true) == kairo::ShutdownResult::Completed);
    return 0;
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
}

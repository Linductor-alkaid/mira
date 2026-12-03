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

namespace {
using namespace mira;
using namespace std::chrono_literals;

constexpr std::string_view kInput = "settled-crash-input";
constexpr std::string_view kPage = "mira.memory-agent.record-page.v1";
enum class Boundary { BeforeReceipt, AfterReceipt, AfterErasure };

PrincipalContext fixture_principal() {
    auto principal = m28::make_principal();
    principal.tenant_id = TenantId{Id128{Id128::Bytes{31}}};
    principal.user_id = UserId{Id128{Id128::Bytes{42}}};
    return principal;
}

// Pauses only the writing process, on either side of the durable cursor.
// The CTest driver kills the process once the main thread writes its marker.
class RecordBoundaryStore final : public IEventStore {
  public:
    RecordBoundaryStore(const std::filesystem::path &root, Boundary boundary)
        : file_(root), boundary_(boundary) {}

    Result<AppendReceipt> append(const AppendRequest &request) override {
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
        reached_.set_value();
        // Keep the write at the requested boundary even if the driver stalls.
        (void)release_.get_future().wait_for(15s);
        return interaction_error(ErrorCode::DeadlineExceeded, InteractionDomainCode::Unknown,
                                 "external Record crash boundary was released");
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
    FileEventStore file_;
    const Boundary boundary_;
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
    MIRA_CHECK(host.coordinator.register_sink(task, std::make_shared<m28::RecordingSink>()));
    const auto recall = host.coordinator.memory_status(input.principal, task);
    MIRA_CHECK(recall && recall.value().job &&
               recall.value().job->result.wait_for(5s) == std::future_status::ready &&
               recall.value().job->result.get());
    MIRA_CHECK(fact(*store, host, routed.value(), "network"));
    const auto completed = host.runtime.complete_task(task, {TaskState::Completed, std::nullopt});
    MIRA_CHECK(completed && completed.value().outcome(5s));
    MIRA_CHECK(host.coordinator.record_settlement(input.input_id, TaskState::Completed));
    const auto receipt = host.coordinator.input_record(kInput);
    MIRA_CHECK(receipt && receipt.value().settled_memory);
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
    } else {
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
    MIRA_CHECK(host.start(root, std::make_shared<FileEventStore>(root / "events")));
    const auto principal = fixture_principal();
    const auto ledger = host.coordinator.input_record(kInput);
    MIRA_CHECK(ledger && ledger.value().settled_memory && ledger.value().task_id &&
               ledger.value().session_id);
    const auto &settled = ledger.value();
    const auto scope = memory_session_scope(principal, *settled.session_id);
    const bool erased = boundary == Boundary::AfterErasure;
    const std::size_t expected_submissions = boundary == Boundary::BeforeReceipt ? 1 : 0;
    const std::size_t expected_records = erased ? 0 : 1;
    MemoryQuery query;
    query.scopes = {scope};
    const auto before = host.memory->query(query);
    MIRA_CHECK(before && before.value().records.size() == expected_records);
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
        const auto &original = before.value().records.front();
        const auto &current = after.value().records.front();
        MIRA_CHECK(original.statement == "network=ready" && original.version == 1 &&
                   original.provenance.size() == 1 && current.id == original.id &&
                   current.version == original.version &&
                   current.provenance == original.provenance &&
                   current.statement == original.statement);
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
    if ((mode != "write-kill" && mode != "verify") ||
        (stage != "before-receipt" && stage != "after-receipt" && stage != "after-erasure"))
        return 2;
    const auto boundary = stage == "before-receipt"  ? Boundary::BeforeReceipt
                          : stage == "after-receipt" ? Boundary::AfterReceipt
                                                     : Boundary::AfterErasure;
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

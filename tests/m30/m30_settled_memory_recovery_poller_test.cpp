#include "m30_support.hpp"

#include <mira/settled_memory_recovery.hpp>

#include <atomic>
#include <cstdlib>
#include <exception>
#include <future>
#include <stdexcept>
#include <thread>

using namespace mira;
using namespace mira::testing;

namespace {

template <typename Predicate> bool wait_until(kairo::Executor &executor, Predicate ready) {
    const auto until = std::chrono::steady_clock::now() + 4s;
    while (!ready() && std::chrono::steady_clock::now() < until) {
        auto paused = executor.submit_delayed(5, [] {});
        paused.future.get();
    }
    return ready();
}

class RecoveryHost final {
  public:
    explicit RecoveryHost(MemoryAgentFixture &storage, MemoryAgentProcessor processor = {})
        : coordinator({}, runtime, storage.executor) {
        MemoryAgentConfig config;
        config.durable_record_pages = true;
        config.artifacts = std::make_shared<FileArtifactStore>(storage.root / "artifacts");
        service =
            std::make_shared<MemoryAgentService>(storage.executor, storage.memory, storage.events,
                                                 storage.runtime, std::move(processor), config);
        if (!runtime.initialize())
            std::abort();
        coordinator.set_event_store(storage.events, storage.runtime);
        coordinator.set_recovery_stores(config.artifacts,
                                        std::make_shared<MemoryCheckpointStore>());
        coordinator.set_environment_provider([]() -> Result<std::shared_ptr<IEnvironment>> {
            return std::shared_ptr<IEnvironment>{std::make_shared<test::FakeEnvironment>()};
        });
        if (!coordinator.set_memory_service(service) || !coordinator.initialize())
            std::abort();
    }

    ~RecoveryHost() {
        (void)coordinator.close();
        (void)service->close();
        if (const auto shutdown = runtime.request_shutdown(); shutdown)
            (void)shutdown.value().outcome(5s);
        (void)runtime.finish_shutdown();
    }

    MiraRuntime runtime;
    std::shared_ptr<MemoryAgentService> service;
    InteractionCoordinator coordinator;
};

int resumes_from_periodic_polls_with_current_authorization() {
    MemoryAgentFixture storage(2);
    const auto principal = m28::make_principal();
    MemoryWorkBinding binding;
    binding.principal = principal;
    {
        RecoveryHost host(storage,
                          [](const MemoryAgentInput &input,
                             const OperationContext &) -> Result<MemoryAgentProposal> {
                              if (input.mode == MemoryAgentMode::Record)
                                  return interaction_error(ErrorCode::Unavailable,
                                                           InteractionDomainCode::Unknown,
                                                           "test Record paused before restart");
                              return MemoryAgentProposal{};
                          });
        InputEnvelope input;
        input.principal = principal;
        input.input_id = "periodic-recovery";
        input.content = "observe network";
        input.requested_intent = RouteIntent::NewTask;
        const auto routed = host.coordinator.submit_input(input);
        MIRA_CHECK(routed && routed.value().task_id && routed.value().session_id);
        const auto task = *routed.value().task_id;
        const auto session = *routed.value().session_id;
        binding.work.task_id = task;
        binding.work.session_id = session;
        binding.scopes = {memory_session_scope(principal, session)};
        MIRA_CHECK(host.coordinator.register_sink(task, std::make_shared<m28::RecordingSink>()));
        const auto recall = host.coordinator.memory_status(principal, task);
        MIRA_CHECK(recall && recall.value().job && recall.value().job->result.get());
        MIRA_CHECK(storage.fact(binding, "network", "ready"));
        const auto completed =
            host.runtime.complete_task(task, {TaskState::Completed, std::nullopt});
        MIRA_CHECK(completed && completed.value().outcome(3s));
        MIRA_CHECK(host.coordinator.record_settlement(input.input_id, TaskState::Completed));
        const auto ledger = host.coordinator.input_record(input.input_id);
        MIRA_CHECK(ledger && ledger.value().settled_memory);
        const auto status = host.coordinator.memory_status(principal, task);
        MIRA_CHECK(status && (status.value().job || status.value().error));
        const auto result = status.value().job ? status.value().job->result.get()
                                               : Result<MemoryAgentResult>{*status.value().error};
        MIRA_CHECK(!result && result.error().code == ErrorCode::Unavailable);
    }
    MIRA_CHECK(storage.memory->close());
    SqliteMemoryStoreOptions options;
    options.path = storage.root / "memory.db";
    auto memory = SqliteMemoryStore::open(storage.executor, options);
    MIRA_CHECK(memory);
    storage.memory = std::shared_ptr<SqliteMemoryStore>{std::move(memory).value()};
    storage.events = std::make_shared<FileEventStore>(storage.root / "events");
    storage.runtime = RuntimeId::generate();
    RecoveryHost reopened(storage);

    enum class Authorization { Missing, Revoked, Current };
    std::atomic<Authorization> authorization{Authorization::Missing};
    std::atomic<bool> observed_submission{false};
    auto poller = SettledMemoryRecoveryPoller::start(
        storage.executor, reopened.coordinator, principal,
        [&](const OperationContext &) -> Result<std::optional<PrincipalContext>> {
            const auto current = authorization.load();
            if (current == Authorization::Missing)
                return std::optional<PrincipalContext>{};
            auto credential = principal;
            if (current == Authorization::Revoked)
                credential.grants.clear();
            return std::optional{std::move(credential)};
        },
        [&](const SettledMemoryRecoveryReport &report) {
            if (!report.submissions.empty() && !observed_submission.exchange(true))
                throw std::runtime_error("test report observer failure");
        },
        {.interval = 5ms, .scan_timeout = 2s, .batch_limit = 1});
    MIRA_CHECK(poller && poller.value()->status().running);
    MIRA_CHECK(wait_until(storage.executor,
                          [&] { return poller.value()->status().authorization_unavailable > 0; }));
    MIRA_CHECK(poller.value()->status().submitted == 0);
    authorization.store(Authorization::Revoked);
    MIRA_CHECK(wait_until(storage.executor, [&] { return poller.value()->status().failures > 0; }));
    const auto denied = poller.value()->status();
    MIRA_CHECK(denied.submitted == 0 && denied.last_error &&
               denied.last_error->code == ErrorCode::PermissionDenied);
    authorization.store(Authorization::Current);
    MIRA_CHECK(wait_until(storage.executor,
                          [&] { return poller.value()->status().completed_batches == 1; }));
    const auto completed = poller.value()->status();
    MIRA_CHECK(completed.submitted == 1 && completed.in_flight == 0 && observed_submission.load() &&
               completed.failures > denied.failures && completed.last_error &&
               completed.last_error->code == ErrorCode::Internal);
    MIRA_CHECK(wait_until(storage.executor,
                          [&] { return poller.value()->status().scans >= completed.scans + 2; }));
    MIRA_CHECK(poller.value()->close());
    const auto stopped = poller.value()->status();
    MIRA_CHECK(!stopped.running && stopped.submitted == 1 && stopped.completed_batches == 1);
    MIRA_CHECK(!reopened.runtime.task_snapshot(binding.work.task_id));
    MemoryQuery query;
    query.scopes = binding.scopes;
    const auto found = storage.memory->query(query);
    MIRA_CHECK(found && found.value().records.size() == 1 &&
               found.value().records.front().statement == "network=ready" &&
               found.value().records.front().version == 1);
    return 0;
}

int overlaps_are_skipped_and_close_drains_the_active_scan() {
    InteractionMemoryFixture host({}, {}, false, 2);
    std::promise<void> entered, release;
    auto active = entered.get_future();
    auto allowed = release.get_future();
    std::atomic<std::size_t> calls{0};
    std::atomic<bool> cancelled{false};
    std::atomic<bool> self_close_rejected{false};
    SettledMemoryRecoveryPoller *self = nullptr;
    auto poller = SettledMemoryRecoveryPoller::start(
        host.storage.executor, *host.coordinator, host.principal,
        [&](const OperationContext &context) -> Result<std::optional<PrincipalContext>> {
            if (++calls == 1) {
                entered.set_value();
                if (allowed.wait_for(3s) == std::future_status::ready) {
                    cancelled.store(context.cancelled());
                    const auto reentrant = self->close();
                    self_close_rejected.store(!reentrant &&
                                              reentrant.error().code == ErrorCode::InvalidState);
                }
            }
            return std::optional<PrincipalContext>{};
        },
        {}, {.interval = 5ms, .scan_timeout = 2s, .batch_limit = 1});
    MIRA_CHECK(poller && active.wait_for(3s) == std::future_status::ready);
    MIRA_CHECK(wait_until(host.storage.executor,
                          [&] { return poller.value()->status().skipped_overlaps > 0; }));
    const auto timed_out = poller.value()->close(0ms);
    MIRA_CHECK(!timed_out && timed_out.error().code == ErrorCode::DeadlineExceeded &&
               !poller.value()->status().running);
    self = poller.value().get();
    release.set_value();
    MIRA_CHECK(poller.value()->close() && poller.value()->close());
    MIRA_CHECK(calls.load() == 1 && cancelled.load() && self_close_rejected.load());
    return 0;
}

int executor_rejection_and_shutdown_are_observable() {
    InteractionMemoryFixture host;
    kairo::Executor executor;
    const auto provider = [](const OperationContext &) -> Result<std::optional<PrincipalContext>> {
        return std::optional<PrincipalContext>{};
    };
    const auto inactive =
        SettledMemoryRecoveryPoller::start(executor, *host.coordinator, host.principal, provider);
    MIRA_CHECK(!inactive && inactive.error().code == ErrorCode::InvalidState);
    kairo::ExecutorConfig config;
    config.min_threads = 1;
    config.max_threads = 1;
    MIRA_CHECK(executor.initialize(config));
    executor.set_timer_thread_factory_for_test([](std::function<void()>) -> std::thread {
        throw std::runtime_error("injected timer thread creation failure");
    });
    const auto rejected =
        SettledMemoryRecoveryPoller::start(executor, *host.coordinator, host.principal, provider);
    MIRA_CHECK(!rejected && rejected.error().code == ErrorCode::ResourceExhausted);

    executor.set_timer_thread_factory_for_test(nullptr);
    auto poller = SettledMemoryRecoveryPoller::start(
        executor, *host.coordinator, host.principal, provider, {},
        {.interval = 5ms, .scan_timeout = 2s, .batch_limit = 1});
    MIRA_CHECK(poller && poller.value()->status().running);
    MIRA_CHECK(wait_until(host.storage.executor,
                          [&] { return poller.value()->status().authorization_unavailable > 0; }));
    MIRA_CHECK(executor.shutdown(true) == kairo::ShutdownResult::Completed);
    MIRA_CHECK(!poller.value()->status().running && poller.value()->close());
    const auto stopped =
        SettledMemoryRecoveryPoller::start(executor, *host.coordinator, host.principal, provider);
    MIRA_CHECK(!stopped && stopped.error().code == ErrorCode::InvalidState);
    return 0;
}

int recovery_yields_the_shared_worker_to_foreground_input() {
    MemoryAgentFixture storage;
    RecoveryHost host(storage);
    const auto principal = m28::make_principal();
    SettledMemoryRecovery recovery(host.coordinator, principal, 1);
    std::promise<void> entered, release;
    auto inside_route = entered.get_future();
    auto allow_route = release.get_future();
    host.coordinator.set_route_resolver(
        [&](const InputEnvelope &, const PrincipalState &) -> std::optional<RouteSuggestion> {
            entered.set_value();
            if (allow_route.wait_for(5s) != std::future_status::ready)
                throw std::runtime_error("test did not release foreground routing");
            RouteSuggestion route;
            route.intent = RouteIntent::NewTask;
            return route;
        });

    kairo::Executor foreground;
    kairo::ExecutorConfig config;
    config.min_threads = 1;
    config.max_threads = 1;
    MIRA_CHECK(foreground.initialize(config));
    auto input = foreground.submit_auto([&] {
        InputEnvelope envelope;
        envelope.principal = principal;
        envelope.input_id = "input-contending-with-recovery";
        envelope.content = "inspect the network";
        return host.coordinator.submit_input(envelope);
    });
    MIRA_CHECK(inside_route.wait_for(3s) == std::future_status::ready);
    const auto advance = [&] {
        auto operation = make_control_context();
        operation.deadline = std::chrono::steady_clock::now() + 3s;
        return recovery.advance(principal, operation);
    };
    auto scan = storage.executor.submit_auto(advance);
    const bool yielded = scan.wait_for(2s) == std::future_status::ready;
    release.set_value();
    const auto blocked = scan.get();
    const auto routed = input.get();
    MIRA_CHECK(yielded && !blocked && blocked.error().code == ErrorCode::Unavailable &&
               blocked.error().retryable);
    MIRA_CHECK(routed && routed.value().stage == InputStage::Routed && routed.value().task_id);
    const auto next = storage.executor.submit_auto(advance).get();
    MIRA_CHECK(next && !next.value().scan_error && next.value().submissions.empty());
    MIRA_CHECK(foreground.shutdown(true) == kairo::ShutdownResult::Completed);
    return 0;
}

} // namespace

int main() try {
    if (const auto result = resumes_from_periodic_polls_with_current_authorization(); result != 0)
        return result;
    if (const auto result = overlaps_are_skipped_and_close_drains_the_active_scan(); result != 0)
        return result;
    if (const auto result = executor_rejection_and_shutdown_are_observable(); result != 0)
        return result;
    return recovery_yields_the_shared_worker_to_foreground_input();
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
} catch (...) {
    std::cerr << "memory recovery poller test raised an unknown exception\n";
    return 1;
}

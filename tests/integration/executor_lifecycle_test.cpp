#include "support/test.hpp"

#include <kairo/executor.hpp>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <future>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string_view>
#include <thread>

namespace {

class BlockingProbe final : public kairo::IBlockingIoWorker {
  public:
    explicit BlockingProbe(std::promise<void> &started) : started_(started) {}

    void run(kairo::StopToken stop_token) override {
        started_.set_value();
        std::unique_lock lock(mutex_);
        condition_.wait(lock, [&] { return stop_token.stop_requested() || wakeup_requested_; });
    }

    void wakeup() noexcept override {
        {
            std::lock_guard lock(mutex_);
            wakeup_requested_ = true;
        }
        condition_.notify_all();
    }

  private:
    std::promise<void> &started_;
    std::mutex mutex_;
    std::condition_variable condition_;
    bool wakeup_requested_ = false;
};

} // namespace

int main() {
    using namespace std::chrono_literals;

    // Hold the only admission slot until the competing submission has been made.
    kairo::Executor direct_executor;
    kairo::ExecutorConfig direct_config;
    direct_config.min_threads = 1;
    direct_config.max_threads = 1;
    direct_config.queue_capacity = 1;
    direct_config.max_in_flight_tasks = 1;
    MIRA_CHECK(direct_executor.initialize(direct_config));

    std::promise<void> admission_release;
    auto admission_release_future = admission_release.get_future().share();
    auto admission_blocker =
        direct_executor.submit([&admission_release_future] { admission_release_future.wait(); });
    auto capacity_rejection = direct_executor.submit([] { return 2; });
    admission_release.set_value();
    admission_blocker.get();
    MIRA_CHECK(capacity_rejection.wait_for(2s) == std::future_status::ready);
    bool saw_capacity = false;
    try {
        static_cast<void>(capacity_rejection.get());
    } catch (const kairo::CapacityExhaustedException &) {
        saw_capacity = true;
    }
    MIRA_CHECK(saw_capacity);
    MIRA_CHECK(direct_executor.get_in_flight_submissions() == 0);

    // An exception must settle the future and release the slot for reuse.
    auto failure = direct_executor.submit_auto([] { throw std::runtime_error("probe"); });
    bool saw_failure = false;
    try {
        failure.get();
    } catch (const std::runtime_error &error) {
        saw_failure = std::string_view{error.what()} == "probe";
    }
    MIRA_CHECK(saw_failure);
    auto recovered = direct_executor.submit_auto([] { return 3; });
    MIRA_CHECK(recovered.get() == 3);
    MIRA_CHECK(direct_executor.get_in_flight_submissions() == 0);

    kairo::SerialExecutionContext stopped_context;
    stopped_context.shutdown();
    auto stopped_future = direct_executor.submit_on(stopped_context, [] { return 1; });
    bool saw_context_stopped = false;
    try {
        static_cast<void>(stopped_future.get());
    } catch (const kairo::ExecutorStopping &) {
        saw_context_stopped = true;
    }
    MIRA_CHECK(saw_context_stopped);

    // Long-lived and timed paths have separate handles and must be stopped
    // before final facade shutdown; default-pool idle is not used as proof.
    std::promise<void> worker_started;
    auto worker_started_future = worker_started.get_future();
    kairo::BlockingIoConfig io_config;
    io_config.thread_name = "mira-m0-io";
    kairo::BlockingWorkerSpec worker_spec;
    worker_spec.name = "mira-m0-io";
    worker_spec.config = io_config;
    worker_spec.worker = std::make_unique<BlockingProbe>(worker_started);
    auto worker = direct_executor.start_worker(std::move(worker_spec));
    MIRA_CHECK(worker.started());
    MIRA_CHECK(worker_started_future.wait_for(2s) == std::future_status::ready);
    worker_started_future.get();
    worker.request_stop();
    worker.stop();
    MIRA_CHECK(!worker.status().is_running);

    std::atomic<std::uint64_t> realtime_cycles{0};
    kairo::RealtimeThreadConfig realtime_config;
    realtime_config.thread_name = "mira-m0-rt";
    realtime_config.cycle_period_ns = 1'000'000;
    realtime_config.cycle_callback = [&] {
        realtime_cycles.fetch_add(1, std::memory_order_relaxed);
    };
    MIRA_CHECK(direct_executor.register_realtime_task("mira-m0-rt", realtime_config));
    MIRA_CHECK(direct_executor.start_realtime_task("mira-m0-rt"));
    const auto realtime_deadline = std::chrono::steady_clock::now() + 2s;
    while (realtime_cycles.load(std::memory_order_relaxed) == 0 &&
           std::chrono::steady_clock::now() < realtime_deadline) {
        std::this_thread::yield();
    }
    MIRA_CHECK(realtime_cycles.load(std::memory_order_relaxed) > 0);
    direct_executor.stop_realtime_task("mira-m0-rt");

    auto delayed = direct_executor.submit_delayed(10'000, [] { return 7; });
    MIRA_CHECK(delayed.handle.cancel() == kairo::TimerOperationResult::CancelledBeforeDispatch);
    bool saw_timer_cancelled = false;
    try {
        static_cast<void>(delayed.future.get());
    } catch (const kairo::TaskCancelled &) {
        saw_timer_cancelled = true;
    }
    MIRA_CHECK(saw_timer_cancelled);
    MIRA_CHECK(direct_executor.shutdown(true) == kairo::ShutdownResult::Completed);

    // Pin the only worker until both cancellation requests have landed. This
    // distinguishes cooperative stop from cancellation before dispatch.
    kairo::Executor queued_cancel_executor;
    kairo::ExecutorConfig queued_cancel_config;
    queued_cancel_config.min_threads = 1;
    queued_cancel_config.max_threads = 1;
    queued_cancel_config.queue_capacity = 2;
    queued_cancel_config.max_in_flight_tasks = 2;
    MIRA_CHECK(queued_cancel_executor.initialize(queued_cancel_config));

    std::promise<void> occupier_started;
    auto occupier_started_future = occupier_started.get_future().share();
    std::promise<void> occupier_release;
    auto occupier_release_future = occupier_release.get_future().share();
    auto occupier = queued_cancel_executor.submit_cancellable([&](kairo::StopToken stop) {
        occupier_started.set_value();
        return occupier_release_future.wait_for(5s) == std::future_status::ready &&
               stop.stop_requested();
    });
    const auto started = occupier_started_future.wait_for(2s);
    if (started != std::future_status::ready) {
        occupier_release.set_value();
        static_cast<void>(occupier.future.get());
        MIRA_CHECK(started == std::future_status::ready);
    }
    occupier_started_future.get();

    auto victim = queued_cancel_executor.submit_with_handle([] { return 1; });
    const auto queued = queued_cancel_executor.request_task_cancel(victim.handle);
    const auto running = queued_cancel_executor.request_task_cancel(occupier.handle);
    occupier_release.set_value();
    MIRA_CHECK(occupier.future.wait_for(2s) == std::future_status::ready);
    MIRA_CHECK(occupier.future.get());
    MIRA_CHECK(running.result == kairo::TaskCancellationResult::RequestedRunning);
    MIRA_CHECK(queued.result == kairo::TaskCancellationResult::RequestedBeforeStart);
    MIRA_CHECK(queued_cancel_executor.request_task_cancel(occupier.handle).result ==
               kairo::TaskCancellationResult::AlreadyCompleted);
    bool victim_cancelled = false;
    try {
        MIRA_CHECK(victim.future.wait_for(2s) == std::future_status::ready);
        static_cast<void>(victim.future.get());
    } catch (const kairo::TaskCancelled &) {
        victim_cancelled = true;
    }
    MIRA_CHECK(victim_cancelled);
    MIRA_CHECK(queued_cancel_executor.get_in_flight_submissions() == 0);
    MIRA_CHECK(queued_cancel_executor.shutdown(true) == kairo::ShutdownResult::Completed);
    return 0;
}

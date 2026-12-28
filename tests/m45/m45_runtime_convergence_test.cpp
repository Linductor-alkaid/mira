#include "support/runtime_executor.hpp"
#include "support/test.hpp"

#include <mira/adapters/simulator/simulator_environment.hpp>
#include <mira/runtime.hpp>

#include <chrono>
#include <future>
#include <memory>
#include <stdexcept>
#include <string>

namespace {
using namespace mira;
using namespace std::chrono_literals;

Error probe_error(ErrorCode code, std::string message) {
    Error error;
    error.code = code;
    error.domain = "mira.m45.runtime-convergence-test";
    error.safe_message = std::move(message);
    return error;
}

class ProbeEnvironment final : public IEnvironment {
  public:
    EnvironmentCapabilities capabilities() const override { return simulator.capabilities(); }

    Result<Observation> observe(const ObservationRequest &request,
                                const OperationContext &context) override {
        return simulator.observe(request, context);
    }

    Result<ExecutionReceipt> execute(const InputSequence &input,
                                     const OperationContext &context) override {
        return simulator.execute(input, context);
    }

    Result<void> interrupt(const OperationContext &) override {
        ++interrupts;
        return on_interrupt ? on_interrupt() : Result<void>{};
    }

    std::function<Result<void>()> on_interrupt;
    std::atomic<unsigned> interrupts{0};

  private:
    adapters::simulator::SimulatorEnvironment simulator{
        adapters::simulator::SimulatorSetup::single_display()};
};

int cancellation_and_late_completion_cannot_reopen() {
    mira::testing::RuntimeExecutor owner(1, 16, 32);
    MiraRuntime runtime(owner.executor);
    MIRA_CHECK(runtime.initialize());
    const auto environment = std::make_shared<ProbeEnvironment>();
    const auto session = runtime.open_session(environment);
    MIRA_CHECK(session && session.value().command.outcome(2s));
    const auto task = runtime.submit_task(
        session.value().id, TaskSpec{.goal = "cancelled task", .user_constraints = {}});
    MIRA_CHECK(task && task.value().command.outcome(2s));

    const auto operation = runtime.begin_operation(task.value().id, StepId::generate());
    MIRA_CHECK(operation);
    const auto cancelled = runtime.cancel_task(task.value().id);
    MIRA_CHECK(cancelled &&
               cancelled.value().outcome(2s).value().status == SettlementStatus::Applied);
    MIRA_CHECK(runtime.task_snapshot(task.value().id).value().state == TaskState::Cancelled);

    const auto late = runtime.admit_operation_completion(operation.value());
    MIRA_CHECK(late);
    const auto late_outcome = late.value().outcome(2s);
    MIRA_CHECK(late_outcome && late_outcome.value().status == SettlementStatus::NoOp &&
               late_outcome.value().error &&
               late_outcome.value().error->code == ErrorCode::StaleObservation);
    const auto reopen = runtime.begin_operation(task.value().id, StepId::generate());
    MIRA_CHECK(!reopen && reopen.error().code == ErrorCode::InvalidState);

    MIRA_CHECK(runtime.request_shutdown() && runtime.finish_shutdown().clean);
    MIRA_CHECK(!runtime.initialize());
    return 0;
}

int pausing_one_task_leaves_other_work_active() {
    mira::testing::RuntimeExecutor owner(1, 16, 32);
    MiraRuntime runtime(owner.executor);
    MIRA_CHECK(runtime.initialize());
    const auto environment = std::make_shared<ProbeEnvironment>();
    const auto session = runtime.open_session(environment);
    MIRA_CHECK(session && session.value().command.outcome(2s));
    const auto task = runtime.submit_task(
        session.value().id, TaskSpec{.goal = "paused task", .user_constraints = {}});
    MIRA_CHECK(task && task.value().command.outcome(2s));

    const auto before = runtime.begin_operation(task.value().id, StepId::generate());
    MIRA_CHECK(before);
    const auto other = runtime.submit_task(session.value().id, {"independent work", {}});
    MIRA_CHECK(other && other.value().command.outcome(2s));
    const auto paused = runtime.pause_task(task.value().id);
    MIRA_CHECK(paused && paused.value().outcome(2s).value().status == SettlementStatus::Applied);
    const auto independent = runtime.begin_operation(other.value().id, StepId::generate());
    MIRA_CHECK(independent);
    MIRA_CHECK(runtime.task_snapshot(task.value().id).value().state == TaskState::Paused);
    MIRA_CHECK(environment->interrupts == 0);

    const auto denied = runtime.begin_operation(task.value().id, StepId::generate());
    MIRA_CHECK(!denied && denied.error().code == ErrorCode::InvalidState);
    const auto stale = runtime.admit_operation_completion(before.value());
    MIRA_CHECK(stale && stale.value().outcome(2s).value().status == SettlementStatus::NoOp);

    const auto resume = runtime.resume_task(task.value().id);
    MIRA_CHECK(resume && resume.value().outcome(2s).value().status == SettlementStatus::Applied);
    MIRA_CHECK(runtime.task_snapshot(task.value().id).value().state == TaskState::Observing);
    MIRA_CHECK(runtime.task_snapshot(other.value().id).value().state == TaskState::Idle);
    const auto settled = runtime.admit_operation_completion(independent.value());
    MIRA_CHECK(settled && settled.value().outcome(2s).value().status == SettlementStatus::Applied);
    MIRA_CHECK(environment->interrupts == 0);
    const auto after = runtime.begin_operation(task.value().id, StepId::generate());
    MIRA_CHECK(after);
    const auto completion = runtime.admit_operation_completion(after.value());
    MIRA_CHECK(completion &&
               completion.value().outcome(2s).value().status == SettlementStatus::Applied);

    MIRA_CHECK(runtime.request_shutdown() && runtime.finish_shutdown().clean);
    return 0;
}

int rejection_timeout_and_shutdown_do_not_overlap() {
    std::promise<void> entered;
    std::promise<void> release;
    const auto entered_future = entered.get_future();
    const auto released = release.get_future().share();
    struct ReleaseOnExit final {
        std::promise<void> &release;
        bool opened = false;
        void open() {
            if (!opened) {
                opened = true;
                release.set_value();
            }
        }
        ~ReleaseOnExit() { open(); }
    } release_on_exit{release};

    mira::testing::RuntimeExecutor owner(1, 32, 8);
    MiraRuntime runtime(owner.executor);
    MIRA_CHECK(runtime.initialize());
    auto blocked_environment = std::make_shared<ProbeEnvironment>();
    blocked_environment->on_interrupt = [&]() -> Result<void> {
        entered.set_value();
        if (released.wait_for(5s) != std::future_status::ready)
            return probe_error(ErrorCode::DeadlineExceeded, "interrupt gate timed out");
        return {};
    };
    auto blocked = runtime.open_session(blocked_environment);
    MIRA_CHECK(blocked && blocked.value().command.outcome(2s));
    auto active_environment = std::make_shared<ProbeEnvironment>();
    auto active = runtime.open_session(active_environment);
    MIRA_CHECK(active && active.value().command.outcome(2s));
    auto task = runtime.submit_task(active.value().id,
                                    TaskSpec{.goal = "bounded shutdown", .user_constraints = {}});
    MIRA_CHECK(task && task.value().command.outcome(2s));

    const auto close = runtime.close_session(blocked.value().id);
    MIRA_CHECK(close && entered_future.wait_for(2s) == std::future_status::ready);
    std::vector<CommandHandle> queued;
    for (unsigned index = 0; index < 7; ++index) {
        auto pause = runtime.pause_task(task.value().id);
        MIRA_CHECK(pause);
        queued.push_back(pause.value());
    }
    const auto overflow = runtime.pause_task(task.value().id);
    MIRA_CHECK(!overflow && overflow.error().code == ErrorCode::ResourceExhausted);
    const auto timed_out = close.value().outcome(1ms);
    MIRA_CHECK(!timed_out && timed_out.error().code == ErrorCode::DeadlineExceeded);
    const auto shutdown = runtime.request_shutdown();
    MIRA_CHECK(!shutdown && shutdown.error().code == ErrorCode::ResourceExhausted);
    MIRA_CHECK(runtime.state() == RuntimeState::Stopping);
    MIRA_CHECK(!runtime.open_session(std::make_shared<ProbeEnvironment>()));
    MIRA_CHECK(!runtime.begin_operation(task.value().id, StepId::generate()));

    release_on_exit.open();
    const auto report = runtime.finish_shutdown();
    MIRA_CHECK(report.clean && report.state == RuntimeState::Stopped);
    MIRA_CHECK(runtime.task_snapshot(task.value().id).value().state == TaskState::Cancelled);
    MIRA_CHECK(!runtime.initialize());
    for (const auto &command : queued) {
        MIRA_CHECK(command.receipt(0ms));
        MIRA_CHECK(command.outcome(0ms));
    }
    return 0;
}

int shutdown_exception_is_visible_and_not_reopenable() {
    mira::testing::RuntimeExecutor owner(1, 16, 32);
    MiraRuntime runtime(owner.executor);
    MIRA_CHECK(runtime.initialize());
    auto environment = std::make_shared<ProbeEnvironment>();
    environment->on_interrupt = []() -> Result<void> {
        throw std::runtime_error("private platform failure");
    };
    const auto session = runtime.open_session(environment);
    MIRA_CHECK(session && session.value().command.outcome(2s));

    const auto shutdown = runtime.request_shutdown();
    MIRA_CHECK(shutdown);
    const auto outcome = shutdown.value().outcome(2s);
    MIRA_CHECK(outcome && outcome.value().status == SettlementStatus::Failed &&
               outcome.value().error && outcome.value().error->code == ErrorCode::Internal &&
               outcome.value().error->safe_message.find("private platform failure") ==
                   std::string::npos);
    const auto report = runtime.finish_shutdown();
    MIRA_CHECK(!report.clean && report.state == RuntimeState::Failed);
    MIRA_CHECK(!runtime.request_shutdown());
    MIRA_CHECK(!runtime.initialize());
    return 0;
}

} // namespace

int main() {
    MIRA_CHECK(cancellation_and_late_completion_cannot_reopen() == 0);
    MIRA_CHECK(pausing_one_task_leaves_other_work_active() == 0);
    MIRA_CHECK(rejection_timeout_and_shutdown_do_not_overlap() == 0);
    MIRA_CHECK(shutdown_exception_is_visible_and_not_reopenable() == 0);
    return 0;
}

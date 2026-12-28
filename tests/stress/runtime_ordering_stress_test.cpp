#include "support/runtime_executor.hpp"
#include "support/test.hpp"

#include <mira/adapters/simulator/simulator_environment.hpp>
#include <mira/runtime.hpp>

#include <chrono>
#include <memory>
#include <vector>

int main() {
    using namespace std::chrono_literals;
    using namespace mira;
    constexpr std::size_t kCommandCount = 10'000;

    mira::testing::RuntimeExecutor owner(2, 8, kCommandCount + 8);
    MiraRuntime runtime(owner.executor);
    auto environment = std::make_shared<adapters::simulator::SimulatorEnvironment>(
        adapters::simulator::SimulatorSetup::single_display());
    const auto session = runtime.initialize(environment, 2s);
    MIRA_CHECK(session);
    const auto task = runtime.submit_task(TaskSpec{.goal = "observe", .user_constraints = {}});
    MIRA_CHECK(task);
    const auto admitted = task.value().command.outcome(2s);
    MIRA_CHECK(admitted && admitted.value().status == SettlementStatus::Applied);
    MIRA_CHECK(admitted.value().task && admitted.value().task->session_id == session.value());
    const auto id = task.value().id;
    const auto delayed = runtime.begin_operation(id, StepId::generate());
    MIRA_CHECK(delayed);

    // Queue the whole batch before observing any receipts. The last completion
    // is late, not a duplicate: its operation has never been settled.
    std::vector<CommandHandle> commands;
    commands.reserve(kCommandCount);
    for (std::size_t i = 0; i < kCommandCount - 2; ++i) {
        const auto operation = runtime.begin_operation(id, StepId::generate());
        MIRA_CHECK(operation);
        const auto completion = runtime.admit_operation_completion(operation.value());
        MIRA_CHECK(completion);
        commands.push_back(completion.value());
    }
    const auto terminal = runtime.complete_task(id, {TaskState::Completed, {}});
    MIRA_CHECK(terminal);
    commands.push_back(terminal.value());
    const auto late = runtime.admit_operation_completion(delayed.value());
    MIRA_CHECK(late);
    commands.push_back(late.value());

    auto sequence = admitted.value().task->control_sequence;
    for (const auto &command : commands) {
        const auto receipt = command.receipt(30s);
        MIRA_CHECK(receipt && receipt.value().status == ReceiptStatus::Accepted);
        ++sequence;
        MIRA_CHECK(receipt.value().control_sequence == sequence);
        const auto result = command.outcome(30s);
        MIRA_CHECK(result && result.value().task && result.value().task->id == id);
        if (command.id() == late.value().id()) {
            MIRA_CHECK(result.value().status == SettlementStatus::NoOp);
            MIRA_CHECK(result.value().error &&
                       result.value().error->code == ErrorCode::StaleObservation);
            MIRA_CHECK(result.value().task->state == TaskState::Completed);
            MIRA_CHECK(result.value().task->control_sequence == sequence - 1);
        } else {
            MIRA_CHECK(result.value().status == SettlementStatus::Applied);
            MIRA_CHECK(result.value().task->control_sequence == sequence);
        }
    }
    const auto snapshot = runtime.task_snapshot(id);
    MIRA_CHECK(snapshot && snapshot.value().state == TaskState::Completed);
    MIRA_CHECK(snapshot.value().control_sequence == sequence - 1);
    const auto report = runtime.finish_shutdown();
    MIRA_CHECK(report.clean && report.state == RuntimeState::Stopped &&
               report.pending_commands == 0);
    return 0;
}

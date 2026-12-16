#include "support/test.hpp"
#include <atomic>
#include <kairo/executor.hpp>
#include <mira/managed_conversation.hpp>
#include <stdexcept>

int main() {
    using namespace mira;
    using Storage = ManagedConversation::TurnPersistence;
    using Permit = ManagedConversation::TurnPermit;
    using namespace std::chrono_literals;
    kairo::Executor executor;
    MIRA_CHECK(executor.initialize(kairo::ExecutorConfig{}));
    for (const auto mode :
         {"ok", "rejected", "stage-throw", "no-write", "uncertain", "persist-throw", "ack-throw",
          "cancelled", "expired", "takeover", "worker-throw"}) {
        const std::string_view scenario{mode};
        int persisted = 0, announced = 0;
        std::atomic_bool released{false};
        std::atomic_int calls{0};
        kairo::TaskSubmission<void> task;
        Permit retained;
        const auto result = ManagedConversation::admit_turn(
            [&](Permit permit) {
                retained = permit;
                if (scenario == "rejected")
                    return false;
                task = executor.submit_cancellable([&, permit](kairo::StopToken stop) {
                    auto context = make_control_context();
                    if (scenario == "expired")
                        context.deadline = Timestamp::now().monotonic;
                    context.cancellation_requested = [&] {
                        return stop.stop_requested() || scenario == "cancelled" ||
                               scenario == "takeover";
                    };
                    if (!permit(context))
                        return;
                    if (!released.load())
                        throw std::logic_error("ran before receipt");
                    ++calls;
                    if (scenario == "worker-throw")
                        throw std::runtime_error("driver failed");
                });
                if (scenario == "stage-throw")
                    throw std::runtime_error("private details");
                return true;
            },
            [&] {
                ++persisted;
                if (scenario == "uncertain")
                    return Storage::Uncertain;
                if (scenario == "persist-throw")
                    throw std::runtime_error("private details");
                return scenario == "no-write" ? Storage::NotWritten : Storage::Accepted;
            },
            [&] {
                ++announced;
                if (scenario == "ack-throw")
                    throw std::runtime_error("private details");
                released = true;
            });
        bool threw = false;
        if (task.future.valid()) {
            MIRA_CHECK(task.future.wait_for(3s) == std::future_status::ready);
            try {
                task.future.get();
            } catch (const std::runtime_error &) {
                threw = true;
            }
        }
        MIRA_CHECK(threw == (scenario == "worker-throw"));
        MIRA_CHECK(calls == (scenario == "ok" || threw ? 1 : 0));
        MIRA_CHECK(persisted == (scenario == "rejected" || scenario == "stage-throw" ? 0 : 1));
        MIRA_CHECK(announced == (persisted && scenario != "persist-throw" &&
                                         scenario != "uncertain" && scenario != "no-write"
                                     ? 1
                                     : 0));
        MIRA_CHECK(result.has_value() == released.load());
        if (!result) {
            MIRA_CHECK((result.error().code == ErrorCode::ExecutionUncertain) ==
                       (scenario == "uncertain" || scenario == "persist-throw" ||
                        scenario == "ack-throw"));
            MIRA_CHECK(result.error().safe_message.find("private") == std::string::npos);
        }
        MIRA_CHECK(!retained(make_control_context()));
    }
    MIRA_CHECK(!ManagedConversation::admit_turn({}, {}, {}));
    // Cancel a worker that has actually entered the wait during persistence.
    std::promise<void> waiting;
    auto entered = waiting.get_future();
    kairo::TaskSubmission<bool> driver;
    bool cancelled = false;
    auto result = ManagedConversation::admit_turn(
        [&](Permit permit) {
            driver = executor.submit_cancellable([&, permit](kairo::StopToken stop) {
                auto context = make_control_context();
                bool notified = false;
                context.cancellation_requested = [&] {
                    if (!notified) {
                        waiting.set_value();
                        notified = true;
                    }
                    return stop.stop_requested();
                };
                return permit(context);
            });
            return true;
        },
        [&] {
            if (entered.wait_for(3s) != std::future_status::ready)
                return Storage::NotWritten;
            (void)executor.request_task_cancel(driver.handle);
            cancelled =
                driver.future.wait_for(3s) == std::future_status::ready && !driver.future.get();
            return Storage::NotWritten;
        },
        [] {});
    MIRA_CHECK(!result && cancelled);
    executor.shutdown(true);
    return 0;
}

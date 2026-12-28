#pragma once

#include <mira/action_journal.hpp>

#include <functional>
#include <memory>

namespace mira {

// Reserve one input sequence until the dispatch result is recorded. Recheck
// the task after durable start; the adapter checks the observed epoch at input.
class IActionDispatchLease {
  public:
    virtual ~IActionDispatchLease() = default;
    [[nodiscard]] virtual Result<void> validate(const ActionIntent &intent,
                                                const OperationContext &context) = 0;
};

using ActionLeaseAcquirer = std::function<Result<std::unique_ptr<IActionDispatchLease>>(
    const ActionIntent &, const OperationContext &)>;

// Journal identity and the disposition actually recorded, not the platform's free text.
struct JournaledActionResult final {
    ActionId action_id;
    ExecutionStatus status;
};

// Synchronous bounded protocol, invoked by an Executor-managed loop. Owns
// the injected store, never an Executor or a background worker. Each dispatch
// owns a one-action journal, so local journal state does not grow per session.
// A dispatcher is bound to a runtime and session; construct one per
// task. It must share the loop's event stream for checkpoint/recovery.
class JournaledActionDispatcher final {
  public:
    JournaledActionDispatcher(RuntimeId runtime, SessionId session,
                              std::shared_ptr<IEventStore> events, ActionLeaseAcquirer acquire);

    [[nodiscard]] Result<JournaledActionResult> dispatch(IEnvironment &environment,
                                                         InputSequence input,
                                                         const OperationContext &context,
                                                         EnvironmentEpoch observed_epoch);

  private:
    RuntimeId runtime_;
    SessionId session_;
    std::shared_ptr<IEventStore> events_;
    ActionLeaseAcquirer acquire_;
};

} // namespace mira

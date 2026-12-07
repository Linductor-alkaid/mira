#pragma once

#include <mira/goal_dispatch_poller.hpp>
#include <mira/runtime.hpp>

namespace mira::storage {

Result<GoalDispatchSubmission> submit_coordinated_goal_task(MiraRuntime &, InteractionCoordinator &,
                                                            SessionId, const PrincipalContext &,
                                                            TaskSpec, const OperationContext &);

} // namespace mira::storage

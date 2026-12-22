#pragma once

#include <mira/goal_commitment_recording.hpp>
#include <mira/model_provider.hpp>

namespace mira {

struct GoalCommitmentModelConfig final {
    ModelProfile model;
    // Creates one provider per classification. The provider shares the source
    // operation's cancellation and deadline through the Gateway request.
    std::function<Result<std::unique_ptr<IModelProvider>>(const OperationContext &)>
        create_provider;
    std::uint64_t max_output_tokens = 2048;
    // Enables local calendar proposals. The host supplies the zone snapshot;
    // the classifier fills in local_time_of_day and weekdays from the answer.
    std::optional<GoalCalendarRule> calendar_zone = std::nullopt;
};

// Pass to the commitment poller after authorizing disclosure of the source
// answer to this model. Produces proposals for the existing evidence recorder.
[[nodiscard]] GoalCommitmentClassifier
make_model_goal_commitment_classifier(kairo::Executor &, GoalCommitmentModelConfig);

} // namespace mira

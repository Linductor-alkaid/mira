#include <mira/adapters/mirador/visual_session.hpp>

#include <utility>

namespace mira::perception {
VisualSession::VisualSession(mirador::PerceptionSession compute,
                             std::optional<mirador::ContinuousPerception> continuous)
    : compute_(std::move(compute)), continuous_(std::move(continuous)) {}

mirador::Result<VisualSession>
VisualSession::create(mirador::PerceptionSessionOptions options,
                      std::optional<mirador::ContinuousPerceptionOptions> continuous) {
    if (options.source_id.empty() || (continuous && !continuous->source_id.empty() &&
                                      continuous->source_id != options.source_id)) {
        return mirador::Status{mirador::ErrorCode::kInvalidArgument,
                               "invalid visual source binding"};
    }
    auto compute = mirador::PerceptionSession::create(std::move(options));
    if (!compute)
        return compute.status();
    std::optional<mirador::ContinuousPerception> state;
    if (continuous) {
        continuous->source_id = compute.value().source_id();
        auto created = mirador::ContinuousPerception::create(std::move(*continuous));
        if (!created)
            return created.status();
        state = created.take_value();
    }
    return VisualSession{compute.take_value(), std::move(state)};
}

mirador::Result<void> VisualSession::reset_source() {
    // Replacing the session also discards change signatures and object IDs.
    // Prepare first so a rejected replacement cannot split the two epochs.
    auto fresh = mirador::PerceptionSession::create({compute_.source_id(),
                                                     compute_.frame_cache().max_bytes(),
                                                     compute_.result_cache().max_bytes()});
    if (!fresh)
        return fresh.status();
    compute_ = fresh.take_value();
    if (continuous_)
        (void)continuous_->notify_source_reset();
    return {};
}
} // namespace mira::perception

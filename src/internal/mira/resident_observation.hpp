#pragma once
#include <mira/environment.hpp>

namespace mira::perception {

// Sample identity is scoped to a live, authorized source. The platform frame
// counter is independent of the recognizer's logical frame sequence.
struct SceneStamp {
    std::string source;
    std::uint64_t epoch = 0, sequence = 0, gap = 0;
    std::chrono::steady_clock::time_point captured{};
    bool complete = false;
};

// Recheck against the live source after projecting, including the original
// capture time: a later analysis completion cannot renew an older frame.
[[nodiscard]] inline bool can_reuse(const SceneStamp &sample, const SceneStamp &live,
                                    const ObservationRequest &request,
                                    std::chrono::steady_clock::time_point started,
                                    std::chrono::steady_clock::time_point now) {
    if (!sample.complete || !live.complete || sample.source.empty() || !sample.epoch ||
        !sample.sequence || sample.source != live.source || sample.epoch != live.epoch ||
        sample.sequence != live.sequence || sample.gap != live.gap ||
        sample.captured != live.captured || sample.captured == decltype(now){} ||
        sample.captured > now || started > now || request.baseline || !request.regions.empty())
        return false;
    if (request.mode != ObservationMode::Full && request.mode != ObservationMode::Verification)
        return false;
    if (request.mode == ObservationMode::Verification && sample.captured <= started)
        return false;
    if (request.max_age.count() == 0)
        return sample.captured > started;
    return now - sample.captured <= request.max_age;
}

// Shared by exploration and workflow recovery. The adapter owns source
// authorization. Consumers still check every supplied observation component.
[[nodiscard]] inline Result<Observation> observe_scene(IEnvironment &environment,
                                                       ObservationRequest request,
                                                       const OperationContext &context) {
    request.required.perception = 1;
    auto result = environment.observe(request, context);
    if (!result)
        return result;
    const auto now = Timestamp::now();
    const auto reject = [](ErrorCode code) {
        Error error;
        error.code = code;
        error.safe_message = "current perception evidence unavailable";
        return error;
    };
    if (context.cancelled_or_expired(now))
        return reject(context.expired(now) ? ErrorCode::DeadlineExceeded : ErrorCode::Cancelled);
    const auto &observation = result.value();
    const bool fresh_capture =
        request.mode == ObservationMode::Verification || request.max_age.count() == 0;
    // Zero means capture on this operation, not zero transport latency.
    if (request.max_age.count() == 0)
        request.max_age = std::chrono::ceil<std::chrono::milliseconds>(
            now.monotonic - context.started_at.monotonic);
    if (observation.session_id != context.session || !observation.environment_epoch ||
        !evaluate_observation(observation, request, now).satisfies_request)
        return reject(ErrorCode::InvalidObservation);
    for (const auto &item : observation.perception) {
        if (item.quality != ComponentQuality::Good || item.provenance.source.empty() ||
            item.provenance.source != observation.perception.front().provenance.source ||
            item.environment_epoch != observation.environment_epoch)
            return reject(ErrorCode::InvalidObservation);
        if (fresh_capture &&
            item.capture.normalized_begin.monotonic <= context.started_at.monotonic)
            return reject(ErrorCode::StaleObservation);
    }
    return result;
}
} // namespace mira::perception

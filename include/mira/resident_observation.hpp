#pragma once
#include <mira/observation.hpp>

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
    if (request.mode == ObservationMode::Verification || request.max_age.count() == 0)
        return sample.captured > started;
    return now - sample.captured <= request.max_age;
}
} // namespace mira::perception

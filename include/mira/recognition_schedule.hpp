#pragma once

#include <chrono>
#include <optional>

namespace mira::perception {

// One decision per captured frame. Only a cumulative change can be
// narrowed to a region by the adapter. A fresh request needs a full scan.
struct RecognitionSignals {
    using Time = std::chrono::steady_clock::time_point;
    Time captured;
    std::optional<Time> recognized;
    std::chrono::milliseconds refresh;
    bool confirming = false;
    bool tracking_uncertain = false;
    bool changed = false;
    bool media_only = false;
    bool fresh_requested = false;
};

struct RecognitionPlan {
    bool recognize;
    bool allow_region;
    const char *reason;
};

[[nodiscard]] constexpr RecognitionPlan schedule_recognition(const RecognitionSignals &frame) {
    if (frame.fresh_requested)
        return {true, false, "fresh_observation"};
    if (frame.confirming)
        return {true, false, "confirmation_pending"};
    if (!frame.recognized || frame.captured < *frame.recognized ||
        frame.captured - *frame.recognized >= frame.refresh)
        return {true, false, "age_or_bootstrap"};
    if (frame.tracking_uncertain)
        return {true, false, "tracking_revalidation"};
    if (frame.changed && !frame.media_only)
        return {true, true, "cumulative_change"};
    return {false, false, "sampling_unknown"};
}

} // namespace mira::perception

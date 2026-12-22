#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <mira/model_contracts.hpp>
#include <optional>
#include <string>

namespace mira {

// UI-only, explicitly unvalidated text accumulation. A preview is never a
// decision source, never enters Memory and never triggers tools or actions.
struct UnvalidatedModelPreview final {
    std::string text;
    std::size_t dropped_updates = 0;
    bool truncated = false;
};

// Called on the transport execution context. Post the bounded snapshot to an
// executor::comm primitive; do not block or run business handlers here.
// An empty snapshot starts a new request/attempt. Only canonical terminal
// responses may enter history, memory, or tool execution.
using ModelPreviewSink =
    std::function<void(const ModelRequestId &, const UnvalidatedModelPreview &)>;

// Optional, UI-only thinking channel. Contains only provider-exposed plain
// reasoning text; never signatures, encrypted content or redacted payloads.
// Parser accessors return pending fragments; the provider sink receives a
// complete rolling UTF-8 snapshot, at most 16KiB. Empty clears a new attempt.
struct UnvalidatedModelThinkingPreview final {
    std::string text;
    std::size_t dropped_updates = 0;
    bool truncated = false;
};
using ModelThinkingPreviewSink =
    std::function<void(const ModelRequestId &, const UnvalidatedModelThinkingPreview &)>;

// Counts and terminal classification for EventStore summaries.
struct SseStreamStats final {
    std::uint64_t stream_sequence = 0; // Local monotonic sequence.
    std::optional<std::int64_t> last_remote_sequence;
    std::size_t events = 0;
    std::size_t bytes = 0;
    std::size_t text_deltas = 0;
    std::size_t preview_drops = 0;
    std::size_t duplicate_events_collapsed = 0;
    bool terminal_seen = false;
    bool cancel_seen = false;
    std::size_t thinking_preview_drops = 0;
};

} // namespace mira

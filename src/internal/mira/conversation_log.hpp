#pragma once

#include <mira/environment.hpp>
#include <mira/event_store.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace mira {

// ---------------------------------------------------------------------------
// Conversation view projection (DEC-016)
// ---------------------------------------------------------------------------

// One user-visible line of the session conversation. The event store remains
// the only source of truth (RULE-07); this view is a rebuildable projection,
// never a second store. `session_sequence` echoes the source envelope's
// sequence so downstream projections (e.g. M17 conversation segmentation) can
// stamp rebuild watermarks without re-reading the store.
struct ConversationEntry final {
    enum class Kind : std::uint8_t { UserMessage, AssistantSpeech, LoopOutcome };
    Kind kind = Kind::UserMessage;
    Timestamp recorded_at;
    std::string text;
    EventId origin;
    SessionSequence session_sequence = 0;
    // Unrendered AssistantSpeech text, empty when the turn only used tools.
    std::string spoken_text{};
};

// Trusted host entry for an already settled successful external dialog.
// The caller authorizes context.session and context.task. On a durable receipt,
// hand the same session, task and epoch to Memory Agent Record.
[[nodiscard]] Result<AppendReceipt> append_answered_conversation(IEventStore &store,
                                                                 RuntimeId runtime,
                                                                 EventId settlement,
                                                                 const OperationContext &context);

// External hosts that keep a product session after deleting its history can
// rotate the backing memory session after completing exact-scope erasure.
// Serialize reads and rotations with that product session's driver admission.
[[nodiscard]] Result<SessionId> conversation_memory_session(const IEventStore &store,
                                                            SessionId product_session);
[[nodiscard]] Result<AppendReceipt>
append_conversation_memory_reset(IEventStore &store, RuntimeId runtime, SessionId product_session,
                                 SessionId erased_session, SessionId next_session);

// Shared reducer for bounded consumers of conversation evidence. Unrelated
// event types produce an empty optional.
[[nodiscard]] Result<std::optional<ConversationEntry>>
project_conversation_entry(const EventEnvelope &envelope);

// Rebuilds the conversation view for one session from `UserMessageInjected`,
// internal `RoleMessageInjected`, `AssistantSpeech` (both ConversationLoop, DEC-104) and both `LoopSettled`
// (AgentLoop) and `ConversationSettled` (ConversationLoop) events in session
// order. Recognized events with unreadable required payloads fail closed;
// unrelated event types are skipped without parsing their payloads.
[[nodiscard]] Result<std::vector<ConversationEntry>>
build_conversation_view(const IEventStore &store, const SessionId &session);

} // namespace mira

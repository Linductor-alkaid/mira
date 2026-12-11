#pragma once

#include <mira/memory_agent.hpp>
#include <mira/sqlite_conversation_index.hpp>
#include <mira/text_segmentation.hpp>

#include <algorithm>
#include <iterator>
#include <stdexcept>
#include <utility>

namespace memory_chat_history {
using namespace mira;

struct History {
    std::vector<ContextItem> items;
    std::vector<ConversationSegmentEntry> user_turns;
};

template <class T> T read(Result<T> result) {
    if (!result)
        throw std::runtime_error("conversation history: " + result.error().safe_message);
    return std::move(result).value();
}

inline SessionSequence advance(SqliteConversationIndex &index, const IEventStore &events,
                               const PrincipalContext &principal, const OperationContext &context) {
    ConversationIndexProgress progress;
    do {
        progress = read(index.advance(principal.tenant_id, context.session, events, context));
    } while (progress.through < progress.snapshot_through);
    return progress.through;
}

inline History recall(SqliteConversationIndex &index, const IEventStore &events,
                      const PrincipalContext &principal, SessionId session,
                      std::string_view message) {
    constexpr RetrievalBudget budget{.top_k = 4, .token_budget = 2048};
    ContextQuery query;
    query.session = session;
    query.scopes = {memory_session_scope(principal, session)};
    auto recent = read(index.retrieve(query, budget));
    query.text = truncate_utf8(message.substr(0, message.find('\0')), 4096);
    ContextRetrievalResult matches;
    if (!query.text.empty())
        matches = read(index.retrieve(query, budget));

    std::vector<ContextAssetId> selected;
    History history;
    std::uint64_t remaining = budget.token_budget;
    const auto append = [&](std::vector<ContextCandidate> &candidates, std::size_t limit) {
        for (auto &candidate : candidates) {
            if (selected.size() == limit)
                break;
            if (std::ranges::find(selected, candidate.asset_id) != selected.end())
                continue;
            const auto cost = std::max<std::uint64_t>(16, candidate.text.size() / 4 + 8);
            if (cost > remaining)
                continue;
            std::erase_if(candidate.turns, [](const auto &turn) {
                return turn.kind == ConversationEntry::Kind::LoopOutcome;
            });
            if (candidate.turns.empty())
                continue;
            for (auto &turn : candidate.turns) {
                if (turn.recorded_at != WallTimePoint{} || turn.session_sequence == 0)
                    continue;
                EventSliceQuery source;
                source.session_id = session;
                source.after_sequence = turn.session_sequence - 1;
                source.through_sequence = turn.session_sequence;
                source.limit = 1;
                source.scan_limit = 1;
                const auto page = events.read_slice(source);
                if (!page || page.value().events.size() != 1 ||
                    page.value().events.front().event_id != turn.origin)
                    continue;
                const auto original = project_conversation_entry(page.value().events.front());
                if (original && original.value() && original.value()->kind == turn.kind)
                    turn.recorded_at = original.value()->recorded_at.wall;
            }
            auto replay = context_items_from_candidate(candidate);
            for (const auto &turn : candidate.turns) {
                if (turn.kind == ConversationEntry::Kind::UserMessage)
                    history.user_turns.push_back(turn);
            }
            history.items.insert(history.items.end(), std::make_move_iterator(replay.begin()),
                                 std::make_move_iterator(replay.end()));
            selected.push_back(candidate.asset_id);
            remaining -= cost;
        }
    };
    // Preserve recent continuity, reserve one slot for a relevant older segment,
    // and use a fourth recent segment if there is no distinct match. Gateway
    // orders the native replay items by their original session sequence.
    append(recent.candidates, budget.top_k - 1);
    append(matches.candidates, budget.top_k);
    append(recent.candidates, budget.top_k);
    return history;
}
} // namespace memory_chat_history

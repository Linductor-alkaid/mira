#pragma once

#include <mira/memory_agent.hpp>
#include <mira/sqlite_conversation_index.hpp>
#include <mira/text_segmentation.hpp>

#include <algorithm>
#include <iterator>
#include <stdexcept>
#include <utility>

namespace mira::dialog_history {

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

// Keep both the opening context and the final question across UTF-8 boundaries.
inline std::string ends(std::string_view text, std::size_t limit, std::string_view marker) {
    if (text.size() <= limit)
        return std::string(text);
    if (limit < marker.size())
        return {};
    const auto room = limit - marker.size();
    auto tail = text.size() - room / 2;
    while (tail < text.size() && (static_cast<unsigned char>(text[tail]) & 0xc0) == 0x80)
        ++tail;
    return std::string(truncate_utf8(text, room - room / 2)) + std::string(marker) +
           std::string(text.substr(tail));
}

inline History recall(SqliteConversationIndex &index, const IEventStore &events,
                      const PrincipalContext &principal, SessionId session,
                      std::string_view message, std::uint64_t window, std::uint64_t output,
                      bool expand) {
    // Candidate selection only. Gateway accounts for framing, tools and all other
    // sources for every request, including the next turn after a tool call.
    auto available = window - std::min(window, output);
    // A long message may be replaced by reading notes before the answer.
    // Keep history candidates for that pass even if the source fills the window.
    available -= std::min<std::uint64_t>(available / 2, message.size());
    if (!available)
        return {};
    const RetrievalBudget budget{.top_k = 4, .token_budget = available};
    ContextQuery query;
    query.session = session;
    query.scopes = {memory_session_scope(principal, session)};
    auto recent = read(index.retrieve(query, budget));
    // Bound the search key, not the utterance. Include the final question as well.
    const auto text = message.substr(0, message.find('\0'));
    query.text = ends(text, 4096, " ");
    ContextRetrievalResult matches;
    if (!query.text.empty())
        matches = read(index.retrieve(query, budget));

    std::vector<ContextAssetId> selected;
    History history;
    std::uint64_t remaining = std::min<std::uint64_t>(available, EventSliceQuery::max_byte_limit);
    const auto append = [&](std::vector<ContextCandidate> &candidates, std::size_t limit) {
        for (auto &candidate : candidates) {
            if (selected.size() == limit)
                break;
            if (std::ranges::find(selected, candidate.asset_id) != selected.end())
                continue;
            auto cost = candidate.text.size();
            if (cost > remaining)
                continue;
            std::erase_if(candidate.turns, [](const auto &turn) {
                return turn.kind == ConversationEntry::Kind::LoopOutcome;
            });
            if (candidate.turns.empty())
                continue;
            for (auto &turn : candidate.turns) {
                const bool truncated = turn.text.ends_with("\n[truncated]");
                if ((turn.recorded_at != WallTimePoint{} && !(expand && truncated)) ||
                    turn.session_sequence == 0)
                    continue;
                EventSliceQuery source;
                source.session_id = session;
                source.after_sequence = turn.session_sequence - 1;
                source.through_sequence = turn.session_sequence;
                source.limit = 1;
                source.byte_limit = EventSliceQuery::max_byte_limit;
                source.scan_limit = 1;
                const auto page = events.read_slice(source);
                if (!page || page.value().events.size() != 1 ||
                    page.value().events.front().event_id != turn.origin)
                    continue;
                const auto original = project_conversation_entry(page.value().events.front());
                if (!original || !original.value() || original.value()->kind != turn.kind)
                    continue;
                turn.recorded_at = original.value()->recorded_at.wall;
                if (expand && truncated && turn.kind == ConversationEntry::Kind::UserMessage) {
                    const auto &full = original.value()->text;
                    constexpr std::string_view prefix = "user: ";
                    if (cost < turn.text.size() || !turn.text.starts_with(prefix))
                        continue;
                    const auto other = cost - turn.text.size();
                    const auto original_size = turn.text.size() - prefix.size();
                    // If the model window has shrunk, retain both ends within
                    // the original index footprint. Never invent a joined quote.
                    const auto room = remaining - other - prefix.size();
                    turn.text =
                        std::string(prefix) +
                        ends(full, full.size() <= room ? room : original_size, "\n[truncated]\n");
                    cost = other + turn.text.size();
                }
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
} // namespace mira::dialog_history

#pragma once

#include <mira/content_markers.hpp>
#include <mira/managed_conversation.hpp>
#include <mira/memory_agent.hpp>
#include <mira/sqlite_conversation_index.hpp>
#include <mira/text_segmentation.hpp>

#include <algorithm>
#include <iterator>
#include <set>
#include <stdexcept>
#include <utility>

namespace mira::dialog_history {

// Keep the service's current/refreshable probes on segment reads, but never
// pass unrelated memory or its local use references to the reading model.
inline Result<ModelContextSnapshot> request_memory(const ModelContextSupplier &supply,
                                                   const ModelRequest &request,
                                                   const OperationContext &operation,
                                                   bool include) {
    if (!supply)
        return ModelContextSnapshot{};
    auto snapshot = supply(request, operation);
    if (snapshot && !include) {
        snapshot.value().candidates.clear();
        snapshot.value().memory_candidates.clear();
    }
    return snapshot;
}

// Each settled pair starts with User. A failed turn has no Assistant item.
// Keep memory and its receipts together, then fit complete pairs newest first.
inline void append_settled(ModelContextSnapshot &snapshot, std::span<const ContextItem> history,
                           const ModelContextAdmissionConfig &limits) {
    const auto &cached = snapshot.candidates;
    if (cached.size() >= limits.max_candidate_items || history.empty())
        return;
    auto slots = limits.max_candidate_items - cached.size();
    auto bytes = limits.max_candidate_bytes;
    const auto fits = [&](const ContextItem &item) {
        for (const auto &part : item.content) {
            const auto *text = std::get_if<TextPart>(&part);
            if (!text || text->text.size() > bytes)
                return false;
            bytes -= text->text.size();
        }
        return true;
    };
    if (!std::ranges::all_of(cached, fits))
        return;
    auto begin = history.size();
    while (begin) {
        const std::size_t count = history[begin - 1].wire_role == ModelRole::Assistant ? 2 : 1;
        if (count > begin || count > slots ||
            !std::ranges::all_of(history.subspan(begin - count, count), fits))
            break;
        slots -= count;
        begin -= count;
    }
    snapshot.prepend_history = true;
    const auto selected = history.subspan(begin);
    snapshot.candidates.insert(snapshot.candidates.end(), selected.begin(), selected.end());
}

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
                // The index retains rendered tool calls for inspection. Only replay
                // actual speech, even for an older index with complete timestamps.
                const bool assistant = turn.kind == ConversationEntry::Kind::AssistantSpeech;
                const auto indexed_bytes = turn.text.size();
                if (assistant)
                    turn.text.clear();
                if ((!assistant && turn.recorded_at != WallTimePoint{} && !(expand && truncated)) ||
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
                    page.value().events.front().session_id != session ||
                    page.value().events.front().session_sequence != turn.session_sequence ||
                    page.value().events.front().event_id != turn.origin)
                    continue;
                const auto original = project_conversation_entry(page.value().events.front());
                if (!original || !original.value() || original.value()->kind != turn.kind)
                    continue;
                turn.recorded_at = original.value()->recorded_at.wall;
                if (assistant) {
                    constexpr std::string_view prefix = "assistant: ";
                    const auto &speech = original.value()->spoken_text;
                    if (!speech.empty() && indexed_bytes > prefix.size()) {
                        auto line = ends(speech, indexed_bytes - prefix.size(), "\n[truncated]\n");
                        if (!line.empty())
                            turn.text = std::string(prefix) + line;
                    }
                } else if (expand && truncated &&
                           turn.kind == ConversationEntry::Kind::UserMessage) {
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
            std::erase_if(candidate.turns, [](const auto &turn) { return turn.text.empty(); });
            // An empty list would fall back to the raw segment in the generic converter.
            if (candidate.turns.empty())
                continue;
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

// Score overlapping UTF-8 windows by the same distinct query units as the
// lexical index. Keep the original head/tail projection on ties and misses.
inline std::string passage(std::string_view text, std::size_t limit,
                           const std::set<std::string> &terms, const OperationContext &context) {
    constexpr std::string_view marker = "\n[truncated]\n";
    auto best = ends(text, limit, marker);
    if (text.size() <= limit || terms.empty() || limit <= 2 * marker.size() + 8)
        return best;
    const auto coverage = [&](std::string_view sample) {
        std::set<std::string> hits;
        for (auto &unit : segment_lexically(sample, LexicalUnits::CoarseUnits))
            if (terms.contains(unit.text))
                hits.insert(std::move(unit.text));
        return hits.size();
    };
    auto score = coverage(best);
    const auto room = limit - 2 * marker.size();
    bool skipped = false;
    while (score < terms.size() && !text.empty()) {
        if (context.cancelled_or_expired(Timestamp::now()))
            return {};
        const auto part = truncate_utf8(text, room);
        const auto step = truncate_utf8(part, room / 2).size();
        if (!step)
            break;
        if (const auto hits = coverage(part); hits > score) {
            score = hits;
            best = skipped ? marker : std::string_view{};
            best.append(part);
            if (part.size() < text.size())
                best.append(marker);
        }
        if (part.size() == text.size())
            break;
        text.remove_prefix(step);
        skipped = true;
    }
    return best;
}

// Rank whole pairs locally. A settlement identifies the pair even when
// earlier journal entries have been evicted and segment offsets change.
inline Result<std::vector<ContextItem>> recall_settled(const ManagedTurnExecution &turn,
                                                       std::string_view message,
                                                       const OperationContext &context,
                                                       const ModelContextAdmissionConfig &limits,
                                                       std::uint64_t window) {
    using Kind = ConversationEntry::Kind;
    const auto prefix = [](const ContextCandidate &candidate) -> std::string_view {
        // Keep recovery guidance out of the lexical index. A missing reply
        // is not evidence that an external operation had no effect.
        if (!candidate.turns.empty() && candidate.turns.back().kind == Kind::LoopOutcome)
            return "[Earlier conversation for reference only. No confirmed answer. "
                   "Verify external effects before retrying.]\n";
        return "[Earlier conversation for reference only]\n";
    };
    const ContextIndexPolicy policy;
    const auto part_bytes =
        (policy.max_asset_text_bytes - std::string_view("user: \nassistant: ").size()) / 2;
    ContextQuery query;
    query.session = turn.event_session;
    query.text = ends(message, 4096, " ");
    std::set<std::string> terms;
    for (auto &unit : segment_lexically(query.text, LexicalUnits::CoarseUnits))
        terms.insert(std::move(unit.text));
    InMemoryContextIndex index(policy);
    std::optional<ContextAssetId> previous;
    std::set<EventId> settlements;
    // Retrieval keeps the first copy of identical text. Keep the latest
    // settlement even if earlier questions and answers were byte-identical.
    for (auto i = turn.settled_history.size(); i > 0; --i) {
        const auto &entry = turn.settled_history[i - 1];
        if (context.cancelled_or_expired(Timestamp::now()))
            return std::vector<ContextItem>{};
        if (!entry.settlement_event.is_nil() && !settlements.insert(entry.settlement_event).second)
            return make_context_error(ContextDomainCode::InvalidItem,
                                      "duplicate conversation settlement");
        const auto reply = entry.reply_text.value_or("");
        if (entry.user_text.empty() ||
            matches_content_marker(entry.user_text, policy.forbidden_markers) ||
            matches_content_marker(reply, policy.forbidden_markers))
            continue;
        const ConversationEntry pair[] = {
            {Kind::UserMessage,
             {.wall = entry.recorded_at},
             passage(entry.user_text, part_bytes, terms, context),
             entry.settlement_event,
             entry.sequence},
            {reply.empty() ? Kind::LoopOutcome : Kind::AssistantSpeech,
             {},
             reply.empty()
                 ? (entry.reply_text ? "previous turn had no answer" : "previous turn failed")
                 : passage(reply, part_bytes, terms, context),
             entry.settlement_event,
             entry.sequence}};
        if (context.cancelled_or_expired(Timestamp::now()))
            return std::vector<ContextItem>{};
        auto segments = segment_conversation(
            turn.event_session, pair,
            {.window_entries = 2, .max_segment_bytes = policy.max_asset_text_bytes}, (i - 1) * 2);
        if (!segments)
            return segments.error();
        auto &segment = segments.value().front();
        ContextIndexAsset asset;
        asset.id = segment.asset_id;
        if (!entry.settlement_event.is_nil()) {
            asset.id = context_asset_id_from_seed("mira.conversation.settlement|" +
                                                  turn.event_session.to_string() + "|" +
                                                  entry.settlement_event.to_string());
            asset.source_events.push_back(entry.settlement_event);
        }
        asset.session = turn.event_session;
        asset.text = std::move(segment.text);
        asset.entries = std::move(segment.entries);
        asset.through_event_sequence = entry.sequence;
        if (auto added = index.upsert_asset(asset); !added)
            return added.error();
        if (i == turn.settled_history.size())
            previous = asset.id;
    }
    std::vector<ContextItem> items;
    if (!index.size())
        return items;
    const auto pool = std::min<std::size_t>(index.size(), 512);
    auto result = index.retrieve(
        query, {.top_k = pool, .token_budget = pool * (policy.max_asset_text_bytes / 4 + 8)});
    if (!result)
        return result.error();
    auto &matches = result.value().candidates;
    std::erase_if(matches, [](const auto &candidate) { return candidate.lexical_score <= 0; });
    // For a terse follow-up, only the immediate (admissible) predecessor qualifies.
    if (matches.empty() && previous) {
        auto last = index.asset(*previous);
        auto &candidate = matches.emplace_back();
        candidate.asset_id = *previous;
        candidate.session = turn.event_session;
        candidate.text = std::move(last->text);
        candidate.turns = std::move(last->entries);
        candidate.source_events = std::move(last->source_events);
        candidate.through_event_sequence = last->through_event_sequence;
    }
    auto remaining = std::min<std::uint64_t>(limits.max_candidate_bytes, window);
    std::size_t slots = limits.max_candidate_items;
    std::erase_if(matches, [&](const auto &candidate) {
        const auto bytes = candidate.text.size() + prefix(candidate).size();
        if (bytes > remaining || candidate.turns.size() > slots)
            return true;
        remaining -= bytes;
        slots -= candidate.turns.size();
        return false;
    });
    EventId source;
    std::string note;
    if (turn.tool_experience && remaining && !context.cancelled_or_expired(Timestamp::now())) {
        const auto ranked = std::ranges::find_if(
            matches, [](const auto &candidate) { return candidate.source_events.size() == 1; });
        if (ranked != matches.end()) {
            source = ranked->source_events.front();
            const auto observed = turn.tool_experience(source);
            if (observed && observed->tool_calls) {
                note = "[Recorded tool calls: " + std::to_string(observed->tool_calls) +
                       ". Loop outcome: " + conversation_outcome_name(observed->outcome) +
                       ". External effects require separate verification.]\n";
                if (note.size() > remaining)
                    note.clear();
            }
        }
    }
    std::ranges::sort(matches, {}, &ContextCandidate::through_event_sequence);
    for (const auto &candidate : matches) {
        auto replay = context_items_from_candidate(candidate);
        auto &text = std::get<TextPart>(replay.front().content.front()).text;
        if (!note.empty() && candidate.source_events.size() == 1 &&
            candidate.source_events.front() == source)
            text.insert(0, note);
        text.insert(0, prefix(candidate));
        for (auto &item : replay) {
            // A failure merges the request and its outcome into one user item.
            item.provenance = candidate.source_events;
            item.sequence = items.size();
            items.push_back(std::move(item));
        }
    }
    return items;
}
} // namespace mira::dialog_history

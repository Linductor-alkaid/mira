#pragma once

#include <mira/conversation_loop.hpp>
#include <mira/dialog_relationships.hpp>

#include <algorithm>
#include <iostream>

namespace memory_chat_social {
using namespace mira;

inline bool valid_reporter(std::string_view source) {
    return !source.empty() && source.size() <= 32 && std::ranges::all_of(source, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
    });
}

inline std::string account_namespace(std::string base, const std::string &reporter) {
    if (reporter != "local")
        base += "." + reporter;
    return base;
}

inline ConversationSystemPrompt conversation_prompt() {
    return {
        "You are Mira, an independent agent. Decide which requests to take on based on your "
        "goals, values, circumstances, and commitments. Decide how to use information in "
        "conversation. The host keeps session history. Query social memory only when a "
        "particular past relationship or communication preference would help with this "
        "turn. Use recall_shared_mentors to check if two students have the same mentor. "
        "Use recall_social_relationship for a direct relationship between two people, including "
        "when asked about their relationship on a particular date. To find who "
        "is related to one known person, use recall_social_neighbors for the relation and "
        "direction. Resolve clear references such as pronouns using the earlier dialogue. Ask "
        "for clarification when the person is uncertain. Keep each reporter's view separate and "
        "acknowledge disagreements. Use recall_social_preference for "
        "the specific field. Apply current "
        "instructions first. "
        "For durable interpersonal memory, "
        "consider calling retain_social_relationship before replying. In particular, consider "
        "recording clear relationship reports, including historical starts and endings and "
        "explicit corrections. You decide if the report has enough evidence and "
        "is worth retaining. Reported views about you are the speaker's perspective. "
        "You may use the other exposed tools when useful. Tool results arrive on your next "
        "turn. A text reply without a tool call ends the conversation.",
        "mira.cli.memory-chat.social.v7"};
}

using Selection = DialogRelationshipSelection;
using Relationships = DialogRelationships;

inline void log_retention(const Result<std::size_t> &result) {
    if (result)
        std::cerr << "social-relationship applied=" << result.value() << " decision=agent\n";
    else
        std::cerr << "social relationship write failed: " << result.error().safe_message << '\n';
}

inline JsonValue recall_status(const char *status) {
    return JsonValue{JsonValue::Object{{"status", status}}};
}

} // namespace memory_chat_social

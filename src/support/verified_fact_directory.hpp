#pragma once

#include <mira/detail/durable_source_cursor.hpp>
#include <mira/json.hpp>
#include <mira/memory_contracts.hpp>

namespace mira::verified_fact_detail {

inline constexpr std::string_view kSourceDirectory = "mira.memory-agent.world-source-directory.v1";

inline SessionId source_directory(const MemoryScope &scope, std::string_view key) {
    const auto scope_digest = canonical_json_digest(memory_scope_to_json(scope));
    return SessionId{memory_recording_detail::cursor_identity(
        std::string(kSourceDirectory) + '|' + scope_digest.to_string() + '|' + std::string(key))};
}

inline EventId source_directory_entry(SessionId directory, RuntimeId runtime, SessionId session) {
    return EventId{memory_recording_detail::cursor_identity(
        directory.to_string() + '|' + runtime.to_string() + '|' + session.to_string())};
}

} // namespace mira::verified_fact_detail

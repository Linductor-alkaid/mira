#pragma once

#include <mira/memory_agent.hpp>

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace mira::memory_agent_detail {

inline constexpr std::string_view kRecallHeader = "[recalled memory v1|count=";
inline constexpr std::string_view kRecallSeparator = "\n- ";
inline constexpr std::string_view kPreferenceAdvisory =
    "\nUse recorded preferences as optional context. They describe their attributed subject. "
    "Choose how to act based on your own goals, values, circumstances, and commitments.";
inline constexpr std::size_t kRecallHeaderMaxBytes = kRecallHeader.size() + 3;

struct RecallBlock final {
    std::string lines;
    std::vector<ContextTextTime> context_times;
    std::vector<EventId> provenance;
    std::vector<MemoryUseReference> records;
    std::size_t count = 0;
    Sensitivity sensitivity = Sensitivity::Public;
    bool has_preferences = false;
};

[[nodiscard]] std::string recall_line(const MemoryRecord &, std::span<const MemoryScope>,
                                      const MemoryScope &,
                                      std::optional<EventId> external_input = {});
[[nodiscard]] ContextItem memory_block(RecallBlock, const std::string &source_id,
                                       std::optional<std::size_t> group_index);
[[nodiscard]] bool in_scopes(const MemoryRecord &, const std::vector<MemoryScope> &);
[[nodiscard]] bool in_group(const MemoryRecord &, const MemoryRecallGroup &);
[[nodiscard]] bool group_uses_embedding(const MemoryRecallGroup &);

} // namespace mira::memory_agent_detail

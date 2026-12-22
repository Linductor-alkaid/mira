#pragma once

#include <mira/model_profile.hpp>

namespace mira {

// What a routed request needs from a profile.
struct RouteQuery final {
    bool needs_text = true;
    bool needs_image_input = false;
    bool needs_file_input = false;
    bool needs_strict_schema = false;
    bool needs_tools = false;
    bool needs_sse = false;
    Sensitivity max_sensitivity = Sensitivity::Internal;
    CapabilityEvidence min_evidence = CapabilityEvidence::Configured;
    std::uint64_t required_context_tokens = 0;
    const ModelBudget *budget = nullptr;
    const ModelDataPolicy *data_policy = nullptr;
    // New tool exposure count; native replay history only needs needs_tools.
    std::size_t required_tools = 0;
};

struct RouteRejection final {
    ModelProfileId profile_id;
    std::string reason;
};

struct RouteDecision final {
    ModelProfileId selected_profile;
    ProtocolDialect dialect = ProtocolDialect::OpenAIResponsesV1;
    Hash profile_digest{};
    std::vector<RouteRejection> rejections;
    CapabilityEvidence evidence = CapabilityEvidence::Configured;
    [[nodiscard]] bool selected() const noexcept { return !selected_profile.value.is_nil(); }
};

// Selects a fixed profile snapshot for a request. Routing happens before any
// bytes are sent; capability, data-policy and budget mismatches are rejected
// here rather than discovered on the wire.
class ModelRouter final {
  public:
    void register_profile(std::shared_ptr<const ModelProfile> profile);
    [[nodiscard]] Result<RouteDecision> route(const RouteQuery &query) const;
    [[nodiscard]] std::shared_ptr<const ModelProfile> find(const ModelProfileId &profile_id) const;
    [[nodiscard]] std::vector<std::shared_ptr<const ModelProfile>> profiles() const;

  private:
    std::vector<std::shared_ptr<const ModelProfile>> profiles_;
};

// Checks one profile against one query; shared by routing and by tests.
[[nodiscard]] std::vector<std::string> profile_mismatches(const ModelProfile &profile,
                                                          const RouteQuery &query);

} // namespace mira

#pragma once

#include <mira/context_retrieval.hpp>
#include <mira/model_context_admission.hpp>
#include <mira/sqlite_social_directory.hpp>
#include <mira/tool_executor.hpp>

namespace mira {

struct DialogRelationshipEndpoint {
    std::string kind;
    std::string mention;
    std::string prior_name{};
};

struct DialogRelationshipSelection {
    DialogRelationshipEndpoint from;
    DialogRelationshipEndpoint to;
    std::string predicate;
    std::string quote;
    bool ended = false;
    std::string prior_quote;
    std::optional<ConversationSegmentEntry> antecedent;
    std::optional<std::chrono::sys_days> effective_day;
};

// Stage the model's optional selection. Persist only after a successful turn.
[[nodiscard]] BuiltinToolRegistration
select_dialog_relationship(std::string_view message,
                           std::span<const ConversationSegmentEntry> earlier,
                           std::optional<DialogRelationshipSelection> &selected);

// Host-owned tools for an authorized graph and ingress account. All tools and
// settlement run in the host's managed turn. Referenced turn data must outlive
// the registrations. The host assigns the reporter label and local time offset.
class DialogRelationships final {
  public:
    DialogRelationships(SqliteSocialDirectory &, IMemory &, SocialEnvironmentKey,
                        SocialAccountKey speaker, SocialAccountKey agent, std::string reporter,
                        std::chrono::minutes time_offset,
                        std::optional<SocialEnvironmentKey> source_environment = {});
    ~DialogRelationships();
    DialogRelationships(const DialogRelationships &) = delete;
    DialogRelationships &operator=(const DialogRelationships &) = delete;

    [[nodiscard]] Result<std::size_t> retain(const DialogRelationshipSelection &,
                                             const SocialMessageEvidence &, const IEventStore &,
                                             const OperationContext &);
    [[nodiscard]] BuiltinToolRegistration recall_tool(ModelContextSnapshot &, bool &queried) const;
    [[nodiscard]] BuiltinToolRegistration neighbor_tool(ModelContextSnapshot &,
                                                        bool &queried) const;
    [[nodiscard]] BuiltinToolRegistration shared_mentors_tool(ModelContextSnapshot &,
                                                              bool &queried) const;

  private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace mira

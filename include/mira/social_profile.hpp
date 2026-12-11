#pragma once

#include <mira/memory_contracts.hpp>
#include <mira/social_identity.hpp>

namespace mira {

// DEC-267: an excerpt from the current speaker's own message. The host
// supplies the authenticated speaker independently of the message body.
struct SocialPreferenceEvidence final {
    std::string field;
    std::string value;
};

[[nodiscard]] std::optional<std::string_view>
social_preference_field(std::string_view legacy_key) noexcept;
[[nodiscard]] std::optional<SocialPreferenceEvidence>
extract_social_preference(std::string_view message);

// Grounds a model-selected preference in the current message. The model decides
// whether the quote supports a lasting preference. The host binds the speaker.
[[nodiscard]] std::optional<SocialPreferenceEvidence>
ground_social_preference(std::string_view message, std::string_view field, std::string_view quote);

// These helpers consume an identity and source event already authorized by
// the host. They do not resolve aliases, grant access, or verify event origin.
[[nodiscard]] Result<MemoryScope> social_object_scope(const SocialObjectKey &key);
[[nodiscard]] Result<MemoryScope> social_environment_scope(const SocialEnvironmentKey &key);
[[nodiscard]] std::optional<MemoryScope> social_environment_scope_of(const MemoryScope &scope);
[[nodiscard]] Result<MemoryScope> social_relationship_scope(const SocialRelationshipKey &key);
[[nodiscard]] std::optional<SocialRelationshipKey>
social_relationship_endpoints(const MemoryScope &scope);

[[nodiscard]] Result<MemoryRecord>
make_social_attribute(const SocialObjectKey &key, SocialAttribute attribute, std::string value,
                      EventId source_event, ValidityInterval validity,
                      std::chrono::system_clock::time_point recorded_at);

[[nodiscard]] Result<MemoryRecord>
make_social_relationship(const SocialRelationshipKey &key, SocialRelationship relationship,
                         std::string statement, EventId source_event, ValidityInterval validity,
                         std::chrono::system_clock::time_point recorded_at);

[[nodiscard]] Result<MemoryRecord>
make_social_relationship(const SocialRelationshipKey &key, SocialRelationship relationship,
                         std::string statement, EventId source_event, ValidityInterval validity,
                         std::chrono::system_clock::time_point recorded_at,
                         std::optional<EventId> referent_event);

// Host-attested local reporting account. Older reports share the default source.
inline constexpr std::string_view kSocialReporterLabelPrefix = "reported-by:";
[[nodiscard]] std::string_view social_relationship_reporter(const MemoryRecord &record);

[[nodiscard]] bool is_social_attribute_field(std::string_view field) noexcept;
[[nodiscard]] bool is_social_object_scope(const MemoryScope &scope);
[[nodiscard]] std::string_view social_attribute_source_name(SocialAttributeSource source) noexcept;
[[nodiscard]] std::optional<SocialAttributeSource>
social_attribute_source_from(std::string_view name) noexcept;

} // namespace mira

#pragma once

#include <mira/sqlite_social_directory.hpp>

namespace mira::storage {

struct SocialMessageSource final {
    std::string text;
    Timestamp timestamp;
    EventTimestampOrigin timestamp_origin;
};

[[nodiscard]] Result<SocialMessageSource> read_social_message_source(const IEventStore &,
                                                                     const SocialMessageEvidence &);
[[nodiscard]] Result<std::vector<MemoryCandidate>>
prepare_social_message_attributes(const SocialMessageEvidence &, const SocialMessageSource &,
                                  std::span<const SocialMessageAttributeCandidate>,
                                  SocialAttributeSource);

} // namespace mira::storage

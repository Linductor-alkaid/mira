#pragma once

// Internal cross-file helpers of the dialect layer. Not public API; the
// public surface is <mira/model_dialect.hpp>.

#include <mira/model_dialect.hpp>

#include <cstddef>

namespace mira {

// Matches the Messages dialect thinking budget: provider reasoning maps to a
// bounded ThinkingPart or fails closed, never truncates silently.
inline constexpr std::size_t kMaxThinkingBytes = 4ULL * 1024ULL * 1024ULL;

// The stream remembers its first non-empty alias across deltas. A standalone
// message has no key to carry forward and tolerates non-string metadata.
[[nodiscard]] Result<void> append_chat_reasoning(const JsonValue::Object &fields, std::string &text,
                                                 std::string *stream_key = nullptr,
                                                 std::size_t limit = kMaxThinkingBytes);

// Shared by the Responses terminal decoder and the Chat Completions decoder.
[[nodiscard]] ModelUsage parse_usage_object(const JsonValue *usage, bool from_stream_eof);

// True when the response output carries an explicit provider refusal: a
// refusal output item, or a refusal content part inside a message. Design
// §7.2 maps such a response to the Refused terminal - the dialects must not
// leave it looking like "completed with no text", which would make the loops
// ask the model again instead of failing closed.
[[nodiscard]] bool carries_refusal(const std::vector<ModelOutputItem> &output);

// Encode-stage gates and artifact rendering shared by the OpenAI mappers.
enum class OpenAIWire { Chat, Responses };
[[nodiscard]] Result<void> append_output_and_tools(JsonValue::Object &root,
                                                   const ModelRequest &request,
                                                   const ModelProfile &profile, OpenAIWire wire);
[[nodiscard]] Result<void> gate_generation_options(const ModelProfile &profile,
                                                   const ModelGenerationOptions &generation);
[[nodiscard]] Result<void> require_image_media_type(const ArtifactRef &reference);
[[nodiscard]] Result<std::string> fetch_image_data_url(const ArtifactRef &reference,
                                                       IArtifactSource &artifacts);

} // namespace mira

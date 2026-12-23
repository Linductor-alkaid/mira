#pragma once

#include <memory>
#include <mira/model_preview.hpp>
#include <mira/model_transport.hpp>

namespace mira {

struct ProviderInferOptions final {
    // Model SSE uses HttpRequest::keep_alive=true; ordinary requests use close.
    bool stream = false;
    // Writes the raw terminal payload to a protected artifact and attaches
    // the reference to the response (design LLM API §13.2/§15).
    bool capture_raw_response = false;
    ModelPreviewSink preview_sink{};
    ModelThinkingPreviewSink thinking_preview_sink{};
};

// One configured provider endpoint. Implementations own no lifecycle beyond
// the injected transport; they never advance task state.
class IModelProvider {
  public:
    virtual ~IModelProvider() = default;
    [[nodiscard]] virtual const ModelProfile &profile() const = 0;
    [[nodiscard]] virtual Result<ModelResponse> infer(const ModelRequest &request,
                                                      const OperationContext &context,
                                                      const ProviderInferOptions &options) = 0;
    // Only a matching request_id and confirmed_unwritten with no write/response
    // evidence can prove a failed call was not sent. The default is unknown.
    [[nodiscard]] virtual const TransportTrace &last_trace() const;
    [[nodiscard]] virtual const SseStreamStats &last_sse_stats() const;
    [[nodiscard]] virtual std::optional<std::chrono::milliseconds> last_retry_after_hint() const;
};

// The host supplies transport and a profile, not a writable artifact store.
[[nodiscard]] Result<std::shared_ptr<IModelProvider>>
make_chat_provider(std::shared_ptr<const ModelProfile> profile,
                   std::shared_ptr<IHttpTransport> transport);

} // namespace mira

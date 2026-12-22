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

// Evidence for a prior attempt, never a new answer or permission to retry.
// Unsent requires positive proof that the attempt ended before transmission.
enum class ModelAttemptState { Unknown, Unsent, Responded };
struct ModelAttemptReceipt final {
    ModelAttemptState state = ModelAttemptState::Unknown;
    OperationId operation_id;
    ModelRequestId request_id;
    Hash profile_digest{};
    ModelUsage usage;
    std::optional<std::string> resolved_model;
};

// Borrowed only during accept(), on the calling worker. A successful take
// transfers responsibility for the exact request, not a permit to use later.
// Never retain the offer or request; null means no handoff, now or later.
class ModelOffer {
  public:
    virtual ~ModelOffer() = default;
    [[nodiscard]] virtual const ModelRequest *take() = 0;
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
    // Managed inference enters without the request. Override only if the
    // adapter can take responsibility synchronously. No direct infer fallback.
    [[nodiscard]] virtual Result<ModelResponse> accept(ModelOffer &, const OperationContext &,
                                                       const ProviderInferOptions &);
    // Read-only lookup of context.operation and the actual request. Never infer,
    // upload, or enqueue. Honor cancellation and deadline. No record is Unknown.
    [[nodiscard]] virtual ModelAttemptReceipt lookup_attempt(ModelRequestId,
                                                             const OperationContext &) {
        return {};
    }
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

#pragma once

#include <mira/artifact_store.hpp>
#include <mira/model_contracts.hpp>
#include <mira/model_dialect.hpp>
#include <mira/model_profile.hpp>
#include <mira/model_router.hpp>
#include <mira/model_sse.hpp>
#include <mira/model_supervisor.hpp>
#include <mira/model_transport.hpp>
#include <mira/model_upload.hpp>
#include <mira/provider.hpp>

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace mira {

// OpenAI-compatible endpoint over the three fixed M3 dialects. Each instance
// serves exactly one profile; dialect fallback inside one operation never
// happens.
class OpenAiCompatibleProvider final : public IModelProvider {
  public:
    OpenAiCompatibleProvider(std::shared_ptr<const ModelProfile> profile,
                             std::shared_ptr<IHttpTransport> transport,
                             std::shared_ptr<IArtifactSource> artifacts,
                             std::shared_ptr<IArtifactStore> protected_artifacts = nullptr,
                             std::shared_ptr<IRemoteFileStore> remote_files = nullptr);
    ~OpenAiCompatibleProvider() override;

    [[nodiscard]] const ModelProfile &profile() const override { return *profile_; }
    [[nodiscard]] Result<ModelResponse> infer(const ModelRequest &request,
                                              const OperationContext &context,
                                              const ProviderInferOptions &options) override;

    [[nodiscard]] Result<ModelResponse> accept(ModelOffer &, const OperationContext &,
                                               const ProviderInferOptions &) override;

    // Diagnostics from the last call (test surface).
    [[nodiscard]] const TransportTrace &last_trace() const noexcept override { return last_trace_; }
    [[nodiscard]] const SseStreamStats &last_sse_stats() const noexcept override {
        return sse_stats_;
    }
    [[nodiscard]] std::optional<std::chrono::milliseconds> last_retry_after_hint() const override;
    [[nodiscard]] std::optional<UnvalidatedModelPreview> take_last_preview();

  private:
    [[nodiscard]] Result<ArtifactRef> store_raw_response(const std::string &raw) const;

    std::shared_ptr<const ModelProfile> profile_;
    std::shared_ptr<IHttpTransport> transport_;
    std::shared_ptr<IArtifactSource> artifacts_;
    std::shared_ptr<IArtifactStore> protected_artifacts_;
    std::shared_ptr<IRemoteFileStore> remote_files_;
    ResponsesV1Mapper responses_;
    ChatCompletionsV1Mapper chat_;
    AnthropicMessagesV1Mapper messages_;
    TransportTrace last_trace_;
    std::vector<std::pair<std::string, std::string>> last_headers_;
    SseStreamStats sse_stats_;
    std::optional<UnvalidatedModelPreview> last_preview_;
};

// Classifies the request stage of one provider call for the retry table.
[[nodiscard]] RequestStage classify_provider_stage(const TransportTrace &trace,
                                                   const Error &failure);

} // namespace mira

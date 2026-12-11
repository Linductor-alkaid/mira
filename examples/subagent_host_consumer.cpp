// Offline M34 consumer: real parent/child loops, no network or platform input.
#include "subagent_host_support.hpp"

namespace {
using namespace mira;

class FixtureProvider final : public IModelProvider {
  public:
    FixtureProvider(ModelProfile profile, std::optional<BuiltinToolSpec> spawn = std::nullopt)
        : profile_(std::move(profile)), spawn_(std::move(spawn)) {}
    const ModelProfile &profile() const override { return profile_; }
    Result<ModelResponse> infer(const ModelRequest &request, const OperationContext &context,
                                const ProviderInferOptions &) override {
        if (context.cancelled()) {
            Error error;
            error.code = ErrorCode::Cancelled;
            return error;
        }
        ModelResponse response;
        response.contract_version = {1, 0};
        response.request_id = request.request_id;
        response.operation_id = request.operation_id;
        response.profile_id = request.profile_id;
        response.status = ModelCompletionStatus::Completed;
        if (spawn_ && calls_++ == 0) {
            ToolCallOutput call;
            call.provider_call_id = ProviderToolCallId{"delegate-reader"};
            call.tool_id = spawn_->tool_id;
            call.provider_name = spawn_->wire_name;
            call.arguments =
                JsonValue::Object{{"profile", "reader"}, {"prompt", "Find the fixture result"}};
            call.arguments_digest = digest_string(to_json_string(call.arguments));
            response.output.emplace_back(std::move(call));
        } else {
            bool result_present = false;
            for (const auto &item : request.input) {
                if (item.provenance.source == "mira.conversation-loop.continuation.v1")
                    result_present = true;
            }
            MessageOutput message;
            message.role = ModelRole::Assistant;
            OutputTextPart text;
            text.text = !spawn_          ? "fixture finding: 42"
                        : result_present ? "Integrated child result: 42"
                                         : "Waiting for the child";
            message.content.emplace_back(std::move(text));
            response.output.emplace_back(std::move(message));
        }
        response.usage.input_tokens = 10;
        response.usage.output_tokens = 10;
        response.usage.quality = UsageQuality::ProviderReported;
        return response;
    }

  private:
    ModelProfile profile_;
    std::optional<BuiltinToolSpec> spawn_;
    unsigned calls_ = 0;
};

int run_host(kairo::Executor &executor) {
    const auto model = example::fixture_profile();
    AgentLoopSpec parent{TaskId::generate(), SessionId::generate(), 1,
                         "Delegate the lookup and integrate its result", model.id};
    auto events = std::make_shared<MemoryEventStore>();
    auto artifacts = std::make_shared<MemoryArtifactStore>();
    SubagentCoordinator owner(executor, parent, events, artifacts, RuntimeId::generate());
    SubagentProfile reader;
    reader.name = "reader";
    reader.description = "Read-only fixture lookup";
    reader.model = model;
    reader.conversation.max_turns = 4;
    reader.conversation.max_output_tokens_per_turn = 128;
    reader.conversation.system_prompt = ConversationSystemPrompt{
        "You are a delegated reader. Return findings to the parent, never directly to the user.",
        "example.reader.v1"};
    reader.create_resources = [model](const AgentLoopSpec &,
                                      const OperationContext &) -> Result<SubagentResources> {
        SubagentResources resources;
        resources.provider = std::make_unique<FixtureProvider>(model);
        return resources;
    };
    return example::run_parent<FixtureProvider>(executor, owner, parent, model, std::move(reader),
                                                "Integrated child result: 42");
}
} // namespace

int main() { return example::run_with_executor(run_host); }

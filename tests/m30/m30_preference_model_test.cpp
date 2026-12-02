#include "m30_support.hpp"
#include "support/test.hpp"

#include <array>

namespace {
using namespace mira;
using namespace mira::testing;

class PreferenceProvider final : public IModelProvider {
  public:
    explicit PreferenceProvider(std::shared_ptr<RecordingProvider> provider)
        : provider_(std::move(provider)) {}
    const ModelProfile &profile() const override { return provider_->profile(); }
    Result<ModelResponse> infer(const ModelRequest &request, const OperationContext &context,
                                const ProviderInferOptions &options) override {
        return provider_->infer(request, context, options);
    }

  private:
    std::shared_ptr<RecordingProvider> provider_;
};

int model_proposes_only_from_the_current_message() {
    struct TemporaryArtifacts final {
        std::filesystem::path root = std::filesystem::temp_directory_path() /
                                     ("mira-preference-model-" + Id128::generate().to_string());
        ~TemporaryArtifacts() {
            std::error_code ignored;
            std::filesystem::remove_all(root, ignored);
        }
    } artifacts;
    MemoryAgentConfig bounds;
    bounds.artifacts = std::make_shared<FileArtifactStore>(artifacts.root);
    InteractionMemoryFixture host({}, bounds, false, 2);
    CapabilityGrant grant;
    grant.capability = "mira.memory.manage";
    grant.version = host.principal.identity_version;
    host.principal.grants.push_back(grant);
    const auto input = host.coordinator->submit_input(host.input("direct", "我更喜欢简洁的回复。"));
    MIRA_CHECK(input && input.value().task_id && input.value().session_id);
    const auto task = *input.value().task_id;
    MIRA_CHECK(host.coordinator->register_sink(task, std::make_shared<m28::RecordingSink>()));
    MIRA_CHECK(host.finish(task));

    const auto profile = std::make_shared<ModelProfile>(
        make_profile(ProtocolDialect::OpenAIResponsesV1, "https://memory.test"));
    const auto provider = std::make_shared<RecordingProvider>(
        profile,
        std::vector{
            text_response(R"({"field":"answer.language","value":"中文","previous_value":""})"),
            text_response(
                R"({"field":"answer.language","value":"English","previous_value":"中文"})"),
            text_response(R"({"field":"none","value":"","previous_value":""})"),
            text_response(R"({"field":"answer.language","value":"French","previous_value":""})"),
            text_response(R"({"field":"answer.language","value":"中文","previous_value":""})"),
            text_response(
                R"({"field":"answer.language","value":"中文","previous_value":"","approve":true})"),
            text_response(R"({"field":"answer.language","value":"中文","previous_value":""})")});
    MemoryAgentModelConfig model;
    model.model = *profile;
    model.max_output_tokens = 128;
    std::size_t opened = 0;
    model.create_provider =
        [&](const OperationContext &) -> Result<std::unique_ptr<IModelProvider>> {
        ++opened;
        return std::unique_ptr<IModelProvider>{std::make_unique<PreferenceProvider>(provider)};
    };
    const auto work = host.spec(input.value());
    const auto prepare = [&](const PrincipalContext &principal, ControlIngressId ingress,
                             std::string_view text) {
        return host.storage.executor
            .submit_auto([&] {
                return host.coordinator->prepare_memory_intent_with_model(
                    principal, ingress, text, memory_context(work), model);
            })
            .get();
    };
    const auto send = [&](std::string id, std::string_view text) {
        auto next = host.input(std::move(id), std::string(text));
        next.target_task = task;
        return host.coordinator->submit_input(next);
    };
    const auto direct = prepare(host.principal, input.value().ingress_id, "我更喜欢简洁的回复。");
    MIRA_CHECK(direct && direct.value() && opened == 0);

    constexpr std::string_view first = "日常沟通我用中文最顺手。";
    const auto informal = send("informal", first);
    MIRA_CHECK(informal && informal.value().stage == InputStage::Routed);
    auto denied = host.principal;
    denied.grants.pop_back();
    const auto forbidden = prepare(denied, informal.value().ingress_id, first);
    MIRA_CHECK(!forbidden && forbidden.error().code == ErrorCode::PermissionDenied && opened == 0);
    const auto spoofed = prepare(host.principal, informal.value().ingress_id, "different input");
    MIRA_CHECK(!spoofed && spoofed.error().code == ErrorCode::PermissionDenied && opened == 0);
    const auto remembered = prepare(host.principal, informal.value().ingress_id, first);
    MIRA_CHECK(remembered && remembered.value() && opened == 1);
    const auto intent = std::get<PreferenceIntentRequest>(*remembered.value());
    MIRA_CHECK(intent.intent == PreferenceIntent::Remember &&
               intent.proposal.statement == "answer.language=中文" &&
               intent.input_source == informal.value().ingress_id);

    const auto calls = provider->requests();
    MIRA_CHECK(calls.size() == 1 && calls.front().task_id != task && calls.front().tools.empty() &&
               calls.front().budget.max_requests == 1 && calls.front().data_policy.store == false &&
               calls.front().output_contract.mode == OutputMode::StrictJsonSchema);
    const auto sent = provider->request_text(0);
    MIRA_CHECK(sent.find(first) != std::string::npos &&
               sent.find("简洁的回复") == std::string::npos);
    const auto scope = memory_user_scope(host.principal);
    constexpr auto key = "answer.language";
    const auto absent = host.storage.memory->find_current_claim(scope, MemoryKind::Preference, key,
                                                                *memory_context(work).deadline);
    MIRA_CHECK(absent && !absent.value());
    const auto applied =
        host.storage.executor
            .submit_auto([&]() -> Result<PreferenceProposal> {
                const auto context = memory_context(work);
                const auto pending =
                    host.coordinator->submit_preference_intent(host.principal, intent, context);
                if (!pending)
                    return pending.error();
                return host.service->decide_preference(host.principal, pending.value().id,
                                                       pending.value().digest,
                                                       ConfirmationDecision::Approve, context);
            })
            .get();
    MIRA_CHECK(applied && applied.value().applied);

    constexpr std::string_view change = "中文是我以前的习惯，往后用 English 聊我更自在。";
    const auto changed = send("changed", change);
    MIRA_CHECK(changed && changed.value().stage == InputStage::Routed);
    const auto correction = prepare(host.principal, changed.value().ingress_id, change);
    MIRA_CHECK(correction && correction.value());
    const auto request = std::get<PreferenceIntentRequest>(*correction.value());
    MIRA_CHECK(request.intent == PreferenceIntent::Correct &&
               request.proposal.statement == "answer.language=English" &&
               request.proposal.target == applied.value().applied->record &&
               request.proposal.expected_version == applied.value().applied->new_version);

    constexpr std::string_view ordinary = "今天我们聊点什么？";
    const auto non_preference = send("ordinary", ordinary);
    MIRA_CHECK(non_preference && non_preference.value().stage == InputStage::Routed);
    const auto none = prepare(host.principal, non_preference.value().ingress_id, ordinary);
    MIRA_CHECK(none && !none.value());

    constexpr std::array bad{
        std::string_view{"我在中文里表达更自然。"},
        std::string_view{"中文是我的家乡语言，日常沟通用中文更顺。"},
        std::string_view{"平常聊天中文最顺手。"},
    };
    for (std::size_t i = 0; i < bad.size(); ++i) {
        const auto source = send("bad-interpretation-" + std::to_string(i), bad[i]);
        MIRA_CHECK(source && source.value().stage == InputStage::Routed);
        const auto result = prepare(host.principal, source.value().ingress_id, bad[i]);
        MIRA_CHECK(!result && result.error().code == ErrorCode::InvalidModelOutput);
    }

    const auto slow = send("old-interpretation", first);
    MIRA_CHECK(slow && slow.value().stage == InputStage::Routed);
    MIRA_CHECK(provider->requests().size() == 6);
    std::promise<void> response_ready;
    std::promise<void> release_response;
    auto wait_ready = response_ready.get_future();
    auto wait_release = release_response.get_future();
    provider->on_after_response(6, [&] {
        response_ready.set_value();
        (void)wait_release.wait_for(3s);
    });
    auto in_flight = host.storage.executor.submit_auto([&] {
        return host.coordinator->prepare_memory_intent_with_model(
            host.principal, slow.value().ingress_id, first, memory_context(work), model);
    });
    const auto ready = wait_ready.wait_for(3s);
    const auto newer = send("newer-input", "换个话题");
    release_response.set_value();
    const auto late = in_flight.get();
    MIRA_CHECK(ready == std::future_status::ready && newer &&
               newer.value().stage == InputStage::Routed && !late &&
               late.error().code == ErrorCode::PermissionDenied && opened == 7);
    return 0;
}
} // namespace

int main() try {
    return model_proposes_only_from_the_current_message();
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
} catch (...) {
    std::cerr << "preference model test raised an unknown exception\n";
    return 1;
}

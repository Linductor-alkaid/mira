#include "host_tool_fixture.hpp"
#include "m28/m28_support.hpp"
#include "mcp_fixture.hpp"
#include "support/harness_support.hpp"
#include "support/m3_support.hpp"
#include "support/test.hpp"

#include <mira/managed_conversation.hpp>

#include <algorithm>
#include <atomic>

namespace {
using namespace mira;
using namespace mira::testing;

struct Trial {
    std::atomic_bool granted{true};
    int calls = 0;
    int rounds = 0;
    int checked_results = 0;
};

class Provider final : public IModelProvider {
  public:
    Provider(std::shared_ptr<const ModelProfile> profile, Trial &trial)
        : profile_(std::move(profile)), trial_(trial) {}
    const ModelProfile &profile() const override { return *profile_; }
    Result<ModelResponse> infer(const ModelRequest &request, const OperationContext &context,
                                const ProviderInferOptions &options) override {
        const auto read =
            std::ranges::find(request.tools, "read_status", &ExposedToolSpec::wire_name);
        const auto decide =
            std::ranges::find(request.tools, "decide_follow_up", &ExposedToolSpec::wire_name);
        const auto remote =
            std::ranges::find(request.tools, "remote_read", &ExposedToolSpec::wire_name);
        if (remote == request.tools.end())
            throw std::runtime_error("missing MCP tool");
        if (decide == request.tools.end())
            throw std::runtime_error("missing managed tool");
        auto response = text_response("done");
        const int round = ++trial_.rounds;
        if (round == 5) {
            BuiltinToolSpec spec;
            spec.tool_id = remote->tool_id;
            spec.wire_name = remote->wire_name;
            response = tool_call_response(spec, "{}", "remote-1");
        } else if (round == 1 || round == 3) {
            if (read == request.tools.end())
                throw std::runtime_error("missing desktop tool");
            BuiltinToolSpec spec;
            spec.tool_id = read->tool_id;
            spec.wire_name = read->wire_name;
            response = tool_call_response(spec, "{}");
            if (round == 3)
                trial_.granted = false;
        } else {
            if ((read != request.tools.end()) != trial_.granted.load())
                throw std::runtime_error("stale grant");
            for (const auto &item : request.input) {
                for (const auto &part : item.content) {
                    if (const auto *result = std::get_if<ToolResultPart>(&part)) {
                        if ((round == 2 && !result->failed && result->result.find("ready")) ||
                            (round == 4 && result->failed) ||
                            (round == 6 && !result->failed && result->result.find("remote")))
                            ++trial_.checked_results;
                    }
                }
            }
        }
        return RecordingProvider(profile_, std::vector{std::move(response)})
            .infer(request, context, options);
    }

  private:
    std::shared_ptr<const ModelProfile> profile_;
    Trial &trial_;
};
} // namespace

int main() {
    struct Directory {
        std::filesystem::path path =
            std::filesystem::temp_directory_path() / Id128::generate().to_string();
        ~Directory() {
            std::error_code ec;
            std::filesystem::remove_all(path, ec);
        }
    } root;
    std::filesystem::create_directory(root.path);
    Trial trial;
    FixtureServer server;
    FixtureSigner signer;
    kairo::Executor executor;
    MIRA_CHECK(executor.initialize(kairo::ExecutorConfig{}));
    auto profile = std::make_shared<ModelProfile>(
        make_profile(ProtocolDialect::OpenAIChatCompletionsV1, "https://fixture.example"));
    const ConversationRoute route{m28::make_principal(), "terminal", "private"};
    int deliveries = 0;
    ConversationChannel channel{[](const auto &) { return true; },
                                [&](const auto &, const auto &, const auto &) {
                                    ++deliveries;
                                    return ReplyDelivery::Delivered;
                                }};
    ManagedConversationConfig config{
        .executor = executor,
        .data_directory = root.path,
        .agent_id = Id128::generate(),
        .route = route,
        .session = SessionId::generate(),
        .environment = std::make_shared<test::FakeEnvironment>(),
        .create_model = [&]() -> Result<std::shared_ptr<IModelProvider>> {
            return std::shared_ptr<IModelProvider>(std::make_shared<Provider>(profile, trial));
        }};
    BuiltinToolHandler read = [&](const JsonValue &,
                                  const OperationContext &) -> Result<JsonValue> {
        ++trial.calls;
        return JsonValue{JsonValue::Object{{"ready", true}}};
    };
    config.tools = ManagedToolBinding{};
    MIRA_CHECK(!ManagedConversation::open(config, channel));
    config.tools->authorize = [&](const ConversationRoute &who, auto id, const auto &,
                                  const auto *) {
        return who.principal.user_id == route.principal.user_id &&
               who.destination == route.destination &&
               (id == "fixture.mcp" || trial.granted.load());
    };
    config.tools->catalog =
        ToolCatalog::create(native_trust(), {native_module(read, "deliver_follow_up")}).value();
    MIRA_CHECK(!ManagedConversation::open(config, channel));
    auto trust = native_trust();
    trust.trusted_out_of_process_signers = {"fixture"};
    trust.verifier = &signer;
    config.tools->catalog =
        ToolCatalog::create(trust, {native_module(read)}, {server.source(executor)}).value();
    std::weak_ptr<const ToolCatalog> lifetime = config.tools->catalog;
    auto opened = ManagedConversation::open(config, channel);
    MIRA_CHECK(opened);
    auto &conversation = *opened.value();
    config.tools.reset();
    ConversationMessage message{route.principal, "one", route.channel, route.destination,
                                "check status"};
    auto receive = [&] { return conversation.receive(message, make_control_context()); };
    MIRA_CHECK(receive() && trial.calls == 1 && trial.checked_results == 1);
    MIRA_CHECK(receive().value().duplicate && trial.rounds == 2 && trial.calls == 1);
    message.input_id = "two";
    MIRA_CHECK(receive() && trial.calls == 1 && trial.checked_results == 2 && trial.rounds == 4);
    message.input_id = "three";
    MIRA_CHECK(receive() && server.calls == 1 && trial.rounds == 6 && trial.checked_results == 3);
    MIRA_CHECK(receive().value().duplicate && server.calls == 1);
    MIRA_CHECK(deliveries == 3 && conversation.close() && lifetime.expired());
    (void)executor.shutdown(true);
    return 0;
}

#pragma once

#include "m30/m30_goal_store_fixture.hpp"
#include "role_fixture.hpp"
#include "service_storage.hpp"
#include <kairo/executor.hpp>

#include <cstring>
#include <fstream>

namespace {
// The only scripted boundary is inference. Evidence, citation validation, storage,
// recovery, retrieval and the next business model request all use runtime wiring.
struct DeploymentScript final {
    ModelProfile profile =
        mira::testing::make_profile(ProtocolDialect::OpenAIResponsesV1, "https://deployment.test");
    std::shared_ptr<SubagentProbe> outward = std::make_shared<SubagentProbe>();
    std::shared_ptr<SubagentProbe> decision = std::make_shared<SubagentProbe>();
    std::shared_ptr<SubagentProbe> task = std::make_shared<SubagentProbe>();
    RoleProvider roles{profile, outward, decision};
    SubagentProbeProvider tasks{profile, task};
    std::string memory_reply;
    std::function<void()> episode_proposed;
    std::function<void(const OperationContext &)> score_attempt;
    std::function<void(const JsonValue &)> memory_event;
    std::function<JsonValue(const JsonValue::Array &)> record_page;
    std::atomic<int> created{}, inferred{}, memory_calls{};
};

class DeploymentProvider final : public IModelProvider {
  public:
    explicit DeploymentProvider(DeploymentScript &script) : script_(script) { ++script.created; }
    const ModelProfile &profile() const override { return script_.profile; }
    Result<ModelResponse> infer(const ModelRequest &request, const OperationContext &context,
                                const ProviderInferOptions &options) override {
        ++script_.inferred;
        if (request.input.empty() ||
            !request.input.front().provenance.source.starts_with("mira.memory-agent.system.")) {
            const auto text = request_text(request);
            if (text.find("Mira: outward agent.") != std::string::npos ||
                text.find("Mira: decision agent.") != std::string::npos)
                return script_.roles.infer(request, context, options);
            return script_.tasks.infer(request, context, options);
        }
        if (!request.tools.empty() || request.output_contract.mode != OutputMode::StrictJsonSchema)
            return make_model_error(ModelDomainCode::CapabilityMismatch, "bad memory request");
        ++script_.memory_calls;
        if (script_.score_attempt && request.input.front().provenance.source ==
                                         "mira.memory-agent.system.score.v1")
            script_.score_attempt(context);
        const auto reply = [&](std::string text) {
            auto response = text_response(std::move(text));
            response.request_id = request.request_id;
            response.operation_id = request.operation_id;
            response.profile_id = request.profile_id;
            return response;
        };
        if (!script_.memory_reply.empty())
            return reply(script_.memory_reply);
        for (const auto &item : request.input) {
            for (const auto &part : item.content) {
                const auto *text = std::get_if<TextPart>(&part);
                if (!text)
                    continue;
                const auto payload = parse_json(text->text);
                const auto *events = payload ? payload.value().find("events") : nullptr;
                if (!events || !events->as_array())
                    continue;
                if (script_.record_page)
                    return reply(to_json_string(script_.record_page(*events->as_array())));
                for (const auto &event : *events->as_array()) {
                    if (script_.memory_event)
                        script_.memory_event(event);
                    const auto *type = event.find("type");
                    const auto *data = event.find("data");
                    if (!type || *type != JsonValue{"MiraTaskAgentSettled"} || !data ||
                        !data->find("goal") || *data->find("goal") != JsonValue{"quartzproject"})
                        continue;
                    if (script_.episode_proposed)
                        script_.episode_proposed();
                    return reply(
                        R"({"memories":[{"kind":"episode","text":"quartzproject cobaltmarker","subject":"","value":"","citations":[)" +
                        to_json_string(*event.find("index")) +
                        R"(],"importance":{"uniqueness":0.9,"mira_relevance":0.8}}]})");
                }
            }
        }
        return reply(R"({"memories":[]})");
    }

  private:
    DeploymentScript &script_;
};

[[maybe_unused]] bool wait_for_events(const IEventStore &events, RuntimeId runtime,
                                      std::string type, int count) {
    const auto until = std::chrono::steady_clock::now() + 5s;
    do {
        auto sources = events.read_sources({type, runtime});
        int seen = 0;
        if (sources)
            for (const auto &source : sources.value().sources) {
                auto page = events.read({source.session, {}, 4096});
                if (page)
                    for (const auto &event : page.value().events)
                        if (event.payload.type == type && ++seen >= count)
                            return true;
            }
        std::this_thread::sleep_for(10ms);
    } while (std::chrono::steady_clock::now() < until);
    return false;
}

struct Deployment final {
    mira::testing::RuntimeExecutor owner{1};
    ServiceConfig config{.executor = owner.executor,
                         .data_directory = std::filesystem::temp_directory_path() /
                                           ("mira-m46-" + Id128::generate().to_string()),
                         .agent_id = Id128::generate(),
                         .routes = {},
                         .channel = {},
                         .environment = {},
                         .models = {{"main", {}, {}}},
                         .outward = {"main"},
                         .decision = {"main"},
                         .task = {"main"},
                         .memory = {"main"},
                         .tools = {},
                         .memory_bytes = 16 * 1024 * 1024,
                         .changed = {}};
    ~Deployment() {
        std::error_code ignored;
        std::filesystem::remove_all(config.data_directory, ignored);
    }
};

ModelEntry scripted_entry(std::string key, DeploymentScript &script) {
    return {key, key + " description", [&script]() -> std::shared_ptr<IModelProvider> {
                return std::make_shared<DeploymentProvider>(script);
            }};
}

} // namespace

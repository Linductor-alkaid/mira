#pragma once

#include "support/m3_support.hpp"
#include "support/test.hpp"

#include <kairo/executor.hpp>
#include <mira/adapters/simulator/simulator_environment.hpp>
#include <mira/managed_conversation.hpp>

#include <atomic>
#include <cstdlib>
#include <future>
#include <stdexcept>

namespace mira::testing::public_work {
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
inline const HostRoute route{"someone", "local", "device"};
inline const InboundMessage first{{route, "1"}, "first original", {}};
inline const InboundMessage second{{route, "2"}, "second original", first.input};
inline HostWait wait() { return {Clock::now() + 5s, {}}; }

inline std::string messages(const ModelRequest &request) {
    std::string result;
    for (const auto &item : request.input)
        if (item.role == ModelRole::User)
            for (const auto &part : item.content)
                if (const auto *text = std::get_if<TextPart>(&part))
                    result += text->text + "\n";
    return result;
}

inline bool comparison(const ModelRequest &request) {
    return !request.input.empty() &&
           request.input.front().provenance.source == "mira.input-relations.v1";
}

inline bool decision(const ModelRequest &request) {
    return !request.input.empty() &&
           request.input.front().provenance.source == "mira.input-decisions.v1";
}
inline bool review_reply(const ModelRequest &request) {
    return !request.input.empty() &&
           request.input.front().provenance.source == "mira.input-reply.v1";
}

inline ModelResponse propose(const ModelRequest &request) {
    auto response = text_response("");
    response.output.clear();
    ToolCallOutput call;
    call.provider_call_id.value = "command-1";
    call.tool_id = request.tools.at(0).tool_id;
    call.provider_name = "exec";
    call.arguments = JsonValue::Object{{"command", "fixture-private-command"}, {"cwd", "dir"}};
    call.arguments_digest = digest_string(to_json_string(call.arguments));
    response.output.emplace_back(std::move(call));
    return response;
}

inline bool feedback(const ModelRequest &request) {
    for (const auto &item : request.input)
        for (const auto &part : item.content)
            if (const auto *r = std::get_if<ToolResultPart>(&part)) {
                const auto *output = r->result.find("output");
                const auto *code = r->result.find("exit_code");
                return !r->failed && r->provider_call_id.value == "command-1" && output &&
                       output->as_string() && *output->as_string() == "fixture-private-output" &&
                       code && code->as_integer() && *code->as_integer() == 7;
            }
    return false;
}

enum class Evidence { Normal, Unwritten, Empty, Stale, Contradictory };
class Model final : public IModelProvider {
  public:
    const ModelProfile &profile() const override { return profile_; }
    std::function<void(const OperationContext &)> before_take;
    bool refuse = false;
    bool commands = false;
    bool sending = false;
    bool custom_catalog = false;
    void slots(std::size_t n) { profile_.capabilities.limits.max_tools_per_request = n; }
    void input_slots(std::size_t n) { profile_.capabilities.limits.max_input_items = n; }
    Result<ModelResponse> accept(ModelOffer &offer, const OperationContext &ctx,
                                 const ProviderInferOptions &options) override {
        if (refuse)
            return IModelProvider::accept(offer, ctx, options);
        if (before_take)
            before_take(ctx);
        const auto *request = offer.take();
        if (offer.take())
            invalid = true;
        if (!request)
            return text_response("not a real response");
        return infer(*request, ctx, options);
    }
    Result<ModelResponse> infer(const ModelRequest &request, const OperationContext &ctx,
                                const ProviderInferOptions &) override {
        ++calls;
        if (!ctx.deadline || ctx.operation != request.operation_id ||
            ((comparison(request) || decision(request)) ? !request.tools.empty()
             : custom_catalog
                 ? request.tools.empty()
                 : request.tools.size() != static_cast<std::size_t>(commands + sending) ||
                       (commands && request.tools.front().wire_name != "exec") ||
                       (sending && request.tools.back().wire_name != "post_note")))
            invalid = true;
        if (evidence != Evidence::Normal) {
            trace = {};
            if (evidence != Evidence::Empty) {
                trace.request_id =
                    evidence == Evidence::Stale ? ModelRequestId::generate() : request.request_id;
                trace.confirmed_unwritten = true;
                trace.write_started = evidence == Evidence::Contradictory;
            }
            return make_model_error(ModelDomainCode::ModelDeadlineExceeded, "fixture timeout", true,
                                    request.operation_id);
        }
        auto response = run(request, ctx);
        response.request_id = request.request_id;
        response.operation_id = request.operation_id;
        response.profile_id = request.profile_id;
        return response;
    }
    ModelAttemptReceipt lookup_attempt(ModelRequestId id, const OperationContext &ctx) override {
        ++lookups;
        if (!ctx.deadline || ctx.operation.is_nil() || id.is_nil())
            invalid = true;
        return lookup ? lookup(id, ctx) : IModelProvider::lookup_attempt(id, ctx);
    }
    ModelAttemptReceipt proof(ModelRequestId id, const OperationContext &ctx) const {
        return {ModelAttemptState::Unsent, ctx.operation, id, profile_.profile_digest(), {}, {}};
    }
    void text_only() { profile_.capabilities.function_tools.supported = false; }
    void fixed_profile() {
        profile_.id = *ModelProfileId::parse("22222222222222222222222222222222");
    }
    std::function<ModelAttemptReceipt(ModelRequestId, const OperationContext &)> lookup;
    std::atomic<int> lookups{0};
    const TransportTrace &last_trace() const override { return trace; }
    TransportTrace trace;
    Evidence evidence = Evidence::Normal;
    void set_timeout(std::chrono::milliseconds timeout) { profile_.deadlines.total = timeout; }
    std::atomic<int> calls{0};
    std::atomic<bool> invalid{false};
    std::function<ModelResponse(const ModelRequest &, const OperationContext &)> run =
        [](const auto &, const auto &) { return text_response("private draft"); };

  private:
    ModelProfile profile_ =
        make_profile(ProtocolDialect::OpenAIChatCompletionsV1, "https://fixture.test");
};
struct Fixture {
    std::filesystem::path root =
        std::filesystem::temp_directory_path() / Id128::generate().to_string();
    Id128 agent = Id128::generate();
    std::shared_ptr<Model> model = std::make_shared<Model>();
    std::atomic<int> effects{0};
    std::atomic<int> factories{0};
    Fixture() { std::filesystem::create_directory(root); }
    ~Fixture() { std::filesystem::remove_all(root); }
    ServiceConfig config(kairo::Executor &executor) {
        return {.executor = executor,
                .data_directory = root,
                .agent_id = agent,
                .routes = {route},
                .channel = {[](const HostRoute &, HostAccess access) {
                                return access != HostAccess::CompareInputs &&
                                       access != HostAccess::Send;
                            },
                            [this](const HostRoute &, DeliveryOffer &, const OperationContext &) {
                                ++effects;
                                return DeliveryReceipt{};
                            },
                            [this](const HostRoute &, OperationId, const HostWait &) {
                                ++effects;
                                return DeliveryReceipt{};
                            }},
                .environment = std::make_shared<adapters::simulator::SimulatorEnvironment>(),
                .create_model = [this]() -> Result<std::shared_ptr<IModelProvider>> {
                    ++factories;
                    return std::shared_ptr<IModelProvider>(model);
                },
                .tools = {},
                .memory_bytes = 2 * 1024 * 1024,
                .pending_inputs = 10,
                .changed = {}};
    }
};
inline std::optional<WorkView> until(ManagedConversation &api, Id128 acceptance, TaskState expected,
                                     const HostRoute &lookup = route) {
    const auto limit = wait();
    while (Clock::now() < limit.deadline) {
        auto progress = api.progress(lookup, acceptance, limit);
        if (!progress || progress.value().size() != 1)
            return {};
        auto view = progress.value().front();
        if (view.work.is_nil() || view.work == acceptance || view.generation != 1 ||
            !view.visible_result.empty())
            return {};
        if (view.state == expected)
            return view;
    }
    return {};
}
} // namespace mira::testing::public_work

#include "m28/m28_support.hpp"
#include "m40/host_tool_fixture.hpp"
#include "support/harness_support.hpp"

#include <mira/event_store.hpp>
#include <mira/turn_engine.hpp>

#include <atomic>
#include <filesystem>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace mira;
using namespace mira::testing;
using namespace std::chrono_literals;

void check(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

template <class T> T take(Result<T> result) {
    if (!result)
        throw std::runtime_error(result.error().safe_message);
    return std::move(result).value();
}

struct ProviderTrace final {
    std::mutex mutex;
    std::vector<ModelRequest> requests;
    std::size_t cursor = 0;
};

class RestrictedConversationProvider final : public IModelProvider {
  public:
    RestrictedConversationProvider(std::shared_ptr<const ModelProfile> profile,
                                   std::shared_ptr<ProviderTrace> trace)
        : profile_(std::move(profile)), trace_(std::move(trace)) {}

    [[nodiscard]] const ModelProfile &profile() const override { return *profile_; }

    [[nodiscard]] Result<ModelResponse> infer(const ModelRequest &request,
                                              const OperationContext &context,
                                              const ProviderInferOptions &) override {
        if (context.cancelled())
            return make_model_error(ModelDomainCode::ModelCancelled,
                                    "restricted fixture provider cancelled", false,
                                    request.operation_id);

        std::size_t turn = 0;
        {
            const std::lock_guard lock(trace_->mutex);
            trace_->requests.push_back(request);
            turn = trace_->cursor++;
        }

        ModelResponse response;
        if (turn % 2 == 0) {
            const auto tool =
                std::ranges::find_if(request.tools, [](const ExposedToolSpec &candidate) {
                    return candidate.wire_name.find("read_status") != std::string::npos;
                });
            if (tool == request.tools.end()) {
                std::string names = "restricted fixture tools:";
                for (const auto &candidate : request.tools)
                    names += " [" + candidate.wire_name + "]";
                return make_model_error(ModelDomainCode::ProtocolViolation, std::move(names), false,
                                        request.operation_id);
            }
            BuiltinToolSpec spec;
            spec.tool_id = tool->tool_id;
            spec.wire_name = tool->wire_name;
            response = tool_call_response(spec, R"({})", "restricted-status-call");
        } else {
            response = text_response("status accepted");
        }
        response.request_id = request.request_id;
        response.operation_id = request.operation_id;
        response.profile_id = request.profile_id;
        return response;
    }

  private:
    std::shared_ptr<const ModelProfile> profile_;
    std::shared_ptr<ProviderTrace> trace_;
};

[[nodiscard]] bool has_tool_result(const ModelRequest &request, std::string_view expected) {
    for (const auto &item : request.input) {
        for (const auto &part : item.content) {
            const auto *result = std::get_if<ToolResultPart>(&part);
            if (result == nullptr)
                continue;
            if (to_json_string(result->result).find(expected) != std::string::npos)
                return true;
        }
    }
    return false;
}

[[nodiscard]] bool same_route(const ConversationRoute &left, const ConversationRoute &right) {
    return left.principal.tenant_id == right.principal.tenant_id &&
           left.principal.user_id == right.principal.user_id &&
           left.principal.host_id == right.principal.host_id &&
           left.principal.identity_version == right.principal.identity_version &&
           left.channel == right.channel && left.destination == right.destination;
}

void run() {
    struct PrivateDirectory {
        std::filesystem::path path = std::filesystem::temp_directory_path() /
                                     ("mira-m46-restricted-" + Id128::generate().to_string());
        ~PrivateDirectory() {
            std::error_code ignored;
            std::filesystem::remove_all(path, ignored);
        }
    } root;
    std::filesystem::create_directory(root.path);

    kairo::Executor executor;
    check(static_cast<bool>(executor.initialize(kairo::ExecutorConfig{})),
          "start restricted conversation executor");

    const auto profile = std::make_shared<ModelProfile>(
        make_profile(ProtocolDialect::OpenAIChatCompletionsV1, "https://fixture.example"));
    const auto trace = std::make_shared<ProviderTrace>();
    std::size_t model_creates = 0;
    const auto route = ConversationRoute{m28::make_principal(), "fixture", "primary"};
    std::atomic<bool> route_allowed{true};
    std::atomic<std::size_t> tool_calls{0};
    std::vector<std::string> delivered;

    auto catalog = take(ToolCatalog::create(
        native_trust(), {native_module([&](const JsonValue &, const OperationContext &) {
            ++tool_calls;
            return JsonValue(JsonValue::Object{{"status", "ready"}});
        })}));

    TurnEngineConfig config{
        .executor = executor,
        .data_directory = root.path,
        .agent_id = Id128::generate(),
        .routes = {route},
        .environment = std::make_shared<test::FakeEnvironment>(),
        .create_model = [&]() -> Result<std::shared_ptr<IModelProvider>> {
            ++model_creates;
            std::shared_ptr<IModelProvider> provider =
                std::make_shared<RestrictedConversationProvider>(profile, trace);
            return provider;
        },
        .tools =
            ManagedToolBinding{catalog, [&](const ConversationRoute &who, std::string_view name,
                                            const ModuleToolSpec &tool, const JsonValue *) {
                                   return same_route(who, route) && name == "fixture.desktop" &&
                                          tool.name == "read_status" && route_allowed.load();
                               }}};

    ConversationChannel channel{[&](const ConversationRoute &who) {
                                    return same_route(who, route) && route_allowed.load();
                                },
                                [&](const ConversationRoute &who, const ConversationReply &reply,
                                    const OperationContext &context) {
                                    check(same_route(who, route) && !context.cancelled() &&
                                              reply.kind == ConversationOutputKind::Reply,
                                          "channel receives an authorized ordinary reply");
                                    delivered.emplace_back(reply.text);
                                    return ReplyDelivery::Delivered;
                                }};

    auto conversation = take(TurnEngine::open(config, channel));
    check(model_creates > 0, "open creates the model through Mira");

    ConversationMessage message{route.principal, "restricted-1", route.channel, route.destination,
                                "read the current status"};
    const auto first = take(conversation->receive(message, make_control_context()));
    check(first.delivery == ReplyDelivery::Delivered && !first.duplicate &&
              !first.needs_reconciliation && !first.memory_error &&
              first.memory_write == MemoryWriteState::Written && delivered.size() == 1 &&
              delivered.front() == "status accepted",
          "open plus receive settles one delivered turn and records memory");
    check(tool_calls == 1, "the model tool call executes exactly once");

    std::vector<ModelRequest> requests;
    {
        const std::lock_guard lock(trace->mutex);
        requests = trace->requests;
    }
    check(requests.size() == 2 && requests[0].task_id == requests[1].task_id &&
              requests[0].input.size() >= 2 && has_tool_result(requests[1], "ready"),
          "the second model request carries the canonical tool feedback in one task context");
    bool saw_user_text = false;
    for (const auto &item : requests[0].input) {
        for (const auto &part : item.content) {
            if (const auto *text = std::get_if<TextPart>(&part);
                text != nullptr && text->text.find("read the current status") != std::string::npos)
                saw_user_text = true;
        }
    }
    check(saw_user_text, "the first model request carries the inbound message context");

    const auto duplicate = take(conversation->receive(message, make_control_context()));
    check(duplicate.duplicate && duplicate.delivery == ReplyDelivery::Delivered &&
              delivered.size() == 1,
          "a terminal receipt makes redelivery observable without rerunning the turn");
    {
        const std::lock_guard lock(trace->mutex);
        check(trace->requests.size() == 2, "redelivery does not call the model again");
    }

    route_allowed = false;
    message.input_id = "restricted-2";
    message.text = "read the status after revocation";
    const auto denied = conversation->receive(message, make_control_context());
    check(!denied && denied.error().code == ErrorCode::PermissionDenied && delivered.size() == 1 &&
              tool_calls == 1,
          "route revocation prevents a new autonomous turn and external delivery");

    route_allowed = true;
    message.input_id = "restricted-1";
    message.text = "read the current status";

    // Simulate a process stop after external delivery and before the durable
    // memory receipt. The old reply journal is extended with only the pending
    // memory marker; the next open must repair memory without sending again.
    const auto closed = conversation->close();
    check(closed.has_value(), "close drains the unique conversation service");
    FileEventStore events(root.path / "events");
    const auto pending =
        events.append({EventId::generate(),
                       RuntimeId::generate(),
                       SessionId{first.delivery_id.value},
                       {},
                       {"mira.conversation.memory-pending.v1", {}, EventClass::Critical}});
    check(pending.has_value(), "append the simulated post-delivery memory boundary");

    const auto reopened = take(TurnEngine::open(config, channel));
    const auto repaired = take(reopened->receive(message, make_control_context()));
    check(repaired.duplicate && repaired.delivery == ReplyDelivery::Delivered &&
              repaired.memory_write == MemoryWriteState::Written && !repaired.memory_error &&
              delivered.size() == 1,
          "reopen repairs pending memory without repeating external delivery");
    {
        const std::lock_guard lock(trace->mutex);
        check(trace->requests.size() == 2, "memory repair does not call the model again");
    }
    const auto after_close = reopened->close();
    check(after_close.has_value(), "reopened conversation closes cleanly");
    (void)executor.shutdown(true);
}
} // namespace

int main() {
    try {
        run();
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

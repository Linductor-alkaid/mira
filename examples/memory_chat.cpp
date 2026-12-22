#include <mira/adapters/net/mbedtls_tls.hpp>
#include <mira/adapters/net/socket_transport.hpp>
#include <mira/adapters/simulator/simulator_environment.hpp>
#include <mira/agent_persona.hpp>
#include <mira/environment.hpp>
#include <mira/json.hpp>
#include <mira/managed_conversation.hpp>
#include <mira/model_provider.hpp>

#include <kairo/executor.hpp>

#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace {
using namespace mira;
using namespace mira::adapters::net;
using namespace std::chrono_literals;

void require(bool condition, const char *stage) {
    if (!condition)
        throw std::runtime_error(stage);
}

template <class T> T take(Result<T> result, const char *stage) {
    if (!result)
        throw std::runtime_error(std::string(stage) + ": " + result.error().safe_message);
    if constexpr (!std::is_void_v<T>)
        return std::move(result).value();
}

std::string setting(const char *name) {
#ifdef _WIN32
    char *raw = nullptr;
    std::size_t size = 0;
    if (_dupenv_s(&raw, &size, name) != 0)
        return {};
    const std::unique_ptr<char, decltype(&std::free)> value(raw, &std::free);
    return value ? value.get() : "";
#else
    const char *value = std::getenv(name);
    return value ? value : "";
#endif
}

class ChatSecret final : public ISecretResolver {
  public:
    explicit ChatSecret(std::string key) : key_(std::move(key)) {}
    Result<std::string> resolve(const SecretRef &ref) override {
        if (ref.name == "memory-chat-key")
            return key_;
        return make_model_error(ModelDomainCode::AuthenticationFailed, "unknown secret reference");
    }

  private:
    std::string key_;
};

Id128 local_agent(const std::filesystem::path &root) {
    const auto path = root / "agent-id";
    if (!std::filesystem::exists(path)) {
        const auto id = Id128::generate();
        std::ofstream output(path);
        output << id.to_string() << '\n';
        output.close();
        require(output.good(), "cannot save local agent identity");
    }
    std::ifstream input(path);
    std::string value;
    input >> value;
    const auto id = Id128::parse(value);
    require(id && !id->is_nil(), "invalid local agent identity");
    return *id;
}

PrincipalContext local_principal(const std::filesystem::path &root) {
    const auto path = root / "principal";
    if (!std::filesystem::exists(path)) {
        std::ofstream output(path);
        output << TenantId::generate().to_string() << '\n'
               << UserId::generate().to_string() << '\n'
               << HostInstanceId::generate().to_string() << '\n';
        output.close();
        require(output.good(), "cannot save local principal");
    }
    std::ifstream input(path);
    std::string tenant, user, host;
    input >> tenant >> user >> host;
    const auto tenant_id = Id128::parse(tenant);
    const auto user_id = Id128::parse(user);
    const auto host_id = Id128::parse(host);
    require(tenant_id && user_id && host_id && !tenant_id->is_nil() && !user_id->is_nil() &&
                !host_id->is_nil(),
            "invalid local principal");
    PrincipalContext principal;
    principal.tenant_id = TenantId{*tenant_id};
    principal.user_id = UserId{*user_id};
    principal.host_id = HostInstanceId{*host_id};
    principal.identity_version = 1;
    principal.auth_strength = AuthenticationStrength::Strong;
    CapabilityGrant grant;
    grant.source = GrantSource::Host;
    grant.version = 1;
    grant.capability = "mira.interaction.input";
    principal.grants.push_back(grant);
    return principal;
}

std::optional<AgentPersonaConfiguration> load_persona(const std::filesystem::path &root) {
    const auto path = root / "agent-persona.json";
    if (!std::filesystem::exists(path))
        return std::nullopt;
    std::ifstream input(path, std::ios::binary);
    require(input.is_open(), "cannot open agent persona");
    return take(read_agent_persona_config(input), "read agent persona");
}

std::chrono::minutes load_time_offset() {
    const auto offset = setting("MIRA_MEMORY_TIME_OFFSET_MINUTES");
    if (!offset.empty()) {
        int minutes = 0;
        const auto parsed = std::from_chars(offset.data(), offset.data() + offset.size(), minutes);
        require(parsed.ec == std::errc{} && parsed.ptr == offset.data() + offset.size() &&
                    minutes >= -1440 && minutes <= 1440,
                "MIRA_MEMORY_TIME_OFFSET_MINUTES must be a signed UTC offset in minutes");
        return std::chrono::minutes{minutes};
    }
    return {};
}

bool receive_lines(ManagedConversation &conversation, const PrincipalContext &principal,
                   bool uses_message_ids) {
    bool success = true;
    std::string line;
    while (std::getline(std::cin, line)) {
        if (!uses_message_ids && line.empty())
            continue;
        const auto separator = uses_message_ids ? line.find('\t') : std::string::npos;
        if (uses_message_ids && separator == std::string::npos) {
            success = false;
            std::cerr << "expected MESSAGE_ID followed by a tab and the message\n";
            continue;
        }
        const auto result = conversation.receive(
            {principal,
             uses_message_ids ? line.substr(0, separator) : Id128::generate().to_string(),
             "terminal", "stdout", uses_message_ids ? line.substr(separator + 1) : line},
            make_control_context());
        if (!result) {
            success = false;
            std::cerr << result.error().safe_message;
            if (result.error().operation_id)
                std::cerr << " delivery=" << result.error().operation_id->to_string();
            std::cerr << '\n';
            continue;
        }
        const auto &receipt = result.value();
        if (receipt.needs_reconciliation || receipt.delivery == ReplyDelivery::Uncertain)
            std::cerr << "reconcile " << receipt.delivery_id.to_string() << '\n';
        else if (receipt.delivery == ReplyDelivery::NotSent)
            std::cerr << "reply not sent\n";
        if (receipt.memory_error)
            std::cerr << "memory record: " << receipt.memory_error->safe_message << '\n';
        for (const auto &diagnostic : receipt.diagnostics)
            std::cerr << diagnostic << '\n';
    }
    return success;
}

struct ChatModel final {
    std::shared_ptr<const ModelProfile> profile;
    std::shared_ptr<SocketHttpTransport> transport;

    std::shared_ptr<IModelProvider> provider() const {
        return std::make_shared<OpenAiCompatibleProvider>(profile, transport, nullptr);
    }
};

ChatModel connect_model(kairo::Executor &executor) {
    auto profile = std::make_shared<ModelProfile>();
    profile->id = ModelProfileId::generate();
    profile->display_name = "Mira Memory Chat";
    profile->dialect = ProtocolDialect::OpenAIChatCompletionsV1;
    profile->endpoint_origin = setting("MIRA_MEMORY_ENDPOINT_ORIGIN");
    profile->api_prefix = setting("MIRA_MEMORY_API_PREFIX");
    if (profile->api_prefix.empty())
        profile->api_prefix = "/v1";
    profile->model_selector = setting("MIRA_MEMORY_MODEL");
    const auto configure_limit = [](const char *name, std::uint64_t &limit) {
        const auto text = setting(name);
        if (text.empty())
            return;
        const auto end = text.data() + text.size();
        const auto parsed = std::from_chars(text.data(), end, limit);
        require(parsed.ec == std::errc{} && parsed.ptr == end && limit != 0,
                "model token limits must be positive integers");
    };
    configure_limit("MIRA_MEMORY_CONTEXT_TOKENS", profile->capabilities.limits.max_context_tokens);
    configure_limit("MIRA_MEMORY_MAX_OUTPUT_TOKENS",
                    profile->capabilities.limits.max_output_tokens);
    profile->credential = SecretRef{"memory-chat-key"};
    profile->capabilities.text = {true, CapabilityEvidence::Configured, "host configured"};
    profile->capabilities.function_tools = {true, CapabilityEvidence::Configured,
                                            "host configured"};
    profile->deadlines.first_byte = 60s;
    profile->default_data_policy.store = false;
    profile->max_redirects = 0;
    auto key = setting("MIRA_MEMORY_API_KEY");
    require(!profile->model_selector.empty() && !key.empty(),
            "set MIRA_MEMORY_MODEL and MIRA_MEMORY_API_KEY");
    std::shared_ptr<MbedTlsChannelFactory> tls;
    if (profile->endpoint_origin.starts_with("https://")) {
        const auto ca_file = setting("MIRA_MEMORY_CA_FILE");
        require(!ca_file.empty(), "set MIRA_MEMORY_CA_FILE to a CA bundle");
        tls = std::make_shared<MbedTlsChannelFactory>(ca_file);
        require(tls->initialize(), "initialize TLS");
    } else {
        // Local compatible services can use plain HTTP with a dummy credential.
        require(profile->endpoint_origin.starts_with("http://127.0.0.1:") && key == "local",
                "use an HTTPS endpoint or a loopback HTTP endpoint with the dummy key 'local'");
        profile->allow_private_endpoint = true;
    }
    take(profile->validate(), "validate model profile");
    auto secrets = std::make_shared<ChatSecret>(std::move(key));
    auto transport = std::make_shared<SocketHttpTransport>(executor, secrets, tls);
    require(transport->start(), "start model transport");
    return {std::move(profile), std::move(transport)};
}

void run_managed_dialog(kairo::Executor &executor, const std::filesystem::path &root,
                        const PrincipalContext &principal, Id128 agent_id, std::string reporter,
                        std::chrono::minutes time_offset, bool uses_message_ids) {
    auto persona = load_persona(root);
    const auto model = connect_model(executor);
    const ConversationRoute route{principal, "terminal", "stdout"};
    const auto authorize = [&route](const ConversationRoute &candidate) {
        return candidate.principal.tenant_id == route.principal.tenant_id &&
               candidate.principal.user_id == route.principal.user_id &&
               candidate.principal.host_id == route.principal.host_id &&
               candidate.principal.identity_version == route.principal.identity_version &&
               candidate.channel == route.channel && candidate.destination == route.destination;
    };
    std::mutex output_mutex;
    auto conversation =
        take(ManagedConversation::open(
                 {.executor = executor,
                  .data_directory = root,
                  .agent_id = agent_id,
                  .routes = {route},
                  .environment = std::make_shared<adapters::simulator::SimulatorEnvironment>(),
                  .create_model = [&model]() -> Result<std::shared_ptr<IModelProvider>> {
                      return model.provider();
                  },
                  .reporter = std::move(reporter),
                  .time_offset = time_offset,
                  .persona = std::move(persona)},
                 {authorize,
                  [&](const ConversationRoute &destination, const ConversationReply &reply,
                      const OperationContext &context) {
                      const std::lock_guard lock(output_mutex);
                      if (context.cancelled_or_expired(Timestamp::now()) || !authorize(destination))
                          return ReplyDelivery::NotSent;
                      if (reply.kind == ConversationOutputKind::FollowUp) {
                          const auto line = to_json_string(
                              JsonValue::Object{{"operation", context.operation.to_string()},
                                                {"session", context.session.to_string()},
                                                {"task", context.task.to_string()},
                                                {"message", std::string(reply.text)}});
                          std::cout << line << '\n' << std::flush;
                      } else {
                          std::cout << reply.text << '\n' << std::flush;
                      }
                      return std::cout ? ReplyDelivery::Delivered : ReplyDelivery::Uncertain;
                  }}),
             "start managed conversation");
    std::cerr << "commitment-dispatch ready" << '\n';
    const bool success = receive_lines(*conversation, principal, uses_message_ids);
    const auto status = take(conversation->close(), "close managed conversation");
    std::cerr << "commitment-dispatch submitted=" << status.submitted
              << " started=" << status.started << " fulfilled=" << status.fulfilled
              << " failures=" << status.failures << " continued=" << status.continued
              << " completed-occurrences=" << status.completed_occurrences
              << " declined=" << status.declined << '\n';
    require(success, "one or more conversation inputs failed");
}

} // namespace

int main(int argc, char **argv) {
    const bool uses_message_ids = argc == 3 && std::string_view(argv[2]) == "--message-ids";
    if (argc != 2 && !uses_message_ids) {
        std::cerr << "Usage: mira_memory_chat PRIVATE_DATA_DIRECTORY [--message-ids]\n";
        return 2;
    }
    kairo::Executor executor;
    kairo::ExecutorConfig config;
    config.min_threads = 4;
    config.max_threads = 4;
    if (!executor.initialize(config))
        return 1;
    int code = 0;
    try {
        const std::filesystem::path root(argv[1]);
        require(std::filesystem::is_directory(root), "create a private data directory first");
        require(std::filesystem::exists(root / "principal") ==
                    std::filesystem::exists(root / "agent-id"),
                "incomplete local identity");
        const auto principal = local_principal(root);
        const auto agent_id = local_agent(root);
        auto reporter = setting("MIRA_MEMORY_SPEAKER");
        if (reporter.empty())
            reporter = "local";
        run_managed_dialog(executor, root, principal, agent_id, std::move(reporter),
                           load_time_offset(), uses_message_ids);
    } catch (const std::exception &error) {
        std::cerr << "memory chat: " << error.what() << '\n';
        code = 1;
    }
    if (executor.shutdown(true) != kairo::ShutdownResult::Completed) {
        std::cerr << "memory chat: executor shutdown failed\n";
        return 1;
    }
    return code;
}

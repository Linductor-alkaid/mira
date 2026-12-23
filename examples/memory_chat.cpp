#include <mira/adapters/net/mbedtls_tls.hpp>
#include <mira/adapters/net/socket_transport.hpp>
#include <mira/adapters/simulator/simulator_environment.hpp>
#include <mira/environment.hpp>
#include <mira/managed_conversation.hpp>
#include <mira/provider.hpp>

#include <kairo/executor.hpp>

#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iostream>
#include <memory>
#include <mutex>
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

Result<std::shared_ptr<IModelProvider>> connect_model(kairo::Executor &executor) {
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
    return make_chat_provider(std::move(profile), std::move(transport));
}

HostWait wait_limit() { return {std::chrono::steady_clock::now() + 30s, {}}; }

bool run_managed_dialog(kairo::Executor &executor, const std::filesystem::path &root,
                        bool uses_message_ids) {
    const auto agent = Id128::parse(setting("MIRA_MEMORY_AGENT_ID"));
    require(agent && !agent->is_nil(), "set a stable MIRA_MEMORY_AGENT_ID");
    const HostRoute terminal{"local", "terminal", "stdout"};
    const auto authorize = [terminal](const HostRoute &route, HostAccess access) {
        return route == terminal && (access == HostAccess::Receive || access == HostAccess::Send ||
                                     access == HostAccess::Inspect);
    };
    std::mutex output;
    auto send = [&](const HostRoute &route, std::string_view text,
                    const OperationContext &context) {
        const std::lock_guard lock(output);
        if (context.cancelled_or_expired(Timestamp::now()) || !authorize(route, HostAccess::Send))
            return DeliveryState::NotSent;
        std::cout << text << '\n' << std::flush;
        // A successful write is not a durable channel receipt.
        return DeliveryState::Uncertain;
    };

    auto service =
        take(ManagedConversation::open(
                 {.executor = executor,
                  .data_directory = root,
                  .agent_id = *agent,
                  .routes = {terminal},
                  .channel = {authorize, send,
                              [](const HostRoute &, OperationId, const HostWait &) {
                                  return DeliveryState::Uncertain;
                              }},
                  .environment = std::make_shared<adapters::simulator::SimulatorEnvironment>(),
                  .create_model = [&executor] { return connect_model(executor); },
                  .tools = {}, // Restricted service: do not register host tools.
                  .memory_bytes = 64 * 1024 * 1024,
                  .pending_inputs = 16,
                  .changed = {},
                  // Intake only: no command or file adapters.
                  .execute_command = {},
                  .snapshot_file = {},
                  .commit_file = {}}),
             "open persistent service");
    std::cerr << "Restricted intake only; no replies or actions will be dispatched.\n";
    bool success = true;
    std::string line;
    while (std::getline(std::cin, line)) {
        if (!uses_message_ids && line.empty())
            continue;
        const auto separator = uses_message_ids ? line.find('\t') : std::string::npos;
        if (uses_message_ids && (separator == std::string::npos || !separator)) {
            std::cerr << "expected MESSAGE_ID followed by a tab and the message\n";
            success = false;
            continue;
        }
        const InputReference input{terminal, uses_message_ids ? line.substr(0, separator)
                                                              : Id128::generate().to_string()};
        const auto receipt = service->receive(
            {input, uses_message_ids ? line.substr(separator + 1) : line, {}}, wait_limit());
        if (receipt.state == IntakeState::Accepted) {
            std::cerr << "accepted: " << receipt.acceptance->to_string() << '\n';
            continue;
        }
        if (receipt.state == IntakeState::Rejected) {
            std::cerr << "input rejected\n";
        } else {
            const auto checked = service->inspect(input, wait_limit());
            if (checked && checked.value().state == IntakeState::Accepted) {
                // inspect verifies the identity, not the body of this attempt.
                std::cerr << "existing receipt: " << checked.value().acceptance->to_string()
                          << "; verify the original message\n";
            } else {
                std::cerr << "intake unresolved; do not resend under a new ID\n";
            }
        }
        success = false;
    }
    // Keep the channel and executor alive across bounded waits on the same close.
    for (;;) {
        const auto closed = take(service->close(wait_limit()), "close persistent service");
        if (closed.state == CloseState::Draining) {
            std::cerr << "shutdown still draining; pending work: " << closed.pending_work << '\n';
            continue;
        }
        if (closed.state == CloseState::ClosedWithPendingEffects)
            std::cerr << "pending effects: " << closed.pending_effects.size() << '\n';
        else
            require(closed.state == CloseState::Closed, "shutdown incomplete");
        std::cerr << "pending inputs: " << closed.pending_work << '\n';
        return success;
    }
}
} // namespace

int main(int argc, char **argv) {
    const bool ids = argc == 3 && std::string_view(argv[2]) == "--message-ids";
    if (argc != 2 && !ids) {
        std::cerr << "Usage: mira_memory_chat PRIVATE_DATA_DIRECTORY [--message-ids]\n";
        return 2;
    }
    kairo::Executor executor;
    if (!executor.initialize(kairo::ExecutorConfig{}))
        return 1;
    bool success = false;
    try {
        require(std::filesystem::is_directory(argv[1]), "create a private data directory first");
        success = run_managed_dialog(executor, argv[1], ids);
    } catch (const std::exception &error) {
        std::cerr << "memory chat: " << error.what() << '\n';
    }
    return executor.shutdown(true) == kairo::ShutdownResult::Completed && success ? 0 : 1;
}

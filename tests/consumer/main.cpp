#include <mira/adapters/net/mcp_digest.hpp>
#include <mira/adapters/net/socket_transport.hpp>
#include <mira/adapters/simulator/simulator_environment.hpp>
#include <mira/managed_conversation.hpp>
#include <mira/version.hpp>

#ifdef MIRA_CONSUMER_HAS_MBEDTLS
#include <mira/adapters/net/mbedtls_tls.hpp>
#endif

#ifdef MIRA_CONSUMER_HAS_OPENSSL
#include <mira/adapters/net/openssl_tls.hpp>
#endif
#ifdef MIRA_CONSUMER_HAS_PNG
#include <mira/adapters/image/png.hpp>
#endif

#include <kairo/executor.hpp>

#include <chrono>
#include <memory>
#include <utility>

namespace {
using namespace mira;
static_assert(kVersion.major == 1 && kVersion.minor == 0 && kVersion.patch == 0);

// Positive compile/link witness for the instance interface. The service is not available yet.
void exercise(ManagedConversation &service, const HostRoute &route) {
    const HostWait wait{std::chrono::steady_clock::now() + std::chrono::seconds(1), {}};
    InboundMessage message{{route, "channel-id"}, "hello", {}};
    const auto receipt = service.receive(message, wait);
    const auto checked = service.inspect(message.input, wait);
    if (checked && checked.value().acceptance) {
        (void)service.progress(route, *checked.value().acceptance, wait);
    }
    (void)service.history(route, {}, wait);
    (void)service.define_workflow(route, JsonValue::Object{}, wait);
    (void)service.close(wait);
    (void)receipt;
}

int check_package(kairo::Executor &executor) {
    auto environment = std::make_shared<adapters::simulator::SimulatorEnvironment>();
    ObservationRequest request;
    request.required.screen = true;
    const auto observation = environment->observe(request, make_control_context());
    if (!observation || !observation.value().screen)
        return 1;
    auto transport = std::make_shared<adapters::net::SocketHttpTransport>(
        executor, std::make_shared<NullSecretResolver>());
    if (!transport->start() || !transport->running())
        return 2;
    transport->shutdown();
    if (transport->running())
        return 3;
#ifdef MIRA_CONSUMER_HAS_MBEDTLS
    adapters::net::MbedTlsChannelFactory tls{"/nonexistent/mira-consumer-ca.pem"};
    if (tls.initialize())
        return 4;
#endif
#ifdef MIRA_CONSUMER_HAS_OPENSSL
    adapters::net::OpenSslTlsChannelFactory openssl{"/nonexistent/mira-consumer-ca.pem"};
    if (openssl.initialize())
        return 10;
#endif
#ifdef MIRA_CONSUMER_HAS_PNG
    const std::byte pixel[4]{};
    const auto png = adapters::image::encode_rgba8_png(pixel, 1, 1, 4, 4096);
    if (!png || png.value().empty())
        return 11;
#endif
    const auto invalid = make_chat_provider(nullptr, transport);
    if (invalid || invalid.error().code != ErrorCode::InvalidArgument)
        return 9;
    if (adapters::net::mcp_manifest_digest("fixture", "fixture", 1, 4096, "[]"))
        return 5;
    const HostRoute route{"local", "fixture", "sink"};
    bool called = false;
    auto config =
        ServiceConfig{.executor = executor,
                      .data_directory = {},
                      .agent_id = Id128::generate(),
                      .routes = {route},
                      .channel = {[&](const HostRoute &, HostAccess) {
                                      called = true;
                                      return false;
                                  },
                                  [&](const HostRoute &, std::string_view, const OperationContext &,
                                      const PublicationHandoff &handoff) {
                                      if (!handoff())
                                          return DeliveryState::NotSent;
                                      called = true;
                                      return DeliveryState::NotSent;
                                  },
                                  [&](const HostRoute &, OperationId, const HostWait &) {
                                      called = true;
                                      return DeliveryState::Uncertain;
                                  }},
                      .environment = environment,
                      .models = {{"main",
                                  {},
                                  [&] {
                                      called = true;
                                      return make_chat_provider(nullptr, transport);
                                  }}},
                      .outward = {"main"},
                      .decision = {"main"},
                      .task = {"main"},
                      .memory = {"main"},
                      .tools = {},
                      .memory_bytes = 1024 * 1024,
                      .changed = [&] { called = true; }};
    const auto opened = ManagedConversation::open(std::move(config));
    if (opened || called || opened.error().code != ErrorCode::InvalidArgument)
        return 6;
    return 0;
}
} // namespace

int main() {
    // Keep all instance references in the link even in optimized builds, without calling them.
    auto *volatile witness = &exercise;
    (void)witness;
    kairo::Executor executor;
    if (!executor.initialize(kairo::ExecutorConfig{}))
        return 7;
    const int result = check_package(executor);
    return executor.shutdown(true) == kairo::ShutdownResult::Completed ? result : 8;
}

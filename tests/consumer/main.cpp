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

// Positive compile/link witness for the instance interface.
void exercise(ManagedConversation &service, const HostRoute &route) {
    const HostWait wait{std::chrono::steady_clock::now() + std::chrono::seconds(1), {}};
    InboundMessage message{{route, "channel-id"}, "hello", {}};
    const auto receipt = service.receive(message, wait);
    const auto checked = service.inspect(message.input, wait);
    if (checked && checked.value().acceptance) {
        const auto work = service.progress(route, *checked.value().acceptance, wait);
        if (work && !work.value().empty()) {
            const auto &item = work.value().front();
            (void)service.control(
                route,
                {OperationId::generate(), ControlKind::CancelWork, item.work, {}, item.generation},
                wait);
        }
    }
    (void)service.history(route, {}, wait);
    const HostControl takeover{OperationId::generate(), ControlKind::TakeOver, {}, "desktop", 1};
    (void)service.control(route, takeover, wait);
    (void)service.inspect_control(route, takeover.request, wait);
    (void)service.control(route, {OperationId::generate(), ControlKind::Release, {}, "desktop", 1},
                          wait);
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
    auto config = ServiceConfig{
        .executor = executor,
        .data_directory = {},
        .agent_id = Id128::generate(),
        .routes = {route},
        .channel = {[&](const HostRoute &, HostAccess) {
                        called = true;
                        return false;
                    },
                    [&](const HostRoute &, DeliveryOffer &, const OperationContext &) {
                        called = true;
                        return DeliveryReceipt{};
                    },
                    [&](const HostRoute &, OperationId, const HostWait &) {
                        called = true;
                        return DeliveryReceipt{};
                    }},
        .environment = environment,
        .create_model =
            [&] {
                called = true;
                return make_chat_provider(nullptr, transport);
            },
        .tools = {},
        .memory_bytes = 1024 * 1024,
        .pending_inputs = 1,
        .changed = [&] { called = true; }};
    const auto opened = ManagedConversation::open(config);
    if (opened || called || opened.error().code != ErrorCode::InvalidArgument)
        return 6;
    const auto root = std::filesystem::temp_directory_path() / Id128::generate().to_string();
    if (!std::filesystem::create_directory(root))
        return 12;
    config.data_directory = root;
    config.channel.authorized = [route](const HostRoute &candidate, HostAccess access) {
        return candidate == route &&
               (access == HostAccess::Receive || access == HostAccess::Inspect);
    };
    auto service = ManagedConversation::open(std::move(config));
    if (!service)
        return 13;
    const HostWait wait{std::chrono::steady_clock::now() + std::chrono::seconds(5), {}};
    const InboundMessage message{{route, "sample"}, "hello", {}};
    const auto receipt = service.value()->receive(message, wait);
    const auto checked = service.value()->inspect(message.input, wait);
    const auto work = service.value()->progress(route, receipt.acceptance.value_or(Id128{}), wait);
    const auto closed = service.value()->close(wait);
    service.value().reset();
    std::filesystem::remove_all(root);
    if (!work || work.value().size() != 1 || work.value().front().work == receipt.acceptance ||
        work.value().front().reply_memory != ReplyMemoryState::None || called ||
        receipt.state != IntakeState::Accepted || !receipt.acceptance || !checked ||
        checked.value().acceptance != receipt.acceptance || !closed ||
        closed.value().state != CloseState::Closed || closed.value().pending_work != 1)
        return 14;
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

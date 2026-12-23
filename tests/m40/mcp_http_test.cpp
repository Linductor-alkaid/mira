#include "mcp_fixture.hpp"
#ifdef MIRA_HAS_ED25519_VERIFIER
#include "signed_listing.hpp"
#include <mira/adapters/net/openssl_module_verifier.hpp>
#endif
#include "support/test.hpp"
#include <mira/adapters/net/mcp_http_session.hpp>
#include <mira/adapters/net/socket_transport.hpp>

using namespace mira;
using namespace mira::testing;
using namespace mira::adapters::net;
using namespace std::chrono_literals;

int exercise(const std::string &base, kairo::Executor &executor, SocketHttpTransport &http) {
    auto context = make_control_context();
    McpHttpConfig config;
    config.endpoint = base + "/ok";
    config.limits.deadlines.total = 4s;
    MIRA_CHECK(!McpHttpSession::connect(http, config, context));
    config.limits.allow_private_endpoints = true;
    for (const auto *path : {"/version", "/cycle", "/annotation", "/redirect", "/wrongid",
                             "/badtoken", "/watch-media"}) {
        config.endpoint = base + path;
        auto failed = McpHttpSession::connect(http, config, context);
        MIRA_CHECK(!failed);
    }
    config.endpoint = base + "/watch-stall";
    context.deadline = std::chrono::steady_clock::now() + 300ms;
    MIRA_CHECK(!McpHttpSession::connect(http, config, context));
    context.deadline.reset();
    FixtureSigner signer;
    ModuleTrustConfig trust;
    trust.trusted_out_of_process_signers = {"fixture"};
    trust.verifier = &signer;
    auto options = FixtureServer{}.source(executor).admission;
    std::vector<std::unique_ptr<McpHttpSession>> connections;
    std::shared_ptr<BuiltinToolRegistry> previous;
    bool granted = true;
    int attempts = 0;
    for (std::string path : {"/ok",          "/drop",          "/drop",           "/expired",
                             "/mismatch",    "/changed",       "/stateless",      "/resume",
                             "/resume-eof",  "/resume-id",     "/resume-session", "/resume-loop",
                             "/resume-bad",  "/resume-change", "/resume-limit",   "/resume-cancel",
                             "/watch",       "/watch-405",     "/watch-invalid",  "/watch-drop",
                             "/watch-close", "/watch-timeout", "/watch-active"}) {
        config.endpoint = base + path;
        config.limits.max_response_bytes = path == "/resume-limit" ? 1080 : 8192;
        config.limits.deadlines.idle_read = path == "/watch-timeout" ? 500ms : 3s;
        auto opened = McpHttpSession::connect(http, config, context);
        if (!opened)
            std::cerr << path << " " << opened.error().safe_message << '\n';
        MIRA_CHECK(opened);
        auto &client = *connections.emplace_back(std::move(opened).value());
        auto source = client.source(executor, options);
        MIRA_CHECK(source.listing.tools.size() == 2);
#ifdef MIRA_HAS_ED25519_VERIFIER
        if (path == "/ok") {
            OpenSslModuleVerifier verifier(
                OpenSslModuleVerifier::PublicKeys{{"fixture", listing_public_key}});
            auto signed_trust = trust;
            signed_trust.verifier = &verifier;
            auto listing = source;
            listing.admission.signature_algorithm = "ed25519";
            listing.admission.signature = listing_signature;
            MIRA_CHECK(ToolCatalog::create(signed_trust, {}, {listing}));
            auto changed = listing;
            changed.listing.tools.front().description += "!";
            MIRA_CHECK(!ToolCatalog::create(signed_trust, {}, {changed}));
            listing.admission.signature[0] = 'd';
            MIRA_CHECK(!ToolCatalog::create(signed_trust, {}, {listing}));
        }
#endif
        signer.accept = false;
        MIRA_CHECK(!ToolCatalog::create(trust, {}, {source}));
        signer.accept = true;
        auto catalog = ToolCatalog::create(trust, {}, {source});
        if (!catalog)
            std::cerr << catalog.error().safe_message << '\n';
        MIRA_CHECK(catalog);
        granted = true;
        auto view = catalog.value()
                        ->view({},
                               [&](auto, const auto &tool, const auto *args) {
                                   return tool.name == "remote_read" && (!args || granted);
                               })
                        .value();
        if (previous)
            MIRA_CHECK(previous->exposed_tools().empty());
        auto exposed = view->exposed_tools();
        MIRA_CHECK(exposed.size() == 1 && !exposed.front().has_side_effects);
        ToolProposal proposal;
        proposal.provider_call_id = ProviderToolCallId{"remote-call"};
        proposal.tool_id = exposed.front().tool_id;
        proposal.wire_name = exposed.front().wire_name;
        proposal.tool_version = exposed.front().version;
        proposal.arguments = JsonValue{JsonValue::Object{}};
        proposal.arguments_digest = canonical_json_digest(proposal.arguments);
        auto call = [&] {
            proposal.operation_id = OperationId::generate();
            return view->execute(proposal, context);
        };
        granted = false;
        MIRA_CHECK(call().value().failed);
        granted = true;
        if (path == "/resume-cancel")
            context.deadline = std::chrono::steady_clock::now() + 300ms;
        auto result = call();
        context.deadline.reset();
        if (path == "/resume-cancel") {
            MIRA_CHECK(!result || result.value().failed);
            client.revoke();
        }
        if ((path.starts_with("/watch") && path != "/watch-active") || path == "/resume" ||
            path == "/resume-eof" || path == "/ok" || path == "/stateless" ||
            (path == "/drop" && ++attempts == 2)) {
            MIRA_CHECK(result && !result.value().failed && result.value().result.find("remote"));
            MIRA_CHECK(!view->execute(proposal, context));
            if (path == "/watch-close") {
                auto competing = config;
                competing.endpoint = base + "/watch-full";
                MIRA_CHECK(!McpHttpSession::connect(http, competing, context));
                MIRA_CHECK(!source.session.stop_requested());
            }
            if (path == "/watch" || path == "/watch-invalid" || path == "/watch-drop" ||
                path == "/watch-timeout") {
                std::promise<void> stopped;
                auto signal = stopped.get_future();
                std::stop_callback observed(source.session, [&] { stopped.set_value(); });
                if (path != "/watch-timeout") {
                    HttpRequest notify;
                    notify.url = base + "/signal" + path;
                    notify.method = "GET";
                    TransportTrace trace;
                    MIRA_CHECK(http.execute(notify, config.limits, context, {}, trace));
                }
                MIRA_CHECK(signal.wait_for(2s) == std::future_status::ready);
                signal.get();
            }
            if (path == "/ok") {
                auto sse = call();
                MIRA_CHECK(sse && !sse.value().failed && sse.value().result.find("content"));
                MIRA_CHECK(to_json_string(sse.value().result).find("PRIVATE") == std::string::npos);
                for (int i = 0; i < 2; ++i) {
                    auto error = call();
                    MIRA_CHECK(error && error.value().failed);
                    MIRA_CHECK(error.value().safe_error_summary.find("PRIVATE") ==
                               std::string::npos);
                    MIRA_CHECK(!source.session.stop_requested());
                }
                context.deadline = std::chrono::steady_clock::now() + 250ms;
                auto late = call();
                MIRA_CHECK(!late || late.value().failed);
                context.deadline.reset();
                context.cancellation_requested = [start = std::chrono::steady_clock::now()] {
                    return std::chrono::steady_clock::now() - start > 300ms;
                };
                auto cancelled = call();
                MIRA_CHECK(!cancelled || cancelled.value().failed);
                context.cancellation_requested = {};
                MIRA_CHECK(!source.session.stop_requested());
            }
            client.revoke();
        } else {
            MIRA_CHECK(!result || result.value().failed);
        }
        MIRA_CHECK(source.session.stop_requested());
        MIRA_CHECK(view->exposed_tools().empty() && call().value().failed);
        MIRA_CHECK(!ToolCatalog::create(trust, {}, {source}));
        MIRA_CHECK(client.close(context) && client.close(context));
        previous = view;
    }
    kairo::StopSource live;
    HttpRequest stream;
    stream.url = base + "/exception";
    stream.method = "GET";
    bool failed = false;
    auto subscription = http.subscribe(
        stream, config.limits, live.get_token(), {},
        [](std::string_view) { throw std::runtime_error("broken stream callback"); },
        [&](const Result<HttpResponseInfo> &result) { failed = !result; });
    MIRA_CHECK(subscription && !subscription.value().get() && failed);
    config.endpoint = base + "/watch-shutdown";
    auto watching = McpHttpSession::connect(http, config, context);
    MIRA_CHECK(watching);
    auto token = watching.value()->source(executor, options).session;
    http.shutdown();
    MIRA_CHECK(token.stop_requested());
    MIRA_CHECK(!watching.value()->close(context));
    MIRA_CHECK(!McpHttpSession::connect(http, config, context));
    return 0;
}
int main(int argc, char **argv) {
    MIRA_CHECK(argc == 2);
    kairo::Executor executor;
    MIRA_CHECK(executor.initialize(kairo::ExecutorConfig{}));
    SocketHttpTransport single(executor, nullptr);
    MIRA_CHECK(single.start());
    McpHttpConfig config;
    config.endpoint = std::string(argv[1]) + "/watch-rejected";
    config.limits.allow_private_endpoints = true;
    MIRA_CHECK(!McpHttpSession::connect(single, config, make_control_context()));
    single.shutdown();
    SocketHttpTransport http(executor, nullptr, nullptr, {"mcp-pair", 2});
    MIRA_CHECK(http.start());
    auto result = exercise(argv[1], executor, http);
    http.shutdown();
    (void)executor.shutdown(true);
    return result;
}

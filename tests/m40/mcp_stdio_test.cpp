#include "mcp_fixture.hpp"
#include "support/test.hpp"
#include <fcntl.h>
#include <kairo/executor.hpp>
#include <mira/adapters/net/mcp_stdio_session.hpp>
#include <poll.h>
#include <sys/wait.h>
#include <unistd.h>
using namespace mira;
using namespace mira::testing;
using namespace mira::adapters::net;
using namespace std::chrono_literals;

int main(int argc, char **argv) {
    MIRA_CHECK(argc == 3);
    kairo::Executor executor;
    MIRA_CHECK(executor.initialize(kairo::ExecutorConfig{}));
    const int inherited = fcntl(STDOUT_FILENO, F_DUPFD, 100);
    MIRA_CHECK(inherited >= 100);
    auto context = make_control_context();
    McpStdioConfig config{
        argv[1], {argv[2], "ok", "literal $HOME; *", std::to_string(inherited)}, 3s};
    for (std::string path : {"python3", "/nonexistent/mira/mcp"}) {
        auto bad = config;
        bad.executable = path;
        MIRA_CHECK(!McpStdioSession::connect(executor, bad, context));
    }
    auto bad = config;
    bad.arguments.emplace_back("bad\0arg", 7);
    MIRA_CHECK(!McpStdioSession::connect(executor, bad, context));
    bad = config;
    bad.timeout = 200ms;
    bad.arguments[1] = "stall";
    MIRA_CHECK(!McpStdioSession::connect(executor, bad, context));
    FixtureSigner signer;
    ModuleTrustConfig trust;
    trust.trusted_out_of_process_signers = {"fixture"};
    trust.verifier = &signer;
    auto options = FixtureServer{}.source(executor).admission;
    for (std::string mode : {"ok", "drop", "ok", "wrong", "changed", "oversize", "idle_drop",
                             "idle_changed", "timeout", "cancel", "revoke"}) {
        std::cerr << mode << '\n';
        config.arguments[1] = mode;
        auto opened = McpStdioSession::connect(executor, config, context);
        MIRA_CHECK(opened);
        auto &client = *opened.value();
        auto source = client.source(executor, options);
        MIRA_CHECK(source.listing.tools.size() == 2);
        auto catalog = ToolCatalog::create(trust, {}, {source});
        MIRA_CHECK(catalog);
        auto view = catalog.value()
                        ->view({}, [](auto, const auto &member,
                                      const auto *) { return member.name == "remote_read"; })
                        .value();
        auto tools = view->exposed_tools();
        MIRA_CHECK(tools.size() == 1);
        if (mode.starts_with("idle")) {
            for (int i = 0; i < 200 && !source.session.stop_requested(); ++i)
                poll(nullptr, 0, 10);
        } else {
            ToolProposal p;
            p.provider_call_id = ProviderToolCallId{"call"};
            p.operation_id = OperationId::generate();
            p.tool_id = tools.front().tool_id;
            p.wire_name = tools.front().wire_name;
            p.tool_version = tools.front().version;
            p.arguments = JsonValue{JsonValue::Object{}};
            p.arguments_digest = canonical_json_digest(p.arguments);
            auto operation = make_control_context();
            auto until = std::chrono::steady_clock::now() + 150ms;
            if (mode == "timeout")
                operation.deadline = until;
            if (mode == "cancel" || mode == "revoke")
                operation.cancellation_requested = [&] {
                    if (std::chrono::steady_clock::now() < until)
                        return false;
                    if (mode == "revoke")
                        client.revoke();
                    return mode == "cancel";
                };
            auto result = view->execute(p, operation);
            if (mode == "ok") {
                MIRA_CHECK(result && !result.value().failed);
                MIRA_CHECK(to_json_string(result.value().result) == R"({"remote":true})");
                MIRA_CHECK(!view->execute(p, operation));
                client.revoke();
            } else
                MIRA_CHECK(!result || result.value().failed);
        }
        MIRA_CHECK(source.session.stop_requested() && view->exposed_tools().empty());
        MIRA_CHECK(!ToolCatalog::create(trust, {}, {source}));
        MIRA_CHECK(client.close(context) && client.close(context));
        MIRA_CHECK(waitpid(-1, nullptr, WNOHANG) == -1 && errno == ECHILD);
    }
    // The transport also enforces its own capacity if a deployment grants more.
    config.arguments[1] = "revoke";
    auto opened = McpStdioSession::connect(executor, config, context);
    MIRA_CHECK(opened);
    auto source = opened.value()->source(executor, options);
    auto invoke = [&] {
        return source.transport.invoke("remote_read", JsonValue{JsonValue::Object{}}, {});
    };
    auto first = executor.submit_auto(invoke);
    auto second = executor.submit_auto(invoke);
    for (int i = 0; i < 150 && first.wait_for(5ms) != std::future_status::ready &&
                    second.wait_for(5ms) != std::future_status::ready;
         ++i) {
    }
    opened.value()->revoke();
    auto a = first.get();
    auto b = second.get();
    MIRA_CHECK(!a && !b);
    MIRA_CHECK((a.error().code == ErrorCode::ResourceExhausted) !=
               (b.error().code == ErrorCode::ResourceExhausted));
    MIRA_CHECK(opened.value()->close(context));
    // An executor stop must also wake an idle worker and retire the generation.
    config.arguments[1] = "ok";
    auto idle = McpStdioSession::connect(executor, config, context);
    MIRA_CHECK(idle);
    auto token = idle.value()->source(executor, options).session;
    close(inherited);
    (void)executor.shutdown(true);
    MIRA_CHECK(token.stop_requested() && idle.value()->close(context));
    MIRA_CHECK(waitpid(-1, nullptr, WNOHANG) == -1 && errno == ECHILD);
    MIRA_CHECK(!McpStdioSession::connect(executor, config, context));
    return 0;
}

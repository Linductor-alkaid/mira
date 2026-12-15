#include "host_tool_fixture.hpp"
#include "mcp_fixture.hpp"
#include "support/test.hpp"
#include <kairo/executor.hpp>

using namespace mira;
using namespace mira::testing;

int main() {
    FixtureServer server;
    FixtureSigner signer;
    kairo::Executor executor;
    MIRA_CHECK(executor.initialize(kairo::ExecutorConfig{}));
    auto trust = native_trust();
    auto local = native_module([](const auto &, const auto &) -> Result<JsonValue> {
        return JsonValue{JsonValue::Object{}};
    });
    auto source = server.source(executor);
    MIRA_CHECK(!ToolCatalog::create(trust, {local}, {source}));
    trust.trusted_out_of_process_signers = {"fixture"};
    trust.verifier = &signer;
    signer.accept = false;
    MIRA_CHECK(!ToolCatalog::create(trust, {local}, {source}));
    signer.accept = true;
    auto bad = source;
    bad.session = {};
    MIRA_CHECK(!ToolCatalog::create(trust, {}, {bad}));
    auto collision = source;
    collision.listing.tools[0].name = "read_status";
    MIRA_CHECK(!ToolCatalog::create(trust, {local}, {collision}));
    auto reserved = source;
    reserved.listing.tools.front().name = "discover_tools";
    MIRA_CHECK(!ToolCatalog::create(trust, {}, {reserved}));
    for (int i = 0; i < 64; ++i) {
        auto descriptor = source.listing.tools.front();
        descriptor.name = "remote_" + std::to_string(i);
        source.listing.tools.push_back(std::move(descriptor));
    }
    auto built = ToolCatalog::create(trust, {local}, {source});
    if (!built)
        std::cerr << built.error().safe_message << '\n';
    MIRA_CHECK(built);
    auto catalog = built.value();
    bool granted = true;
    auto grant = [&](auto id, const ModuleToolSpec &tool, const JsonValue *args) {
        return id == "fixture.desktop" ||
               (id == "fixture.mcp" && tool.name == "remote_read" && (!args || granted));
    };
    auto first = catalog->view({}, grant).value();
    auto second = catalog->view({}, grant).value();
    auto tools = first->exposed_tools();
    MIRA_CHECK(tools.size() == 2 && tools[1].wire_name == "remote_read");
    ToolProposal proposal;
    proposal.operation_id = OperationId::generate();
    proposal.provider_call_id = ProviderToolCallId{"call-one"};
    proposal.tool_id = tools[1].tool_id;
    proposal.wire_name = tools[1].wire_name;
    proposal.tool_version = tools[1].version;
    proposal.has_side_effects = tools[1].has_side_effects;
    proposal.arguments = JsonValue{JsonValue::Object{}};
    proposal.arguments_digest = canonical_json_digest(proposal.arguments);
    auto context = make_control_context();
    bool limited = false;
    server.during = [&] {
        auto other = proposal;
        other.operation_id = OperationId::generate();
        auto busy = second->execute(other, context);
        limited = !busy && busy.error().code == ErrorCode::ResourceExhausted;
    };
    auto result = first->execute(proposal, context);
    MIRA_CHECK(result && !result.value().failed && result.value().result.find("remote"));
    MIRA_CHECK(result.value().provider_call_id == proposal.provider_call_id && limited);
    MIRA_CHECK(!first->execute(proposal, context) && server.calls == 1);
    server.during = {};
    MIRA_CHECK(!second->execute(proposal, context).value().failed && server.calls == 2);
    auto call = [&] {
        proposal.operation_id = OperationId::generate();
        return first->execute(proposal, context);
    };
    granted = false;
    MIRA_CHECK(call().value().failed && server.calls == 2);
    granted = true;
    context.cancellation_requested = [] { return true; };
    MIRA_CHECK(!call() && server.calls == 2);
    context.cancellation_requested = {};
    server.during = [&] { server.connection.request_stop(); };
    auto revoked = call();
    MIRA_CHECK((!revoked || revoked.value().failed) && server.calls == 3);
    MIRA_CHECK(first->exposed_tools().size() == 1 && second->exposed_tools().size() == 1);
    MIRA_CHECK(call().value().failed && server.calls == 3);
    MIRA_CHECK(!ToolCatalog::create(trust, {}, {source}));
    MIRA_CHECK(catalog->view({}, grant).value()->exposed_tools().front().wire_name ==
               "read_status");
    (void)executor.shutdown(true);
    return 0;
}

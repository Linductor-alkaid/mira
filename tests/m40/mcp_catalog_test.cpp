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
    for (const auto *name : {"exec",
                             "read",
                             "write",
                             "edit",
                             "grep",
                             "computer.use",
                             "spawn_agent",
                             "get_agent",
                             "cancel_agent",
                             "discover_tools",
                             "load_tools",
                             "wait",
                             "memory_start",
                             "memory_result",
                             "memory_cancel",
                             "memory_propose_preference",
                             "decide_follow_up",
                             "deliver_follow_up",
                             "retain_preference",
                             "retain_social_preference",
                             "recall_social_preference",
                             "retain_social_relationship",
                             "recall_social_relationship",
                             "recall_social_neighbors",
                             "recall_shared_mentors",
                             "run_workflow",
                             "patch_workflow",
                             "pause_workflow",
                             "resume_workflow",
                             "cancel_workflow",
                             "request_user_input",
                             "decide.follow-up",
                             "memory-start",
                             "web.search"}) {
        auto reserved = source;
        reserved.listing.tools.push_back(reserved.listing.tools.front());
        reserved.listing.tools.back().name = name;
        auto remote = ToolCatalog::create(trust, {local}, {reserved});
        MIRA_CHECK(!remote && remote.error().code == ErrorCode::AlreadyExists);
        auto native =
            ToolCatalog::create(trust, {native_module(local.handlers.begin()->second, name)});
        MIRA_CHECK(!native && native.error().code == ErrorCode::AlreadyExists);
    }
    for (int i = 0; i < 64; ++i) {
        auto descriptor = source.listing.tools.front();
        descriptor.name = "remote_" + std::to_string(i);
        source.listing.tools.push_back(std::move(descriptor));
    }
    // Collision on the last member, even when the first page is unambiguous.
    for (const auto *alias : {"read.status", "read-status", "remote.read", "grep"}) {
        auto hidden = source;
        hidden.listing.tools.back().name = alias;
        auto denied = ToolCatalog::create(trust, {local}, {hidden});
        MIRA_CHECK(!denied && denied.error().code == ErrorCode::AlreadyExists);
    }
    auto left = ToolCatalog::create(trust, {local});
    auto right = source;
    right.listing.tools.back().name = "read-status";
    auto remote = ToolCatalog::create(trust, {}, {right});
    MIRA_CHECK(left && remote);
    auto merged = left.value()->combine(*remote.value());
    MIRA_CHECK(!merged && merged.error().code == ErrorCode::AlreadyExists);
    MIRA_CHECK(server.calls == 0);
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
    auto deployment = ToolCatalog::create(trust, {}, {source}).value();
    auto desktop = ToolCatalog::create(trust, {local}).value();
    auto duplicate_id =
        ToolCatalog::create(trust, {native_module(local.handlers.begin()->second, "other_read")})
            .value();
    auto duplicate_name =
        ToolCatalog::create(trust, {native_module(local.handlers.begin()->second, "remote_read")})
            .value();
    MIRA_CHECK(!desktop->combine(*duplicate_id));
    MIRA_CHECK(!deployment->combine(*duplicate_name));
    auto conflicting = local;
    conflicting.manifest.conflicts_with = {"fixture.mcp"};
    auto blocked = ToolCatalog::create(trust, {conflicting}).value();
    auto blocked_view = deployment->combine(*blocked).value()->view({}, grant);
    MIRA_CHECK(blocked_view && blocked_view.value()->exposed_tools().empty());
    auto combined = deployment->combine(*desktop).value();
    auto opposite = desktop->combine(*deployment).value();
    auto combined_view = combined->view({}, grant).value();
    auto opposite_view = opposite->view({}, grant).value();
    MIRA_CHECK(
        combined->view({}, [](const auto &...) { return false; }).value()->exposed_tools().empty());
    auto tools = first->exposed_tools();
    MIRA_CHECK(tools.size() == 2 && tools[1].wire_name == "remote_read");
    MIRA_CHECK(combined_view->exposed_tools()[1].tool_id == tools[1].tool_id);
    MIRA_CHECK(opposite_view->exposed_tools()[1].tool_id == tools[1].tool_id);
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
    limited = false;
    server.during = [&] {
        auto other = proposal;
        other.operation_id = OperationId::generate();
        auto busy = opposite_view->execute(other, context);
        limited = !busy && busy.error().code == ErrorCode::ResourceExhausted;
    };
    proposal.operation_id = OperationId::generate();
    MIRA_CHECK(!combined_view->execute(proposal, context).value().failed && limited &&
               server.calls == 3);
    server.during = [&] { server.connection.request_stop(); };
    auto revoked = call();
    MIRA_CHECK((!revoked || revoked.value().failed) && server.calls == 4);
    MIRA_CHECK(combined_view->exposed_tools().size() == 1 &&
               opposite_view->exposed_tools().size() == 1);
    MIRA_CHECK(first->exposed_tools().size() == 1 && second->exposed_tools().size() == 1);
    MIRA_CHECK(call().value().failed && server.calls == 4);
    MIRA_CHECK(!ToolCatalog::create(trust, {}, {source}));
    MIRA_CHECK(catalog->view({}, grant).value()->exposed_tools().front().wire_name ==
               "read_status");
    (void)executor.shutdown(true);
    return 0;
}

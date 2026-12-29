#include <mira/tool_catalog.hpp>

#include "tool_module_error.hpp"

#include <mira/basic_tools.hpp>
#include <mira/model_schema.hpp>
#include <mira/tool_module_exposure.hpp>

#include <algorithm>
#include <atomic>
#include <limits>
#include <mutex>
#include <utility>

namespace mira {
using tool_module_support::make_module_error;

bool ExternalToolNames::insert(std::string_view name) {
    // A control remains reserved when absent, inaccessible or on a different discovery page.
    static constexpr std::string_view controls[] = {"send_message",
                                                    "publish_external",
                                                    "context_recall",
                                                    "context_remove",
                                                    "context_retain",
                                                    "list_models",
                                                    "select_model",
                                                    "create_task",
                                                    "commitment_create",
                                                    "commitment_list",
                                                    "commitment_adjust",
                                                    "commitment_cancel",
                                                    "commitment_fulfill",
                                                    "discover_tools",
                                                    "load_tools",
                                                    "wait",
                                                    "spawn_agent",
                                                    "get_agent",
                                                    "cancel_agent",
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
                                                    "cancel_workflow"};
    auto key = tool_name_key(name);
    return !is_basic_tool(key) && std::ranges::find(controls, key) == std::end(controls) &&
           !is_known_hosted_tool_name(key) && keys_.insert(std::move(key)).second;
}

namespace {
// The projection's hard limits still apply. Never omit an entire module just
// because it would not fit in one model request.
ToolExposureRequest catalog_request() { return {{}, std::numeric_limits<std::size_t>::max()}; }
// One dispatcher per admitted connection, including across concurrent views.
// Its first eligible view pins this module's complete, negotiated exposure.
struct Remote {
    kairo::Executor &executor;
    IMcpToolTransport &transport;
    kairo::StopToken session;
    std::mutex mutex;
    std::unique_ptr<McpToolDispatcher> dispatcher;

    explicit Remote(const McpToolSource &source)
        : executor(source.executor), transport(source.transport), session(source.session) {}
    bool live() const { return session.stop_possible() && !session.stop_requested(); }
    Result<void> prepare(const ModuleSnapshot &module, std::uint64_t generation,
                         const EnvironmentCapabilities &environment, ModuleResourceLimits limits) {
        const std::lock_guard lock(mutex);
        if (dispatcher)
            return {};
        const std::span<const ModuleSnapshot> one{&module, 1};
        auto verdict = negotiate_modules(one, environment, CapabilityCatalog::core());
        auto exposure = project_tool_exposure(generation, one, verdict, catalog_request());
        if (!exposure)
            return exposure.error();
        McpDispatchLimits budget;
        budget.max_concurrent_invocations = limits.max_total_concurrent_invocations;
        budget.max_result_bytes = std::min<std::uint64_t>(
            limits.max_total_result_bytes, kDefaultToolBridgeLimits.max_result_bytes);
        auto made = McpToolDispatcher::make(std::move(exposure).value(), budget);
        if (!made)
            return made.error();
        dispatcher = std::move(made).value();
        return {};
    }
};

ToolExecutionRecord failed(const ToolProposal &proposal, std::string message) {
    ToolExecutionRecord record;
    record.provider_call_id = proposal.provider_call_id;
    record.tool_id = proposal.tool_id;
    record.failed = true;
    record.safe_error_summary = std::move(message);
    return record;
}
} // namespace

struct ToolCatalog::Binding final {
    std::string module;
    ModuleToolSpec member;
    BuiltinToolHandler handler;
    ModuleResourceLimits limits;
    std::shared_ptr<std::atomic_uint32_t> active;

    std::shared_ptr<Remote> remote;

    bool allowed(const ToolGrant &grant, const JsonValue *args) const noexcept {
        try {
            return (!remote || remote->live()) && grant(module, member, args);
        } catch (...) {
            return false;
        }
    }

    Result<ToolExecutionRecord> dispatch(const ToolGrant &grant, const ToolProposal &proposal,
                                         const OperationContext &context) const {
        if (!allowed(grant, nullptr) || !allowed(grant, &proposal.arguments))
            return failed(proposal, "tool permission denied");
        if (context.cancelled_or_expired(Timestamp::now()))
            return make_module_error(ErrorCode::Cancelled, "tool invocation cancelled");
        auto record = remote->dispatcher->execute_impl(proposal, context, remote->executor,
                                                       remote->transport, &remote->session);
        if (!record)
            return record.error();
        if (context.cancelled_or_expired(Timestamp::now()))
            return make_module_error(ErrorCode::Cancelled, "tool result cancelled");
        if (!allowed(grant, nullptr) || !allowed(grant, &proposal.arguments))
            return failed(proposal, "tool result permission denied");
        if (!record.value().failed &&
            !validate_instance_against_schema(record.value().result, member.result_schema).empty())
            return failed(proposal, "tool result violates schema");
        return record;
    }

    Result<JsonValue> invoke(const ToolGrant &grant, const JsonValue &args,
                             const OperationContext &context) const {
        if (!allowed(grant, nullptr) || !allowed(grant, &args))
            return make_module_error(ErrorCode::PermissionDenied, "tool permission denied");
        if (context.cancelled_or_expired(Timestamp::now()))
            return make_module_error(ErrorCode::Cancelled, "tool invocation cancelled");
        struct Release {
            std::atomic_uint32_t &count;
            ~Release() { --count; }
        };
        const auto prior = active->fetch_add(1);
        Release release{*active};
        if (prior >= limits.max_total_concurrent_invocations)
            return make_module_error(ErrorCode::ResourceExhausted, "module concurrency exhausted");
        auto result = handler(args, context);
        if (context.cancelled_or_expired(Timestamp::now()))
            return make_module_error(ErrorCode::Cancelled, "tool result cancelled");
        if (!allowed(grant, nullptr) || !allowed(grant, &args))
            return make_module_error(ErrorCode::PermissionDenied, "tool result permission denied");
        if (!result)
            return result.error();
        if (to_json_string(result.value()).size() > limits.max_total_result_bytes)
            return make_module_error(ErrorCode::ResourceExhausted, "module result too large");
        if (!validate_instance_against_schema(result.value(), member.result_schema).empty())
            return make_module_error(ErrorCode::InvalidArgument, "tool result violates schema");
        return result;
    }
};

Result<std::shared_ptr<const ToolCatalog>> ToolCatalog::create(ModuleTrustConfig trust,
                                                               std::vector<HostToolModule> modules,
                                                               std::vector<McpToolSource> servers) {
    if (auto valid = trust.validate(); !valid)
        return valid.error();
    const auto &capabilities = CapabilityCatalog::core();
    ModuleRegistry registry(capabilities, std::move(trust));
    auto catalog = std::shared_ptr<ToolCatalog>(new ToolCatalog());
    ExternalToolNames names;
    for (auto &source : modules) {
        if (source.manifest.origin != ToolModuleOrigin::HostProvided)
            return make_module_error(ErrorCode::InvalidArgument,
                                     "native module must be host provided");
        auto parsed = validate_tool_module_manifest(source.manifest, capabilities);
        if (!parsed)
            return parsed.error();
        const auto &id = source.manifest.module_id;
        if (auto admitted = registry.register_module(std::move(parsed).value()); !admitted)
            return admitted.error();
        if (auto staged = registry.stage_module(id); !staged)
            return staged.error();
        if (auto activated = registry.activate_module(id); !activated)
            return activated.error();
        if (source.handlers.size() != source.manifest.tools.size())
            return make_module_error(ErrorCode::InvalidArgument, "module handler set mismatch");
        auto active = std::make_shared<std::atomic_uint32_t>(0);
        for (auto &member : source.manifest.tools) {
            auto handler = source.handlers.find(member.name);
            if (!names.insert(member.name))
                return make_module_error(ErrorCode::AlreadyExists, "module tool name collision");
            if (handler == source.handlers.end() || !handler->second)
                return make_module_error(ErrorCode::InvalidArgument, "invalid module tool binding");
            catalog->bindings_.emplace(handler->first,
                                       std::make_shared<Binding>(Binding{id,
                                                                         std::move(member),
                                                                         std::move(handler->second),
                                                                         source.manifest.resources,
                                                                         active,
                                                                         {}}));
        }
    }
    for (const auto &source : servers) {
        auto remote = std::make_shared<Remote>(source);
        if (!remote->live())
            return make_module_error(ErrorCode::InvalidArgument, "MCP needs a live session");
        McpModuleAdmission admission(capabilities, registry);
        if (auto admitted = admission.admit_server(source.listing, source.admission); !admitted)
            return admitted.error();
        const auto &id = admission.module_id();
        if (auto staged = registry.stage_module(id); !staged)
            return staged.error();
        if (auto activated = registry.activate_module(id); !activated)
            return activated.error();
        const auto &manifest = registry.find(id)->manifest;
        for (const auto &member : manifest.tools) {
            if (!names.insert(member.name))
                return make_module_error(ErrorCode::AlreadyExists, "MCP tool name collision");
            catalog->bindings_.emplace(
                member.name,
                std::make_shared<Binding>(Binding{id, member, {}, manifest.resources, {}, remote}));
        }
    }
    if (auto sealed = registry.seal(); !sealed)
        return sealed.error();
    catalog->modules_ = registry.active_snapshot().modules;
    return std::shared_ptr<const ToolCatalog>(std::move(catalog));
}

Result<std::shared_ptr<const ToolCatalog>> ToolCatalog::combine(const ToolCatalog &other) const {
    auto result = std::shared_ptr<ToolCatalog>(new ToolCatalog());
    result->modules_ = modules_;
    result->modules_.insert(result->modules_.end(), other.modules_.begin(), other.modules_.end());
    std::ranges::sort(result->modules_, {}, &ModuleSnapshot::module_id);
    if (std::ranges::adjacent_find(result->modules_, {}, &ModuleSnapshot::module_id) !=
        result->modules_.end())
        return make_module_error(ErrorCode::AlreadyExists, "duplicate catalog module");
    ExternalToolNames names;
    for (const auto *catalog : {this, &other}) {
        for (const auto &[name, binding] : catalog->bindings_) {
            if (!names.insert(name))
                return make_module_error(ErrorCode::AlreadyExists, "catalog tool name collision");
            result->bindings_.emplace(name, binding);
        }
    }
    return std::shared_ptr<const ToolCatalog>(std::move(result));
}

bool ToolCatalog::contains(std::string_view wire_name) const {
    return bindings_.contains(wire_name);
}

Result<std::shared_ptr<BuiltinToolRegistry>>
ToolCatalog::view(const EnvironmentCapabilities &environment, ToolGrant grant) const {
    if (!grant)
        return make_module_error(ErrorCode::InvalidArgument, "missing task tool grant");
    // Sealed catalogs activate each admitted module exactly once, with no
    // transitions before projection. Combining them retains that generation.
    const auto generation = modules_.size();
    auto negotiated = negotiate_modules(modules_, environment, CapabilityCatalog::core());
    auto exposure = project_tool_exposure(generation, modules_, negotiated, catalog_request());
    if (!exposure)
        return exposure.error();
    auto registry = std::make_shared<BuiltinToolRegistry>();
    auto scope = std::make_shared<const ToolGrant>(std::move(grant));
    for (const auto &module : modules_) {
        const auto &binding = bindings_.at(module.tools.front().name);
        if (!binding->remote ||
            std::ranges::find(exposure.value().modules, module.module_id,
                              &ExposureModuleBinding::module_id) == exposure.value().modules.end())
            continue;
        if (auto ready = binding->remote->prepare(module, generation, environment, binding->limits);
            !ready)
            return ready.error();
    }
    for (auto &spec : exposure.value().tools) {
        const auto &binding = bindings_.at(spec.wire_name);
        BuiltinToolRegistry::Handler handler;
        if (binding->remote)
            handler = [binding, scope](const ToolProposal &proposal,
                                       const OperationContext &context) {
                return binding->dispatch(*scope, proposal, context);
            };
        else
            handler = [binding, scope](const JsonValue &args, const OperationContext &context) {
                return binding->invoke(*scope, args, context);
            };
        auto added = registry->insert(std::move(spec), std::move(handler), [binding, scope] {
            return binding->allowed(*scope, nullptr);
        });
        if (!added)
            return added.error();
    }
    return registry;
}
} // namespace mira

#include <mira/tool_catalog.hpp>

#include "tool_module_error.hpp"

#include <mira/model_schema.hpp>
#include <mira/tool_module_exposure.hpp>

#include <atomic>
#include <utility>

namespace mira {
using tool_module_support::make_module_error;

struct ToolCatalog::Binding final {
    std::string module;
    ModuleToolSpec member;
    BuiltinToolHandler handler;
    ModuleResourceLimits limits;
    std::shared_ptr<std::atomic_uint32_t> active;

    bool allowed(const ToolGrant &grant, const JsonValue *args) const noexcept {
        try {
            return grant(module, member, args);
        } catch (...) {
            return false;
        }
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

Result<std::shared_ptr<const ToolCatalog>>
ToolCatalog::create(ModuleTrustConfig trust, std::vector<HostToolModule> modules) {
    if (auto valid = trust.validate(); !valid)
        return valid.error();
    const auto &capabilities = CapabilityCatalog::core();
    ModuleRegistry registry(capabilities, std::move(trust));
    auto catalog = std::shared_ptr<ToolCatalog>(new ToolCatalog());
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
            if (handler == source.handlers.end() || !handler->second ||
                is_known_hosted_tool_name(member.name))
                return make_module_error(ErrorCode::InvalidArgument, "invalid module tool binding");
            catalog->bindings_.emplace(
                handler->first,
                std::make_shared<Binding>(Binding{id, std::move(member), std::move(handler->second),
                                                  source.manifest.resources, active}));
        }
    }
    if (auto sealed = registry.seal(); !sealed)
        return sealed.error();
    catalog->snapshot_ = registry.active_snapshot();
    return std::shared_ptr<const ToolCatalog>(std::move(catalog));
}

bool ToolCatalog::contains(std::string_view wire_name) const {
    return bindings_.contains(wire_name);
}

Result<std::shared_ptr<BuiltinToolRegistry>>
ToolCatalog::view(const EnvironmentCapabilities &environment, ToolGrant grant) const {
    if (!grant)
        return make_module_error(ErrorCode::InvalidArgument, "missing task tool grant");
    auto negotiated = negotiate_modules(snapshot_.modules, environment, CapabilityCatalog::core());
    auto exposure = project_tool_exposure(snapshot_.generation, snapshot_.modules, negotiated);
    if (!exposure)
        return exposure.error();
    auto registry = std::make_shared<BuiltinToolRegistry>();
    auto scope = std::make_shared<const ToolGrant>(std::move(grant));
    for (auto &spec : exposure.value().tools) {
        const auto &binding = bindings_.at(spec.wire_name);
        auto added = registry->insert(
            std::move(spec),
            [binding, scope](const JsonValue &args, const OperationContext &context) {
                return binding->invoke(*scope, args, context);
            },
            [binding, scope] { return binding->allowed(*scope, nullptr); });
        if (!added)
            return added.error();
    }
    return registry;
}
} // namespace mira

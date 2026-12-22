#pragma once

#include <mira/tool_executor.hpp>
#include <mira/tool_module_mcp.hpp>

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace mira {

// Deployment input. Each manifest member must have exactly one named implementation.
// Implementations and any shared captured state must be safe across task views.
struct HostToolModule final {
    ToolModuleManifest manifest;
    std::map<std::string, BuiltinToolHandler> handlers;
};

// The owner supplies an already connected, single-generation transport and
// keeps it alive until executor shutdown. Request stop on disconnect or any
// listing change. A replacement connection needs fresh admission.
struct McpToolSource final {
    McpServerListing listing;
    McpAdmissionOptions admission;
    kairo::Executor &executor;
    IMcpToolTransport &transport;
    kairo::StopToken session;
};

// Bind the authenticated scope when creating a view. A null argument pointer asks
// about disclosure, a non-null pointer about this specific validated invocation.
// Probes must be bounded and thread-safe. Exceptions deny access.
using ToolGrant = std::function<bool(std::string_view module, const ModuleToolSpec &tool,
                                     const JsonValue *arguments)>;

// Temporary check over the complete listing, before paging or filtering.
// A reserved name or a repeated model alias rejects the whole configuration.
class ExternalToolNames final {
  public:
    [[nodiscard]] bool insert(std::string_view name);

  private:
    std::set<std::string> keys_;
};

// A deployment snapshot, shared across tasks. Each view has its own operation
// ledger. The caller can add task-local builtins before attaching it to a loop.
class ToolCatalog final {
  public:
    [[nodiscard]] static Result<std::shared_ptr<const ToolCatalog>>
    create(ModuleTrustConfig trust, std::vector<HostToolModule> modules,
           std::vector<McpToolSource> servers = {});

    // Combine two admitted catalogs in the same deployment. Bindings retain their
    // original quotas and revocation state. Grants belong only to each new view.
    [[nodiscard]] Result<std::shared_ptr<const ToolCatalog>>
    combine(const ToolCatalog &other) const;

    [[nodiscard]] Result<std::shared_ptr<BuiltinToolRegistry>>
    view(const EnvironmentCapabilities &environment, ToolGrant grant) const;

    [[nodiscard]] bool contains(std::string_view wire_name) const;

  private:
    ToolCatalog() = default;
    struct Binding;
    std::vector<ModuleSnapshot> modules_;
    std::map<std::string, std::shared_ptr<const Binding>, std::less<>> bindings_;
};

} // namespace mira

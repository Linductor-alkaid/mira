#pragma once

#include <mira/tool_catalog.hpp>

namespace mira::adapters::net {
// Decode one tools/list entry for live discovery or offline manifest review.
// Admission and signature verification are separate steps.
[[nodiscard]] Result<McpToolDescriptor> parse_mcp_tool_descriptor(const JsonValue &entry);

// One deployment generation. The owner revokes, drains all views and then
// closes the session before stopping the executor and its transport.
class McpClientSession : private IMcpToolTransport {
  public:
    ~McpClientSession() override = default;
    [[nodiscard]] McpToolSource source(kairo::Executor &executor, McpAdmissionOptions admission) &;
    void revoke() noexcept { stop_.request_stop(); }
    [[nodiscard]] virtual Result<void> close(const OperationContext &context) = 0;

  protected:
    Result<void> discover(const OperationContext &context);
    kairo::StopSource stop_;

  private:
    // Duplex transports already receive notifications on the main channel.
    virtual Result<void> watch_tools(const OperationContext &) { return {}; }
    virtual Result<JsonValue> exchange(std::string body, std::string id, bool initializing,
                                       const OperationContext &context) = 0;
    Result<JsonValue> invoke(const std::string &name, const JsonValue &arguments,
                             const McpInvocationProbe &probe) final;
    Result<JsonValue> post(std::string_view method, JsonValue params,
                           const OperationContext &context);
    McpServerListing listing_;
    std::atomic_uint64_t next_id_{1};
};
} // namespace mira::adapters::net

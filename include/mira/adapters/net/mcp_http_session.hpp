#pragma once

#include <mira/model_transport.hpp>
#include <mira/tool_catalog.hpp>

namespace mira::adapters::net {
class SocketHttpTransport;

// Decode one tools/list entry for live discovery or offline manifest review.
// Admission and signature verification are separate steps.
[[nodiscard]] Result<McpToolDescriptor> parse_mcp_tool_descriptor(const JsonValue &entry);

struct McpHttpConfig final {
    std::string endpoint;
    std::optional<SecretRef> authorization;
    TransportLimits limits;
};

// One generation, one deployment catalog. The external owner keeps the session
// and its started transport alive until all views and dispatchers have drained.
// Connect and close are bounded, synchronous control operations. The socket
// transport owns the kairo I/O workers. No network I/O from the destructor.
class McpHttpSession final : private IMcpToolTransport {
  public:
    [[nodiscard]] static Result<std::unique_ptr<McpHttpSession>>
    connect(SocketHttpTransport &http, McpHttpConfig config, const OperationContext &context);
    [[nodiscard]] McpToolSource source(kairo::Executor &executor, McpAdmissionOptions admission) &;
    void revoke() noexcept { stop_.request_stop(); }
    ~McpHttpSession() override { revoke(); }
    // After revocation and drain, send at most one DELETE for stateful sessions.
    [[nodiscard]] Result<void> close(const OperationContext &context);

  private:
    McpHttpSession(SocketHttpTransport &http, McpHttpConfig config);
    Result<void> discover(const OperationContext &context);
    Result<JsonValue> invoke(const std::string &name, const JsonValue &arguments,
                             const McpInvocationProbe &probe) override;
    HttpRequest request(bool initializing) const;
    Result<JsonValue> post(std::string_view method, JsonValue params,
                           const OperationContext &context);

    SocketHttpTransport &http_;
    McpHttpConfig config_;
    McpServerListing listing_;
    std::string session_id_;
    std::atomic_uint64_t next_id_{1};
    std::stop_source stop_;
    bool closed_ = false;
};
} // namespace mira::adapters::net

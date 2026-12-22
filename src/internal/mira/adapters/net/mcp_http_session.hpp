#pragma once

#include <future>
#include <mira/adapters/net/mcp_client_session.hpp>
#include <mira/model_transport.hpp>

namespace mira::adapters::net {
class SocketHttpTransport;

struct McpHttpConfig final {
    std::string endpoint;
    std::optional<SecretRef> authorization;
    TransportLimits limits;
};

// One generation, one deployment catalog. The external owner keeps the session
// and its started transport alive until all views and dispatchers have drained.
// Connect and close are bounded, synchronous control operations. The socket
// transport owns the kairo I/O workers. No network I/O from the destructor.
class McpHttpSession final : public McpClientSession {
  public:
    [[nodiscard]] static Result<std::unique_ptr<McpHttpSession>>
    connect(SocketHttpTransport &http, McpHttpConfig config, const OperationContext &context);
    ~McpHttpSession() override { revoke(); }
    // After revocation and drain, send at most one DELETE for stateful sessions.
    [[nodiscard]] Result<void> close(const OperationContext &context) override;

  private:
    McpHttpSession(SocketHttpTransport &http, McpHttpConfig config);
    HttpRequest request(bool initializing) const;
    HttpRequest events() const;
    Result<void> watch_tools(const OperationContext &context) override;
    std::future<Result<HttpResponseInfo>> listener_;
    Result<JsonValue> exchange(std::string body, std::string id, bool initializing,
                               const OperationContext &context) override;

    SocketHttpTransport &http_;
    McpHttpConfig config_;
    std::string session_id_;
    bool closed_ = false;
};
} // namespace mira::adapters::net

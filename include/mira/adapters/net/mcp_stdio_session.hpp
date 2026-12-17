#pragma once
#include <mira/adapters/net/mcp_client_session.hpp>

#ifdef MIRA_HAS_MCP_STDIO
namespace mira::adapters::net {
// Deployment authority only. No shell, PATH lookup or inherited environment.
struct McpStdioConfig final {
    std::string executable;
    std::vector<std::string> arguments;
    std::chrono::milliseconds timeout{30000};
};

// One trusted local process per generation. At most one request in flight.
// Close from the external owner before shutting down the executor.
class McpStdioSession final : public McpClientSession {
  public:
    [[nodiscard]] static Result<std::unique_ptr<McpStdioSession>>
    connect(kairo::Executor &executor, McpStdioConfig config, const OperationContext &context);
    ~McpStdioSession() override;
    [[nodiscard]] Result<void> close(const OperationContext &context) override;

  private:
    McpStdioSession();
    Result<JsonValue> exchange(std::string body, std::string id, bool initializing,
                               const OperationContext &context) override;
    struct State;
    std::shared_ptr<State> state_;
};
} // namespace mira::adapters::net
#endif

#include "mcp_protocol.hpp"
#include <mira/adapters/net/mcp_http_session.hpp>
#include <mira/adapters/net/socket_transport.hpp>
#include <mira/model_sse.hpp>

#include <algorithm>

namespace mira::adapters::net {
namespace {
using namespace mcp;
bool allowed(const McpHttpConfig &config) {
    const std::string_view url = config.endpoint;
    if (std::any_of(url.begin(), url.end(),
                    [](unsigned char c) { return c <= 0x20 || c == 0x7f || c == '#'; }))
        return false;
    if (url.starts_with("https://"))
        return true;
    // Plaintext is limited to explicit local deployments, without a proxy or bearer token.
    if (!config.limits.allow_private_endpoints || config.limits.proxy || config.authorization ||
        !url.starts_with("http://"))
        return false;
    const auto authority = url.substr(7, url.find('/', 7) - 7);
    const auto port = authority.find(':');
    return authority.substr(0, port) == "127.0.0.1" &&
           (port == std::string_view::npos ||
            (port + 1 < authority.size() &&
             authority.find_first_not_of("0123456789", port + 1) == std::string_view::npos));
}

// Accept a single matching response. Never surface remote instructions, error
// messages or metadata through diagnostics. Unknown requests fail closed.
Result<JsonValue> decode(std::string_view body, std::string_view media, std::string_view id) {
    std::optional<JsonValue> reply;
    auto accept = [&](std::string_view data) { return mcp::accept(data, id, reply); };
    if (media == "application/json") {
        if (!accept(body))
            return invalid();
    } else if (media == "text/event-stream") {
        SseFramingParser parser;
        auto messages = parser.feed(body);
        if (!messages)
            return invalid();
        for (const auto &message : messages.value())
            if (!message.data.empty() && !accept(message.data))
                return invalid();
        auto tail = parser.finish();
        if (!tail || !tail.value().empty())
            return invalid();
    } else
        return invalid();
    return finish(std::move(reply));
}
} // namespace
McpHttpSession::McpHttpSession(SocketHttpTransport &http, McpHttpConfig config)
    : http_(http), config_(std::move(config)) {
    config_.limits.max_redirects = 0;
}

Result<std::unique_ptr<McpHttpSession>> McpHttpSession::connect(SocketHttpTransport &http,
                                                                McpHttpConfig config,
                                                                const OperationContext &context) {
    if (!allowed(config))
        return failure(ErrorCode::PermissionDenied, "MCP endpoint denied");
    auto session = std::unique_ptr<McpHttpSession>(new McpHttpSession(http, std::move(config)));
    auto bounded = context;
    auto end = std::chrono::steady_clock::now() + session->config_.limits.deadlines.total;
    bounded.deadline = std::min(end, context.deadline.value_or(end));
    auto ready = session->discover(bounded);
    if (!ready) {
        auto cleanup = session->close(bounded);
        if (!cleanup && !bounded.cancelled_or_expired(Timestamp::now()))
            return failure(ErrorCode::Unavailable, "MCP initialization and cleanup failed");
        return ready.error();
    }
    return session;
}

HttpRequest McpHttpSession::request(bool initializing) const {
    HttpRequest req;
    req.url = config_.endpoint;
    req.authorization = config_.authorization;
    if (!initializing) {
        req.headers.emplace_back("MCP-Protocol-Version", protocol);
        if (!session_id_.empty())
            req.headers.emplace_back("Mcp-Session-Id", session_id_);
    }
    return req;
}

Result<JsonValue> McpHttpSession::exchange(std::string payload, std::string id, bool initializing,
                                           const OperationContext &context) {
    const bool notification = id.empty();
    auto req = request(initializing);
    req.headers.emplace_back("Content-Type", "application/json");
    req.body = std::move(payload);
    auto body = std::make_shared<std::string>();
    TransportTrace trace;
    if (context.cancelled())
        return failure(ErrorCode::Cancelled, "MCP request cancelled");
    if (context.expired(Timestamp::now()))
        return failure(ErrorCode::DeadlineExceeded, "MCP deadline expired");
    auto info = http_.execute(
        req, config_.limits, context, [body](std::string_view bytes) { body->append(bytes); },
        trace);
    if (context.cancelled())
        return failure(ErrorCode::Cancelled, "MCP request cancelled");
    if (context.expired(Timestamp::now()))
        return failure(ErrorCode::DeadlineExceeded, "MCP deadline expired");
    if (!info) {
        // Queue backpressure does not invalidate the listing. A truncated
        // response or a stopped transport can no longer attest its generation.
        if (!http_.running() || trace.write_started ||
            info.error().code != ErrorCode::ResourceExhausted)
            revoke();
        return failure(info.error().code, "MCP HTTP exchange failed");
    }
    std::string media;
    bool has_session = false;
    for (const auto &[key, value] : info.value().headers) {
        if (key == "mcp-session-id") {
            if (has_session || value.empty() ||
                !std::all_of(value.begin(), value.end(),
                             [](unsigned char c) { return c >= 0x21 && c <= 0x7e; }))
                return invalid();
            has_session = true;
            if (initializing && info.value().status == 200)
                session_id_ = value;
            else if (session_id_ != value)
                return invalid();
        } else if (key == "content-type") {
            if (!media.empty() || value.empty())
                return invalid();
            media = value.substr(0, value.find(';'));
            for (auto &c : media)
                if (c >= 'A' && c <= 'Z')
                    c = static_cast<char>(c + ('a' - 'A'));
        }
    }
    if (notification && info.value().status == 202 && body->empty())
        return JsonValue{JsonValue::Object{}};
    if (notification || info.value().status != 200)
        return failure(ErrorCode::Unavailable, "MCP HTTP status rejected");
    return decode(*body, media, id);
}

Result<void> McpHttpSession::close(const OperationContext &context) {
    revoke();
    if (closed_ || session_id_.empty())
        return {};
    if (context.cancelled())
        return failure(ErrorCode::Cancelled, "MCP close cancelled");
    if (context.expired(Timestamp::now()))
        return failure(ErrorCode::DeadlineExceeded, "MCP close expired");
    closed_ = true;
    auto req = request(false);
    req.method = "DELETE";
    TransportTrace trace;
    auto info = http_.execute(req, config_.limits, context, nullptr, trace);
    if (!info)
        return failure(info.error().code, "MCP close failed");
    const auto status = info.value().status;
    if ((status < 200 || status >= 300) && status != 404 && status != 405)
        return failure(ErrorCode::Unavailable, "MCP close rejected");
    return {};
}
} // namespace mira::adapters::net

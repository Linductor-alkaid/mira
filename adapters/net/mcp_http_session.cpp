#include <mira/adapters/net/mcp_http_session.hpp>
#include <mira/adapters/net/socket_transport.hpp>
#include <mira/model_sse.hpp>

#include <algorithm>
#include <set>

namespace mira::adapters::net {
namespace {
using Object = JsonValue::Object;
constexpr auto protocol = "2025-11-25";

Error failure(ErrorCode code, const char *message) {
    Error error;
    error.domain = "mira.mcp.http";
    error.code = code;
    error.safe_message = message;
    return error;
}
Error invalid() { return failure(ErrorCode::DataLoss, "invalid MCP response"); }

const std::string *text(const JsonValue &value, std::string_view key) {
    const auto *field = value.find(key);
    return field ? field->as_string() : nullptr;
}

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
    auto accept = [&](std::string_view data) -> bool {
        auto parsed = parse_json(data);
        if (!parsed)
            return false;
        auto &value = parsed.value();
        const auto *version = text(value, "jsonrpc");
        if (!version || *version != "2.0")
            return false;
        if (const auto *method = text(value, "method")) {
            // No GET subscription. In-band list changes invalidate this generation,
            // even when they arrive in the same stream as a successful response.
            return !value.find("id") && !value.find("result") && !value.find("error") &&
                   (*method == "notifications/progress" || *method == "notifications/message");
        }
        const auto *received = text(value, "id");
        if (reply || !received || *received != id || value.find("method") ||
            bool(value.find("result")) == bool(value.find("error")))
            return false;
        reply = std::move(value);
        return true;
    };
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
    if (!reply)
        return invalid();
    if (const auto *error = reply->find("error")) {
        if (!text(*error, "message") || !error->find("code") || !error->find("code")->is_integer())
            return invalid();
        return failure(ErrorCode::PlatformError, "MCP request rejected");
    }
    auto *result = reply->find("result");
    if (!result || !result->is_object())
        return invalid();
    return std::move(*result);
}

} // namespace

Result<McpToolDescriptor> parse_mcp_tool_descriptor(const JsonValue &entry) {
    const auto *name = text(entry, "name");
    const auto *description = text(entry, "description");
    const auto *schema = entry.find("inputSchema");
    if (!name || !description || !schema || !schema->is_object())
        return invalid();
    McpToolDescriptor tool{*name, *description, JsonSchema{*schema}};
    if (const auto *hints = entry.find("annotations")) {
        if (!hints->is_object())
            return invalid();
        auto hint = [&](std::string_view key, bool &target) {
            auto *field = hints->find(key);
            if (!field)
                return true;
            if (!field->is_boolean())
                return false;
            target = *field->as_boolean();
            return true;
        };
        if (!hint("readOnlyHint", tool.read_only_hint) ||
            !hint("destructiveHint", tool.destructive_hint))
            return invalid();
    }
    return tool;
}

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

McpToolSource McpHttpSession::source(kairo::Executor &executor, McpAdmissionOptions admission) & {
    return {listing_, std::move(admission), executor, *this, stop_.get_token()};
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

Result<JsonValue> McpHttpSession::post(std::string_view method, JsonValue params,
                                       const OperationContext &context) {
    const bool initializing = method == "initialize";
    const bool notification = method == "notifications/initialized";
    auto req = request(initializing);
    req.headers.emplace_back("Content-Type", "application/json");
    Object payload{
        {"jsonrpc", "2.0"}, {"method", std::string(method)}, {"params", std::move(params)}};
    const auto id = std::to_string(next_id_.fetch_add(1));
    if (!notification)
        payload.emplace_back("id", id);
    req.body = to_json_string(JsonValue{std::move(payload)});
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
        return JsonValue{Object{}};
    if (notification || info.value().status != 200)
        return failure(ErrorCode::Unavailable, "MCP HTTP status rejected");
    return decode(*body, media, id);
}

Result<void> McpHttpSession::discover(const OperationContext &context) {
    auto hello = post("initialize",
                      Object{{"protocolVersion", protocol},
                             {"capabilities", Object{}},
                             {"clientInfo", Object{{"name", "mira"}, {"version", "1"}}}},
                      context);
    if (!hello)
        return hello.error();
    const auto *version = text(hello.value(), "protocolVersion");
    const auto *caps = hello.value().find("capabilities");
    const auto *info = hello.value().find("serverInfo");
    if (!version || *version != protocol)
        return failure(ErrorCode::UnsupportedVersion, "unsupported MCP protocol version");
    if (!info || !text(*info, "name") || !text(*info, "version") || !caps || !caps->find("tools") ||
        !caps->find("tools")->is_object())
        return invalid();
    auto ack = post("notifications/initialized", Object{}, context);
    if (!ack)
        return ack.error();
    std::set<std::string> cursors;
    Object params;
    std::size_t remaining = JsonLimits{}.max_document_bytes;
    for (;;) {
        auto page = post("tools/list", std::move(params), context);
        if (!page)
            return page.error();
        const auto size = to_json_string(page.value()).size();
        if (size > remaining)
            return failure(ErrorCode::ResourceExhausted, "MCP listing too large");
        remaining -= size;
        const auto *tools = page.value().find("tools");
        if (!tools || !tools->is_array())
            return invalid();
        for (const auto &entry : *tools->as_array()) {
            if (listing_.tools.size() >= kDefaultMcpAdmissionLimits.max_descriptors)
                return failure(ErrorCode::ResourceExhausted, "MCP tool limit exceeded");
            auto tool = parse_mcp_tool_descriptor(entry);
            if (!tool)
                return tool.error();
            listing_.tools.push_back(std::move(tool).value());
        }
        if (!page.value().find("nextCursor"))
            break;
        const auto *cursor = text(page.value(), "nextCursor");
        if (!cursor || cursor->empty() || !cursors.insert(*cursor).second ||
            cursors.size() >= kDefaultMcpAdmissionLimits.max_descriptors)
            return invalid();
        params = {{"cursor", *cursor}};
    }
    if (listing_.tools.empty())
        return invalid();
    return {};
}

Result<JsonValue> McpHttpSession::invoke(const std::string &name, const JsonValue &arguments,
                                         const McpInvocationProbe &probe) try {
    auto context = make_control_context();
    context.cancellation_requested = [probe, token = stop_.get_token()] {
        return token.stop_requested() || probe.stop_requested() || probe.deadline_expired();
    };
    auto result = post("tools/call", Object{{"name", name}, {"arguments", arguments}}, context);
    if (probe.deadline_expired())
        return failure(ErrorCode::DeadlineExceeded, "MCP invocation expired");
    if (context.cancelled())
        return failure(ErrorCode::Cancelled, "MCP invocation cancelled");
    if (!result) {
        if (result.error().code != ErrorCode::PlatformError &&
            result.error().code != ErrorCode::ResourceExhausted)
            revoke();
        return result.error();
    }
    auto *error = result.value().find("isError");
    auto *content = result.value().find("content");
    auto *structured = result.value().find("structuredContent");
    if (!content || !content->is_array() || (error && !error->is_boolean()) ||
        (structured && !structured->is_object())) {
        revoke();
        return invalid();
    }
    if (error && *error->as_boolean())
        return failure(ErrorCode::PlatformError, "MCP tool reported failure");
    if (structured)
        return std::move(*structured);
    // Keep untrusted private metadata and embedded resources out of the model.
    JsonValue::Array blocks;
    for (const auto &item : *content->as_array()) {
        const auto *type = text(item, "type");
        if (!type || *type != "text")
            return failure(ErrorCode::UnsupportedCapability, "unsupported MCP content block");
        const auto *value = text(item, "text");
        if (!value) {
            revoke();
            return invalid();
        }
        blocks.emplace_back(Object{{"type", "text"}, {"text", *value}});
    }
    return JsonValue{Object{{"content", std::move(blocks)}}};
} catch (...) {
    revoke();
    return failure(ErrorCode::Internal, "MCP invocation failed");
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

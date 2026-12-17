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

struct Response {
    int status = 0;
    std::string session;
    std::string media;
    std::string body;

    bool read_headers(const HttpResponseInfo &info) {
        for (const auto &[key, value] : info.headers) {
            if (key == "mcp-session-id") {
                if (!session.empty() || !visible(value))
                    return false;
                session = value;
            } else if (key == "content-type") {
                if (!media.empty())
                    return false;
                media = value.substr(0, value.find(';'));
                if (media.empty())
                    return false;
                for (auto &c : media)
                    if (c >= 'A' && c <= 'Z')
                        c = static_cast<char>(c + 'a' - 'A');
            } else if (key == "mcp-protocol-version" && value != protocol)
                return false;
        }
        status = info.status;
        return true;
    }
    static bool visible(std::string_view s) {
        return !s.empty() && std::all_of(s.begin(), s.end(),
                                         [](unsigned char c) { return c >= 0x21 && c <= 0x7e; });
    }
};

// Only blank-line-terminated events advance the cursor. A fragmented final
// event is discarded on resume, never interpreted as a completed RPC reply.
struct ReplyStream {
    std::optional<JsonValue> reply;
    std::string cursor;
    bool consume(std::string_view body, std::string_view id) {
        SseFramingParser parser({.emit_cursor_events = true});
        auto messages = parser.feed(body);
        if (!messages)
            return false;
        for (const auto &message : messages.value()) {
            if (message.id)
                cursor = *message.id;
            if (!message.data.empty() && !accept(message.data, id, reply))
                return false;
        }
        if (!reply)
            return true;
        auto tail = parser.finish();
        return tail && tail.value().empty();
    }
};

// State is owned by the transport callbacks, never by a borrowed session.
// All callbacks for a subscription run serially on the same worker.
struct Notifications {
    explicit Notifications(kairo::StopSource source) : stop(std::move(source)) {}
    kairo::StopSource stop;
    SseFramingParser parser;
    std::promise<bool> ready;
    bool announced = false;
    bool unsupported = false;

    void headers(const HttpResponseInfo &head, const std::string &session) {
        Response response;
        if (!response.read_headers(head) ||
            (!response.session.empty() && response.session != session) ||
            (head.status != 405 && (head.status != 200 || response.media != "text/event-stream"))) {
            stop.request_stop();
            return;
        }
        unsupported = head.status == 405;
        if (!unsupported) {
            ready.set_value(true);
            announced = true;
        }
    }
    void chunk(std::string_view chunk) {
        if (unsupported || stop.stop_requested())
            return;
        auto messages = parser.feed(chunk);
        if (messages) {
            std::optional<JsonValue> unexpected;
            for (const auto &message : messages.value()) {
                if (!message.data.empty() &&
                    (!accept(message.data, {}, unexpected) || unexpected)) {
                    stop.request_stop();
                    return;
                }
            }
        } else
            stop.request_stop();
    }
    void ended(const Result<HttpResponseInfo> &result) {
        const bool fallback = unsupported && result && !stop.stop_requested();
        if (!fallback)
            stop.request_stop();
        if (!announced)
            ready.set_value(fallback);
    }
};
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

HttpRequest McpHttpSession::events() const {
    auto req = request(false);
    req.method = "GET";
    req.headers.emplace_back("Accept", "text/event-stream");
    return req;
}

Result<void> McpHttpSession::watch_tools(const OperationContext &context) {
    auto stream = std::make_shared<Notifications>(stop_);
    auto ready = stream->ready.get_future();
    auto pending = http_.subscribe(
        events(), config_.limits, stop_.get_token(),
        [stream, session = session_id_](const HttpResponseInfo &head) {
            stream->headers(head, session);
        },
        [stream](std::string_view bytes) { stream->chunk(bytes); },
        [stream](const Result<HttpResponseInfo> &result) { stream->ended(result); });
    if (!pending)
        return failure(pending.error().code, "MCP listener rejected");
    listener_ = std::move(pending).value();
    while (ready.wait_for(std::chrono::milliseconds{20}) != std::future_status::ready) {
        if (context.cancelled())
            return failure(ErrorCode::Cancelled, "MCP listener cancelled");
        if (context.expired(Timestamp::now()))
            return failure(ErrorCode::DeadlineExceeded, "MCP listener expired");
    }
    if (!ready.get() || stop_.stop_requested())
        return failure(ErrorCode::Unavailable, "MCP listener unavailable");
    return {};
}

Result<JsonValue> McpHttpSession::exchange(std::string payload, std::string id, bool initializing,
                                           const OperationContext &context) {
    const bool notification = id.empty();
    auto req = request(initializing);
    req.headers.emplace_back("Content-Type", "application/json");
    req.body = std::move(payload);
    auto limits = config_.limits;
    auto bounded = context;
    bounded.cancellation_requested = [token = stop_.get_token(),
                                      cancel = context.cancellation_requested] {
        return token.stop_requested() || (cancel && cancel());
    };
    auto end = std::chrono::steady_clock::now() + limits.deadlines.total;
    bounded.deadline = std::min(end, context.deadline.value_or(end));
    for (bool resumed = false;; resumed = true) {
        if (bounded.cancelled())
            return failure(ErrorCode::Cancelled, "MCP request cancelled");
        if (bounded.expired(Timestamp::now()))
            return failure(ErrorCode::DeadlineExceeded, "MCP deadline expired");
        auto response = std::make_shared<Response>();
        TransportTrace trace;
        auto info = http_.execute_stream(
            req, limits, bounded,
            [response](const HttpResponseInfo &head) { response->read_headers(head); },
            [response](std::string_view bytes) { response->body.append(bytes); }, trace);
        if (bounded.cancelled())
            return failure(ErrorCode::Cancelled, "MCP request cancelled");
        if (bounded.expired(Timestamp::now()))
            return failure(ErrorCode::DeadlineExceeded, "MCP deadline expired");
        if (!info && !trace.body_interrupted) {
            if (resumed || !http_.running() || trace.write_started ||
                info.error().code != ErrorCode::ResourceExhausted)
                revoke();
            return failure(info.error().code, "MCP HTTP exchange failed");
        }
        if (!response->status)
            return invalid();
        if (initializing && response->status == 200 && info)
            session_id_ = response->session;
        else if (!response->session.empty() && response->session != session_id_)
            return invalid();
        if (notification && info && response->status == 202 && response->body.empty())
            return JsonValue{JsonValue::Object{}};
        if (notification || response->status != 200)
            return failure(ErrorCode::Unavailable, "MCP HTTP status rejected");
        ReplyStream stream;
        if (response->media == "application/json" && info && !resumed) {
            if (!accept(response->body, id, stream.reply))
                return invalid();
            return finish(std::move(stream.reply));
        }
        if (response->media != "text/event-stream" || !stream.consume(response->body, id))
            return invalid();
        if (stream.reply)
            return info ? finish(std::move(stream.reply)) : invalid();
        if (initializing || resumed || !Response::visible(stream.cursor) ||
            stream.cursor.size() > 1024 || response->body.size() >= limits.max_response_bytes)
            return invalid();
        limits.max_response_bytes -= response->body.size();
        req = events();
        req.headers.emplace_back("Last-Event-ID", std::move(stream.cursor));
    }
}

Result<void> McpHttpSession::close(const OperationContext &context) {
    revoke();
    if (listener_.valid()) {
        const auto end = std::chrono::steady_clock::now() + config_.limits.deadlines.total;
        while (listener_.wait_for(std::chrono::milliseconds{20}) != std::future_status::ready) {
            if (context.cancelled())
                return failure(ErrorCode::Cancelled, "MCP close cancelled");
            if (context.expired(Timestamp::now()) || std::chrono::steady_clock::now() >= end)
                return failure(ErrorCode::DeadlineExceeded, "MCP listener drain expired");
        }
        // The end callback already revoked the generation on transport failure.
        (void)listener_.get();
    }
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

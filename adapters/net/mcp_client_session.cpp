#include "mcp_protocol.hpp"
#include <set>
namespace mira::adapters::net {
namespace mcp {
using Object = JsonValue::Object;
Error failure(ErrorCode code, const char *message) {
    Error error;
    error.domain = "mira.mcp";
    error.code = code;
    error.safe_message = message;
    return error;
}
Error invalid() { return failure(ErrorCode::DataLoss, "invalid MCP response"); }

const std::string *text(const JsonValue &value, std::string_view key) {
    const auto *field = value.find(key);
    return field ? field->as_string() : nullptr;
}

bool accept(std::string_view data, std::string_view id, std::optional<JsonValue> &reply) {
    auto parsed = parse_json(data);
    if (!parsed)
        return false;
    auto &value = parsed.value();
    const auto *version = text(value, "jsonrpc");
    if (!version || *version != "2.0")
        return false;
    if (const auto *method = text(value, "method")) {
        // In-band list changes invalidate this generation,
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
}
Result<JsonValue> finish(std::optional<JsonValue> reply) {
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

} // namespace mcp
using namespace mcp;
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

McpToolSource McpClientSession::source(kairo::Executor &executor, McpAdmissionOptions admission) & {
    return {listing_, std::move(admission), executor, *this, stop_.get_token()};
}

Result<JsonValue> McpClientSession::post(std::string_view method, JsonValue params,
                                         const OperationContext &context) {
    const bool initializing = method == "initialize";
    const bool notification = method == "notifications/initialized";
    Object payload{
        {"jsonrpc", "2.0"}, {"method", std::string(method)}, {"params", std::move(params)}};
    const auto id = std::to_string(next_id_.fetch_add(1));
    if (!notification)
        payload.emplace_back("id", id);
    auto body = to_json_string(JsonValue{std::move(payload)});
    return exchange(std::move(body), notification ? std::string{} : id, initializing, context);
}
Result<void> McpClientSession::discover(const OperationContext &context) {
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
    const auto *changed = caps->find("tools")->find("listChanged");
    if (changed && !changed->is_boolean())
        return invalid();
    auto ack = post("notifications/initialized", Object{}, context);
    if (!ack)
        return ack.error();
    if (changed && *changed->as_boolean()) {
        auto watch = watch_tools(context);
        if (!watch)
            return watch.error();
    }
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

Result<JsonValue> McpClientSession::invoke(const std::string &name, const JsonValue &arguments,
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

} // namespace mira::adapters::net

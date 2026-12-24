#include "tool_discovery.hpp"

#include <mira/basic_tools.hpp>
#include <mira/model_budget.hpp>

namespace mira {
namespace discovery {
Error failure(ErrorCode code, std::string message) {
    Error result;
    result.code = code;
    result.domain = "mira.tool_selection";
    result.safe_message = std::move(message);
    return result;
}

BuiltinToolSpec control(bool load, std::size_t capacity) {
    BuiltinToolSpec spec;
    spec.wire_name = load ? "load_tools" : "discover_tools";
    spec.description = load ? "Replace the active set with these catalog names. Schemas appear "
                              "next turn. Check results of side effects."
                            : "Browse authorized tools. Follow next_offset for more. Optional "
                              "query searches when supported. Then call load_tools by name.";
    spec.parameters_schema = JsonSchema{
        parse_json(
            load ? R"({"type":"object",
        "properties":{"names":{"type":"array","items":{"type":"string"},"maxItems":)" +
                       std::to_string(capacity) +
                       R"(}},"required":["names"],"additionalProperties":false})"
                 : R"({"type":"object","properties":{"query":{"type":"string","maxLength":1024},
        "offset":{"type":"integer","minimum":0,"maximum":4096}},"additionalProperties":false})")
            .value()};
    return spec;
}
} // namespace discovery

std::shared_ptr<BuiltinToolRegistry> ToolDiscovery::role_view(const BuiltinToolRegistry *source) {
    auto view = std::make_shared<BuiltinToolRegistry>();
    if (source) {
        const std::lock_guard lock(source->mutex_);
        view->tools_ = source->tools_;
        view->acknowledge_reads_ = source->acknowledge_reads_;
    }
    return view;
}

std::shared_ptr<BuiltinToolRegistry> ToolDiscovery::child_view(const BuiltinToolRegistry &source) {
    auto view = std::make_shared<BuiltinToolRegistry>();
    const std::lock_guard lock(source.mutex_);
    for (const auto &entry : source.tools_) {
        const auto &name = entry->spec.wire_name;
        if (entry->visible && !entry->spec.has_side_effects && name != "spawn_agent" &&
            name != "get_agent" && name != "cancel_agent")
            view->tools_.push_back(entry);
    }
    return view;
}

ToolDiscovery::ToolDiscovery(BuiltinToolRegistry *registry) : registry_(registry) {
    if (!registry)
        return;
    const std::lock_guard lock(registry->mutex_);
    for (const auto &entry : registry->tools_) {
        const auto &spec = entry->spec;
        if (entry->visible || is_basic_tool(spec.wire_name))
            members_.insert(spec.tool_id);
        // A plain registry can also shadow a control when paging is needed.
        const auto key = tool_name_key(spec.wire_name);
        if (key == "discover_tools" || key == "load_tools")
            control_collision_ = true;
    }
}

Result<ToolExecutionRecord> ToolDiscovery::execute(const ToolProposal &proposal,
                                                   const OperationContext &context) {
    auto *target = registry_;
    if (controls_.size() &&
        (proposal.wire_name == "load_tools" || proposal.wire_name == "discover_tools"))
        target = &controls_;
    // Loops own fresh gateway proposals and visit each exactly once (DEC-056).
    return target->execute_impl(proposal, context, false);
}

namespace {
std::uint64_t input_cost(const ModelRequest &request) {
    auto tokens = estimate_input_tokens(request);
    for (const auto &tool : request.tools)
        tokens += (tool.description.size() + tool.wire_name.size() + 2) / 3;
    return tokens;
}
} // namespace

Result<void> ToolDiscovery::select(ModelRequest &request, const ProfileLimits &limits) {
    const auto output = request.generation.max_output_tokens.value_or(limits.max_output_tokens);
    const auto input = limits.max_context_tokens - std::min(output, limits.max_context_tokens);
    const auto count = limits.max_tools_per_request;
    if (!controls_.size() && request.tools.size() <= count && input_cost(request) <= input)
        return {};
    std::vector<ExposedToolSpec> active;
    std::erase_if(request.tools, [&](const auto &spec) {
        if (!members_.contains(spec.tool_id))
            return false;
        if (std::ranges::find(selected_, spec.tool_id) != selected_.end())
            active.push_back(spec);
        return true;
    });
    if (count < 3)
        return discovery::failure(ErrorCode::ResourceExhausted,
                                  "profile lacks tool discovery slots");
    if (!controls_.size()) {
        if (control_collision_)
            return discovery::failure(ErrorCode::AlreadyExists, "discovery control name collision");
        // A small model may have fewer slots than the managed builtins alone.
        // Keep the same dispatch identities and make those tools loadable too.
        if (request.tools.size() + 3 > count) {
            for (const auto &spec : request.tools)
                members_.insert(spec.tool_id);
            request.tools.clear();
        }
        for (bool load : {false, true}) {
            auto spec = discovery::control(load, count - request.tools.size() - 2);
            auto added = controls_.register_tool(std::move(spec),
                                                 [this, load](const auto &args, const auto &ctx) {
                                                     return invoke(load, args, ctx);
                                                 });
            if (!added)
                return added;
        }
    }
    for (auto &control : controls_.exposed_tools())
        request.tools.push_back(std::move(control));
    const auto base = input_cost(request);
    if (base > input)
        return discovery::failure(ErrorCode::ResourceExhausted, "discovery exceeds model context");
    remaining_ = input - base;
    selected_.clear();
    for (auto &tool : active) {
        selected_.push_back(tool.tool_id);
        request.tools.push_back(std::move(tool));
    }
    if (request.tools.size() > count || input_cost(request) > input)
        return discovery::failure(ErrorCode::ResourceExhausted, "loaded tools exceed model budget");
    return {};
}

Result<JsonValue> ToolDiscovery::invoke(bool load, const JsonValue &args,
                                        const OperationContext &context) {
    if (context.cancelled_or_expired(Timestamp::now()))
        return discovery::failure(context.cancelled() ? ErrorCode::Cancelled
                                                      : ErrorCode::DeadlineExceeded,
                                  "discovery interrupted");
    auto catalog = registry_->exposed_tools();
    const auto *query = args.find("query");
    const bool search = query && !query->as_string()->empty();
    std::erase_if(catalog, [&](const auto &tool) {
        return !members_.contains(tool.tool_id) ||
               (search && tool.wire_name.find(*query->as_string()) == std::string::npos &&
                tool.description.find(*query->as_string()) == std::string::npos);
    });
    if (!load)
        return discovery::page(args, catalog.size(), search,
                               [&](auto i) -> const auto & { return catalog[i]; });
    auto indices = discovery::resolve(args, catalog, &ExposedToolSpec::wire_name);
    if (!indices)
        return indices.error();
    ModelRequest next;
    for (auto i : indices.value())
        next.tools.push_back(std::move(catalog[i]));
    if (input_cost(next) > remaining_)
        return discovery::failure(ErrorCode::ResourceExhausted,
                                  "selection exceeds remaining model context");
    selected_.clear();
    for (const auto &tool : next.tools)
        selected_.push_back(tool.tool_id);
    return JsonValue{
        JsonValue::Object{{"active_tools", static_cast<std::int64_t>(selected_.size())}}};
}
} // namespace mira

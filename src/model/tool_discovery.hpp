#pragma once

#include <mira/model_profile.hpp>
#include <mira/tool_executor.hpp>

#include <algorithm>
#include <set>

namespace mira {
namespace discovery {
BuiltinToolSpec control(bool load, std::size_t capacity);
Error failure(ErrorCode code, std::string message);

// Both delegated and main loops use these operations on their own authorized
// snapshots. A semantic search can supply a different order via lookup.
template <class Lookup>
JsonValue page(const JsonValue &args, std::size_t count, bool searched, Lookup lookup) {
    const auto *offset_value = args.find("offset");
    const auto offset = offset_value ? static_cast<std::size_t>(*offset_value->as_number()) : 0;
    JsonValue::Array entries;
    auto i = std::min(offset, count);
    std::size_t bytes = 0;
    for (; i < count && entries.size() < 16; ++i) {
        const auto &spec = lookup(i);
        auto description = spec.description.substr(0, 256);
        // Keep valid UTF-8 and leave room for pagination in the device loop's
        // bounded result envelope, even for JSON-escaped descriptions.
        while (description.size() < spec.description.size() && !description.empty() &&
               (static_cast<unsigned char>(spec.description[description.size()]) & 0xc0) == 0x80)
            description.pop_back();
        JsonValue entry{JsonValue::Object{{"name", spec.wire_name},
                                          {"description", std::move(description)},
                                          {"has_side_effects", spec.has_side_effects}}};
        bytes += to_json_string(entry).size() + 1;
        if (!entries.empty() && bytes > 1850)
            break;
        entries.push_back(std::move(entry));
    }
    return JsonValue{JsonValue::Object{
        {"tools", std::move(entries)},
        {"search_applied", searched},
        {"total", static_cast<std::int64_t>(count)},
        {"next_offset", i < count ? JsonValue{static_cast<std::int64_t>(i)} : JsonValue{}}}};
}

template <class Catalog, class Name>
Result<std::vector<std::size_t>> resolve(const JsonValue &args, const Catalog &catalog,
                                         Name name_of) {
    std::vector<std::size_t> indices;
    for (const auto &name : *args.find("names")->as_array()) {
        const auto found = std::ranges::find(catalog, *name.as_string(), name_of);
        if (found == catalog.end())
            return failure(ErrorCode::NotFound, "tool is not in the authorized catalog");
        const auto index = static_cast<std::size_t>(found - catalog.begin());
        if (std::ranges::find(indices, index) != indices.end())
            return failure(ErrorCode::InvalidArgument, "duplicate tool selection");
        indices.push_back(index);
    }
    return indices;
}
} // namespace discovery

// Owned by one synchronous run. Control handlers never enter the shared view.
class ToolDiscovery final {
  public:
    // Share immutable entries, including the proposal handler and live grant.
    static std::shared_ptr<BuiltinToolRegistry> role_view(const BuiltinToolRegistry *source);
    static std::shared_ptr<BuiltinToolRegistry> child_view(const BuiltinToolRegistry &source);
    explicit ToolDiscovery(BuiltinToolRegistry *registry);
    bool available() const { return control_collision_ || !members_.empty(); }
    Result<JsonValue> invoke(bool load, const JsonValue &args, const OperationContext &context);
    const std::vector<ToolId> &selected() const { return selected_; }
    Result<void> select(ModelRequest &request, const ProfileLimits &limits);
    bool has_registry() const { return registry_ != nullptr; }
    [[nodiscard]] Result<ToolExecutionRecord> execute(const ToolProposal &proposal,
                                                      const OperationContext &context);

  private:
    BuiltinToolRegistry *registry_;
    bool control_collision_ = false;
    std::set<ToolId> members_;
    std::vector<ToolId> selected_;
    BuiltinToolRegistry controls_;
    std::uint64_t remaining_ = UINT64_MAX;
};
} // namespace mira

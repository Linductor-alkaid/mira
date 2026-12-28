#include <mira/agent_models.hpp>
#include <mira/context_retrieval.hpp>

#include <algorithm>

namespace mira {
namespace {
constexpr auto selected_event = "MiraAgentModelSelected";
Error selection_error(ErrorCode code, std::string message) {
    Error error;
    error.code = code;
    error.domain = "mira.agent_model";
    error.safe_message = std::move(message);
    return error;
}
} // namespace

AgentModels::AgentModels(std::vector<AgentModel> choices, bool autonomous)
    : choices_(std::move(choices)), autonomous_(autonomous), current_(&choices_.at(0)) {}

AgentModels::AgentModels(std::shared_ptr<const ModelProfile> profile, ModelProviderFactory create)
    : AgentModels({{"default", {}, std::move(profile), std::move(create)}}, false) {}

const AgentModel &AgentModels::current() const {
    std::lock_guard lock(mutex_);
    return *current_;
}

void AgentModels::register_with(ModelGateway &gateway) const {
    for (const auto &model : choices_) {
        gateway.mutable_router().register_profile(model.profile);
        gateway.register_provider(model.profile->id, model.create);
    }
}

JsonValue AgentModels::list() const {
    JsonValue::Array entries;
    for (const auto &model : choices_) {
        const auto &c = model.profile->capabilities;
        entries.emplace_back(JsonValue::Object{
            {"model", model.key},
            {"description", model.description},
            {"context_tokens", static_cast<std::int64_t>(c.limits.max_context_tokens)},
            {"image_input", c.image_input.supported},
            {"file_input", c.file_input.supported},
            {"tools", c.function_tools.supported},
            {"strict_json", c.strict_json_schema.supported}});
    }
    return JsonValue::Object{{"current", current().key}, {"models", std::move(entries)}};
}

JsonValue AgentModels::model_schema(bool allow_unchanged) const {
    JsonValue::Array keys;
    if (allow_unchanged)
        keys.emplace_back("");
    for (const auto &model : choices_)
        keys.emplace_back(model.key);
    return JsonValue::Object{{"type", "string"}, {"enum", std::move(keys)}};
}

// One existing log stream per identity. Read it before publishing the agent.
Result<void> AgentModels::restore(std::shared_ptr<IEventStore> events, RuntimeId runtime,
                                  std::string identity, std::string_view initial) {
    events_ = std::move(events);
    runtime_ = runtime;
    session_ = SessionId{
        context_asset_id_from_seed("mira.model:" + runtime.to_string() + ":" + identity).value};
    EventQuery query{session_, {}};
    std::optional<std::string> last;
    for (;;) {
        auto page = events_->read(query);
        if (!page)
            return page.error();
        for (const auto &event : page.value().events) {
            if (event.payload.type == selected_event)
                last = event.payload.data;
            query.after_sequence = event.session_sequence;
        }
        if (!page.value().has_more)
            break;
    }
    if (!last)
        return initial.empty() ? Result<void>{} : select(initial);
    if (last->empty())
        return {};
    const auto found = std::ranges::find(choices_, *last, &AgentModel::key);
    if (found != choices_.end()) {
        current_ = &*found;
        return {};
    }
    // An empty key clears the choice without pinning today's host default.
    auto reset = events_->append(
        {EventId::generate(), runtime_, session_, {}, {selected_event, {}, EventClass::State}});
    if (!reset)
        return reset.error();
    return {};
}

Result<void> AgentModels::select(std::string_view key) {
    const auto found = std::ranges::find(choices_, key, &AgentModel::key);
    if (found == choices_.end())
        return selection_error(ErrorCode::InvalidArgument, "unknown model for this agent");
    std::lock_guard lock(mutex_);
    if (events_) {
        auto saved = events_->append({EventId::generate(),
                                      runtime_,
                                      session_,
                                      {},
                                      {selected_event, found->key, EventClass::State}});
        if (!saved)
            return saved.error();
    }
    current_ = &*found;
    return {};
}

Result<std::shared_ptr<AgentModels>> AgentModels::for_task(TaskId id, std::string_view initial,
                                                           std::shared_ptr<IEventStore> events,
                                                           RuntimeId runtime) const {
    auto models = std::make_shared<AgentModels>(choices_, autonomous_);
    if (auto ready = models->restore(std::move(events), runtime, "task:" + id.to_string(), initial);
        !ready)
        return ready.error();
    return models;
}

Result<void> AgentModels::add_tools(BuiltinToolRegistry &tools,
                                    const std::shared_ptr<AgentModels> &models) {
    if (!models->selectable())
        return {};
    BuiltinToolSpec list;
    list.wire_name = "list_models";
    list.description = "List your current model and available inference models.";
    list.parameters_schema = JsonSchema{JsonValue::Object{
        {"type", "object"}, {"properties", JsonValue::Object{}}, {"additionalProperties", false}}};
    auto added =
        tools.register_tool(std::move(list), [models](const JsonValue &, const OperationContext &) {
            return models->list();
        });
    if (!added)
        return added.error();
    BuiltinToolSpec select;
    select.wire_name = "select_model";
    select.description =
        "Use a listed model from your next inference, keeping this work and its context.";
    select.has_side_effects = true;
    select.parameters_schema = JsonSchema{
        JsonValue::Object{{"type", "object"},
                          {"properties", JsonValue::Object{{"model", models->model_schema()}}},
                          {"required", JsonValue::Array{"model"}},
                          {"additionalProperties", false}}};
    auto registered = tools.register_tool(
        std::move(select),
        [models](const JsonValue &args, const OperationContext &) -> Result<JsonValue> {
            const auto &key = *args.find("model")->as_string();
            if (auto selected = models->select(key); !selected)
                return selected.error();
            return JsonValue{JsonValue::Object{{"next_model", key}}};
        });
    if (!registered)
        return registered.error();
    return {};
}
} // namespace mira

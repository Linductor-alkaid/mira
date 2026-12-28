#pragma once

#include <mira/model_gateway.hpp>
#include <mira/tool_executor.hpp>

#include <mutex>

namespace mira {

struct AgentModel final {
    std::string key;
    std::string description;
    std::shared_ptr<const ModelProfile> profile;
    ModelProviderFactory create;
};

// One choice per live agent. Only immutable model bindings are shared by tasks.
class AgentModels final {
  public:
    explicit AgentModels(std::vector<AgentModel> choices, bool autonomous);
    AgentModels(std::shared_ptr<const ModelProfile> profile, ModelProviderFactory create);
    [[nodiscard]] const AgentModel &current() const;
    [[nodiscard]] bool multiple() const { return choices_.size() > 1; }
    [[nodiscard]] bool selectable() const { return autonomous_ && multiple(); }
    [[nodiscard]] JsonValue model_schema(bool allow_unchanged = false) const;
    [[nodiscard]] JsonValue list() const;
    void register_with(ModelGateway &gateway) const;
    [[nodiscard]] Result<void> restore(std::shared_ptr<IEventStore> events, RuntimeId runtime,
                                       std::string identity, std::string_view initial = {});
    [[nodiscard]] Result<void> select(std::string_view key);
    [[nodiscard]] Result<std::shared_ptr<AgentModels>> for_task(TaskId id, std::string_view initial,
                                                                std::shared_ptr<IEventStore> events,
                                                                RuntimeId runtime) const;
    [[nodiscard]] static Result<void> add_tools(BuiltinToolRegistry &tools,
                                                const std::shared_ptr<AgentModels> &models);

  private:
    const std::vector<AgentModel> choices_;
    const bool autonomous_;
    mutable std::mutex mutex_;
    const AgentModel *current_;
    std::shared_ptr<IEventStore> events_;
    RuntimeId runtime_;
    SessionId session_;
};

} // namespace mira

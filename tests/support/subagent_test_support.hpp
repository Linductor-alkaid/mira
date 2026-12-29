#pragma once

#include "support/conversation_loop_support.hpp"
#include <mira/adapters/simulator/simulator_environment.hpp>
#include <mira/runtime.hpp>
#include <mira/subagent.hpp>

#include <condition_variable>
#include <functional>
#include <stdexcept>

namespace mira::testing {
using namespace std::chrono_literals;

class SubagentTestLog final : public IEventStore {
  public:
    Result<AppendReceipt> append(const AppendRequest &request) override {
        const std::lock_guard lock(mutex);
        if (on_append)
            on_append(request);
        const bool fail_after_trigger = !fail_after_type.empty() &&
                                        counts[fail_after_trigger_type] != 0 &&
                                        request.payload.type == fail_after_type;
        if (request.payload.type == fail_type || fail_after_trigger) {
            Error error;
            error.code = ErrorCode::DataLoss;
            error.safe_message = "private store error";
            return error;
        }
        auto result = store.append(request);
        if (result) {
            ++counts[request.payload.type];
            // Explicit durable-store test double, never a MemoryEventStore guarantee.
            if (acknowledge_durability)
                result.value().achieved = request.required;
        }
        cv.notify_all();
        return result;
    }
    Result<std::vector<AppendReceipt>>
    append_batch(std::span<const AppendRequest> requests) override {
        return store.append_batch(requests);
    }
    Result<EventPage> read(const EventQuery &query) const override { return store.read(query); }
    Result<EventSlicePage> read_slice(const EventSliceQuery &query) const override {
        return store.read_slice(query);
    }
    Result<EventSourcePage> read_sources(const EventSourceQuery &query) const override {
        return store.read_sources(query);
    }
    Result<StoreRecoveryReport> recover(const RecoveryOptions &options) override {
        return store.recover(options);
    }
    Result<void> flush(Durability durability) override { return store.flush(durability); }
    bool wait(const std::string &type, std::size_t count = 1) {
        std::unique_lock lock(mutex);
        return cv.wait_for(lock, 3s, [&] { return counts[type] >= count; });
    }
    std::size_t count(const std::string &type) {
        const std::lock_guard lock(mutex);
        return counts[type];
    }
    void fail_on(std::string type) {
        const std::lock_guard lock(mutex);
        fail_type = std::move(type);
    }
    void fail_after(std::string trigger_type, std::string type) {
        const std::lock_guard lock(mutex);
        fail_after_trigger_type = std::move(trigger_type);
        fail_after_type = std::move(type);
    }
    bool acknowledge_durability = false;
    MemoryEventStore store;
    std::function<void(const AppendRequest &)> on_append;

  private:
    std::mutex mutex;
    std::condition_variable cv;
    std::map<std::string, std::size_t> counts;
    std::string fail_type;
    std::string fail_after_trigger_type;
    std::string fail_after_type;
};

struct SubagentProbe final {
    std::mutex mutex;
    std::condition_variable cv;
    bool blocked = false;
    bool ignore_cancel = false;
    bool released = false;
    bool entered = false;
    bool throws = false;
    bool fails = false;
    bool resolve_tool_names = false;
    std::vector<ModelRequest> requests;
    std::vector<AgentLoopSpec> specs;
    std::vector<ModelResponse> script;
    std::function<ModelResponse(const ModelRequest &)> continuation;
    bool wait_entered() {
        std::unique_lock lock(mutex);
        return cv.wait_for(lock, 3s, [&] { return entered; });
    }
    void release() {
        const std::lock_guard lock(mutex);
        released = true;
        cv.notify_all();
    }
    std::vector<ModelRequest> recorded() {
        const std::lock_guard lock(mutex);
        return requests;
    }
};

// Script cursors are deliberately retained across successive test requests.
inline ModelProviderFactory scripted_provider(std::shared_ptr<IModelProvider> provider) {
    return [provider = std::move(provider)] { return provider; };
}

class SubagentProbeProvider final : public IModelProvider {
  public:
    SubagentProbeProvider(ModelProfile profile, std::shared_ptr<SubagentProbe> probe)
        : profile_(std::move(profile)), probe_(std::move(probe)) {}
    const ModelProfile &profile() const override { return profile_; }
    Result<ModelResponse> infer(const ModelRequest &request, const OperationContext &context,
                                const ProviderInferOptions &) override {
        std::unique_lock lock(probe_->mutex);
        probe_->requests.push_back(request);
        probe_->entered = true;
        probe_->cv.notify_all();
        while (probe_->blocked && !probe_->released) {
            if (!probe_->ignore_cancel && context.cancelled_or_expired(Timestamp::now())) {
                Error error;
                error.code =
                    context.cancelled() ? ErrorCode::Cancelled : ErrorCode::DeadlineExceeded;
                return error;
            }
            probe_->cv.wait_for(lock, 5ms);
        }
        if (probe_->throws)
            throw std::runtime_error("private provider exception");
        if (probe_->fails)
            return make_model_error(ModelDomainCode::CapabilityMismatch, "private failure");
        const auto index = cursor_++;
        auto response = index < probe_->script.size() ? probe_->script[index]
                        : probe_->continuation        ? probe_->continuation(request)
                                                      : text_response("child finding");
        if (probe_->resolve_tool_names) {
            for (auto &item : response.output) {
                if (auto *call = std::get_if<ToolCallOutput>(&item)) {
                    for (const auto &tool : request.tools)
                        if (tool.wire_name == call->provider_name)
                            call->tool_id = tool.tool_id;
                }
            }
        }
        response.request_id = request.request_id;
        response.operation_id = request.operation_id;
        response.profile_id = request.profile_id;
        return response;
    }

  private:
    ModelProfile profile_;
    std::shared_ptr<SubagentProbe> probe_;
    std::size_t cursor_ = 0;
};

inline SubagentProfile subagent_profile(const std::shared_ptr<SubagentProbe> &probe,
                                        std::shared_ptr<BuiltinToolRegistry> tools = nullptr) {
    SubagentProfile profile;
    profile.name = "reader";
    profile.model = make_profile(ProtocolDialect::OpenAIResponsesV1, "https://api.test");
    profile.conversation.system_prompt = ConversationSystemPrompt{
        "You are a delegated reader. Return findings to your parent; do not speak to the user.",
        "test.child.system.v1"};
    const auto model = profile.model;
    profile.create_resources = [model, probe,
                                tools](const AgentLoopSpec &spec,
                                       const OperationContext &) -> Result<SubagentResources> {
        {
            const std::lock_guard lock(probe->mutex);
            probe->specs.push_back(spec);
        }
        SubagentResources resources;
        resources.provider = std::make_unique<SubagentProbeProvider>(model, probe);
        resources.tools = tools;
        return resources;
    };
    return profile;
}

inline std::vector<BuiltinToolSpec> register_subagent_tools(SubagentCoordinator &owner,
                                                            BuiltinToolRegistry &registry) {
    std::vector<BuiltinToolSpec> specs;
    for (auto &registration : owner.tools()) {
        specs.push_back(registration.spec);
        if (!registry.register_tool(std::move(registration.spec), std::move(registration.handler)))
            return {};
    }
    return specs;
}

struct AdmittedTask final {
    explicit AdmittedTask(ConversationFixture &model) : fixture(model), runtime(model.executor_) {
        const auto session =
            runtime.initialize(std::make_shared<adapters::simulator::SimulatorEnvironment>(), 3s);
        const auto submitted = runtime.submit_task(
            session.value(), {"Review the release", {"Check the archive", "Keep the originals"}});
        snapshot = submitted.value().command.outcome(3s).value().task.value();
        fixture.admission_->activate(snapshot.id, snapshot.epoch);
    }
    ~AdmittedTask() { (void)runtime.finish_shutdown(); }

    auto start(SubagentCoordinator &owner, OperationContext context = {}) {
        return owner.start_parent(runtime, *fixture.gateway_, fixture.profile_->id,
                                  fixture.registry_, std::move(context));
    }
    OperationContext caller() const {
        auto context = conversation_context();
        context.session = snapshot.session_id;
        context.task = snapshot.id;
        context.task_epoch = snapshot.epoch;
        return context;
    }
    ConversationFixture &fixture;
    MiraRuntime runtime;
    TaskSnapshot snapshot;
};

inline std::optional<SubagentHandle> spawned_handle(SubagentTestLog &log, SessionId parent) {
    EventQuery query;
    query.session_id = parent;
    const auto page = log.read(query);
    if (!page)
        return std::nullopt;
    for (const auto &event : page.value().events) {
        if (event.payload.type != "SubagentSpawned")
            continue;
        const auto parsed = parse_json(event.payload.data);
        if (!parsed)
            return std::nullopt;
        const auto &json = parsed.value();
        const auto session = SessionId::parse(*json.find("child_session_id")->as_string());
        const auto task = TaskId::parse(*json.find("child_task_id")->as_string());
        const auto execution = OperationId::parse(*json.find("execution_id")->as_string());
        if (session && task && execution)
            return SubagentHandle{*session, *task, *execution};
    }
    return std::nullopt;
}
} // namespace mira::testing

#include "dialog_social.hpp"

#include <mira/artifact_store.hpp>
#include <mira/interaction_coordinator.hpp>
#include <mira/managed_conversation.hpp>
#include <mira/model_gateway.hpp>
#include <mira/model_provider.hpp>
#include <mira/sqlite_conversation_index.hpp>
#include <mira/state_store.hpp>

#include <kairo/executor.hpp>

namespace mira {
namespace {
using namespace std::chrono_literals;

Error startup_error(ErrorCode code, const char *message) {
    return {.code = code,
            .domain = "mira.managed-conversation",
            .safe_message = message,
            .diagnostic_artifact = {},
            .operation_id = {}};
}

bool same_route(const ConversationRoute &candidate, const ConversationRoute &bound) {
    return candidate.principal.tenant_id == bound.principal.tenant_id &&
           candidate.principal.user_id == bound.principal.user_id &&
           candidate.principal.host_id == bound.principal.host_id &&
           candidate.principal.identity_version == bound.principal.identity_version &&
           candidate.channel == bound.channel && candidate.destination == bound.destination;
}

std::unique_ptr<ModelGateway> make_gateway(kairo::Executor &executor,
                                           std::shared_ptr<IModelProvider> provider,
                                           std::chrono::minutes time_offset) {
    ModelRouter router;
    router.register_profile(std::make_shared<ModelProfile>(provider->profile()));
    ModelGatewayConfig config;
    config.context_admission.time_offset = time_offset;
    auto gateway =
        std::make_unique<ModelGateway>(executor, std::move(router), nullptr, PriceTable{}, config);
    gateway->register_provider(std::move(provider));
    return gateway;
}
} // namespace

struct ManagedConversation::OwnedServices final {
    MiraRuntime runtime;
    AgentPersonaCatalog personas;
    std::unique_ptr<ModelGateway> gateway;
    std::unique_ptr<ModelGateway> due_gateway;
    std::shared_ptr<FileEventStore> events;
    std::shared_ptr<SqliteMemoryStore> memory;
    std::unique_ptr<SqliteSocialDirectory> social;
    std::shared_ptr<SqliteCheckpointStore> checkpoints;
    std::shared_ptr<SqliteConversationIndex> index;
    std::shared_ptr<MemoryAgentService> service;
    std::unique_ptr<InteractionCoordinator> coordinator;
    bool closed = false;

    ~OwnedServices() {
        try {
            (void)close();
        } catch (...) {
        }
    }

    Result<void> close() {
        if (closed)
            return {};
        closed = true;
        std::optional<Error> error;
        const auto capture = [&](const Result<void> &result) {
            if (!result && !error)
                error = result.error();
        };
        if (coordinator)
            capture(coordinator->close());
        if (service)
            capture(service->close());
        if (const auto shutdown = runtime.finish_shutdown(); !shutdown.clean)
            capture(
                startup_error(ErrorCode::Unavailable, "managed runtime did not shut down cleanly"));
        if (index)
            capture(index->close());
        if (checkpoints)
            capture(checkpoints->close());
        if (social)
            capture(social->close());
        if (memory)
            capture(memory->close());
        if (error)
            return *error;
        return {};
    }

    Result<void> bind_persona(TenantId tenant, AgentPersonaConfiguration config) {
        const AgentPersonaKey key{tenant, config.agent};
        if (auto activated = personas.activate(key, std::move(config.revision)); !activated)
            return activated.error();
        const auto supplier =
            [this,
             key](const OperationContext &operation) -> Result<std::optional<AgentPersonaBinding>> {
            auto active = personas.read(key);
            if (!active)
                return active.error();
            return std::optional{AgentPersonaBinding{
                std::move(active).value(),
                [this, task = operation.task, session = operation.session,
                 epoch = operation.task_epoch] {
                    const auto current = runtime.task_snapshot(task);
                    return current && current.value().session_id == session &&
                           current.value().epoch == epoch && !is_terminal(current.value().state);
                }}};
        };
        gateway->set_persona_supplier(supplier);
        if (due_gateway)
            due_gateway->set_persona_supplier(supplier);
        return {};
    }
};

Result<void> ManagedConversation::close_owned_services() {
    if (!owned_)
        return {};
    const auto result = owned_->close();
    history_index_.reset();
    social_.reset();
    events_.reset();
    owned_.reset();
    return result;
}

Result<std::unique_ptr<ManagedConversation>>
ManagedConversation::open(ManagedConversationConfig config, ConversationChannel channel) try {
    const auto &route = config.route;
    const auto &principal = route.principal;
    if (config.agent_id.is_nil() || config.session.is_nil() || config.data_directory.empty() ||
        principal.tenant_id.is_nil() || principal.user_id.is_nil() || principal.host_id.is_nil() ||
        route.channel.empty() || route.channel.size() > 128 || route.destination.empty() ||
        route.destination.size() > 1024 || !dialog_social::valid_reporter(config.reporter) ||
        !config.environment || !config.create_model || !channel.authorize || !channel.send)
        return startup_error(ErrorCode::InvalidArgument,
                             "invalid durable conversation configuration");
    if (!config.executor.get_completion_status().is_running)
        return startup_error(ErrorCode::InvalidState, "conversation executor is not running");
    std::error_code directory_error;
    if (!std::filesystem::is_directory(config.data_directory, directory_error))
        return startup_error(ErrorCode::InvalidArgument,
                             "durable conversation needs an existing private directory");

    auto provider = config.create_model();
    if (!provider)
        return provider.error();
    if (!provider.value())
        return startup_error(ErrorCode::InvalidArgument, "conversation model provider is missing");
    if (const auto valid = provider.value()->profile().validate(); !valid)
        return valid.error();
    const auto profile = provider.value()->profile().id;
    std::shared_ptr<IModelProvider> due_provider;
    if (config.dispatch_due) {
        auto model = config.create_model();
        if (!model)
            return model.error();
        due_provider = std::move(model).value();
        if (!due_provider || due_provider == provider.value() ||
            due_provider->profile().id != profile)
            return startup_error(
                ErrorCode::InvalidArgument,
                "dispatch needs an independent provider for the conversation profile");
        if (const auto valid = due_provider->profile().validate(); !valid)
            return valid.error();
    }

    auto state = std::make_shared<OwnedServices>();
    auto &executor = config.executor;
    const auto &root = config.data_directory;
    state->gateway = make_gateway(executor, std::move(provider).value(), config.time_offset);
    if (due_provider)
        state->due_gateway = make_gateway(executor, std::move(due_provider), config.time_offset);
    if (config.persona) {
        const auto bound = state->bind_persona(principal.tenant_id, std::move(*config.persona));
        if (!bound)
            return bound.error();
    }
    const auto runtime_id = RuntimeId::generate();
    state->events = std::make_shared<FileEventStore>(root / "events");
    const auto recovered = state->events->recover({});
    if (!recovered)
        return recovered.error();
    if (recovered.value().status != RecoveryStatus::Clean)
        return startup_error(ErrorCode::DataLoss, "event store recovery requires attention");
    SqliteMemoryStoreOptions memory_options;
    memory_options.path = root / "memory.db";
    auto memory = SqliteMemoryStore::open(executor, memory_options);
    if (!memory)
        return memory.error();
    state->memory = std::move(memory).value();
    SqliteSocialDirectoryOptions social_options;
    social_options.path = root / "social.db";
    auto social = SqliteSocialDirectory::open(executor, social_options, state->memory);
    if (!social)
        return social.error();
    state->social = std::move(social).value();
    auto checkpoints = SqliteCheckpointStore::open(executor, {.path = root / "checkpoints.db"});
    if (!checkpoints)
        return checkpoints.error();
    state->checkpoints = std::move(checkpoints).value();
    SqliteConversationIndexOptions index_options;
    index_options.path = root / "conversation.db";
    auto index = SqliteConversationIndex::open(executor, index_options);
    if (!index)
        return index.error();
    state->index = std::move(index).value();
    MemoryAgentConfig memory_config;
    memory_config.conversation_index = state->index;
    memory_config.durable_record_pages = true;
    memory_config.recall_groups = {{{MemoryKind::Episode}, 4, 4096},
                                   {{MemoryKind::EnvironmentFact}, 4, 4096}};
    memory_config.artifacts = std::make_shared<FileArtifactStore>(root / "artifacts");
    state->service = std::make_shared<MemoryAgentService>(
        executor, state->memory, state->events, runtime_id, MemoryAgentProcessor{}, memory_config);

    if (auto initialized = state->runtime.initialize(); !initialized)
        return initialized.error();
    state->coordinator =
        std::make_unique<InteractionCoordinator>(CoordinatorConfig{}, state->runtime, executor);
    auto &coordinator = *state->coordinator;
    coordinator.set_event_store(state->events, runtime_id);
    coordinator.set_recovery_stores(memory_config.artifacts, state->checkpoints);
    if (auto bound = coordinator.set_memory_service(state->service); !bound)
        return bound.error();
    const auto session = config.session;
    const auto opened = state->runtime.open_session(config.environment,
                                                    {.principal = principal, .stable_id = session});
    if (!opened)
        return opened.error();
    const auto outcome = opened.value().command.outcome(10s);
    if (!outcome)
        return outcome.error();
    if (outcome.value().status != SettlementStatus::Applied)
        return outcome.value().error.value_or(
            startup_error(ErrorCode::Unavailable, "runtime did not open the conversation session"));
    coordinator.set_new_task_session_provider(
        [session](const PrincipalContext &) { return std::optional{session}; });
    if (auto initialized = coordinator.initialize(); !initialized)
        return initialized.error();

    channel.authorize = [bound = route, authorize = std::move(channel.authorize)](
                            const ConversationRoute &candidate) {
        return same_route(candidate, bound) && authorize(candidate);
    };
    auto conversation =
        start({executor, state->runtime, coordinator, *state->gateway, state->events, runtime_id,
               config.agent_id, profile, state->index,
               ManagedSocialBinding{*state->social, *state->memory, std::move(config.reporter),
                                    config.time_offset}},
              std::move(channel),
              ManagedCommitmentBinding{
                  route, session, root, state->checkpoints, std::move(config.environment),
                  state->due_gateway ? *state->due_gateway : *state->gateway, config.dispatch_due});
    if (!conversation)
        return conversation.error();
    conversation.value()->owned_ = std::move(state);
    return conversation;
} catch (const kairo::CapacityExhaustedException &) {
    return startup_error(ErrorCode::ResourceExhausted,
                         "executor rejected conversation startup work");
} catch (const kairo::ExecutorStopping &) {
    return startup_error(ErrorCode::Unavailable,
                         "executor is stopping during conversation startup");
} catch (...) {
    return startup_error(ErrorCode::Unavailable, "durable conversation could not start");
}

} // namespace mira

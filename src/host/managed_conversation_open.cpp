#include "dialog_social.hpp"
#include "durable_services.hpp"

#include <mira/artifact_store.hpp>
#include <mira/interaction_coordinator.hpp>
#include <mira/managed_conversation.hpp>
#include <mira/model_gateway.hpp>
#include <mira/model_provider.hpp>
#include <mira/sqlite_conversation_index.hpp>
#include <mira/state_store.hpp>
#include <mira/tool_catalog.hpp>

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

} // namespace

std::unique_ptr<ModelGateway> host_detail::make_gateway(kairo::Executor &executor,
                                                        std::shared_ptr<IModelProvider> provider,
                                                        std::chrono::minutes time_offset) {
    ModelRouter router;
    router.register_profile(std::make_shared<ModelProfile>(provider->profile()));
    ModelGatewayConfig config;
    config.context_admission.time_offset = time_offset;
    // Allow recovered original turns in addition to the usual retrieval candidates.
    config.context_admission.max_candidate_bytes +=
        std::min<std::uint64_t>(provider->profile().capabilities.limits.max_context_tokens,
                                EventSliceQuery::max_byte_limit);
    auto gateway =
        std::make_unique<ModelGateway>(executor, std::move(router), nullptr, PriceTable{}, config);
    gateway->register_provider(std::move(provider));
    return gateway;
}

struct ManagedConversation::OwnedServices final : host_detail::DurableServices {
    std::optional<ManagedToolBinding> tools;
    std::shared_ptr<IEnvironment> environment;
};

Result<std::shared_ptr<BuiltinToolRegistry>>
ManagedConversation::turn_tools(const ConversationRoute &route) const {
    if (!owned_ || !owned_->tools)
        return std::make_shared<BuiltinToolRegistry>();
    return owned_->tools->catalog->view(
        owned_->environment->capabilities(),
        [this, route](std::string_view module, const ModuleToolSpec &tool, const JsonValue *args) {
            return authorized(route) && owned_->tools->authorize(route, module, tool, args);
        });
}

namespace host_detail {
Result<void> DurableServices::initialize(kairo::Executor &executor,
                                         const std::filesystem::path &root,
                                         const PrincipalContext &principal, SessionId session,
                                         const std::shared_ptr<IEnvironment> &environment) {

    events = std::make_shared<FileEventStore>(root / "events");
    const auto recovered = events->recover({});
    if (!recovered)
        return recovered.error();
    if (recovered.value().status != RecoveryStatus::Clean)
        return startup_error(ErrorCode::DataLoss, "event store recovery requires attention");
    SqliteMemoryStoreOptions memory_options;
    memory_options.path = root / "memory.db";
    auto opened_memory = SqliteMemoryStore::open(executor, memory_options);
    if (!opened_memory)
        return opened_memory.error();
    memory = std::move(opened_memory).value();
    SqliteSocialDirectoryOptions social_options;
    social_options.path = root / "social.db";
    auto opened_social = SqliteSocialDirectory::open(executor, social_options, memory);
    if (!opened_social)
        return opened_social.error();
    social = std::move(opened_social).value();
    auto opened_checkpoints =
        SqliteCheckpointStore::open(executor, {.path = root / "checkpoints.db"});
    if (!opened_checkpoints)
        return opened_checkpoints.error();
    checkpoints = std::move(opened_checkpoints).value();
    SqliteConversationIndexOptions index_options;
    index_options.max_source_bytes = EventSliceQuery::max_byte_limit;
    index_options.path = root / "conversation.db";
    auto opened_index = SqliteConversationIndex::open(executor, index_options);
    if (!opened_index)
        return opened_index.error();
    index = std::move(opened_index).value();
    MemoryAgentConfig memory_config;
    memory_config.conversation_index = index;
    memory_config.durable_record_pages = true;
    memory_config.max_source_bytes = EventSliceQuery::max_byte_limit;
    memory_config.recall_groups = {{{MemoryKind::Episode}, 4, 4096},
                                   {{MemoryKind::EnvironmentFact}, 4, 4096}};
    memory_config.artifacts = std::make_shared<FileArtifactStore>(root / "artifacts");
    service = std::make_shared<MemoryAgentService>(executor, memory, events, runtime_id,
                                                   MemoryAgentProcessor{}, memory_config);

    if (auto initialized = runtime.initialize(); !initialized)
        return initialized.error();
    CoordinatorConfig config;
    // Recovery must also open artifacts recorded under a previous, larger model.
    config.max_recovery_artifact_bytes = EventSliceQuery::max_byte_limit;
    coordinator = std::make_unique<InteractionCoordinator>(config, runtime, executor);

    coordinator->set_event_store(events, runtime_id);
    coordinator->set_recovery_stores(memory_config.artifacts, checkpoints);
    if (auto bound = coordinator->set_memory_service(service); !bound)
        return bound.error();
    if (environment) {
        const auto opened =
            runtime.open_session(environment, {.principal = principal, .stable_id = session});
        if (!opened)
            return opened.error();
        const auto outcome = opened.value().command.outcome(10s);
        if (!outcome)
            return outcome.error();
        if (outcome.value().status != SettlementStatus::Applied)
            return outcome.value().error.value_or(startup_error(
                ErrorCode::Unavailable, "runtime did not open the conversation session"));
        coordinator->set_new_task_session_provider(
            [session](const PrincipalContext &) { return std::optional{session}; });
    }
    return coordinator->initialize();
}

DurableServices::~DurableServices() {
    try {
        (void)close();
    } catch (...) {
    }
}

Result<void> DurableServices::close() {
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
        capture(startup_error(ErrorCode::Unavailable, "managed runtime did not shut down cleanly"));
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

Result<void> DurableServices::bind_persona(TenantId tenant, AgentPersonaConfiguration config) {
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
            std::move(active).value(), [this, task = operation.task, session = operation.session,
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
} // namespace host_detail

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

    if (config.tools) {
        if (!config.tools->catalog || !config.tools->authorize)
            return startup_error(ErrorCode::InvalidArgument, "incomplete external tool binding");
        // Reserve conditional and follow-up names even on turns where absent.
        for (const auto *name :
             {"decide_follow_up", "deliver_follow_up", "retain_preference",
              "retain_social_preference", "recall_social_preference", "retain_social_relationship",
              "recall_social_relationship", "recall_social_neighbors", "recall_shared_mentors",
              "memory_propose_preference"}) {
            if (config.tools->catalog->contains(name))
                return startup_error(ErrorCode::AlreadyExists,
                                     "external tool shadows a managed tool");
        }
    }
    auto provider = config.create_model();
    if (!provider)
        return provider.error();
    if (!provider.value())
        return startup_error(ErrorCode::InvalidArgument, "conversation model provider is missing");
    if (const auto valid = provider.value()->profile().validate(); !valid)
        return valid.error();
    const auto profile = provider.value()->profile().id;
    auto model = config.create_model();
    if (!model)
        return model.error();
    auto due_provider = std::move(model).value();
    if (!due_provider || due_provider == provider.value() || due_provider->profile().id != profile)
        return startup_error(ErrorCode::InvalidArgument,
                             "dispatch needs an independent provider for the conversation profile");
    if (const auto valid = due_provider->profile().validate(); !valid)
        return valid.error();

    auto state = std::make_shared<OwnedServices>();
    auto &executor = config.executor;
    const auto &root = config.data_directory;
    state->gateway =
        host_detail::make_gateway(executor, std::move(provider).value(), config.time_offset);
    state->due_gateway =
        host_detail::make_gateway(executor, std::move(due_provider), config.time_offset);
    if (config.persona) {
        const auto bound = state->bind_persona(principal.tenant_id, std::move(*config.persona));
        if (!bound)
            return bound.error();
    }
    state->tools = std::move(config.tools);
    if (state->tools)
        state->environment = config.environment;
    const auto session = config.session;
    if (auto initialized =
            state->initialize(executor, root, principal, session, config.environment);
        !initialized)
        return initialized.error();
    auto &coordinator = *state->coordinator;
    const auto runtime_id = state->runtime_id;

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
              ManagedCommitmentBinding{route, session, root, state->checkpoints,
                                       std::move(config.environment), *state->due_gateway});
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

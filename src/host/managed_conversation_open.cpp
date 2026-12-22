#include "dialog_social.hpp"
#include "durable_services.hpp"

#include <mira/artifact_store.hpp>
#include <mira/interaction_coordinator.hpp>
#include <mira/model_gateway.hpp>
#include <mira/model_provider.hpp>
#include <mira/sqlite_conversation_index.hpp>
#include <mira/state_store.hpp>
#include <mira/tool_catalog.hpp>
#include <mira/turn_engine.hpp>

#include <kairo/executor.hpp>

#include <algorithm>
#include <fstream>
#include <set>

namespace mira {
namespace {
using namespace std::chrono_literals;

Error binding_error(ErrorCode code, const char *message) {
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

Result<std::shared_ptr<BuiltinToolRegistry>>
TurnEngine::project_tools(ManagedToolBinding::Catalog local, ManagedToolBinding::Catalog shared,
                          const EnvironmentCapabilities &environment, ToolGrant grant) {
    if (shared && local) {
        auto combined = shared->combine(*local);
        if (!combined)
            return combined.error();
        local = std::move(combined).value();
    } else if (shared) {
        local = std::move(shared);
    }
    if (!local)
        return binding_error(ErrorCode::InvalidArgument, "missing tool catalog");
    return local->view(environment, std::move(grant));
}

Result<std::shared_ptr<BuiltinToolRegistry>>
TurnEngine::turn_tools(const ConversationRoute &route, const OperationContext &context) const {
    if (!owned_ || !owned_->tools)
        return std::make_shared<BuiltinToolRegistry>();
    const auto &source = owned_->tools->catalog;
    ManagedToolBinding::Catalog catalog;
    if (auto *shared = std::get_if<ManagedToolBinding::Catalog>(&source)) {
        catalog = *shared;
    } else {
        // The turn probe also checks live route authorization and task/session epochs.
        const auto admitted = [&]() -> Result<void> {
            if (context.cancelled_or_expired(Timestamp::now()))
                return binding_error(context.cancelled() ? ErrorCode::Cancelled
                                                         : ErrorCode::DeadlineExceeded,
                                     "task tool admission interrupted");
            return {};
        };
        if (auto ready = admitted(); !ready)
            return ready.error();
        try {
            auto made = std::get<ManagedToolBinding::Factory>(source)(route, context);
            if (!made)
                return made.error();
            catalog = std::move(made).value();
        } catch (...) {
            return binding_error(ErrorCode::Internal, "task tool factory failed");
        }
        if (auto ready = admitted(); !ready)
            return ready.error();
    }
    return project_tools(
        std::move(catalog), {}, owned_->environment->capabilities(),
        [this, route](std::string_view module, const ModuleToolSpec &tool, const JsonValue *args) {
            return authorized(route) && owned_->tools->authorize(route, module, tool, args);
        });
}

namespace host_detail {
namespace {
std::filesystem::path session_path(const std::filesystem::path &root,
                                   const PrincipalContext &owner) {
    return root / ("session-" + owner.tenant_id.to_string() + "-" + owner.user_id.to_string());
}
} // namespace

Result<SessionId> conversation_session(const std::filesystem::path &root,
                                       const PrincipalContext &owner, bool require_existing) {
    const auto path = session_path(root, owner);
    std::error_code error;
    if (std::filesystem::exists(path, error)) {
        std::ifstream input(path);
        std::string value;
        input.width(34);
        input >> value;
        const auto id = SessionId::parse(value);
        if (!id || id->is_nil() || !(input >> std::ws).eof() || input.bad())
            return binding_error(ErrorCode::DataLoss, "invalid stored conversation identity");
        return *id;
    }
    if (error)
        return binding_error(ErrorCode::Unavailable, "cannot check conversation identity");
    if (require_existing)
        return binding_error(ErrorCode::NotFound, "no current conversation to erase");
    const auto id = SessionId::generate();
    std::ofstream output(path);
    output << id.to_string() << '\n';
    output.close();
    if (!output.good())
        return binding_error(ErrorCode::Unavailable, "cannot save conversation identity");
    return id;
}

Result<void> retire_session(const std::filesystem::path &root, const PrincipalContext &owner,
                            SessionId erased) {
    const auto current = conversation_session(root, owner, true);
    if (!current && current.error().code != ErrorCode::NotFound)
        return current.error();
    if (current && current.value() == erased) {
        std::error_code error;
        if (!std::filesystem::remove(session_path(root, owner), error))
            return binding_error(ErrorCode::Unavailable, "cannot retire erased conversation");
    }
    return {};
}

Result<void> DurableServices::initialize(kairo::Executor &executor,
                                         const std::filesystem::path &root,
                                         const std::shared_ptr<IEnvironment> &environment,
                                         bool dispatch_only) {

    events = std::make_shared<FileEventStore>(root / "events");
    const auto recovered = events->recover({});
    if (!recovered)
        return recovered.error();
    if (recovered.value().status != RecoveryStatus::Clean)
        return binding_error(ErrorCode::DataLoss, "event store recovery requires attention");
    auto opened_checkpoints =
        SqliteCheckpointStore::open(executor, {.path = root / "checkpoints.db"});
    if (!opened_checkpoints)
        return opened_checkpoints.error();
    checkpoints = std::move(opened_checkpoints).value();
    MemoryAgentConfig memory_config;
    memory_config.artifacts = std::make_shared<FileArtifactStore>(root / "artifacts");
    if (!dispatch_only) {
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
        SqliteConversationIndexOptions index_options;
        index_options.max_source_bytes = EventSliceQuery::max_byte_limit;
        index_options.path = root / "conversation.db";
        auto opened_index = SqliteConversationIndex::open(executor, index_options);
        if (!opened_index)
            return opened_index.error();
        index = std::move(opened_index).value();
        memory_config.conversation_index = index;
        memory_config.durable_record_pages = true;
        memory_config.max_source_bytes = EventSliceQuery::max_byte_limit;
        memory_config.recall_groups = {{{MemoryKind::Episode}, 4, 4096},
                                       {{MemoryKind::EnvironmentFact}, 4, 4096}};
        service = std::make_shared<MemoryAgentService>(executor, memory, events, runtime_id,
                                                       MemoryAgentProcessor{}, memory_config);
    }

    if (auto initialized = runtime.initialize(); !initialized)
        return initialized.error();
    CoordinatorConfig config;
    config.archive_settled_turns = !dispatch_only;
    // Recovery must also open artifacts recorded under a previous, larger model.
    config.max_recovery_artifact_bytes = EventSliceQuery::max_byte_limit;
    coordinator = std::make_unique<InteractionCoordinator>(config, runtime, executor);

    coordinator->set_event_store(events, runtime_id);
    coordinator->set_recovery_stores(memory_config.artifacts, checkpoints);
    if (service) {
        if (auto bound = coordinator->set_memory_service(service); !bound)
            return bound.error();
    }
    if (environment) {
        for (const auto &binding : bindings) {
            const auto &principal = binding.route.principal;
            for (const auto session : {binding.session, binding.dispatch}) {
                if (session.is_nil())
                    continue;
                const auto opened = runtime.open_session(
                    environment, {.principal = principal, .stable_id = session});
                if (!opened)
                    return opened.error();
                const auto outcome = opened.value().command.outcome(10s);
                if (!outcome)
                    return outcome.error();
                if (outcome.value().status != SettlementStatus::Applied)
                    return outcome.value().error.value_or(binding_error(
                        ErrorCode::Unavailable, "runtime did not open the conversation session"));
            }
        }
        if (!dispatch_only)
            coordinator->set_new_task_session_provider(
                [this](const PrincipalContext &who) -> std::optional<SessionId> {
                    for (const auto &binding : bindings) {
                        const auto &principal = binding.route.principal;
                        if (who.tenant_id == principal.tenant_id &&
                            who.user_id == principal.user_id)
                            return binding.session;
                    }
                    return std::nullopt;
                });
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
        capture(binding_error(ErrorCode::Unavailable, "managed runtime did not shut down cleanly"));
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
    for (auto &binding : bindings)
        if (binding.due_gateway)
            binding.due_gateway->set_persona_supplier(supplier);
    return {};
}
} // namespace host_detail

Result<void> TurnEngine::close_owned_services() {
    if (!owned_)
        return {};
    const auto result = owned_->close();
    history_index_.reset();
    social_.reset();
    events_.reset();
    channel_ = {};
    owned_.reset();
    return result;
}

Result<std::unique_ptr<TurnEngine>> TurnEngine::open(TurnEngineConfig config,
                                                     ConversationChannel channel) {
    return open_owned(std::move(config), std::move(channel), false);
}

Result<std::unique_ptr<TurnEngine>> TurnEngine::open_follow_ups(TurnEngineConfig config,
                                                                ConversationChannel channel) {
    // Dispatch has no inbox and therefore cannot bind persona or intake-only state,
    // but its admitted task must use the same authorized tool catalog as an ordinary
    // task.  Tool projection remains per-task and is still gated by the route and
    // OperationContext in turn_tools().
    if (config.persona)
        return binding_error(ErrorCode::InvalidArgument,
                             "dispatch cannot bind persona");
    return open_owned(std::move(config), std::move(channel), true);
}

Result<std::unique_ptr<TurnEngine>> TurnEngine::open_owned(TurnEngineConfig config,
                                                           ConversationChannel channel,
                                                           bool dispatch_only) try {
    if (config.agent_id.is_nil() || config.routes.empty() || config.data_directory.empty() ||
        !dialog_social::valid_reporter(config.reporter) || !config.environment ||
        !config.create_model || !channel.authorize || !channel.send)
        return binding_error(ErrorCode::InvalidArgument,
                             "invalid durable conversation configuration");
    const auto tenant = config.routes.front().principal.tenant_id;
    std::set<UserId> users;
    for (const auto &route : config.routes) {
        const auto &principal = route.principal;
        if (tenant.is_nil() || principal.tenant_id != tenant || principal.user_id.is_nil() ||
            principal.host_id.is_nil() || !users.insert(principal.user_id).second ||
            route.channel.empty() || route.channel.size() > 128 || route.destination.empty() ||
            route.destination.size() > 1024)
            return binding_error(ErrorCode::InvalidArgument,
                                 "invalid or ambiguous conversation route");
    }
    if (!config.executor.get_completion_status().is_running)
        return binding_error(ErrorCode::InvalidState, "conversation executor is not running");
    std::error_code directory_error;
    if (!std::filesystem::is_directory(config.data_directory, directory_error))
        return binding_error(ErrorCode::InvalidArgument,
                             "durable conversation needs an existing private directory");

    if (config.tools) {
        const auto &source = config.tools->catalog;
        if (!config.tools->authorize || source.valueless_by_exception())
            return binding_error(ErrorCode::InvalidArgument, "incomplete external tool binding");
        if (const auto *catalog = std::get_if<ManagedToolBinding::Catalog>(&source)) {
            if (!*catalog)
                return binding_error(ErrorCode::InvalidArgument, "missing tool catalog");
        } else if (!std::get<ManagedToolBinding::Factory>(source))
            return binding_error(ErrorCode::InvalidArgument, "missing task tool factory");
    }
    auto provider = config.create_model();
    if (!provider)
        return provider.error();
    if (!provider.value())
        return binding_error(ErrorCode::InvalidArgument, "conversation model provider is missing");
    if (const auto valid = provider.value()->profile().validate(); !valid)
        return valid.error();
    const auto profile = provider.value()->profile().id;
    auto state = std::make_shared<OwnedServices>();
    auto &executor = config.executor;
    const auto &root = config.data_directory;
    std::set<IModelProvider *> providers;
    if (!dispatch_only) {
        providers.insert(provider.value().get());
        state->gateway = host_detail::make_gateway(executor, provider.value(), config.time_offset);
    }
    for (auto &route : config.routes) {
        auto model = dispatch_only && state->bindings.empty() ? provider : config.create_model();
        if (!model)
            return model.error();
        auto due = std::move(model).value();
        if (!due || !providers.insert(due.get()).second || due->profile().id != profile)
            return binding_error(
                ErrorCode::InvalidArgument,
                "dispatch needs an independent provider for the conversation profile");
        if (const auto valid = due->profile().validate(); !valid)
            return valid.error();

        auto session = dispatch_only ? Result<SessionId>{SessionId{}}
                                     : host_detail::conversation_session(root, route.principal);
        if (!session)
            return session.error();
        state->bindings.push_back(
            {std::move(route), session.value(), SessionId::generate(),
             host_detail::make_gateway(executor, std::move(due), config.time_offset)});
    }
    if (config.persona) {
        const auto bound = state->bind_persona(tenant, std::move(*config.persona));
        if (!bound)
            return bound.error();
    }
    state->tools = std::move(config.tools);
    state->environment = std::move(config.environment);
    if (auto initialized = state->initialize(executor, root, state->environment, dispatch_only);
        !initialized)
        return initialized.error();
    auto &coordinator = *state->coordinator;
    const auto runtime_id = state->runtime_id;

    channel.authorize =
        [state, authorize = std::move(channel.authorize)](const ConversationRoute &candidate) {
            return std::ranges::any_of(
                       state->bindings,
                       [&](const auto &bound) { return same_route(candidate, bound.route); }) &&
                   authorize(candidate);
        };
    auto &gateway = dispatch_only ? *state->bindings.front().due_gateway : *state->gateway;
    TurnEngineServices services{executor,        state->runtime, coordinator,
                                gateway,         state->events,  runtime_id,
                                config.agent_id, profile,        state->index};
    if (!dispatch_only)
        services.social.emplace(*state->social, *state->memory, std::move(config.reporter),
                                config.time_offset);
    auto conversation = start(std::move(services), std::move(channel));
    if (!conversation)
        return conversation.error();
    conversation.value()->dispatch_only_ = dispatch_only;
    conversation.value()->owned_ = std::move(state);
    if (auto started = conversation.value()->start_commitments(root); !started)
        return started.error();
    return conversation;
} catch (const kairo::CapacityExhaustedException &) {
    return binding_error(ErrorCode::ResourceExhausted,
                         "executor rejected conversation startup work");
} catch (const kairo::ExecutorStopping &) {
    return binding_error(ErrorCode::Unavailable,
                         "executor is stopping during conversation startup");
} catch (...) {
    return binding_error(ErrorCode::Unavailable, "durable conversation could not start");
}

} // namespace mira

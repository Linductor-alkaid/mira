#include "service_storage.hpp"

#include <kairo/executor.hpp>
#include <mira/context_retrieval.hpp>
#include <mira/sqlite_commitment_service.hpp>
#include <mira/tool_catalog.hpp>

#include <algorithm>

namespace mira {
Error service_error(ErrorCode code, std::string message) {
    Error error;
    error.code = code;
    error.domain = "mira.service";
    error.safe_message = std::move(message);
    return error;
}

Result<ServiceStorage> ServiceStorage::open(const ServiceConfig &config) {
    if (config.data_directory.empty() || config.agent_id.is_nil() || !config.memory_bytes)
        return service_error(
            ErrorCode::InvalidArgument,
            "service storage requires a directory, agent ID and a positive memory limit");
    const auto status = config.executor.get_completion_status();
    if (!status.is_initialized || !status.is_running)
        return service_error(ErrorCode::InvalidState,
                             "service storage requires a running Executor");

    const auto root = config.data_directory / config.agent_id.to_string();
    SqliteMemoryStoreOptions memory_options;
    memory_options.path = root / "memory.db";
    memory_options.max_storage_bytes = config.memory_bytes;
    if (auto valid = memory_options.validate(); !valid)
        return valid.error();
    std::error_code ec;
    std::filesystem::create_directories(root, ec);
    if (ec)
        return service_error(ErrorCode::Unavailable, "cannot create service storage directory");

    // Take the existing exclusive SQLite owner before recovering any shared file.
    SqliteGoalStoreOptions goal_options;
    goal_options.path = root / "goals.db";
    auto goals = SqliteGoalStore::open(config.executor, std::move(goal_options));
    if (!goals)
        return goals.error();
    auto artifacts = std::make_shared<FileArtifactStore>(root / "artifacts");
    if (auto ready = artifacts->recover_for_write(); !ready)
        return ready.error();
    // Recover the event log before opening memory: retention owns the lifetime
    // of provenance payloads and needs the same event store during a sweep.
    auto events = std::make_shared<FileEventStore>(root / "events", 0, config.memory_bytes);
    // flush also recovers the log and rejects a read-only recovery result.
    if (auto ready = events->flush(Durability::ProcessCrash); !ready)
        return ready.error();
    memory_options.capacity_report =
        [events, runtime = RuntimeId{config.agent_id}](const SqliteMemoryCapacitySnapshot &files,
                                                       std::size_t purged,
                                                       std::string_view reason) -> Result<void> {
        const auto partition = context_asset_id_from_seed("mira.memory.capacity.v1");
        const auto bytes = [](std::uint64_t n) { return static_cast<std::int64_t>(n); };
        const auto data =
            to_json_string(JsonValue::Object{{"database", bytes(files.database_bytes)},
                                             {"wal", bytes(files.wal_bytes)},
                                             {"shm", bytes(files.shm_bytes)},
                                             {"journal", bytes(files.journal_bytes)},
                                             {"bytes", bytes(files.file_bytes)},
                                             {"peak", bytes(files.peak_admitted_file_bytes)},
                                             {"limit", bytes(files.limit_bytes)},
                                             {"target", bytes(files.limit_bytes * 7 / 10)},
                                             {"purged", purged},
                                             {"blocked", !reason.empty()},
                                             {"reason", std::string(reason)}});
        auto receipt =
            events->append({EventId::generate(),
                            runtime,
                            SessionId{partition.value},
                            {},
                            {"MiraMemoryCapacityMeasured", data, EventClass::Diagnostic}});
        if (!receipt)
            return receipt.error();
        return {};
    };
    auto fence = std::make_shared<InputRevisitFence>();
    memory_options.erase_event_payloads =
        [events, artifacts, fence](std::span<const EventId> ids, const MemoryEventCleanup &cleanup) {
            return erase_memory_payloads(*events, *artifacts, ids, *fence, cleanup);
        };
    memory_options.can_reclaim = [events](MemoryId record, std::span<const EventId> sources,
                                          const std::function<bool()> &stop) {
        return publication_reclaimable(*events, record, sources, stop);
    };
    memory_options.withdrawal_sources =
        [events, runtime = RuntimeId{config.agent_id}](const MemoryRecord &record) {
            return withdrawal_sources(*events, runtime, record);
        };
    memory_options.validate_source = [events, artifacts](EventId id) {
        return validate_memory_source(*events, *artifacts, id);
    };
    auto memory =
        SqliteMemoryStore::open(config.executor, std::move(memory_options), artifacts.get());
    if (!memory)
        return memory.error();
    std::shared_ptr<SqliteMemoryStore> store = std::move(memory).value();
    SqliteSocialDirectoryOptions social_options;
    social_options.path = root / "social.db";
    auto social = SqliteSocialDirectory::open(config.executor, std::move(social_options), store);
    if (!social)
        return social.error();

    // These are storage scopes, not a route, authenticated person or grant.
    PrincipalContext principal;
    principal.tenant_id = TenantId{config.agent_id};
    principal.user_id = UserId{config.agent_id};
    principal.identity_version = 1;
    return ServiceStorage{RuntimeId{config.agent_id}, std::move(principal),
                          std::move(goals).value(),   std::move(artifacts),
                          std::move(store),           std::move(events),
                          std::move(social).value(), std::move(fence)};
}

TaskAgentRuntimeConfig ServiceStorage::task_config() const {
    TaskAgentRuntimeConfig config;
    config.events = events;
    config.artifacts = artifacts;
    return config;
}

Result<void> ServiceStorage::close() {
    if (!intake)
        return {};
    const std::lock_guard lock(*intake);
    if (!goals)
        return {};
    if (auto flushed = events->flush(Durability::ProcessCrash); !flushed)
        return flushed.error();
    if (auto closed = social->close(); !closed)
        return closed.error();
    if (auto closed = memory->close(); !closed)
        return closed.error();
    if (auto closed = goals->close(); !closed)
        return closed.error();
    // StoreChannel::close drains the worker; the stores own the SQLite handles.
    events.reset();
    social.reset();
    memory.reset();
    artifacts.reset();
    goals.reset();
    return {};
}

std::string route_digest(const HostRoute &route) {
    return digest_string(
               to_json_string(JsonValue::Array{route.source, route.channel, route.destination}))
        .to_string();
}

constexpr auto lookup_wait = std::chrono::seconds(5);

namespace {
DeliveryState lookup_publication(const HostChannel &channel, const HostRoute &route,
                                 OperationId operation, const HostWait &wait) {
    const auto stopped = [&] {
        return std::chrono::steady_clock::now() >= wait.deadline ||
               (wait.stop_requested && wait.stop_requested());
    };
    try {
        if (channel.lookup && channel.authorized && !stopped() &&
            channel.authorized(route, HostAccess::Inspect) && !stopped())
            return channel.lookup(route, operation, wait);
    } catch (...) {
        // Losing access to a receipt says nothing about the original delivery.
    }
    return DeliveryState::Uncertain;
}

Result<void> reconcile_publications(const ServiceConfig &config, const ServiceStorage &storage,
                                    PendingWork &work) {
    if (work.publications.empty() || !config.channel.lookup || !config.channel.authorized)
        return {};
    std::map<std::string, const HostRoute *> routes;
    for (const auto &route : config.routes)
        routes.emplace(route_digest(route), &route);
    // One cooperative wait for the entire reopen, not a fresh timeout per operation.
    const HostWait wait{
        std::chrono::steady_clock::now() + lookup_wait,
        [&executor = config.executor] { return !executor.get_completion_status().is_running; }};
    for (const auto &[operation, publication] : work.publications) {
        if (std::chrono::steady_clock::now() >= wait.deadline || wait.stop_requested())
            break;
        const auto target = routes.find(publication.route_digest);
        if (target == routes.end())
            continue;
        const auto state = lookup_publication(config.channel, *target->second, operation, wait);
        if (state != DeliveryState::Delivered && state != DeliveryState::NotSent)
            continue;
        const JsonValue detail{JsonValue::Object{
            {"operation_id", operation.to_string()},
            {"state", state == DeliveryState::Delivered ? "delivered" : "not_sent"}}};
        auto recorded = storage.events->append(
            {EventId::generate(),
             storage.runtime_id,
             agent_role_session(storage.runtime_id),
             publication.task,
             {"MiraExternalPublicationResolved", to_json_string(detail), EventClass::Critical}});
        if (!recorded)
            return recorded.error();
        work.resolve(publication, state == DeliveryState::Delivered);
        work.unrecorded_publications.insert(recorded.value().event_id);
    }
    return {};
}

ExternalPublisher channel_publisher(const ServiceConfig &config, const ServiceStorage &storage,
                                    const std::map<GoalVersion, GoalDelivery> &history) {
    if (config.routes.empty() || !config.channel.authorized || !config.channel.send)
        return {};
    // The outward role is serial. Rebuild its final-delivery index from the journal on open.
    auto deliveries = std::make_shared<std::map<GoalVersion, GoalDelivery>>(history);
    auto goals = SqliteCommitmentService::for_deployment(*storage.goals)(storage.principal);
    return [routes = config.routes, channel = config.channel, log = storage.events, deliveries,
            goals, order = storage.order, store = storage.artifacts,
            runtime = storage.runtime_id](const ExternalPublicationRequest &request,
                                          const OperationContext &context) -> Result<JsonValue> {
        if (request.goal) {
            auto found = deliveries->find(*request.goal);
            if (found != deliveries->end()) {
                const auto &prior = found->second;
                if (!prior.delivered)
                    return service_error(ErrorCode::ExecutionUncertain,
                                         "unresolved original delivery: " +
                                             prior.operation.to_string());
                return service_error(ErrorCode::AlreadyExists,
                                     "already delivered: " + prior.operation.to_string());
            }
        }
        const HostRoute *target = nullptr;
        for (const auto &route : routes) {
            if (route.destination != request.destination || route.source.empty() ||
                route.channel.empty() ||
                (!request.source.empty() && route.source != request.source) ||
                (!request.channel.empty() && route.channel != request.channel))
                continue;
            if (target && *target != route)
                return service_error(ErrorCode::InvalidArgument,
                                     "ambiguous destination; specify source and channel");
            target = &route;
        }
        if (!target)
            return service_error(ErrorCode::NotFound, "publication route not found");

        // The single outward loop dispatches serially. A preparation left behind
        // without a ToolExecuted receipt is NOT evidence that sending is safe.
        const EventId id{context.operation.value};
        auto previous = log->find(id);
        if (!previous)
            return previous.error();
        if (previous.value())
            return service_error(ErrorCode::ExecutionUncertain, "publication already attempted");
        // Equal texts sent separately must not share an erasure tombstone.
        const JsonValue original{JsonValue::Object{{"operation_id", context.operation.to_string()},
                                                   {"source", target->source},
                                                   {"channel", target->channel},
                                                   {"destination", target->destination},
                                                   {"content", request.content}}};
        auto body = store_original(*store, to_json_string(original));
        if (!body)
            return body.error();
        JsonValue::Object fields{{"operation_id", context.operation.to_string()},
                                 {"body", json_artifact_reference(body.value())},
                                 {"route_digest", route_digest(*target)},
                                 {"content_digest", digest_string(request.content).to_string()}};
        if (request.goal)
            request.goal->append_to(fields);
        const JsonValue detail{std::move(fields)};
        auto prepared = log->append(
            {id,
             runtime,
             agent_role_session(runtime),
             context.task,
             {"MiraExternalPublicationPrepared", to_json_string(detail), EventClass::Critical}});
        if (!prepared)
            return prepared.error();
        try {
            if (!channel.authorized(*target, HostAccess::Send))
                return service_error(ErrorCode::PermissionDenied, "publication not authorized");
        } catch (...) {
            return service_error(ErrorCode::Unavailable, "publication authorization failed");
        }
        if (context.cancelled())
            return service_error(ErrorCode::Cancelled, "publication cancelled before send");
        if (context.expired(Timestamp::now()))
            return service_error(ErrorCode::DeadlineExceeded, "publication expired before send");

        bool attempted = false, committed = false;
        const PublicationHandoff handoff = [&] {
            if (std::exchange(attempted, true) || context.cancelled() ||
                context.expired(Timestamp::now()) || !channel.authorized(*target, HostAccess::Send))
                return false;
            // Recheck at the adapter's actual handoff, not when the tool was selected.
            // The goal read orders the handoff against durable adjustments/cancellation.
            if (request.goal) {
                auto current = goals->current(*request.goal, context);
                if (!current || !current.value())
                    return false;
            }
            const std::lock_guard guard(order->mutex);
            for (const auto &[digest, source] : order->unseen)
                if (source == target->source || order->active_sources.contains(source))
                    return false;
            committed = true;
            return true;
        };
        DeliveryState state;
        try {
            state = channel.send(*target, request.content, context, handoff);
        } catch (...) {
            state = committed ? DeliveryState::Uncertain : DeliveryState::NotSent;
        }
        if (!committed)
            return service_error(
                ErrorCode::Unavailable,
                "publication not handed off; review current inputs and permission");
        if (state == DeliveryState::Unknown || state == DeliveryState::Uncertain) {
            const auto until = std::chrono::steady_clock::now() + lookup_wait;
            state = lookup_publication(channel, *target, context.operation,
                                       {std::min(until, context.deadline.value_or(until)),
                                        context.cancellation_requested});
        }
        if (request.goal && state != DeliveryState::NotSent)
            deliveries->emplace(*request.goal,
                                GoalDelivery{context.operation, state == DeliveryState::Delivered});
        if (state == DeliveryState::Delivered)
            return JsonValue{JsonValue::Object{{"state", "delivered"},
                                               {"operation_id", context.operation.to_string()}}};
        if (state == DeliveryState::NotSent)
            return service_error(ErrorCode::Unavailable, "publication not sent");
        return service_error(ErrorCode::ExecutionUncertain, "publication delivery unconfirmed");
    };
}

Result<AgentModel> open_model(const ModelEntry &entry) {
    if (entry.key.empty() || !entry.create)
        return service_error(ErrorCode::InvalidArgument, "service requires a named model factory");
    auto factory = std::make_shared<const ModelProviderFactory>(entry.create);
    ModelProviderFactory create = [factory]() -> Result<std::shared_ptr<IModelProvider>> {
        try {
            auto provider = (*factory)();
            if (!provider)
                return provider.error();
            if (!provider.value() || provider.value().use_count() != 1)
                return service_error(ErrorCode::InvalidArgument,
                                     "model factory must return a fresh provider");
            return provider;
        } catch (...) {
            return service_error(ErrorCode::Unavailable, "model factory failed");
        }
    };
    auto initial = create();
    if (!initial)
        return initial.error();
    auto profile = std::make_shared<const ModelProfile>(initial.value()->profile());
    if (auto valid = profile->validate(); !valid)
        return valid.error();
    return AgentModel{entry.key, entry.description, std::move(profile), std::move(create)};
}
} // namespace

Result<ServiceAgents> ServiceAgents::assemble(const ServiceConfig &config,
                                              ServiceStorage &storage) {
    std::vector<AgentModel> catalog;
    for (const auto &entry : config.models) {
        auto model = open_model(entry);
        if (!model)
            return model.error();
        for (const auto &other : catalog)
            if (other.key == entry.key || other.profile->id == model.value().profile->id)
                return service_error(ErrorCode::InvalidArgument,
                                     "duplicate model key or profile ID");
        catalog.push_back(std::move(model).value());
    }
    const auto bind = [&](const AgentModelConfig &setting,
                          AgentRole role) -> Result<std::shared_ptr<AgentModels>> {
        RouteQuery needs;
        needs.needs_tools = role != AgentRole::Memory;
        needs.required_tools = needs.needs_tools ? 1 : 0;
        needs.needs_strict_schema = role == AgentRole::Memory || role == AgentRole::Task;
        std::vector<AgentModel> choices;
        std::vector<std::string> keys{setting.initial};
        if (setting.autonomous_selection || role == AgentRole::Task)
            keys.insert(keys.end(), setting.candidates.begin(), setting.candidates.end());
        for (const auto &key : keys) {
            if (std::ranges::find(choices, key, &AgentModel::key) != choices.end())
                continue;
            const auto found = std::ranges::find(catalog, key, &AgentModel::key);
            if (found == catalog.end())
                return service_error(ErrorCode::InvalidArgument,
                                     "role references an unknown model");
            if (auto missing = profile_mismatches(*found->profile, needs); !missing.empty())
                return service_error(ErrorCode::UnsupportedCapability, missing.front());
            choices.push_back(*found);
        }
        return std::make_shared<AgentModels>(std::move(choices), setting.autonomous_selection);
    };
    auto outward = bind(config.outward, AgentRole::Outward);
    if (!outward)
        return outward.error();
    auto decision = bind(config.decision, AgentRole::Decision);
    if (!decision)
        return decision.error();
    auto task = bind(config.task, AgentRole::Task);
    if (!task)
        return task.error();
    auto memory = bind(config.memory, AgentRole::Memory);
    if (!memory)
        return memory.error();
    for (auto [role, models] : {std::pair{AgentRole::Outward, outward.value()},
                                std::pair{AgentRole::Decision, decision.value()},
                                std::pair{AgentRole::Memory, memory.value()}}) {
        if (auto ready = models->restore(storage.events, storage.runtime_id, agent_role_name(role));
            !ready)
            return ready.error();
    }
    auto tools = std::make_shared<BuiltinToolRegistry>();
    ExternalToolNames names;
    for (const auto &tool : config.tools) {
        if (!tool.invoke || !names.insert(tool.name))
            return service_error(ErrorCode::InvalidArgument,
                                 "missing host handler or reserved tool name");
        BuiltinToolSpec spec;
        spec.wire_name = tool.name;
        spec.description = tool.description;
        spec.parameters_schema = tool.parameters;
        spec.has_side_effects = tool.has_side_effects;
        if (auto registered = tools->register_tool(std::move(spec), tool.invoke); !registered)
            return registered.error();
    }
    auto work = storage.pending_work();
    if (!work)
        return work.error();
    if (auto checked = reconcile_publications(config, storage, work.value()); !checked)
        return checked.error();
    if (auto saved = remember_publications(*storage.events, *storage.artifacts, *storage.memory,
                                           work.value().unrecorded_publications);
        !saved)
        return saved.error();
    ServiceAgents agents{storage.role_config(), storage.task_config(), storage.memory_config(),
                         std::move(work.value().inputs)};
    for (const auto &[name, zone] : config.time_zones) {
        GoalCalendarRule rule{
            name, zone.rules_version, zone.valid_from, zone.valid_until, zone.initial_offset, {}};
        for (const auto &change : zone.transitions)
            rule.transitions.push_back({change.at, change.offset});
        if (validate_goal_calendar(rule))
            agents.roles.time_zones.emplace(name, std::move(rule));
    }
    auto &loop = agents.roles.loop;
    loop.memory_time_window = config.memory_time_window;
    loop.memory_time_scan_interval = config.memory_time_scan_interval;
    loop.outward = std::move(outward).value();
    agents.roles.prior_tasks = std::move(work.value().prior_tasks);
    agents.roles.deliveries = std::move(work.value().deliveries);
    loop.external_publisher = channel_publisher(config, storage, agents.roles.deliveries);
    if (loop.external_publisher) {
        for (const auto &input : agents.unstarted) {
            const auto id = EventId::parse(input.input_id);
            auto raw = loop.read_input(*id);
            if (!raw)
                return raw.error();
            const auto size = raw.value().size();
            auto original =
                parse_json(raw.value(), {.max_document_bytes = size, .max_string_bytes = size});
            const auto *ref = original ? original.value().find("input") : nullptr;
            const auto *source = ref ? ref->find("source") : nullptr;
            if (!source || !source->as_string())
                return service_error(ErrorCode::DataLoss, "invalid pending input source");
            storage.order->unseen.emplace(digest_string(raw.value()).to_string(),
                                          *source->as_string());
        }
        loop.conversation.input_injected = [order = storage.order](const std::string &digest) {
            const std::lock_guard guard(order->mutex);
            if (auto entry = order->unseen.extract(digest); !entry.empty())
                order->active_sources.insert(std::move(entry.mapped()));
        };
    }
    loop.outward_settled = [order = storage.order, changed = config.changed, log = storage.events,
                            store = storage.artifacts, memory = storage.memory](
                               const std::vector<EventId> &receipts) -> Result<void> {
        {
            const std::lock_guard guard(order->mutex);
            order->active_sources.clear();
        }
        if (changed)
            try {
                changed();
            } catch (...) { /* Hints never invalidate settlement. */
            }
        return remember_publications(*log, *store, *memory, receipts);
    };
    loop.decision = std::move(decision).value();
    agents.tasks.models = std::move(task).value();
    loop.tools = agents.tasks.tools = std::move(tools);
    loop.basic_tools = agents.tasks.basic_tools = config.basic_tools;
    agents.memory.model.emplace().models = std::move(memory).value();
    return agents;
}

Result<void> ServiceAgents::configure(MiraRuntime &runtime) && {
    if (auto ready = runtime.configure_memory_agent_service(std::move(memory)); !ready)
        return ready.error();
    if (auto ready = runtime.configure_task_agent_runtime(std::move(tasks)); !ready)
        return ready.error();
    if (auto ready = runtime.configure_agent_role_runtime(std::move(roles)); !ready)
        return ready.error();
    for (auto &input : unstarted)
        if (auto offered = runtime.accept_external_agent_message(std::move(input)); !offered)
            return offered.error();
    return {};
}

} // namespace mira

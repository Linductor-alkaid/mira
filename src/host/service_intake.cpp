#include "service_storage.hpp"

#include <mira/sqlite_commitment_service.hpp>

#include <algorithm>
#include <map>

namespace mira {
namespace {
constexpr auto accepted_type = "MiraExternalInputAccepted";

bool complete(const InputReference &input) {
    return !input.input_id.empty() && !input.route.source.empty() && !input.route.channel.empty() &&
           !input.route.destination.empty();
}

JsonValue reference(const InputReference &input) {
    return JsonValue::Object{{"source", input.route.source},
                             {"channel", input.route.channel},
                             {"destination", input.route.destination},
                             {"input_id", input.input_id}};
}

EventId acceptance_id(RuntimeId runtime, const InputReference &input) {
    // Destination is bound by the original, not part of the redelivery key.
    const auto key =
        to_json_string(JsonValue::Array{"mira.intake.v1", runtime.to_string(), input.route.source,
                                        input.route.channel, input.input_id});
    return EventId{context_asset_id_from_seed(key).value};
}

Result<ArtifactDescriptor> intake_reference(const EventEnvelope &event, RuntimeId runtime) {
    const auto data = parse_json(event.payload.data);
    const auto ref = data ? sensitive_json_artifact(data.value()) : std::nullopt;
    if (event.payload.type != accepted_type || event.runtime_id != runtime || !ref)
        return service_error(ErrorCode::DataLoss, "invalid intake record");
    return *ref;
}

Result<void> check_input_access(const ServiceConfig &config, RuntimeId runtime,
                                const InputReference &input, HostAccess access,
                                const HostWait &wait) {
    if (!complete(input))
        return service_error(ErrorCode::InvalidArgument, "incomplete input reference");
    if (std::chrono::steady_clock::now() >= wait.deadline)
        return service_error(ErrorCode::DeadlineExceeded, "intake wait expired");
    try {
        if (wait.stop_requested && wait.stop_requested())
            return service_error(ErrorCode::Cancelled, "intake wait cancelled");
        if (config.agent_id != runtime.value ||
            std::ranges::find(config.routes, input.route) == config.routes.end() ||
            !config.channel.authorized || !config.channel.authorized(input.route, access))
            return service_error(ErrorCode::PermissionDenied, "input route not authorized");
    } catch (...) {
        return service_error(ErrorCode::Unavailable, "intake callback failed");
    }
    return {};
}

// No acceptance event is different from an accepted input whose original cannot be read.
Result<std::optional<ArtifactReader>> find_original(const FileEventStore &log,
                                                    const FileArtifactStore &store,
                                                    RuntimeId runtime, EventId id) {
    auto event = log.find(id);
    if (!event)
        return event.error();
    if (!event.value())
        return std::optional<ArtifactReader>{};
    auto ref = intake_reference(*event.value(), runtime);
    if (!ref)
        return ref.error();
    auto reader = store.open(ref.value());
    if (!reader)
        return reader.error();
    return std::optional{std::move(reader).value()};
}

std::string_view original_text(const ArtifactReader &reader) {
    const auto &bytes = reader.bytes();
    return {reinterpret_cast<const char *>(bytes.data()), bytes.size()};
}

ExternalAgentMessage stored_input(EventId id, const ArtifactDescriptor &original) {
    ExternalAgentMessage message;
    message.input_id = id.to_string();
    message.stored_bytes = original.byte_size;
    return message;
}

// The loop records immediate results; only a later lookup has its own receipt.
std::optional<OperationId> resolved_publication(const EventPayload &payload) {
    if (payload.type != "ToolExecuted" && payload.type != "MiraExternalPublicationResolved")
        return {};
    const auto data = parse_json(payload.data);
    if (!data)
        return {};
    const auto *detail = &data.value();
    if (payload.type == "ToolExecuted") {
        const auto *role = detail->find("agent_role");
        detail = detail->find("detail");
        if (!role || *role != JsonValue{"outward"} || !detail)
            return {};
        const auto *name = detail->find("wire_name");
        const auto *failed = detail->find("failed");
        const auto *uncertain = detail->find("execution_uncertain");
        if (!name || *name != JsonValue{"publish_external"} || !failed || !failed->is_boolean() ||
            (uncertain && uncertain->as_boolean() != false))
            return {};
    } else {
        const auto *state = detail->find("state");
        if (!state || (*state != JsonValue{"delivered"} && *state != JsonValue{"not_sent"}))
            return {};
    }
    const auto *id = detail->find("operation_id");
    return id && id->as_string() ? OperationId::parse(*id->as_string()) : std::nullopt;
}
} // namespace

AgentRoleRuntimeConfig ServiceStorage::role_config() const {
    AgentRoleRuntimeConfig config(events);
    config.commitments = SqliteCommitmentService::for_deployment(*goals);
    config.loop.read_input = [log = events, store = artifacts,
                              runtime = runtime_id](EventId id) -> Result<std::string> {
        auto original = find_original(*log, *store, runtime, id);
        if (!original)
            return original.error();
        if (!original.value())
            return service_error(ErrorCode::NotFound, "external input not found");
        return std::string(original_text(*original.value()));
    };
    return config;
}

Result<PendingWork> ServiceStorage::pending_work() {
    PendingWork work;
    const std::lock_guard lock(*intake);
    struct PendingInput {
        SessionSequence order;
        EventId id;
        ArtifactDescriptor original;
    };
    std::map<std::string, PendingInput> pending;
    // Match the original digest, not the model-facing preview digest.
    EventSliceQuery query;
    query.session_id = agent_role_session(runtime_id);
    query.byte_limit = EventSliceQuery::max_byte_limit;
    for (;;) {
        auto page = events->read_slice(query);
        if (!page)
            return page.error();
        for (const auto &event : page.value().events) {
            const auto &type = event.payload.type;
            if (type == accepted_type) {
                auto ref = intake_reference(event, runtime_id);
                if (!ref)
                    return ref.error();
                pending.emplace(ref.value().digest.to_string(),
                                PendingInput{event.session_sequence, event.event_id, ref.value()});
            } else if (!pending.empty() && type == "RoleMessageInjected" &&
                       event.runtime_id == runtime_id) {
                const auto data = parse_json(event.payload.data);
                const auto *role = data ? data.value().find("agent_role") : nullptr;
                const auto *detail = data ? data.value().find("detail") : nullptr;
                const auto *digest = detail ? detail->find("original_digest") : nullptr;
                if (!digest && detail)
                    digest = detail->find("digest");
                if (!role || !role->is_string() || !digest || !digest->is_string())
                    return service_error(ErrorCode::DataLoss, "invalid role input record");
                if (*role->as_string() == "outward")
                    pending.erase(*digest->as_string());
            } else if (event.runtime_id == runtime_id &&
                       type == "MiraExternalPublicationPrepared") {
                const auto data = parse_json(event.payload.data);
                const auto *route = data ? data.value().find("route_digest") : nullptr;
                const auto *id = data ? data.value().find("operation_id") : nullptr;
                const OperationId operation{event.event_id.value};
                if (!route || !route->as_string() || !id || *id != JsonValue{operation.to_string()})
                    return service_error(ErrorCode::DataLoss, "invalid publication preparation");
                work.publications.emplace(
                    operation, PendingWork::Publication{*route->as_string(), event.task_id});
            } else if (event.runtime_id == runtime_id &&
                       type == "MiraExternalPublicationRemembered") {
                const auto data = parse_json(event.payload.data);
                const auto *id = data ? data.value().find("resolution_event_id") : nullptr;
                const auto receipt =
                    id && id->as_string() ? EventId::parse(*id->as_string()) : std::nullopt;
                if (!receipt || !work.unrecorded_publications.erase(*receipt))
                    return service_error(ErrorCode::DataLoss, "invalid publication memory receipt");
            } else if (event.runtime_id == runtime_id &&
                       type == "MiraExternalPublicationResolved") {
                const auto operation = resolved_publication(event.payload);
                const auto prepared =
                    operation ? work.publications.find(*operation) : work.publications.end();
                if (prepared == work.publications.end() || prepared->second.task != event.task_id)
                    return service_error(ErrorCode::DataLoss, "unmatched publication resolution");
                work.unrecorded_publications.emplace(event.event_id, *operation);
                work.publications.erase(prepared);
            } else if (!work.publications.empty() && event.runtime_id == runtime_id) {
                if (auto resolved = resolved_publication(event.payload))
                    work.publications.erase(*resolved);
            }
        }
        query.after_sequence = page.value().scanned_through;
        if (!page.value().has_more)
            break;
        // Do not chase events appended by running roles during this check.
        query.through_sequence = page.value().snapshot_through;
    }
    std::vector<const PendingInput *> ordered;
    for (const auto &[digest, input] : pending)
        ordered.push_back(&input);
    std::ranges::sort(ordered, {}, &PendingInput::order);
    for (const auto *input : ordered) {
        auto state = artifacts->inspect_commit(input->original);
        if (!state)
            return state.error();
        if (state.value() != FileArtifactCommitState::Committed)
            return service_error(ErrorCode::NotFound, "pending input original is missing");
        work.inputs.push_back(stored_input(input->id, input->original));
    }
    return work;
}

Result<IntakeReceipt> ServiceStorage::inspect(const ServiceConfig &config,
                                              const InputReference &input,
                                              const HostWait &wait) const {
    if (auto allowed = check_input_access(config, runtime_id, input, HostAccess::Inspect, wait);
        !allowed)
        return allowed.error();
    const auto id = acceptance_id(runtime_id, input);
    std::unique_lock lock(*intake, std::defer_lock);
    if (!lock.try_lock_until(wait.deadline) || std::chrono::steady_clock::now() >= wait.deadline)
        return service_error(ErrorCode::DeadlineExceeded, "intake wait expired");
    if (!events)
        return service_error(ErrorCode::InvalidState, "service storage is closed");
    auto original = find_original(*events, *artifacts, runtime_id, id);
    lock.unlock();
    if (!original)
        return IntakeReceipt{input, IntakeState::WriteUncertain, {}, original.error()};
    // Destination is not in the acceptance key. Do not expose another endpoint's receipt.
    if (original.value()) {
        const auto raw = original_text(*original.value());
        auto message =
            parse_json(raw, {.max_document_bytes = raw.size(), .max_string_bytes = raw.size()});
        const auto *bound = message ? message.value().find("input") : nullptr;
        if (!bound)
            return IntakeReceipt{
                input,
                IntakeState::WriteUncertain,
                {},
                service_error(ErrorCode::DataLoss, "missing original input reference")};
        if (*bound == reference(input))
            return IntakeReceipt{input, IntakeState::Accepted, id.value, {}};
    }
    return service_error(ErrorCode::NotFound, "external input not found");
}

IntakeReceipt ServiceStorage::receive(const ServiceConfig &config, MiraRuntime &runtime,
                                      const InboundMessage &message, const HostWait &wait) {
    const auto &input = message.input;
    const auto reject = [&](Error reason, IntakeState state = IntakeState::Rejected) {
        return IntakeReceipt{input, state, {}, std::move(reason)};
    };
    if (message.text.empty() || (message.refers_to && !complete(*message.refers_to)))
        return reject(service_error(ErrorCode::InvalidArgument, "incomplete external input"));
    if (auto allowed = check_input_access(config, runtime_id, input, HostAccess::Receive, wait);
        !allowed)
        return reject(allowed.error());

    const auto id = acceptance_id(runtime_id, input);
    ExternalAgentMessage outward{id.to_string(), message.text, reference(input),
                                 message.refers_to ? reference(*message.refers_to) : JsonValue{}};
    const auto &body = outward.encoded;
    // Serialize only external intake for this deployment. Never hold a role lock
    // while writing the original, or wait here for the model to answer.
    std::unique_lock lock(*intake, std::defer_lock);
    if (!lock.try_lock_until(wait.deadline) || std::chrono::steady_clock::now() >= wait.deadline)
        return reject(service_error(ErrorCode::DeadlineExceeded, "intake wait expired"));
    if (!events)
        return reject(service_error(ErrorCode::InvalidState, "service storage is closed"));
    auto previous = find_original(*events, *artifacts, runtime_id, id);
    if (!previous)
        return reject(previous.error(), IntakeState::WriteUncertain);
    IntakeReceipt receipt{input, IntakeState::Accepted, id.value, {}};
    if (previous.value()) {
        if (original_text(*previous.value()) != body)
            return reject(service_error(ErrorCode::AlreadyExists, "input ID has another original"));
        return receipt;
    }
    if (runtime.state() != RuntimeState::Running || !runtime.agent_role_runtime_configured())
        return reject(service_error(ErrorCode::InvalidState, "service is not accepting inputs"));

    ArtifactWriteSpec spec;
    spec.media_type = "application/json";
    spec.encoding = ArtifactEncoding::Utf8;
    spec.sensitivity = Sensitivity::Sensitive;
    spec.content_schema = {1, 0};
    auto writer = artifacts->begin(spec);
    if (!writer)
        return reject(writer.error());
    if (auto written = writer.value().write(body.data(), body.size()); !written)
        return reject(written.error());
    auto original = artifacts->commit(writer.value());
    if (!original)
        return reject(original.error());
    const EventPayload payload{accepted_type,
                               to_json_string(json_artifact_reference(original.value())),
                               EventClass::Critical};
    auto accepted = events->append({id, runtime_id, agent_role_session(runtime_id), {}, payload});
    if (!accepted)
        return reject(accepted.error(),
                      events->read_only() ? IntakeState::WriteUncertain : IntakeState::Rejected);

    // HostWait governs intake, not work already owned by Mira. A failed offer
    // leaves the accepted original available for reconciliation, never resubmission.
    if (auto offered = runtime.accept_external_agent_message(stored_input(id, original.value()));
        !offered)
        receipt.reason = offered.error();
    return receipt;
}
} // namespace mira

#include "service_storage.hpp"

#include <mira/memory_consolidation.hpp>
#include <mira/social_profile.hpp>
#include <mira/sqlite_commitment_service.hpp>

#include <algorithm>
#include <charconv>
#include <map>

namespace mira {
namespace {
constexpr auto accepted_type = "MiraExternalInputAccepted";
constexpr auto forgotten_input = "mira.input.forgotten";

Result<std::pair<ArtifactRef, std::string>> publication_original(const FileArtifactStore &store,
                                                                 const JsonValue &prepared);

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

Result<void> check_route_access(const ServiceConfig &config, RuntimeId runtime,
                                const HostRoute &route, HostAccess access, const HostWait &wait) {
    if (std::chrono::steady_clock::now() >= wait.deadline)
        return service_error(ErrorCode::DeadlineExceeded, "intake wait expired");
    try {
        if (wait.stop_requested && wait.stop_requested())
            return service_error(ErrorCode::Cancelled, "intake wait cancelled");
        if (config.agent_id != runtime.value ||
            std::ranges::find(config.routes, route) == config.routes.end() ||
            !config.channel.authorized || !config.channel.authorized(route, access))
            return service_error(ErrorCode::PermissionDenied, "input route not authorized");
    } catch (...) {
        return service_error(ErrorCode::Unavailable, "intake callback failed");
    }
    return {};
}

// Only an intentional erasure is a normal gap in history. A missing file or
// an unrelated tombstone must not turn a lost pending input into a settled one.
Result<ArtifactReader> open_original(const FileArtifactStore &store, const ArtifactDescriptor &ref,
                                     std::string_view expected_erasure) {
    auto reader = store.open(ref);
    if (!reader && reader.error().code == ErrorCode::NotFound) {
        std::string reason;
        auto state = store.inspect_commit(ref, expected_erasure.empty() ? nullptr : &reason);
        if (!state)
            return state.error();
        if (state.value() != FileArtifactCommitState::Erased || reason != expected_erasure)
            return service_error(ErrorCode::DataLoss, "missing message original");
    }
    return reader;
}

Result<std::optional<ArtifactDescriptor>> find_receipt(const FileEventStore &log, RuntimeId runtime,
                                                       EventId id) {
    auto event = log.find(id);
    if (!event)
        return event.error();
    if (!event.value())
        return std::optional<ArtifactDescriptor>{};
    auto ref = intake_reference(*event.value(), runtime);
    if (!ref)
        return ref.error();
    return std::optional{ref.value()};
}

Result<std::optional<ArtifactReader>> find_original(const FileEventStore &log,
                                                    const FileArtifactStore &store,
                                                    RuntimeId runtime, EventId id) {
    auto ref = find_receipt(log, runtime, id);
    if (!ref)
        return ref.error();
    if (!ref.value())
        return std::optional<ArtifactReader>{};
    auto reader = open_original(store, *ref.value(), forgotten_input);
    if (!reader && reader.error().code == ErrorCode::NotFound)
        return std::optional<ArtifactReader>{};
    if (!reader)
        return reader.error();
    return std::optional{std::move(reader).value()};
}

std::string_view original_text(const ArtifactReader &reader) {
    const auto &bytes = reader.bytes();
    return {reinterpret_cast<const char *>(bytes.data()), bytes.size()};
}

Result<std::optional<SocialObjectKey>> resolve_external_social_object(
    const FileEventStore &log, const FileArtifactStore &store,
    const SqliteSocialDirectory &directory, RuntimeId runtime, EventId id) {
    auto original = find_original(log, store, runtime, id);
    if (!original)
        return original.error();
    if (!original.value())
        return std::optional<SocialObjectKey>{};

    const auto raw = original_text(*original.value());
    auto message = parse_json(raw, {.max_document_bytes = raw.size(), .max_string_bytes = raw.size()});
    if (!message)
        return message.error();
    const auto *input = message.value().find("input");
    const auto *source = input ? input->find("source") : nullptr;
    const auto *channel = input ? input->find("channel") : nullptr;
    const auto *input_id = input ? input->find("input_id") : nullptr;
    if (!source || !source->is_string() || !channel || !channel->is_string() ||
        !input_id || !input_id->is_string())
        return service_error(ErrorCode::DataLoss, "missing external message source");

    const InputReference reference{{*source->as_string(), *channel->as_string(), {}},
                                   *input_id->as_string()};
    if (acceptance_id(runtime, reference) != id)
        return service_error(ErrorCode::DataLoss, "external message receipt mismatch");
    const auto account_seed =
        to_json_string(JsonValue::Array{*channel->as_string(), *source->as_string()});
    const auto account_id = context_asset_id_from_seed(account_seed);
    auto binding = directory.resolve_account(
        {TenantId{runtime.value}, runtime.value}, {"mira.intake", account_id.value});
    if (!binding)
        return binding.error();
    if (!binding.value())
        return std::optional<SocialObjectKey>{};
    return std::optional{binding.value()->object};
}

ExternalAgentMessage stored_input(EventId id, const ArtifactDescriptor &original) {
    ExternalAgentMessage message;
    message.input_id = id.to_string();
    message.stored_bytes = original.byte_size;
    return message;
}

// The loop records immediate results; only a later lookup has its own receipt.
struct PublicationResult {
    OperationId operation;
    bool delivered;
};
std::optional<PublicationResult> resolved_publication(const EventPayload &payload) {
    if (payload.type != "ToolExecuted" && payload.type != "MiraExternalPublicationResolved")
        return {};
    const auto data = parse_json(payload.data);
    if (!data)
        return {};
    bool delivered = false;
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
        delivered = !*failed->as_boolean();
    } else {
        const auto *state = detail->find("state");
        if (!state || (*state != JsonValue{"delivered"} && *state != JsonValue{"not_sent"}))
            return {};
        delivered = *state == JsonValue{"delivered"};
    }
    const auto *id = detail->find("operation_id");
    const auto op = id && id->as_string() ? OperationId::parse(*id->as_string()) : std::nullopt;
    if (!op)
        return {};
    return PublicationResult{*op, delivered};
}

struct InjectedInput {
    EventId receipt;
    ArtifactDescriptor original;
    std::string account;
    JsonValue message;
};

Result<std::optional<InjectedInput>> injected_input(const FileEventStore &log, RuntimeId runtime,
                                                    const EventEnvelope &event) {
    const auto data = parse_json(event.payload.data);
    const auto *detail = data ? data.value().find("detail") : nullptr;
    if (!detail)
        return service_error(ErrorCode::DataLoss, "missing role message detail");
    const auto *digest = detail->find("original_digest");
    if (!digest) // Internal role messages have no accepted original, even if they quote one.
        return std::optional<InjectedInput>{};
    const auto *text = detail->find("text");
    if (!text || !text->is_string())
        return service_error(ErrorCode::DataLoss, "missing external message");
    auto message = parse_json(*text->as_string());
    const auto *input = message ? message.value().find("input") : nullptr;
    const auto *source = input ? input->find("source") : nullptr;
    const auto *channel = input ? input->find("channel") : nullptr;
    const auto *id = input ? input->find("input_id") : nullptr;
    if (!source || !source->is_string() || !channel || !channel->is_string() || !id ||
        !id->is_string())
        return service_error(ErrorCode::DataLoss, "missing external message source");
    // Verify the account against the intake receipt without reloading a long original.
    const auto receipt = acceptance_id(
        runtime, {{*source->as_string(), *channel->as_string(), {}}, *id->as_string()});
    const auto accepted = find_receipt(log, runtime, receipt);
    if (!accepted)
        return accepted.error();
    if (!accepted.value())
        return service_error(ErrorCode::DataLoss, "missing external message receipt");
    const auto *reference = message.value().find("input_reference");
    if (!reference || *reference != JsonValue{receipt.to_string()} ||
        *digest != JsonValue{accepted.value()->digest.to_string()})
        return service_error(ErrorCode::DataLoss, "external message receipt mismatch");
    const auto key = to_json_string(JsonValue::Array{*channel, *source});
    if (const auto *received = detail->find("received_at_ns"))
        message.value().set("received_at_ns", *received);
    return std::optional{
        InjectedInput{receipt, *accepted.value(), key, std::move(message).value()}};
}

// A scheduled revisit borrows the accepted original until delivery, not just
// until the turn that scheduled it leaves the working context.
Result<std::set<EventId>> pending_revisits(const FileEventStore &events, RuntimeId runtime) {
    std::map<std::string, EventId> reminders;
    EventSliceQuery query;
    query.session_id = agent_role_session(runtime);
    query.byte_limit = EventSliceQuery::max_byte_limit;
    // Read only scheduling and delivery postings, both at the same log cutoff.
    for (const auto type : {"MiraAgentMessageScheduled", "MiraAgentMessageDelivered"}) {
        query.event_type = type;
        query.after_sequence = 0;
        for (;;) {
            auto page = events.read_slice(query);
            if (!page)
                return page.error();
            query.through_sequence = page.value().snapshot_through;
            for (const auto &event : page.value().events) {
                const auto data = parse_json(event.payload.data);
                const auto *id = data ? data.value().find("message_id") : nullptr;
                if (!id || !id->is_string())
                    continue;
                if (event.payload.type == "MiraAgentMessageDelivered") {
                    reminders.erase(*id->as_string());
                    continue;
                }
                const auto *ref = data.value().find("input_reference");
                if (ref && ref->is_string()) {
                    if (auto receipt = EventId::parse(*ref->as_string()))
                        reminders.emplace(*id->as_string(), *receipt);
                }
            }
            if (!page.value().has_more)
                break;
            query.after_sequence = page.value().scanned_through;
        }
        if (reminders.empty())
            break;
    }
    std::set<EventId> inputs;
    for (const auto &[id, receipt] : reminders)
        inputs.insert(receipt);
    return inputs;
}
} // namespace

Result<std::vector<EventId>> erase_memory_payloads(FileEventStore &events,
                                                   FileArtifactStore &artifacts,
                                                   std::span<const EventId> ids) {
    std::vector<EventId> content, completed;
    std::optional<std::set<EventId>> revisits;
    for (auto id : ids) {
        auto event = events.find(id);
        if (!event)
            return event.error();
        if (!event.value() || event.value()->payload.data.empty()) {
            completed.push_back(id);
            continue;
        }
        const auto &payload = event.value()->payload;
        if (payload.type == "RoleMessageInjected") {
            const auto runtime = event.value()->runtime_id;
            auto input = injected_input(events, runtime, *event.value());
            if (!input)
                return input.error();
            if (input.value()) {
                if (!revisits) {
                    auto pending = pending_revisits(events, runtime);
                    if (!pending)
                        return pending.error();
                    revisits = std::move(pending).value();
                }
                if (revisits->contains(input.value()->receipt))
                    continue;
                auto erased = artifacts.erase({input.value()->original.id, forgotten_input});
                if (!erased)
                    return erased.error();
            }
        }
        // Preserve the text-free receipts used to reconstruct pending work.
        if (payload.type != accepted_type && payload.type != "MiraExternalPublicationPrepared" &&
            payload.type != "MiraExternalPublicationRemembered" && !resolved_publication(payload))
            content.push_back(id);
        completed.push_back(id);
    }
    if (auto cleared = events.erase_payloads(content); !cleared)
        return cleared.error();
    return completed;
}

Result<ArtifactDescriptor> store_original(FileArtifactStore &store, std::string_view body) {
    ArtifactWriteSpec spec;
    spec.media_type = "application/json";
    spec.encoding = ArtifactEncoding::Utf8;
    spec.sensitivity = Sensitivity::Sensitive;
    spec.content_schema = {1, 0};
    auto writer = store.begin(spec);
    if (!writer)
        return writer.error();
    if (auto written = writer.value().write(body.data(), body.size()); !written)
        return written.error();
    return store.commit(writer.value());
}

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
    config.loop.originals_may_have_changed = [store = artifacts,
                                              seen = artifacts->erasure_count()]() mutable {
        const auto count = store->erasure_count();
        if (count == seen)
            return false;
        seen = count;
        return true;
    };
    config.loop.read_publication =
        [log = events, store = artifacts](OperationId operation) -> Result<std::string> {
        auto prior = log->find(EventId{operation.value});
        if (!prior)
            return prior.error();
        if (!prior.value()) // Rejected before a route was selected.
            return service_error(ErrorCode::NotFound, "publication was not prepared");
        auto prepared = parse_json(prior.value()->payload.data);
        const auto *id = prepared ? prepared.value().find("operation_id") : nullptr;
        if (prior.value()->payload.type != "MiraExternalPublicationPrepared" || !id ||
            *id != JsonValue{operation.to_string()})
            return service_error(ErrorCode::DataLoss, "invalid publication preparation");
        auto original = publication_original(*store, prepared.value());
        if (!original)
            return original.error();
        return std::move(original).value().second;
    };
    config.loop.external_memory_scopes =
        [log = events, store = artifacts, directory = social, runtime = runtime_id](EventId id)
        -> Result<std::vector<MemoryScope>> {
        auto object = resolve_external_social_object(*log, *store, *directory, runtime, id);
        if (!object)
            return object.error();
        if (!object.value())
            return std::vector<MemoryScope>{};
        auto scope = social_object_scope(*object.value());
        if (!scope)
            return scope.error();
        return std::vector<MemoryScope>{scope.value()};
    };
    return config;
}

MemoryAgentRuntimeConfig ServiceStorage::memory_config() const {
    MemoryAgentRuntimeConfig config;
    config.events = events;
    config.memory = memory;
    config.service.artifacts = artifacts;
    config.service.durable_record_pages = true;
    config.service.resolve_speech =
        [log = events, directory = social, runtime = runtime_id](
            const EventEnvelope &event) -> Result<std::optional<MemoryAgentInput::Speech>> {
        auto input = injected_input(*log, runtime, event);
        if (!input)
            return input.error();
        if (!input.value())
            return std::optional<MemoryAgentInput::Speech>{};
        auto &[receipt, original, key, message] = *input.value();
        auto binding = directory->observe_account(
            {TenantId{runtime.value}, runtime.value},
            {"mira.intake", context_asset_id_from_seed(key).value}, receipt);
        if (!binding)
            return binding.error();
        return std::optional{MemoryAgentInput::Speech{binding.value().object, std::move(message)}};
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
                       !event.payload.data.empty() && event.runtime_id == runtime_id) {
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
            } else if (event.runtime_id == runtime_id && type == "MiraGoalTaskStarted") {
                const auto data = parse_json(event.payload.data);
                const auto goal = data ? GoalVersion::parse(data.value()) : std::nullopt;
                if (!event.task_id || !goal)
                    return service_error(ErrorCode::DataLoss, "invalid goal task binding");
                work.prior_tasks[*goal] = *event.task_id;
            } else if (event.runtime_id == runtime_id &&
                       type == "MiraExternalPublicationPrepared") {
                const auto data = parse_json(event.payload.data);
                const auto *route = data ? data.value().find("route_digest") : nullptr;
                const auto *id = data ? data.value().find("operation_id") : nullptr;
                const OperationId operation{event.event_id.value};
                if (!route || !route->as_string() || !id || *id != JsonValue{operation.to_string()})
                    return service_error(ErrorCode::DataLoss, "invalid publication preparation");
                PendingWork::Publication publication{*route->as_string(), event.task_id};
                if (data.value().find("commitment_id")) {
                    publication.goal = GoalVersion::parse(data.value());
                    if (!publication.goal)
                        return service_error(ErrorCode::DataLoss, "invalid delivery goal");
                    work.deliveries.emplace(*publication.goal, GoalDelivery{operation, false});
                }
                work.publications.emplace(operation, std::move(publication));
            } else if (event.runtime_id == runtime_id &&
                       type == "MiraExternalPublicationRemembered") {
                const auto data = parse_json(event.payload.data);
                const auto *id = data ? data.value().find("resolution_event_id") : nullptr;
                const auto receipt =
                    id && id->as_string() ? EventId::parse(*id->as_string()) : std::nullopt;
                if (!receipt || !work.unrecorded_publications.erase(*receipt))
                    return service_error(ErrorCode::DataLoss, "invalid publication memory receipt");
            } else if (event.runtime_id == runtime_id &&
                       (type == "MiraExternalPublicationResolved" ||
                        (type == "ToolExecuted" && !work.publications.empty()))) {
                const auto outcome = resolved_publication(event.payload);
                const auto prepared =
                    outcome ? work.publications.find(outcome->operation) : work.publications.end();
                if (prepared == work.publications.end()) {
                    if (type == "ToolExecuted")
                        continue; // unrelated tool, unprepared rejection or uncertain effect
                    return service_error(ErrorCode::DataLoss, "unmatched publication resolution");
                }
                if (prepared->second.task != event.task_id)
                    return service_error(ErrorCode::DataLoss, "publication task mismatch");
                work.unrecorded_publications.insert(event.event_id);
                work.resolve(prepared->second, outcome->delivered);
                work.publications.erase(prepared);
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
        std::string reason;
        auto state = artifacts->inspect_commit(input->original, &reason);
        if (!state)
            return state.error();
        if (state.value() == FileArtifactCommitState::Erased && reason == forgotten_input)
            continue; // The original was forgotten along with its injection.
        if (state.value() != FileArtifactCommitState::Committed)
            return service_error(ErrorCode::NotFound, "pending input original is missing");
        work.inputs.push_back(stored_input(input->id, input->original));
    }
    return work;
}

Result<IntakeReceipt> ServiceStorage::inspect(const ServiceConfig &config,
                                              const InputReference &input,
                                              const HostWait &wait) const {
    if (!complete(input))
        return service_error(ErrorCode::InvalidArgument, "incomplete input reference");
    if (auto allowed =
            check_route_access(config, runtime_id, input.route, HostAccess::Inspect, wait);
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
    if (!complete(input) || message.text.empty() ||
        (message.refers_to && !complete(*message.refers_to)))
        return reject(service_error(ErrorCode::InvalidArgument, "incomplete external input"));
    if (auto allowed =
            check_route_access(config, runtime_id, input.route, HostAccess::Receive, wait);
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
    auto previous = find_receipt(*events, runtime_id, id);
    if (!previous)
        return reject(previous.error(), IntakeState::WriteUncertain);
    IntakeReceipt receipt{input, IntakeState::Accepted, id.value, {}};
    if (previous.value()) {
        auto reader = open_original(*artifacts, *previous.value(), forgotten_input);
        if (!reader && reader.error().code != ErrorCode::NotFound)
            return reject(reader.error(), IntakeState::WriteUncertain);
        if (reader ? original_text(reader.value()) != body
                   : previous.value()->digest != digest_string(body))
            return reject(service_error(ErrorCode::AlreadyExists, "input ID has another original"));
        return receipt;
    }
    if (runtime.state() != RuntimeState::Running || !runtime.agent_role_runtime_configured())
        return reject(service_error(ErrorCode::InvalidState, "service is not accepting inputs"));

    auto original = store_original(*artifacts, body);
    if (!original)
        return reject(original.error());
    const EventPayload payload{accepted_type,
                               to_json_string(json_artifact_reference(original.value())),
                               EventClass::Critical};
    // Reserve before append. A definite rejection releases the reservation;
    // an uncertain append must wait for log recovery.
    const auto digest = original.value().digest.to_string();
    if (config.channel.send) {
        const std::lock_guard guard(order->mutex);
        order->unseen.emplace(digest, input.route.source);
    }
    auto accepted = events->append({id, runtime_id, agent_role_session(runtime_id), {}, payload});
    if (!accepted) {
        if (events->read_only())
            return reject(accepted.error(), IntakeState::WriteUncertain);
        const std::lock_guard guard(order->mutex);
        order->unseen.erase(digest);
        return reject(accepted.error());
    }

    // HostWait governs intake, not work already owned by Mira. A failed offer
    // leaves the accepted original available for reconciliation, never resubmission.
    if (auto offered = runtime.accept_external_agent_message(stored_input(id, original.value()));
        !offered)
        receipt.reason = offered.error();
    return receipt;
}
namespace {
Result<JsonValue> read_json(const FileArtifactStore &artifacts, const ArtifactDescriptor &ref,
                            std::string_view expected_erasure) {
    auto reader = open_original(artifacts, ref, expected_erasure);
    if (!reader)
        return reader.error();
    auto raw = original_text(reader.value());
    return parse_json(raw, {.max_document_bytes = raw.size(), .max_string_bytes = raw.size()});
}

// History and memory must refer to the actual target, even after its route is removed.
Result<std::pair<ArtifactRef, std::string>> publication_original(const FileArtifactStore &store,
                                                                 const JsonValue &prepared) {
    const auto *body = prepared.find("body");
    auto ref = body ? sensitive_json_artifact(*body) : std::nullopt;
    if (!ref)
        return service_error(ErrorCode::DataLoss, "missing publication original");
    auto raw = read_json(store, *ref, {});
    if (!raw)
        return raw.error();
    const auto text = [&](const char *key) {
        const auto *field = raw.value().find(key);
        return field ? field->as_string() : nullptr;
    };
    const auto *source = text("source"), *channel = text("channel"),
               *destination = text("destination"), *content = text("content");
    const auto *route = prepared.find("route_digest"), *digest = prepared.find("content_digest");
    const auto *operation = prepared.find("operation_id");
    const auto *original = raw.value().find("operation_id");
    if (!source || !channel || !destination || !content || !route || !digest || !operation ||
        !original || *operation != *original ||
        *route != JsonValue{route_digest({*source, *channel, *destination})} ||
        *digest != JsonValue{digest_string(*content).to_string()})
        return service_error(ErrorCode::DataLoss,
                             "publication original does not match preparation");
    return std::pair{
        ArtifactRef{ref->id, ref->digest, ref->byte_size, ref->media_type, ref->sensitivity},
        *content};
}

bool matches(const JsonValue &message, const HostRoute &route) {
    const auto *input = message.find("input");
    const auto *id = input ? input->find("input_id") : nullptr;
    return id && id->as_string() && *input == reference({route, *id->as_string()});
}
} // namespace

Result<void> remember_publication(FileEventStore &events, const FileArtifactStore &artifacts,
                                  IMemory &memory, EventId receipt) {
    const auto found = events.find(receipt);
    if (!found)
        return found.error();
    if (!found.value())
        return service_error(ErrorCode::DataLoss, "missing publication result");
    const auto &event = *found.value();
    const auto outcome = resolved_publication(event.payload);
    if (!outcome)
        return {}; // An uncertain tool result is not a delivery fact.
    const auto operation = outcome->operation;
    const EventId source{operation.value};
    const auto prior = events.find(source);
    if (!prior)
        return prior.error();
    if (!prior.value() && !outcome->delivered && event.payload.type == "ToolExecuted")
        return {}; // Tool rejected before an actual route was selected.
    if (!prior.value() || prior.value()->payload.type != "MiraExternalPublicationPrepared" ||
        prior.value()->runtime_id != event.runtime_id || prior.value()->task_id != event.task_id ||
        prior.value()->session_id != event.session_id ||
        prior.value()->session_sequence >= event.session_sequence)
        return service_error(ErrorCode::DataLoss, "unmatched publication evidence");
    const auto prepared = parse_json(prior.value()->payload.data);
    if (!prepared)
        return prepared.error();
    auto original = publication_original(artifacts, prepared.value());
    if (!original)
        return original.error();

    MemoryCandidate item;
    item.immutable_add_id = MutationId{operation.value};
    item.evidence = {source, receipt};
    auto &record = item.proposed;
    record.id = MemoryId{operation.value};
    record.kind = MemoryKind::Episode;
    record.statement = std::string("publish_external confirmed: ") +
                       (outcome->delivered ? "delivered" : "not_sent") + " (operation " +
                       operation.to_string() + ")";
    record.evidence = original.value().first;
    record.verification = MemoryVerification::Verified;
    record.confidence = 1.0F;
    const MemoryScope scope{MemoryScopeKind::Agent, "mira", event.runtime_id.to_string()};
    auto report =
        MemoryConsolidator{}.consolidate_candidates(memory, {item}, scope, event.timestamp);
    if (!report)
        return report.error();
    if (report.value().count_of(CandidateDisposition::Applied) != 1)
        return service_error(ErrorCode::Unavailable, "publication memory write incomplete");
    const JsonValue detail{JsonValue::Object{{"resolution_event_id", receipt.to_string()}}};
    auto noted = events.append(
        {EventId::generate(),
         event.runtime_id,
         event.session_id,
         event.task_id,
         {"MiraExternalPublicationRemembered", to_json_string(detail), EventClass::Critical}});
    if (!noted)
        return noted.error();
    return {};
}

Result<std::vector<WorkView>> ServiceStorage::progress(const ServiceConfig &config,
                                                       const HostRoute &route, Id128 acceptance,
                                                       const HostWait &wait) const {
    if (auto access = check_route_access(config, runtime_id, route, HostAccess::Inspect, wait);
        !access)
        return access.error();
    const auto missing = service_error(ErrorCode::NotFound, "external input not found");
    auto event = events->find(EventId{acceptance});
    if (!event)
        return event.error();
    if (!event.value() || event.value()->payload.type != accepted_type)
        return missing;
    auto ref = intake_reference(*event.value(), runtime_id);
    if (!ref)
        return ref.error();
    auto raw = read_json(*artifacts, ref.value(), forgotten_input);
    if (!raw)
        return raw.error();
    if (!matches(raw.value(), route))
        return missing;
    const auto digest = ref.value().digest.to_string();
    EventSliceQuery query;
    query.session_id = agent_role_session(runtime_id);
    query.after_sequence = event.value()->session_sequence;
    query.byte_limit = EventSliceQuery::max_byte_limit;
    std::vector<WorkView> result;
    std::string run;
    for (;;) {
        auto page = events->read_slice(query);
        if (!page)
            return page.error();
        for (const auto &entry : page.value().events) {
            if (entry.runtime_id != runtime_id || !entry.task_id)
                continue;
            if (result.empty() && entry.payload.type == "RoleMessageInjected") {
                auto data = parse_json(entry.payload.data);
                const auto *role = data ? data.value().find("agent_role") : nullptr;
                const auto *detail = data ? data.value().find("detail") : nullptr;
                const auto *original = detail ? detail->find("original_digest") : nullptr;
                if (!role || *role != JsonValue{"outward"} || !original ||
                    *original != JsonValue{digest})
                    continue;
                const auto *id = detail->find("run");
                if (!id || !id->as_string())
                    return service_error(ErrorCode::DataLoss, "missing processing identity");
                run = *id->as_string();
                result.push_back(
                    {entry.task_id->value, entry.session_sequence, TaskState::Reasoning, {}});
            } else if (!result.empty() && entry.task_id->value == result.front().work &&
                       entry.payload.type == "MiraAgentRoleLoopSettled") {
                auto data = parse_json(entry.payload.data);
                const auto *id = data ? data.value().find("run") : nullptr;
                if (!id || *id != JsonValue{run})
                    continue;
                const auto *outcome = data.value().find("outcome");
                if (!outcome || !outcome->as_string())
                    return service_error(ErrorCode::DataLoss, "missing processing outcome");
                result.front().state = *outcome == JsonValue{"Answered"}    ? TaskState::Completed
                                       : *outcome == JsonValue{"Cancelled"} ? TaskState::Cancelled
                                                                            : TaskState::Failed;
                return result;
            }
        }
        if (!page.value().has_more)
            return result;
        query.after_sequence = page.value().scanned_through;
        query.through_sequence = page.value().snapshot_through;
        if (auto access = check_route_access(config, runtime_id, route, HostAccess::Inspect, wait);
            !access)
            return access.error();
    }
}

Result<HistoryPage> ServiceStorage::history(const ServiceConfig &config, const HostRoute &route,
                                            std::string_view cursor, const HostWait &wait) const {
    EventSliceQuery query;
    query.session_id = agent_role_session(runtime_id);
    query.byte_limit = EventSliceQuery::max_byte_limit;
    if (!cursor.empty()) {
        auto end = cursor.data() + cursor.size();
        auto parsed = std::from_chars(cursor.data(), end, query.after_sequence);
        if (parsed.ec != std::errc{} || parsed.ptr != end)
            return service_error(ErrorCode::InvalidArgument, "invalid history cursor");
    }
    HistoryPage result;
    const auto target = route_digest(route);
    for (;;) {
        if (auto access = check_route_access(config, runtime_id, route, HostAccess::Inspect, wait);
            !access)
            return access.error();
        auto page = events->read_slice(query);
        if (!page)
            return page.error();
        for (const auto &entry : page.value().events) {
            if (entry.runtime_id != runtime_id)
                continue;
            if (entry.payload.type == accepted_type) {
                auto ref = intake_reference(entry, runtime_id);
                if (!ref)
                    return ref.error();
                auto message = read_json(*artifacts, ref.value(), forgotten_input);
                if (!message && message.error().code == ErrorCode::NotFound)
                    continue;
                if (!message)
                    return message.error();
                if (!matches(message.value(), route))
                    continue;
                const auto *content = message.value().find("content");
                if (!content || !content->as_string())
                    return service_error(ErrorCode::DataLoss, "missing input body");
                result.entries.push_back(to_json_string(JsonValue::Object{
                    {"acceptance", entry.event_id.to_string()}, {"content", *content}}));
            } else if (auto outcome = resolved_publication(entry.payload);
                       outcome && outcome->delivered) {
                auto prior = events->find(EventId{outcome->operation.value});
                if (!prior)
                    return prior.error();
                if (!prior.value() ||
                    prior.value()->payload.type != "MiraExternalPublicationPrepared" ||
                    prior.value()->task_id != entry.task_id)
                    continue;
                auto prepared = parse_json(prior.value()->payload.data);
                const auto *bound = prepared ? prepared.value().find("route_digest") : nullptr;
                if (!bound || *bound != JsonValue{target})
                    continue;
                auto original = publication_original(*artifacts, prepared.value());
                if (!original && original.error().code == ErrorCode::NotFound)
                    continue; // Erased publication. Its receipt still settles the operation.
                if (!original)
                    return original.error();
                result.entries.push_back(
                    to_json_string(JsonValue::Object{{"operation", outcome->operation.to_string()},
                                                     {"content", original.value().second}}));
            } else
                continue;
            if (result.entries.size() == 64 &&
                entry.session_sequence < page.value().snapshot_through) {
                result.next_cursor = std::to_string(entry.session_sequence);
                return result;
            }
        }
        if (!page.value().has_more)
            return result;
        query.after_sequence = page.value().scanned_through;
        query.through_sequence = page.value().snapshot_through;
    }
}
} // namespace mira

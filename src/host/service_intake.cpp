#include "service_storage.hpp"

#include <algorithm>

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
} // namespace

IntakeReceipt ServiceStorage::receive(const ServiceConfig &config, MiraRuntime &runtime,
                                      const InboundMessage &message, const HostWait &wait) {
    const auto &input = message.input;
    const auto reject = [&](Error reason, IntakeState state = IntakeState::Rejected) {
        return IntakeReceipt{input, state, {}, std::move(reason)};
    };
    if (!complete(input) || message.text.empty() ||
        (message.refers_to && !complete(*message.refers_to)))
        return reject(service_error(ErrorCode::InvalidArgument, "incomplete external input"));
    if (std::chrono::steady_clock::now() >= wait.deadline)
        return reject(service_error(ErrorCode::DeadlineExceeded, "intake wait expired"));
    try {
        if (wait.stop_requested && wait.stop_requested())
            return reject(service_error(ErrorCode::Cancelled, "intake wait cancelled"));
        if (config.agent_id != runtime_id.value ||
            std::ranges::find(config.routes, input.route) == config.routes.end() ||
            !config.channel.authorized ||
            !config.channel.authorized(input.route, HostAccess::Receive))
            return reject(service_error(ErrorCode::PermissionDenied, "input route not authorized"));
    } catch (...) {
        return reject(service_error(ErrorCode::Unavailable, "intake callback failed"));
    }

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
    auto previous = events->find(id);
    if (!previous)
        return reject(previous.error(), IntakeState::WriteUncertain);
    IntakeReceipt receipt{input, IntakeState::Accepted, id.value, {}};
    if (previous.value()) {
        const auto &event = *previous.value();
        const auto data = parse_json(event.payload.data);
        const auto ref = data ? sensitive_json_artifact(data.value()) : std::nullopt;
        if (event.payload.type != accepted_type || event.runtime_id != runtime_id || !ref)
            return reject(service_error(ErrorCode::DataLoss, "invalid intake record"),
                          IntakeState::WriteUncertain);
        auto original = artifacts->open(*ref);
        if (!original)
            return reject(original.error(), IntakeState::WriteUncertain);
        const auto &bytes = original.value().bytes();
        if (std::string_view(reinterpret_cast<const char *>(bytes.data()), bytes.size()) != body)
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
    if (auto offered = runtime.accept_external_agent_message(std::move(outward)); !offered)
        receipt.reason = offered.error();
    return receipt;
}
} // namespace mira

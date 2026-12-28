#pragma once

#include <mira/interaction_coordinator.hpp>
#include <mira/json.hpp>

namespace mira::interaction_support {

inline Error
recovery_error(ErrorCode code, std::string message,
               InteractionDomainCode domain = InteractionDomainCode::RecoveryUnavailable) {
    return interaction_error(code, domain, std::move(message));
}

inline std::optional<RouteIntent> parse_intent(std::string_view name) {
    for (const auto intent : {RouteIntent::ContinueCurrent, RouteIntent::SupplementTask,
                              RouteIntent::NewTask, RouteIntent::ResumeTask, RouteIntent::PauseTask,
                              RouteIntent::CancelTask, RouteIntent::Clarify, RouteIntent::Reject})
        if (route_intent_name(intent) == name)
            return intent;
    return std::nullopt;
}

inline Result<ArtifactDescriptor> artifact_from_json(const JsonValue &json) {
    if (auto ref = sensitive_json_artifact(json))
        return *ref;
    return recovery_error(ErrorCode::DataLoss, "invalid interaction artifact reference");
}

inline void recovery_fields(JsonValue::Object &json, const LedgerEntry &entry) {
    if (entry.input_ref)
        json.emplace_back("input_ref", json_artifact_reference(*entry.input_ref));
    if (entry.context_ref)
        json.emplace_back("context_ref", json_artifact_reference(*entry.context_ref));
    if (entry.clarification_for)
        json.emplace_back("clarification_for", *entry.clarification_for);
    if (entry.resolved_by)
        json.emplace_back("resolved_by", *entry.resolved_by);
    json.emplace_back("delivery", std::string(input_delivery_state_name(entry.delivery)));
}

inline Result<void> restore_recovery_fields(const JsonValue &json, LedgerEntry &entry) {
    for (const auto &field : {"input_ref", "context_ref"}) {
        if (const auto *value = json.find(field)) {
            const auto ref = artifact_from_json(*value);
            if (!ref)
                return ref.error();
            if (std::string_view(field) == "input_ref")
                entry.input_ref = ref.value();
            else
                entry.context_ref = ref.value();
        }
    }
    for (const auto &field : {"clarification_for", "resolved_by"}) {
        if (const auto *value = json.find(field)) {
            if (!value->is_string() || value->as_string()->empty())
                return recovery_error(ErrorCode::DataLoss, "invalid clarification reference");
            if (std::string_view(field) == "clarification_for")
                entry.clarification_for = *value->as_string();
            else {
                if (entry.resolved_by && entry.resolved_by != *value->as_string())
                    return recovery_error(ErrorCode::DataLoss,
                                          "clarification history changes its unique answer");
                entry.resolved_by = *value->as_string();
            }
        }
    }
    if (const auto *value = json.find("delivery")) {
        if (!value->is_string())
            return recovery_error(ErrorCode::DataLoss, "invalid delivery state");
        bool matched = false;
        for (const auto state : {InputDeliveryState::NotDispatched, InputDeliveryState::Dispatching,
                                 InputDeliveryState::Delivered, InputDeliveryState::Uncertain,
                                 InputDeliveryState::NotRequired}) {
            if (*value->as_string() == input_delivery_state_name(state)) {
                entry.delivery = state;
                matched = true;
                break;
            }
        }
        if (!matched)
            return recovery_error(ErrorCode::DataLoss, "unsupported delivery state");
    }
    if (const auto *value = json.find("intent");
        value && value->is_string() && !value->as_string()->empty()) {
        entry.intent = parse_intent(*value->as_string());
        if (!entry.intent)
            return recovery_error(ErrorCode::DataLoss, "unsupported route intent");
    }
    return {};
}
} // namespace mira::interaction_support

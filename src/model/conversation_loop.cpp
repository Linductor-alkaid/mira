#include <mira/conversation_loop.hpp>

#include <mira/model_dialect.hpp>
#include <mira/model_digest.hpp>

#include <algorithm>
#include <limits>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "continuous_conversation_support.hpp"
#include "conversation_reading.hpp"
#include "loop_support.hpp"

namespace mira {
namespace {

[[nodiscard]] Error conversation_error(ErrorCode code, std::string message) {
    Error error;
    error.code = code;
    error.domain = "mira.conversation_loop";
    error.safe_message = std::move(message);
    return error;
}

using conversation_reading::assistant_text;

[[nodiscard]] bool carries_tool_calls(const ModelResponse &response) {
    return std::any_of(
        response.output.begin(), response.output.end(),
        [](const ModelOutputItem &item) { return std::get_if<ToolCallOutput>(&item) != nullptr; });
}

// DEC-104: the assistant's own words are first-class events. One bounded
// payload per turn carries the visible text and the tool calls the model
// issued, each with the execution status the loop observed. Speech-channel
// semantics (which tool actually "speaks") belong to the host; the event
// stays factual.
constexpr std::size_t kSpeechTextMaxChars = 4096;
constexpr std::size_t kSpeechArgumentsMaxChars = 1024;

struct SpeechCallRecord final {
    std::string wire_name;
    std::string arguments;
    std::string arguments_digest;
    std::string status; // "executed", "failed", "skipped" or "not_executed".
};

[[nodiscard]] JsonValue assistant_speech_payload(std::uint64_t turn, const std::string &text,
                                                 const std::vector<SpeechCallRecord> &calls) {
    JsonValue::Object speech{{"turn", continuous_support::event_counter(turn)},
                             {"sensitivity", std::string("Internal")}};
    if (!text.empty()) {
        if (text.size() > kSpeechTextMaxChars) {
            speech.emplace_back("text_truncated", JsonValue{true});
        }
        speech.emplace_back("text",
                            JsonValue{continuous_support::bounded_text(text, kSpeechTextMaxChars)});
    }
    if (!calls.empty()) {
        JsonValue::Array call_array;
        for (const auto &call : calls) {
            call_array.emplace_back(
                JsonValue::Object{{"wire_name", call.wire_name},
                                  {"arguments", JsonValue{continuous_support::bounded_text(
                                                    call.arguments, kSpeechArgumentsMaxChars)}},
                                  {"arguments_digest", call.arguments_digest},
                                  {"status", call.status}});
        }
        speech.emplace_back("tool_calls", JsonValue{std::move(call_array)});
    }
    return JsonValue{std::move(speech)};
}

} // namespace

std::string conversation_outcome_name(ConversationOutcome outcome) {
    switch (outcome) {
    case ConversationOutcome::Answered:
        return "Answered";
    case ConversationOutcome::Failed:
        return "Failed";
    case ConversationOutcome::Cancelled:
        return "Cancelled";
    case ConversationOutcome::MaxTurns:
        return "MaxTurns";
    }
    return "Failed";
}

bool is_builtin_conversation_request(const ModelRequest &request) noexcept {
    return !request.input.empty() && request.input.front().role == ModelRole::System &&
           loop_support::is_conversation_system(request.input.front().provenance.source);
}

ConversationLoop::ConversationLoop(ModelGateway &gateway, ConversationLoopConfig config)
    : gateway_(gateway), config_(config) {}

void ConversationLoop::set_event_store(std::shared_ptr<IEventStore> events, RuntimeId runtime,
                                       SessionId session) {
    events_ = std::move(events);
    runtime_ = runtime;
    session_ = session;
}

void ConversationLoop::set_tool_registry(std::shared_ptr<BuiltinToolRegistry> tools) {
    tools_ = std::move(tools);
}

void ConversationLoop::set_tool_selector(ToolSelector selector) {
    tool_selector_ = std::move(selector);
}

void ConversationLoop::set_tool_choice_selector(ConversationToolChoiceSelector selector) {
    tool_choice_selector_ = std::move(selector);
}

Result<void> ModelInputSupplyOptions::validate() const {
    if (max_items == 0 || max_image_bytes == 0) {
        return conversation_error(ErrorCode::InvalidArgument, "supply bounds must be positive");
    }
    return Result<void>{};
}

void ConversationLoop::set_model_input_supplier(ModelInputSupplier supplier,
                                                ModelInputSupplyOptions options) {
    input_supplier_ = std::move(supplier);
    supply_options_ = options;
}

void ConversationLoop::set_model_input_identity(ModelInputIdentityProvider identity) {
    identity_provider_ = std::move(identity);
}

void ConversationLoop::set_history_transformer(HistoryTransformer transformer) {
    history_transformer_ = std::move(transformer);
}

Result<void> ConversationLoop::enqueue_user_message(std::string message) {
    return loop_support::enqueue_user_message(
        pending_user_messages_->mutex, pending_user_messages_->messages,
        config_.max_pending_user_messages, std::move(message), conversation_error);
}

bool ConversationLoop::user_input_pending() {
    std::lock_guard lock(pending_user_messages_->mutex);
    return !pending_user_messages_->messages.empty();
}

void ConversationLoop::drain_user_messages(const AgentLoopSpec &spec,
                                           std::vector<TextPart> &user_instructions) {
    loop_support::drain_user_messages(
        pending_user_messages_->mutex, pending_user_messages_->messages, user_instructions,
        [&](JsonValue summary) {
            emit(spec, "UserMessageInjected", std::move(summary), EventClass::State);
        });
}

std::optional<AppendReceipt> ConversationLoop::emit(const AgentLoopSpec &spec, std::string type,
                                                    JsonValue summary, EventClass classification,
                                                    EventId *correlation) const {
    return loop_support::emit_loop_event(events_, runtime_, session_, spec, std::move(type),
                                         std::move(summary), classification,
                                         Durability::ProcessCrash, correlation);
}

std::optional<std::vector<ModelInputItem>> ConversationLoop::apply_history_transform(
    const AgentLoopSpec &spec, const std::vector<ModelInputItem> &history,
    ConversationLoopResult &result, std::size_t protected_items) {
    if (history_transformer_ == nullptr || history.empty()) {
        // The first model turn carries no executed work to compact; the seam
        // contract resolves only over a non-empty history.
        return std::nullopt;
    }
    Result<std::vector<ModelInputItem>> transformed{std::vector<ModelInputItem>{}};
    bool exception = false;
    try {
        transformed = history_transformer_(history);
    } catch (...) {
        // Host callback discipline (DEC-045): an exception is isolated into a
        // diagnostic and never escapes into request assembly; exception text
        // stays off the event surface.
        exception = true;
    }
    std::string reason;
    if (exception) {
        reason = "transformer-exception";
    } else if (!transformed.has_value()) {
        reason = "transformer-error";
    } else if (transformed.value().empty()) {
        // The canonical round trip is the model's only memory of executed
        // work: an empty replay would strip it silently, so it degrades.
        reason = "empty-result";
    } else {
        for (const auto &item : transformed.value()) {
            if (item.role == ModelRole::System || item.content.empty()) {
                reason = "invalid-item";
                break;
            }
        }
    }
    if (reason.empty() && config_.limit_mode == ConversationLimitMode::Continuous &&
        (!continuous_support::complete_protocol(transformed.value()) ||
         !continuous_support::protected_tail_matches(history, transformed.value(),
                                                     protected_items))) {
        reason = "invalid-continuous-history";
    }
    if (!reason.empty()) {
        continuous_support::add_counter(result.history_transform_degradations);
        JsonValue::Object detail{{"reason", JsonValue{reason}}};
        if (!exception && !transformed.has_value()) {
            detail.emplace_back("code",
                                JsonValue{static_cast<std::int64_t>(transformed.error().code)});
        }
        emit(spec, "HistoryTransformDegraded", JsonValue{std::move(detail)}, EventClass::State);
        return std::nullopt;
    }
    continuous_support::add_counter(result.history_transforms);
    emit(spec, "HistoryTransformApplied",
         JsonValue::Object{
             {"items_in", JsonValue{static_cast<std::int64_t>(history.size())}},
             {"items_out", JsonValue{static_cast<std::int64_t>(transformed.value().size())}}},
         EventClass::State);
    return std::move(transformed).value();
}

ConversationLoop::SuppliedInput
ConversationLoop::resolve_supplied_input(const AgentLoopSpec &spec) {
    SuppliedInput supplied;
    if (input_supplier_ == nullptr) {
        return supplied;
    }
    if (!supply_options_.validate().has_value()) {
        // Misconfigured bounds are a wiring error: degrade visibly instead of
        // folding unbounded content into requests (RULE-08).
        supplied.degraded = true;
        emit(spec, "ModelInputSupplyDegraded",
             JsonValue::Object{{"reason", std::string("invalid-supply-options")}},
             EventClass::State);
        return supplied;
    }
    // Exactly one supply call per assembled request; the loop never caches
    // offered content across turns — each request re-resolves the seam, so
    // retries re-ask and nothing accumulates in the tool-history replay.
    Result<std::vector<ModelInputItem>> offered{std::vector<ModelInputItem>{}};
    try {
        offered = input_supplier_(spec);
    } catch (...) {
        // Host callback discipline (DEC-045): an exception is isolated into a
        // diagnostic and never escapes into request assembly; exception text
        // stays off the event surface.
        supplied.degraded = true;
        emit(spec, "ModelInputSupplyDegraded",
             JsonValue::Object{{"reason", std::string("supplier-exception")}}, EventClass::State);
        return supplied;
    }
    if (!offered.has_value()) {
        supplied.degraded = true;
        emit(spec, "ModelInputSupplyDegraded",
             JsonValue::Object{{"reason", std::string("supplier-error")},
                               {"code", static_cast<std::int64_t>(offered.error().code)}},
             EventClass::State);
        return supplied;
    }

    // Untrusted-data discipline (DEC-053): offered items are user-side content.
    // The loop enforces the envelope at assembly, accepts only the host
    // content vocabulary and drops everything else with a counted reason —
    // no silent path. ToolCallPart/ToolResultPart/ThinkingPart belong to the
    // loop's canonical round trip and provider reasoning, never to host input.
    std::uint64_t image_bytes = 0;
    for (auto &item : offered.value()) {
        ++supplied.offered;
        std::string drop_reason;
        if (item.role != ModelRole::User) {
            drop_reason = "role";
        } else if (item.content.empty()) {
            drop_reason = "empty";
        } else {
            for (const auto &part : item.content) {
                if (std::holds_alternative<ToolCallPart>(part) ||
                    std::holds_alternative<ToolResultPart>(part) ||
                    std::holds_alternative<ThinkingPart>(part)) {
                    drop_reason = "vocabulary";
                    break;
                }
                if (const auto *image = std::get_if<ImagePart>(&part)) {
                    if (image->source.id.is_nil()) {
                        drop_reason = "artifact";
                        break;
                    }
                    if (image->media_type.empty() || image->media_type.rfind("image/", 0) != 0) {
                        drop_reason = "media-type";
                        break;
                    }
                    if (image->source.sensitivity == Sensitivity::Secret) {
                        drop_reason = "sensitivity";
                        break;
                    }
                }
            }
        }
        if (drop_reason.empty() && supplied.accepted >= supply_options_.max_items) {
            drop_reason = "item-budget";
        }
        std::uint64_t item_image_bytes = 0;
        if (drop_reason.empty()) {
            for (const auto &part : item.content) {
                if (const auto *image = std::get_if<ImagePart>(&part)) {
                    item_image_bytes += image->source.byte_size;
                }
            }
            if (image_bytes + item_image_bytes > supply_options_.max_image_bytes) {
                drop_reason = "image-budget";
            }
        }
        if (!drop_reason.empty()) {
            ++supplied.dropped;
            ++supplied.drop_reasons[drop_reason];
            continue;
        }
        image_bytes += item_image_bytes;
        supplied.image_bytes = image_bytes;
        ++supplied.accepted;
        supplied.parts.insert(supplied.parts.end(), item.content.begin(), item.content.end());
    }

    JsonValue::Object reasons;
    for (const auto &[reason, count] : supplied.drop_reasons) {
        reasons.emplace_back(reason, JsonValue{count});
    }

    // DEC-088 input-reuse identity: resolved exactly once per assembled
    // request after the supply closed, with the same exception discipline.
    // An empty offer carries no identity, because the note annotates content
    // that is actually present. The annotation qualifies from the third
    // consecutive identical supply (reuse_count >= 2) on an image-bearing
    // supply: text re-offers are cheap and stay unannotated.
    if (identity_provider_ != nullptr && !supplied.parts.empty()) {
        try {
            supplied.reuse = identity_provider_(spec);
        } catch (...) {
            supplied.reuse.reset();
            supplied.degraded = true;
            emit(spec, "ModelInputSupplyDegraded",
                 JsonValue::Object{{"reason", std::string("identity-exception")}},
                 EventClass::State);
        }
        if (supplied.reuse.has_value()) {
            supplied.annotate_reuse =
                supplied.reuse->reuse_count >= 2 &&
                std::any_of(supplied.parts.begin(), supplied.parts.end(),
                            [](const ModelContentPart &part) {
                                return std::holds_alternative<ImagePart>(part);
                            });
        }
    }

    JsonValue::Object event{
        {"offered_items", static_cast<std::int64_t>(supplied.offered)},
        {"accepted_items", static_cast<std::int64_t>(supplied.accepted)},
        {"dropped_items", static_cast<std::int64_t>(supplied.dropped)},
        {"image_bytes", JsonValue{static_cast<std::int64_t>(supplied.image_bytes)}},
        {"drop_reasons", JsonValue{std::move(reasons)}}};
    if (supplied.reuse.has_value()) {
        constexpr std::size_t kMaxDigestChars = 128;
        auto digest = supplied.reuse->content_digest;
        if (digest.size() > kMaxDigestChars) {
            digest.resize(kMaxDigestChars);
        }
        event.emplace_back("content_digest", JsonValue{std::move(digest)});
        event.emplace_back("reuse_count",
                           JsonValue{static_cast<std::int64_t>(supplied.reuse->reuse_count)});
        event.emplace_back("reuse_annotated", JsonValue{supplied.annotate_reuse});
    }
    emit(spec, "ModelInputSupplied", JsonValue{std::move(event)}, EventClass::State);
    return supplied;
}

Result<ModelRequest> ConversationLoop::build_request(
    ToolDiscovery &discovery, const AgentLoopSpec &spec, const std::vector<ModelInputItem> &history,
    const std::string &feedback, const std::vector<TextPart> &user_instructions,
    const SuppliedInput &supplied, const OperationContext &context) {
    ModelRequest request = loop_support::begin_model_request(spec, tools_.get());

    const bool continuous = config_.limit_mode == ConversationLimitMode::Continuous;
    ModelInputItem system_item;
    system_item.role = ModelRole::System;
    system_item.provenance.source = continuous ? loop_support::kContinuousConversationSystem
                                               : loop_support::kConversationSystem;
    const auto builtin_system_digest = digest_string(system_item.provenance.source);
    system_item.authority = Sensitivity::Internal;
    TextPart system_text;
    if (config_.system_prompt) {
        system_item.provenance.source = config_.system_prompt->template_id;
        system_text.text = config_.system_prompt->text;
    } else {
        system_text.text =
            "You are Mira, an independent agent. Decide which requests to take on based on your "
            "own goals, values, circumstances, and commitments. You can choose whether to use or "
            "mention information in conversation. Memory retention is an automatic process.";
        if (continuous) {
            system_text.text +=
                " Continue working toward goals you have taken on while there is work you can do. "
                "Use the exposed tools as needed and review their results before deciding what to "
                "do next. Check whether the goal is satisfied and whether an action has already "
                "taken effect before repeating it. A text-only response ends the conversation. "
                "Give it when you decline a new request, complete the work you took on, or reach "
                "a concrete blocker that prevents further progress.";
        } else {
            system_text.text +=
                " You may call the exposed tools when they help with a goal you take on. Tool "
                "results arrive on your next turn. A text reply without a tool call ends the "
                "conversation.";
        }
    }
    system_text.sensitivity = Sensitivity::Internal;
    system_item.content.emplace_back(std::move(system_text));

    // One user item carries the goal, any recovery feedback and the supplied
    // content (DEC-053): the request shape stays identical to an ordinary
    // image-bearing user message in every dialect, and the loop-controlled
    // envelope (role/provenance/authority) is never overridden by host input.
    ModelInputItem user_item;
    user_item.role = ModelRole::User;
    user_item.provenance.source = "mira.conversation-loop.request.v1";
    user_item.authority = Sensitivity::Internal;
    TextPart goal_text;
    goal_text.text = "Request: " + spec.goal;
    goal_text.sensitivity = Sensitivity::Internal;
    user_item.content.emplace_back(std::move(goal_text));
    // The standing user instructions of this run (M28/DEC-068 §4.4): the
    // messages that were queued while an earlier turn was in flight. They
    // ride the loop's own user envelope and stay in context for the rest of
    // the run, exactly like the device loop's user instructions.
    user_item.content.insert(user_item.content.end(), user_instructions.begin(),
                             user_instructions.end());
    if (!feedback.empty()) {
        TextPart feedback_text;
        feedback_text.text = feedback;
        feedback_text.sensitivity = Sensitivity::Internal;
        user_item.content.emplace_back(std::move(feedback_text));
    }
    user_item.content.insert(user_item.content.end(), supplied.parts.begin(), supplied.parts.end());
    // DEC-088 input-reuse note: the last part of the user envelope, under the
    // loop's own Internal envelope (never the system role, never elevated).
    // It renders from the third consecutive identical image supply so the
    // model can skip re-analysis instead of re-reading the same pixels.
    if (supplied.annotate_reuse) {
        TextPart note;
        note.text = "[System note: The " +
                    (supplied.reuse->semantic_label.empty() ? std::string("supplied content")
                                                            : supplied.reuse->semantic_label) +
                    " above is the same as in the previous " +
                    std::to_string(supplied.reuse->reuse_count) +
                    " turns. No need to re-analyze it unless the task explicitly requires it.]";
        note.sensitivity = Sensitivity::Internal;
        user_item.content.emplace_back(std::move(note));
    }

    request.input.push_back(std::move(system_item));
    request.input.push_back(std::move(user_item));
    // Canonical tool round-trip history rides after the request block, in
    // execution order (call echo, then its result).
    request.input.insert(request.input.end(), history.begin(), history.end());

    request.output_contract.mode = OutputMode::Text;
    request.generation.max_output_tokens = config_.max_output_tokens_per_turn;
    request.generation.reasoning_effort = config_.reasoning_effort;
    request.generation.thinking = config_.thinking;
    if (config_.limit_mode == ConversationLimitMode::Continuous) {
        // v1 readers must reject rather than silently reinterpret scope.
        request.contract_version = SchemaVersion{2, 0};
        request.budget.scope = ModelBudgetScope::Request;
        request.budget.max_output_tokens = config_.max_output_tokens_per_turn;
        request.budget.max_requests = 1;
    } else {
        const std::uint64_t requests =
            static_cast<std::uint64_t>(config_.max_turns) + config_.max_recoveries + 1;
        if (requests > std::numeric_limits<std::uint32_t>::max() ||
            config_.max_output_tokens_per_turn >
                std::numeric_limits<std::uint64_t>::max() / requests) {
            return conversation_error(ErrorCode::InvalidArgument,
                                      "finite budget envelope would overflow");
        }
        request.budget.max_output_tokens = config_.max_output_tokens_per_turn * requests;
        request.budget.max_requests = static_cast<std::uint32_t>(requests);
    }
    request.data_policy.store = false;
    request.prompt_provenance.system_template_digest =
        config_.system_prompt ? config_.system_prompt->template_digest.value_or(
                                    digest_string(config_.system_prompt->text))
                              : builtin_system_digest;
    auto selected = loop_support::prepare_tools(
        spec, request, tool_selector_, discovery, gateway_.router(),
        [&](auto type, auto detail, auto kind) { emit(spec, type, std::move(detail), kind); });
    if (!selected)
        return selected.error();
    if (tool_choice_selector_) {
        try {
            auto operation = context;
            operation.operation = request.operation_id;
            auto choice = tool_choice_selector_(request, operation);
            if (!choice)
                return choice.error();
            request.tool_choice = choice.value();
            if (auto valid = validate_model_request(request); !valid)
                return valid.error();
        } catch (...) {
            return conversation_error(ErrorCode::InvalidState, "tool choice selector failed");
        }
    }
    if (config_.system_prompt) {
        emit(spec, "ConversationSystemPromptSelected",
             JsonValue::Object{{"request_id", request.request_id.to_string()},
                               {"system_template_digest",
                                request.prompt_provenance.system_template_digest.to_string()},
                               {"rendered_system_digest",
                                digest_string(config_.system_prompt->text).to_string()}},
             EventClass::Diagnostic);
    }
    return request;
}

Result<ConversationLoopResult> ConversationLoop::run(const AgentLoopSpec &spec,
                                                     const OperationContext &context) {
    ConversationLoopResult result;
    ToolDiscovery discovery(tools_.get());
    std::optional<AppendReceipt> terminal_answer;
    if (spec.goal.empty()) {
        return conversation_error(ErrorCode::InvalidArgument,
                                  "conversation goal must not be empty");
    }
    if (config_.system_prompt &&
        (config_.system_prompt->text.find_first_not_of(" \t\r\n\f\v") == std::string::npos ||
         config_.system_prompt->template_id.find_first_not_of(" \t\r\n\f\v") == std::string::npos ||
         (config_.system_prompt->template_digest &&
          *config_.system_prompt->template_digest == Hash{}))) {
        return conversation_error(ErrorCode::InvalidArgument,
                                  "invalid conversation system prompt configuration");
    }
    const bool continuous = config_.limit_mode == ConversationLimitMode::Continuous;
    if ((config_.limit_mode != ConversationLimitMode::Finite && !continuous) ||
        config_.max_output_tokens_per_turn == 0 || config_.model_call_deadline.count() <= 0 ||
        (continuous && (config_.max_history_items == 0 || config_.max_history_items > 254 ||
                        config_.max_history_bytes == 0 || config_.max_retained_turns == 0 ||
                        config_.max_tools_per_turn == 0 || config_.max_tools_per_turn > 32))) {
        return conversation_error(ErrorCode::InvalidArgument, "invalid conversation active bounds");
    }
    // Exhausting the turn budget is the default terminal; every early exit
    // assigns a specific outcome before leaving the loop.
    result.outcome = ConversationOutcome::MaxTurns;

    // Canonical tool round-trip items of the whole run, replayed into every
    // request so providers see native multi-turn tool semantics.
    std::vector<ModelInputItem> history;
    std::string feedback;
    // The standing user instructions of this run: the queued messages are
    // drained at the turn boundary and stay in context afterwards.
    std::vector<TextPart> user_instructions;
    std::optional<ModelBudget> reading_budget;
    std::uint64_t tool_executions = 0;
    std::size_t protected_items = 0;
    std::uint32_t output_continuations = 0;
    auto infer_options = config_.inference;
    infer_options.include_current_time = true;
    infer_options.replace_default_conversation_system_with_persona = !config_.system_prompt;
    bool tool_batch_started = false;
    std::string previous_call_error;
    std::uint32_t recovery_streak = 0;
    const auto can_recover = [&] {
        return continuous ? recovery_streak < config_.max_recoveries
                          : result.recoveries < config_.max_recoveries;
    };
    const auto record_recovery = [&] {
        continuous_support::add_counter(result.recoveries);
        if (continuous)
            ++recovery_streak;
    };

    const auto retain_turn = [&](ConversationTurnRecord record) {
        if (continuous) {
            emit(spec, "ConversationTurnRecorded",
                 JsonValue::Object{{"turn", continuous_support::event_counter(record.turn)},
                                   {"model_request", record.model_request.to_string()},
                                   {"summary", record.summary}},
                 EventClass::State);
            record.summary = continuous_support::bounded_text(std::move(record.summary), 4096);
            record.note = continuous_support::bounded_text(std::move(record.note), 1024);
            if (result.turns.size() == config_.max_retained_turns) {
                result.turns.erase(result.turns.begin());
                continuous_support::add_counter(result.turn_records_dropped);
            }
        }
        result.turns.push_back(std::move(record));
    };
    while (continuous || result.total_turns < config_.max_turns) {
        if (context.cancelled()) {
            result.outcome = ConversationOutcome::Cancelled;
            result.safe_summary = "cancellation requested";
            break;
        }

        if (context.expired(Timestamp::now())) {
            result.outcome = ConversationOutcome::Failed;
            result.safe_summary = "conversation deadline expired";
            break;
        }
        continuous_support::add_counter(result.total_turns);
        ConversationTurnRecord record;
        record.turn = result.total_turns;
        const auto refresh_for_input = [&] {
            if (!user_input_pending())
                return false;
            if (can_recover()) {
                record_recovery();
                record.note = "new user input; discard old completion and rebuild";
            } else {
                result.outcome = ConversationOutcome::Failed;
                result.safe_summary = "user input refresh budget exhausted";
            }
            retain_turn(std::move(record));
            return true;
        };

        // The queued user messages are drained at the turn boundary and stay
        // in context for the rest of the run (M28/DEC-068 §4.4).
        drain_user_messages(spec, user_instructions);

        if (continuation_source_) {
            auto input = collect_continuation(spec, context, false);
            if (!input) {
                result.outcome = input.error().code == ErrorCode::Cancelled
                                     ? ConversationOutcome::Cancelled
                                     : ConversationOutcome::Failed;
                result.safe_summary = input.error().safe_message;
                break;
            }
            protected_items += input.value().size();
            history.insert(history.end(), input.value().begin(), input.value().end());
        }

        // Supplied-input seam (DEC-053): resolved exactly once per assembled
        // request, after tool rounds complete and before the model call.
        const SuppliedInput supplied = resolve_supplied_input(spec);
        continuous_support::add_counter(result.supplied_input_items, supplied.accepted);
        continuous_support::add_counter(result.supplied_input_dropped, supplied.dropped);
        continuous_support::add_counter(result.supply_degradations, supplied.degraded ? 1U : 0U);
        continuous_support::add_counter(result.supplied_input_reuse_annotations,
                                        supplied.annotate_reuse ? 1U : 0U);

        // Finite keeps legacy request-only transforms. Continuous commits a
        // validated compacted replay so raw settled history cannot accumulate.
        auto transformed = apply_history_transform(spec, history, result, protected_items);
        const auto *replay = &history;
        if (transformed) {
            if (continuous) {
                history = std::move(*transformed);
            } else {
                replay = &*transformed;
            }
        }
        if (continuous || continuation_source_) {
            result.retained_history_items = history.size();
            result.retained_history_bytes =
                to_json_string(continuous_support::input_json(history)).size();
            if (history.size() > config_.max_history_items ||
                result.retained_history_bytes > config_.max_history_bytes) {
                result.outcome = ConversationOutcome::Failed;
                result.safe_summary = "history capacity exhausted after compaction";
                break;
            }
        }
        auto request =
            build_request(discovery, spec, *replay, feedback, user_instructions, supplied, context);
        if (!request) {
            result.outcome = ConversationOutcome::Failed;
            result.safe_summary = "request assembly failed: " + request.error().safe_message;
            break;
        }
        if (reading_budget)
            request.value().budget = *reading_budget;
        feedback.clear();
        record.model_request = request.value().request_id;

        OperationContext model_context = context;
        model_context.operation = request.value().operation_id;
        model_context.deadline =
            context.deadline.has_value()
                ? std::min(context.deadline.value(),
                           std::chrono::steady_clock::now() + config_.model_call_deadline)
                : std::chrono::steady_clock::now() + config_.model_call_deadline;

        if (context.cancelled_or_expired(Timestamp::now())) {
            result.outcome =
                context.cancelled() ? ConversationOutcome::Cancelled : ConversationOutcome::Failed;
            result.safe_summary = context.cancelled()
                                      ? "cancellation requested before model dispatch"
                                      : "conversation deadline expired";
            break;
        }
        if (refresh_for_input()) {
            if (result.outcome == ConversationOutcome::Failed)
                break;
            continue;
        }
        auto call = gateway_.infer(request.value(), model_context, infer_options);
        if (!call && result.total_turns == 1 && user_instructions.size() == 1 &&
            supplied.parts.empty() && history.empty() &&
            conversation_reading::overflow(call.error())) {
            auto notes = conversation_reading::read(
                gateway_, spec, request.value(), model_context, user_instructions.front().text,
                [&](JsonValue page) {
                    // Page progress is diagnostic, never a delivery or action receipt.
                    return loop_support::emit_loop_event(events_, runtime_, session_, spec,
                                                         "ConversationInputRead", std::move(page),
                                                         EventClass::State, Durability::Buffered);
                });
            if (!notes) {
                result.outcome = notes.error().code == ErrorCode::Cancelled
                                     ? ConversationOutcome::Cancelled
                                     : ConversationOutcome::Failed;
                result.safe_summary = "segmented reading failed: " + notes.error().safe_message;
                break;
            }
            reading_budget = std::move(notes.value().budget);
            user_instructions.front().text = std::move(notes.value().notes);
            record.note = "read oversized input in full before rebuilding";
            retain_turn(std::move(record));
            continue;
        }
        if (!call) {
            if (call.error().code == ErrorCode::Cancelled) {
                result.outcome = ConversationOutcome::Cancelled;
                result.safe_summary = "model call was cancelled";
                break;
            }
            if (can_recover() && (loop_support::recoverable_model_failure(call.error()) ||
                                  (!tool_batch_started &&
                                   loop_support::downgrade_stream(call.error(), infer_options)))) {
                record_recovery();
                previous_call_error = call.error().safe_message;
                record.note = "model failure; recovering: " + previous_call_error;
                retain_turn(std::move(record));
                continue;
            }
            result.outcome = ConversationOutcome::Failed;
            result.safe_summary = "model call failed: " + call.error().safe_message;
            // A circuit opening on retry must not hide the transport failure.
            if (!previous_call_error.empty() && previous_call_error != call.error().safe_message)
                result.safe_summary += " (previous attempt: " + previous_call_error + ")";
            break;
        }
        previous_call_error.clear();
        auto outcome = std::move(call).value();

        result.last_usage = outcome.response.usage;
        if (refresh_for_input()) {
            if (result.outcome == ConversationOutcome::Failed)
                break;
            continue;
        }

        if (!outcome.admitted) {
            if (outcome.context_refreshable && can_recover()) {
                record_recovery();
                record.note = "context changed; rebuilding from current state";
                retain_turn(std::move(record));
                continue;
            }
            result.outcome = ConversationOutcome::Cancelled;
            result.safe_summary = outcome.rejection_reason;
            break;
        }

        if (context.cancelled_or_expired(Timestamp::now())) {
            result.outcome =
                context.cancelled() ? ConversationOutcome::Cancelled : ConversationOutcome::Failed;
            result.safe_summary = context.cancelled()
                                      ? "model completion arrived after cancellation"
                                      : "conversation deadline expired";
            break;
        }
        const auto parse_outcome = outcome.parse.outcome;
        if (loop_support::violates_tool_choice(request.value().tool_choice, outcome)) {
            record.note = "provider did not honor the requested tool choice";
            retain_turn(std::move(record));
            if (can_recover()) {
                record_recovery();
                feedback = "Continue the task using the tool choice in the current request.";
                continue;
            }
            result.outcome = ConversationOutcome::Failed;
            result.safe_summary = "provider did not honor tool choice after recovery";
            break;
        }
        if (parse_outcome == DecisionParseOutcome::Refused ||
            parse_outcome == DecisionParseOutcome::ContentFiltered) {
            result.outcome = ConversationOutcome::Failed;
            result.safe_summary = "model refused or was filtered; no policy bypass";
            retain_turn(std::move(record));
            break;
        }
        if (parse_outcome == DecisionParseOutcome::Ambiguous) {
            // Tool-bridge rejections (calls against tools that were not
            // exposed, conflicting duplicates) surface here with a precise
            // summary: the gateway downgrades unresolved ToolProposals to
            // Ambiguous. There is no policy bypass — the loop fails closed.
            if (tools_ == nullptr && carries_tool_calls(outcome.response)) {
                result.outcome = ConversationOutcome::Failed;
                result.safe_summary = "tool proposals require a tool registry; none is attached";
            } else {
                result.outcome = ConversationOutcome::Failed;
                result.safe_summary = "model output was rejected: " + outcome.parse.safe_summary;
            }
            retain_turn(std::move(record));
            break;
        }
        // DEC follow-up to MIRA-20261009-002: a tolerated max_tokens cutoff
        // is settled by bounded continuation, not regeneration. The partial
        // protocol-allowed text is kept in the history so the model continues
        // from the cut; a reply cut off mid tool call is discarded unexecuted
        // (an Incomplete response never yields proposals, so nothing can
        // execute from it). Independent of the recovery budget; after it is
        // spent the run settles with an explicit output-limit summary.
        if (parse_outcome == DecisionParseOutcome::Incomplete &&
            outcome.response.incomplete_reason == IncompleteReason::MaxOutputTokens) {
            const auto partial_text = assistant_text(outcome.response);
            if (output_continuations < config_.max_output_continuations) {

                ++output_continuations;
                continuous_support::add_counter(result.output_continuations);
                if (!partial_text.empty()) {
                    ModelInputItem assistant;
                    assistant.role = ModelRole::Assistant;
                    TextPart kept;
                    kept.text = partial_text;
                    assistant.content.emplace_back(std::move(kept));
                    history.push_back(std::move(assistant));
                    protected_items = 1;
                    record.note = "output truncated by the token budget; continuing";
                    retain_turn(std::move(record));
                    // DEC-088: anchor the continuation at the cut so the model
                    // resumes the exact tail instead of re-deriving it. The
                    // cut lands on raw bytes, so drop any dangling UTF-8
                    // continuation bytes before the anchor travels in
                    // feedback - a sliced code point would corrupt the next
                    // request on multi-byte scripts.
                    constexpr std::size_t kAnchorChars = 50;
                    std::string anchor =
                        partial_text.size() > kAnchorChars
                            ? partial_text.substr(partial_text.size() - kAnchorChars)
                            : partial_text;
                    std::size_t begin = 0;
                    while (begin < anchor.size() &&
                           (static_cast<unsigned char>(anchor[begin]) & 0xC0) == 0x80) {
                        ++begin;
                    }
                    anchor.erase(0, begin);
                    feedback =
                        "Your previous reply was cut off by the output-token limit. Continue "
                        "from: \"" +
                        anchor +
                        "\" — do not repeat what you already wrote, just continue and finish.";
                } else if (carries_tool_calls(outcome.response)) {
                    record.note = "tool call cut off by the token budget; discarded unexecuted";
                    retain_turn(std::move(record));
                    feedback = "Your previous reply was cut off by the output-token limit while "
                               "writing a tool call. The incomplete call was discarded and NOT "
                               "executed. Either re-issue that tool call with compact arguments, "
                               "or reply with concise plain text stating the current result or "
                               "the blocking limitation.";
                } else {
                    record.note = "deliberation-only output truncated; asking for short text";
                    retain_turn(std::move(record));
                    feedback = "Your previous reply was cut off by the output-token limit during "
                               "internal deliberation before any visible content. Skip lengthy "
                               "deliberation and reply with a concise plain-text response "
                               "stating the current result or the blocking limitation.";
                }
                continue;
            }
            result.outcome = ConversationOutcome::Failed;
            result.safe_summary =
                "output-limit continuation budget exhausted; the reply was truncated at the "
                "per-call output limit";
            // DEC-065 / MIRA-20261022-001: the terminal truncation reason is a
            // structured fact, not a text anchor. Only this settle sets it; the
            // recovery-exhaustion settle below reports a different cause and
            // stays empty.
            result.terminal_incomplete_reason = IncompleteReason::MaxOutputTokens;
            if (!carries_tool_calls(outcome.response))
                result.terminal_partial_text = partial_text;
            retain_turn(std::move(record));
            break;
        }
        if (parse_outcome == DecisionParseOutcome::ToolProposals) {
            if (tools_ == nullptr) {
                result.outcome = ConversationOutcome::Failed;
                result.safe_summary = "tool proposals require a tool registry; none is attached";
                retain_turn(std::move(record));
                break;
            }
            if (!outcome.tool_proposals.has_value() || outcome.tool_proposals->proposals.empty()) {
                result.outcome = ConversationOutcome::Failed;
                result.safe_summary = "tool proposal batch carried no executable proposal";
                retain_turn(std::move(record));
                break;
            }
            const auto batch_size = outcome.tool_proposals->proposals.size();
            if ((continuous && batch_size > config_.max_tools_per_turn) ||
                (!continuous && (tool_executions > config_.max_tool_executions ||
                                 batch_size > config_.max_tool_executions - tool_executions))) {
                result.outcome = ConversationOutcome::Failed;
                result.safe_summary = continuous ? "per-turn tool capacity exhausted"
                                                 : "tool execution budget exhausted";
                retain_turn(std::move(record));
                break;
            }
            if (refresh_for_input()) {
                if (result.outcome == ConversationOutcome::Failed)
                    break;
                continue;
            }
            tool_batch_started = true;
            const auto history_start = history.size();
            const bool carries_thinking = std::any_of(
                outcome.response.output.begin(), outcome.response.output.end(),
                [](const auto &item) { return std::holds_alternative<ThinkingPart>(item); });
            // Dialects whose encoder rejects thinking replay (DEC-051) keep
            // their reasoning output observability-only (DEC-052): tool rounds
            // replay the canonical call/result items without it.
            bool thinking_replay = false;
            if (carries_thinking)
                if (const auto profile = gateway_.router().find(outcome.response.profile_id))
                    thinking_replay = dialect_accepts_thinking_replay(profile->dialect);
            if (thinking_replay) {
                ModelInputItem assistant;
                assistant.role = ModelRole::Assistant;
                std::set<std::string> echoed_calls;
                for (const auto &item : outcome.response.output) {
                    if (const auto *thinking = std::get_if<ThinkingPart>(&item))
                        assistant.content.emplace_back(*thinking);
                    else if (const auto *message = std::get_if<MessageOutput>(&item)) {
                        for (const auto &part : message->content)
                            if (const auto *text = std::get_if<OutputTextPart>(&part))
                                assistant.content.emplace_back(TextPart{text->text});
                    } else if (const auto *tool_call = std::get_if<ToolCallOutput>(&item)) {
                        // Mirror the bridge's identical-call collapse in the
                        // signed assistant group so every call has one result.
                        if (!continuous ||
                            echoed_calls.insert(tool_call->provider_call_id.value).second)
                            assistant.content.emplace_back(
                                ToolCallPart{tool_call->provider_call_id, tool_call->provider_name,
                                             tool_call->arguments, tool_call->arguments_digest});
                    }
                }
                history.push_back(std::move(assistant));
            }
            std::optional<ConversationOutcome> abort;
            std::string abort_summary;
            // DEC-104: every proposal the round processed is recorded with
            // the status the loop observed, so the replay prefix shows what
            // the assistant uttered even across a later abort.
            std::vector<SpeechCallRecord> speech_calls;
            for (const auto &proposal : outcome.tool_proposals->proposals) {
                if (context.cancelled_or_expired(Timestamp::now())) {
                    abort = context.cancelled() ? ConversationOutcome::Cancelled
                                                : ConversationOutcome::Failed;
                    abort_summary = context.cancelled()
                                        ? "cancellation requested during tool execution"
                                        : "conversation deadline expired during tool execution";
                    break;
                }
                // A fresh gateway request derives fresh operation IDs. This
                // synchronous forward-only traversal owns each proposal once;
                // historical IDs need no registry tombstones or replay path.
                const bool superseded = user_input_pending();
                auto &target = discovery.target(proposal);
                auto executed =
                    superseded   ? Result<ToolExecutionRecord>{loop_support::superseded_tool_result(
                                     proposal)}
                    : continuous ? target.execute_loop_proposal(proposal, context)
                                 : target.execute(proposal, context);
                if (!executed) {
                    abort = executed.error().code == ErrorCode::Cancelled
                                ? ConversationOutcome::Cancelled
                                : ConversationOutcome::Failed;
                    abort_summary =
                        executed.error().code == ErrorCode::Cancelled
                            ? "tool execution was cancelled"
                            : "tool execution rejected: " + executed.error().safe_message;
                    speech_calls.push_back(
                        SpeechCallRecord{proposal.wire_name, to_json_string(proposal.arguments),
                                         proposal.arguments_digest.to_string(), "not_executed"});
                    break;
                }
                if (!superseded)
                    continuous_support::add_counter(tool_executions);
                result.tool_executions = tool_executions;
                emit(spec, superseded ? "ToolSkipped" : "ToolExecuted",
                     JsonValue::Object{{"wire_name", proposal.wire_name},
                                       {"operation_id", proposal.operation_id.to_string()},
                                       {"failed", executed.value().failed},
                                       {"arguments_digest", proposal.arguments_digest.to_string()}},
                     EventClass::State);
                speech_calls.push_back(SpeechCallRecord{proposal.wire_name,
                                                        to_json_string(proposal.arguments),
                                                        proposal.arguments_digest.to_string(),
                                                        superseded                ? "skipped"
                                                        : executed.value().failed ? "failed"
                                                                                  : "executed"});
                if (!record.summary.empty()) {
                    record.summary += ";";
                }
                record.summary += "tool:" + proposal.wire_name;
                // The canonical round trip: echo the call, then carry the
                // result — the provider pairs them by call id.
                if (!thinking_replay)
                    history.push_back(make_tool_call_item(proposal));
                history.push_back(make_tool_result_item(executed.value()));
            }
            // DEC-104: one speech event per turn, after the round closed so
            // the statuses are final.
            emit(spec, "AssistantSpeech",
                 assistant_speech_payload(record.turn, assistant_text(outcome.response),
                                          speech_calls),
                 EventClass::State);
            if (abort.has_value()) {
                result.outcome = *abort;
                result.safe_summary = std::move(abort_summary);
                retain_turn(std::move(record));
                break;
            }
            if (continuous) {
                recovery_streak = 0;
                output_continuations = 0;
            }
            protected_items = history.size() - history_start;
            record.note = "executed tool round; awaiting model continuation";
            retain_turn(std::move(record));
            continue;
        }

        // Text modes: a plain text answer is the terminal state; there is no
        // device verification and no forced decision JSON (DEC-047).
        // DEC-066: an incomplete output is never an answer. The provider says
        // the reply did not finish, so its text is a fragment - a filtered or
        // context-cut reply included. Reporting that fragment as the terminal
        // answer would present unfinished output as a completed answer, so an
        // incomplete response takes the recovery path below instead.
        auto answer = parse_outcome == DecisionParseOutcome::Incomplete
                          ? std::string{}
                          : assistant_text(outcome.response);
        if (!answer.empty()) {
            if (continuation_source_) {
                auto input = collect_continuation(spec, context, true);
                if (!input) {
                    result.outcome = input.error().code == ErrorCode::Cancelled
                                         ? ConversationOutcome::Cancelled
                                         : ConversationOutcome::Failed;
                    result.safe_summary = input.error().safe_message;
                    retain_turn(std::move(record));
                    break;
                }
                if (!input.value().empty()) {
                    ModelInputItem provisional;
                    provisional.role = ModelRole::Assistant;
                    provisional.authority = Sensitivity::Internal;
                    provisional.provenance.source = "mira.conversation-loop.yield.v1";
                    if (const auto profile = gateway_.router().find(outcome.response.profile_id);
                        profile && dialect_accepts_thinking_replay(profile->dialect)) {
                        for (const auto &item : outcome.response.output) {
                            if (const auto *thinking = std::get_if<ThinkingPart>(&item))
                                provisional.content.emplace_back(*thinking);
                        }
                    }
                    TextPart part;
                    part.text = std::move(answer);
                    part.sensitivity = Sensitivity::Internal;
                    provisional.content.emplace_back(std::move(part));
                    history.push_back(std::move(provisional));
                    history.insert(history.end(), input.value().begin(), input.value().end());
                    protected_items = 1 + input.value().size();
                    record.summary = "continuation";
                    retain_turn(std::move(record));
                    continue;
                }
            }
            if (refresh_for_input()) {
                if (result.outcome == ConversationOutcome::Failed)
                    break;
                continue;
            }
            record.summary = "answer";
            // DEC-104: the terminal answer is the assistant's own speech;
            // record it as such before it moves into the run result.
            terminal_answer =
                emit(spec, "AssistantSpeech", assistant_speech_payload(record.turn, answer, {}),
                     EventClass::State, &result.answer_event);
            retain_turn(std::move(record));
            result.outcome = ConversationOutcome::Answered;
            result.answer = std::move(answer);
            result.safe_summary = "model returned a terminal text answer";
            break;
        }
        // No usable output (empty text, incomplete or unusable shapes):
        // recover once with explicit feedback, then fail closed.
        if (can_recover()) {
            record_recovery();
            // MaxOutputTokens cutoffs never reach this block: they settle by
            // bounded continuation above. What is left here is an empty or
            // otherwise unusable reply, or a cutoff the provider attributed
            // to something other than the output limit (ContextWindow/Other,
            // or no reason at all). The guidance names the cause the provider
            // actually reported - claiming an output-token limit it never
            // reported would send the retry after the wrong problem.
            if (parse_outcome == DecisionParseOutcome::Incomplete) {
                const auto reason = outcome.response.incomplete_reason;
                if (reason.has_value() && *reason == IncompleteReason::ContextWindow) {
                    record.note = "output incomplete (context window); recovering";
                    retain_turn(std::move(record));
                    feedback = "Your previous reply did not complete because the context "
                               "window was exhausted. Reply with a concise plain-text "
                               "response only: no tool calls, no long deliberation, and no "
                               "repetition of earlier content — state the current result or "
                               "the blocking limitation in a few sentences.";
                } else {
                    record.note = reason.has_value()
                                      ? "output incomplete (" + incomplete_reason_name(*reason) +
                                            "); recovering"
                                      : "output incomplete; recovering";
                    retain_turn(std::move(record));
                    feedback = "Your previous reply did not complete before it was cut "
                               "off. Reply again with a concise plain-text response only: "
                               "no tool calls and no long deliberation — state the current "
                               "result or the blocking limitation in a few sentences.";
                }
            } else {
                record.note = "no usable answer text; recovering";
                retain_turn(std::move(record));
                feedback = "The previous reply carried no answer text. Answer the request "
                           "directly with text.";
            }
            continue;
        }
        result.outcome = ConversationOutcome::Failed;
        // DEC-066: the terminal failure of an incomplete output carries the
        // reason the provider reported, so the new failure class stays
        // observable instead of collapsing into an unexplained Failed. A
        // provider that reported no reason leaves the field empty.
        if (parse_outcome == DecisionParseOutcome::Incomplete &&
            outcome.response.incomplete_reason.has_value()) {
            result.terminal_incomplete_reason = outcome.response.incomplete_reason;
        }
        result.safe_summary = parse_outcome == DecisionParseOutcome::Incomplete
                                  ? "model output remained incomplete after recovery budget"
                                  : "model output carried no answer text";
        retain_turn(std::move(record));
        break;
    }

    if (result.outcome == ConversationOutcome::MaxTurns && result.safe_summary.empty()) {
        result.safe_summary = "turn budget exhausted before a final answer";
    }
    // DEC-065 / MIRA-20261022-001: the settled payload carries the truncation
    // counters, so an event-only consumer can tell an output-limit exhaustion
    // from any other Failed settle without holding the loop result. The
    // incomplete_reason key is present only when the terminal truncation reason
    // is set - absence means "not an output-limit termination", never an empty
    // reason.
    JsonValue::Object settled{
        {"outcome", conversation_outcome_name(result.outcome)},
        {"turns", static_cast<std::int64_t>(result.turns.size())},
        {"total_turns", continuous_support::event_counter(result.total_turns)},
        {"recoveries", continuous_support::event_counter(result.recoveries)},
        {"tool_executions", continuous_support::event_counter(result.tool_executions)},
        {"turn_records_dropped", continuous_support::event_counter(result.turn_records_dropped)},
        {"output_continuations", continuous_support::event_counter(result.output_continuations)}};
    if (result.terminal_incomplete_reason.has_value()) {
        settled.emplace_back("incomplete_reason",
                             incomplete_reason_name(*result.terminal_incomplete_reason));
    }
    if (terminal_answer) {
        settled.emplace_back("answer_event", terminal_answer->event_id.to_string());
        settled.emplace_back("answer_sequence",
                             continuous_support::event_counter(terminal_answer->session_sequence));
    }
    result.settlement_receipt = emit(spec, "ConversationSettled", JsonValue{std::move(settled)},
                                     EventClass::State, &result.settlement_event);

    return result;
}

} // namespace mira

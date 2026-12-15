#include <mira/agent_loop.hpp>
#include <mira/context_working_context.hpp>
#include <mira/model_digest.hpp>
#include <mira/resident_observation.hpp>
#include <mira/scene_world.hpp>

#include <algorithm>
#include <chrono>
#include <string>
#include <utility>
#include <vector>

#include "loop_support.hpp"

namespace mira {
namespace {

[[nodiscard]] std::string format_coordinate(double value) {
    char buffer[32];
    const int length = std::snprintf(buffer, sizeof(buffer), "%.4f", value);
    return length > 0 ? std::string(buffer, static_cast<std::size_t>(length)) : std::string("0");
}

[[nodiscard]] std::optional<double> decision_number(const JsonValue &decision, const char *key) {
    const auto *field = decision.find(key);
    if (field == nullptr || !field->is_number()) {
        return std::nullopt;
    }
    return field->as_number();
}

[[nodiscard]] std::optional<std::string> decision_string(const JsonValue &decision,
                                                         const char *key) {
    const auto *field = decision.find(key);
    if (field == nullptr || !field->is_string()) {
        return std::nullopt;
    }
    return *field->as_string();
}

[[nodiscard]] bool canonical_range(double value) { return value >= 0.0 && value <= 1.0; }

[[nodiscard]] Error loop_error(ErrorCode code, std::string message) {
    Error error;
    error.code = code;
    error.domain = "mira.agent_loop";
    error.safe_message = std::move(message);
    return error;
}

[[nodiscard]] std::string summarize_action(const InputSequence &sequence) {
    if (sequence.events.empty()) {
        return "none";
    }
    std::string summary;
    for (std::size_t index = 0; index < sequence.events.size(); ++index) {
        if (index > 0) {
            summary += ";";
        }
        summary += sequence.events[index].kind;
    }
    return summary;
}

} // namespace

JsonSchema agent_decision_schema() {
    auto parsed = parse_json(R"json({
        "$schema": "https://json-schema.org/draft/2020-12/schema",
        "type": "object",
        "properties": {
            "action": {
                "type": "string",
                "enum": ["tap", "long_press", "swipe", "type", "back", "home", "done", "fail"]
            },
            "x": {"type": "number", "minimum": 0, "maximum": 1},
            "y": {"type": "number", "minimum": 0, "maximum": 1},
            "end_x": {"type": "number", "minimum": 0, "maximum": 1},
            "end_y": {"type": "number", "minimum": 0, "maximum": 1},
            "text": {"type": "string", "maxLength": 4096},
            "reason": {"type": "string", "maxLength": 2048}
        },
        "required": ["action", "reason"],
        "additionalProperties": false
    })json");
    return JsonSchema{std::move(parsed).value()};
}

std::string loop_outcome_name(LoopOutcome outcome) {
    switch (outcome) {
    case LoopOutcome::Completed:
        return "Completed";
    case LoopOutcome::Failed:
        return "Failed";
    case LoopOutcome::Cancelled:
        return "Cancelled";
    case LoopOutcome::MaxSteps:
        return "MaxSteps";
    }
    return "Failed";
}

ModelDoneVerifier::Verdict ModelDoneVerifier::verify(const Observation &,
                                                     const DecisionCandidate &decision) {
    const auto action = decision_string(decision.value, "action");
    if (!action.has_value()) {
        return Verdict::Invalid;
    }
    return *action == "done" ? Verdict::Satisfied : Verdict::NotSatisfied;
}

Result<InputSequence> compile_discrete_action(const JsonValue &decision) {
    const auto action = decision_string(decision, "action");
    if (!action.has_value()) {
        return loop_error(ErrorCode::InvalidModelOutput, "decision carries no action");
    }
    InputSequence sequence;
    InputEvent event;
    event.kind = *action;
    if (*action == "tap" || *action == "long_press") {
        const auto x = decision_number(decision, "x");
        const auto y = decision_number(decision, "y");
        if (!x.has_value() || !y.has_value() || !canonical_range(*x) || !canonical_range(*y)) {
            return loop_error(ErrorCode::InvalidModelOutput,
                              "point action requires canonical x and y coordinates");
        }
        event.payload = format_coordinate(*x) + "," + format_coordinate(*y);
    } else if (*action == "swipe") {
        const auto x = decision_number(decision, "x");
        const auto y = decision_number(decision, "y");
        const auto end_x = decision_number(decision, "end_x");
        const auto end_y = decision_number(decision, "end_y");
        if (!x.has_value() || !y.has_value() || !end_x.has_value() || !end_y.has_value() ||
            !canonical_range(*x) || !canonical_range(*y) || !canonical_range(*end_x) ||
            !canonical_range(*end_y)) {
            return loop_error(ErrorCode::InvalidModelOutput,
                              "swipe requires four canonical coordinates");
        }
        event.payload = format_coordinate(*x) + "," + format_coordinate(*y) + "," +
                        format_coordinate(*end_x) + "," + format_coordinate(*end_y);
    } else if (*action == "type") {
        const auto text = decision_string(decision, "text");
        if (!text.has_value() || text->empty()) {
            return loop_error(ErrorCode::InvalidModelOutput, "type action requires text");
        }
        event.payload = *text;
    } else if (*action == "back" || *action == "home") {
        event.payload.clear();
    } else if (*action == "done" || *action == "fail") {
        sequence.events.clear();
        return sequence; // Terminal intents compile to no input.
    } else {
        return loop_error(ErrorCode::InvalidModelOutput, "decision action is unknown");
    }
    sequence.events.push_back(std::move(event));
    return sequence;
}

AgentLoop::AgentLoop(std::shared_ptr<IEnvironment> environment, ModelGateway &gateway,
                     AgentLoopConfig config)
    : environment_(std::move(environment)), gateway_(gateway), config_(config) {}

void AgentLoop::set_event_store(std::shared_ptr<IEventStore> events, RuntimeId runtime,
                                SessionId session) {
    events_ = std::move(events);
    runtime_ = runtime;
    session_ = session;
}

void AgentLoop::set_tool_registry(std::shared_ptr<BuiltinToolRegistry> tools) {
    tools_ = std::move(tools);
}

void AgentLoop::set_tool_selector(ToolSelector selector) { tool_selector_ = std::move(selector); }

void AgentLoop::set_action_dispatcher(std::shared_ptr<JournaledActionDispatcher> dispatcher) {
    action_dispatcher_ = std::move(dispatcher);
}

Result<void> WorkingContextSeamOptions::validate() const {
    if (max_items == 0 || max_chars == 0) {
        return loop_error(ErrorCode::InvalidArgument, "seam bounds must be positive");
    }
    return Result<void>{};
}

void AgentLoop::set_working_context_supplier(WorkingContextSupplier supplier,
                                             WorkingContextSeamOptions options) {
    working_context_supplier_ = std::move(supplier);
    seam_options_ = options;
}

Result<void> AgentLoop::enqueue_user_message(std::string message) {
    return loop_support::enqueue_user_message(pending_mutex_, pending_user_messages_,
                                              config_.max_pending_user_messages, std::move(message),
                                              loop_error);
}

bool AgentLoop::user_input_pending() {
    std::lock_guard lock(pending_mutex_);
    return !pending_user_messages_.empty();
}

void AgentLoop::drain_user_messages(const AgentLoopSpec &spec,
                                    std::vector<TextPart> &user_instructions) {
    loop_support::drain_user_messages(
        pending_mutex_, pending_user_messages_, user_instructions, [&](JsonValue summary) {
            emit(spec, "UserMessageInjected", std::move(summary), EventClass::State);
        });
}

void AgentLoop::emit(const AgentLoopSpec &spec, std::string type, JsonValue summary,
                     EventClass classification) const {
    loop_support::emit_loop_event(events_, runtime_, session_, spec, std::move(type),
                                  std::move(summary), classification);
}

Result<Observation> AgentLoop::observe_once(const AgentLoopSpec &spec,
                                            const OperationContext &context, ObservationMode mode) {
    ObservationRequest request;
    request.mode = mode;
    request.max_age = config_.observation_max_age;
    OperationContext observe_context = context;
    observe_context.session = spec.session_id;
    observe_context.task = spec.task_id;
    observe_context.operation = OperationId::generate();
    observe_context.started_at = Timestamp::now();
    const auto capabilities = environment_->capabilities();
    if (!capabilities.screen_capture && capabilities.perception_sources)
        return perception::observe_scene(*environment_, request, observe_context);
    if (mode == ObservationMode::Full) {
        request.required.screen = true;
    } else if (mode == ObservationMode::Verification) {
        // Verification evidence must be declared, not implied: fail-closed
        // hosts (e.g. the Android adapter) reject component-less requests,
        // and a zero-component observe would fail every post-action and
        // done-claim check. The screen is best effort — capture failures
        // degrade through observation quality instead of failing the step.
        request.optional.screen = true;
    }
    return environment_->observe(request, observe_context);
}

std::optional<ModelInputItem> AgentLoop::build_working_context_block(const AgentLoopSpec &spec) {
    if (working_context_supplier_ == nullptr) {
        return std::nullopt;
    }
    if (!seam_options_.validate().has_value()) {
        // Misconfigured bounds are a wiring error: degrade visibly instead of
        // rendering an unbounded block (RULE-08).
        emit(spec, "WorkingContextSeamDegraded",
             JsonValue::Object{{"reason", std::string("invalid-seam-options")}}, EventClass::State);
        return std::nullopt;
    }
    // Exactly one supply call per assembled request; the loop never caches
    // snapshot content across steps — each request re-reads the committed
    // projection (plan §4.2).
    Result<std::optional<WorkingContextSnapshot>> supplied{std::optional<WorkingContextSnapshot>{}};
    try {
        supplied = working_context_supplier_();
    } catch (const std::exception &) {
        // Host callback discipline: an exception is isolated into a
        // diagnostic and never escapes into request assembly. Only the
        // sanitized reason rides the event surface, never exception text.
        emit(spec, "WorkingContextSeamDegraded",
             JsonValue::Object{{"reason", std::string("supplier-exception")}}, EventClass::State);
        return std::nullopt;
    } catch (...) {
        emit(spec, "WorkingContextSeamDegraded",
             JsonValue::Object{{"reason", std::string("supplier-exception")}}, EventClass::State);
        return std::nullopt;
    }
    if (!supplied.has_value()) {
        emit(spec, "WorkingContextSeamDegraded",
             JsonValue::Object{{"reason", std::string("supplier-error")},
                               {"code", static_cast<std::int64_t>(supplied.error().code)}},
             EventClass::State);
        return std::nullopt;
    }
    if (!supplied.value().has_value()) {
        // Normal empty state: zero entries, zero diagnostics.
        return std::nullopt;
    }
    const auto &snapshot = *supplied.value();
    // Identity gate: only a snapshot of exactly this task frame is injected;
    // any other frame (foreign session or task, stale task epoch) is skipped
    // and counted. The environment epoch is deliberately not compared — the
    // loop does not hold it; hosts gate it inside the callback.
    if (snapshot.session_id != spec.session_id || snapshot.task_id != spec.task_id ||
        snapshot.task_epoch != spec.task_epoch) {
        emit(spec, "WorkingContextSeamSkipped",
             JsonValue::Object{{"reason", std::string("identity-mismatch")}}, EventClass::State);
        return std::nullopt;
    }
    // Layer 0 is the only admission conversion (DEC-035): the seam renders
    // its product deterministically and never derives a second mapping.
    const auto entries = context_items_from_working_context(snapshot);
    if (entries.empty()) {
        return std::nullopt;
    }
    // Deterministic labeled block: a short identity header carries the epoch
    // annotation (auditable on the wire), then one line per entry in the
    // fixed conversion order; bounds truncate in that same order and append
    // the frozen marker (RULE-08).
    std::string text = "[working context v1|wm=" + std::to_string(snapshot.through_event_sequence) +
                       "|task_epoch=" + std::to_string(snapshot.task_epoch) +
                       "|env_epoch=" + std::to_string(snapshot.environment_epoch) + "]";
    bool truncated = false;
    std::size_t kept = 0;
    for (const auto &entry : entries) {
        if (kept >= seam_options_.max_items) {
            truncated = true;
            break;
        }
        std::string line = "- ";
        if (!entry.content.empty()) {
            if (const auto *part = std::get_if<TextPart>(&entry.content.front())) {
                line += part->text;
            }
        }
        if (text.size() + 1 + line.size() > seam_options_.max_chars) {
            truncated = true;
            break;
        }
        text += '\n';
        text += line;
        ++kept;
    }
    if (truncated) {
        text += "\n[working context truncated]";
    }
    // Untrusted-derived projection: never a System role (RULE-09 discipline
    // on the request wire, frozen source label).
    ModelInputItem seam_item;
    seam_item.role = ModelRole::User;
    seam_item.provenance.source = "mira.agent-loop.working-context.v1";
    seam_item.authority = Sensitivity::Internal;
    TextPart seam_text;
    seam_text.text = std::move(text);
    seam_text.sensitivity = Sensitivity::Internal;
    seam_item.content.emplace_back(std::move(seam_text));
    return seam_item;
}

Result<ModelRequest>
AgentLoop::build_request(const AgentLoopSpec &spec, const Observation &observation,
                         const std::string &extra_instruction,
                         const std::vector<TextPart> &user_instructions,
                         const std::vector<ToolExecutionRecord> &tool_results) {
    const auto schema = agent_decision_schema();
    // Tools are exposed as a deterministic registry snapshot so proposal
    // resolution can fail closed against exactly what the model saw (DEC-015).
    ModelRequest request = loop_support::begin_model_request(spec, tools_.get());

    ModelInputItem system_item;
    system_item.role = ModelRole::System;
    system_item.provenance.source = "mira.agent-loop.system.v1";
    system_item.authority = Sensitivity::Internal;
    TextPart system_text;
    system_text.text = "You are Mira, a device agent. Decide exactly one discrete action per "
                       "turn as JSON matching the decision schema. Use canonical coordinates in "
                       "[0,1]. Return action \"done\" only when the goal is achieved or \"fail\" "
                       "when it cannot be achieved.";
    if (!request.tools.empty()) {
        system_text.text += " You may also call the exposed tools when a whole bounded operation "
                            "fits a tool better than a single input event; tool results arrive "
                            "on your next turn.";
    }
    system_text.sensitivity = Sensitivity::Internal;
    system_item.content.emplace_back(std::move(system_text));

    ModelInputItem user_item;
    user_item.role = ModelRole::User;
    user_item.provenance.source = "mira.agent-loop.context.v1";
    user_item.authority = Sensitivity::Internal;
    TextPart goal_text;
    goal_text.text = "Goal: " + spec.goal;
    goal_text.sensitivity = Sensitivity::Internal;
    user_item.content.emplace_back(std::move(goal_text));

    // User follow-ups are standing instructions: once injected they stay in
    // context for the rest of the run so an adjustment cannot vanish after a
    // single turn (DEC-016).
    for (const auto &message : user_instructions) {
        TextPart follow_up;
        follow_up.text = "User follow-up: " + message.text;
        follow_up.context_times = message.context_times;
        follow_up.sensitivity = Sensitivity::Internal;
        user_item.content.emplace_back(std::move(follow_up));
    }

    // Tool results are untrusted external data: labeled by provenance source,
    // never promoted to system authority (RULE-09). Bounded per record and in
    // total so a chatty tool cannot crowd out the observation.
    std::optional<ModelInputItem> tool_item;
    if (!tool_results.empty()) {
        std::string joined;
        for (const auto &record : tool_results) {
            std::string line = "tool '" + record.tool_id.to_string() + "' (call " +
                               record.provider_call_id.value + ")";
            if (record.failed) {
                line += " failed: " + record.safe_error_summary;
            } else {
                auto serialized = to_json_string(record.result);
                if (serialized.size() > 2048) {
                    serialized.resize(2048);
                    serialized += " [truncated]";
                }
                line += " returned: " + serialized;
            }
            if (joined.size() + line.size() > 8192) {
                joined += " [further tool results truncated]";
                break;
            }
            if (!joined.empty()) {
                joined += "\n";
            }
            joined += line;
        }
        tool_item.emplace();
        tool_item->role = ModelRole::User;
        tool_item->provenance.source = "mira.agent-loop.tool-result.v1";
        tool_item->authority = Sensitivity::Internal;
        TextPart tool_text;
        tool_text.text = "Tool results from the previous turn:\n" + joined;
        tool_text.sensitivity = Sensitivity::Internal;
        tool_item->content.emplace_back(std::move(tool_text));
    }

    if (observation.screen.has_value()) {
        const auto &screen = observation.screen->value;
        ArtifactRef reference;
        reference.id = screen.payload_artifact;
        // Wire metadata comes from the published artifact record, never from
        // an assumed raw-frame layout: hosts that transcode captures to
        // PNG/JPEG keep control of the wire media type and size, and the
        // inline-size gate sees the real payload size (DEC-013). The digest
        // travels with the reference because content-addressed consumers
        // rebuild their descriptor from it and fail closed on any mismatch.
        reference.media_type = screen.payload_media_type;
        reference.sensitivity = Sensitivity::Internal;
        reference.byte_size = screen.payload_byte_size;
        reference.digest = screen.payload_digest;
        ImagePart image;
        image.source = reference;
        image.detail = ImageDetail::Low;
        image.media_type = reference.media_type;
        user_item.content.emplace_back(std::move(image));
    }

    if (!observation.screen && !observation.perception.empty()) {
        // Keep observed labels as untrusted data, separate from instructions.
        TextPart scene;
        scene.sensitivity = Sensitivity::Internal;
        scene.text = "Untrusted visual observations (image-local bounds, no input handles):";
        auto world = perception::project_scene(observation);
        if (!world)
            return world.error();
        std::size_t index = 0;
        for (const auto &entity : world.value().entities) {
            const auto &v = observation.perception[index++].value;
            const auto &b = entity.element.bounds;
            if (v.kind.size() + v.label.size() > 4096) {
                scene.text += "\n[remaining observations omitted]";
                break;
            }
            auto line = to_json_string(
                JsonValue::Object{{"kind", v.kind},
                                  {"label", v.label},
                                  {"bounds", JsonValue::Array{b.left, b.top, b.right, b.bottom}}});
            if (scene.text.size() + line.size() > 8192) {
                scene.text += "\n[remaining observations omitted]";
                break;
            }
            scene.text += "\n" + line;
        }
        user_item.content.emplace_back(std::move(scene));
    }

    if (observation.structure.has_value()) {
        // UI text is untrusted observation data, never authority.
        std::string summary;
        for (const auto &node : observation.structure->value.nodes) {
            if (node.text.empty()) {
                continue;
            }
            if (summary.size() > 2048) {
                summary += " [truncated]";
                break;
            }
            if (!summary.empty()) {
                summary += " | ";
            }
            summary += node.text;
        }
        if (!summary.empty()) {
            TextPart ui_text;
            ui_text.text = "Observed UI text: " + summary;
            ui_text.sensitivity = Sensitivity::Internal;
            user_item.content.emplace_back(std::move(ui_text));
        }
    }

    if (!extra_instruction.empty()) {
        TextPart extra;
        extra.text = extra_instruction;
        extra.sensitivity = Sensitivity::Internal;
        user_item.content.emplace_back(std::move(extra));
    }

    request.input = {std::move(system_item), std::move(user_item)};
    // M25 (DEC-045): the snapshot seam block rides between the user context
    // block and any tool result block (frozen position).
    if (auto seam_item = build_working_context_block(spec)) {
        request.input.push_back(std::move(*seam_item));
    }
    if (tool_item.has_value()) {
        request.input.push_back(std::move(*tool_item));
    }
    request.output_contract.mode = OutputMode::StrictJsonSchema;
    request.output_contract.schema_id =
        SchemaId::parse("6d6972612d6465636973696f6e2d7631").value_or(SchemaId{});
    request.output_contract.schema_version = SemanticVersion{1, 0, 0};
    request.output_contract.schema = schema;
    request.output_contract.canonical_schema_digest = canonical_json_digest(schema.root);

    // Per-step generation bound plus the whole-loop envelope: the gateway
    // ledger accumulates per task, so the request budget must describe the
    // remaining loop capacity, not a single step.
    request.generation.max_output_tokens = 512;
    request.budget.max_output_tokens = 512ULL * (static_cast<std::uint64_t>(config_.max_steps) +
                                                 config_.max_recoveries_per_step + 1);
    request.budget.max_requests = config_.max_steps + config_.max_recoveries_per_step + 1;
    request.data_policy.store = false;
    request.prompt_provenance.system_template_digest = digest_string("mira.agent-loop.system.v1");
    request.prompt_provenance.decision_schema_digest =
        request.output_contract.canonical_schema_digest;
    if (tool_selector_) {
        const auto available = request.tools.size();
        auto selected = loop_support::select_tools(spec, request, tool_selector_);
        emit(spec, selected ? "ModelToolsSelected" : "ModelToolSelectionFailed",
             loop_support::selection_detail(request, available, selected),
             selected ? EventClass::State : EventClass::Diagnostic);
        if (!selected) {
            return selected.error();
        }
    }
    return request;
}

Result<AgentLoopResult> AgentLoop::run(const AgentLoopSpec &spec, const OperationContext &context,
                                       ILoopVerifier &verifier) {
    AgentLoopResult result;
    if (spec.goal.empty()) {
        return loop_error(ErrorCode::InvalidArgument, "loop goal must not be empty");
    }
    // Exhausting the step budget is the default terminal; every early exit
    // assigns a specific outcome before leaving the loop.
    result.outcome = LoopOutcome::MaxSteps;

    RepairBudget repair_budget{};
    std::string feedback;
    // Standing user follow-ups (drained at step boundaries) and the tool
    // results of the previous round, both carried into the next request.
    std::vector<TextPart> user_instructions;
    std::vector<ToolExecutionRecord> tool_results;
    std::uint32_t tool_executions = 0;

    for (std::uint32_t step = 1; step <= config_.max_steps; ++step) {
        if (context.cancelled()) {
            result.outcome = LoopOutcome::Cancelled;
            result.safe_summary = "cancellation requested";
            emit(spec, "LoopSettled",
                 JsonValue::Object{{"outcome", loop_outcome_name(result.outcome)}},
                 EventClass::State);
            return result;
        }

        drain_user_messages(spec, user_instructions);

        LoopStepRecord record;
        record.step = step;
        const auto refresh_for_input = [&] {
            if (!user_input_pending())
                return false;
            if (result.recoveries >= config_.max_recoveries_per_step) {
                result.outcome = LoopOutcome::Failed;
                result.safe_summary = "user input refresh budget exhausted";
            } else {
                ++result.recoveries;
                record.phase = StepPhase::Recovering;
                record.note = "new user input; discard old decision and observe again";
            }
            result.steps.push_back(std::move(record));
            return true;
        };

        // --- Observe -----------------------------------------------------
        auto observation = observe_once(spec, context, ObservationMode::Full);
        if (!observation) {
            if (observation.error().retryable &&
                result.recoveries < config_.max_recoveries_per_step) {
                ++result.recoveries;
                record.phase = StepPhase::Recovering;
                record.note = "observation failed; recovering";
                result.steps.push_back(std::move(record));
                continue;
            }
            result.outcome = LoopOutcome::Failed;
            result.safe_summary = "observation failed: " + observation.error().safe_message;
            break;
        }
        record.observation = observation.value().id;
        const auto verify_current_source = [&]() -> Result<Observation> {
            auto next = observe_once(spec, context, ObservationMode::Verification);
            const auto &prior = observation.value();
            if (!next || prior.screen || prior.perception.empty())
                return next;
            const auto &fresh = next.value();
            if (fresh.perception.empty() || fresh.environment_epoch != prior.environment_epoch ||
                fresh.perception.front().provenance.source !=
                    prior.perception.front().provenance.source)
                return loop_error(ErrorCode::StaleObservation, "perception source changed");
            return next;
        };

        // --- Reason / Plan -----------------------------------------------
        auto request =
            build_request(spec, observation.value(), feedback, user_instructions, tool_results);
        if (!request) {
            result.outcome = LoopOutcome::Failed;
            result.safe_summary = "request assembly failed";
            break;
        }
        feedback.clear();
        record.model_request = request.value().request_id;

        OperationContext model_context = context;
        model_context.operation = request.value().operation_id;
        model_context.deadline =
            context.deadline.has_value()
                ? std::min(context.deadline.value(),
                           std::chrono::steady_clock::now() + config_.model_call_deadline)
                : std::chrono::steady_clock::now() + config_.model_call_deadline;

        if (refresh_for_input()) {
            if (result.outcome == LoopOutcome::Failed)
                break;
            continue;
        }

        auto call = gateway_.infer(request.value(), model_context, {.include_current_time = true});
        if (!call) {
            if (call.error().code == ErrorCode::Cancelled) {
                result.outcome = LoopOutcome::Cancelled;
                result.safe_summary = "model call was cancelled";
                break;
            }
            if (loop_support::recoverable_model_failure(call.error()) &&
                result.recoveries < config_.max_recoveries_per_step) {
                ++result.recoveries;
                record.phase = StepPhase::Recovering;
                record.note = "model failure; recovering: " + call.error().safe_message;
                result.steps.push_back(std::move(record));
                continue;
            }
            result.outcome = LoopOutcome::Failed;
            result.safe_summary = "model call failed: " + call.error().safe_message;
            break;
        }
        auto outcome = std::move(call).value();
        if (refresh_for_input()) {
            if (result.outcome == LoopOutcome::Failed)
                break;
            continue;
        }
        if (!outcome.admitted) {
            if (outcome.context_refreshable &&
                result.recoveries < config_.max_recoveries_per_step) {
                ++result.recoveries;
                record.phase = StepPhase::Recovering;
                record.note = "context changed; observing again before reasoning";
                result.steps.push_back(std::move(record));
                continue;
            }
            result.outcome = LoopOutcome::Cancelled;
            result.safe_summary = outcome.rejection_reason;
            break;
        }
        if (context.cancelled_or_expired(Timestamp::now())) {
            result.outcome = context.cancelled() ? LoopOutcome::Cancelled : LoopOutcome::Failed;
            result.safe_summary = "model result arrived after cancellation or deadline";
            break;
        }
        record.phase = StepPhase::Reasoned;

        // --- Bounded schema repair ---------------------------------------
        const RepairPolicy repair_policy{1, 2048};
        if (outcome.parse.outcome == DecisionParseOutcome::Malformed &&
            !repair_budget.exhausted(repair_policy)) {
            auto repair = build_schema_repair_request(request.value(), outcome.parse, repair_policy,
                                                      repair_budget);
            if (repair) {
                repair_budget.attempts_used += 1;
                result.repairs += 1;
                OperationContext repair_context = model_context;
                repair_context.operation = repair.value().operation_id;
                auto repair_call =
                    gateway_.infer(repair.value(), repair_context, {.include_current_time = true});
                if (repair_call && !repair_call.value().admitted) {
                    if (repair_call.value().context_refreshable &&
                        result.recoveries < config_.max_recoveries_per_step) {
                        ++result.recoveries;
                        record.phase = StepPhase::Recovering;
                        record.note = "context changed during repair; observing again";
                        result.steps.push_back(std::move(record));
                        continue;
                    }
                    result.outcome = LoopOutcome::Cancelled;
                    result.safe_summary = repair_call.value().rejection_reason;
                    break;
                }
                if (repair_call && repair_call.value().admitted &&
                    repair_call.value().parse.outcome == DecisionParseOutcome::Decision) {
                    outcome = std::move(repair_call).value();
                }
            }
        }

        // Also covers input accepted during schema repair. The previous
        // tool results stay available until a current completion is usable.
        if (refresh_for_input()) {
            if (result.outcome == LoopOutcome::Failed)
                break;
            continue;
        }
        const auto parse_outcome = outcome.parse.outcome;
        if (parse_outcome == DecisionParseOutcome::Refused ||
            parse_outcome == DecisionParseOutcome::ContentFiltered) {
            result.outcome = LoopOutcome::Failed;
            result.safe_summary = "model refused or was filtered; no policy bypass";
            result.steps.push_back(std::move(record));
            break;
        }
        if (parse_outcome == DecisionParseOutcome::ToolProposals) {
            // Tool round (DEC-015): execute the resolved proposals through the
            // BuiltIn boundary, then feed the results back on the next turn.
            // Registry-level rejections fail closed; model-attributable tool
            // failures ride back as failed records for the model to repair.
            if (tools_ == nullptr) {
                result.outcome = LoopOutcome::Failed;
                result.safe_summary = "tool proposals require a tool registry; none is attached";
                result.steps.push_back(std::move(record));
                break;
            }
            if (!outcome.tool_proposals.has_value() || outcome.tool_proposals->proposals.empty()) {
                result.outcome = LoopOutcome::Failed;
                result.safe_summary = "tool proposal batch carried no executable proposal";
                result.steps.push_back(std::move(record));
                break;
            }
            if (tool_executions +
                    static_cast<std::uint32_t>(outcome.tool_proposals->proposals.size()) >
                config_.max_tool_executions) {
                result.outcome = LoopOutcome::Failed;
                result.safe_summary = "tool execution budget exhausted";
                result.steps.push_back(std::move(record));
                break;
            }
            if (refresh_for_input()) {
                if (result.outcome == LoopOutcome::Failed)
                    break;
                continue;
            }
            tool_results.clear();
            std::uint32_t failures = 0;
            std::optional<LoopOutcome> abort;
            std::string abort_summary;
            for (const auto &proposal : outcome.tool_proposals->proposals) {
                if (context.cancelled()) {
                    abort = LoopOutcome::Cancelled;
                    abort_summary = "cancellation requested during tool execution";
                    break;
                }
                const bool superseded = user_input_pending();
                auto executed =
                    superseded ? Result<ToolExecutionRecord>{loop_support::superseded_tool_result(
                                     proposal)}
                               : tools_->execute(proposal, context);
                if (!executed) {
                    abort = executed.error().code == ErrorCode::Cancelled ? LoopOutcome::Cancelled
                                                                          : LoopOutcome::Failed;
                    abort_summary =
                        executed.error().code == ErrorCode::Cancelled
                            ? "tool execution was cancelled"
                            : "tool execution rejected: " + executed.error().safe_message;
                    break;
                }
                if (!superseded)
                    ++tool_executions;
                if (executed.value().failed) {
                    ++failures;
                }
                emit(spec, superseded ? "ToolSkipped" : "ToolExecuted",
                     JsonValue::Object{{"wire_name", proposal.wire_name},
                                       {"operation_id", proposal.operation_id.to_string()},
                                       {"failed", executed.value().failed},
                                       {"arguments_digest", proposal.arguments_digest.to_string()}},
                     EventClass::State);
                if (!record.action_summary.empty()) {
                    record.action_summary += ";";
                }
                record.action_summary += "tool:" + proposal.wire_name;
                tool_results.push_back(std::move(executed).value());
            }
            if (abort.has_value()) {
                result.outcome = *abort;
                result.safe_summary = std::move(abort_summary);
                result.steps.push_back(std::move(record));
                break;
            }
            record.note = "executed " + std::to_string(tool_results.size()) + " tool call(s)" +
                          (failures > 0 ? ", " + std::to_string(failures) + " failed" : "");
            result.steps.push_back(std::move(record));
            continue;
        }
        if (parse_outcome == DecisionParseOutcome::Ambiguous ||
            parse_outcome == DecisionParseOutcome::NoExecutableOutput) {
            result.outcome = LoopOutcome::Failed;
            result.safe_summary = "model output carried no usable decision";
            result.steps.push_back(std::move(record));
            break;
        }
        if (parse_outcome != DecisionParseOutcome::Decision) {
            // Incomplete or still-malformed output: recover with feedback.
            if (result.recoveries < config_.max_recoveries_per_step) {
                ++result.recoveries;
                record.phase = StepPhase::Recovering;
                record.note = "incomplete or malformed decision; recovering";
                result.steps.push_back(std::move(record));
                feedback = "The previous decision was incomplete or invalid; produce a complete "
                           "decision object.";
                continue;
            }
            result.outcome = LoopOutcome::Failed;
            result.safe_summary = "decision remained malformed after repair budget";
            result.steps.push_back(std::move(record));
            break;
        }

        const auto decision = outcome.parse.decision.value();
        record.decision_digest = decision.decision_digest_field;
        const auto action = decision_string(decision.value, "action").value_or("fail");

        // --- Act ---------------------------------------------------------
        if (action == "fail") {
            result.outcome = LoopOutcome::Failed;
            result.safe_summary =
                "model declared failure: " +
                decision_string(decision.value, "reason").value_or("no reason given");
            record.action_summary = "fail";
            result.steps.push_back(std::move(record));
            break;
        }
        if (action == "done") {
            // Verify: the claim alone never settles the loop.
            auto verify_observation = verify_current_source();
            if (verify_observation) {
                const auto verdict = verifier.verify(verify_observation.value(), decision);
                if (refresh_for_input()) {
                    if (result.outcome == LoopOutcome::Failed)
                        break;
                    continue;
                }
                if (context.cancelled_or_expired(Timestamp::now())) {
                    result.outcome =
                        context.cancelled() ? LoopOutcome::Cancelled : LoopOutcome::Failed;
                    result.safe_summary = "verification arrived after cancellation or deadline";
                    result.steps.push_back(std::move(record));
                    break;
                }
                if (verdict == ILoopVerifier::Verdict::Satisfied) {
                    record.phase = StepPhase::Verified;
                    record.action_summary = "done";
                    record.verified = true;
                    result.steps.push_back(std::move(record));
                    result.outcome = LoopOutcome::Completed;
                    result.safe_summary = "goal verified against a fresh observation";
                    break;
                }
                if (verdict == ILoopVerifier::Verdict::Invalid) {
                    result.outcome = LoopOutcome::Failed;
                    result.safe_summary = "verifier rejected the decision as invalid";
                    result.steps.push_back(std::move(record));
                    break;
                }
                record.note = "model claimed done but verification disagreed";
                result.steps.push_back(std::move(record));
                feedback = "Verification disagreed with the done claim; continue the task.";
                continue;
            }
            result.outcome = LoopOutcome::Failed;
            result.safe_summary = "verification observation failed";
            result.steps.push_back(std::move(record));
            break;
        }

        auto sequence = compile_discrete_action(decision.value);
        if (!sequence) {
            // A decision that passes the schema but misses action parameters
            // is semantically repairable: the compile error is a static,
            // safe-to-quote diagnosis, so the next request carries it as
            // feedback instead of settling the whole loop (issue #21).
            if (result.recoveries < config_.max_recoveries_per_step) {
                ++result.recoveries;
                record.phase = StepPhase::Recovering;
                record.note =
                    "decision compile failed; recovering: " + sequence.error().safe_message;
                result.steps.push_back(std::move(record));
                feedback = "The previous decision did not compile to an action: " +
                           sequence.error().safe_message +
                           ". Resubmit the decision with every required parameter "
                           "for the chosen action (coordinates in [0,1], type text).";
                continue;
            }
            result.outcome = LoopOutcome::Failed;
            result.safe_summary =
                "decision did not compile to a discrete action: " + sequence.error().safe_message;
            result.steps.push_back(std::move(record));
            break;
        }
        record.action_summary = summarize_action(sequence.value());

        OperationContext action_context = context;
        action_context.session = spec.session_id;
        action_context.task = spec.task_id;
        action_context.task_epoch = spec.task_epoch;
        action_context.operation = OperationId::generate();
        if (!action_dispatcher_) {
            result.outcome = LoopOutcome::Failed;
            result.safe_summary = "input actions require a journaled action dispatcher";
            result.steps.push_back(std::move(record));
            break;
        }
        if (refresh_for_input()) {
            if (result.outcome == LoopOutcome::Failed)
                break;
            continue;
        }
        auto receipt = action_dispatcher_->dispatch(*environment_, sequence.value(), action_context,
                                                    observation.value().environment_epoch);
        if (!receipt) {
            result.outcome = receipt.error().code == ErrorCode::Cancelled ? LoopOutcome::Cancelled
                                                                          : LoopOutcome::Failed;
            result.safe_summary = "action dispatch failed: " + receipt.error().safe_message;
            result.steps.push_back(std::move(record));
            break;
        }
        tool_results.clear();
        record.phase = StepPhase::Acted;
        const bool execution_uncertain = receipt.value().side_effect_may_have_occurred ||
                                         (receipt.value().status != ExecutionStatus::Completed &&
                                          receipt.value().status != ExecutionStatus::Rejected);
        if (context.cancelled_or_expired(Timestamp::now())) {
            result.outcome = context.cancelled() ? LoopOutcome::Cancelled : LoopOutcome::Failed;
            result.safe_summary =
                "action completed after cancellation or deadline; verification pending";
            result.steps.push_back(std::move(record));
            break;
        }
        if (receipt.value().status == ExecutionStatus::Rejected && !execution_uncertain) {
            if (result.recoveries < config_.max_recoveries_per_step) {
                ++result.recoveries;
                record.note = "action rejected; recovering";
                result.steps.push_back(std::move(record));
                feedback = "The previous action was rejected by the platform.";
                continue;
            }
            result.outcome = LoopOutcome::Failed;
            result.safe_summary = "action rejected and recovery budget exhausted";
            result.steps.push_back(std::move(record));
            break;
        }
        if (execution_uncertain) {
            record.note = "uncertain side effect; verifying instead of resending";
        }

        // --- Verify ------------------------------------------------------
        auto verify_observation = verify_current_source();
        if (!verify_observation) {
            result.outcome = LoopOutcome::Failed;
            result.safe_summary = "verification observation failed";
            result.steps.push_back(std::move(record));
            break;
        }
        const auto verdict = verifier.verify(verify_observation.value(), decision);
        // Finish journal verification of an already admitted action, then
        // reason about new input before claiming the task is complete.
        const bool interrupted = user_input_pending();
        if (context.cancelled_or_expired(Timestamp::now())) {
            result.outcome = context.cancelled() ? LoopOutcome::Cancelled : LoopOutcome::Failed;
            result.safe_summary = "verification arrived after cancellation or deadline";
            result.steps.push_back(std::move(record));
            break;
        }
        if (execution_uncertain && verdict != ILoopVerifier::Verdict::Satisfied) {
            // A goal-level disagreement cannot resolve an uncertain side
            // effect. Keep the journal pin; do not emit VerificationResult,
            // whose reducer semantics would otherwise clear all uncertainty.
            result.outcome = LoopOutcome::Failed;
            result.safe_summary = "uncertain action was not verified; host recovery required";
            result.steps.push_back(std::move(record));
            break;
        }
        record.phase = StepPhase::Verified;
        emit(spec, "VerificationResult",
             JsonValue::Object{{"step", static_cast<std::int64_t>(step)},
                               {"verdict", verdict == ILoopVerifier::Verdict::Satisfied
                                               ? "satisfied"
                                               : "not-satisfied"}},
             EventClass::State);
        if (verdict == ILoopVerifier::Verdict::Satisfied && !interrupted) {
            record.verified = true;
            result.steps.push_back(std::move(record));
            result.outcome = LoopOutcome::Completed;
            result.safe_summary = "goal verified after action";
            break;
        }
        result.steps.push_back(std::move(record));
    }

    if (result.outcome == LoopOutcome::MaxSteps && result.safe_summary.empty()) {
        result.safe_summary = "step budget exhausted before verification";
    }
    emit(spec, "LoopSettled",
         JsonValue::Object{{"outcome", loop_outcome_name(result.outcome)},
                           {"steps", static_cast<std::int64_t>(result.steps.size())},
                           {"recoveries", static_cast<std::int64_t>(result.recoveries)}},
         EventClass::State);
    return result;
}

} // namespace mira

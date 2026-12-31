#include <mira/agent_loop.hpp>
#include <mira/context_working_context.hpp>
#include <mira/model_digest.hpp>
#include <mira/resident_observation.hpp>
#include <mira/scene_world.hpp>
#include <mira/subagent.hpp>

#include <algorithm>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "loop_support.hpp"

namespace mira {
namespace {

// No pixels, input values, application names or model prose cross this boundary.
std::optional<JsonValue> task_snapshot(const Observation &obs, SessionId session) {
    if (obs.session_id != session || obs.id.is_nil() || !obs.screen ||
        obs.quality.overall != ComponentQuality::Good || obs.quality.screen_missing ||
        obs.screen->quality != ComponentQuality::Good || obs.screen->provenance.source.empty() ||
        obs.screen->environment_epoch != obs.environment_epoch ||
        (obs.foreground && obs.foreground->value.sensitive))
        return {};
    const auto &frame = obs.screen->value;
    if (frame.frame_id.is_nil() || frame.display_id.is_nil() || !frame.width_pixels ||
        !frame.height_pixels)
        return {};
    JsonValue state =
        JsonValue::Object{{"observation_id", obs.id.to_string()},
                          {"frame_id", frame.frame_id.to_string()},
                          {"display_id", frame.display_id.to_string()},
                          {"environment_epoch", obs.environment_epoch},
                          {"provider", digest_string(obs.screen->provenance.source).to_string()},
                          {"width", static_cast<std::int64_t>(frame.width_pixels)},
                          {"height", static_cast<std::int64_t>(frame.height_pixels)}};
    if (obs.foreground && obs.foreground->quality == ComponentQuality::Good &&
        obs.foreground->environment_epoch == obs.environment_epoch &&
        !obs.foreground->provenance.source.empty() && !obs.foreground->value.package_name.empty()) {
        const auto &app = obs.foreground->value;
        state.set("aligned", !obs.quality.components_skewed &&
                                 obs.atomicity != ObservationAtomicity::NonAtomic);
        state.set("application", digest_string(app.package_name).to_string());
        state.set("state", digest_string(to_json_string(
                                             JsonValue::Array{app.package_name, app.activity_name}))
                               .to_string());
    }
    return state;
}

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
            "effect_confirmed": {"type": "boolean"},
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

std::string agent_role_name(AgentRole role) {
    switch (role) {
    case AgentRole::Outward:
        return "outward";
    case AgentRole::Decision:
        return "decision";
    case AgentRole::Task:
        return "task";
    case AgentRole::Memory:
        return "memory";
    }
    return "unknown";
}

std::string loop_outcome_name(LoopOutcome outcome) {
    switch (outcome) {
    case LoopOutcome::Completed:
        return "Completed";
    case LoopOutcome::Failed:
        return "Failed";
    case LoopOutcome::Cancelled:
        return "Cancelled";
    }
    return "Failed";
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
    return inbox_.enqueue(config_.max_pending_user_messages, std::move(message), loop_error);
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
    request.optional.foreground = spec.role == AgentRole::Task && capabilities.foreground_app;
    if (mode == ObservationMode::Full) {
        request.required.screen = true;
    } else if (mode == ObservationMode::Verification) {
        // The post-input observation also supplies the next decision.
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

Result<ModelRequest> AgentLoop::build_request(ToolDiscovery &discovery, const AgentLoopSpec &spec,
                                              const Observation &observation,
                                              const std::string &extra_instruction,
                                              const std::vector<TextPart> &user_instructions,
                                              const std::vector<ToolExecutionRecord> &tool_results,
                                              const std::vector<std::string> &findings) {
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
    loop_support::append_goal(user_item, "Goal: ", spec);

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
    // never promoted to system authority (RULE-09). Let actual context admission
    // decide whether the batch fits rather than silently losing receipts.
    std::optional<ModelInputItem> tool_item;
    if (!tool_results.empty()) {
        std::string joined;
        for (const auto &record : tool_results) {
            std::string line = "tool '" + record.tool_id.to_string() + "' (call " +
                               record.provider_call_id.value + ")";
            if (record.failed) {
                line += " failed: " + record.safe_error_summary;
            } else {
                line += " returned: " + to_json_string(record.result);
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
    if (!findings.empty()) {
        ModelInputItem item;
        item.role = ModelRole::User;
        item.authority = Sensitivity::Internal;
        item.provenance.source = "mira.task.work-evidence.v1";
        for (const auto &finding : findings) {
            TextPart text;
            text.text = finding;
            text.sensitivity = Sensitivity::Internal;
            item.content.emplace_back(std::move(text));
        }
        request.input.push_back(std::move(item));
    }
    if (tool_item.has_value()) {
        request.input.push_back(std::move(*tool_item));
    }
    request.output_contract.mode = OutputMode::StrictJsonSchema;
    request.output_contract.schema_id =
        SchemaId::parse("6d6972612d6465636973696f6e2d7631").value_or(SchemaId{});
    request.output_contract.schema_version = SemanticVersion{1, 1, 0};
    request.output_contract.schema = schema;
    request.output_contract.canonical_schema_digest = canonical_json_digest(schema.root);

    request.data_policy.store = false;
    request.prompt_provenance.system_template_digest = digest_string("mira.agent-loop.system.v1");
    request.prompt_provenance.decision_schema_digest =
        request.output_contract.canonical_schema_digest;
    auto selected = loop_support::prepare_tools(
        spec, request, tool_selector_, discovery, gateway_.router(),
        [&](auto type, auto detail, auto kind) { emit(spec, type, std::move(detail), kind); });
    if (!selected)
        return selected.error();
    return request;
}

Result<AgentLoopResult> AgentLoop::run(const AgentLoopSpec &spec, const OperationContext &context) {
    AgentLoopResult result;
    ToolDiscovery discovery(tools_.get());
    if (spec.goal.empty()) {
        return loop_error(ErrorCode::InvalidArgument, "loop goal must not be empty");
    }
    constexpr RepairPolicy repair_policy{};
    // Standing user follow-ups (drained at step boundaries) and the tool
    // results of the previous round, both carried into the next request.
    std::vector<TextPart> user_instructions;
    std::vector<ToolExecutionRecord> tool_results;

    using loop_support::Advance;
    loop_support::Driver driver{
        context, gateway_, config_.model_call_deadline, {.include_current_time = true}, inbox_};
    Observation observation;
    struct PendingInput {
        ActionId id;
        std::size_t step_index;
        std::string feedback;
        std::string action;
        std::optional<JsonValue> before;
        Timestamp completed_at;
    };
    std::optional<PendingInput> pending;
    auto findings = std::move(prior_work_);
    std::size_t unjudged = 0;
    const auto collect = [&](bool wait) -> Result<void> {
        if (!children_)
            return {};
        auto ready = children_->collect(spec, context, wait);
        if (!ready)
            return ready.error();
        unjudged += ready.value().size();
        for (auto &finding : ready.value())
            findings.push_back(std::move(finding));
        return {};
    };
    const auto prepare = [&](LoopStepRecord &record) -> Result<ModelRequest> {
        record.step = result.steps.size() + 1;
        auto drained = driver.inbox.drain(config_.max_pending_user_messages);
        if (!drained)
            return drained.error();
        for (auto &entry : drained.value()) {
            user_instructions.push_back(std::move(entry.part));
            emit(spec, "UserMessageInjected", std::move(entry.summary), EventClass::State);
        }
        auto observed = observe_once(
            spec, context, pending ? ObservationMode::Verification : ObservationMode::Full);
        if (!observed) {
            auto error = observed.error();
            if (pending) {
                error.retryable = false;
                error.safe_message = "verification observation failed";
            } else {
                error.safe_message = "observation failed: " + error.safe_message;
                record.note = "observation failed; recovering";
            }
            return error;
        }
        const auto &fresh = observed.value();
        if (pending && !fresh.screen && fresh.perception.empty() &&
            (!fresh.structure ||
             std::ranges::none_of(fresh.structure->value.nodes,
                                  [](const auto &node) { return !node.text.empty(); })))
            return loop_error(ErrorCode::StaleObservation, "verification observation missing");
        if (pending && !observation.screen && !observation.perception.empty() &&
            (fresh.perception.empty() || fresh.environment_epoch != observation.environment_epoch ||
             fresh.perception.front().provenance.source !=
                 observation.perception.front().provenance.source))
            return loop_error(ErrorCode::StaleObservation, "perception source changed");
        observation = std::move(observed.value());
        record.observation = observation.id;
        const auto feedback =
            pending ? pending->feedback + "\n" + driver.feedback : driver.feedback;
        if (auto ready = collect(false); !ready)
            return ready.error();
        auto request = loop_support::assembled(build_request(
            discovery, spec, observation, feedback, user_instructions, tool_results, findings));
        if (!request)
            return request;
        if (unjudged) {
            if (context.cancelled())
                return loop_error(ErrorCode::Cancelled, "parent stopped");
            if (auto used = children_->judged(unjudged); !used)
                return used.error();
            unjudged = 0;
        }
        return request;
    };
    bool repairing = false;
    const auto recover = [&](LoopStepRecord &record, const ModelRequest &request,
                             const OperationContext &model_context,
                             Result<ModelCallOutcome> &call) {
        record.phase = StepPhase::Reasoned;
        // Repair changes the request ID, not the operation or its deadline.
        repairing = false;
        if (call && call.value().admitted &&
            call.value().parse.outcome == DecisionParseOutcome::Malformed) {
            auto repair = build_schema_repair_request(request, call.value().parse, repair_policy);
            if (!repair) {
                result.outcome = LoopOutcome::Failed;
                result.safe_summary = "repair assembly failed: " + repair.error().safe_message;
                return Advance::Stop;
            }
            if (loop_support::stopped(model_context, result))
                return Advance::Stop;
            if (!driver.inbox.pending()) {
                ++result.repairs;
                repairing = true;
                call = gateway_.infer(repair.value(), model_context, driver.options);
            }
        }
        return Advance::Ready;
    };
    const auto apply = [&](LoopStepRecord &record, const ModelRequest &,
                           const ModelCallOutcome &outcome) {
        // A repair can supply a decision, not introduce a tool dispatch.
        const auto parse_outcome =
            repairing && outcome.parse.outcome != DecisionParseOutcome::Decision
                ? DecisionParseOutcome::Malformed
                : outcome.parse.outcome;
        if (parse_outcome == DecisionParseOutcome::ToolProposals) {
            std::uint64_t tool_executions = 0;
            const loop_support::ToolBatch batch{discovery, outcome.tool_proposals, tool_executions};
            if (const auto *reason = batch.rejection()) {
                result.outcome = LoopOutcome::Failed;
                result.safe_summary = reason;
                return Advance::Stop;
            }
            if (driver.inbox.pending())
                return Advance::Refresh;
            tool_results.clear();
            std::uint32_t failures = 0;
            auto executed = batch.execute(
                context, record.action_summary, driver.inbox,
                [&](const char *type, JsonValue detail) {
                    emit(spec, type, std::move(detail), EventClass::State);
                },
                [&](const ToolProposal &, ToolExecutionRecord *receipt, bool skipped) {
                    if (receipt) {
                        failures += !skipped && receipt->failed;
                        tool_results.push_back(std::move(*receipt));
                    }
                });
            if (!executed) {
                result.outcome = executed.error().code == ErrorCode::Cancelled
                                     ? LoopOutcome::Cancelled
                                     : LoopOutcome::Failed;
                result.safe_summary = executed.error().safe_message;
                return Advance::Stop;
            }
            if (spec.role == AgentRole::Task && !pending && !tool_results.empty())
                emit(spec, "TaskStageSettled", JsonValue::Object{{"phase", "tool_batch"}},
                     EventClass::State);
            record.note = "executed " + std::to_string(tool_executions) + " of " +
                          std::to_string(tool_results.size()) + " tool proposal(s)" +
                          (failures > 0 ? ", " + std::to_string(failures) + " failed" : "");
            return Advance::Next;
        }
        if (parse_outcome == DecisionParseOutcome::Ambiguous ||
            parse_outcome == DecisionParseOutcome::NoExecutableOutput) {
            result.outcome = LoopOutcome::Failed;
            result.safe_summary = "model output carried no usable decision";
            return Advance::Stop;
        }
        if (parse_outcome != DecisionParseOutcome::Decision) {
            // Incomplete or still-malformed output: recover with feedback.
            ++result.recoveries;
            record.phase = StepPhase::Recovering;
            record.note = "incomplete or malformed decision; recovering";
            driver.feedback = "The previous decision was incomplete or invalid; produce a complete "
                              "decision object.";
            return Advance::Next;
        }
        const auto decision = outcome.parse.decision.value();
        record.decision_digest = decision.decision_digest_field;
        const auto action = decision_string(decision.value, "action").value_or("fail");

        // Assess exactly the input that produced this observation. A tool call
        // or interrupted inference leaves it pending for the next decision.
        if (driver.inbox.pending())
            return Advance::Refresh;
        std::optional<JsonValue> evidence;
        if (spec.role == AgentRole::Task && action == "done")
            evidence = task_snapshot(observation, spec.session_id);
        if (pending) {
            const auto *confirmed = decision.value.find("effect_confirmed");
            if (!confirmed || !confirmed->as_boolean().value_or(false)) {
                result.outcome = LoopOutcome::Failed;
                result.safe_summary = "original action effect was not verified; recovery required";
                return Advance::Stop;
            }
            auto &original = result.steps[pending->step_index];
            original.phase = StepPhase::Verified;
            emit(spec, "VerificationResult",
                 JsonValue::Object{{"step", static_cast<std::int64_t>(original.step)},
                                   {"action_id", pending->id.to_string()},
                                   {"effect_confirmed", true},
                                   {"verdict", action == "done" ? "satisfied" : "not-satisfied"}},
                 EventClass::State);
            if (evidence && pending->before &&
                observation.screen->capture.normalized_begin.monotonic >=
                    pending->completed_at.monotonic) {
                evidence->set("before", std::move(*pending->before));
                evidence->set("action", pending->action);
                evidence->set("action_id", pending->id.to_string());
            }
            pending.reset();
            if (spec.role == AgentRole::Task)
                emit(spec, "TaskStageSettled", JsonValue::Object{{"phase", "verification"}},
                     EventClass::State);
        }

        const auto note_decision = [&] {
            if (spec.role == AgentRole::Task)
                emit(spec, "TaskDecision",
                     JsonValue::Object{{"action", action}, {"step", record.step}},
                     EventClass::State);
        };

        // --- Act ---------------------------------------------------------
        if (action == "fail") {
            note_decision();
            result.outcome = LoopOutcome::Failed;
            result.safe_summary =
                "model declared failure: " +
                decision_string(decision.value, "reason").value_or("no reason given");
            record.action_summary = "fail";
            return Advance::Stop;
        }
        if (action == "done") {
            if (driver.inbox.pending())
                return Advance::Refresh;
            // A provisional done cannot settle work the parent has yet to consider.
            if (auto ready = collect(true); !ready) {
                result.outcome = context.cancelled() ? LoopOutcome::Cancelled : LoopOutcome::Failed;
                result.safe_summary = ready.error().safe_message;
                return Advance::Stop;
            }
            if (unjudged || driver.inbox.pending())
                return Advance::Next;
            record.phase = StepPhase::Verified;
            note_decision();
            record.action_summary = "done";
            record.verified = true;
            result.outcome = LoopOutcome::Completed;
            if (evidence && repairing)
                evidence->set("schema_repaired", true);
            result.task_evidence = std::move(evidence);
            result.safe_summary = "task agent judged the goal met";
            return Advance::Stop;
        }

        auto sequence = compile_discrete_action(decision.value);
        if (!sequence) {
            // A decision that passes the schema but misses action parameters
            // is semantically repairable: the compile error is a static,
            // safe-to-quote diagnosis, so the next request carries it as
            // feedback instead of settling the whole loop (issue #21).
            ++result.recoveries;
            record.phase = StepPhase::Recovering;
            record.note = "decision compile failed; recovering: " + sequence.error().safe_message;
            driver.feedback = "The previous decision did not compile to an action: " +
                              sequence.error().safe_message +
                              ". Resubmit the decision with every required parameter "
                              "for the chosen action (coordinates in [0,1], type text).";
            return Advance::Next;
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
            return Advance::Stop;
        }
        if (driver.inbox.pending())
            return Advance::Refresh;
        note_decision();
        auto receipt = action_dispatcher_->dispatch(*environment_, std::move(sequence).value(),
                                                    action_context, observation.environment_epoch);
        if (!receipt) {
            result.outcome = receipt.error().code == ErrorCode::Cancelled ? LoopOutcome::Cancelled
                                                                          : LoopOutcome::Failed;
            result.safe_summary = "action dispatch failed: " + receipt.error().safe_message;
            return Advance::Stop;
        }
        tool_results.clear();
        record.phase = StepPhase::Acted;
        if (receipt.value().status == ExecutionStatus::Rejected) {
            ++result.recoveries;
            record.note = "action rejected; recovering";
            driver.feedback = "The previous action was rejected by the platform.";
            return Advance::Next;
        }
        const auto &input = receipt.value();
        // Describe the action, not typed contents or a verdict on the preceding input.
        JsonValue::Object previous{{"action", action}};
        for (const auto *key : {"x", "y", "end_x", "end_y", "reason"})
            if (const auto *value = decision.value.find(key))
                previous.emplace_back(key, *value);
        pending =
            PendingInput{input.action_id,
                         result.steps.size(),
                         std::string("Previous input (") +
                             (input.status == ExecutionStatus::Unknown ? "unknown" : "completed") +
                             "): " + to_json_string(std::move(previous)) +
                             "\nSet effect_confirmed for that input from the new observation, "
                             "independently of whether the goal is met.",
                         action,
                         spec.role == AgentRole::Task && input.status == ExecutionStatus::Completed
                             ? task_snapshot(observation, spec.session_id)
                             : std::nullopt,
                         Timestamp::now()};
        return Advance::Next;
    };
    driver.drive<LoopStepRecord>(result, prepare, recover, apply,
                                 [&](LoopStepRecord record, bool recovering) {
                                     if (recovering)
                                         record.phase = StepPhase::Recovering;
                                     result.steps.push_back(std::move(record));
                                 });

    JsonValue::Object settlement{{"outcome", loop_outcome_name(result.outcome)},
                                 {"steps", static_cast<std::int64_t>(result.steps.size())},
                                 {"recoveries", static_cast<std::int64_t>(result.recoveries)}};
    if (pending) {
        // Only loop-owned stop reasons, never model text or adapter errors.
        settlement.emplace_back("unverified_action",
                                JsonValue::Object{{"action_id", pending->id.to_string()},
                                                  {"reason", "effect unconfirmed"}});
    }
    emit(spec, "LoopSettled", std::move(settlement), EventClass::State);
    return result;
}

} // namespace mira

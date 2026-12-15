#include <mira/model_digest.hpp>
#include <mira/model_gateway.hpp>

#include "loop_support.hpp"

#include <kairo/executor.hpp>

#include <algorithm>
#include <chrono>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace mira {
namespace {

[[nodiscard]] std::string domain_code_text(const Error &error) {
    if (error.domain == "mira.model") {
        for (auto code = ModelDomainCode::EndpointPolicyDenied;
             code <= ModelDomainCode::ModelResourceExhausted;
             code = static_cast<ModelDomainCode>(static_cast<std::int32_t>(code) + 1)) {
            if (error.domain_code == static_cast<std::int32_t>(code)) {
                return model_domain_code_name(code);
            }
        }
    }
    return "Other";
}

[[nodiscard]] Sensitivity max_request_sensitivity(const ModelRequest &request) {
    auto result = Sensitivity::Public;
    for (const auto &item : request.input) {
        for (const auto &part : item.content) {
            if (const auto *text = std::get_if<TextPart>(&part)) {
                result = std::max(result, text->sensitivity);
            } else if (const auto *image = std::get_if<ImagePart>(&part)) {
                result = std::max(result, image->source.sensitivity);
            } else if (const auto *file = std::get_if<FilePart>(&part)) {
                result = std::max(result, file->source.sensitivity);
            } else if (std::get_if<ToolCallPart>(&part) != nullptr ||
                       std::get_if<ToolResultPart>(&part) != nullptr) {
                // Tool round-trip parts carry model/tool-derived data without a
                // per-part label (DEC-047); they count as Internal, never a
                // downgrade of the request's sensitivity floor.
                result = std::max(result, Sensitivity::Internal);
            }
        }
    }
    return result;
}

[[nodiscard]] bool persona_current(const AgentPersonaBinding &binding) noexcept {
    try {
        return binding.snapshot.current() && binding.current && binding.current();
    } catch (...) {
        return false;
    }
}

[[nodiscard]] ModelRequest with_persona(const ModelRequest &request,
                                        const AgentPersonaSnapshot &persona,
                                        bool replace_conversation_default) {
    auto rendered = request;
    if (replace_conversation_default && !rendered.input.empty() &&
        rendered.input.front().role == ModelRole::System &&
        loop_support::is_conversation_system(rendered.input.front().provenance.source)) {
        rendered.input.erase(rendered.input.begin());
        rendered.prompt_provenance.system_template_digest = {};
    }
    const auto &revision = persona.revision();
    ModelInputItem instruction;
    instruction.role = ModelRole::System;
    instruction.authority = Sensitivity::Internal;
    instruction.provenance.source = "mira.agent-persona.v1";
    instruction.content.emplace_back(TextPart{revision.instructions, Sensitivity::Internal});
    const auto position =
        std::find_if(rendered.input.begin(), rendered.input.end(), [](const ModelInputItem &item) {
            return item.role != ModelRole::System && item.role != ModelRole::Developer;
        });
    rendered.input.insert(position, std::move(instruction));
    rendered.prompt_provenance.system_template_digest = canonical_json_digest(JsonValue::Object{
        {"base", rendered.prompt_provenance.system_template_digest.to_string()},
        {"tenant", persona.key().tenant.to_string()},
        {"agent", persona.key().agent.to_string()},
        {"version", revision.version},
        {"instructions_digest", digest_string(revision.instructions).to_string()}});
    rendered.continuation.reset();
    return rendered;
}

} // namespace

ModelGateway::ModelGateway(kairo::Executor &executor, ModelRouter router,
                           std::shared_ptr<IArtifactSource> artifacts, PriceTable prices,
                           ModelGatewayConfig config)
    : executor_(executor), router_(std::move(router)), artifacts_(std::move(artifacts)),
      config_(config), ledger_(std::move(prices)) {
    repair_policy_ = config.repair_policy;
}

void ModelGateway::register_provider(std::shared_ptr<IModelProvider> provider) {
    if (provider == nullptr) {
        return;
    }
    const auto found =
        std::find_if(providers_.begin(), providers_.end(), [&](const auto &candidate) {
            return candidate->profile().id == provider->profile().id;
        });
    if (found != providers_.end()) {
        *found = std::move(provider);
        return;
    }
    providers_.push_back(std::move(provider));
}

void ModelGateway::set_event_store(std::shared_ptr<IEventStore> events, RuntimeId runtime,
                                   SessionId session) {
    events_ = std::move(events);
    runtime_ = runtime;
    session_ = session;
}

void ModelGateway::set_admission_gate(std::shared_ptr<const TaskAdmissionGate> gate) {
    admission_ = std::move(gate);
}

void ModelGateway::set_context_supplier(ModelContextSupplier supplier) {
    context_supplier_ = std::move(supplier);
}

void ModelGateway::set_memory_use_sink(std::function<Result<void>(const MemoryUseReceipt &)> sink) {
    memory_use_sink_ = std::move(sink);
}

void ModelGateway::set_persona_supplier(AgentPersonaSupplier supplier) {
    persona_supplier_ = std::move(supplier);
}

CircuitState ModelGateway::circuit_state(const ModelProfileId &profile) const {
    const std::lock_guard lock(circuit_mutex_);
    const auto found = circuits_.find(profile);
    return found == circuits_.end() ? CircuitState::Unknown : found->second.state();
}

void ModelGateway::emit(const ModelRequest &request, std::string type, JsonValue summary,
                        EventClass classification) const {
    if (events_ == nullptr) {
        return;
    }
    // Event payloads carry identifiers and digests only: prompts, screenshots
    // and raw responses never enter the event stream (design LLM API §15/§17).
    JsonValue::Object envelope;
    envelope.emplace_back("request_id", request.request_id.to_string());
    envelope.emplace_back("operation_id", request.operation_id.to_string());
    envelope.emplace_back("task_id", request.task_id.to_string());
    envelope.emplace_back("task_epoch", static_cast<std::int64_t>(request.task_epoch));
    envelope.emplace_back("profile_id", request.profile_id.to_string());
    envelope.emplace_back("detail", std::move(summary));
    AppendRequest append;
    append.event_id = EventId::generate();
    append.runtime_id = runtime_;
    append.session_id = session_;
    append.task_id = request.task_id;
    append.payload = EventPayload{std::move(type), to_json_string(JsonValue(std::move(envelope))),
                                  classification};
    (void)events_->append(append);
}

Result<ModelCallOutcome> ModelGateway::infer(const ModelRequest &original_request,
                                             const OperationContext &context,
                                             const InferOptions &options) {
    if (auto valid = validate_model_request(original_request); !valid) {
        return valid.error();
    }
    if (admission_ != nullptr &&
        !admission_->admit(original_request.task_id, original_request.task_epoch)) {
        return make_model_error(ModelDomainCode::ModelCancelled,
                                "request task epoch is not admitted", false,
                                original_request.operation_id);
    }

    std::optional<AgentPersonaBinding> persona;
    std::optional<ModelRequest> rendered_request;
    if (persona_supplier_) {
        if (context.task != original_request.task_id ||
            context.task_epoch != original_request.task_epoch || context.session.is_nil())
            return make_context_error(ContextDomainCode::InvalidItem,
                                      "persona requires a bound task context");
        if (context.cancelled_or_expired(Timestamp::now()))
            return make_model_error(ModelDomainCode::ModelCancelled,
                                    "persona request was interrupted", false,
                                    original_request.operation_id);
        try {
            auto bound = persona_supplier_(context);
            if (!bound)
                return bound.error();
            persona = std::move(bound).value();
        } catch (...) {
            return make_context_error(ContextDomainCode::InvalidItem,
                                      "persona supplier raised an exception");
        }
        if (persona) {
            if (!persona_current(*persona))
                return make_context_error(ContextDomainCode::StaleBuild,
                                          "persona binding is no longer current");
            rendered_request =
                with_persona(original_request, persona->snapshot,
                             options.replace_default_conversation_system_with_persona);
            if (auto valid = validate_model_request(*rendered_request); !valid)
                return valid.error();
        }
    }
    const auto &request = rendered_request ? *rendered_request : original_request;
    const auto persona_valid = [&]() { return !persona || persona_current(*persona); };

    ModelContextSnapshot snapshot;
    try {
        if (context_supplier_) {
            auto supplied = context_supplier_(request, context);
            if (!supplied)
                return supplied.error();
            snapshot = std::move(supplied).value();
        }
    } catch (...) {
        return make_context_error(ContextDomainCode::InvalidItem,
                                  "context supplier raised an exception");
    }
    const auto context_current = [&]() {
        try {
            return !snapshot.current || snapshot.current();
        } catch (...) {
            return false;
        }
    };
    const auto context_refreshable = [&]() {
        try {
            return snapshot.refreshable && snapshot.refreshable() &&
                   !context.cancelled_or_expired(Timestamp::now()) &&
                   (!admission_ || admission_->admit(request.task_id, request.task_epoch)) &&
                   persona_valid();
        } catch (...) {
            return false;
        }
    };
    if (!context_current() || !persona_valid()) {
        if (context_refreshable()) {
            ModelCallOutcome stale;
            stale.attempts = 0;
            stale.admitted = false;
            stale.context_refreshable = true;
            stale.rejection_reason = "context revision requires a fresh request";
            return stale;
        } else
            return make_context_error(ContextDomainCode::StaleBuild,
                                      "context snapshot is no longer current");
    }
    if (persona) {
        emit(request, "ModelPersonaSelected",
             JsonValue::Object{{"version", persona->snapshot.revision().version},
                               {"system_template_digest",
                                request.prompt_provenance.system_template_digest.to_string()}},
             EventClass::Diagnostic);
    }

    RouteQuery query;
    query.needs_text = true;
    for (const auto &item : request.input) {
        for (const auto &part : item.content) {
            if (std::get_if<ImagePart>(&part) != nullptr) {
                query.needs_image_input = true;
            }
            if (std::get_if<FilePart>(&part) != nullptr) {
                query.needs_file_input = true;
            }
            // A new selection may be empty while native tool history remains.
            if (std::holds_alternative<ToolCallPart>(part) ||
                std::holds_alternative<ToolResultPart>(part)) {
                query.needs_tools = true;
            }
        }
    }
    query.needs_strict_schema = request.output_contract.mode != OutputMode::Text;
    query.needs_tools = query.needs_tools || !request.tools.empty();
    query.required_tools = request.tools.size();
    query.needs_sse = options.stream;
    query.max_sensitivity = max_request_sensitivity(request);
    // A finite loop reserves a cumulative task budget. Only this generation
    // needs to fit the profile. The ledger still enforces the full task limits.
    auto per_call = request.budget;
    if (per_call.scope == ModelBudgetScope::Task) {
        per_call.max_input_tokens = 0; // Actual request checked by admit_model_request.
        per_call.max_output_tokens = request.generation.max_output_tokens.value_or(0);
    }
    query.budget = &per_call;
    query.data_policy = &request.data_policy;

    // Candidate profiles in registration order; the first that satisfies
    // the query is primary and later ones are fallback candidates. A
    // fallback is a new RouteDecision: only retryable failures may switch,
    // never ambiguous completions, policy or admission rejections.
    std::vector<std::shared_ptr<IModelProvider>> candidates;
    std::vector<AdmittedModelRequest> prepared_requests;
    std::optional<Error> context_failure;
    const auto context_now = Timestamp::now().wall;
    auto admission_config = config_.context_admission;
    admission_config.include_current_time |= options.include_current_time;
    for (const auto &profile : router_.profiles()) {
        if (!profile_mismatches(*profile, query).empty()) {
            continue;
        }
        const auto provider =
            std::find_if(providers_.begin(), providers_.end(), [&](const auto &candidate) {
                return candidate->profile().id == profile->id;
            });
        if (provider != providers_.end()) {
            auto prepared =
                admit_model_request(request, (*provider)->profile(),
                                    context.session.is_nil() ? session_ : context.session, snapshot,
                                    admission_config, context_now);
            if (!prepared) {
                context_failure = prepared.error();
                emit(request, "ModelContextRejected",
                     JsonValue::Object{{"profile_id", profile->id.to_string()},
                                       {"domain_code", prepared.error().domain_code}},
                     EventClass::Diagnostic);
                continue;
            }
            candidates.push_back(*provider);
            prepared_requests.push_back(std::move(prepared).value());
        }
    }
    if (candidates.empty()) {
        if (context_failure)
            return *context_failure;
        auto route = router_.route(query);
        return route.error();
    }
    const auto selected = std::make_shared<ModelProfile>(candidates.front()->profile());

    // Budget reservation with a conservative estimate before any bytes move.
    BudgetEstimate estimate;
    estimate.input_tokens = 0;
    for (const auto &prepared : prepared_requests)
        estimate.input_tokens =
            std::max(estimate.input_tokens, estimate_input_tokens(prepared.request));
    std::uint64_t estimated_output = request.generation.max_output_tokens.value_or(
        selected->capabilities.limits.max_output_tokens);
    if (request.budget.max_output_tokens != 0 &&
        estimated_output > request.budget.max_output_tokens) {
        estimated_output = request.budget.max_output_tokens;
    }
    estimate.output_tokens = estimated_output;
    const auto priced = ledger_.prices().lookup(
        selected->model_selector,
        request.budget.currency.empty() ? std::string("USD") : request.budget.currency,
        std::chrono::system_clock::now());
    if (priced.has_value()) {
        estimate.cost_micros = (estimate.input_tokens * priced->input_micros_per_mtok +
                                estimate.output_tokens * priced->output_micros_per_mtok + 999'999) /
                               1'000'000;
        estimate.currency = priced->currency;
    } else if (config_.require_known_price) {
        return make_model_error(ModelDomainCode::ModelResourceExhausted,
                                "price table has no entry for the model and unknown costs are "
                                "rejected by policy",
                                false, request.operation_id);
    }
    auto reservation = ledger_.reserve(request.task_id, request.budget, estimate);
    if (!reservation) {
        return reservation.error();
    }

    emit(request, "ModelRequestPrepared",
         JsonValue::Object{
             {"profile_digest", selected->profile_digest().to_string()},
             {"estimated_input_tokens", static_cast<std::int64_t>(estimate.input_tokens)},
             {"estimated_output_tokens", static_cast<std::int64_t>(estimate.output_tokens)},
             {"priced", JsonValue(priced.has_value())},
             {"candidate_profiles", static_cast<std::int64_t>(candidates.size())}},
         EventClass::Diagnostic);

    ProviderSupervisor supervisor;
    const auto attempt_started = std::chrono::steady_clock::now();
    Error last_failure =
        make_model_error(ModelDomainCode::CapabilityMismatch, "no candidate profile executed",
                         false, request.operation_id);
    std::uint32_t total_attempts = 0;

    for (std::size_t candidate_index = 0; candidate_index < candidates.size(); ++candidate_index) {
        const auto provider = candidates[candidate_index];
        const auto &profile = provider->profile();
        ModelCallOutcome outcome;
        outcome.route.selected_profile = profile.id;
        outcome.route.dialect = profile.dialect;
        outcome.route.profile_digest = profile.profile_digest();
        outcome.route.evidence = query.min_evidence;
        outcome.reservation = reservation.value();
        outcome.context_admission = prepared_requests[candidate_index].context;

        for (std::uint32_t attempt = 1;; ++attempt) {
            if (!context_current() || context.cancelled_or_expired(Timestamp::now()) ||
                !persona_valid()) {
                (void)ledger_.release(request.task_id, reservation.value());
                if (context_refreshable()) {
                    outcome.admitted = false;
                    outcome.attempts = total_attempts;
                    outcome.context_refreshable = true;
                    outcome.rejection_reason = "context revision requires a fresh request";
                    return outcome;
                }
                return make_model_error(ModelDomainCode::ModelCancelled,
                                        "model context was interrupted before dispatch", false,
                                        request.operation_id);
            }
            ModelRequest attempt_request = prepared_requests[candidate_index].request;
            attempt_request.request_id = ModelRequestId::generate();

            emit(attempt_request, "ModelContextAdmitted",
                 JsonValue::Object{
                     {"selection_digest", outcome.context_admission->selection_digest.to_string()},
                     {"estimated_tokens", outcome.context_admission->total_estimate.upper_bound},
                     {"input_budget", outcome.context_admission->budget.input_budget_tokens},
                     {"dropped_items",
                      static_cast<std::int64_t>(outcome.context_admission->budget.dropped_items)},
                     {"quality",
                      token_count_quality_name(outcome.context_admission->total_estimate.quality)}},
                 EventClass::Diagnostic);

            ProviderInferOptions provider_options;
            provider_options.stream = options.stream;
            provider_options.preview_sink = options.preview_sink;
            provider_options.thinking_preview_sink = options.thinking_preview_sink;
            provider_options.capture_raw_response = options.capture_raw_response;
            if (persona && options.preview_sink) {
                provider_options.preview_sink = [binding = *persona, sink = options.preview_sink](
                                                    const ModelRequestId &id,
                                                    const UnvalidatedModelPreview &preview) {
                    if (persona_current(binding))
                        sink(id, preview);
                };
            }
            if (persona && options.thinking_preview_sink) {
                provider_options.thinking_preview_sink =
                    [binding = *persona, sink = options.thinking_preview_sink](
                        const ModelRequestId &id, const UnvalidatedModelThinkingPreview &preview) {
                        if (persona_current(binding))
                            sink(id, preview);
                    };
            }
            std::optional<std::uint64_t> circuit_attempt;
            {
                const std::lock_guard lock(circuit_mutex_);
                auto &entry =
                    circuits_.try_emplace(profile.id, config_.circuit_config).first->second;
                circuit_attempt = entry.begin_request();
            }
            if (!circuit_attempt) {
                last_failure = make_model_error(ModelDomainCode::ProviderOverloaded,
                                                "provider circuit is open or probing", false,
                                                request.operation_id);
                break;
            }
            auto response = [&]() -> Result<ModelResponse> {
                if (!persona_valid())
                    return make_model_error(ModelDomainCode::ModelCancelled,
                                            "persona binding expired before dispatch", false,
                                            request.operation_id);
                outcome.attempts = ++total_attempts;
                try {
                    return provider->infer(attempt_request, context, provider_options);
                } catch (...) {
                    Error error;
                    error.code = ErrorCode::Internal;
                    error.domain = "mira.model.gateway";
                    error.safe_message = "model provider raised an exception";
                    error.operation_id = request.operation_id;
                    return error;
                }
            }();
            const bool cancelled =
                context.cancelled() ||
                (!response && response.error().code == ErrorCode::Cancelled) ||
                (response && response.value().status == ModelCompletionStatus::Cancelled);
            const auto circuit = [&] {
                const std::lock_guard lock(circuit_mutex_);
                auto &entry = circuits_.at(profile.id);
                entry.finish_request(*circuit_attempt, cancelled
                                                           ? std::optional<bool>{}
                                                           : std::optional<bool>{bool(response)});
                return entry;
            }();
            if (response) {
                outcome.response = std::move(response).value();
                try {
                    outcome.sse_stats = provider->last_sse_stats();
                } catch (...) {
                    outcome.sse_stats = {};
                }
                outcome.wire_request_digest = model_request_canonical_digest(attempt_request);

                auto settlement = ledger_.reconcile(
                    request.task_id, request.budget, outcome.response.usage,
                    outcome.response.resolved_model.value_or(selected->model_selector));
                if (settlement) {
                    outcome.settlement = std::move(settlement).value();
                }

                outcome.parse = parse_decision(attempt_request, outcome.response);
                if (outcome.parse.outcome == DecisionParseOutcome::ToolProposals) {
                    auto batch = resolve_tool_calls(attempt_request, outcome.response);
                    if (!batch) {
                        outcome.parse.outcome = DecisionParseOutcome::Ambiguous;
                        outcome.parse.safe_summary = batch.error().safe_message;
                    } else {
                        outcome.tool_proposals = std::move(batch).value();
                    }
                }
                const bool current_work =
                    context_current() && (admission_ == nullptr ||
                                          admission_->admit(request.task_id, request.task_epoch));
                const bool current_persona = persona_valid();
                if (!current_work || !current_persona) {
                    // The response settles as a late diagnostic; no decision or
                    // action follows from it.
                    outcome.admitted = false;
                    outcome.context_refreshable = current_persona && context_refreshable();
                    outcome.rejection_reason = "task epoch or lifecycle rejected the completion";
                    if (!current_persona) {
                        outcome.rejection_reason = "persona binding rejected the completion";
                        outcome.response.output.clear();
                        outcome.response.continuation.reset();
                        outcome.response.protected_raw_response.reset();
                        outcome.parse = {};
                        outcome.tool_proposals.reset();
                    }
                }
                JsonValue::Object response_audit{
                    {"attempts", static_cast<std::int64_t>(outcome.attempts)},
                    {"admitted", outcome.admitted},
                    {"context_refreshable", outcome.context_refreshable},
                    {"parse_outcome", static_cast<std::int64_t>(outcome.parse.outcome)},
                    {"settlement_quality", static_cast<std::int64_t>(outcome.settlement.quality)}};
                const auto &records = prepared_requests[candidate_index].selected_memory;
                const auto now = Timestamp::now();
                const bool provider_accepted =
                    outcome.response.status == ModelCompletionStatus::Completed ||
                    (outcome.response.status == ModelCompletionStatus::Incomplete &&
                     outcome.response.incomplete_reason == IncompleteReason::MaxOutputTokens);
                if (outcome.admitted && provider_accepted && !records.empty() &&
                    !context.cancelled_or_expired(now)) {
                    outcome.memory_use =
                        MemoryUseReceipt{request.request_id,
                                         attempt_request.request_id,
                                         request.task_id,
                                         attempt_request.prompt_provenance.context_selection_digest,
                                         now.wall,
                                         records,
                                         context.session,
                                         request.task_epoch};
                    response_audit.emplace_back("memory_use_records", records.size());
                    if (memory_use_sink_) {
                        try {
                            auto reported = memory_use_sink_(*outcome.memory_use);
                            if (!reported)
                                outcome.memory_use_report_error = reported.error();
                        } catch (...) {
                            outcome.memory_use_report_error = Error{};
                            outcome.memory_use_report_error->code = ErrorCode::Unavailable;
                            outcome.memory_use_report_error->domain = "mira.model.gateway";
                            outcome.memory_use_report_error->safe_message =
                                "memory use sink failed";
                        }
                        if (outcome.memory_use_report_error)
                            response_audit.emplace_back("memory_use_report_failed", true);
                    }
                }
                emit(request, "ModelResponseReceived", JsonValue{std::move(response_audit)},
                     EventClass::State);
                return outcome;
            }

            auto failure = response.error();
            RequestStage stage = RequestStage::LocalRejection;
            std::optional<std::chrono::milliseconds> retry_after;
            try {
                stage = classify_provider_stage(provider->last_trace(), failure);
                retry_after = provider->last_retry_after_hint();
            } catch (...) {
                stage = RequestStage::LocalRejection;
            }
            outcome.wire_request_digest = model_request_canonical_digest(attempt_request);

            emit(request, "ModelAttemptFailed",
                 JsonValue::Object{
                     {"code", domain_code_text(failure)},
                     {"stage", std::string(stage == RequestStage::PreWriteFailure ? "pre-write"
                                                                                  : "post-write")},
                     {"attempt", static_cast<std::int64_t>(attempt)},
                     {"total_attempts", static_cast<std::int64_t>(total_attempts)}},
                 EventClass::Diagnostic);

            RetryBudget budget = config_.retry_budget;
            budget.attempts_used = attempt;
            budget.elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - attempt_started);
            const auto decision = supervisor.evaluate(failure, stage, retry_after, budget, circuit);
            if (decision.action == RetryAction::GiveUp) {
                // Bounded provider fallback: only retryable, non-ambiguous
                // failures may switch profiles, and only while candidates and
                // the retry time budget remain.
                const bool ambiguous =
                    failure.domain == "mira.model" &&
                    failure.domain_code ==
                        static_cast<std::int32_t>(ModelDomainCode::AmbiguousCompletion);
                const bool fallback_eligible =
                    failure.retryable && !ambiguous && failure.code != ErrorCode::Cancelled &&
                    candidate_index + 1 < candidates.size() &&
                    std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - attempt_started) <
                        config_.retry_budget.total_budget;
                last_failure = failure;
                if (fallback_eligible) {
                    emit(request, "ModelProfileFallback",
                         JsonValue::Object{{"failed_profile", profile.id.to_string()},
                                           {"code", domain_code_text(failure)}},
                         EventClass::Diagnostic);
                    break; // Try the next candidate profile.
                }
                // Reservations for calls that never completed are released.
                // Ambiguous completions may still have been billed, so only the
                // cost part of the reservation stays held for audit.
                BudgetReservation to_release = reservation.value();
                if (ambiguous) {
                    // Keep only the cost part held; tokens and request count are
                    // released so later admissions are not blocked.
                    to_release.cost_micros = 0;
                }
                (void)ledger_.release(request.task_id, to_release);
                // The original stable error is returned untouched; the retry
                // context is already recorded as an event.
                return failure;
            }
            if (decision.action == RetryAction::RetryAfter && decision.delay.count() > 0) {
                // Retry pacing runs through an Executor timer so shutdown and
                // cancellation can interrupt the wait.
                auto sleeper = executor_.submit_delayed(
                    static_cast<std::int64_t>(decision.delay.count()), [] {});
                if (sleeper.future.valid()) {
                    try {
                        sleeper.future.get();
                    } catch (...) {
                        // Timer cancellation ends the wait; the loop re-checks.
                    }
                }
                if (context.cancelled()) {
                    (void)ledger_.release(request.task_id, reservation.value());
                    return make_model_error(ModelDomainCode::ModelCancelled,
                                            "model call was cancelled during retry backoff", false,
                                            request.operation_id);
                }
            }
        }
    }
    (void)ledger_.release(request.task_id, reservation.value());
    return last_failure;
}

} // namespace mira

#include "support/action_dispatch_support.hpp"
#include "support/m3_support.hpp"
#include "support/scene_environment.hpp"

#include "support/test.hpp"
#include <kairo/executor.hpp>

#include <mira/adapters/simulator/simulator_environment.hpp>
#include <mira/agent_loop.hpp>
#include <mira/behavior_experience.hpp>
#include <mira/event_store.hpp>
#include <mira/model_gateway.hpp>
#include <mira/task_recovery.hpp>

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <string>

namespace {

using namespace mira;
using namespace mira::adapters::simulator;
using namespace mira::testing;

class LoopFixture final {
  public:
    LoopFixture() {
        kairo::ExecutorConfig config;
        config.min_threads = 2;
        config.max_threads = 2;
        config.queue_capacity = 32;
        executor_.initialize(config);
        // The environment exists before anything derives an artifact source
        // from it.
        environment_ = std::make_shared<SimulatorEnvironment>(SimulatorSetup::single_display());
        transport_ = std::make_shared<MockHttpTransport>(std::make_shared<MapSecretResolver>());
        profile_ = std::make_shared<ModelProfile>(
            make_profile(ProtocolDialect::OpenAIResponsesV1, "https://api.test"));
        router_.register_profile(profile_);
        gateway_ = std::make_unique<ModelGateway>(executor_, router_, nullptr, PriceTable{},
                                                  ModelGatewayConfig{});
        gateway_->register_provider(
            std::make_shared<OpenAiCompatibleProvider>(profile_, transport_, artifact_source()));
        admission_ = std::make_shared<SimpleAdmissionGate>();
        gateway_->set_admission_gate(admission_);
    }
    ~LoopFixture() { (void)executor_.shutdown(true); }

    void activate(std::uint64_t epoch = 1) { admission_->activate(spec_.task_id, epoch); }

    [[nodiscard]] AgentLoopSpec &spec() { return spec_; }

    // Serves the simulator's published screenshot artifacts to the wire
    // mapper, exactly as a production host bridges its ArtifactStore. Like a
    // content-addressed consumer it verifies the reference digest and size
    // against the published payload, so a loop that drops or corrupts either
    // field fails here instead of at the endpoint (issue #19).
    class SimulatorArtifactSource final : public IArtifactSource {
      public:
        explicit SimulatorArtifactSource(SimulatorEnvironment &environment)
            : environment_(environment) {}
        Result<std::vector<std::byte>> fetch(const ArtifactRef &reference) override {
            std::vector<std::byte> bytes;
            auto opened = environment_.open_artifact(reference.id, bytes);
            if (!opened) {
                return opened.error();
            }
            if (digest_bytes(bytes) != reference.digest ||
                static_cast<std::uint64_t>(bytes.size()) != reference.byte_size) {
                Error error;
                error.code = ErrorCode::DataLoss;
                error.domain = "mira.test";
                error.safe_message = "artifact reference digest or size mismatch";
                return error;
            }
            return bytes;
        }

      private:
        SimulatorEnvironment &environment_;
    };

    kairo::Executor executor_;
    std::shared_ptr<MockHttpTransport> transport_;
    std::shared_ptr<ModelProfile> profile_;
    ModelRouter router_;
    std::unique_ptr<ModelGateway> gateway_;
    std::shared_ptr<SimpleAdmissionGate> admission_;
    std::shared_ptr<SimulatorEnvironment> environment_;

    [[nodiscard]] std::shared_ptr<IArtifactSource> artifact_source() {
        return std::make_shared<SimulatorArtifactSource>(*environment_);
    }
    AgentLoopSpec spec_ = [] {
        AgentLoopSpec spec;
        spec.task_id = TaskId::generate();
        spec.session_id = SessionId::generate();
        spec.task_epoch = 1;
        spec.goal = "tap the target";
        return spec;
    }();
};

class NeverSatisfied final : public ILoopVerifier {
  public:
    Assessment verify(const Observation &, const DecisionCandidate &,
                      const JournaledActionResult *operation) override {
        return {Verdict::NotSatisfied,
                operation && operation->status == ExecutionStatus::Completed};
    }
};

[[nodiscard]] OperationContext loop_context(std::function<bool()> cancelled = nullptr) {
    OperationContext context;
    context.session = SessionId::generate();
    context.task = TaskId::generate();
    context.operation = OperationId::generate();
    context.started_at = Timestamp::now();
    context.cancellation_requested = std::move(cancelled);
    return context;
}

// Verifies that the simulator actually executed at least one input before
// accepting the model's done claim.
class InputCountVerifier final : public ILoopVerifier {
  public:
    explicit InputCountVerifier(SimulatorEnvironment &environment, std::size_t required_inputs = 1)
        : environment_(environment), required_(required_inputs) {}
    Assessment verify(const Observation &, const DecisionCandidate &decision,
                      const JournaledActionResult *operation) override {
        const auto action = decision.value.find("action");
        if (action == nullptr || !action->is_string() || *action->as_string() != "done") {
            return {Verdict::NotSatisfied,
                    operation && operation->status == ExecutionStatus::Completed};
        }
        return {environment_.executed_inputs().size() >= required_ ? Verdict::Satisfied
                                                                   : Verdict::NotSatisfied,
                operation && operation->status == ExecutionStatus::Completed};
    }

  private:
    SimulatorEnvironment &environment_;
    std::size_t required_;
};

// Unlike the simulator, a screen/tree-only host rejects an observation
// request with neither component. Keep this regression independent of the
// retired Android bridge that exposed it (issue #23).
class ScreenTreeEnvironment final : public IEnvironment {
  public:
    explicit ScreenTreeEnvironment(std::shared_ptr<IEnvironment> inner)
        : inner_(std::move(inner)) {}

    EnvironmentCapabilities capabilities() const override { return inner_->capabilities(); }

    Result<Observation> observe(const ObservationRequest &request,
                                const OperationContext &context) override {
        {
            std::lock_guard lock(mutex_);
            requests_.push_back(request);
        }
        const bool screen_requested = request.required.screen || request.optional.screen;
        const bool structure_requested = request.required.structure || request.optional.structure;
        if (!screen_requested && !structure_requested) {
            Error error;
            error.code = ErrorCode::UnsupportedCapability;
            error.domain = "mira.test.screen-tree";
            error.safe_message = "the host adapter only captures screen and structure components";
            return error;
        }
        return inner_->observe(request, context);
    }

    Result<ExecutionReceipt> execute(const InputSequence &input,
                                     const OperationContext &context) override {
        return inner_->execute(input, context);
    }

    Result<void> interrupt(const OperationContext &context) override {
        return inner_->interrupt(context);
    }

    [[nodiscard]] std::vector<ObservationRequest> requests() const {
        std::lock_guard lock(mutex_);
        return requests_;
    }

  private:
    std::shared_ptr<IEnvironment> inner_;
    mutable std::mutex mutex_;
    std::vector<ObservationRequest> requests_;
};

int scene_only_loop() {
    using Fault = SceneEnvironment::Fault;
    for (auto fault : {Fault::None, Fault::Stale, Fault::Switched, Fault::Revoked}) {
        LoopFixture fixture;
        fixture.activate();
        fixture.spec().profile_id = fixture.profile_->id;
        fixture.transport_->enqueue_json(
            200,
            R"({"id":"r2","status":"completed","model":"m","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"{\"action\":\"done\",\"reason\":\"goal achieved\"}"}]}],"usage":{"input_tokens":8,"output_tokens":2}})");
        auto env = std::make_shared<SceneEnvironment>(fault);
        AgentLoop loop(env, *fixture.gateway_, AgentLoopConfig{});
        InputCountVerifier verifier(*fixture.environment_, 0);
        auto result = loop.run(fixture.spec(), loop_context(), verifier);
        MIRA_CHECK(result && env->checks == (fault == Fault::Revoked ? 0 : 1));
        MIRA_CHECK((result.value().outcome == LoopOutcome::Completed) == (fault == Fault::None));
        const auto calls = fixture.transport_->recorded();
        MIRA_CHECK(calls.size() == 1 && calls.front().body.find("Search") != std::string::npos);
        MIRA_CHECK(calls.front().body.find("input_image") == std::string::npos);
    }
    return 0;
}

class ReceiptOverride final : public IEnvironment {
  public:
    std::shared_ptr<IEnvironment> inner;
    ExecutionStatus status = ExecutionStatus::Completed;
    bool uncertain = false;
    bool fail_verification = false;
    std::function<void()> after_execute;
    EnvironmentCapabilities capabilities() const override { return inner->capabilities(); }
    Result<Observation> observe(const ObservationRequest &request,
                                const OperationContext &context) override {
        if (fail_verification && request.mode == ObservationMode::Verification) {
            Error error;
            error.code = ErrorCode::Internal;
            error.safe_message = "private observation error";
            return error;
        }
        return inner->observe(request, context);
    }
    Result<ExecutionReceipt> execute(const InputSequence &input,
                                     const OperationContext &context) override {
        auto result = inner->execute(input, context);
        if (result) {
            result.value().status = status;
            result.value().side_effect_may_have_occurred = uncertain;
        }
        if (after_execute) {
            after_execute();
        }
        return result;
    }
    Result<void> interrupt(const OperationContext &context) override {
        return inner->interrupt(context);
    }
};

int input_gate_unknown_and_late_results() {
    struct InvalidVerifier final : ILoopVerifier {
        Assessment verify(const Observation &, const DecisionCandidate &,
                          const JournaledActionResult *operation) override {
            return {Verdict::Invalid, operation && operation->status == ExecutionStatus::Completed};
        }
    } invalid;
    enum Scenario {
        NoDispatcher,
        Unknown,
        UncertainRejection,
        CancelledAfterAction,
        InvalidVerdict,
        ObservationFailed,
        CancelledAfterRejection
    };
    for (const auto scenario : {NoDispatcher, Unknown, UncertainRejection, CancelledAfterAction,
                                InvalidVerdict, ObservationFailed, CancelledAfterRejection}) {
        LoopFixture fixture;
        fixture.activate();
        fixture.spec().profile_id = fixture.profile_->id;
        for (int index = 0; index < 2; ++index) {
            fixture.transport_->enqueue_json(
                200,
                R"({"id":"r","status":"completed","model":"m","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"{\"action\":\"tap\",\"x\":0.4,\"y\":0.6,\"reason\":\"first\"}"}]}],"usage":{"input_tokens":8,"output_tokens":3}})");
        }
        auto environment = std::make_shared<ReceiptOverride>();
        environment->inner = fixture.environment_;
        if (scenario == Unknown)
            environment->status = ExecutionStatus::Unknown;
        if (scenario == UncertainRejection || scenario == CancelledAfterRejection)
            environment->status = ExecutionStatus::Rejected;
        environment->uncertain = scenario == UncertainRejection;
        environment->fail_verification = scenario == ObservationFailed;
        bool cancelled = false;
        const bool cancel_after_execute =
            scenario == CancelledAfterAction || scenario == CancelledAfterRejection;
        if (cancel_after_execute)
            environment->after_execute = [&] { cancelled = true; };
        AgentLoop loop(environment, *fixture.gateway_, AgentLoopConfig{});
        auto events = std::make_shared<MemoryEventStore>();
        const auto runtime = RuntimeId::generate();
        loop.set_event_store(events, runtime, fixture.spec().session_id);
        if (scenario != NoDispatcher) {
            wire_scripted_action_dispatch(loop, fixture.spec().session_id, events, runtime);
        }
        NeverSatisfied verifier;
        ILoopVerifier &check =
            scenario == InvalidVerdict ? static_cast<ILoopVerifier &>(invalid) : verifier;
        auto result = loop.run(fixture.spec(), loop_context([&] { return cancelled; }), check);
        MIRA_CHECK(result);
        MIRA_CHECK(result.value().outcome ==
                   (cancel_after_execute ? LoopOutcome::Cancelled : LoopOutcome::Failed));
        MIRA_CHECK(fixture.environment_->executed_inputs().size() ==
                   (scenario == NoDispatcher ? 0U : 1U));
        MIRA_CHECK(fixture.transport_->recorded().size() == 1);
        const auto experience =
            build_behavior_experience(*events, fixture.spec().session_id, fixture.spec().task_id);
        MIRA_CHECK(experience && !experience.value().empty());
        const auto &last = experience.value().back();
        MIRA_CHECK(last.event_type == "LoopSettled");
        const auto settled = "loop settled: " + loop_outcome_name(result.value().outcome);
        if (scenario == NoDispatcher || scenario == CancelledAfterRejection) {
            MIRA_CHECK(last.summary == settled);
        } else {
            MemoryCheckpointStore checkpoints;
            RecoveryPlanner planner(*events, checkpoints);
            auto recovery =
                planner.plan(fixture.spec().task_id, fixture.spec().session_id, Timestamp::now());
            MIRA_CHECK(recovery && recovery.value().checkpoint->pending_actions.size() == 1);
            const bool uncertain = scenario == Unknown || scenario == UncertainRejection;
            MIRA_CHECK(recovery.value().checkpoint->pending_actions.front().status ==
                       (uncertain ? ExecutionStatus::Unknown : ExecutionStatus::Completed));
            MIRA_CHECK(recovery.value().action == RecoveryAction::AlreadyTerminal);
            const auto &action = recovery.value().checkpoint->pending_actions.front();
            MIRA_CHECK(last.summary == settled +
                                           "; unverified action: " + action.action_id.to_string() +
                                           " (" + result.value().safe_summary + ")");
            if (scenario == ObservationFailed)
                MIRA_CHECK(result.value().safe_summary == "verification observation failed");
        }
    }
    return 0;
}

int successful_two_step_loop() {
    LoopFixture fixture;
    fixture.activate();
    fixture.spec().profile_id = fixture.profile_->id;

    // Step 1: tap; step 2: done (after verification sees one executed input).
    fixture.transport_->enqueue_json(
        200,
        R"({"id":"r1","status":"completed","model":"m","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"{\"action\":\"tap\",\"x\":0.4,\"y\":0.6,\"reason\":\"first\"}"}]}],"usage":{"input_tokens":8,"output_tokens":3}})");
    fixture.transport_->enqueue_json(
        200,
        R"({"id":"r2","status":"completed","model":"m","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"{\"action\":\"done\",\"reason\":\"goal achieved\"}"}]}],"usage":{"input_tokens":8,"output_tokens":2}})");

    AgentLoop loop(fixture.environment_, *fixture.gateway_, AgentLoopConfig{});
    auto events = std::make_shared<MemoryEventStore>();
    const auto runtime = RuntimeId::generate();
    loop.set_event_store(events, runtime, fixture.spec().session_id);
    wire_scripted_action_dispatch(loop, fixture.spec().session_id, events, runtime);
    InputCountVerifier verifier(*fixture.environment_, 1);
    auto result = loop.run(fixture.spec(), loop_context(), verifier);
    if (!result.has_value() || result.value().outcome != LoopOutcome::Completed) {
        std::cerr << "loop outcome="
                  << (result.has_value() ? loop_outcome_name(result.value().outcome)
                                         : std::string("<error>") + result.error().safe_message)
                  << " summary=" << (result.has_value() ? result.value().safe_summary : "-")
                  << " steps=" << (result.has_value() ? result.value().steps.size() : 0) << "\n";
    }
    MIRA_CHECK(result.has_value());
    MIRA_CHECK(result.value().outcome == LoopOutcome::Completed);
    MIRA_CHECK(result.value().steps.size() >= 2);
    MemoryCheckpointStore checkpoints;
    auto recovery = RecoveryPlanner(*events, checkpoints)
                        .plan(fixture.spec().task_id, fixture.spec().session_id, Timestamp::now());
    MIRA_CHECK(recovery && recovery.value().checkpoint->recent_actions.size() == 1);
    MIRA_CHECK(recovery.value().checkpoint->pending_actions.empty());
    const auto experience = build_behavior_experience(*events, fixture.spec().session_id,
                                                      fixture.spec().task_id);
    MIRA_CHECK(experience && !experience.value().empty());
    MIRA_CHECK(experience.value().back().summary == "loop settled: Completed");
    MIRA_CHECK(fixture.environment_->executed_inputs().size() == 1);
    MIRA_CHECK(fixture.environment_->executed_inputs()[0].events[0].kind == "tap");
    MIRA_CHECK(fixture.transport_->recorded().size() == 2);
    // The wire request carried the screenshot artifact with the media type
    // recorded at publish time (the simulator labels raw RGBA honestly),
    // not a fabricated octet-stream reference (DEC-013).
    MIRA_CHECK(fixture.transport_->recorded()[0].body.find("input_image") != std::string::npos);
    MIRA_CHECK(fixture.transport_->recorded()[0].body.find("data:image/x-rgba8888;base64,") !=
               std::string::npos);
    // Every request carries the strict decision schema and explicit store.
    for (const auto &recorded : fixture.transport_->recorded()) {
        MIRA_CHECK(recorded.body.find("\"store\":false") != std::string::npos);
        MIRA_CHECK(recorded.body.find("json_schema") != std::string::npos);
    }
    return 0;
}

// Both verification sites — after an action and for a done claim — must reach
// a fail-closed host: every Verification request declares a best-effort
// screen instead of the zero-component request that failed every real-device
// step (issue #23). Pre-fix, this loop settles Failed at the first
// post-action verification.
int verification_observation_declares_components() {
    LoopFixture fixture;
    fixture.activate();
    fixture.spec().profile_id = fixture.profile_->id;
    // Step 1: tap (post-action verification); step 2: done (claim
    // verification).
    fixture.transport_->enqueue_json(
        200,
        R"({"id":"r1","status":"completed","model":"m","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"{\"action\":\"tap\",\"x\":0.4,\"y\":0.6,\"reason\":\"first\"}"}]}],"usage":{"input_tokens":8,"output_tokens":3}})");
    fixture.transport_->enqueue_json(
        200,
        R"({"id":"r2","status":"completed","model":"m","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"{\"action\":\"done\",\"reason\":\"goal achieved\"}"}]}],"usage":{"input_tokens":8,"output_tokens":2}})");

    const auto screen_tree = std::make_shared<ScreenTreeEnvironment>(fixture.environment_);
    AgentLoop loop(screen_tree, *fixture.gateway_, AgentLoopConfig{});
    wire_scripted_action_dispatch(loop, fixture.spec().session_id);
    InputCountVerifier verifier(*fixture.environment_, 1);
    auto result = loop.run(fixture.spec(), loop_context(), verifier);
    if (!result.has_value() || result.value().outcome != LoopOutcome::Completed) {
        std::cerr << "loop outcome="
                  << (result.has_value() ? loop_outcome_name(result.value().outcome)
                                         : std::string("<error>") + result.error().safe_message)
                  << " summary=" << (result.has_value() ? result.value().safe_summary : "-")
                  << "\n";
    }
    MIRA_CHECK(result.has_value());
    MIRA_CHECK(result.value().outcome == LoopOutcome::Completed);

    std::size_t verification_requests = 0;
    for (const auto &request : screen_tree->requests()) {
        if (request.mode == ObservationMode::Full) {
            MIRA_CHECK(request.required.screen);
            continue;
        }
        MIRA_CHECK(request.mode == ObservationMode::Verification);
        ++verification_requests;
        // The screen is declared optional: capture failures must degrade
        // through observation quality, not fail the verification step.
        MIRA_CHECK(!request.required.screen);
        MIRA_CHECK(request.optional.screen);
    }
    MIRA_CHECK(verification_requests == 2);
    MIRA_CHECK(fixture.environment_->executed_inputs().size() == 1);
    return 0;
}

int refused_and_failed_paths() {
    {
        LoopFixture fixture;
        fixture.activate();
        fixture.spec().profile_id = fixture.profile_->id;
        fixture.transport_->enqueue_json(
            200,
            R"({"id":"r","status":"completed","model":"m","output":[{"type":"message","role":"assistant","content":[{"type":"refusal","refusal":"no"}]}],"usage":{}})");
        AgentLoop loop(fixture.environment_, *fixture.gateway_, AgentLoopConfig{});
        wire_scripted_action_dispatch(loop, fixture.spec().session_id);
        ModelDoneVerifier verifier;
        auto result = loop.run(fixture.spec(), loop_context(), verifier);
        MIRA_CHECK(result.has_value());
        MIRA_CHECK(result.value().outcome == LoopOutcome::Failed);
        MIRA_CHECK(fixture.environment_->executed_inputs().empty());
    }
    {
        LoopFixture fixture;
        fixture.activate();
        fixture.spec().profile_id = fixture.profile_->id;
        // Model declares explicit failure.
        fixture.transport_->enqueue_json(
            200,
            R"({"id":"r","status":"completed","model":"m","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"{\"action\":\"fail\",\"reason\":\"impossible\"}"}]}],"usage":{}})");
        AgentLoop loop(fixture.environment_, *fixture.gateway_, AgentLoopConfig{});
        wire_scripted_action_dispatch(loop, fixture.spec().session_id);
        ModelDoneVerifier verifier;
        auto result = loop.run(fixture.spec(), loop_context(), verifier);
        MIRA_CHECK(result.value().outcome == LoopOutcome::Failed);
        MIRA_CHECK(result.value().safe_summary.find("impossible") != std::string::npos);
    }
    {
        LoopFixture fixture;
        fixture.activate();
        fixture.spec().profile_id = fixture.profile_->id;
        MockStep step;
        step.status = 200;
        step.body =
            R"({"id":"r","status":"incomplete","incomplete_details":{"reason":"max_output_tokens"},"output":[],"usage":{}})";
        for (int n = 0; n < 5; ++n)
            fixture.transport_->enqueue(step);
        fixture.transport_->enqueue_json(
            200,
            R"({"id":"r3","status":"completed","model":"m","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"{\"action\":\"done\",\"reason\":\"now\"}"}]}],"usage":{}})");
        AgentLoop loop(fixture.environment_, *fixture.gateway_);
        wire_scripted_action_dispatch(loop, fixture.spec().session_id);
        ModelDoneVerifier verifier;
        auto result = loop.run(fixture.spec(), loop_context(), verifier);
        MIRA_CHECK(result && result.value().outcome == LoopOutcome::Completed);
        MIRA_CHECK(result.value().recoveries == 5);
    }
    return 0;
}

int malformed_decisions_can_be_repaired_on_later_steps() {
    LoopFixture fixture;
    fixture.activate();
    fixture.spec().profile_id = fixture.profile_->id;
    // The first repair is itself malformed. On the next step a fresh repair succeeds.
    for (int i = 0; i < 3; ++i) {
        fixture.transport_->enqueue_json(
            200,
            R"({"id":"r1","status":"completed","model":"m","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"{\"action\":\"detonate\",\"reason\":\"typo\"}"}]}],"usage":{"input_tokens":5,"output_tokens":2}})");
    }
    fixture.transport_->enqueue_json(
        200,
        R"({"id":"r2","status":"completed","model":"m","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"{\"action\":\"done\",\"reason\":\"repaired\"}"}]}],"usage":{"input_tokens":5,"output_tokens":2}})");

    AgentLoop loop(fixture.environment_, *fixture.gateway_, AgentLoopConfig{});
    wire_scripted_action_dispatch(loop, fixture.spec().session_id);
    InputCountVerifier verifier(*fixture.environment_, 0);
    auto result = loop.run(fixture.spec(), loop_context(), verifier);
    MIRA_CHECK(result.has_value());
    MIRA_CHECK(result.value().outcome == LoopOutcome::Completed);
    MIRA_CHECK(result.value().repairs == 2 && result.value().recoveries == 1);
    MIRA_CHECK(fixture.transport_->recorded().size() == 4);
    // The repair request quotes a validation summary, not the raw output.
    MIRA_CHECK(fixture.transport_->recorded()[1].body.find("detonate") == std::string::npos);
    return 0;
}

// A decision that passes the schema but omits action parameters (the
// small-model failure mode from issue #21) must recover with feedback
// instead of settling the loop as Failed on the first step.
int param_missing_decision_recovers_with_feedback() {
    {
        LoopFixture fixture;
        fixture.activate();
        fixture.spec().profile_id = fixture.profile_->id;
        // Step 1: the exact real-device payload from the issue -- swipe
        // without any coordinates passes the schema but cannot compile.
        fixture.transport_->enqueue_json(
            200,
            R"({"id":"r1","status":"completed","model":"m","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"{\"action\": \"swipe\", \"reason\": \"I should open the Settings application.\"}"}]}],"usage":{"input_tokens":8,"output_tokens":4}})");
        // Step 2: the retried decision carries the required coordinates.
        fixture.transport_->enqueue_json(
            200,
            R"({"id":"r2","status":"completed","model":"m","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"{\"action\":\"swipe\",\"x\":0.1,\"y\":0.1,\"end_x\":0.2,\"end_y\":0.2,\"reason\":\"swipe up\"}"}]}],"usage":{"input_tokens":8,"output_tokens":4}})");
        fixture.transport_->enqueue_json(
            200,
            R"({"id":"r3","status":"completed","model":"m","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"{\"action\":\"done\",\"reason\":\"goal achieved\"}"}]}],"usage":{"input_tokens":8,"output_tokens":2}})");

        AgentLoop loop(fixture.environment_, *fixture.gateway_, AgentLoopConfig{});
        wire_scripted_action_dispatch(loop, fixture.spec().session_id);
        InputCountVerifier verifier(*fixture.environment_, 1);
        auto result = loop.run(fixture.spec(), loop_context(), verifier);
        MIRA_CHECK(result.has_value());
        MIRA_CHECK(result.value().outcome == LoopOutcome::Completed);
        MIRA_CHECK(result.value().recoveries == 1);
        // Only the corrected swipe reached the environment.
        MIRA_CHECK(fixture.environment_->executed_inputs().size() == 1);
        MIRA_CHECK(fixture.environment_->executed_inputs()[0].events[0].kind == "swipe");
        MIRA_CHECK(fixture.transport_->recorded().size() == 3);
        // The retry request quotes the compile diagnosis as feedback; the
        // diagnosis is a static string, never the raw model output.
        MIRA_CHECK(fixture.transport_->recorded()[1].body.find("did not compile to an action") !=
                   std::string::npos);
        MIRA_CHECK(fixture.transport_->recorded()[1].body.find(
                       "swipe requires four canonical coordinates") != std::string::npos);
        MIRA_CHECK(!result.value().steps.empty() &&
                   result.value().steps.front().phase == StepPhase::Recovering);
        MIRA_CHECK(!result.value().steps.empty() &&
                   result.value().steps.front().note.find(
                       "swipe requires four canonical coordinates") != std::string::npos);
    }
    {
        LoopFixture fixture;
        fixture.activate();
        fixture.spec().profile_id = fixture.profile_->id;
        for (int index = 0; index < 5; ++index) {
            fixture.transport_->enqueue_json(
                200,
                R"({"id":"r","status":"completed","model":"m","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"{\"action\": \"swipe\", \"reason\": \"still no coordinates\"}"}]}],"usage":{"input_tokens":8,"output_tokens":4}})");
        }
        fixture.transport_->enqueue_json(
            200,
            R"({"id":"r3","status":"completed","model":"m","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"{\"action\":\"done\",\"reason\":\"now\"}"}]}],"usage":{}})");
        AgentLoop loop(fixture.environment_, *fixture.gateway_);
        wire_scripted_action_dispatch(loop, fixture.spec().session_id);
        ModelDoneVerifier verifier;
        auto result = loop.run(fixture.spec(), loop_context(), verifier);
        MIRA_CHECK(result.has_value());
        MIRA_CHECK(result.value().outcome == LoopOutcome::Completed);
        MIRA_CHECK(result.value().recoveries == 5);
        MIRA_CHECK(fixture.environment_->executed_inputs().empty());
        MIRA_CHECK(fixture.transport_->recorded().size() == 6);
    }
    return 0;
}

// The loop-built screenshot reference must satisfy a content-addressed
// consumer: every existing loop test exercises the enforced fetch, this
// focused check pins the semantics of the enforcement itself (issue #19).
int artifact_reference_digest_is_enforced() {
    LoopFixture fixture;
    ObservationRequest request;
    request.required.screen = true;
    auto observed = fixture.environment_->observe(request, loop_context());
    MIRA_CHECK(observed.has_value());
    MIRA_CHECK(observed.value().screen.has_value());
    const auto &screen = observed.value().screen->value;

    ArtifactRef reference;
    reference.id = screen.payload_artifact;
    reference.media_type = screen.payload_media_type;
    reference.sensitivity = Sensitivity::Internal;
    reference.byte_size = screen.payload_byte_size;
    reference.digest = screen.payload_digest;
    const auto fetched = fixture.artifact_source()->fetch(reference);
    MIRA_CHECK(fetched.has_value());
    MIRA_CHECK(fetched.has_value() && fetched.value().size() == screen.payload_byte_size);

    // The pre-fix loop behavior: digest left zeroed while the store holds a
    // real one. The fetch must fail closed instead of serving the payload.
    ArtifactRef undigested = reference;
    undigested.digest = Sha256Digest{};
    const auto mismatch = fixture.artifact_source()->fetch(undigested);
    MIRA_CHECK(!mismatch.has_value());
    MIRA_CHECK(!mismatch.has_value() && mismatch.error().code == ErrorCode::DataLoss);

    // A wrong declared size is rejected the same way.
    ArtifactRef resized = reference;
    resized.byte_size += 1;
    const auto wrong_size = fixture.artifact_source()->fetch(resized);
    MIRA_CHECK(!wrong_size.has_value());
    MIRA_CHECK(!wrong_size.has_value() && wrong_size.error().code == ErrorCode::DataLoss);
    return 0;
}

int verification_not_step_count_ends_work() {
    {
        LoopFixture fixture;
        fixture.activate();
        fixture.spec().profile_id = fixture.profile_->id;
        for (int index = 0; index < 20; ++index) {
            fixture.transport_->enqueue_json(
                200,
                R"({"id":"r","status":"completed","model":"m","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"{\"action\":\"swipe\",\"x\":0.1,\"y\":0.1,\"end_x\":0.2,\"end_y\":0.2,\"reason\":\"r\"}"}]}],"usage":{}})");
        }
        fixture.transport_->enqueue_json(
            200,
            R"({"id":"r3","status":"completed","model":"m","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"{\"action\":\"done\",\"reason\":\"now\"}"}]}],"usage":{}})");
        AgentLoop loop(fixture.environment_, *fixture.gateway_);
        wire_scripted_action_dispatch(loop, fixture.spec().session_id);
        ModelDoneVerifier verifier;
        auto result = loop.run(fixture.spec(), loop_context(), verifier);
        MIRA_CHECK(result && result.value().outcome == LoopOutcome::Completed);
        MIRA_CHECK(fixture.environment_->executed_inputs().size() == 20);
    }
    {
        // The model claims done; verification disagrees; the loop continues
        // and the eventual done verifies.
        LoopFixture fixture;
        fixture.activate();
        fixture.spec().profile_id = fixture.profile_->id;
        fixture.transport_->enqueue_json(
            200,
            R"({"id":"r1","status":"completed","model":"m","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"{\"action\":\"done\",\"reason\":\"premature\"}"}]}],"usage":{}})");
        fixture.transport_->enqueue_json(
            200,
            R"({"id":"r2","status":"completed","model":"m","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"{\"action\":\"tap\",\"x\":0.2,\"y\":0.2,\"reason\":\"again\"}"}]}],"usage":{}})");
        fixture.transport_->enqueue_json(
            200,
            R"({"id":"r3","status":"completed","model":"m","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"{\"action\":\"done\",\"reason\":\"now\"}"}]}],"usage":{}})");

        class OnceVerifier final : public ILoopVerifier {
          public:
            Assessment verify(const Observation &, const DecisionCandidate &decision,
                              const JournaledActionResult *operation) override {
                const auto action = decision.value.find("action");
                if (action == nullptr || !action->is_string() || *action->as_string() != "done") {
                    return {Verdict::NotSatisfied,
                            operation && operation->status == ExecutionStatus::Completed};
                }
                return {++done_claims_ >= 2 ? Verdict::Satisfied : Verdict::NotSatisfied,
                        operation && operation->status == ExecutionStatus::Completed};
            }

          private:
            int done_claims_ = 0;
        };
        AgentLoop loop(fixture.environment_, *fixture.gateway_, AgentLoopConfig{});
        wire_scripted_action_dispatch(loop, fixture.spec().session_id);
        OnceVerifier verifier;
        auto result = loop.run(fixture.spec(), loop_context(), verifier);
        MIRA_CHECK(result.value().outcome == LoopOutcome::Completed);
        MIRA_CHECK(fixture.environment_->executed_inputs().size() == 1);
    }
    return 0;
}

int cancellation_stops_before_next_action() {
    LoopFixture fixture;
    fixture.activate();
    fixture.spec().profile_id = fixture.profile_->id;

    std::atomic<bool> cancel{false};
    // First decision executes; then cancellation is observed.
    fixture.transport_->enqueue_json(
        200,
        R"({"id":"r1","status":"completed","model":"m","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"{\"action\":\"tap\",\"x\":0.3,\"y\":0.3,\"reason\":\"r\"}"}]}],"usage":{}})");
    fixture.transport_->enqueue_json(
        200,
        R"({"id":"r2","status":"completed","model":"m","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"{\"action\":\"tap\",\"x\":0.7,\"y\":0.7,\"reason\":\"never\"}"}]}],"usage":{}})");

    class CancelAfterFirstAction final : public ILoopVerifier {
      public:
        explicit CancelAfterFirstAction(std::atomic<bool> &flag) : flag_(flag) {}
        Assessment verify(const Observation &, const DecisionCandidate &,
                          const JournaledActionResult *operation) override {
            if (flag_.load()) {
                return {Verdict::NotSatisfied,
                        operation && operation->status == ExecutionStatus::Completed};
            }
            flag_.store(true);
            return {Verdict::NotSatisfied,
                    operation && operation->status == ExecutionStatus::Completed};
        }

      private:
        std::atomic<bool> &flag_;
    };

    CancelAfterFirstAction verifier(cancel);
    AgentLoop loop(fixture.environment_, *fixture.gateway_, AgentLoopConfig{});
    wire_scripted_action_dispatch(loop, fixture.spec().session_id);
    auto context = loop_context([&cancel] { return cancel.load(); });
    auto result = loop.run(fixture.spec(), context, verifier);
    MIRA_CHECK(result.has_value());
    MIRA_CHECK(result.value().outcome == LoopOutcome::Cancelled);
    // Exactly one action executed; the cancelled step dispatched nothing.
    MIRA_CHECK(fixture.environment_->executed_inputs().size() == 1);
    return 0;
}

int admission_rejection_prevents_actions() {
    LoopFixture fixture;
    // The gate stays inactive: no request may even leave.
    fixture.spec().profile_id = fixture.profile_->id;
    fixture.transport_->enqueue_json(
        200,
        R"({"id":"r","status":"completed","model":"m","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"{\"action\":\"tap\",\"x\":0.5,\"y\":0.5,\"reason\":\"r\"}"}]}],"usage":{}})");
    AgentLoop loop(fixture.environment_, *fixture.gateway_, AgentLoopConfig{});
    wire_scripted_action_dispatch(loop, fixture.spec().session_id);
    ModelDoneVerifier verifier;
    auto result = loop.run(fixture.spec(), loop_context(), verifier);
    MIRA_CHECK(result.has_value());
    // An unadmitted epoch means the task is no longer active; the
    // loop must stop without dispatching anything.
    MIRA_CHECK(result.value().outcome == LoopOutcome::Cancelled);
    MIRA_CHECK(fixture.environment_->executed_inputs().empty());
    MIRA_CHECK(fixture.transport_->recorded().empty());
    return 0;
}

int rate_limit_is_not_replayed_by_the_loop() {
    LoopFixture fixture;
    fixture.activate();
    fixture.spec().profile_id = fixture.profile_->id;

    MockStep limited;
    limited.status = 429;
    limited.headers = {{"Retry-After", "0"}};
    limited.body = R"({"error":{"code":"rate_limited"}})";
    fixture.transport_->enqueue(std::move(limited));
    fixture.transport_->enqueue_json(
        200,
        R"({"id":"r","status":"completed","model":"m","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"{\"action\":\"done\",\"reason\":\"after retry\"}"}]}],"usage":{"input_tokens":3,"output_tokens":2}})");

    AgentLoop loop(fixture.environment_, *fixture.gateway_, AgentLoopConfig{});
    wire_scripted_action_dispatch(loop, fixture.spec().session_id);
    InputCountVerifier verifier(*fixture.environment_, 0);
    auto result = loop.run(fixture.spec(), loop_context(), verifier);
    MIRA_CHECK(result.has_value());
    MIRA_CHECK(result.value().outcome == LoopOutcome::Failed);
    MIRA_CHECK(fixture.transport_->recorded().size() == 1);
    MIRA_CHECK(fixture.environment_->executed_inputs().empty());
    return 0;
}

int retryable_deadline_recovery_inside_the_loop() {
    LoopFixture fixture;
    fixture.activate();
    fixture.spec().profile_id = fixture.profile_->id;

    // A pre-write network-stage deadline stall carries the retryable hint;
    // no request bytes left, so the gateway resends immediately and the
    // loop still completes on the second request.
    MockStep stalled;
    stalled.pre_write = true;
    stalled.failure =
        make_model_error(ModelDomainCode::ModelDeadlineExceeded, "connect deadline", true);
    fixture.transport_->enqueue(std::move(stalled));
    fixture.transport_->enqueue_json(
        200,
        R"({"id":"r","status":"completed","model":"m","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"{\"action\":\"done\",\"reason\":\"after retry\"}"}]}],"usage":{"input_tokens":3,"output_tokens":2}})");

    AgentLoop loop(fixture.environment_, *fixture.gateway_, AgentLoopConfig{});
    wire_scripted_action_dispatch(loop, fixture.spec().session_id);
    InputCountVerifier verifier(*fixture.environment_, 0);
    auto result = loop.run(fixture.spec(), loop_context(), verifier);
    MIRA_CHECK(result.has_value());
    MIRA_CHECK(result.value().outcome == LoopOutcome::Completed);
    // The stalled attempt plus the resend: exactly two requests left.
    MIRA_CHECK(fixture.transport_->recorded().size() == 2);
    return 0;
}

} // namespace

int main() {
    if (const auto status = scene_only_loop())
        return status;
    if (const int status = input_gate_unknown_and_late_results(); status != 0) {
        return status;
    }
    if (const int status = successful_two_step_loop(); status != 0) {
        return status;
    }
    if (const int status = verification_observation_declares_components(); status != 0) {
        return status;
    }
    if (const int status = refused_and_failed_paths(); status != 0) {
        return status;
    }
    if (const int status = malformed_decisions_can_be_repaired_on_later_steps(); status != 0) {
        return status;
    }
    if (const int status = param_missing_decision_recovers_with_feedback(); status != 0) {
        return status;
    }
    if (const int status = artifact_reference_digest_is_enforced(); status != 0) {
        return status;
    }
    if (const int status = verification_not_step_count_ends_work(); status != 0) {
        return status;
    }
    if (const int status = cancellation_stops_before_next_action(); status != 0) {
        return status;
    }
    if (const int status = admission_rejection_prevents_actions(); status != 0) {
        return status;
    }
    if (const int status = rate_limit_is_not_replayed_by_the_loop(); status != 0) {
        return status;
    }
    if (const int status = retryable_deadline_recovery_inside_the_loop(); status != 0) {
        return status;
    }
    return 0;
}

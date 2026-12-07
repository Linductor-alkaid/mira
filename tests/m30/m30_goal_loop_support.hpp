#pragma once

#include "support/action_dispatch_support.hpp"
#include "support/m3_support.hpp"

#include <mira/adapters/simulator/simulator_environment.hpp>
#include <mira/interaction_coordinator.hpp>

#include <iostream>
#include <string_view>

namespace mira::testing {

inline Result<void>
run_goal_loop(kairo::Executor &executor,
              std::shared_ptr<adapters::simulator::SimulatorEnvironment> environment,
              std::shared_ptr<IEventStore> events, RuntimeId runtime, const TaskSnapshot &task,
              std::string_view goal, OperationContext context,
              ObservationId recovered_observation = {}) {
    class Verifier final : public ILoopVerifier {
      public:
        Verifier(const adapters::simulator::SimulatorEnvironment &environment, SessionId session,
                 ObservationId recovered_observation)
            : environment_(environment), session_(session),
              recovered_observation_(recovered_observation),
              inputs_before_(environment.executed_inputs().size()) {}

        Verdict verify(const Observation &fresh, const DecisionCandidate &) override {
            const auto inputs = environment_.executed_inputs();
            if (fresh.session_id != session_ || !fresh.screen ||
                fresh.id == recovered_observation_ || inputs.size() != inputs_before_ + 1 ||
                inputs.back().events.size() != 1 || inputs.back().events.front().kind != "tap")
                return Verdict::Invalid;
            observation = fresh.id;
            return Verdict::Satisfied;
        }

        ObservationId observation;

      private:
        const adapters::simulator::SimulatorEnvironment &environment_;
        SessionId session_;
        ObservationId recovered_observation_;
        std::size_t inputs_before_;
    } verifier(*environment, task.session_id, recovered_observation);

    ModelRouter router;
    auto profile = std::make_shared<ModelProfile>(
        make_profile(ProtocolDialect::OpenAIResponsesV1, "https://api.test"));
    router.register_profile(profile);
    ModelGateway gateway(executor, std::move(router), nullptr, PriceTable{});
    auto provider = std::make_shared<ScriptedProvider>(
        profile, std::vector{text_response(decision_body("tap", 0.4, 0.6, "fixture action"))});
    gateway.register_provider(provider);
    auto admission = std::make_shared<SimpleAdmissionGate>();
    admission->activate(task.id, task.epoch);
    gateway.set_admission_gate(admission);
    gateway.set_event_store(events, runtime, task.session_id);

    AgentLoop loop(environment, gateway, {.max_steps = 1, .max_recoveries_per_step = 0});
    loop.set_event_store(events, runtime, task.session_id);
    wire_scripted_action_dispatch(loop, task.session_id, events, runtime);
    for (const auto &constraint : task.user_constraints) {
        if (const auto queued = loop.enqueue_user_message(constraint); !queued)
            return queued.error();
    }

    const AgentLoopSpec spec{task.id, task.session_id, task.epoch, std::string(goal), profile->id};
    context.task_epoch = task.epoch;
    const auto result = loop.run(spec, context, verifier);
    if (!result)
        return result.error();
    const auto &steps = result.value().steps;
    if (result.value().outcome != LoopOutcome::Completed || provider->consumed() != 1 ||
        steps.size() != 1 || !steps.front().verified || steps.front().observation.is_nil() ||
        steps.front().observation == recovered_observation ||
        steps.front().observation == verifier.observation) {
        std::cerr << "goal loop: " << result.value().safe_summary << '\n';
        return interaction_error(ErrorCode::InvalidState,
                                 InteractionDomainCode::RuntimeCommandFailed,
                                 "fixture goal loop did not verify new work");
    }
    return {};
}

} // namespace mira::testing

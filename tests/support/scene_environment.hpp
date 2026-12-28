#pragma once
#include <mira/environment.hpp>

namespace mira::testing {
class SceneEnvironment final : public IEnvironment {
  public:
    enum class Fault { None, Stale, Switched, Revoked };
    explicit SceneEnvironment(Fault fault = Fault::None) : fault_(fault) {}
    EnvironmentCapabilities capabilities() const override {
        EnvironmentCapabilities caps;
        caps.perception_sources = revoked ? 0 : 1;
        return caps;
    }
    Result<Observation> observe(const ObservationRequest &request,
                                const OperationContext &context) override {
        if (revoked)
            return Observation{}; // Simulate a permissive adapter on capability loss.
        if (request.required.screen || request.optional.screen || !request.required.perception)
            return Error{};
        Observation result;
        result.session_id = context.session;
        result.environment_epoch = 3;
        result.id = ObservationId::generate();
        auto &span = result.aggregate_span;
        span.normalized_begin = span.normalized_end = Timestamp::now();
        auto &item = result.perception.emplace_back();
        item.environment_epoch = 3;
        item.provenance.source = "desk";
        item.capture = span;
        item.value.id = EvidenceId::generate();
        item.value.space = CoordinateSpaceId::generate();
        item.value.kind = "ocr.text";
        item.value.label = "Search";
        item.value.bounds = {1, 2, 5, 9};
        if (request.mode == ObservationMode::Verification) {
            ++checks;
            if (fault_ == Fault::Switched)
                item.provenance.source = "other";
            if (fault_ == Fault::Stale)
                item.capture.normalized_begin = context.started_at;
        }
        if (fault_ == Fault::Revoked)
            revoked = true;
        return result;
    }
    Result<ExecutionReceipt> execute(const InputSequence &, const OperationContext &) override {
        return ExecutionReceipt{ExecutionStatus::Completed, false, 3, {}};
    }
    Result<void> interrupt(const OperationContext &) override { return {}; }
    bool revoked = false;
    int checks = 0;

  private:
    Fault fault_;
};

} // namespace mira::testing

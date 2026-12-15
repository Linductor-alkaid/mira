#pragma once
#include <mira/environment.hpp>

namespace mira::testing {
class SceneEnvironment final : public IEnvironment {
  public:
    explicit SceneEnvironment(bool stale) : stale_(stale) {}
    EnvironmentCapabilities capabilities() const override {
        EnvironmentCapabilities caps;
        caps.perception_sources = 1;
        return caps;
    }
    Result<Observation> observe(const ObservationRequest &request,
                                const OperationContext &context) override {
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
            if (stale_)
                item.capture.normalized_begin = context.started_at;
        }
        return result;
    }
    Result<ExecutionReceipt> execute(const InputSequence &, const OperationContext &) override {
        return Error{};
    }
    Result<void> interrupt(const OperationContext &) override { return {}; }
    int checks = 0;

  private:
    bool stale_;
};

} // namespace mira::testing

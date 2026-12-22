#pragma once

#include <mira/core_contracts.hpp>

#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <vector>

namespace kairo {
class Executor;
}

namespace mira {
struct IntakeWork final {
    std::int64_t sequence = 0;
    Id128 acceptance;
    Id128 work;
    std::string original;
    TaskState state = TaskState::Idle;
    OperationId operation{};
    std::string usage;
};

// One serial owner of durable intake. A missing original means lookup only.
class SqliteIntake final {
  public:
    static Result<std::unique_ptr<SqliteIntake>> open(kairo::Executor &,
                                                      const std::filesystem::path &, Id128 agent,
                                                      std::uint64_t bytes, std::size_t capacity,
                                                      std::function<void()> wake);
    ~SqliteIntake();
    Result<std::future<Result<Id128>>> submit(std::string identity, std::string destination,
                                              std::optional<std::string> original);
    Result<std::future<Result<IntakeWork>>> progress(Id128 acceptance);
    Result<std::optional<IntakeWork>> next(std::int64_t after);
    // The scan includes unfinished operations for lookup only. A matching
    // recovered operation can move to Failed (accounting, no live answer).
    // Idle/Paused -> Reasoning before provider handoff. Only the matching operation
    // can settle. Paused means proven not dispatched; Recovering is never retried.
    Result<void> transition(const IntakeWork &, TaskState, OperationId = {}, std::string draft = {},
                            std::string usage = {});
    Result<std::size_t> close_until(std::chrono::steady_clock::time_point);
    // Read only after the writer drained.
    const std::vector<OperationId> &unresolved() const;

  private:
    class Impl;
    explicit SqliteIntake(std::unique_ptr<Impl>);
    std::unique_ptr<Impl> impl_;
};
} // namespace mira

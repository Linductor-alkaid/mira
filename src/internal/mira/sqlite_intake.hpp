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
    std::string scope;
    bool held = false;
    std::string prior;          // sealed operation records in order, one JSON object per line
    bool waiting = false;       // paused solely by a newer input, eligible for a targeted revisit
    bool delivery = false;      // current operation belongs to the outbound channel
    std::string relations;      // work-bound judgments made by this input, never a global release
    std::string outbound;       // retained for channel settlement, never a lookup argument
    bool reply_pending = false; // confirmed delivery without its experience
    std::int64_t sent_sequence = 0; // channel take, not preparation or confirmation
    std::optional<ErrorCode> reply_memory_error{};
};

struct ExternalMessage final {
    std::int64_t sequence;
    Id128 id;
    bool delivered;
    std::string envelope;
};

struct SealedOperation final {
    OperationId operation;
    std::string evidence;
    std::string relations{};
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
                                              std::string scope,
                                              std::optional<std::string> original);
    Result<std::future<Result<IntakeWork>>> progress(Id128 acceptance);
    Result<std::optional<IntakeWork>> next(std::int64_t after);
    // Newest first. Only originals with identical scope and destination.
    Result<std::vector<IntakeWork>> candidates(const IntakeWork &);
    // Newest first across all endpoints, excluding the current original.
    Result<std::vector<ExternalMessage>> timeline(std::int64_t current, std::size_t count,
                                                  std::size_t bytes);
    // The scan includes unfinished operations for lookup only. A matching
    // receipt settles accounting or delivery, never resumes the old loop.
    // Seal the current operation in the same commit that prepares the next.
    // Only a first, untaken offer may return to Paused.
    Result<void> transition(const IntakeWork &, TaskState, OperationId = {},
                            std::string outbound = {}, std::string usage = {},
                            SealedOperation previous = {});
    // Restart only: finish a confirmed reply without contacting any adapter.
    Result<void> record_reply(const IntakeWork &);
    // Only the active operation can be taken, once, directly by its adapter.
    [[nodiscard]] bool take(OperationId);
    Result<bool> take_delivery(Id128 acceptance, OperationId);
    void stop_handoffs();
    Result<std::size_t> close_until(std::chrono::steady_clock::time_point);
    // Read only after the writer drained.
    const std::vector<OperationId> &unresolved() const;

  private:
    class Impl;
    explicit SqliteIntake(std::unique_ptr<Impl>);
    std::unique_ptr<Impl> impl_;
};
} // namespace mira

#pragma once

#include <mira/workflow_runtime.hpp>

#include <chrono>
#include <functional>
#include <memory>

namespace mira {

struct SkillHintRecoveryAccess final {
    WorkflowRuntime::SkillHintSessionAuthorizer authorize_session;
    WorkflowRuntime::SkillHintSourceAuthorizer authorize_source;
};

struct SkillHintRecoveryPollerOptions final {
    std::chrono::milliseconds interval{1000};
    std::chrono::milliseconds scan_timeout{5000};
    std::size_t directory_limit = 4;
    std::size_t source_page_limit = 8;
};

struct SkillHintRecoveryOutcome final {
    WorkflowRuntime::SkillHintRecoverySource source;
    SessionSequence through = 0;
    std::optional<WorkflowRuntime::SkillHintPage> page{};
    std::optional<Error> error{};
};

struct SkillHintRecoveryReport final {
    std::size_t pending_sessions = 0;
    std::vector<SkillHintRecoveryOutcome> outcomes{};
    std::optional<Error> scan_error{};
};

struct SkillHintRecoveryPollerStatus final {
    bool running = false;
    std::size_t scans = 0;
    std::size_t skipped_overlaps = 0;
    std::size_t authorization_unavailable = 0;
    std::size_t pending_sessions = 0;
    std::size_t completed_pages = 0;
    std::size_t failures = 0;
    std::uint64_t executor_failures = 0;
    std::optional<Error> last_error{};
};

// An empty grant pauses this tick. Live authorization, hint production and
// observation run within the tick. Callbacks must cooperate with its deadline
// and cancellation and may not await a peer on the same Executor pool.
using SkillHintRecoveryAccessProvider =
    std::function<Result<std::optional<SkillHintRecoveryAccess>>(const OperationContext &)>;
using SkillHintRecoveryObserver = std::function<void(const SkillHintRecoveryReport &)>;

class SkillHintRecoveryPoller final {
  public:
    // One host owner per learning scope and original event store. Keep
    // the workflow, catalog, journals and Executor alive through close.
    [[nodiscard]] static Result<std::unique_ptr<SkillHintRecoveryPoller>>
    start(kairo::Executor &executor, WorkflowRuntime &workflow, IEventStore &events,
          const SkillPublicationRegistry &skills, SkillHintRecoveryAccessProvider access,
          WorkflowRuntime::SkillHintCandidateProvider provide,
          SkillHintRecoveryObserver observer = {}, SkillHintRecoveryPollerOptions options = {});

    ~SkillHintRecoveryPoller();
    SkillHintRecoveryPoller(const SkillHintRecoveryPoller &) = delete;
    SkillHintRecoveryPoller &operator=(const SkillHintRecoveryPoller &) = delete;

    [[nodiscard]] SkillHintRecoveryPollerStatus status() const;
    [[nodiscard]] Result<void> close(std::chrono::milliseconds timeout = std::chrono::seconds{5});

  private:
    struct State;
    explicit SkillHintRecoveryPoller(std::shared_ptr<State> state);
    std::shared_ptr<State> state_;
};

} // namespace mira

#include <mira/detail/periodic_recovery_timer.hpp>
#include <mira/skill_hint_recovery_poller.hpp>

#include <mutex>
#include <utility>

namespace mira {
namespace {
using memory_recording_detail::PeriodicRecoveryTimer;

constexpr std::string_view kRecoveryDomain = "mira.workflow.skill_hint_recovery";

Error recovery_error(ErrorCode code, const char *message) {
    Error error;
    error.code = code;
    error.domain = kRecoveryDomain;
    error.safe_message = message;
    return error;
}

Result<void> check_scan(const OperationContext &operation) {
    if (operation.cancelled())
        return recovery_error(ErrorCode::Cancelled, "skill hint recovery was cancelled");
    if (operation.expired(Timestamp::now()))
        return recovery_error(ErrorCode::DeadlineExceeded, "skill hint recovery expired");
    return {};
}

bool permits(const SkillHintRecoveryAccess &access, const MemoryScope &scope,
             const WorkflowRuntime::SkillHintRecoverySource &source) {
    try {
        return access.authorize_session(scope, source);
    } catch (...) {
        return false;
    }
}
} // namespace

struct SkillHintRecoveryPoller::State final {
    State(WorkflowRuntime &owner, IEventStore &journal, const SkillPublicationRegistry &catalog,
          const MemoryScope &scope, std::uint64_t learning_revision,
          SkillHintRecoveryAccessProvider access_provider,
          WorkflowRuntime::SkillHintCandidateProvider candidate_provider,
          SkillHintRecoveryObserver report_observer, SkillHintRecoveryPollerOptions configuration)
        : workflow(owner), events(journal), skills(catalog), binding(scope),
          revision(learning_revision), access(std::move(access_provider)),
          provide(std::move(candidate_provider)), observer(std::move(report_observer)),
          options(configuration) {}

    void failure(const Error &error) {
        ++diagnostics.failures;
        diagnostics.last_error = error;
    }

    Result<void> discover(const SkillHintRecoveryAccess &grant, const OperationContext &operation) {
        auto page = workflow.pending_settled_skill_hints(
            events, operation,
            [&](const MemoryScope &scope, const WorkflowRuntime::SkillHintRecoverySource &source) {
                return scope == binding && permits(grant, scope, source);
            },
            {.after_sequence = after,
             .through_sequence = directory_through,
             .limit = options.directory_limit,
             .expected_learning_revision = revision});
        if (!page)
            return page.error();
        after = page.value().has_more ? page.value().next_sequence : 0;
        directory_through =
            page.value().has_more ? std::optional{page.value().snapshot_through} : std::nullopt;
        pending = std::move(page).value().entries;
        next = 0;
        return {};
    }

    SkillHintRecoveryReport advance(const SkillHintRecoveryAccess &grant,
                                    const OperationContext &operation) {
        SkillHintRecoveryReport report;
        if (next == pending.size()) {
            const auto discovered = discover(grant, operation);
            if (!discovered) {
                report.scan_error = discovered.error();
                return report;
            }
        }
        report.outcomes.reserve(pending.size() - next);
        while (next < pending.size()) {
            if (const auto active = check_scan(operation); !active) {
                report.scan_error = active.error();
                break;
            }
            const auto &entry = pending[next++];
            if (!permits(grant, binding, entry.source))
                continue;
            if (entry.error) {
                report.outcomes.push_back({entry.source, entry.through, {}, entry.error});
                continue;
            }
            auto work = operation;
            work.session = entry.source.session;
            auto page = workflow.advance_settled_skill_hints(
                skills, events, entry.source.runtime, work,
                [&](const WorkflowRuntime::SkillHintSource &source, const MemoryScope &scope,
                    std::string_view skill) {
                    return scope == binding && permits(grant, scope, entry.source) &&
                           grant.authorize_source(source, scope, skill);
                },
                provide,
                {.limit = options.source_page_limit,
                 .through_sequence = entry.through,
                 .expected_learning_revision = revision});
            if (!page) {
                report.outcomes.push_back({entry.source, entry.through, {}, page.error()});
                continue;
            }
            report.outcomes.push_back({entry.source, entry.through, std::move(page).value()});
        }
        report.pending_sessions = pending.size() - next;
        return report;
    }

    void collect(const SkillHintRecoveryReport &report, bool cancelled) {
        const std::lock_guard lock(mutex);
        diagnostics.pending_sessions = report.pending_sessions;
        if (report.scan_error && (!cancelled || report.scan_error->code != ErrorCode::Cancelled))
            failure(*report.scan_error);
        for (const auto &entry : report.outcomes) {
            if (entry.page)
                ++diagnostics.completed_pages;
            if (entry.error && (!cancelled || entry.error->code != ErrorCode::Cancelled))
                failure(*entry.error);
        }
    }

    void tick(const OperationContext &operation) {
        const auto current = workflow.check_skill_hint_binding(revision);
        if (!current) {
            const std::lock_guard lock(mutex);
            failure(current.error());
            return;
        }
        const auto grant = access(operation);
        if (operation.cancelled())
            return;
        const auto active = check_scan(operation);
        if (!active || !grant) {
            const std::lock_guard lock(mutex);
            failure(!active ? active.error() : grant.error());
            return;
        }
        if (!grant.value()) {
            const std::lock_guard lock(mutex);
            ++diagnostics.authorization_unavailable;
            return;
        }
        if (!grant.value()->authorize_session || !grant.value()->authorize_source) {
            const std::lock_guard lock(mutex);
            failure(recovery_error(ErrorCode::InvalidArgument,
                                   "incomplete skill hint recovery access"));
            return;
        }
        const auto report = advance(*grant.value(), operation);
        collect(report, operation.cancelled());
        if (observer && !operation.cancelled())
            observer(report);
    }

    WorkflowRuntime &workflow;
    IEventStore &events;
    const SkillPublicationRegistry &skills;
    const MemoryScope binding;
    const std::uint64_t revision;
    const SkillHintRecoveryAccessProvider access;
    const WorkflowRuntime::SkillHintCandidateProvider provide;
    const SkillHintRecoveryObserver observer;
    const SkillHintRecoveryPollerOptions options;

    // The cadence serializes all recovery passes.
    SessionSequence after = 0;
    std::optional<SessionSequence> directory_through;
    std::vector<WorkflowRuntime::PendingSkillHintSource> pending;
    std::size_t next = 0;

    std::mutex mutex;
    SkillHintRecoveryPollerStatus diagnostics;
    std::unique_ptr<PeriodicRecoveryTimer> timer;
};

SkillHintRecoveryPoller::SkillHintRecoveryPoller(std::shared_ptr<State> state)
    : state_(std::move(state)) {}

SkillHintRecoveryPoller::~SkillHintRecoveryPoller() { state_->timer.reset(); }

Result<std::unique_ptr<SkillHintRecoveryPoller>> SkillHintRecoveryPoller::start(
    kairo::Executor &executor, WorkflowRuntime &workflow, IEventStore &events,
    const SkillPublicationRegistry &skills, SkillHintRecoveryAccessProvider access,
    WorkflowRuntime::SkillHintCandidateProvider provide, SkillHintRecoveryObserver observer,
    SkillHintRecoveryPollerOptions options) {
    if (!access || !provide || options.directory_limit == 0 || options.directory_limit > 32 ||
        options.source_page_limit == 0 || options.source_page_limit > 32)
        return recovery_error(ErrorCode::InvalidArgument,
                              "invalid skill hint recovery configuration");
    const auto binding = workflow.skill_hint_context();
    if (!binding)
        return binding.error();
    auto state = std::make_shared<State>(workflow, events, skills, binding.value().scope,
                                         binding.value().revision, std::move(access),
                                         std::move(provide), std::move(observer), options);
    auto poller = std::unique_ptr<SkillHintRecoveryPoller>(new SkillHintRecoveryPoller(state));
    auto timer = PeriodicRecoveryTimer::start(
        executor, options.interval, options.scan_timeout, kRecoveryDomain,
        [weak = std::weak_ptr<State>{state}](const OperationContext &operation) {
            if (const auto owner = weak.lock())
                owner->tick(operation);
        });
    if (!timer)
        return timer.error();
    state->timer = std::move(timer).value();
    return poller;
}

SkillHintRecoveryPollerStatus SkillHintRecoveryPoller::status() const {
    const auto cadence = state_->timer->status();
    const std::lock_guard lock(state_->mutex);
    auto status = state_->diagnostics;
    status.running = cadence.running;
    status.scans = cadence.scans;
    status.skipped_overlaps = cadence.skipped_overlaps;
    status.executor_failures = cadence.executor_failures;
    status.failures += cadence.callback_failures;
    if (cadence.last_error)
        status.last_error = cadence.last_error;
    return status;
}

Result<void> SkillHintRecoveryPoller::close(std::chrono::milliseconds timeout) {
    return state_->timer->close(timeout);
}

} // namespace mira

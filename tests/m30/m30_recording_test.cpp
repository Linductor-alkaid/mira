#include "m30_support.hpp"
#include "support/conversation_loop_support.hpp"

#include <mira/conversation_log.hpp>
#include <mira/memory_recording_report.hpp>
#include <mira/settled_memory_recovery.hpp>

#include <algorithm>
#include <atomic>
#include <exception>
#include <future>

using namespace mira;
using namespace mira::testing;

namespace {

int external_dialog_settlement_records_one_episode() {
    MemoryAgentFixture host;
    const auto principal = m28::make_principal();
    const auto session = SessionId::generate();
    const auto task = TaskId::generate();
    const auto settlement = EventId::generate();
    const auto scope = memory_session_scope(principal, session);
    MemoryAgentConfig config;
    config.durable_record_pages = true;
    MemoryAgentService memory(host.executor, host.memory, host.events, host.runtime, {}, config);
    MIRA_CHECK(memory.initialize());
    AgentLoopSpec work{task, session, 3, "Product dialog", {}};
    auto context = memory_context(work);
    MIRA_CHECK(!append_answered_conversation(*host.events, host.runtime, {}, context));
    const auto receipt =
        append_answered_conversation(*host.events, host.runtime, settlement, context);
    MIRA_CHECK(receipt && receipt.value().session_sequence == 1);
    const auto replay =
        append_answered_conversation(*host.events, host.runtime, settlement, context);
    MIRA_CHECK(replay && replay.value().session_sequence == receipt.value().session_sequence);
    auto wrong = context;
    wrong.session = SessionId::generate();
    MIRA_CHECK(!append_answered_conversation(*host.events, host.runtime, settlement, wrong));
    MemoryWorkBinding binding;
    binding.principal = principal;
    binding.work = work;
    binding.scopes = {scope};
    MIRA_CHECK(memory.bind(std::move(binding)));
    MIRA_CHECK(memory.retire(task));
    MemoryAgentRequest request;
    request.mode = MemoryAgentMode::Record;
    request.task = task;
    request.write_scope = scope;
    const auto job = memory.submit(request, context);
    MIRA_CHECK(job && job.value().result.wait_for(3s) == std::future_status::ready);
    const auto result = job.value().result.get();
    MIRA_CHECK(result && result.value().recording_counts().applied == 1);
    MemoryQuery query;
    query.scopes = {scope};
    const auto read = host.memory->query(query);
    MIRA_CHECK(read && read.value().records.size() == 1);
    const auto &record = read.value().records.front();
    MIRA_CHECK(record.scope == scope && record.kind == MemoryKind::Episode && record.version == 1 &&
               record.provenance == std::vector{settlement});
    query.scopes = {memory_session_scope(principal, wrong.session)};
    const auto isolated = host.memory->query(query);
    MIRA_CHECK(isolated && isolated.value().records.empty());
    MIRA_CHECK(memory.release_work(task));
    MIRA_CHECK(memory.close());
    return 0;
}

int collects_six_recording_systems() {
    MemoryRecordingReport report;
    AgentPersonaSuggestionReceipt persona{Id128::generate(), true};
    report.collect(Result{persona});

    MemoryAgentResult record;
    record.mode = MemoryAgentMode::Record;
    record.more_pending = true;
    record.rejected_record_rows = 1;
    record.consolidation.candidates_truncated = 2;
    ConsolidationEntry same_claim;
    same_claim.reason_code = "duplicate-noop";
    ConsolidationEntry awaiting_approval;
    awaiting_approval.disposition = CandidateDisposition::PendingApproval;
    record.consolidation.entries = {same_claim, awaiting_approval};
    report.collect(Result{record});

    Error denied;
    denied.code = ErrorCode::PermissionDenied;
    report.collect(Result<SocialMessageAttributeReport>{denied});

    ConsolidationReport world;
    world.entries.emplace_back();
    report.collect_world_fact(Result{world});

    GoalCreationReceipt first_goal;
    GoalCreationReceipt repeated_goal;
    repeated_goal.idempotent_replay = true;
    report.collect(Result{std::vector{first_goal, repeated_goal}});
    RecurringPlanCreationReceipt repeated_plan;
    repeated_plan.idempotent_replay = true;
    report.collect(Result{repeated_plan});

    WorkflowRuntime::SkillHintRecordReport skill;
    ConsolidationEntry rejected_hint;
    rejected_hint.disposition = CandidateDisposition::RejectedForbidden;
    skill.consolidation.entries.push_back(rejected_hint);
    report.collect(Result{skill});
    Error unavailable;
    unavailable.code = ErrorCode::Unavailable;
    unavailable.retryable = true;
    report.collect(Result<WorkflowRuntime::SkillHintRecordReport>{unavailable});

    const auto attempts = report.attempts();
    MIRA_CHECK(attempts.size() == 8);
    MIRA_CHECK(attempts[0].system == MemoryRecordingSystem::Persona &&
               attempts[0].counts.pending_approval == 1 && attempts[0].counts.replayed == 1 &&
               attempts[0].counts.applied == 0);
    MIRA_CHECK(attempts[1].system == MemoryRecordingSystem::Event && attempts[1].more_pending &&
               attempts[1].counts.unchanged == 1 && attempts[1].counts.pending_approval == 1 &&
               attempts[1].counts.rejected == 1 && attempts[1].counts.truncated == 2);
    MIRA_CHECK(attempts[2].system == MemoryRecordingSystem::Social &&
               attempts[2].error == ErrorCode::PermissionDenied && !attempts[2].retryable &&
               attempts[2].counts.rejected == 0);
    MIRA_CHECK(attempts[3].system == MemoryRecordingSystem::World &&
               attempts[3].counts.applied == 1 && !attempts[3].error);
    MIRA_CHECK(attempts[4].system == MemoryRecordingSystem::Goal &&
               attempts[4].counts.applied == 1 && attempts[4].counts.replayed == 1 &&
               attempts[4].counts.unchanged == 1);
    MIRA_CHECK(attempts[5].system == MemoryRecordingSystem::Goal &&
               attempts[5].counts.applied == 0 && attempts[5].counts.replayed == 1);
    MIRA_CHECK(attempts[6].system == MemoryRecordingSystem::Skill &&
               attempts[6].counts.rejected == 1 && !attempts[6].error);
    MIRA_CHECK(attempts[7].system == MemoryRecordingSystem::Skill &&
               attempts[7].error == ErrorCode::Unavailable && attempts[7].retryable);
    const auto goals = report.totals(MemoryRecordingSystem::Goal);
    MIRA_CHECK(goals.applied == 1 && goals.unchanged == 2 && goals.replayed == 2);
    const auto skills = report.totals(MemoryRecordingSystem::Skill);
    MIRA_CHECK(skills.rejected == 1 && skills.applied == 0);
    return 0;
}

SessionId record_receipt_partition(const MemoryWorkBinding &binding) {
    const auto hash = digest_string(
        "mira.memory-agent.record-partition.v1:" + binding.principal.tenant_id.to_string() + ':' +
        binding.principal.user_id.to_string() + ':' + binding.work.session_id.to_string() + ':' +
        binding.work.task_id.to_string() + ':' +
        memory_erasure_scope_digest(binding.scopes.front()).to_string());
    Id128::Bytes bytes{};
    std::copy_n(hash.bytes.begin(), bytes.size(), bytes.begin());
    return SessionId{Id128{bytes}};
}

int settlement_records_memory() {
    InteractionMemoryFixture host(
        [](const MemoryAgentInput &input, const OperationContext &) -> Result<MemoryAgentProposal> {
            MemoryAgentProposal proposal;
            if (input.mode == MemoryAgentMode::Record && !input.events.empty()) {
                proposal.memories = {{MemoryKind::Preference, {"tone=brief", {0}}},
                                     {MemoryKind::RecoveryLesson, {"model guessed lesson", {0}}},
                                     {MemoryKind::SocialAttribute, {"model guessed name", {0}}}};
            }
            return proposal;
        });
    const auto input = host.coordinator->submit_input(host.input("record"));
    MIRA_CHECK(input && input.value().task_id);
    const auto task = *input.value().task_id;
    MIRA_CHECK(host.coordinator->register_sink(task, std::make_shared<m28::RecordingSink>()));
    MIRA_CHECK(host.finish(task));
    MIRA_CHECK(host.storage.fact(host.binding(input.value()), "volume", "30"));
    const auto settled = host.coordinator->record_settlement("record", TaskState::Completed);
    MIRA_CHECK(settled && settled.value().stage == InputStage::TaskSettled);
    const auto result = host.finish(task);
    MIRA_CHECK(result && result.value().mode == MemoryAgentMode::Record);
    // DEC-115: the model-recorded preference writes automatically at its
    // source trust level beside the deterministic fact.
    MIRA_CHECK(result.value().consolidation.count_of(CandidateDisposition::Applied) == 2);
    MIRA_CHECK(result.value().consolidation.pending_approval.empty());
    MIRA_CHECK(result.value().consolidation.count_of(CandidateDisposition::RejectedInvalid) == 2);
    MIRA_CHECK(result.value().consolidation.entries.back().reason_code ==
               "social-assertion-requires-host-source");
    MemoryQuery query;
    query.scopes = host.binding(input.value()).scopes;
    const auto recorded = host.storage.memory->query(query);
    MIRA_CHECK(recorded && recorded.value().records.size() == 2);
    bool fact_stored = false;
    bool preference_stored = false;
    for (const auto &record : recorded.value().records) {
        if (record.statement == "volume=30") {
            fact_stored = record.verification == MemoryVerification::Verified;
        } else {
            preference_stored = record.verification == MemoryVerification::Unverified;
        }
    }
    MIRA_CHECK(fact_stored && preference_stored);
    const auto status = host.coordinator->memory_status(host.principal, task);
    MIRA_CHECK(status && status.value().terminal && status.value().job);
    MIRA_CHECK(host.coordinator->record_settlement("record", TaskState::Completed));
    MIRA_CHECK(host.coordinator->memory_status(host.principal, task).value().job->operation ==
               status.value().job->operation);
    MIRA_CHECK(!host.service->context_supplier()(memory_request(host.spec(input.value())),
                                                 memory_context(host.spec(input.value()))));
    return 0;
}

int settlement_drains_the_fixed_event_snapshot() {
    MemoryAgentConfig config;
    config.max_events = 1;
    InteractionMemoryFixture host({}, config);
    const auto input = host.coordinator->submit_input(host.input("multi-page"));
    MIRA_CHECK(input && input.value().task_id);
    const auto task = *input.value().task_id;
    MIRA_CHECK(host.coordinator->register_sink(task, std::make_shared<m28::RecordingSink>()));
    MIRA_CHECK(host.finish(task));
    const auto binding = host.binding(input.value());
    MIRA_CHECK(host.storage.fact(binding, "volume", "30"));
    MIRA_CHECK(host.storage.fact(binding, "brightness", "70"));
    MIRA_CHECK(host.storage.fact(binding, "contrast", "mid"));
    MIRA_CHECK(host.coordinator->record_settlement("multi-page", TaskState::Completed));
    const auto result = host.finish(task);
    MIRA_CHECK(result && !result.value().more_pending);
    MIRA_CHECK(result.value().deterministic_record_only);
    MIRA_CHECK(result.value().consolidation.count_of(CandidateDisposition::Applied) == 3);
    MemoryQuery query;
    query.scopes = binding.scopes;
    MIRA_CHECK(host.storage.memory->query(query).value().records.size() == 3);
    return 0;
}

int settlement_continues_after_the_page_cap() {
    MemoryAgentConfig config;
    config.max_events = 1;
    config.durable_record_pages = true;
    InteractionMemoryFixture host({}, config);
    const auto input = host.coordinator->submit_input(host.input("bounded-record"));
    MIRA_CHECK(input && input.value().task_id);
    const auto task = *input.value().task_id;
    const auto binding = host.binding(input.value());
    const auto context = memory_context(binding.work);
    MIRA_CHECK(host.coordinator->register_sink(task, std::make_shared<m28::RecordingSink>()));
    MIRA_CHECK(host.finish(task));
    const auto unsettled = host.coordinator->continue_settled_memory(host.principal, context);
    MIRA_CHECK(!unsettled && unsettled.error().code == ErrorCode::InvalidState);
    for (std::size_t i = 0; i < kMaxRecordPagesPerJob + 2; ++i)
        MIRA_CHECK(host.storage.fact(binding, "fact-" + std::to_string(i), "observed"));
    MIRA_CHECK(host.coordinator->record_settlement("bounded-record", TaskState::Completed));
    const auto first = host.finish(task);
    MIRA_CHECK(first && first.value().more_pending &&
               first.value().record_pages.size() == kMaxRecordPagesPerJob);
    MIRA_CHECK(host.storage.fact(binding, "late", "outside the settled snapshot"));

    auto foreign = host.principal;
    foreign.user_id = UserId::generate();
    const auto unauthorized = host.coordinator->continue_settled_memory(foreign, context);
    MIRA_CHECK(!unauthorized && unauthorized.error().code == ErrorCode::PermissionDenied);
    auto revoked = host.principal;
    revoked.grants.clear();
    const auto denied = host.coordinator->continue_settled_memory(revoked, context);
    MIRA_CHECK(!denied && denied.error().code == ErrorCode::PermissionDenied);
    auto stale = context;
    ++stale.task_epoch;
    const auto stale_epoch = host.coordinator->continue_settled_memory(host.principal, stale);
    MIRA_CHECK(!stale_epoch && stale_epoch.error().code == ErrorCode::PermissionDenied);
    auto expired = context;
    expired.deadline = std::chrono::steady_clock::now() - 1ms;
    const auto timed_out = host.coordinator->continue_settled_memory(host.principal, expired);
    MIRA_CHECK(!timed_out && timed_out.error().code == ErrorCode::DeadlineExceeded);

    MIRA_CHECK(host.service->reap());
    const auto second = host.coordinator->continue_settled_memory(host.principal, context);
    MIRA_CHECK(second && second.value().operation != first.value().operation);
    const auto result = host.finish(task);
    MIRA_CHECK(result && !result.value().more_pending &&
               result.value().consolidation.count_of(CandidateDisposition::Applied) == 2 &&
               !result.value().record_pages.empty() &&
               result.value().record_pages.front().after == first.value().through_event_sequence);
    const auto replay = host.coordinator->continue_settled_memory(host.principal, context);
    MIRA_CHECK(replay && replay.value().operation == second.value().operation);
    MemoryQuery query;
    query.scopes = binding.scopes;
    for (std::size_t i = 0; i < kMaxRecordPagesPerJob + 2; ++i) {
        query.claim_key = "fact-" + std::to_string(i);
        const auto recorded = host.storage.memory->query(query);
        MIRA_CHECK(recorded && recorded.value().records.size() == 1 &&
                   recorded.value().records.front().version == 1);
    }
    query.claim_key = "late";
    MIRA_CHECK(host.storage.memory->query(query).value().records.empty());
    MIRA_CHECK(host.service->erase_scope(binding.scopes.front()));
    const auto erased = host.coordinator->continue_settled_memory(host.principal, context);
    MIRA_CHECK(!erased && erased.error().code == ErrorCode::InvalidState);
    return 0;
}

int settlement_retries_the_unfinished_page() {
    MemoryAgentConfig config;
    config.max_events = 1;
    config.durable_record_pages = true;
    std::promise<void> entered, release;
    auto active = entered.get_future();
    auto proceed = release.get_future();
    auto cancelled = std::make_shared<std::atomic<bool>>(false);
    int second_attempts = 0;
    InteractionMemoryFixture host(
        [&](const MemoryAgentInput &input,
            const OperationContext &) -> Result<MemoryAgentProposal> {
            if (input.mode != MemoryAgentMode::Record || input.events.empty() ||
                input.events.front().payload.data.find("\"second\"") == std::string::npos)
                return MemoryAgentProposal{};
            ++second_attempts;
            Error failure;
            failure.code = ErrorCode::Unavailable;
            if (second_attempts == 1)
                return failure;
            if (second_attempts == 2) {
                entered.set_value();
                if (proceed.wait_for(3s) != std::future_status::ready)
                    return failure;
            }
            return MemoryAgentProposal{};
        },
        config);
    const auto input = host.coordinator->submit_input(host.input("failed-record"));
    MIRA_CHECK(input && input.value().task_id);
    const auto task = *input.value().task_id;
    const auto binding = host.binding(input.value());
    MIRA_CHECK(host.coordinator->register_sink(task, std::make_shared<m28::RecordingSink>()));
    MIRA_CHECK(host.finish(task));
    MIRA_CHECK(host.storage.fact(binding, "first", "a"));
    MIRA_CHECK(host.storage.fact(binding, "second", "b"));
    MIRA_CHECK(host.coordinator->record_settlement("failed-record", TaskState::Completed));
    const auto failed = host.finish(task);
    MIRA_CHECK(!failed && failed.error().code == ErrorCode::Unavailable);
    auto context = memory_context(binding.work);
    context.cancellation_requested = [cancelled] { return cancelled->load(); };
    const auto running = host.coordinator->continue_settled_memory(host.principal, context);
    MIRA_CHECK(running && active.wait_for(3s) == std::future_status::ready);
    const auto duplicate = host.coordinator->continue_settled_memory(host.principal, context);
    cancelled->store(true);
    release.set_value();
    MIRA_CHECK(duplicate && duplicate.value().operation == running.value().operation);
    const auto stopped = host.finish(task);
    MIRA_CHECK(!stopped && stopped.error().code == ErrorCode::Cancelled);
    MemoryQuery query;
    query.scopes = binding.scopes;
    const auto partial = host.storage.memory->query(query);
    MIRA_CHECK(partial && partial.value().records.size() == 1 &&
               partial.value().records.front().statement == "first=a");

    const auto resumed =
        host.coordinator->continue_settled_memory(host.principal, memory_context(binding.work));
    MIRA_CHECK(resumed && resumed.value().operation != running.value().operation);
    const auto result = host.finish(task);
    MIRA_CHECK(result && !result.value().more_pending &&
               result.value().consolidation.count_of(CandidateDisposition::Applied) == 1);
    MIRA_CHECK(host.storage.memory->query(query).value().records.size() == 2);
    return 0;
}

int durable_settlement_restores_record_without_reviving_the_task() {
    MemoryAgentFixture storage;
    MemoryAgentConfig config;
    config.artifacts = std::make_shared<FileArtifactStore>(storage.root / "interaction");
    config.durable_record_pages = true;
    config.max_events = 1;
    MiraRuntime original_runtime{RuntimeConfig{2, 16, 64}};
    MiraRuntime reopened_runtime{RuntimeConfig{2, 16, 64}};
    MiraRuntime replay_runtime{RuntimeConfig{2, 16, 64}};
    MiraRuntime erased_runtime{RuntimeConfig{2, 16, 64}};
    std::promise<void> entered, release;
    auto active = entered.get_future();
    auto proceed = release.get_future();
    std::atomic<bool> hold_first_recall{true};
    std::promise<void> resumed_extraction, release_extraction;
    auto extracting = resumed_extraction.get_future();
    auto continue_extraction = release_extraction.get_future();
    std::atomic<bool> hold_first_record{true};
    std::shared_ptr<MemoryAgentService> service;
    std::unique_ptr<InteractionCoordinator> coordinator;
    const auto start = [&](MiraRuntime &runtime, MemoryAgentProcessor processor) {
        if (!runtime.initialize())
            return false;
        service =
            std::make_shared<MemoryAgentService>(storage.executor, storage.memory, storage.events,
                                                 storage.runtime, std::move(processor), config);
        coordinator = std::make_unique<InteractionCoordinator>(CoordinatorConfig{}, runtime,
                                                               storage.executor);
        coordinator->set_event_store(storage.events, storage.runtime);
        coordinator->set_recovery_stores(config.artifacts,
                                         std::make_shared<MemoryCheckpointStore>());
        coordinator->set_environment_provider([]() -> Result<std::shared_ptr<IEnvironment>> {
            return std::shared_ptr<IEnvironment>{std::make_shared<test::FakeEnvironment>()};
        });
        return coordinator->set_memory_service(service) && coordinator->initialize();
    };
    const auto reopen = [&](MiraRuntime &runtime, MemoryAgentProcessor processor = {}) {
        if (!coordinator->close() || !service->close() || !storage.memory->close())
            return false;
        storage.events = std::make_shared<FileEventStore>(storage.root / "events");
        SqliteMemoryStoreOptions options;
        options.path = storage.root / "memory.db";
        auto opened = SqliteMemoryStore::open(storage.executor, options);
        if (!opened)
            return false;
        storage.memory = std::shared_ptr<SqliteMemoryStore>{std::move(opened).value()};
        storage.runtime = RuntimeId::generate();
        config.artifacts = std::make_shared<FileArtifactStore>(storage.root / "interaction");
        return start(runtime, std::move(processor));
    };
    MIRA_CHECK(start(
        original_runtime,
        [&](const MemoryAgentInput &input,
            const OperationContext &) -> Result<MemoryAgentProposal> {
            if (input.mode == MemoryAgentMode::Recall && hold_first_recall.exchange(false)) {
                entered.set_value();
                if (proceed.wait_for(5s) != std::future_status::ready)
                    return interaction_error(ErrorCode::DeadlineExceeded,
                                             InteractionDomainCode::Unknown,
                                             "test recall did not finish");
            }
            if (input.mode == MemoryAgentMode::Record && !input.events.empty() &&
                input.events.front().payload.data.find("\"screen-b\"") != std::string::npos)
                return interaction_error(ErrorCode::Unavailable, InteractionDomainCode::Unknown,
                                         "test second fact awaits extraction");
            return MemoryAgentProposal{};
        }));
    const auto principal = m28::make_principal();
    InputEnvelope input;
    input.input_id = "durably-settled-record";
    input.content = "observe volume";
    input.principal = principal;
    input.requested_intent = RouteIntent::NewTask;
    const auto routed = coordinator->submit_input(input);
    MIRA_CHECK(routed && routed.value().task_id && routed.value().session_id);
    const auto task = *routed.value().task_id;
    const auto session = *routed.value().session_id;
    const auto original = original_runtime.task_snapshot(task);
    MIRA_CHECK(original);
    MemoryWorkBinding binding;
    binding.principal = principal;
    binding.work.task_id = task;
    binding.work.session_id = session;
    binding.work.task_epoch = original.value().epoch;
    binding.scopes = {memory_session_scope(principal, session)};
    const auto operation = [&] { return memory_context(binding.work); };
    MIRA_CHECK(coordinator->register_sink(task, std::make_shared<m28::RecordingSink>()));
    MIRA_CHECK(active.wait_for(3s) == std::future_status::ready);
    MIRA_CHECK(storage.fact(binding, "volume", "30"));
    for (std::size_t i = 0; i < kMaxRecordPagesPerJob; ++i)
        MIRA_CHECK(storage.fact(binding, "fact-" + std::to_string(i), "captured"));
    const auto completion =
        original_runtime.complete_task(task, {TaskState::Completed, std::nullopt});
    MIRA_CHECK(completion && completion.value().outcome(3s) &&
               original_runtime.task_snapshot(task).value().state == TaskState::Completed);
    const auto settled = coordinator->record_settlement(input.input_id, TaskState::Completed);
    const auto status = coordinator->memory_status(principal, task);
    release.set_value();
    MIRA_CHECK(settled && settled.value().stage == InputStage::TaskSettled);
    MIRA_CHECK(status && status.value().terminal && status.value().error && !status.value().job &&
               status.value().error->code == ErrorCode::ResourceExhausted);
    const auto ledger = coordinator->input_record(input.input_id);
    MIRA_CHECK(ledger && ledger.value().settled_memory);
    const auto through = ledger.value().settled_memory->through;
    const auto checkpoints = storage.events->read({record_receipt_partition(binding), {}, 1});
    MIRA_CHECK(checkpoints && checkpoints.value().events.empty());
    MIRA_CHECK(storage.fact(binding, "late", "outside the settlement"));

    auto unresolved = input;
    unresolved.input_id = "unacknowledged-record";
    const auto pending = coordinator->submit_input(unresolved);
    MIRA_CHECK(pending && pending.value().task_id && pending.value().session_id);
    auto pending_context = make_control_context();
    pending_context.task = *pending.value().task_id;
    pending_context.session = *pending.value().session_id;
    pending_context.task_epoch = original_runtime.task_snapshot(pending_context.task).value().epoch;
    const auto completed_pending =
        original_runtime.complete_task(pending_context.task, {TaskState::Completed, std::nullopt});
    MIRA_CHECK(completed_pending && completed_pending.value().outcome(3s));
    MIRA_CHECK(coordinator->record_settlement(unresolved.input_id, TaskState::Completed));
    const auto unresolved_ledger = coordinator->input_record(unresolved.input_id);
    MIRA_CHECK(unresolved_ledger && !unresolved_ledger.value().settled_memory);

    auto partial_input = input;
    partial_input.input_id = "partially-recorded-settlement";
    const auto partial_route = coordinator->submit_input(partial_input);
    MIRA_CHECK(partial_route && partial_route.value().task_id && partial_route.value().session_id);
    const auto partial_task = *partial_route.value().task_id;
    const auto partial_session = *partial_route.value().session_id;
    MemoryWorkBinding partial_binding;
    partial_binding.principal = principal;
    partial_binding.work.task_id = partial_task;
    partial_binding.work.session_id = partial_session;
    partial_binding.work.task_epoch = original_runtime.task_snapshot(partial_task).value().epoch;
    partial_binding.scopes = {memory_session_scope(principal, partial_session)};
    MIRA_CHECK(coordinator->register_sink(partial_task, std::make_shared<m28::RecordingSink>()));
    const auto partial_recall = coordinator->memory_status(principal, partial_task);
    MIRA_CHECK(partial_recall && partial_recall.value().job &&
               partial_recall.value().job->result.get());
    MIRA_CHECK(storage.fact(partial_binding, "screen-a", "light"));
    MIRA_CHECK(storage.fact(partial_binding, "screen-b", "wide"));
    const auto completed_partial =
        original_runtime.complete_task(partial_task, {TaskState::Completed, std::nullopt});
    MIRA_CHECK(completed_partial && completed_partial.value().outcome(3s));
    MIRA_CHECK(coordinator->record_settlement(partial_input.input_id, TaskState::Completed));
    const auto partial_status = coordinator->memory_status(principal, partial_task);
    MIRA_CHECK(partial_status && partial_status.value().terminal &&
               (partial_status.value().job || partial_status.value().error));
    const auto partial_result = partial_status.value().job
                                    ? partial_status.value().job->result.get()
                                    : Result<MemoryAgentResult>{*partial_status.value().error};
    MIRA_CHECK(!partial_result && partial_result.error().code == ErrorCode::Unavailable);
    const auto partial_ledger = coordinator->input_record(partial_input.input_id);
    MIRA_CHECK(partial_ledger && partial_ledger.value().settled_memory);

    config.max_works = 1;
    MIRA_CHECK(reopen(reopened_runtime,
                      [&](const MemoryAgentInput &extraction,
                          const OperationContext &) -> Result<MemoryAgentProposal> {
                          if (extraction.mode == MemoryAgentMode::Record &&
                              hold_first_record.exchange(false)) {
                              resumed_extraction.set_value();
                              if (continue_extraction.wait_for(5s) != std::future_status::ready)
                                  return interaction_error(ErrorCode::DeadlineExceeded,
                                                           InteractionDomainCode::Unknown,
                                                           "test extraction did not finish");
                          }
                          return MemoryAgentProposal{};
                      }));
    pending_context.deadline = std::chrono::steady_clock::now() + 5s;
    const auto unresolved_record = coordinator->continue_settled_memory(principal, pending_context);
    MIRA_CHECK(!unresolved_record && unresolved_record.error().code == ErrorCode::PermissionDenied);
    auto other = principal;
    other.user_id = UserId::generate();
    auto no_grant = principal;
    no_grant.grants.clear();
    auto newer_identity = principal;
    ++newer_identity.identity_version;
    for (const auto &unauthorized : {other, no_grant, newer_identity}) {
        const auto denied = coordinator->continue_settled_memory(unauthorized, operation());
        MIRA_CHECK(!denied && denied.error().code == ErrorCode::PermissionDenied);
    }
    auto control = make_control_context();
    control.deadline = std::chrono::steady_clock::now() + 5s;
    for (const auto &foreign : {other, newer_identity}) {
        const auto hidden = coordinator->pending_settled_memory(foreign, 0, 2, control);
        MIRA_CHECK(hidden && hidden.value().entries.empty() && hidden.value().next_sequence == 0 &&
                   !hidden.value().has_more);
    }
    const auto unauthorized = coordinator->pending_settled_memory(no_grant, 0, 2, control);
    MIRA_CHECK(!unauthorized && unauthorized.error().code == ErrorCode::PermissionDenied);
    auto stopped = control;
    stopped.cancellation_requested = [] { return true; };
    const auto cancelled = coordinator->pending_settled_memory(principal, 0, 2, stopped);
    MIRA_CHECK(!cancelled && cancelled.error().code == ErrorCode::Cancelled);
    stopped.cancellation_requested = {};
    stopped.deadline = std::chrono::steady_clock::now() - 1ms;
    const auto expired = coordinator->pending_settled_memory(principal, 0, 2, stopped);
    MIRA_CHECK(!expired && expired.error().code == ErrorCode::DeadlineExceeded);
    const auto first_page = coordinator->pending_settled_memory(principal, 0, 1, control);
    MIRA_CHECK(first_page && first_page.value().entries.size() == 1 &&
               first_page.value().has_more &&
               first_page.value().next_sequence == ledger.value().updated_sequence);
    const auto &discovered = first_page.value().entries.front();
    MIRA_CHECK(discovered.task == task && discovered.session == session &&
               discovered.task_epoch == binding.work.task_epoch &&
               discovered.settlement_through == through && discovered.committed_through &&
               discovered.committed_through.value() == 0);
    const auto second_page = coordinator->pending_settled_memory(
        principal, first_page.value().next_sequence, 1, control);
    MIRA_CHECK(second_page && !second_page.value().has_more &&
               second_page.value().next_sequence == partial_ledger.value().updated_sequence &&
               second_page.value().entries.size() == 1);
    const auto &discovered_partial = second_page.value().entries.front();
    MIRA_CHECK(discovered_partial.task == partial_task && discovered_partial.committed_through &&
               discovered_partial.committed_through.value() > 0 &&
               discovered_partial.committed_through.value() <
                   discovered_partial.settlement_through);
    MIRA_CHECK(
        !coordinator->memory_status(principal, task) &&
        storage.events->read({record_receipt_partition(binding), {}, 1}).value().events.empty());

    const AppendRequest corrupt{EventId::generate(),
                                storage.runtime,
                                record_receipt_partition(partial_binding),
                                {},
                                {"mira.memory-agent.record-page.v1", "{}", EventClass::Critical}};
    MIRA_CHECK(storage.events->append(corrupt));
    const auto with_error = coordinator->pending_settled_memory(principal, 0, 2, control);
    MIRA_CHECK(with_error && with_error.value().entries.size() == 2 &&
               with_error.value().entries.front().committed_through &&
               !with_error.value().entries.back().committed_through &&
               with_error.value().entries.back().committed_through.error().code ==
                   ErrorCode::DataLoss);
    auto stale = operation();
    ++stale.task_epoch;
    const auto old_epoch = coordinator->continue_settled_memory(principal, stale);
    MIRA_CHECK(!old_epoch && old_epoch.error().code == ErrorCode::PermissionDenied);
    auto other_session = operation();
    other_session.session = SessionId::generate();
    const auto wrong_session = coordinator->continue_settled_memory(principal, other_session);
    MIRA_CHECK(!wrong_session && wrong_session.error().code == ErrorCode::PermissionDenied);
    auto recovery = std::make_unique<SettledMemoryRecovery>(*coordinator, principal, 1);
    const auto advance = [&](const PrincipalContext &caller, const OperationContext &context) {
        return storage.executor.submit_auto([&] { return recovery->advance(caller, context); })
            .get();
    };
    std::atomic<bool> stop_scan{false};
    auto admission = control;
    admission.cancellation_requested = [&] { return stop_scan.load(); };
    const auto admitted = advance(principal, admission);
    MIRA_CHECK(admitted && !admitted.value().scan_error && admitted.value().in_flight == 1 &&
               admitted.value().submissions.size() == 1 &&
               admitted.value().submissions.front().task == discovered.task &&
               !reopened_runtime.task_snapshot(task));
    MIRA_CHECK(extracting.wait_for(3s) == std::future_status::ready);
    stop_scan.store(true);
    const auto stopped_advance = advance(principal, admission);
    MIRA_CHECK(!stopped_advance && stopped_advance.error().code == ErrorCode::Cancelled);
    const auto busy_advance = advance(principal, control);
    MIRA_CHECK(busy_advance && busy_advance.value().in_flight == 1 &&
               busy_advance.value().submissions.empty() && busy_advance.value().outcomes.empty());
    const auto during = coordinator->pending_settled_memory(principal, 0, 1, control);
    release_extraction.set_value();
    MIRA_CHECK(during && during.value().entries.empty() && during.value().has_more &&
               during.value().next_sequence == first_page.value().next_sequence);
    const auto &resumed = admitted.value().submissions.front().job;
    const auto &recorded = resumed.result.get();
    MIRA_CHECK(recorded && recorded.value().more_pending &&
               recorded.value().through_event_sequence < through);
    const auto revoked_advance = advance(no_grant, control);
    MIRA_CHECK(!revoked_advance && revoked_advance.error().code == ErrorCode::PermissionDenied);
    const auto harvested = advance(principal, control);
    MIRA_CHECK(harvested && !harvested.value().scan_error && harvested.value().in_flight == 0 &&
               harvested.value().submissions.empty() && harvested.value().outcomes.size() == 2);
    const auto &summaries = harvested.value().outcomes;
    MIRA_CHECK(summaries.front().task == task && summaries.front().operation == resumed.operation &&
               summaries.front().through == recorded.value().through_event_sequence &&
               summaries.front().more_pending && !summaries.front().error);
    MIRA_CHECK(summaries.back().task == partial_task && summaries.back().operation.is_nil() &&
               summaries.back().error && summaries.back().error->code == ErrorCode::DataLoss);
    MIRA_CHECK(!coordinator->memory_status(principal, task));

    const auto continued = advance(principal, control);
    MIRA_CHECK(continued && !continued.value().scan_error && continued.value().in_flight == 1 &&
               continued.value().submissions.size() == 1 &&
               continued.value().submissions.front().task == task);
    const auto &finished = continued.value().submissions.front().job.result.get();
    MIRA_CHECK(finished && !finished.value().more_pending &&
               finished.value().through_event_sequence == through &&
               finished.value().consolidation.count_of(CandidateDisposition::Applied) +
                       recorded.value().consolidation.count_of(CandidateDisposition::Applied) ==
                   kMaxRecordPagesPerJob + 1);
    const auto completed_advance = advance(principal, control);
    MIRA_CHECK(completed_advance && completed_advance.value().outcomes.size() == 2 &&
               completed_advance.value().outcomes.front().through == through &&
               !completed_advance.value().outcomes.front().more_pending &&
               completed_advance.value().in_flight == 0);
    MIRA_CHECK(!coordinator->memory_status(principal, task));
    recovery.reset();
    MemoryAgentRequest recall;
    recall.task = task;
    const auto inactive = service->submit(recall, operation());
    MIRA_CHECK(!inactive && inactive.error().code == ErrorCode::InvalidState);
    const auto complete_page = coordinator->pending_settled_memory(principal, 0, 1, control);
    MIRA_CHECK(complete_page && complete_page.value().entries.empty() &&
               complete_page.value().has_more &&
               complete_page.value().next_sequence == first_page.value().next_sequence);

    const auto blocked =
        coordinator->continue_settled_memory(principal, memory_context(partial_binding.work));
    MIRA_CHECK(blocked);
    const auto &blocked_result = blocked.value().result.get();
    MIRA_CHECK(!blocked_result && blocked_result.error().code == ErrorCode::DataLoss);
    MIRA_CHECK(service->erase_scope(partial_binding.scopes.front()));

    MIRA_CHECK(reopen(
        replay_runtime,
        [](const MemoryAgentInput &, const OperationContext &) -> Result<MemoryAgentProposal> {
            return interaction_error(ErrorCode::Internal, InteractionDomainCode::Unknown,
                                     "test replay ran extraction after settlement");
        }));
    const auto replay = coordinator->continue_settled_memory(principal, operation());
    MIRA_CHECK(replay);
    const auto &complete = replay.value().result.get();
    MIRA_CHECK(complete && !complete.value().more_pending &&
               complete.value().through_event_sequence == through &&
               complete.value().consolidation.candidates_examined == 0);
    MemoryQuery query;
    query.scopes = binding.scopes;
    query.claim_key = "volume";
    const auto saved = storage.memory->query(query);
    MIRA_CHECK(saved && saved.value().records.size() == 1 &&
               saved.value().records.front().statement == "volume=30" &&
               saved.value().records.front().version == 1);
    query.claim_key = "late";
    MIRA_CHECK(storage.memory->query(query).value().records.empty());
    MIRA_CHECK(service->erase_scope(binding.scopes.front()));
    MIRA_CHECK(reopen(erased_runtime));
    const auto erased = coordinator->continue_settled_memory(principal, operation());
    MIRA_CHECK(!erased && erased.error().code == ErrorCode::PermissionDenied);
    control.deadline = std::chrono::steady_clock::now() + 5s;
    const auto erased_page = coordinator->pending_settled_memory(principal, 0, 2, control);
    MIRA_CHECK(erased_page && erased_page.value().entries.empty() &&
               !erased_page.value().has_more &&
               erased_page.value().next_sequence == second_page.value().next_sequence);
    MIRA_CHECK(coordinator->close() && service->close());
    return 0;
}

int ordinary_conversation_settlement_records_an_episode() {
    MemoryAgentConfig config;
    config.durable_record_pages = true;
    InteractionMemoryFixture host({}, config);
    const auto input = host.coordinator->submit_input(host.input("conversation", "What is 6 x 7?"));
    MIRA_CHECK(input && input.value().task_id && input.value().session_id);
    const auto binding = host.binding(input.value());
    const auto task = binding.work.task_id;
    ConversationFixture conversation;
    conversation.spec_ = binding.work;
    conversation.spec_.profile_id = conversation.profile_->id;
    conversation.use_provider({text_response("The result is 42.")});
    auto loop = conversation.make_loop(ConversationLoopConfig{}, false);
    loop.set_event_store(host.storage.events, host.storage.runtime, binding.work.session_id);
    MIRA_CHECK(
        host.coordinator->register_sink(task, std::make_shared<ConversationLoopInputSink>(loop)));
    MIRA_CHECK(host.finish(task));
    const auto answered = loop.run(conversation.spec_, conversation_context());
    MIRA_CHECK(answered && answered.value().outcome == ConversationOutcome::Answered);
    MIRA_CHECK(host.coordinator->record_answer("conversation", "Answered"));
    MIRA_CHECK(host.storage.fact(binding, "volume", "30"));
    MIRA_CHECK(host.coordinator->record_settlement("conversation", TaskState::Completed));
    const auto result = host.finish(task);
    MIRA_CHECK(result && result.value().consolidation.entries.size() == 2 &&
               result.value().consolidation.count_of(CandidateDisposition::Applied) == 2);
    MIRA_CHECK(result.value().consolidation.entries.front().kind == MemoryKind::Episode &&
               result.value().consolidation.entries.back().kind == MemoryKind::EnvironmentFact);

    EventSliceQuery query;
    query.session_id = binding.work.session_id;
    query.task_id = task;
    query.event_type = "ConversationSettled";
    const auto evidence = host.storage.events->read_slice(query);
    MIRA_CHECK(evidence && evidence.value().events.size() == 1);
    const auto &event = evidence.value().events.front();
    MemoryQuery episodes;
    episodes.scopes = binding.scopes;
    episodes.kinds = std::vector{MemoryKind::Episode};
    const auto saved = host.storage.memory->query(episodes);
    MIRA_CHECK(saved && saved.value().records.size() == 1);
    const auto &record = saved.value().records.front();
    MIRA_CHECK(record.statement ==
                   "episode " + event.event_id.to_string() + "=conversation answered" &&
               record.provenance == std::vector{event.event_id} &&
               record.verification == MemoryVerification::Observed &&
               record.recorded_at == event.timestamp.wall);

    const auto receipts = host.storage.events->read({record_receipt_partition(binding), {}, 2});
    MIRA_CHECK(receipts && !receipts.value().has_more && receipts.value().events.size() == 2);
    MIRA_CHECK(receipts.value().events.front().payload.type ==
               "mira.memory-agent.record-snapshot.v1");
    MIRA_CHECK(receipts.value().events.back().payload.type == "mira.memory-agent.record-page.v1");
    const auto payload = parse_json(receipts.value().events.back().payload.data);
    MIRA_CHECK(payload);
    const auto *by_kind = payload.value().find("by_kind");
    MIRA_CHECK(by_kind && by_kind->find("episode") && by_kind->find("environment-fact"));
    for (const auto *kind : {"episode", "environment-fact"}) {
        const auto *counts = by_kind->find(kind);
        const auto *applied = counts->find("applied");
        const auto *rejected = counts->find("rejected");
        MIRA_CHECK(applied && applied->as_integer() == 1 && rejected &&
                   rejected->as_integer() == 0);
    }
    return 0;
}

int record_isolates_bad_citations_across_durable_pages() {
    MemoryAgentFixture fixture;
    const auto binding = fixture.binding();
    MIRA_CHECK(fixture.fact(binding, "first", "a"));
    MIRA_CHECK(fixture.fact(binding, "second", "b"));
    MemoryAgentConfig config;
    config.max_events = 1;
    config.durable_record_pages = true;
    fixture.start(
        [](const MemoryAgentInput &input, const OperationContext &) -> Result<MemoryAgentProposal> {
            MemoryAgentProposal proposal;
            if (input.events.empty())
                return proposal;
            proposal.memories = {{MemoryKind::Preference, {"invented-source=private-text", {1}}},
                                 {MemoryKind::Preference, {"tone=brief", {0}}}};
            return proposal;
        },
        config);
    MemoryAgentRequest request;
    request.task = binding.work.task_id;
    request.mode = MemoryAgentMode::Record;
    request.write_scope = binding.scopes.front();
    request.record_page_limit = 2;
    const auto context = memory_context(binding.work);
    MIRA_CHECK(fixture.service->bind(binding));
    const auto submitted = fixture.service->submit(request, context);
    MIRA_CHECK(submitted);
    const auto report = submitted.value().result.get();
    MIRA_CHECK(report && report.value().through_event_sequence == 2 &&
               report.value().rejected_record_rows == 2 && report.value().record_pages.size() == 2);
    MIRA_CHECK(report.value().consolidation.count_of(CandidateDisposition::Applied) == 4);
    for (std::size_t i = 0; i < report.value().record_pages.size(); ++i) {
        const auto &page = report.value().record_pages[i];
        MIRA_CHECK(page.after == i && page.through == i + 1 && page.rejected.size() == 1 &&
                   page.rejected.front().row == 0 &&
                   page.rejected.front().reason == MemoryAgentRecordRejectReason::InvalidCitation);
    }
    const auto tools = fixture.service->tools();
    const auto result_tool = std::ranges::find_if(
        tools, [](const auto &tool) { return tool.spec.wire_name == "memory_result"; });
    MIRA_CHECK(result_tool != tools.end());
    const auto status = result_tool->handler(
        JsonValue::Object{{"operation", submitted.value().operation.to_string()}}, context);
    MIRA_CHECK(status && status.value().find("rejected_model_rows") &&
               status.value().find("rejected_model_rows")->as_integer() == 2);
    const auto *counts = status.value().find("recording_counts");
    MIRA_CHECK(counts && counts->find("applied") && counts->find("applied")->as_integer() == 4 &&
               counts->find("rejected") && counts->find("rejected")->as_integer() == 2);
    const auto status_text = to_json_string(status.value());
    MIRA_CHECK(status_text.find("invalid-citation") != std::string::npos &&
               status_text.find("private-text") == std::string::npos);

    MemoryQuery query;
    query.scopes = binding.scopes;
    const auto stored = fixture.memory->query(query);
    MIRA_CHECK(stored && stored.value().records.size() == 3 &&
               std::ranges::none_of(stored.value().records, [](const auto &record) {
                   return record.statement.find("private-text") != std::string::npos;
               }));
    EventSliceQuery page_receipts;
    page_receipts.session_id = record_receipt_partition(binding);
    page_receipts.event_type = "mira.memory-agent.record-page.v1";
    const auto receipts = fixture.events->read_slice(page_receipts);
    MIRA_CHECK(receipts && receipts.value().events.size() == 2);
    for (const auto &event : receipts.value().events) {
        const auto payload = parse_json(event.payload.data);
        MIRA_CHECK(payload && payload.value().find("rejected_model_rows") &&
                   payload.value().find("rejected_model_rows")->as_integer() == 1);
        MIRA_CHECK(event.payload.data.find("private-text") == std::string::npos);
    }
    MIRA_CHECK(fixture.service->close());
    fixture.service.reset();
    fixture.events = std::make_shared<FileEventStore>(fixture.root / "events");
    fixture.start({}, config);
    MIRA_CHECK(fixture.service->bind(binding));
    const auto replay = fixture.service->submit(request, memory_context(binding.work));
    MIRA_CHECK(replay);
    const auto resumed = replay.value().result.get();
    MIRA_CHECK(resumed && resumed.value().through_event_sequence >= 2 &&
               resumed.value().consolidation.entries.empty());
    return 0;
}

int record_page_cap_and_failed_page_resume() {
    MemoryAgentFixture fixture;
    const auto binding = fixture.binding();
    MIRA_CHECK(fixture.fact(binding, "first", "a"));
    MIRA_CHECK(fixture.fact(binding, "second", "b"));
    MIRA_CHECK(fixture.fact(binding, "third", "c"));
    MIRA_CHECK(fixture.fact(binding, "fourth", "d"));
    bool append_late = true;
    bool fail_fourth = true;
    MemoryAgentConfig config;
    config.max_events = 1;
    fixture.start(
        [&](const MemoryAgentInput &input,
            const OperationContext &) -> Result<MemoryAgentProposal> {
            if (append_late) {
                append_late = false;
                if (!fixture.fact(binding, "late", "e"))
                    return Error{};
            }
            if (fail_fourth && !input.events.empty() &&
                input.events.front().payload.data.find("\"fourth\"") != std::string::npos) {
                fail_fourth = false;
                Error failed;
                failed.code = ErrorCode::Unavailable;
                return failed;
            }
            return MemoryAgentProposal{};
        },
        config);
    MIRA_CHECK(fixture.service->bind(binding));
    MIRA_CHECK(fixture.service->retire(binding.work.task_id));
    MemoryAgentRequest request;
    request.task = binding.work.task_id;
    request.mode = MemoryAgentMode::Record;
    request.write_scope = binding.scopes.front();
    request.record_page_limit = 2;
    const auto read_fact = [&](const std::string &key) {
        MemoryQuery query;
        query.scopes = binding.scopes;
        query.claim_key = key;
        return fixture.memory->query(query);
    };
    const auto process = [&]() -> Result<MemoryAgentResult> {
        auto submitted = fixture.service->submit(request, memory_context(binding.work));
        if (!submitted)
            return submitted.error();
        return submitted.value().result.get();
    };

    const auto first = process();
    MIRA_CHECK(first && first.value().more_pending && first.value().through_event_sequence == 2);
    MIRA_CHECK(first.value().consolidation.count_of(CandidateDisposition::Applied) == 2);
    const auto partial = process();
    MIRA_CHECK(!partial && partial.error().code == ErrorCode::Unavailable);
    MIRA_CHECK(read_fact("third").value().records.size() == 1);
    MIRA_CHECK(read_fact("fourth").value().records.empty());
    const auto resumed = process();
    MIRA_CHECK(resumed && !resumed.value().more_pending &&
               resumed.value().through_event_sequence > first.value().through_event_sequence);
    MIRA_CHECK(resumed.value().consolidation.count_of(CandidateDisposition::Applied) == 1);
    MIRA_CHECK(read_fact("fourth").value().records.size() == 1);
    MIRA_CHECK(read_fact("late").value().records.empty());
    const auto later = process();
    MIRA_CHECK(later && !later.value().more_pending);
    MIRA_CHECK(later.value().consolidation.count_of(CandidateDisposition::Applied) == 1);
    MIRA_CHECK(read_fact("late").value().records.size() == 1);
    request.record_page_limit = kMaxRecordPagesPerJob + 1;
    const auto invalid = process();
    MIRA_CHECK(!invalid && invalid.error().code == ErrorCode::InvalidArgument);
    return 0;
}

bool reopen_record_storage(MemoryAgentFixture &fixture) {
    if (!fixture.service->close())
        return false;
    fixture.service.reset();
    if (!fixture.memory->close())
        return false;
    fixture.events = std::make_shared<FileEventStore>(fixture.root / "events");
    SqliteMemoryStoreOptions options;
    options.path = fixture.root / "memory.db";
    auto reopened = SqliteMemoryStore::open(fixture.executor, options);
    if (!reopened)
        return false;
    fixture.memory = std::shared_ptr<SqliteMemoryStore>{std::move(reopened).value()};
    fixture.runtime = RuntimeId::generate();
    return true;
}

int durable_record_restores_the_snapshot_before_any_committed_page() {
    MemoryAgentFixture fixture;
    const auto binding = fixture.binding();
    MIRA_CHECK(fixture.fact(binding, "original", "a"));
    MemoryAgentConfig config;
    config.durable_record_pages = true;
    fixture.start(
        [](const MemoryAgentInput &, const OperationContext &) -> Result<MemoryAgentProposal> {
            Error failure;
            failure.code = ErrorCode::Unavailable;
            return failure;
        },
        config);
    const auto bind = [&] {
        return fixture.service->bind(binding) && fixture.service->retire(binding.work.task_id);
    };
    const auto record = [&]() -> Result<MemoryAgentResult> {
        MemoryAgentRequest request;
        request.task = binding.work.task_id;
        request.mode = MemoryAgentMode::Record;
        request.write_scope = binding.scopes.front();
        request.record_page_limit = kMaxRecordPagesPerJob;
        const auto job = fixture.service->submit(request, memory_context(binding.work));
        if (!job)
            return job.error();
        return job.value().result.get();
    };
    MemoryQuery query;
    query.scopes = binding.scopes;
    MIRA_CHECK(bind());
    const auto failed = record();
    MIRA_CHECK(!failed && failed.error().code == ErrorCode::Unavailable);
    MIRA_CHECK(fixture.memory->query(query).value().records.empty());
    const auto checkpoints = fixture.events->read({record_receipt_partition(binding), {}, 2});
    MIRA_CHECK(
        checkpoints && !checkpoints.value().has_more && checkpoints.value().events.size() == 1 &&
        checkpoints.value().events.front().payload.type == "mira.memory-agent.record-snapshot.v1");
    MIRA_CHECK(fixture.fact(binding, "late", "b"));
    MIRA_CHECK(reopen_record_storage(fixture));
    fixture.start({}, config);
    MIRA_CHECK(bind());

    const auto recovered = record();
    MIRA_CHECK(recovered && !recovered.value().more_pending &&
               recovered.value().consolidation.count_of(CandidateDisposition::Applied) == 1);
    const auto original = fixture.memory->query(query);
    MIRA_CHECK(original && original.value().records.size() == 1 &&
               original.value().records.front().statement == "original=a");
    const auto next = record();
    MIRA_CHECK(next && !next.value().more_pending &&
               next.value().consolidation.count_of(CandidateDisposition::Applied) == 1);
    query.claim_key = "late";
    const auto late = fixture.memory->query(query);
    MIRA_CHECK(late && late.value().records.size() == 1 &&
               late.value().records.front().statement == "late=b");
    return 0;
}

int durable_record_resumes_each_scope_at_its_own_snapshot() {
    MemoryAgentFixture fixture;
    auto binding = fixture.binding();
    const auto session_scope = binding.scopes.front();
    const auto user_scope = memory_user_scope(binding.principal);
    binding.scopes.push_back(user_scope);
    MIRA_CHECK(fixture.fact(binding, "first", "a"));
    MIRA_CHECK(fixture.fact(binding, "second", "b"));
    MemoryAgentConfig config;
    config.max_events = 1;
    config.durable_record_pages = true;
    const auto bind = [&] {
        return fixture.service->bind(binding) && fixture.service->retire(binding.work.task_id);
    };
    const auto record = [&](const MemoryScope &scope,
                            std::size_t pages = 1) -> Result<MemoryAgentResult> {
        MemoryAgentRequest request;
        request.task = binding.work.task_id;
        request.mode = MemoryAgentMode::Record;
        request.write_scope = scope;
        request.record_page_limit = pages;
        auto job = fixture.service->submit(std::move(request), memory_context(binding.work));
        if (!job)
            return job.error();
        return job.value().result.get();
    };
    const auto count = [&](const MemoryScope &scope) {
        MemoryQuery query;
        query.scopes = {scope};
        return fixture.memory->query(query).value().records.size();
    };

    fixture.start({}, config);
    MIRA_CHECK(bind());
    const auto first = record(session_scope);
    MIRA_CHECK(first && first.value().more_pending && first.value().through_event_sequence == 1);
    MIRA_CHECK(count(session_scope) == 1 && count(user_scope) == 0);
    MIRA_CHECK(fixture.fact(binding, "late", "c"));
    const auto user = record(user_scope, 8);
    MIRA_CHECK(user && !user.value().more_pending &&
               user.value().consolidation.count_of(CandidateDisposition::Applied) == 3);
    MIRA_CHECK(count(session_scope) == 1 && count(user_scope) == 3);
    MIRA_CHECK(reopen_record_storage(fixture));
    fixture.start({}, config);
    MIRA_CHECK(bind());

    const auto resumed = record(session_scope, 8);
    MIRA_CHECK(resumed && !resumed.value().more_pending &&
               resumed.value().consolidation.count_of(CandidateDisposition::Applied) == 1);
    MIRA_CHECK(count(session_scope) == 2);
    const auto later = record(session_scope, 8);
    MIRA_CHECK(later && !later.value().more_pending &&
               later.value().consolidation.count_of(CandidateDisposition::Applied) == 1);
    const auto replay = record(user_scope, 8);
    MIRA_CHECK(replay && replay.value().consolidation.candidates_examined == 0);
    MIRA_CHECK(count(session_scope) == 3 && count(user_scope) == 3);
    MIRA_CHECK(fixture.service->erase_scope(session_scope));
    MIRA_CHECK(fixture.service->close());
    fixture.service.reset();
    fixture.events = std::make_shared<FileEventStore>(fixture.root / "events");
    fixture.start({}, config);
    const auto erased = fixture.service->bind(binding);
    MIRA_CHECK(!erased && erased.error().code == ErrorCode::PermissionDenied);
    return 0;
}

int durable_record_preserves_an_unapproved_page() {
    MemoryAgentFixture fixture;
    auto binding = fixture.binding();
    binding.scopes = {memory_user_scope(binding.principal)};
    MIRA_CHECK(fixture.fact(binding, "first", "a"));
    MIRA_CHECK(fixture.fact(binding, "second", "b"));
    MemoryAgentConfig config;
    config.max_events = 1;
    config.durable_record_pages = true;
    config.consolidation.approval_required_kinds = {MemoryKind::Preference};
    fixture.start({}, config);
    MIRA_CHECK(fixture.service->bind(binding));
    MemoryAgentRequest request;
    request.task = binding.work.task_id;
    request.mode = MemoryAgentMode::Record;
    request.write_scope = binding.scopes.front();
    request.record_page_limit = 8;
    const auto first = fixture.service->submit(request, memory_context(binding.work));
    MIRA_CHECK(first);
    const auto &held = first.value().result.get();
    MIRA_CHECK(held && held.value().more_pending && held.value().through_event_sequence == 0 &&
               held.value().consolidation.pending_approval.size() == 1);
    MIRA_CHECK(MemoryConsolidator::apply_pending(
        *fixture.memory, held.value().consolidation.pending_approval.front()));
    const auto retry = fixture.service->submit(request, memory_context(binding.work));
    MIRA_CHECK(retry);
    const auto &advanced = retry.value().result.get();
    MIRA_CHECK(advanced && advanced.value().more_pending &&
               advanced.value().through_event_sequence == 1 &&
               advanced.value().consolidation.pending_approval.size() == 1);
    return 0;
}

} // namespace

int main() try {
    if (const auto result = external_dialog_settlement_records_one_episode(); result != 0)
        return result;
    if (const auto result = collects_six_recording_systems(); result != 0)
        return result;
    if (const auto result = settlement_records_memory(); result != 0)
        return result;
    if (const auto result = settlement_drains_the_fixed_event_snapshot(); result != 0)
        return result;
    if (const auto result = settlement_continues_after_the_page_cap(); result != 0)
        return result;
    if (const auto result = settlement_retries_the_unfinished_page(); result != 0)
        return result;
    if (const auto result = durable_settlement_restores_record_without_reviving_the_task();
        result != 0)
        return result;
    if (const auto result = ordinary_conversation_settlement_records_an_episode(); result != 0)
        return result;
    if (const auto result = record_isolates_bad_citations_across_durable_pages(); result != 0)
        return result;
    if (const auto result = record_page_cap_and_failed_page_resume(); result != 0)
        return result;
    if (const auto result = durable_record_restores_the_snapshot_before_any_committed_page();
        result != 0)
        return result;
    if (const auto result = durable_record_resumes_each_scope_at_its_own_snapshot(); result != 0)
        return result;
    return durable_record_preserves_an_unapproved_page();
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
} catch (...) {
    std::cerr << "memory recording test raised an unknown exception\n";
    return 1;
}

#include "m30_preference_support.hpp"
#include "m30_support.hpp"

#include <mira/conversation_log.hpp>
#include <mira/sqlite_conversation_index.hpp>

#include <algorithm>
#include <array>

namespace {
using namespace mira;
using namespace mira::testing;

int external_dialog_episode_lifecycle() {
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
    MIRA_CHECK(memory.bind(binding));
    MIRA_CHECK(memory.retire(task));
    MemoryAgentRequest request;
    request.mode = MemoryAgentMode::Record;
    request.work_id = binding.work_id;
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

    const auto binding_for = [](const PrincipalContext &owner, const AgentLoopSpec &spec,
                                const MemoryScope &target) {
        MemoryWorkBinding binding_value;
        binding_value.principal = owner;
        binding_value.work = spec;
        binding_value.scopes = {target};
        return binding_value;
    };
    auto manager = principal;
    CapabilityGrant grant;
    grant.capability = "mira.memory.manage";
    grant.version = manager.identity_version;
    grant.resources.type = "memory";
    grant.resources.scope = scope.subject_id;
    manager.grants.push_back(std::move(grant));
    AgentLoopSpec deletion{TaskId::generate(), session, 1, "Delete product dialog", {}};
    const auto deleting = memory_context(deletion);
    const MemoryScopeForgetRequest forget{OperationId::generate(), MemoryScopeKind::Session, {}};
    MIRA_CHECK(!memory.forget_scope(manager, forget, deleting));
    MIRA_CHECK(memory.bind(binding_for(manager, deletion, scope)));
    MIRA_CHECK(!memory.forget_scope(principal, forget, deleting));
    const auto erased = memory.forget_scope(manager, forget, deleting);
    MIRA_CHECK(erased && erased.value().storage.erasure.status == ErasureStatus::Complete &&
               erased.value().storage.erasure.counts.records_removed == 1);
    MIRA_CHECK(memory.retire(deletion.task_id) && memory.release_work(deletion.task_id));
    const auto original = conversation_memory_session(*host.events, session);
    MIRA_CHECK(original && original.value() == session);
    const auto next = SessionId::generate();
    const auto reset =
        append_conversation_memory_reset(*host.events, host.runtime, session, session, next);
    MIRA_CHECK(reset);
    const auto repeated =
        append_conversation_memory_reset(*host.events, host.runtime, session, session, next);
    MIRA_CHECK(repeated && repeated.value().session_sequence == reset.value().session_sequence);
    MIRA_CHECK(!append_conversation_memory_reset(*host.events, host.runtime, session, session,
                                                 SessionId::generate()));
    MIRA_CHECK(memory.close());

    auto events = std::make_shared<FileEventStore>(host.events->root());
    const auto resolved = conversation_memory_session(*events, session);
    MIRA_CHECK(resolved && resolved.value() == next);
    const auto unrelated = conversation_memory_session(*events, wrong.session);
    MIRA_CHECK(unrelated && unrelated.value() == wrong.session);
    MemoryAgentService restarted(host.executor, host.memory, events, RuntimeId::generate(), {},
                                 config);
    MIRA_CHECK(restarted.initialize());
    const auto resumed = restarted.forget_scope(manager, forget, deleting);
    MIRA_CHECK(resumed && resumed.value().storage.erasure.status == ErasureStatus::Complete);
    work.task_id = TaskId::generate();
    MIRA_CHECK(!restarted.bind(binding_for(principal, work, scope)));
    work.session_id = next;
    auto new_input = memory_context(work);
    MIRA_CHECK(!append_answered_conversation(*events, host.runtime, settlement, new_input));
    const auto new_scope = memory_session_scope(principal, next);
    const auto new_settlement = EventId::generate();
    MIRA_CHECK(append_answered_conversation(*events, host.runtime, new_settlement, new_input));
    auto new_binding = binding_for(principal, work, new_scope);
    MIRA_CHECK(restarted.bind(new_binding));
    MIRA_CHECK(restarted.retire(work.task_id));
    request.work_id = new_binding.work_id;
    request.write_scope = new_scope;
    const auto fresh = restarted.submit(request, new_input);
    MIRA_CHECK(fresh && fresh.value().result.wait_for(3s) == std::future_status::ready);
    const auto fresh_result = fresh.value().result.get();
    MIRA_CHECK(fresh_result && fresh_result.value().recording_counts().applied == 1);
    query.scopes = {scope, new_scope};
    const auto kept = host.memory->query(query);
    MIRA_CHECK(kept && kept.value().records.size() == 1 &&
               kept.value().records.front().provenance == std::vector{new_settlement});
    MIRA_CHECK(restarted.release_work(work.task_id) && restarted.close());
    return 0;
}

class Host final {
  public:
    Host() {
        CapabilityGrant grant;
        grant.capability = "mira.memory.manage";
        grant.version = principal.identity_version;
        principal.grants.push_back(grant);
        if (!runtime.initialize() || !start())
            std::abort();
    }
    ~Host() {
        if (coordinator)
            (void)coordinator->close();
        if (service)
            (void)service->close();
        if (index)
            (void)index->close();
        if (const auto shutdown = runtime.request_shutdown(); shutdown)
            (void)shutdown.value().outcome(5s);
        (void)runtime.finish_shutdown();
    }
    template <typename F> auto run(F work) {
        return storage.executor.submit_auto(std::move(work)).get();
    }
    bool reopen() {
        if (!check(coordinator->close()) || !check(service->close()) || !check(index->close()) ||
            !check(storage.memory->close()))
            return false;
        coordinator.reset();
        service.reset();
        config.conversation_index.reset();
        index.reset();
        SqliteMemoryStoreOptions options;
        options.path = storage.root / "memory.db";
        auto reopened = SqliteMemoryStore::open(storage.executor, options);
        if (!check(reopened))
            return false;
        storage.memory = std::shared_ptr<SqliteMemoryStore>{std::move(reopened).value()};
        storage.events = std::make_shared<FileEventStore>(storage.root / "events");
        storage.runtime = RuntimeId::generate();
        return start();
    }
    bool start() {
        SqliteConversationIndexOptions options;
        options.path = storage.root / "conversation.db";
        auto opened = SqliteConversationIndex::open(storage.executor, options);
        if (!check(opened))
            return false;
        index = std::shared_ptr<SqliteConversationIndex>{std::move(opened).value()};
        config.conversation_index = index;
        config.artifacts = std::make_shared<FileArtifactStore>(storage.root / "artifacts");
        journal = std::make_shared<PreferenceFaultStore>(storage.events);
        service = std::make_shared<MemoryAgentService>(
            storage.executor, storage.memory, journal, storage.runtime,
            [](const MemoryAgentInput &input,
               const OperationContext &) -> Result<MemoryAgentProposal> {
                MemoryAgentProposal proposal;
                if (input.mode == MemoryAgentMode::Compress)
                    proposal.summary = {{"Earlier note", {0}}};
                return proposal;
            },
            config);
        coordinator = std::make_unique<InteractionCoordinator>(CoordinatorConfig{}, runtime,
                                                               storage.executor);
        coordinator->set_event_store(storage.events, storage.runtime);
        coordinator->set_environment_provider([]() -> Result<std::shared_ptr<IEnvironment>> {
            return std::shared_ptr<IEnvironment>{std::make_shared<test::FakeEnvironment>()};
        });
        return check(coordinator->set_memory_service(service)) && check(coordinator->initialize());
    }
    Result<InputDisposition> send(std::string id, std::string text,
                                  std::optional<TaskId> target = {}) {
        InputEnvelope input;
        input.principal = principal;
        input.input_id = std::move(id);
        input.content = std::move(text);
        input.target_task = target;
        return coordinator->submit_input(input);
    }
    AgentLoopSpec spec(const InputDisposition &input) const {
        const auto state = runtime.task_snapshot(*input.task_id).value();
        return {*input.task_id, *input.session_id, state.epoch, "scope forget", {}};
    }
    bool wait_recall(TaskId task) {
        const auto status = coordinator->memory_status(principal, task);
        return check(status) && !status.value().error && status.value().job &&
               status.value().job->result.wait_for(3s) == std::future_status::ready &&
               check(status.value().job->result.get());
    }
    Result<std::optional<PreparedMemoryIntent>> prepare(const InputDisposition &input,
                                                        std::string_view text) {
        return run([&] {
            return coordinator->prepare_memory_intent(principal, input.ingress_id, text,
                                                      memory_context(spec(input)));
        });
    }
    Result<MemoryScopeForgetReceipt> submit(const PrincipalContext &who,
                                            const MemoryScopeForgetRequest &request,
                                            const AgentLoopSpec &work) {
        return run([&] {
            return coordinator->submit_scope_forget_intent(who, request, memory_context(work));
        });
    }
    Result<MemoryScopeForgetStatus> status(const PrincipalContext &who,
                                           const MemoryScopeForgetRequest &request,
                                           const AgentLoopSpec &work) const {
        return coordinator->scope_forget_status(who, request, memory_context(work));
    }
    MemoryAgentFixture storage;
    MiraRuntime runtime{RuntimeConfig{2, 16, 64}};
    PrincipalContext principal = m28::make_principal();
    MemoryAgentConfig config;
    std::shared_ptr<PreferenceFaultStore> journal;
    std::shared_ptr<SqliteConversationIndex> index;
    std::shared_ptr<MemoryAgentService> service;
    std::unique_ptr<InteractionCoordinator> coordinator;

  private:
    template <typename T> static bool check(const Result<T> &result) {
        if (!result)
            std::cerr << result.error().safe_message << '\n';
        return result.has_value();
    }
};

int user_scope_resumes_after_lost_journal_acknowledgements() {
    Host host;
    const auto scope = memory_user_scope(host.principal);
    MIRA_CHECK(approve_preference(*host.storage.memory, scope, "timezone=UTC"));
    const auto first = host.send("before-forget", "hello");
    MIRA_CHECK(first && first.value().task_id && first.value().session_id);
    const auto task = *first.value().task_id;
    MIRA_CHECK(host.coordinator->register_sink(task, std::make_shared<m28::RecordingSink>()));
    MIRA_CHECK(host.wait_recall(task));
    const auto initial_work = host.spec(first.value());
    const auto pending_preference = host.run([&] {
        PreferenceIntentRequest remember{PreferenceIntent::Remember,
                                         {MutationId::generate(), "answer.style=brief", {}, {}}};
        return host.coordinator->submit_preference_intent(host.principal, remember,
                                                          memory_context(initial_work));
    });
    MIRA_CHECK(pending_preference &&
               pending_preference.value().state == PreferenceProposalState::Pending);
    const auto preview = [&] {
        return host.run([&] {
            return host.service->preference_proposal(host.principal, pending_preference.value().id,
                                                     memory_context(initial_work));
        });
    };

    constexpr auto text = "请忘掉我的用户记忆";
    const auto admitted = host.send("scope-forget", text, task);
    MIRA_CHECK(admitted && admitted.value().stage == InputStage::Routed);
    MIRA_CHECK(host.wait_recall(task));
    MIRA_CHECK(!host.prepare(admitted.value(), "忘掉当前会话记忆"));
    const auto candidate = host.prepare(admitted.value(), text);
    MIRA_CHECK(candidate && !candidate.value());
    const MemoryScopeForgetRequest request{OperationId::generate(), MemoryScopeKind::User, {}};
    const auto work = host.spec(admitted.value());
    auto dialogue_request = request;
    dialogue_request.input_source = admitted.value().ingress_id;
    const auto dialogue_rejected = host.submit(host.principal, dialogue_request, work);
    MIRA_CHECK(!dialogue_rejected && dialogue_rejected.error().code == ErrorCode::PermissionDenied);
    auto altered = request;
    altered.scope = MemoryScopeKind::Session;
    auto denied = host.principal;
    denied.grants.pop_back();
    MIRA_CHECK(!host.submit(denied, request, work));
    const auto unsubmitted = host.status(host.principal, request, work);
    MIRA_CHECK(!unsubmitted && unsubmitted.error().code == ErrorCode::PermissionDenied);
    MIRA_CHECK(preview().value().statement == "answer.style=brief");

    MemoryAgentRequest compress;
    compress.mode = MemoryAgentMode::Compress;
    compress.work_id = host.service->work_id_for(task).value();
    compress.history = {history_text("Prior detail"), history_text("Thanks")};
    const auto submitted = host.service->submit(compress, memory_context(work));
    MIRA_CHECK(submitted);
    const auto &projection = submitted.value().result.get();
    MIRA_CHECK(projection && projection.value().projection_artifact);
    const auto artifact = *projection.value().projection_artifact;
    const auto snapshot =
        host.service->context_supplier()(memory_request(work), memory_context(work));
    MIRA_CHECK(snapshot && snapshot.value().current() && host.config.artifacts->open(artifact));

    host.journal->fail_type = "mira.memory-agent.scope-forget-prepared.v1";
    host.journal->after_write = true;
    std::promise<void> preparing;
    std::promise<void> release_prepare;
    auto wait_preparing = preparing.get_future();
    auto wait_release = release_prepare.get_future();
    host.journal->before_append = [&](const AppendRequest &append) {
        if (append.payload.type == host.journal->fail_type) {
            preparing.set_value();
            (void)wait_release.wait_for(3s);
        }
    };
    auto submission = host.storage.executor.submit_auto([&] {
        return host.coordinator->submit_scope_forget_intent(host.principal, request,
                                                            memory_context(work));
    });
    const auto entered = wait_preparing.wait_for(3s);
    const auto busy = host.status(host.principal, request, work);
    release_prepare.set_value();
    const auto uncertain = submission.get();
    host.journal->before_append = {};
    MIRA_CHECK(entered == std::future_status::ready && !busy &&
               busy.error().code == ErrorCode::Unavailable && busy.error().retryable);
    MIRA_CHECK(!uncertain && uncertain.error().code == ErrorCode::DataLoss);
    const auto unconfirmed = host.status(host.principal, request, work);
    MIRA_CHECK(unconfirmed && unconfirmed.value().state == MemoryScopeForgetState::Unconfirmed &&
               !unconfirmed.value().receipt);
    MIRA_CHECK(!snapshot.value().current() && host.config.artifacts->open(artifact));
    MIRA_CHECK(!preview());
    const auto external_edit = host.run([&] { return host.service->invalidate_scope(scope); });
    MIRA_CHECK(!external_edit && external_edit.error().domain_code ==
                                     static_cast<int>(MemoryDomainCode::ErasurePending));
    MemoryQuery query;
    query.scopes = {scope};
    MIRA_CHECK(host.storage.memory->query(query).value().records.size() == 1);

    MIRA_CHECK(host.reopen());
    MIRA_CHECK(!host.config.artifacts->open(artifact));
    MIRA_CHECK(preview().value().state == PreferenceProposalState::Erased);
    const auto pending = host.status(host.principal, request, work);
    MIRA_CHECK(pending && pending.value().state == MemoryScopeForgetState::Pending &&
               !pending.value().receipt);
    MIRA_CHECK(!host.submit(denied, request, work));
    auto other_owner = host.principal;
    other_owner.user_id = UserId::generate();
    MIRA_CHECK(!host.submit(other_owner, request, work));
    auto no_input_grant = host.principal;
    no_input_grant.grants.erase(no_input_grant.grants.begin());
    const auto input_denied = host.status(no_input_grant, request, work);
    MIRA_CHECK(!input_denied && input_denied.error().code == ErrorCode::PermissionDenied);
    auto other_tenant = host.principal;
    other_tenant.tenant_id = TenantId::generate();
    auto wrong_source = request;
    wrong_source.input_source = ControlIngressId::generate();
    for (const auto &rejected :
         {host.status(denied, request, work), host.status(other_owner, request, work),
          host.status(other_tenant, request, work), host.status(host.principal, wrong_source, work),
          host.status(host.principal, altered, work)}) {
        MIRA_CHECK(!rejected && rejected.error().code == unsubmitted.error().code &&
                   rejected.error().safe_message == unsubmitted.error().safe_message);
    }
    MIRA_CHECK(host.storage.memory->query(query).value().records.size() == 1);
    host.journal->fail_type = "mira.memory-agent.scope-forget-completed.v1";
    host.journal->after_write = false;
    const auto incomplete = host.submit(host.principal, request, work);
    MIRA_CHECK(!incomplete && incomplete.error().code == ErrorCode::DataLoss);
    MIRA_CHECK(host.storage.memory->query(query).value().records.empty());
    const auto awaiting_confirmation = host.status(host.principal, request, work);
    MIRA_CHECK(awaiting_confirmation &&
               awaiting_confirmation.value().state == MemoryScopeForgetState::Pending &&
               !awaiting_confirmation.value().receipt);

    MIRA_CHECK(host.reopen());
    const auto settled = host.submit(host.principal, request, work);
    MIRA_CHECK(settled && settled.value().storage.idempotent_replay &&
               settled.value().storage.erasure.status == ErasureStatus::Complete &&
               settled.value().storage.erasure.counts.records_removed == 1 &&
               !settled.value().conversation_index_erased);
    MIRA_CHECK(host.reopen());
    MIRA_CHECK(host.storage.memory->close());
    const auto complete = host.status(host.principal, request, work);
    MIRA_CHECK(complete && complete.value().state == MemoryScopeForgetState::Complete &&
               complete.value().receipt && !complete.value().receipt->conversation_index_erased &&
               complete.value().receipt->storage.identity.operation == request.operation &&
               complete.value().receipt->storage.identity.scope == scope &&
               complete.value().receipt->storage.erasure.status == ErasureStatus::Complete &&
               complete.value().receipt->storage.erasure.counts.records_removed == 1);
    auto expired = memory_context(work);
    expired.deadline = std::chrono::steady_clock::now() - 1s;
    const auto late = host.coordinator->scope_forget_status(host.principal, request, expired);
    MIRA_CHECK(!late && late.error().code == ErrorCode::DeadlineExceeded);
    auto cancelled = memory_context(work);
    cancelled.cancellation_requested = [] { return true; };
    const auto stopped = host.coordinator->scope_forget_status(host.principal, request, cancelled);
    MIRA_CHECK(!stopped && stopped.error().code == ErrorCode::Cancelled);
    const auto original = host.submit(host.principal, request, work);
    MIRA_CHECK(original && original.value().storage.idempotent_replay &&
               original.value().storage.erasure.counts.records_removed == 1);
    return 0;
}

int session_scope_fences_conversation_replay() {
    Host host;
    constexpr auto text = "forget session memory";
    const auto admitted = host.send("session-forget", text);
    MIRA_CHECK(admitted && admitted.value().task_id && admitted.value().session_id);
    MIRA_CHECK(!host.prepare(admitted.value(), text));
    MIRA_CHECK(host.coordinator->register_sink(*admitted.value().task_id,
                                               std::make_shared<m28::RecordingSink>()));
    const auto work = host.spec(admitted.value());
    const auto user_scope = memory_user_scope(host.principal);
    const auto session_scope = memory_session_scope(host.principal, work.session_id);
    MIRA_CHECK(approve_preference(*host.storage.memory, user_scope, "units=metric"));
    MemoryWorkBinding session;
    session.work = work;
    session.principal = host.principal;
    session.scopes = {session_scope};
    MIRA_CHECK(host.storage.seed(session, "state=before"));
    const AppendRequest event{
        EventId::generate(),
        host.storage.runtime,
        work.session_id,
        work.task_id,
        {"AssistantSpeech", R"({"detail":{"text":"old cedar reply"}})", EventClass::State}};
    MIRA_CHECK(host.storage.events->append(event));
    const auto rebuild = [&] {
        return host.run([&] {
            return host.index->rebuild(host.principal.tenant_id, work.session_id,
                                       *host.storage.events, memory_context(work));
        });
    };
    MIRA_CHECK(rebuild());
    ContextQuery index_query;
    index_query.session = work.session_id;
    index_query.scopes = {session_scope};
    index_query.text = "cedar";
    MIRA_CHECK(!host.index->retrieve(index_query, {}).value().candidates.empty());
    const auto prepared = host.prepare(admitted.value(), text);
    MIRA_CHECK(prepared && !prepared.value());
    const MemoryScopeForgetRequest request{OperationId::generate(), MemoryScopeKind::Session, {}};
    host.journal->fail_type = "mira.memory-agent.scope-forget-completed.v1";
    host.journal->after_write = true;
    const auto erased = host.submit(host.principal, request, work);
    MIRA_CHECK(!erased && erased.error().code == ErrorCode::DataLoss);
    const auto pending = host.status(host.principal, request, work);
    MIRA_CHECK(pending && pending.value().state == MemoryScopeForgetState::Pending &&
               !pending.value().receipt);
    MIRA_CHECK(host.index->retrieve(index_query, {}).value().candidates.empty());
    MIRA_CHECK(!rebuild());
    MIRA_CHECK(host.reopen());
    auto wrong_session = work;
    wrong_session.session_id = SessionId::generate();
    MIRA_CHECK(!host.submit(host.principal, request, wrong_session));
    const auto wrong_session_status = host.status(host.principal, request, wrong_session);
    MIRA_CHECK(!wrong_session_status &&
               wrong_session_status.error().code == ErrorCode::PermissionDenied);
    const auto complete = host.status(host.principal, request, work);
    MIRA_CHECK(complete && complete.value().state == MemoryScopeForgetState::Complete &&
               complete.value().receipt && complete.value().receipt->conversation_index_erased &&
               complete.value().receipt->storage.erasure.counts.records_removed == 1);
    const auto replay = host.submit(host.principal, request, work);
    MIRA_CHECK(replay && replay.value().conversation_index_erased &&
               replay.value().storage.idempotent_replay);
    MIRA_CHECK(!rebuild());
    MemoryQuery user_query;
    user_query.scopes = {user_scope};
    MIRA_CHECK(host.storage.memory->query(user_query).value().records.size() == 1);
    return 0;
}

int resumes_registered_legacy_dialogue_erasure() {
    Host host;
    const auto scope = memory_user_scope(host.principal);
    MIRA_CHECK(approve_preference(*host.storage.memory, scope, "timezone=UTC"));
    const auto first = host.send("legacy", "forget user memory");
    MIRA_CHECK(first && first.value().task_id && first.value().session_id);
    const auto work = host.spec(first.value());
    const MemoryScopeForgetRequest legacy{OperationId::generate(), MemoryScopeKind::User,
                                          first.value().ingress_id};
    constexpr auto type = "mira.memory-agent.scope-forget-prepared.v1";
    const auto scope_digest = memory_erasure_scope_digest(scope).to_string();
    const auto identity =
        canonical_json_digest(JsonValue::Object{{"scope", scope_digest},
                                                {"tenant", host.principal.tenant_id.to_string()},
                                                {"user", host.principal.user_id.to_string()},
                                                {"input_source", legacy.input_source.to_string()}});
    const auto id = digest_string(std::string(type) + legacy.operation.to_string());
    std::array<std::uint8_t, 16> id_bytes{};
    std::copy_n(id.bytes.begin(), id_bytes.size(), id_bytes.begin());
    const AppendRequest registered{
        EventId{Id128{id_bytes}},
        host.storage.runtime,
        SessionId{*Id128::parse("c82afd01e69b47f4ac18a737d1c65036")},
        {},
        {type,
         to_json_string(JsonValue::Object{{"operation", legacy.operation.to_string()},
                                          {"scope_digest", scope_digest},
                                          {"scope_kind", "user"},
                                          {"identity", identity.to_string()},
                                          {"conversation_index", false}}),
         EventClass::Critical}};
    MIRA_CHECK(host.storage.events->append(registered));
    MIRA_CHECK(host.reopen());
    const auto pending = host.status(host.principal, legacy, work);
    MIRA_CHECK(pending && pending.value().state == MemoryScopeForgetState::Pending);
    auto changed = legacy;
    changed.input_source = {};
    const auto mismatch = host.submit(host.principal, changed, work);
    MIRA_CHECK(!mismatch && mismatch.error().code == ErrorCode::PermissionDenied);
    const auto receipt = host.submit(host.principal, legacy, work);
    MIRA_CHECK(receipt && receipt.value().storage.erasure.counts.records_removed == 1);
    const auto complete = host.status(host.principal, legacy, work);
    MIRA_CHECK(complete && complete.value().state == MemoryScopeForgetState::Complete);
    return 0;
}

int queries_record_erasure_through_lost_acknowledgements() {
    Host host;
    const auto admitted = host.send("record-status", "keep working");
    MIRA_CHECK(admitted && admitted.value().task_id && admitted.value().session_id);
    const auto work = host.spec(admitted.value());
    MIRA_CHECK(
        host.coordinator->register_sink(work.task_id, std::make_shared<m28::RecordingSink>()));
    MIRA_CHECK(host.wait_recall(work.task_id));
    const auto scope = memory_session_scope(host.principal, work.session_id);
    MemoryWorkBinding binding;
    binding.work = work;
    binding.principal = host.principal;
    binding.scopes = {scope};
    MIRA_CHECK(host.storage.seed(binding, "state=before"));
    MemoryQuery query;
    query.scopes = {scope};
    const auto records = host.storage.memory->query(query);
    MIRA_CHECK(records && records.value().records.size() == 1);
    const auto &record = records.value().records.front();
    const MemoryForgetRequest request{OperationId::generate(), MemoryScopeKind::Session, record.id,
                                      record.version};
    const auto original_work = memory_context(work);
    const auto status = [&] {
        return host.coordinator->record_forget_status(host.principal, request, original_work);
    };
    const auto expect = [&](MemoryRecordForgetState expected) {
        const auto result = status();
        return result && result.value() == expected;
    };
    const auto submit = [&] {
        return host.coordinator->submit_forget_intent(host.principal, request, original_work);
    };
    const auto unknown = status();
    MIRA_CHECK(!unknown && unknown.error().code == ErrorCode::PermissionDenied);

    host.journal->fail_type = "mira.memory-agent.record-forget-prepared.v1";
    host.journal->after_write = true;
    std::promise<void> preparing;
    std::promise<void> release_prepare;
    auto wait_preparing = preparing.get_future();
    auto wait_release = release_prepare.get_future();
    host.journal->before_append = [&](const AppendRequest &append) {
        if (append.payload.type == host.journal->fail_type) {
            preparing.set_value();
            (void)wait_release.wait_for(3s);
        }
    };
    auto submission = host.storage.executor.submit_auto(submit);
    const auto entered = wait_preparing.wait_for(3s);
    const auto busy = status();
    release_prepare.set_value();
    const auto uncertain = submission.get();
    host.journal->before_append = {};
    MIRA_CHECK(entered == std::future_status::ready && !busy &&
               busy.error().code == ErrorCode::Unavailable && busy.error().retryable);
    MIRA_CHECK(!uncertain && uncertain.error().code == ErrorCode::DataLoss);
    MIRA_CHECK(expect(MemoryRecordForgetState::Unconfirmed));
    MIRA_CHECK(host.storage.memory->get(record.id, scope).value());

    auto no_grant = host.principal;
    no_grant.grants.pop_back();
    auto foreign = host.principal;
    foreign.tenant_id = TenantId::generate();
    auto stale_identity = host.principal;
    ++stale_identity.identity_version;
    for (auto &grant : stale_identity.grants)
        grant.version = stale_identity.identity_version;
    auto wrong_session = original_work;
    wrong_session.session = SessionId::generate();
    auto wrong_version = request;
    ++wrong_version.expected_version;
    auto wrong_source = request;
    wrong_source.input_source = ControlIngressId::generate();
    for (const auto &rejected : {
             host.coordinator->record_forget_status(no_grant, request, original_work),
             host.coordinator->record_forget_status(foreign, request, original_work),
             host.coordinator->record_forget_status(stale_identity, request, original_work),
             host.coordinator->record_forget_status(host.principal, request, wrong_session),
             host.coordinator->record_forget_status(host.principal, wrong_version, original_work),
             host.coordinator->record_forget_status(host.principal, wrong_source, original_work),
         }) {
        MIRA_CHECK(!rejected && rejected.error().code == unknown.error().code &&
                   rejected.error().safe_message == unknown.error().safe_message);
    }
    auto expired = original_work;
    expired.deadline = std::chrono::steady_clock::now() - 1s;
    const auto late = host.coordinator->record_forget_status(host.principal, request, expired);
    MIRA_CHECK(!late && late.error().code == ErrorCode::DeadlineExceeded);
    auto cancelled = original_work;
    cancelled.cancellation_requested = [] { return true; };
    const auto stopped = host.coordinator->record_forget_status(host.principal, request, cancelled);
    MIRA_CHECK(!stopped && stopped.error().code == ErrorCode::Cancelled);

    MIRA_CHECK(host.reopen());
    MIRA_CHECK(expect(MemoryRecordForgetState::Pending));
    const auto continuation_context = [&] {
        auto context = memory_context(work);
        context.task = {};
        context.task_epoch = 0;
        return context;
    };
    const auto retry = [&](const PrincipalContext &who, const MemoryForgetRequest &original,
                           const OperationContext &context) {
        return host.run(
            [&] { return host.coordinator->submit_forget_intent(who, original, context); });
    };
    auto unknown_operation = request;
    unknown_operation.operation = OperationId::generate();
    auto foreign_context = continuation_context();
    foreign_context.session = wrong_session.session;
    auto cancelled_retry = continuation_context();
    cancelled_retry.cancellation_requested = [] { return true; };
    const auto cancelled_result = retry(host.principal, request, cancelled_retry);
    MIRA_CHECK(!cancelled_result && cancelled_result.error().code == ErrorCode::Cancelled);
    for (const auto &rejected : {
             retry(no_grant, request, continuation_context()),
             retry(foreign, request, continuation_context()),
             retry(stale_identity, request, continuation_context()),
             retry(host.principal, request, foreign_context),
             retry(host.principal, wrong_version, continuation_context()),
             retry(host.principal, wrong_source, continuation_context()),
             retry(host.principal, unknown_operation, continuation_context()),
         }) {
        MIRA_CHECK(!rejected && rejected.error().code == ErrorCode::PermissionDenied);
    }
    MIRA_CHECK(expect(MemoryRecordForgetState::Pending));
    MIRA_CHECK(host.storage.memory->get(record.id, scope).value());

    host.journal->fail_type = "mira.memory-agent.record-forget-completed.v1";
    host.journal->after_write = false;
    const auto lost_completion = retry(host.principal, request, continuation_context());
    MIRA_CHECK(!lost_completion && lost_completion.error().code == ErrorCode::DataLoss);
    MIRA_CHECK(expect(MemoryRecordForgetState::Pending));
    MIRA_CHECK(!host.storage.memory->get(record.id, scope).value());
    MIRA_CHECK(host.reopen());
    MIRA_CHECK(expect(MemoryRecordForgetState::Pending));
    const auto resumed = retry(host.principal, request, continuation_context());
    MIRA_CHECK(resumed && resumed.value().idempotent_replay &&
               resumed.value().erasure.status == ErasureStatus::Complete &&
               resumed.value().erasure.counts.records_removed == 1);
    const auto replayed = retry(host.principal, request, continuation_context());
    MIRA_CHECK(replayed && replayed.value().idempotent_replay &&
               replayed.value().identity.operation == request.operation &&
               replayed.value().erasure.counts.records_removed == 1);
    MIRA_CHECK(host.reopen());
    MIRA_CHECK(host.storage.memory->close());
    const auto complete =
        host.coordinator->record_forget_status(host.principal, request, continuation_context());
    MIRA_CHECK(complete && complete.value() == MemoryRecordForgetState::Complete);
    return 0;
}

int reports_record_target_change_after_reopen() {
    Host host;
    const auto admitted = host.send("record-status-race", "keep working");
    MIRA_CHECK(admitted && admitted.value().task_id && admitted.value().session_id);
    const auto work = host.spec(admitted.value());
    MIRA_CHECK(
        host.coordinator->register_sink(work.task_id, std::make_shared<m28::RecordingSink>()));
    MIRA_CHECK(host.wait_recall(work.task_id));
    const auto scope = memory_user_scope(host.principal);
    MIRA_CHECK(approve_preference(*host.storage.memory, scope, "timezone=UTC"));
    MemoryQuery query;
    query.scopes = {scope};
    const auto records = host.storage.memory->query(query);
    MIRA_CHECK(records && records.value().records.size() == 1);
    const auto &record = records.value().records.front();
    const MemoryForgetRequest request{OperationId::generate(), MemoryScopeKind::User, record.id,
                                      record.version};
    MemoryMutation update;
    update.id = MutationId::generate();
    update.type = MemoryMutationType::Update;
    update.scope = scope;
    update.target = record.id;
    update.expected_version = record.version;
    update.proposed = record;
    update.proposed.statement = "timezone=Asia/Shanghai";
    update.evidence = {EventId::generate()};
    bool updated = false;
    host.journal->before_append = [&](const AppendRequest &append) {
        if (append.payload.type == "mira.memory-agent.record-forget-prepared.v1") {
            const auto changed = host.storage.memory->apply(update);
            updated = changed && changed.value().new_version > record.version;
        }
    };
    const auto operation = memory_context(work);
    const auto refused = host.run(
        [&] { return host.coordinator->submit_forget_intent(host.principal, request, operation); });
    MIRA_CHECK(updated && !refused &&
               refused.error().domain_code == static_cast<int>(MemoryDomainCode::VersionConflict));
    MIRA_CHECK(host.reopen());
    const auto conflict =
        host.coordinator->record_forget_status(host.principal, request, operation);
    MIRA_CHECK(conflict && conflict.value() == MemoryRecordForgetState::TargetChanged);
    auto no_work = operation;
    no_work.task = {};
    no_work.task_epoch = 0;
    const auto replay = host.run(
        [&] { return host.coordinator->submit_forget_intent(host.principal, request, no_work); });
    MIRA_CHECK(!replay &&
               replay.error().domain_code == static_cast<int>(MemoryDomainCode::VersionConflict));
    const auto preserved = host.storage.memory->get(record.id, scope);
    MIRA_CHECK(preserved && preserved.value() &&
               preserved.value()->statement == update.proposed.statement);
    return 0;
}
} // namespace

int main() try {
    if (const auto dialog = external_dialog_episode_lifecycle(); dialog != 0)
        return dialog;
    if (const int user = user_scope_resumes_after_lost_journal_acknowledgements(); user != 0)
        return user;
    if (const int session = session_scope_fences_conversation_replay(); session != 0)
        return session;
    if (const int legacy = resumes_registered_legacy_dialogue_erasure(); legacy != 0)
        return legacy;
    if (const int record = queries_record_erasure_through_lost_acknowledgements(); record != 0)
        return record;
    return reports_record_target_change_after_reopen();
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
} catch (...) {
    std::cerr << "scope forget test raised an unknown exception\n";
    return 1;
}

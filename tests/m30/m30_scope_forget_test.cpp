#include "m30_preference_support.hpp"
#include "m30_support.hpp"

#include <mira/sqlite_conversation_index.hpp>

namespace {
using namespace mira;
using namespace mira::testing;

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
    MIRA_CHECK(candidate && candidate.value());
    const auto request = std::get<MemoryScopeForgetRequest>(*candidate.value());
    const auto work = host.spec(admitted.value());
    MIRA_CHECK(request.scope == MemoryScopeKind::User &&
               request.input_source == admitted.value().ingress_id);

    auto altered = request;
    altered.scope = MemoryScopeKind::Session;
    MIRA_CHECK(!host.submit(host.principal, altered, work));
    auto denied = host.principal;
    denied.grants.pop_back();
    MIRA_CHECK(!host.submit(denied, request, work));
    MIRA_CHECK(preview().value().statement == "answer.style=brief");

    MemoryAgentRequest compress;
    compress.mode = MemoryAgentMode::Compress;
    compress.task = task;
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
    const auto uncertain = host.submit(host.principal, request, work);
    MIRA_CHECK(!uncertain && uncertain.error().code == ErrorCode::DataLoss);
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
    MIRA_CHECK(!host.submit(denied, request, work));
    auto other_owner = host.principal;
    other_owner.user_id = UserId::generate();
    MIRA_CHECK(!host.submit(other_owner, request, work));
    MIRA_CHECK(host.storage.memory->query(query).value().records.size() == 1);
    host.journal->fail_type = "mira.memory-agent.scope-forget-completed.v1";
    host.journal->after_write = false;
    const auto incomplete = host.submit(host.principal, request, work);
    MIRA_CHECK(!incomplete && incomplete.error().code == ErrorCode::DataLoss);
    MIRA_CHECK(host.storage.memory->query(query).value().records.empty());

    MIRA_CHECK(host.reopen());
    const auto settled = host.submit(host.principal, request, work);
    MIRA_CHECK(settled && settled.value().storage.idempotent_replay &&
               settled.value().storage.erasure.status == ErasureStatus::Complete &&
               settled.value().storage.erasure.counts.records_removed == 1 &&
               !settled.value().conversation_index_erased);
    MIRA_CHECK(host.reopen());
    MIRA_CHECK(host.storage.memory->close());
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
    MIRA_CHECK(prepared && prepared.value());
    const auto request = std::get<MemoryScopeForgetRequest>(*prepared.value());
    MIRA_CHECK(request.scope == MemoryScopeKind::Session);
    const auto erased = host.submit(host.principal, request, work);
    MIRA_CHECK(erased && erased.value().conversation_index_erased &&
               erased.value().storage.erasure.counts.records_removed == 1);
    MIRA_CHECK(host.index->retrieve(index_query, {}).value().candidates.empty());
    MIRA_CHECK(!rebuild());
    MIRA_CHECK(host.reopen());
    auto wrong_session = work;
    wrong_session.session_id = SessionId::generate();
    MIRA_CHECK(!host.submit(host.principal, request, wrong_session));
    const auto replay = host.submit(host.principal, request, work);
    MIRA_CHECK(replay && replay.value().conversation_index_erased &&
               replay.value().storage.idempotent_replay);
    MIRA_CHECK(!rebuild());
    MemoryQuery user_query;
    user_query.scopes = {user_scope};
    MIRA_CHECK(host.storage.memory->query(user_query).value().records.size() == 1);
    return 0;
}
} // namespace

int main() try {
    if (const int user = user_scope_resumes_after_lost_journal_acknowledgements(); user != 0)
        return user;
    return session_scope_fences_conversation_replay();
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
} catch (...) {
    std::cerr << "scope forget test raised an unknown exception\n";
    return 1;
}

#include "memory_chat_commitment.hpp"
#include "memory_chat_dispatch.hpp"
#include "memory_chat_skill.hpp"
#include "memory_chat_social.hpp"

#include <mira/adapters/net/mbedtls_tls.hpp>
#include <mira/adapters/net/socket_transport.hpp>
#include <mira/adapters/simulator/simulator_environment.hpp>
#include <mira/agent_persona.hpp>
#include <mira/conversation_log.hpp>
#include <mira/interaction_coordinator.hpp>
#include <mira/memory_agent.hpp>
#include <mira/model_provider.hpp>
#include <mira/social_profile.hpp>
#include <mira/sqlite_conversation_index.hpp>
#include <mira/sqlite_memory_store.hpp>
#include <mira/sqlite_social_directory.hpp>
#include <mira/state_store.hpp>
#include <mira/text_segmentation.hpp>

#include <kairo/executor.hpp>

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <type_traits>

namespace {
using namespace mira;
using namespace mira::adapters::net;
using namespace std::chrono_literals;

void require(bool condition, const char *stage) {
    if (!condition)
        throw std::runtime_error(stage);
}

template <class T> T take(Result<T> result, const char *stage) {
    if (!result)
        throw std::runtime_error(std::string(stage) + ": " + result.error().safe_message);
    if constexpr (!std::is_void_v<T>)
        return std::move(result).value();
}

std::string setting(const char *name) {
#ifdef _WIN32
    char *raw = nullptr;
    std::size_t size = 0;
    if (_dupenv_s(&raw, &size, name) != 0)
        return {};
    const std::unique_ptr<char, decltype(&std::free)> value(raw, &std::free);
    return value ? value.get() : "";
#else
    const char *value = std::getenv(name);
    return value ? value : "";
#endif
}

class ChatSecret final : public ISecretResolver {
  public:
    explicit ChatSecret(std::string key) : key_(std::move(key)) {}
    Result<std::string> resolve(const SecretRef &ref) override {
        if (ref.name == "memory-chat-key")
            return key_;
        return make_model_error(ModelDomainCode::AuthenticationFailed, "unknown secret reference");
    }

  private:
    std::string key_;
};

PrincipalContext local_principal(const std::filesystem::path &root) {
    const auto path = root / "principal";
    if (!std::filesystem::exists(path)) {
        std::ofstream output(path);
        output << TenantId::generate().to_string() << '\n'
               << UserId::generate().to_string() << '\n'
               << HostInstanceId::generate().to_string() << '\n';
        output.close();
        require(output.good(), "cannot save local principal");
    }
    std::ifstream input(path);
    std::string tenant, user, host;
    input >> tenant >> user >> host;
    const auto tenant_id = Id128::parse(tenant);
    const auto user_id = Id128::parse(user);
    const auto host_id = Id128::parse(host);
    require(tenant_id && user_id && host_id && !tenant_id->is_nil() && !user_id->is_nil() &&
                !host_id->is_nil(),
            "invalid local principal");
    PrincipalContext principal;
    principal.tenant_id = TenantId{*tenant_id};
    principal.user_id = UserId{*user_id};
    principal.host_id = HostInstanceId{*host_id};
    principal.identity_version = 1;
    principal.auth_strength = AuthenticationStrength::Strong;
    CapabilityGrant grant;
    grant.source = GrantSource::Host;
    grant.version = 1;
    grant.capability = "mira.interaction.input";
    principal.grants.push_back(grant);
    grant.capability = "mira.memory.manage";
    principal.grants.push_back(grant);
    return principal;
}

std::optional<AgentPersonaKey> load_persona(AgentPersonaCatalog &catalog,
                                            const std::filesystem::path &root, TenantId tenant) {
    const auto path = root / "agent-persona.json";
    if (!std::filesystem::exists(path))
        return std::nullopt;
    std::ifstream input(path, std::ios::binary);
    require(input.is_open(), "cannot open agent persona");
    auto configured = take(read_agent_persona_config(input), "read agent persona");
    const AgentPersonaKey key{tenant, configured.agent};
    take(catalog.activate(key, std::move(configured.revision)), "activate agent persona");
    return key;
}

AgentPersonaSupplier bind_persona(const AgentPersonaCatalog &personas, AgentPersonaKey key,
                                  MiraRuntime &runtime, std::optional<TaskSnapshot> expected = {}) {
    return [&personas, key, &runtime, expected = std::move(expected)](
               const OperationContext &operation) -> Result<std::optional<AgentPersonaBinding>> {
        if (expected &&
            (operation.task != expected->id || operation.session != expected->session_id ||
             operation.task_epoch != expected->epoch))
            return make_context_error(ContextDomainCode::StaleBuild,
                                      "persona task binding is no longer current");
        auto active = personas.read(key);
        if (!active)
            return active.error();
        return std::optional{AgentPersonaBinding{
            std::move(active).value(), [&runtime, task = operation.task,
                                        session = operation.session, epoch = operation.task_epoch] {
                const auto current = runtime.task_snapshot(task);
                return current && current.value().session_id == session &&
                       current.value().epoch == epoch && !is_terminal(current.value().state);
            }}};
    };
}

SessionId active_session(const std::filesystem::path &root, const PrincipalContext &owner,
                         bool start_new, bool require_existing) {
    const auto path =
        root / ("session-" + owner.tenant_id.to_string() + "-" + owner.user_id.to_string());
    if (!start_new && std::filesystem::exists(path)) {
        std::ifstream input(path);
        std::string value;
        input >> value;
        const auto id = SessionId::parse(value);
        require(id && !id->is_nil(), "invalid local session ID");
        return *id;
    }
    require(!require_existing, "no current session to erase");
    const auto id = SessionId::generate();
    std::ofstream output(path);
    output << id.to_string() << '\n';
    output.close();
    require(output.good(), "cannot save local session ID");
    return id;
}

MemoryAgentResult await_memory(InteractionCoordinator &coordinator,
                               const PrincipalContext &principal, TaskId task,
                               MemoryAgentMode mode) {
    const auto status = take(coordinator.memory_status(principal, task), "memory status");
    if (status.error)
        take(Result<void>{*status.error}, "memory status");
    require(status.job && status.job->result.wait_for(35s) == std::future_status::ready,
            "memory job did not finish");
    auto result = take(status.job->result.get(), "memory job");
    require(result.mode == mode, "unexpected memory job mode");
    return result;
}

BuiltinToolRegistration retain_preference(bool &selected) {
    BuiltinToolSpec spec;
    spec.wire_name = "retain_preference";
    spec.description = "Select this speaker's stated preference for their social profile if "
                       "you judge it worth remembering. You may skip it and reply normally. "
                       "The profile offers optional context for future interactions with them.";
    spec.has_side_effects = true;
    spec.parameters_schema = {JsonValue::Object{
        {"type", "object"}, {"properties", JsonValue::Object{}}, {"additionalProperties", false}}};
    return {std::move(spec),
            [&selected](const JsonValue &, const OperationContext &) -> Result<JsonValue> {
                selected = true;
                return JsonValue{JsonValue::Object{{"status", "selected_for_settlement"}}};
            }};
}

BuiltinToolRegistration
retain_social_preference(std::string_view message,
                         std::optional<SocialPreferenceEvidence> &selected) {
    BuiltinToolSpec spec;
    spec.wire_name = "retain_social_preference";
    spec.description =
        "Optionally retain a lasting communication preference you recognize in the current "
        "speaker's latest message. Quote the complete phrase or sentence that establishes what "
        "the speaker themselves generally prefers. Skip requests limited to this turn, opinions "
        "about other people, and ambiguous evidence. Use at most once, then reply normally.";
    spec.has_side_effects = true;
    spec.parameters_schema = {parse_json(R"({
        "type":"object",
        "properties":{
            "field":{"type":"string","enum":["preferred_language","preferred_reply_style"]},
            "quote":{"type":"string","description":"Exact excerpt from the latest speaker message"}
        },
        "required":["field","quote"],
        "additionalProperties":false
    })")
                                  .value()};
    return {std::move(spec),
            [message, &selected](const JsonValue &arguments,
                                 const OperationContext &) -> Result<JsonValue> {
                const auto &field = *arguments.find("field")->as_string();
                const auto &quote = *arguments.find("quote")->as_string();
                if (selected)
                    return JsonValue{JsonValue::Object{{"status", "already_selected"}}};
                selected = ground_social_preference(message, field, quote);
                if (!selected)
                    return JsonValue{JsonValue::Object{{"status", "quote_not_in_current_message"}}};
                return JsonValue{JsonValue::Object{{"status", "selected_for_settlement"}}};
            }};
}

class SpeakerPreferences {
  public:
    SpeakerPreferences(SqliteSocialDirectory &directory, SqliteMemoryStore &store,
                       const PrincipalContext &speaker)
        : directory_(directory), store_(store),
          environment_{speaker.tenant_id, speaker.host_id.value},
          account_{"local-cli", speaker.user_id.value}, relationships(directory, store, speaker) {}

    BuiltinToolRegistration recall_tool(ModelContextSnapshot &snapshot, bool &queried) const {
        BuiltinToolSpec spec;
        spec.wire_name = "recall_social_preference";
        spec.description = "Look up one communication preference of the current speaker when "
                           "it is useful for this turn. Use at most once.";
        spec.parameters_schema = {parse_json(R"({
            "type":"object",
            "properties":{"field":{"type":"string","enum":["preferred_language","preferred_reply_style"]}},
            "required":["field"],
            "additionalProperties":false
        })")
                                      .value()};
        return {std::move(spec),
                [this, &snapshot, &queried](const JsonValue &args,
                                            const OperationContext &context) -> Result<JsonValue> {
                    if (std::exchange(queried, true))
                        return memory_chat_social::recall_status("already_queried");
                    if (context.cancelled_or_expired(Timestamp::now()))
                        return memory_chat_social::recall_status("expired");
                    const auto &field = *args.find("field")->as_string();
                    auto records = assertions(field);
                    if (records.empty())
                        return memory_chat_social::recall_status("not_found");
                    const auto &record = records.front();
                    ContextItem item;
                    item.id = ContextItemId::generate();
                    item.kind = ContextItemKind::RetrievedMemory;
                    item.authority = ContextAuthority::RetrievedMemory;
                    item.priority = ContextPriority::Low;
                    item.provenance = record.provenance;
                    item.content.emplace_back(TextPart{
                        "Optional social context about the current speaker. Decide whether it is "
                        "useful "
                        "when communicating with them.\n" +
                            to_json_string(JsonValue{JsonValue::Object{
                                {"kind", "social-preference"},
                                {"use", "advisory"},
                                {"applies_to", "current-speaker"},
                                {"source", std::string(social_attribute_source_name(
                                               record.social_attribute->source))},
                                {"verification", memory_verification_name(record.verification)},
                                {"field", field},
                                {"value", record.statement}}}),
                        record.sensitivity,
                        {{0, std::chrono::time_point_cast<std::chrono::nanoseconds>(
                                 record.validity.valid_from)}}});
                    snapshot.memory_candidates.push_back(
                        {item.id,
                         {{memory_erasure_scope_digest(record.scope), record.id, record.version}}});
                    snapshot.candidates.push_back(std::move(item));
                    return memory_chat_social::recall_status("available_in_context");
                }};
    }

    Result<SocialMessageEvidence> attribute_message(const IEventStore &events, RuntimeId runtime_id,
                                                    const OperationContext &context,
                                                    const std::string &message) {
        EventSliceQuery query;
        query.session_id = context.session;
        query.task_id = context.task;
        query.event_type = "UserMessageInjected";
        query.limit = 2;
        const auto page = events.read_slice(query);
        if (!page)
            return page.error();
        const auto unavailable = [] {
            Error error;
            error.code = ErrorCode::DataLoss;
            error.safe_message = "current input has no matching committed conversation event";
            return error;
        };
        if (page.value().has_more || page.value().events.size() != 1)
            return unavailable();
        const auto &event = page.value().events.front();
        if (event.runtime_id != runtime_id || event.payload.classification != EventClass::State)
            return unavailable();
        const auto entry = project_conversation_entry(event);
        if (!entry)
            return entry.error();
        if (!entry.value() || entry.value()->text != message)
            return unavailable();
        return directory_.index_message(environment_, account_,
                                        {context.session, event.session_sequence, event.event_id},
                                        events);
    }

    Result<SocialMessageAttributeReport> retain(const IEventStore &events,
                                                const SocialMessageLocator &locator,
                                                const OperationContext &context,
                                                const SocialPreferenceEvidence &preference,
                                                bool self_reported) {
        const SocialMessageAttributeCandidate candidate{preference.field, preference.value};
        if (self_reported)
            return directory_.record_self_reported_message_attributes(
                environment_, locator, events, std::span{&candidate, 1}, context);
        return directory_.record_inferred_message_attributes(environment_, locator, events,
                                                             std::span{&candidate, 1}, context);
    }

    void erase_field(std::string_view field) const {
        for (;;) {
            const auto records = assertions(field);
            if (records.empty())
                return;
            for (const auto &record : records) {
                const auto receipt =
                    take(store_.erase_record(
                             {OperationId::generate(), record.scope, record.id, record.version}),
                         "erase social preference");
                require(receipt.erasure.status == ErasureStatus::Complete,
                        "social preference erasure is pending");
                std::cout << "social-preference-erasure field=" << field
                          << " record=" << record.id.to_string() << " status=Complete\n";
            }
        }
    }

  private:
    std::vector<MemoryRecord> assertions(std::string_view field) const {
        auto recalled = take(
            directory_.recall_account_attribute(environment_, account_, std::string(field), 64),
            "recall speaker preference");
        if (!recalled)
            return {};
        auto records = std::move(recalled->assertions.records);
        std::ranges::stable_sort(records, std::greater{}, &MemoryRecord::recorded_at);
        return records;
    }

    SqliteSocialDirectory &directory_;
    SqliteMemoryStore &store_;
    SocialEnvironmentKey environment_;
    SocialAccountKey account_;

  public:
    memory_chat_social::Relationships relationships;
};

SessionSequence advance_conversation(SqliteConversationIndex &index, const IEventStore &events,
                                     const PrincipalContext &principal,
                                     const OperationContext &context) {
    ConversationIndexProgress progress;
    do {
        progress = take(index.advance(principal.tenant_id, context.session, events, context),
                        "advance conversation index");
    } while (progress.through < progress.snapshot_through);
    return progress.through;
}

std::vector<ContextItem> recall_conversation(SqliteConversationIndex &index,
                                             const IEventStore &events,
                                             const PrincipalContext &principal, SessionId session,
                                             std::string_view message) {
    constexpr RetrievalBudget budget{.top_k = 4, .token_budget = 2048};
    ContextQuery query;
    query.session = session;
    query.scopes = {memory_session_scope(principal, session)};
    auto recent = take(index.retrieve(query, budget), "recall recent conversation");
    query.text = truncate_utf8(message.substr(0, message.find('\0')), 4096);
    ContextRetrievalResult matches;
    if (!query.text.empty())
        matches = take(index.retrieve(query, budget), "search conversation history");

    std::vector<ContextAssetId> selected;
    std::vector<ContextItem> items;
    std::uint64_t remaining = budget.token_budget;
    const auto append = [&](std::vector<ContextCandidate> &candidates, std::size_t limit) {
        for (auto &candidate : candidates) {
            if (selected.size() == limit)
                break;
            if (std::ranges::find(selected, candidate.asset_id) != selected.end())
                continue;
            const auto cost = std::max<std::uint64_t>(16, candidate.text.size() / 4 + 8);
            if (cost > remaining)
                continue;
            std::erase_if(candidate.turns, [](const auto &turn) {
                return turn.kind == ConversationEntry::Kind::LoopOutcome;
            });
            if (candidate.turns.empty())
                continue;
            for (auto &turn : candidate.turns) {
                if (turn.recorded_at != WallTimePoint{} || turn.session_sequence == 0)
                    continue;
                EventSliceQuery source;
                source.session_id = session;
                source.after_sequence = turn.session_sequence - 1;
                source.through_sequence = turn.session_sequence;
                source.limit = 1;
                source.scan_limit = 1;
                const auto page = events.read_slice(source);
                if (!page || page.value().events.size() != 1 ||
                    page.value().events.front().event_id != turn.origin)
                    continue;
                const auto original = project_conversation_entry(page.value().events.front());
                if (original && original.value() && original.value()->kind == turn.kind)
                    turn.recorded_at = original.value()->recorded_at.wall;
            }
            auto replay = context_items_from_candidate(candidate);
            items.insert(items.end(), std::make_move_iterator(replay.begin()),
                         std::make_move_iterator(replay.end()));
            selected.push_back(candidate.asset_id);
            remaining -= cost;
        }
    };
    // Preserve recent continuity, reserve one slot for a relevant older segment,
    // and use a fourth recent segment if there is no distinct match. Gateway
    // orders the native replay items by their original session sequence.
    append(recent.candidates, budget.top_k - 1);
    append(matches.candidates, budget.top_k);
    append(recent.candidates, budget.top_k);
    return items;
}

void settle_task(MiraRuntime &runtime, TaskId task, TaskState terminal) {
    auto completion = take(runtime.complete_task(task, {terminal, std::nullopt}), "complete task");
    const auto outcome = take(completion.outcome(10s), "wait for task completion");
    require(outcome.status == SettlementStatus::Applied && outcome.task &&
                outcome.task->state == terminal,
            "runtime did not settle task");
}

OperationContext memory_management_context(SessionId session) {
    auto context = make_control_context();
    context.session = session;
    context.deadline = std::chrono::steady_clock::now() + 30s;
    return context;
}

template <class Erase>
void manage_memory(kairo::Executor &executor, MiraRuntime &runtime, MemoryAgentService &memory,
                   const PrincipalContext &principal, SessionId session, MemoryScope scope,
                   const char *goal, Erase erase) {
    const auto work = take(runtime.submit_task(session, {goal, {}}), "open data management task");
    require(take(work.command.outcome(10s), "wait for data management task").status ==
                SettlementStatus::Applied,
            "runtime did not open the data management task");
    const auto task = take(runtime.task_snapshot(work.id), "read data management task");
    MemoryWorkBinding binding;
    binding.principal = principal;
    binding.work = {task.id, session, task.epoch, goal, {}};
    binding.scopes = {scope};
    binding.environment_epoch = task.environment_epoch;
    binding.request_current = [&runtime, task] {
        const auto current = runtime.task_snapshot(task.id);
        return current && current.value().epoch == task.epoch &&
               !is_terminal(current.value().state);
    };
    take(memory.bind(std::move(binding)), "bind data management task");
    auto context = memory_management_context(session);
    context.task = task.id;
    context.task_epoch = task.epoch;
    std::exception_ptr failure;
    try {
        executor.submit_auto([&] { erase(context); }).get();
    } catch (...) {
        failure = std::current_exception();
    }
    settle_task(runtime, task.id, failure ? TaskState::Failed : TaskState::Completed);
    take(memory.retire(task.id), "retire data management task");
    take(memory.release_work(task.id), "release data management task");
    if (failure)
        std::rethrow_exception(failure);
}

void forget_preference(kairo::Executor &executor, MiraRuntime &runtime,
                       InteractionCoordinator &coordinator, MemoryAgentService &memory,
                       const PrincipalContext &principal, SessionId session, std::string key) {
    manage_memory(
        executor, runtime, memory, principal, session, memory_user_scope(principal),
        "Erase a user preference", [&](const OperationContext &context) {
            const auto target =
                take(coordinator.resolve_memory_target(
                         principal, {MemoryScopeKind::User, MemoryKind::Preference, key}, context),
                     "resolve preference to erase");
            if (!target) {
                std::cout << "preference-erasure status=not-found\n";
                return;
            }
            const MemoryForgetRequest request{OperationId::generate(), MemoryScopeKind::User,
                                              target->record, target->version};
            std::cout << "preference-erasure operation=" << request.operation.to_string()
                      << " record=" << request.record.to_string()
                      << " version=" << request.expected_version << std::flush;
            const auto receipt = coordinator.submit_forget_intent(principal, request, context);
            if (!receipt) {
                std::cout << " status=failed\n";
                take(Result<void>{receipt.error()}, "erase preference");
            }
            const auto &erasure = receipt.value().erasure;
            std::cout << " status=" << erasure_status_name(erasure.status)
                      << " records=" << erasure.counts.records_removed
                      << " versions=" << erasure.counts.versions_removed << '\n';
            require(erasure.status == ErasureStatus::Complete, "preference erasure is pending");
        });
}

struct SessionMemoryErasure {
    // Present together when resuming a previously registered operation.
    SessionId session;
    OperationId operation;
};
void forget_session_memory(kairo::Executor &executor, MiraRuntime &runtime,
                           InteractionCoordinator &coordinator, MemoryAgentService &memory,
                           const PrincipalContext &principal, SessionId session,
                           OperationId resume) {
    const bool resuming = !resume.is_nil();
    const MemoryScopeForgetRequest request{
        resuming ? resume : OperationId::generate(), MemoryScopeKind::Session, {}};
    const auto erase = [&](const OperationContext &context) {
        std::cout << "session-memory-erasure session=" << session.to_string()
                  << " operation=" << request.operation.to_string() << std::endl;
        const auto receipt =
            take(coordinator.submit_scope_forget_intent(principal, request, context),
                 "erase session memory");
        const auto &erasure = receipt.storage.erasure;
        std::cout << "status=" << erasure_status_name(erasure.status)
                  << " records=" << erasure.counts.records_removed
                  << " versions=" << erasure.counts.versions_removed << " conversation-index="
                  << (receipt.conversation_index_erased ? "erased" : "absent") << '\n';
        require(erasure.status == ErasureStatus::Complete, "session memory erasure is pending");
    };
    if (resuming) {
        const auto context = memory_management_context(session);
        executor.submit_auto([&] { erase(context); }).get();
    } else {
        manage_memory(executor, runtime, memory, principal, session,
                      memory_session_scope(principal, session), "Erase session memory", erase);
    }
}

void record_memory_use(InteractionCoordinator &coordinator, IMemory &store,
                       const PrincipalContext &principal, const ModelContextSnapshot &snapshot,
                       const ModelContextSnapshot &skill, const MemoryUseReceipt &receipt,
                       const OperationContext &context) {
    auto host = receipt;
    auto work = receipt;
    const auto includes = [](const ModelContextSnapshot &context_snapshot,
                             const MemoryUseReference &ref) {
        return std::ranges::any_of(context_snapshot.memory_candidates, [&](const auto &candidate) {
            return std::ranges::find(candidate.records, ref) != candidate.records.end();
        });
    };
    const auto host_supplied = [&](const MemoryUseReference &ref) {
        return includes(snapshot, ref) || includes(skill, ref);
    };
    std::erase_if(work.records, host_supplied);
    std::erase_if(host.records, [&](const auto &ref) { return !host_supplied(ref); });
    if (!work.records.empty()) {
        take(coordinator.record_admitted_memory_use(principal, work, context),
             "record work memory use");
        // These are the same two scopes the coordinator binds to a CLI work item.
        const auto user_scope = memory_user_scope(principal);
        const auto session_scope = memory_session_scope(principal, context.session);
        const auto user_digest = memory_erasure_scope_digest(user_scope);
        for (const auto &ref : work.records) {
            // The write above has already checked that the digest belongs to this work.
            const auto &scope = ref.scope_digest == user_digest ? user_scope : session_scope;
            const auto value =
                coordinator.read_memory_value(principal, scope, ref.record, ref.version, context);
            if (!value) {
                std::cerr << "memory-value read failed: " << value.error().safe_message << '\n';
                continue;
            }
            if (!value.value())
                continue;
            const auto &signals = *value.value();
            std::cerr << "memory-value record=" << ref.record.to_string()
                      << " version=" << ref.version << " use-count=" << signals.usage.use_count;
            if (signals.importance)
                std::cerr << " confirmed-importance=" << signals.importance->value;
            std::cerr << '\n';
        }
    }
    if (!host.records.empty())
        take(store.record_memory_use(
                 host, context, [&] { return !context.cancelled_or_expired(Timestamp::now()); }),
             "record host-supplied memory use");
}

void chat(kairo::Executor &executor, MiraRuntime &runtime, InteractionCoordinator &coordinator,
          MemoryAgentService &memory, SqliteConversationIndex &index, ModelGateway &gateway,
          const ModelProfile &profile, const PrincipalContext &principal,
          const std::shared_ptr<FileEventStore> &events, RuntimeId runtime_id,
          const std::optional<std::filesystem::path> &inspect_path, SpeakerPreferences &speaker,
          const AgentPersonaCatalog &personas, const std::optional<AgentPersonaKey> &persona_key,
          const std::shared_ptr<IEnvironment> &environment, const std::shared_ptr<IMemory> &store,
          SqliteGoalStore *goals) {
    const auto supply_memory = memory.context_supplier();
    std::vector<MemoryUseReceipt> memory_uses;
    // The host runs one loop at a time and drains all of its receipts before settlement.
    gateway.set_memory_use_sink([&](const MemoryUseReceipt &receipt) -> Result<void> {
        memory_uses.push_back(receipt);
        return {};
    });
    std::string message;
    while (std::getline(std::cin, message)) {
        if (message.empty())
            continue;
        InputEnvelope envelope;
        envelope.principal = principal;
        envelope.input_id = Id128::generate().to_string();
        envelope.content = message;
        envelope.requested_intent = RouteIntent::NewTask;
        const auto input = take(coordinator.submit_input(std::move(envelope)), "submit input");
        require(input.stage == InputStage::Routed && input.session_id && input.task_id,
                "input was not routed");
        const auto session = *input.session_id;
        const auto task = *input.task_id;
        const auto snapshot = take(runtime.task_snapshot(task), "read task");
        if (persona_key)
            gateway.set_persona_supplier(bind_persona(personas, *persona_key, runtime, snapshot));
        std::optional<EventId> file_observation;
        ConversationLoopConfig loop_config;
        loop_config.model_call_deadline = 60s;
        const bool relationship_enabled = !inspect_path && message.size() <= 4096;
        if (relationship_enabled)
            loop_config.system_prompt = memory_chat_social::conversation_prompt();
        ConversationLoop loop(gateway, loop_config);
        auto registry = std::make_shared<BuiltinToolRegistry>();
        std::optional<memory_chat_file::InspectionSkill> skill;
        ModelContextSnapshot skill_memory;
        if (inspect_path) {
            skill.emplace(executor, runtime, snapshot, environment, principal, events, runtime_id);
            skill_memory = take(
                executor.submit_auto([&] { return skill->initialize(*inspect_path, store); }).get(),
                "initialize file inspection skill");
            auto tool = skill->inspection_tool(file_observation);
            take(registry->register_tool(std::move(tool.spec), std::move(tool.handler)),
                 "register file inspection tool");
        }
        loop.set_tool_registry(registry);
        loop.set_event_store(events, runtime_id, session);
        take(coordinator.register_sink(task, std::make_shared<ConversationLoopInputSink>(loop)),
             "register conversation sink");
        (void)await_memory(coordinator, principal, task, MemoryAgentMode::Recall);
        auto context = make_control_context();
        context.task = task;
        context.session = session;
        context.task_epoch = snapshot.epoch;
        context.deadline = std::chrono::steady_clock::now() + 30s;
        const auto preference = extract_social_preference(message);
        bool retain_selected = false;
        std::optional<SocialPreferenceEvidence> inferred_preference;
        const bool interpret_preference = !preference && !inspect_path && message.size() <= 4096;
        if (preference) {
            auto tool = retain_preference(retain_selected);
            take(registry->register_tool(std::move(tool.spec), std::move(tool.handler)),
                 "register preference selection tool");
        } else if (interpret_preference) {
            auto tool = retain_social_preference(message, inferred_preference);
            take(registry->register_tool(std::move(tool.spec), std::move(tool.handler)),
                 "register social preference interpretation tool");
        }
        ModelContextSnapshot social;
        bool queried_relationship = false;
        bool queried_preference = false;
        std::optional<memory_chat_social::Selection> relationship;
        if (relationship_enabled) {
            for (auto tool : {speaker.recall_tool(social, queried_preference),
                              speaker.relationships.recall_tool(social, queried_relationship),
                              speaker.relationships.neighbor_tool(social, queried_relationship)})
                take(registry->register_tool(std::move(tool.spec), std::move(tool.handler)),
                     "register social memory lookup tool");
            auto tool = memory_chat_social::select(message, relationship);
            take(registry->register_tool(std::move(tool.spec), std::move(tool.handler)),
                 "register social relationship selection tool");
        }
        const GoalCommitmentBinding commitment_binding{runtime_id,
                                                       {principal.tenant_id, principal.user_id}};
        std::optional<memory_chat_commitment::Selection> commitment;
        std::vector<ContextItem> pending_goals;
        if (goals) {
            for (const bool recurring : {false, true}) {
                auto tool = memory_chat_commitment::select(commitment, recurring);
                take(registry->register_tool(std::move(tool.spec), std::move(tool.handler)),
                     "register commitment tool");
            }
            pending_goals = take(executor
                                     .submit_auto([&] {
                                         return memory_chat_commitment::recall(
                                             *goals, commitment_binding.owner);
                                     })
                                     .get(),
                                 "recall pending commitments");
        }
        auto history =
            executor
                .submit_auto([&] {
                    (void)advance_conversation(index, *events, principal, context);
                    return recall_conversation(index, *events, principal, session, message);
                })
                .get();
        gateway.set_context_supplier(
            [supply_memory, &social, history = std::move(history), skill_memory,
             pending_goals = std::move(pending_goals)](
                const ModelRequest &request,
                const OperationContext &operation) -> Result<ModelContextSnapshot> {
                auto supplied = supply_memory(request, operation);
                if (!supplied)
                    return supplied.error();
                auto &model_context = supplied.value();
                model_context.prepend_history = true;
                model_context.candidates.insert(model_context.candidates.end(), history.begin(),
                                                history.end());
                for (const ModelContextSnapshot *advisory :
                     {static_cast<const ModelContextSnapshot *>(&social), &skill_memory}) {
                    model_context.candidates.insert(model_context.candidates.end(),
                                                    advisory->candidates.begin(),
                                                    advisory->candidates.end());
                    model_context.memory_candidates.insert(model_context.memory_candidates.end(),
                                                           advisory->memory_candidates.begin(),
                                                           advisory->memory_candidates.end());
                }
                model_context.candidates.insert(model_context.candidates.end(),
                                                pending_goals.begin(), pending_goals.end());
                return supplied;
            });
        // Tool-backed turns may require a tool round followed by a separate reply.
        context.deadline = std::chrono::steady_clock::now() +
                           (inspect_path || preference || interpret_preference ? 90s : 30s);
        const AgentLoopSpec spec{task, session, snapshot.epoch, "Answer the user message.",
                                 profile.id};
        const auto outcome = [&] {
            try {
                auto result = executor.submit_auto([&] { return loop.run(spec, context); }).get();
                gateway.set_context_supplier(supply_memory);
                return result;
            } catch (...) {
                gateway.set_context_supplier(supply_memory);
                throw;
            }
        }();
        const auto result = take(std::move(outcome), "run conversation");
        const bool inspected = !inspect_path || file_observation.has_value();
        const auto terminal = result.outcome == ConversationOutcome::Answered && inspected
                                  ? TaskState::Completed
                                  : TaskState::Failed;
        if (terminal == TaskState::Completed) {
            std::cout << result.answer << '\n' << std::flush;
            take(coordinator.record_answer(input.input_id, "Conversation answered"),
                 "record answer");
        } else {
            if (!inspected)
                std::cerr << "file inspection did not produce a verified observation\n";
            std::cerr << "conversation " << conversation_outcome_name(result.outcome) << ": "
                      << result.safe_summary << '\n';
        }
        context.deadline = std::chrono::steady_clock::now() + 30s;
        gateway.set_persona_supplier({});
        for (const auto &receipt : memory_uses) {
            executor
                .submit_auto([&] {
                    record_memory_use(coordinator, *store, principal, social, skill_memory, receipt,
                                      context);
                })
                .get();
            for (const auto &ref : receipt.records)
                std::cerr << "memory-use request=" << receipt.request.to_string()
                          << " scope=" << ref.scope_digest.to_string()
                          << " record=" << ref.record.to_string() << " version=" << ref.version
                          << '\n';
        }
        memory_uses.clear();
        std::optional<SocialMessageEvidence> attributed_message;
        if (message.size() <= 4096) {
            auto attributed =
                executor
                    .submit_auto([&] {
                        return speaker.attribute_message(*events, runtime_id, context, message);
                    })
                    .get();
            if (!attributed)
                std::cerr << "social message attribution failed: "
                          << attributed.error().safe_message << '\n';
            else {
                attributed_message = std::move(attributed).value();
                std::cerr << "social-message event="
                          << attributed_message->message.event.to_string()
                          << " speaker=" << attributed_message->speaker.object.to_string() << '\n';
            }
        }
        const auto &selected_preference = retain_selected ? preference : inferred_preference;
        if (terminal == TaskState::Completed && selected_preference && attributed_message) {
            const auto retained =
                executor
                    .submit_auto([&] {
                        return speaker.retain(*events, attributed_message->message, context,
                                              *selected_preference, retain_selected);
                    })
                    .get();
            if (!retained)
                std::cerr << "social preference write failed: " << retained.error().safe_message
                          << '\n';
            else
                std::cerr << "social-preference field=" << selected_preference->field << " applied="
                          << retained.value().consolidation.recording_counts().applied
                          << " decision=agent\n";
        }
        if (terminal == TaskState::Completed && relationship && attributed_message) {
            const auto retained = executor
                                      .submit_auto([&] {
                                          return speaker.relationships.retain(
                                              *relationship, *attributed_message, *events, context);
                                      })
                                      .get();
            memory_chat_social::log_retention(retained);
        }
        take(coordinator.unregister_sink(task), "unregister conversation sink");
        settle_task(runtime, task, terminal);
        take(coordinator.record_settlement(input.input_id, terminal), "record settlement");
        if (goals && commitment && terminal == TaskState::Completed) {
            const auto recorded = executor
                                      .submit_auto([&] {
                                          return memory_chat_commitment::record(
                                              *goals, runtime, *events, commitment_binding,
                                              snapshot, result, *commitment, context);
                                      })
                                      .get();
            if (recorded)
                std::cerr << "commitment-record " << (commitment->interval ? "plan=" : "goal=")
                          << recorded.value().id.to_string()
                          << " source=" << recorded.value().source.to_string() << '\n';
            else
                std::cerr << "commitment-record rejected: " << recorded.error().safe_message
                          << '\n';
        }
        if (skill && terminal == TaskState::Completed) {
            std::cerr << "file-skill-run run=" << skill->run()->to_string() << '\n';
            if (skill->retain_selected()) {
                const auto report =
                    executor.submit_auto([&] { return skill->retain(context); }).get();
                if (report) {
                    const auto counts = report.value().consolidation.recording_counts();
                    std::cerr << "skill-memory record=" << report.value().record.to_string()
                              << " applied=" << counts.applied << '\n';
                } else {
                    std::cerr << "skill-memory: " << report.error().safe_message << '\n';
                }
            }
        }
        const auto recorded = await_memory(coordinator, principal, task, MemoryAgentMode::Record);
        context.deadline = std::chrono::steady_clock::now() + 30s;
        const auto indexed =
            executor
                .submit_auto(
                    [&] { return advance_conversation(index, *events, principal, context); })
                .get();
        std::cerr << "conversation-index session=" << session.to_string() << " through=" << indexed
                  << '\n';
        std::cerr << "memory-record session=" << session.to_string()
                  << " through=" << recorded.through_event_sequence
                  << " applied=" << recorded.recording_counts().applied << '\n';
        if (file_observation)
            std::cerr << "file-observation event=" << file_observation->to_string() << '\n';
        if (terminal != TaskState::Completed)
            throw std::runtime_error("conversation task failed");
        if (inspect_path)
            return;
    }
    if (inspect_path)
        throw std::runtime_error("provide one file inspection instruction on stdin");
}

void serve_commitments(kairo::Executor &executor, MiraRuntime &runtime,
                       InteractionCoordinator &coordinator, ModelGateway &gateway,
                       ModelProfileId profile, const PrincipalContext &principal,
                       const std::shared_ptr<IEventStore> &events, RuntimeId runtime_id,
                       SessionId session, const std::filesystem::path &root,
                       const std::shared_ptr<ICheckpointStore> &checkpoints,
                       const std::shared_ptr<IEnvironment> &environment) {
    const GoalOwner owner{principal.tenant_id, principal.user_id};
    auto goals = std::shared_ptr<SqliteGoalStore>{take(
        SqliteGoalStore::open_authorized(executor, {.path = root / "goals.db"},
                                         [owner](const GoalStoreAccess &access) {
                                             return memory_chat_dispatch::allowed(access, owner);
                                         }),
        "open commitment store")};
    CoordinatedGoalDispatchOptions options;
    options.scan_timeout = 60s;
    options.page_size = 1;
    options.dispatch_recurring = true;
    options.start_task = [&](std::string_view title, const OperationContext &operation) {
        return memory_chat_dispatch::execute(runtime, gateway, profile, events, runtime_id, title,
                                             operation);
    };
    const auto find_delivery = [events](const auto &, const GoalDispatchSubmission &submission,
                                        const OperationContext &) {
        return memory_chat_dispatch::find_delivery(*events, submission);
    };
    const auto verify_delivery = [](const auto &receipt, const EventEnvelope &event,
                                    const OperationContext &) {
        return memory_chat_dispatch::verify_delivery(receipt.key.operation, event);
    };
    options.find_completion_source = find_delivery;
    options.verify_completion_source = verify_delivery;
    options.find_occurrence_completion_source = find_delivery;
    options.verify_occurrence_completion_source = verify_delivery;
    auto recovery = std::make_shared<CoordinatedGoalAutomaticRecovery>();
    recovery->runtime = runtime_id;
    recovery->checkpoints = checkpoints;
    recovery->environment = environment;
    recovery->can_restart_evaluation = [events](const GoalDispatchReceipt &dispatch,
                                                const OperationContext &operation) {
        return memory_chat_dispatch::can_restart_evaluation(*events, dispatch, operation);
    };
    options.recover_interrupted = std::move(recovery);
    auto poller =
        take(start_coordinated_goal_dispatch(
                 executor, goals, owner, runtime, coordinator, session, events,
                 [&](const OperationContext &) -> Result<PrincipalContext> { return principal; },
                 std::move(options)),
             "start commitment dispatch");
    std::cerr << "commitment-dispatch ready session=" << session.to_string() << '\n';
    // The external owner keeps the process open until its caller closes stdin or sends a line.
    std::string shutdown;
    std::getline(std::cin, shutdown);
    const auto closed = poller->close();
    const auto status = poller->status();
    take(goals->close(), "close commitment store");
    take(closed, "close commitment dispatch");
    std::cerr << "commitment-dispatch submitted=" << status.submitted
              << " started=" << status.started << " fulfilled=" << status.fulfilled
              << " failures=" << status.failures << " continued=" << status.continued
              << " completed-occurrences=" << status.completed_occurrences << '\n';
    if (status.last_error)
        take(Result<void>{*status.last_error}, "commitment dispatch");
}

void run_dialog(kairo::Executor &executor, MiraRuntime &runtime,
                InteractionCoordinator &coordinator, MemoryAgentService &service,
                SqliteConversationIndex &index, const PrincipalContext &principal,
                const std::shared_ptr<FileEventStore> &events, RuntimeId runtime_id,
                const std::optional<std::filesystem::path> &inspect_path,
                SpeakerPreferences &speaker, const std::filesystem::path &root,
                const std::shared_ptr<IEnvironment> &environment,
                const std::shared_ptr<IMemory> &store,
                const std::shared_ptr<ICheckpointStore> &checkpoints,
                std::optional<SessionId> dispatch_session) {
    AgentPersonaCatalog personas;
    const auto persona_key = load_persona(personas, root, principal.tenant_id);
    auto profile = std::make_shared<ModelProfile>();
    profile->id = ModelProfileId::generate();
    profile->display_name = "Mira Memory Chat";
    profile->dialect = ProtocolDialect::OpenAIChatCompletionsV1;
    profile->endpoint_origin = setting("MIRA_MEMORY_ENDPOINT_ORIGIN");
    profile->api_prefix = setting("MIRA_MEMORY_API_PREFIX");
    if (profile->api_prefix.empty())
        profile->api_prefix = "/v1";
    profile->model_selector = setting("MIRA_MEMORY_MODEL");
    profile->credential = SecretRef{"memory-chat-key"};
    profile->capabilities.text = {true, CapabilityEvidence::Configured, "host configured"};
    profile->capabilities.function_tools = {true, CapabilityEvidence::Configured,
                                            "host configured"};
    profile->deadlines.first_byte = 60s;
    profile->default_data_policy.store = false;
    profile->max_redirects = 0;
    auto key = setting("MIRA_MEMORY_API_KEY");
    require(!profile->model_selector.empty() && !key.empty(),
            "set MIRA_MEMORY_MODEL and MIRA_MEMORY_API_KEY");
    std::shared_ptr<MbedTlsChannelFactory> tls;
    if (profile->endpoint_origin.starts_with("https://")) {
        const auto ca_file = setting("MIRA_MEMORY_CA_FILE");
        require(!ca_file.empty(), "set MIRA_MEMORY_CA_FILE to a CA bundle");
        tls = std::make_shared<MbedTlsChannelFactory>(ca_file);
        require(tls->initialize(), "initialize TLS");
    } else {
        // Local compatible services can use plain HTTP with a dummy credential.
        require(profile->endpoint_origin.starts_with("http://127.0.0.1:") && key == "local",
                "use an HTTPS endpoint or a loopback HTTP endpoint with the dummy key 'local'");
        profile->allow_private_endpoint = true;
    }
    take(profile->validate(), "validate model profile");
    auto secrets = std::make_shared<ChatSecret>(std::move(key));
    auto transport = std::make_shared<SocketHttpTransport>(executor, secrets, tls);
    require(transport->start(), "start model transport");
    auto provider = std::make_shared<OpenAiCompatibleProvider>(profile, transport, nullptr);
    ModelRouter router;
    router.register_profile(profile);
    ModelGatewayConfig gateway_config;
    const auto offset = setting("MIRA_MEMORY_TIME_OFFSET_MINUTES");
    if (!offset.empty()) {
        int minutes = 0;
        const auto parsed = std::from_chars(offset.data(), offset.data() + offset.size(), minutes);
        require(parsed.ec == std::errc{} && parsed.ptr == offset.data() + offset.size() &&
                    minutes >= -1440 && minutes <= 1440,
                "MIRA_MEMORY_TIME_OFFSET_MINUTES must be a signed UTC offset in minutes");
        gateway_config.context_admission.time_offset = std::chrono::minutes{minutes};
    }
    ModelGateway gateway(executor, router, nullptr, PriceTable{}, gateway_config);
    gateway.register_provider(provider);
    if (dispatch_session) {
        if (persona_key)
            gateway.set_persona_supplier(bind_persona(personas, *persona_key, runtime));
        return serve_commitments(executor, runtime, coordinator, gateway, profile->id, principal,
                                 events, runtime_id, *dispatch_session, root, checkpoints,
                                 environment);
    }
    std::unique_ptr<SqliteGoalStore> goals;
    if (!inspect_path) {
        const GoalOwner owner{principal.tenant_id, principal.user_id};
        goals = take(SqliteGoalStore::open_authorized(
                         executor, {.path = root / "goals.db"},
                         [owner](const GoalStoreAccess &access) {
                             return access.owner == owner &&
                                    (access.operation == GoalStoreOperation::Create ||
                                     access.operation == GoalStoreOperation::List);
                         }),
                     "open commitment store");
    }
    chat(executor, runtime, coordinator, service, index, gateway, *profile, principal, events,
         runtime_id, inspect_path, speaker, personas, persona_key, environment, store, goals.get());
    if (goals)
        take(goals->close(), "close commitment store");
}

void run(kairo::Executor &executor, const std::filesystem::path &root, bool start_new,
         const std::optional<std::string> &forget_key,
         const std::optional<SessionMemoryErasure> &forget_session,
         const std::optional<std::filesystem::path> &inspect_path, bool dispatch_due) {
    const auto principal = local_principal(root);
    const auto runtime_id = RuntimeId::generate();
    auto events = std::make_shared<FileEventStore>(root / "events");
    require(take(events->recover({}), "recover events").status == RecoveryStatus::Clean,
            "event store recovery requires attention");
    SqliteMemoryStoreOptions options;
    options.path = root / "memory.db";
    auto memory = std::shared_ptr<SqliteMemoryStore>{
        take(SqliteMemoryStore::open(executor, options), "open memory database")};
    SqliteSocialDirectoryOptions social_options;
    social_options.path = root / "social.db";
    auto directory = take(SqliteSocialDirectory::open(executor, social_options, memory),
                          "open social directory");
    SpeakerPreferences speaker(*directory, *memory, principal);
    auto checkpoints = std::shared_ptr<SqliteCheckpointStore>{
        take(SqliteCheckpointStore::open(executor, {.path = root / "checkpoints.db"}),
             "open checkpoints")};
    SqliteConversationIndexOptions index_options;
    index_options.path = root / "conversation.db";
    auto index = std::shared_ptr<SqliteConversationIndex>{
        take(SqliteConversationIndex::open(executor, index_options), "open conversation index")};
    MemoryAgentConfig memory_config;
    memory_config.conversation_index = index;
    memory_config.durable_record_pages = true;
    memory_config.recall_groups = {
        {{MemoryKind::Episode}, 4, 4096},
        {{MemoryKind::EnvironmentFact}, 4, 4096},
    };
    memory_config.artifacts = std::make_shared<FileArtifactStore>(root / "artifacts");
    auto service = std::make_shared<MemoryAgentService>(executor, memory, events, runtime_id,
                                                        MemoryAgentProcessor{}, memory_config);
    MiraRuntime runtime;
    take(runtime.initialize(), "initialize runtime");
    InteractionCoordinator coordinator({}, runtime, executor);
    coordinator.set_event_store(events, runtime_id);
    coordinator.set_recovery_stores(memory_config.artifacts, checkpoints);
    std::exception_ptr error;
    try {
        take(coordinator.set_memory_service(service), "bind memory service");
        const bool resume_erasure = forget_session && !forget_session->operation.is_nil();
        const auto session =
            resume_erasure ? forget_session->session
            : dispatch_due ? SessionId::generate()
                           : active_session(root, principal, start_new, forget_session.has_value());
        std::shared_ptr<IEnvironment> environment;
        if (!resume_erasure) {
            environment = std::make_shared<adapters::simulator::SimulatorEnvironment>();
            const auto opened = take(
                runtime.open_session(environment, {.principal = principal, .stable_id = session}),
                "open conversation session");
            require(take(opened.command.outcome(10s), "wait for session").status ==
                        SettlementStatus::Applied,
                    "runtime did not open the conversation session");
            coordinator.set_new_task_session_provider(
                [session](const PrincipalContext &) { return std::optional{session}; });
        }
        take(coordinator.initialize(), "initialize coordinator");
        if (forget_session)
            forget_session_memory(executor, runtime, coordinator, *service, principal, session,
                                  forget_session->operation);
        else if (forget_key) {
            if (const auto field = social_preference_field(*forget_key))
                executor.submit_auto([&] { speaker.erase_field(*field); }).get();
            forget_preference(executor, runtime, coordinator, *service, principal, session,
                              *forget_key);
        } else
            run_dialog(executor, runtime, coordinator, *service, *index, principal, events,
                       runtime_id, inspect_path, speaker, root, environment, memory, checkpoints,
                       dispatch_due ? std::optional{session} : std::nullopt);
    } catch (...) {
        error = std::current_exception();
    }
    const auto closed_coordinator = coordinator.close();
    const auto closed_service = service->close();
    const auto shutdown = runtime.request_shutdown();
    const bool shutdown_settled = shutdown && shutdown.value().outcome(10s);
    const auto finished = runtime.finish_shutdown();
    const auto closed_index = index->close();
    const auto closed_checkpoints = checkpoints->close();
    const auto closed_social = directory->close();
    const auto closed_memory = memory->close();
    take(closed_coordinator, "close coordinator");
    take(closed_service, "close memory agent");
    require(shutdown_settled && finished.clean, "runtime shutdown did not finish");
    take(closed_index, "close conversation index");
    take(closed_checkpoints, "close checkpoint database");
    take(closed_social, "close social directory");
    take(closed_memory, "close memory database");
    if (error)
        std::rethrow_exception(error);
}
} // namespace

int main(int argc, char **argv) {
    const bool start_new = argc == 3 && std::string_view(argv[2]) == "--new-session";
    const bool dispatch_due = argc == 3 && std::string_view(argv[2]) == "--serve-commitments";
    std::optional<std::string> forget_key;
    if (argc == 4 && std::string_view(argv[2]) == "--forget-preference" && argv[3][0] != '\0')
        forget_key = argv[3];
    std::optional<std::filesystem::path> inspect_path;
    if (argc == 4 && std::string_view(argv[2]) == "--inspect-file" && argv[3][0] != '\0')
        inspect_path = argv[3];
    std::optional<SessionMemoryErasure> forget_session;
    if ((argc == 3 || argc == 5) && std::string_view(argv[2]) == "--forget-session-memory") {
        if (argc == 3) {
            forget_session.emplace();
        } else {
            const auto session = SessionId::parse(argv[3]);
            const auto operation = OperationId::parse(argv[4]);
            if (session && !session->is_nil() && operation && !operation->is_nil())
                forget_session = SessionMemoryErasure{*session, *operation};
        }
    }
    if (argc != 2 && !start_new && !forget_key && !forget_session && !inspect_path &&
        !dispatch_due) {
        std::cerr << "Usage: mira_memory_chat PRIVATE_DATA_DIRECTORY "
                     "[--new-session | --serve-commitments | --forget-preference KEY | "
                     "--inspect-file PATH | "
                     "--forget-session-memory [SESSION OPERATION]]\n";
        return 2;
    }
    kairo::Executor executor;
    kairo::ExecutorConfig config;
    config.min_threads = 4;
    config.max_threads = 4;
    if (!executor.initialize(config))
        return 1;
    int code = 0;
    try {
        const std::filesystem::path root(argv[1]);
        require(std::filesystem::is_directory(root), "create a private data directory first");
        run(executor, root, start_new, forget_key, forget_session, inspect_path, dispatch_due);
    } catch (const std::exception &error) {
        std::cerr << "memory chat: " << error.what() << '\n';
        code = 1;
    }
    (void)executor.shutdown(true);
    return code;
}

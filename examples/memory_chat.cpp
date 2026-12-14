#include "memory_chat_skill.hpp"
#include "memory_use_handoff.hpp"

#include <mira/adapters/net/mbedtls_tls.hpp>
#include <mira/adapters/net/socket_transport.hpp>
#include <mira/adapters/simulator/simulator_environment.hpp>
#include <mira/agent_persona.hpp>
#include <mira/conversation_log.hpp>
#include <mira/interaction_coordinator.hpp>
#include <mira/managed_conversation.hpp>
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

std::optional<AgentPersonaConfiguration> load_persona(const std::filesystem::path &root) {
    const auto path = root / "agent-persona.json";
    if (!std::filesystem::exists(path))
        return std::nullopt;
    std::ifstream input(path, std::ios::binary);
    require(input.is_open(), "cannot open agent persona");
    return take(read_agent_persona_config(input), "read agent persona");
}

AgentPersonaSupplier bind_persona(const AgentPersonaCatalog &personas, AgentPersonaKey key,
                                  MiraRuntime &runtime) {
    return [&personas, key, &runtime](
               const OperationContext &operation) -> Result<std::optional<AgentPersonaBinding>> {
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

void erase_social_preference(SqliteSocialDirectory &directory, SqliteMemoryStore &store,
                             const PrincipalContext &speaker, const std::string &reporter,
                             std::string_view field) {
    const SocialEnvironmentKey environment{speaker.tenant_id, speaker.host_id.value};
    const SocialAccountKey account{reporter == "local" ? "local-cli" : "local-cli." + reporter,
                                   speaker.user_id.value};
    for (;;) {
        const auto recalled =
            take(directory.recall_account_attribute(environment, account, std::string(field), 64),
                 "recall speaker preference");
        if (!recalled || recalled->assertions.records.empty())
            return;
        for (const auto &record : recalled->assertions.records) {
            const auto receipt = take(store.erase_record({OperationId::generate(), record.scope,
                                                          record.id, record.version}),
                                      "erase social preference");
            require(receipt.erasure.status == ErasureStatus::Complete,
                    "social preference erasure is pending");
            std::cout << "social-preference-erasure field=" << field
                      << " record=" << record.id.to_string() << " status=Complete\n";
        }
    }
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
                       const PrincipalContext &principal, const ModelContextSnapshot &skill,
                       const MemoryUseReceipt &receipt, const OperationContext &context) {
    auto host = receipt;
    auto work = receipt;
    const auto includes = [](const ModelContextSnapshot &context_snapshot,
                             const MemoryUseReference &ref) {
        return std::ranges::any_of(context_snapshot.memory_candidates, [&](const auto &candidate) {
            return std::ranges::find(candidate.records, ref) != candidate.records.end();
        });
    };
    const auto host_supplied = [&](const MemoryUseReference &ref) { return includes(skill, ref); };
    std::erase_if(work.records, host_supplied);
    std::erase_if(host.records, [&](const auto &ref) { return !host_supplied(ref); });
    if (!work.records.empty())
        take(coordinator.record_admitted_memory_use(principal, work, context),
             "record work memory use");
    if (!host.records.empty())
        take(store.record_memory_use(
                 host, context, [&] { return !context.cancelled_or_expired(Timestamp::now()); }),
             "record host-supplied memory use");
}

void inspect_file(kairo::Executor &executor, MiraRuntime &runtime,
                  InteractionCoordinator &coordinator, MemoryAgentService &memory,
                  ModelGateway &gateway, const ModelProfile &profile,
                  const PrincipalContext &principal, const std::shared_ptr<FileEventStore> &events,
                  RuntimeId runtime_id, const std::filesystem::path &inspect_path,
                  const std::shared_ptr<IEnvironment> &environment,
                  const std::shared_ptr<IMemory> &store) {
    const auto supply_memory = memory.context_supplier();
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
        std::optional<EventId> file_observation;
        ConversationLoopConfig loop_config;
        loop_config.model_call_deadline = 60s;
        ConversationLoop loop(gateway, loop_config);
        auto registry = std::make_shared<BuiltinToolRegistry>();
        memory_chat_file::InspectionSkill skill(executor, runtime, snapshot, environment, principal,
                                                events, runtime_id);
        const auto skill_memory =
            take(executor.submit_auto([&] { return skill.initialize(inspect_path, store); }).get(),
                 "initialize file inspection skill");
        auto tool = skill.inspection_tool(file_observation);
        take(registry->register_tool(std::move(tool.spec), std::move(tool.handler)),
             "register file inspection tool");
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
        gateway.set_context_supplier(
            [supply_memory,
             &skill_memory](const ModelRequest &request,
                            const OperationContext &operation) -> Result<ModelContextSnapshot> {
                auto supplied = supply_memory(request, operation);
                if (!supplied)
                    return supplied.error();
                auto &model = supplied.value();
                model.candidates.insert(model.candidates.end(), skill_memory.candidates.begin(),
                                        skill_memory.candidates.end());
                model.memory_candidates.insert(model.memory_candidates.end(),
                                               skill_memory.memory_candidates.begin(),
                                               skill_memory.memory_candidates.end());
                return supplied;
            });
        context.deadline = std::chrono::steady_clock::now() + 90s;
        const AgentLoopSpec spec{task, session, snapshot.epoch, "Answer the user message.",
                                 profile.id};
        auto [outcome,
              memory_uses] = example::collect_memory_use(gateway, loop_config.max_turns, [&] {
            try {
                auto result = executor.submit_auto([&] { return loop.run(spec, context); }).get();
                gateway.set_context_supplier(supply_memory);
                return result;
            } catch (...) {
                gateway.set_context_supplier(supply_memory);
                throw;
            }
        });
        const auto result = take(std::move(outcome), "run conversation");
        const bool inspected = file_observation.has_value();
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
        if (!memory_uses.empty()) {
            executor
                .submit_auto([&] {
                    for (const auto &receipt : memory_uses) {
                        record_memory_use(coordinator, *store, principal, skill_memory, receipt,
                                          context);
                        for (const auto &ref : receipt.records)
                            std::cerr << "memory-use request=" << receipt.request.to_string()
                                      << " scope=" << ref.scope_digest.to_string()
                                      << " record=" << ref.record.to_string()
                                      << " version=" << ref.version << '\n';
                    }
                })
                .get();
        }
        take(coordinator.unregister_sink(task), "unregister conversation sink");
        settle_task(runtime, task, terminal);
        take(coordinator.record_settlement(input.input_id, terminal), "record settlement");
        if (terminal == TaskState::Completed) {
            std::cerr << "file-skill-run run=" << skill.run()->to_string() << '\n';
            if (skill.retain_selected()) {
                const auto report =
                    executor.submit_auto([&] { return skill.retain(context); }).get();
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
        std::cerr << "memory-record session=" << session.to_string()
                  << " through=" << recorded.through_event_sequence
                  << " applied=" << recorded.recording_counts().applied << '\n';
        if (file_observation)
            std::cerr << "file-observation event=" << file_observation->to_string() << '\n';
        if (terminal != TaskState::Completed)
            throw std::runtime_error("conversation task failed");
        return;
    }
    throw std::runtime_error("provide one file inspection instruction on stdin");
}

std::chrono::minutes load_time_offset() {
    const auto offset = setting("MIRA_MEMORY_TIME_OFFSET_MINUTES");
    if (!offset.empty()) {
        int minutes = 0;
        const auto parsed = std::from_chars(offset.data(), offset.data() + offset.size(), minutes);
        require(parsed.ec == std::errc{} && parsed.ptr == offset.data() + offset.size() &&
                    minutes >= -1440 && minutes <= 1440,
                "MIRA_MEMORY_TIME_OFFSET_MINUTES must be a signed UTC offset in minutes");
        return std::chrono::minutes{minutes};
    }
    return {};
}

void managed_text(ManagedConversation &conversation, const PrincipalContext &principal,
                  bool uses_message_ids) {
    std::string line;
    while (std::getline(std::cin, line)) {
        if (!uses_message_ids && line.empty())
            continue;
        const auto separator = uses_message_ids ? line.find('\t') : std::string::npos;
        if (uses_message_ids && separator == std::string::npos) {
            std::cerr << "expected MESSAGE_ID followed by a tab and the message\n";
            continue;
        }
        const auto result = conversation.receive(
            {principal,
             uses_message_ids ? line.substr(0, separator) : Id128::generate().to_string(),
             "terminal", "stdout", uses_message_ids ? line.substr(separator + 1) : line},
            make_control_context());
        if (!result) {
            if (!uses_message_ids)
                take(Result<void>{result.error()}, "run conversation");
            std::cerr << result.error().safe_message;
            if (result.error().operation_id)
                std::cerr << " delivery=" << result.error().operation_id->to_string();
            std::cerr << '\n';
            continue;
        }
        const auto &receipt = result.value();
        if (receipt.needs_reconciliation || receipt.delivery == ReplyDelivery::Uncertain)
            std::cerr << "reconcile " << receipt.delivery_id.to_string() << '\n';
        else if (receipt.delivery == ReplyDelivery::NotSent)
            std::cerr << "reply not sent\n";
        if (receipt.memory_error)
            std::cerr << "memory record: " << receipt.memory_error->safe_message << '\n';
        for (const auto &diagnostic : receipt.diagnostics)
            std::cerr << diagnostic << '\n';
    }
}

struct ChatModel final {
    std::shared_ptr<const ModelProfile> profile;
    std::shared_ptr<SocketHttpTransport> transport;

    std::shared_ptr<IModelProvider> provider() const {
        return std::make_shared<OpenAiCompatibleProvider>(profile, transport, nullptr);
    }
};

ChatModel connect_model(kairo::Executor &executor) {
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
    return {std::move(profile), std::move(transport)};
}

void run_managed_dialog(kairo::Executor &executor, const std::filesystem::path &root,
                        const PrincipalContext &principal, SessionId session, std::string reporter,
                        std::chrono::minutes time_offset, bool dispatch_due,
                        bool use_managed_text) {
    auto persona = load_persona(root);
    const auto model = connect_model(executor);
    const ConversationRoute route{principal, "terminal", "stdout"};
    const auto authorize = [&route](const ConversationRoute &candidate) {
        return candidate.principal.tenant_id == route.principal.tenant_id &&
               candidate.principal.user_id == route.principal.user_id &&
               candidate.principal.host_id == route.principal.host_id &&
               candidate.principal.identity_version == route.principal.identity_version &&
               candidate.channel == route.channel && candidate.destination == route.destination;
    };
    auto conversation =
        take(ManagedConversation::open(
                 {.executor = executor,
                  .data_directory = root,
                  .agent_id = principal.user_id.value,
                  .route = route,
                  .session = session,
                  .environment = std::make_shared<adapters::simulator::SimulatorEnvironment>(),
                  .create_model = [&model]() -> Result<std::shared_ptr<IModelProvider>> {
                      return model.provider();
                  },
                  .reporter = std::move(reporter),
                  .time_offset = time_offset,
                  .persona = std::move(persona),
                  .dispatch_due = use_managed_text || dispatch_due},
                 {authorize,
                  [&](const ConversationRoute &destination, const ConversationReply &reply,
                      const OperationContext &context) {
                      if (context.cancelled_or_expired(Timestamp::now()) || !authorize(destination))
                          return ReplyDelivery::NotSent;
                      if (reply.kind == ConversationOutputKind::FollowUp) {
                          const auto line = to_json_string(
                              JsonValue::Object{{"operation", context.operation.to_string()},
                                                {"session", context.session.to_string()},
                                                {"task", context.task.to_string()},
                                                {"message", std::string(reply.text)}});
                          std::cout << line << '\n' << std::flush;
                      } else {
                          std::cout << reply.text << '\n' << std::flush;
                      }
                      return std::cout ? ReplyDelivery::Delivered : ReplyDelivery::Uncertain;
                  }}),
             "start managed conversation");
    if (use_managed_text || dispatch_due)
        std::cerr << "commitment-dispatch ready session=" << session.to_string() << '\n';
    if (!dispatch_due) {
        managed_text(*conversation, principal, use_managed_text);
    } else {
        std::string shutdown;
        std::getline(std::cin, shutdown);
    }
    const auto status = take(conversation->close(), "close managed conversation");
    if (use_managed_text || dispatch_due)
        std::cerr << "commitment-dispatch submitted=" << status.submitted
                  << " started=" << status.started << " fulfilled=" << status.fulfilled
                  << " failures=" << status.failures << " continued=" << status.continued
                  << " completed-occurrences=" << status.completed_occurrences
                  << " declined=" << status.declined << '\n';
}

void run_inspection(kairo::Executor &executor, MiraRuntime &runtime,
                    InteractionCoordinator &coordinator, MemoryAgentService &service,
                    const PrincipalContext &principal,
                    const std::shared_ptr<FileEventStore> &events, RuntimeId runtime_id,
                    const std::filesystem::path &inspect_path, const std::filesystem::path &root,
                    const std::shared_ptr<IEnvironment> &environment,
                    const std::shared_ptr<IMemory> &store, std::chrono::minutes time_offset) {
    auto persona = load_persona(root);
    const auto model = connect_model(executor);
    ModelRouter router;
    router.register_profile(model.profile);
    ModelGatewayConfig gateway_config;
    gateway_config.context_admission.time_offset = time_offset;
    ModelGateway gateway(executor, router, nullptr, PriceTable{}, gateway_config);
    gateway.register_provider(model.provider());
    AgentPersonaCatalog personas;
    if (persona) {
        const AgentPersonaKey key{principal.tenant_id, persona->agent};
        take(personas.activate(key, std::move(persona->revision)), "activate agent persona");
        gateway.set_persona_supplier(bind_persona(personas, key, runtime));
    }
    inspect_file(executor, runtime, coordinator, service, gateway, *model.profile, principal,
                 events, runtime_id, inspect_path, environment, store);
}

void run(kairo::Executor &executor, const std::filesystem::path &root, bool start_new,
         const std::optional<std::string> &forget_key,
         const std::optional<SessionMemoryErasure> &forget_session,
         const std::optional<std::filesystem::path> &inspect_path, bool dispatch_due,
         bool use_managed_text) {
    const auto time_offset = load_time_offset();
    const auto principal = local_principal(root);
    auto reporter = setting("MIRA_MEMORY_SPEAKER");
    if (reporter.empty())
        reporter = "local";
    require(reporter.size() <= 32 && std::ranges::all_of(reporter,
                                                         [](char c) {
                                                             return (c >= 'a' && c <= 'z') ||
                                                                    (c >= '0' && c <= '9') ||
                                                                    c == '_' || c == '-';
                                                         }),
            "invalid MIRA_MEMORY_SPEAKER");
    if (!inspect_path && !forget_key && !forget_session) {
        const auto session = dispatch_due ? SessionId::generate()
                                          : active_session(root, principal, start_new, false);
        run_managed_dialog(executor, root, principal, session, std::move(reporter), time_offset,
                           dispatch_due, use_managed_text);
        return;
    }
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
                executor
                    .submit_auto([&] {
                        erase_social_preference(*directory, *memory, principal, reporter, *field);
                    })
                    .get();
            forget_preference(executor, runtime, coordinator, *service, principal, session,
                              *forget_key);
        } else
            run_inspection(executor, runtime, coordinator, *service, principal, events, runtime_id,
                           *inspect_path, root, environment, memory, time_offset);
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
    const bool use_managed_text = argc == 3 && std::string_view(argv[2]) == "--managed-text";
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
        !dispatch_due && !use_managed_text) {
        std::cerr
            << "Usage: mira_memory_chat PRIVATE_DATA_DIRECTORY "
               "[--new-session | --managed-text | --serve-commitments | --forget-preference KEY | "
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
        run(executor, root, start_new, forget_key, forget_session, inspect_path, dispatch_due,
            use_managed_text);
    } catch (const std::exception &error) {
        std::cerr << "memory chat: " << error.what() << '\n';
        code = 1;
    }
    (void)executor.shutdown(true);
    return code;
}

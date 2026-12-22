#include "host_tool_fixture.hpp"
#include "m28/m28_support.hpp"
#include "m30/m30_support.hpp"
#include "mcp_fixture.hpp"
#include "signed_listing.hpp"
#include "support/conversation_loop_support.hpp"
#include "support/harness_support.hpp"
#include "support/m3_support.hpp"
#include "support/test.hpp"

#include <mira/adapters/net/mcp_http_session.hpp>
#include <mira/adapters/net/openssl_module_verifier.hpp>
#include <mira/adapters/net/socket_transport.hpp>
#include <mira/social_identity.hpp>
#include <mira/sqlite_social_directory.hpp>
#include <mira/turn_engine.hpp>

#include <algorithm>
#include <atomic>
#include <kairo/comm.hpp>
#include <mutex>

namespace {
using namespace mira;
using namespace mira::testing;

struct Trial {
    std::atomic_bool granted{true};
    int calls = 0;
    int rounds = 0;
    int checked_results = 0;
    bool native_only = false;
};

class SocialProvider final : public IModelProvider {
  public:
    explicit SocialProvider(std::shared_ptr<const ModelProfile> profile, bool recall = false)
        : profile_(std::move(profile)), recall_(recall) {}

    const ModelProfile &profile() const override { return *profile_; }

    Result<ModelResponse> infer(const ModelRequest &request, const OperationContext &context,
                                const ProviderInferOptions &) override {
        if (context.cancelled())
            return make_model_error(ModelDomainCode::ModelCancelled, "social provider cancelled",
                                    false, request.operation_id);
        const auto retain = std::ranges::find(
            request.tools, recall_ ? "recall_social_preference" : "retain_social_preference",
            &ExposedToolSpec::wire_name);
        ModelResponse response;
        if (calls_++ == 0) {
            if (retain == request.tools.end())
                throw std::runtime_error("missing social retention tool");
            BuiltinToolSpec spec;
            spec.tool_id = retain->tool_id;
            spec.wire_name = retain->wire_name;
            response = tool_call_response(
                spec,
                recall_ ? R"({"field":"preferred_reply_style"})"
                        : R"({"field":"preferred_reply_style","quote":"请用中文回复"})",
                "social-retain");
        } else {
            response = text_response("已记住");
        }
        response.request_id = request.request_id;
        response.operation_id = request.operation_id;
        response.profile_id = request.profile_id;
        return response;
    }

  private:
    std::shared_ptr<const ModelProfile> profile_;
    bool recall_;
    std::size_t calls_ = 0;
};

class Provider final : public IModelProvider {
  public:
    Provider(std::shared_ptr<const ModelProfile> profile, Trial &trial)
        : profile_(std::move(profile)), trial_(trial) {}
    const ModelProfile &profile() const override { return *profile_; }
    Result<ModelResponse> infer(const ModelRequest &request, const OperationContext &context,
                                const ProviderInferOptions &options) override {
        const auto read =
            std::ranges::find(request.tools, "read_status", &ExposedToolSpec::wire_name);
        const auto decide =
            std::ranges::find(request.tools, "decide_follow_up", &ExposedToolSpec::wire_name);
        const auto remote =
            std::ranges::find(request.tools, "remote_read", &ExposedToolSpec::wire_name);
        if ((remote == request.tools.end()) != trial_.native_only)
            throw std::runtime_error("missing MCP tool");
        if (decide == request.tools.end())
            throw std::runtime_error("missing managed tool");
        auto response = text_response("status-answer-425");
        const int round = ++trial_.rounds;
        if (round == 3 || round == 5) {
            bool heard = false, narrated = false;
            for (const auto &item : request.input)
                for (const auto &part : item.content)
                    if (const auto *text = std::get_if<TextPart>(&part)) {
                        if (text->text.find("tool call read_status") != std::string::npos)
                            throw std::runtime_error("historical tool arguments in prompt");
                        heard |= text->text.find("status-answer-425") != std::string::npos;
                        narrated |=
                            text->text.find("tool call is a phrase-426") != std::string::npos;
                    }
            if (!heard || !narrated)
                throw std::runtime_error("missing prior answer");
        }
        if (round == 5) {
            BuiltinToolSpec spec;
            spec.tool_id = remote->tool_id;
            spec.wire_name = remote->wire_name;
            response = tool_call_response(spec, "{}", "remote-1");
        } else if (round == 1 || round == 3) {
            if (read == request.tools.end())
                throw std::runtime_error("missing desktop tool");
            BuiltinToolSpec spec;
            spec.tool_id = read->tool_id;
            spec.wire_name = read->wire_name;
            response = tool_call_response(spec, "{}");
            if (round == 1) {
                auto narration = text_response("tool call is a phrase-426");
                response.output.insert(response.output.begin(),
                                       std::move(narration.output.front()));
            }
            if (round == 3)
                trial_.granted = false;
        } else {
            if ((read != request.tools.end()) != trial_.granted.load())
                throw std::runtime_error("stale grant");
            for (const auto &item : request.input) {
                for (const auto &part : item.content) {
                    if (const auto *result = std::get_if<ToolResultPart>(&part)) {
                        if ((round == 2 && !result->failed && result->result.find("ready")) ||
                            (round == 4 && result->failed) ||
                            (round == 6 && !result->failed && result->result.find("remote")))
                            ++trial_.checked_results;
                    }
                }
            }
        }
        return RecordingProvider(profile_, std::vector{std::move(response)})
            .infer(request, context, options);
    }

  private:
    std::shared_ptr<const ModelProfile> profile_;
    Trial &trial_;
};
int embedded_memory(std::size_t slots, bool segmented) {
    ModelGatewayConfig gateway;
    gateway.context_admission.max_candidate_items = slots;
    ConversationFixture fixture(ProtocolDialect::OpenAIResponsesV1, gateway);
    fixture.profile_->capabilities.limits.max_context_tokens = 32000;
    if (segmented)
        fixture.use_provider(std::vector<ModelResponse>(24, text_response("notes")));
    else
        fixture.use_provider({tool_call_response(fixture.echo_spec_, R"({"message":"current"})"),
                              text_response("done")});
    fixture.admission_->activate(fixture.spec_.task_id, fixture.spec_.task_epoch);
    MemoryAgentFixture store;
    store.start();
    auto binding = store.binding();
    binding.work = fixture.spec_;
    binding.scopes = {memory_user_scope(store.principal)};
    MIRA_CHECK(store.service->bind(binding));
    MIRA_CHECK(approve_preference(*store.memory, binding.scopes.front(), "volume=memory-only"));
    auto context = memory_context(binding.work);
    MemoryAgentRequest query;
    query.task = context.task;
    query.query = "volume";
    auto recall = store.service->submit(query, context);
    MIRA_CHECK(recall && recall.value().result.wait_for(3s) == std::future_status::ready);
    MIRA_CHECK(recall.value().result.get());
    const SettledConversationTurn pair{
        1, "volume earlier-question", "earlier-answer", {}, EventId::generate()};
    ManagedTurnExecution turn{fixture.spec_,         {},
                              fixture.events_,       fixture.runtime_,
                              SessionId::generate(), fixture.registry_};
    turn.memory = store.service.get();
    turn.settled_history = std::span{&pair, 1};
    turn.config.limit_mode = ConversationLimitMode::Continuous;
    turn.config.max_output_tokens_per_turn = 512;
    turn.tool_experience = [](EventId) {
        return ConversationToolExperience{ConversationOutcome::Answered, 2};
    };
    std::vector<MemoryUseReceipt> uses;
    fixture.gateway_->set_memory_use_sink([&](const auto &use) -> Result<void> {
        uses.push_back(use);
        return {};
    });
    const auto run = [&] {
        return fixture.executor_
            .submit_auto([&] {
                return TurnEngine::execute_turn(*fixture.gateway_, turn,
                                                segmented ? std::string(200000, 'x') : "volume",
                                                context);
            })
            .get();
    };
    const auto result = run();
    MIRA_CHECK(result && result.value().outcome == ConversationOutcome::Answered);
    const auto count = fixture.provider_->requests().size();
    MIRA_CHECK(segmented ? count > 2 : count == 2);
    MIRA_CHECK(fixture.seen_arguments().size() == (segmented ? 0U : 1U));
    for (std::size_t i = 0; i < count; ++i) {
        const auto text = fixture.provider_->request_text(i);
        const bool final = !segmented || i + 1 == count;
        const bool history = final && slots >= 3;
        MIRA_CHECK((text.find("memory-only") != std::string::npos) == final);
        MIRA_CHECK((text.find("earlier-question") != std::string::npos) == history);
        MIRA_CHECK((text.find("earlier-answer") != std::string::npos) == history);
        MIRA_CHECK((text.find("Recorded tool calls: 2") != std::string::npos) == history);
    }
    const auto receipts = segmented ? 1U : 2U;
    MIRA_CHECK(uses.size() == receipts && uses.front().records.size() == 1);
    MIRA_CHECK(!fixture.gateway_->has_context_supplier());
    MIRA_CHECK(store.service->revoke(context.task));
    const auto revoked = run();
    MIRA_CHECK(!revoked || revoked.value().outcome != ConversationOutcome::Answered);
    MIRA_CHECK(fixture.provider_->requests().size() == count && uses.size() == receipts);
    MIRA_CHECK(!fixture.gateway_->has_context_supplier());
    return 0;
}

int embedded_turn() {
    ConversationFixture fixture;
    fixture.use_provider({text_response("done")});
    auto ctx = conversation_context();
    ctx.task = fixture.spec_.task_id;
    ctx.session = fixture.spec_.session_id;
    ctx.task_epoch = fixture.spec_.task_epoch;
    fixture.admission_->activate(ctx.task, ctx.task_epoch);
    auto allow = [](auto, const auto &, const auto *) { return true; };
    const auto read = [](const auto &, const auto &) -> Result<JsonValue> {
        return JsonValue{JsonValue::Object{}};
    };
    const auto local = ToolCatalog::create(native_trust(), {native_module(read)}).value();
    MIRA_CHECK(!ToolCatalog::create(native_trust(), {native_module(read, "decide_follow_up")}));
    MIRA_CHECK(!TurnEngine::project_tools({}, {}, {}, allow));
    MIRA_CHECK(!TurnEngine::project_tools(local, local, {}, allow));
    MIRA_CHECK(!TurnEngine::project_tools(local, {}, {}, {}));
    auto tools = TurnEngine::project_tools(local, {}, {}, allow);
    MIRA_CHECK(tools);
    int observations = 0;
    ManagedTurnExecution turn{
        fixture.spec_, {}, fixture.events_, fixture.runtime_, SessionId::generate(), tools.value()};
    const auto hidden = std::string(5000, 'x') + "password=blocked" + std::string(5000, 'x');
    const auto filler = std::string(6100, 'x');
    const auto question = filler + " 火星任务的发射窗口 mars-only " + filler;
    const auto answer = filler + " 火星任务已确认 launch-only " + filler;
    std::vector<SettledConversationTurn> journal{{1, question, answer},
                                                 {2, "木星观测的最佳时段", "jupiter-only"},
                                                 {3, "火星任务的口令", hidden},
                                                 {4, hidden, "火星任务的暗号"},
                                                 {5, "记录火星任务", "short-only"}};
    for (std::uint64_t i = 6; i < 56; ++i)
        journal.push_back({i, "filler", "recent-only"});
    journal.push_back({56, "火星任务的外部操作 interrupted-only", std::nullopt});
    journal.push_back({57, "火星任务的空回复 empty-only", ""});
    journal.front().recorded_at = WallTimePoint{std::chrono::seconds{1700000000}};
    journal.front().settlement_event = EventId::generate();

    journal[1].settlement_event = EventId::generate();
    journal[2].settlement_event = EventId::generate();
    journal.insert(journal.begin(), {1, question, answer, {}, EventId::generate()});
    for (std::size_t i = 0; i < journal.size(); ++i)
        journal[i].sequence = i + 1;
    turn.settled_history = journal;
    std::vector<EventId> lookups;
    turn.tool_experience = [&](EventId event) {
        lookups.push_back(event);
        return ConversationToolExperience{ConversationOutcome::Answered, 3};
    };
    turn.supply = [&](const auto &) -> Result<std::vector<ModelInputItem>> {
        ++observations;
        return std::vector<ModelInputItem>{};
    };
    const auto execute = [&] {
        return fixture.executor_
            .submit_auto([&] {
                return TurnEngine::execute_turn(*fixture.gateway_, turn, "再查火星任务", ctx);
            })
            .get();
    };
    ++ctx.task_epoch;
    auto stale = execute();
    MIRA_CHECK(!stale && stale.error().code == ErrorCode::InvalidArgument);
    --ctx.task_epoch;
    ctx.cancellation_requested = [] { return true; };
    auto cancelled = execute();
    MIRA_CHECK(!cancelled && cancelled.error().code == ErrorCode::Cancelled);
    ctx.cancellation_requested = {};
    ctx.deadline = Timestamp::now().monotonic;
    auto expired = execute();
    MIRA_CHECK(!expired && expired.error().code == ErrorCode::DeadlineExceeded);
    MIRA_CHECK(observations == 0 && fixture.provider_->requests().empty());
    ctx.deadline.reset();
    fixture.gateway_->set_context_supplier(
        [](const auto &, const auto &) -> Result<ModelContextSnapshot> {
            return ModelContextSnapshot{};
        });
    auto conflict = execute();
    MIRA_CHECK(!conflict && conflict.error().code == ErrorCode::InvalidState &&
               fixture.gateway_->has_context_supplier());
    fixture.gateway_->set_context_supplier({});
    journal.back().settlement_event = journal.front().settlement_event;
    MIRA_CHECK(!execute() && fixture.provider_->requests().empty());
    journal.back().settlement_event = {};
    const auto result = execute();
    MIRA_CHECK(result && result.value().answer == "done" && observations == 1);
    MIRA_CHECK(fixture.provider_->requests().front().tools.size() == 1);
    MIRA_CHECK(!fixture.gateway_->has_context_supplier());
    const auto prompt = fixture.provider_->request_text(0);
    const auto stamp = prompt.find("[2023-11-14 22:10] [Earlier conversation for reference only]");
    MIRA_CHECK(stamp != std::string::npos);
    MIRA_CHECK(prompt.find("[2023-", stamp + 1) == std::string::npos);
    MIRA_CHECK(prompt.find(journal.front().settlement_event.to_string()) == std::string::npos);
    MIRA_CHECK(lookups.size() == 1 && lookups.front() == journal[1].settlement_event);
    MIRA_CHECK(prompt.find("[Recorded tool calls: 3. Loop outcome: Answered.") <
               prompt.find("mars-only"));
    MIRA_CHECK(prompt.find("mars-only") != std::string::npos);
    MIRA_CHECK(prompt.find("launch-only") != std::string::npos);
    MIRA_CHECK(prompt.find(filler) == std::string::npos);
    MIRA_CHECK(prompt.find("jupiter-only") == std::string::npos);
    MIRA_CHECK(prompt.find("recent-only") == std::string::npos);
    MIRA_CHECK(prompt.find("口令") == std::string::npos);
    MIRA_CHECK(prompt.find("暗号") == std::string::npos);
    MIRA_CHECK(prompt.find("short-only") != std::string::npos);
    MIRA_CHECK(prompt.find("launch-only") < prompt.find("short-only"));
    constexpr std::string_view verify = "Verify external effects before retrying";
    const auto interrupted = prompt.find("interrupted-only");
    const auto empty = prompt.find("empty-only");
    MIRA_CHECK(prompt.find("short-only") < prompt.find(verify) &&
               prompt.find(verify) < interrupted);
    MIRA_CHECK(interrupted < prompt.find(verify, interrupted) &&
               prompt.find(verify, interrupted) < empty);
    MIRA_CHECK(empty != std::string::npos);
    return 0;
}
int embedded_social_turn() {
    ConversationFixture fixture;
    fixture.gateway_->register_provider(std::make_shared<SocialProvider>(fixture.profile_));
    auto context = conversation_context();
    context.task = fixture.spec_.task_id;
    context.session = fixture.spec_.session_id;
    context.task_epoch = fixture.spec_.task_epoch;
    fixture.admission_->activate(context.task, context.task_epoch);

    const auto root = std::filesystem::temp_directory_path() /
                      ("mira-m40-social-" + Id128::generate().to_string());
    std::filesystem::create_directories(root);
    struct Cleanup {
        std::filesystem::path path;
        ~Cleanup() {
            std::error_code ignored;
            std::filesystem::remove_all(path, ignored);
        }
    } cleanup{root};
    MemoryAgentFixture storage;
    storage.principal.host_id = HostInstanceId::generate();
    storage.start();
    auto opened = SqliteSocialDirectory::open(storage.executor, {.path = root / "social.sqlite"},
                                              storage.memory);
    MIRA_CHECK(opened);
    auto directory = std::move(opened).value();
    ManagedSocialBinding binding{*directory, *storage.memory, "local", {}};
    ManagedTurnExecution turn{fixture.spec_,         {},
                              fixture.events_,       fixture.runtime_,
                              SessionId::generate(), fixture.registry_};
    const auto original_size = turn.tools->size();
    turn.social.emplace(binding);
    turn.social_principal = storage.principal;
    std::vector<std::string> diagnostics;
    turn.diagnostic_sink = [&](std::string value) { diagnostics.push_back(std::move(value)); };

    const auto execute = [&] {
        return fixture.executor_
            .submit_auto([&] {
                return TurnEngine::execute_turn(*fixture.gateway_, turn, "请用中文回复", context);
            })
            .get();
    };
    turn.prepare_presentation = [](ManagedTurnPresentation view) -> Result<void> {
        ++view.max_output_tokens;
        return {};
    };
    auto rejected_budget = execute();
    MIRA_CHECK(!rejected_budget && rejected_budget.error().code == ErrorCode::InvalidArgument);
    MIRA_CHECK(!fixture.gateway_->has_memory_use_sink() &&
               !fixture.gateway_->has_context_supplier());
    int preparations = 0;
    turn.prepare_presentation = [&](ManagedTurnPresentation view) -> Result<void> {
        if (view.tools.size() != original_size + 6 ||
            std::ranges::find(view.tools, "retain_social_preference",
                              &ExposedToolSpec::wire_name) == view.tools.end()) {
            Error error;
            error.code = ErrorCode::Internal;
            return error;
        }
        ++preparations;
        view.goal = "Use the assembled tools";
        view.max_output_tokens = 512;
        return {};
    };
    const auto result = execute();
    MIRA_CHECK(preparations == 1);
    turn.prepare_presentation = {};
    MIRA_CHECK(result && result.value().outcome == ConversationOutcome::Answered);
    MIRA_CHECK(std::ranges::any_of(diagnostics, [](const std::string &value) {
        return value.find("social-preference field=preferred_reply_style applied=1") !=
               std::string::npos;
    }));
    MIRA_CHECK(turn.tools->size() == original_size);
    MIRA_CHECK(!fixture.gateway_->has_context_supplier() &&
               !fixture.gateway_->has_memory_use_sink());
    const SocialEnvironmentKey environment{storage.principal.tenant_id,
                                           storage.principal.host_id.value};
    const SocialAccountKey account{"local-cli", storage.principal.user_id.value};
    auto recalled =
        directory->recall_account_attribute(environment, account, "preferred_reply_style");
    MIRA_CHECK(recalled && recalled.value() && !recalled.value()->assertions.records.empty());
    MIRA_CHECK(recalled.value()->assertions.records.front().statement.find("中文") !=
               std::string::npos);

    const auto &record = recalled.value()->assertions.records.front();
    for (const bool recall : {true, false}) {
        ConversationFixture next;
        next.gateway_->register_provider(std::make_shared<SocialProvider>(next.profile_, recall));
        auto operation = conversation_context();
        operation.task = next.spec_.task_id;
        operation.session = next.spec_.session_id;
        operation.task_epoch = next.spec_.task_epoch;
        next.admission_->activate(operation.task, operation.task_epoch);
        auto follow = turn;
        follow.spec = next.spec_;
        follow.events = next.events_;
        follow.runtime = next.runtime_;
        follow.tools = next.registry_;
        bool ordinary = false;
        follow.record_memory_use = [&](const auto &) -> Result<void> {
            ordinary = true;
            return {};
        };
        diagnostics.clear();
        if (!recall) {
            // A second source for this task must invalidate attribution even on model success.
            MIRA_CHECK(follow.events->append(
                {.event_id = EventId::generate(),
                 .runtime_id = follow.runtime,
                 .session_id = follow.event_session,
                 .task_id = operation.task,
                 .payload = {"UserMessageInjected", "{}", EventClass::State}}));
        }
        const auto answer =
            next.executor_
                .submit_auto([&] {
                    return TurnEngine::execute_turn(
                        *next.gateway_, follow, recall ? "回复偏好" : "请用中文回复", operation);
                })
                .get();
        MIRA_CHECK(answer && answer.value().outcome == ConversationOutcome::Answered && !ordinary);
        if (recall) {
            const auto usage =
                storage.memory->memory_usage(record.scope, record.id, record.version);
            MIRA_CHECK(usage && usage.value() && usage.value()->use_count == 1);
            MIRA_CHECK(diagnostics.empty());
        } else {
            MIRA_CHECK(diagnostics.size() == 1 &&
                       diagnostics.front().starts_with("social message attribution failed") &&
                       diagnostics.front().find("中文") == std::string::npos);
        }
    }

    ConversationFixture invalid_fixture;
    invalid_fixture.use_provider({text_response("unused")});
    auto invalid_context = conversation_context();
    invalid_context.task = invalid_fixture.spec_.task_id;
    invalid_context.session = invalid_fixture.spec_.session_id;
    invalid_context.task_epoch = invalid_fixture.spec_.task_epoch;
    invalid_fixture.admission_->activate(invalid_context.task, invalid_context.task_epoch);
    auto invalid_tools = invalid_fixture.registry_;
    ManagedTurnExecution invalid{invalid_fixture.spec_,
                                 {},
                                 invalid_fixture.events_,
                                 invalid_fixture.runtime_,
                                 invalid_fixture.spec_.session_id,
                                 invalid_tools};
    invalid.social.emplace(binding);
    const auto rejected =
        invalid_fixture.executor_
            .submit_auto([&] {
                return TurnEngine::execute_turn(*invalid_fixture.gateway_, invalid, "不会执行",
                                                invalid_context);
            })
            .get();
    MIRA_CHECK(!rejected && rejected.error().code == ErrorCode::InvalidArgument);
    MIRA_CHECK(invalid_fixture.provider_->requests().empty());
    MIRA_CHECK(!invalid_fixture.gateway_->has_context_supplier());
    auto active = binding.recover_local_erasure(storage.principal);
    MIRA_CHECK(active && !active.value());
    // Simulate interruption after the speaker fence but before the relationship fence.
    MIRA_CHECK(directory->erase_environment(environment));
    auto disabled = binding.recover_local_erasure(storage.principal);
    MIRA_CHECK(disabled && disabled.value() && binding.erase_local_profile(storage.principal));
    auto other = storage.principal;
    other.tenant_id = TenantId::generate();
    active = binding.recover_local_erasure(other);
    MIRA_CHECK(active && !active.value());
    MIRA_CHECK(directory->close());
    return 0;
}

class CommitmentProvider final : public IModelProvider {
  public:
    CommitmentProvider(std::shared_ptr<ModelProfile> profile, bool due)
        : profile_(std::move(profile)), due_(due) {}
    const ModelProfile &profile() const override { return *profile_; }
    Result<ModelResponse> infer(const ModelRequest &request, const OperationContext &,
                                const ProviderInferOptions &) override {
        const auto tool =
            std::ranges::find(request.tools, due_ ? "deliver_follow_up" : "decide_follow_up",
                              &ExposedToolSpec::wire_name);
        const auto task_read =
            std::ranges::find(request.tools, "read_status", &ExposedToolSpec::wire_name);
        if (tool == request.tools.end() || (due_ && task_read == request.tools.end()))
            throw std::runtime_error("incorrect commitment tool projection");
        auto response = text_response(due_ ? "Time to rest" : "I will remind you in two seconds.");
        const auto round = calls_++;
        if (due_ && round == 0) {
            const auto write =
                std::ranges::find(request.tools, "write_status", &ExposedToolSpec::wire_name);
            if (write == request.tools.end() || !write->has_side_effects)
                throw std::runtime_error("missing task effect metadata");
            BuiltinToolSpec spec;
            spec.tool_id = write->tool_id;
            spec.wire_name = write->wire_name;
            response = tool_call_response(spec, "{}", "write-status");
        } else if (round == (due_ ? 1 : 0)) {
            BuiltinToolSpec spec;
            spec.tool_id = tool->tool_id;
            spec.wire_name = tool->wire_name;
            response = tool_call_response(
                spec,
                due_
                    ? R"({"message":"Time to rest"})"
                    : R"({"choice":"accept","quote":"I will remind you in two seconds.","after_seconds":2,"interval_seconds":0})",
                "follow-up");
        }
        response.request_id = request.request_id;
        response.operation_id = request.operation_id;
        response.profile_id = request.profile_id;
        return response;
    }

  private:
    std::shared_ptr<ModelProfile> profile_;
    bool due_;
    int calls_ = 0;
};

int embedded_follow_up(const std::filesystem::path &root, kairo::Executor &executor,
                       const ConversationRoute &route) {
    ConversationFixture fixture;
    fixture.gateway_->register_provider(
        std::make_shared<CommitmentProvider>(fixture.profile_, false));
    auto op = conversation_context();
    op.task = fixture.spec_.task_id;
    op.session = fixture.spec_.session_id;
    op.task_epoch = fixture.spec_.task_epoch;
    fixture.admission_->activate(op.task, op.task_epoch);
    std::filesystem::create_directory(root);
    std::atomic_bool granted{true};
    std::atomic_uint64_t deliveries{0};
    std::atomic_uint64_t task_tool_admissions{0};
    kairo::comm::PhaseGate sent{"embedded-follow-up"};
    ConversationChannel channel{[&](const auto &) { return granted.load(); },
                                [&](const auto &, const ConversationReply &reply, const auto &) {
                                    if (reply.kind != ConversationOutputKind::FollowUp ||
                                        reply.text != "Time to rest")
                                        return ReplyDelivery::NotSent;
                                    (void)sent.advance_to(++deliveries);
                                    return ReplyDelivery::Delivered;
                                }};
    const auto read = [](const auto &, const auto &) -> Result<JsonValue> {
        return JsonValue{JsonValue::Object{{"status", "ok"}}};
    };
    std::mutex writes_mutex;
    std::vector<std::pair<SessionId, OperationId>> writes;
    auto module = native_module(read);
    auto write = module.manifest.tools.front();
    write.name = "write_status";
    write.description = "Update the reminder status";
    write.side_effect = ActionRisk::R1ReversibleLow;
    module.manifest.tools.push_back(write);
    module.handlers.emplace(write.name, [&](const JsonValue &, const OperationContext &context) {
        const std::lock_guard lock(writes_mutex);
        writes.emplace_back(context.session, context.operation);
        return JsonValue{JsonValue::Object{{"status", "updated"}}};
    });
    auto task_catalog = ToolCatalog::create(native_trust(), {std::move(module)});
    MIRA_CHECK(task_catalog);
    TurnEngineConfig config{.executor = executor,
                            .data_directory = root,
                            .agent_id = Id128::generate(),
                            .routes = {route},
                            .environment = std::make_shared<test::FakeEnvironment>(),
                            .create_model = [&]() -> Result<std::shared_ptr<IModelProvider>> {
                                return std::shared_ptr<IModelProvider>(
                                    std::make_shared<CommitmentProvider>(fixture.profile_, true));
                            },
                            .tools = ManagedToolBinding{
                                std::move(task_catalog).value(),
                                [&](const auto &, std::string_view, const auto &, const auto *) {
                                    ++task_tool_admissions;
                                    return granted.load();
                                }}};
    auto service = TurnEngine::open_follow_ups(config, channel);
    MIRA_CHECK(service);
    auto owner = std::move(service).value();
    MIRA_CHECK(!owner->receive({}, op));
    MIRA_CHECK(!std::filesystem::exists(root / "memory.db") &&
               !std::filesystem::exists(root / "conversation.db"));
    std::shared_ptr<const PendingFollowUp> ticket;
    ManagedTurnExecution turn{fixture.spec_,         {},
                              fixture.events_,       fixture.runtime_,
                              SessionId::generate(), fixture.registry_};
    turn.follow_up.emplace(*owner, route, ticket);
    const auto answer =
        fixture.executor_
            .submit_auto(
                [&] { return TurnEngine::execute_turn(*fixture.gateway_, turn, "Remind me", op); })
            .get();
    MIRA_CHECK(answer && ticket && !answer.value().settlement_receipt);
    MIRA_CHECK(fixture.registry_->size() == 1);
    SettledConversationTurn receipt{
        1, "Remind me", {}, Timestamp::now().wall, answer.value().settlement_event};
    MIRA_CHECK(!owner->confirm_follow_up(*ticket, receipt, op.task));
    receipt.reply_text = "Changed";
    MIRA_CHECK(!owner->confirm_follow_up(*ticket, receipt, op.task));
    receipt.reply_text = answer.value().answer;
    MIRA_CHECK(!owner->confirm_follow_up(*ticket, receipt, TaskId::generate()));
    granted = false;
    MIRA_CHECK(!owner->confirm_follow_up(*ticket, receipt, op.task));
    granted = true;
    MIRA_CHECK(!sent.wait_for(1, std::chrono::seconds{3}));
    receipt.recorded_at = Timestamp::now().wall;
    const auto saved = owner->confirm_follow_up(*ticket, receipt, op.task);
    MIRA_CHECK(saved && saved.value().obligation);
    MIRA_CHECK(owner->close());
    MIRA_CHECK(!owner->confirm_follow_up(*ticket, receipt, op.task));
    owner.reset();
    auto reopened = TurnEngine::open_follow_ups(config, channel);
    MIRA_CHECK(reopened);
    const auto duplicate = reopened.value()->confirm_follow_up(*ticket, receipt, op.task);
    MIRA_CHECK(duplicate && duplicate.value() == saved.value());
    MIRA_CHECK(sent.wait_for(1, std::chrono::seconds{10}));
    MIRA_CHECK(!sent.wait_for(2, std::chrono::seconds{2}));
    auto closed = reopened.value()->close();
    MIRA_CHECK(closed && closed.value().fulfilled == 1 && deliveries == 1);
    reopened.value().reset();
    const std::lock_guard lock(writes_mutex);
    MIRA_CHECK(task_tool_admissions > 0 && writes.size() == 1);
    FileEventStore events(root / "events");
    EventSliceQuery query;
    query.session_id = writes.front().first;
    query.event_type = "ToolEffectIntent";
    const auto intents = events.read_slice(query);
    MIRA_CHECK(intents && !intents.value().has_more && intents.value().events.size() == 1);
    const auto data = parse_json(intents.value().events.front().payload.data);
    const auto *detail = data ? data.value().find("detail") : nullptr;
    const auto *id = detail ? detail->find("operation_id") : nullptr;
    MIRA_CHECK(id && id->as_string() && *id->as_string() == writes.front().second.to_string());
    return 0;
}

} // namespace

int main(int argc, char **argv) {
    if (auto code = embedded_memory(3, true))
        return code;
    if (auto code = embedded_memory(3, false))
        return code;
    if (auto code = embedded_memory(2, false))
        return code;
    if (auto code = embedded_turn())
        return code;
    if (auto code = embedded_social_turn())
        return code;
    struct Directory {
        std::filesystem::path path =
            std::filesystem::temp_directory_path() / Id128::generate().to_string();
        ~Directory() {
            std::error_code ec;
            std::filesystem::remove_all(path, ec);
        }
    } root;
    std::filesystem::create_directory(root.path);
    Trial trial;
    FixtureServer server;
    FixtureSigner signer;
    kairo::Executor executor;
    MIRA_CHECK(executor.initialize(kairo::ExecutorConfig{}));
    auto profile = std::make_shared<ModelProfile>(
        make_profile(ProtocolDialect::OpenAIChatCompletionsV1, "https://fixture.example"));
    const ConversationRoute route{m28::make_principal(), "terminal", "private"};
    if (auto code = embedded_follow_up(root.path / "follow-up", executor, route))
        return code;
    int deliveries = 0;
    ConversationChannel channel{[](const auto &) { return true; },
                                [&](const auto &, const auto &, const auto &) {
                                    ++deliveries;
                                    return ReplyDelivery::Delivered;
                                }};
    TurnEngineConfig config{.executor = executor,
                            .data_directory = root.path,
                            .agent_id = Id128::generate(),
                            .routes = {route},
                            .environment = std::make_shared<test::FakeEnvironment>(),
                            .create_model = [&]() -> Result<std::shared_ptr<IModelProvider>> {
                                return std::shared_ptr<IModelProvider>(
                                    std::make_shared<Provider>(profile, trial));
                            }};
    BuiltinToolHandler read = [&](const JsonValue &,
                                  const OperationContext &) -> Result<JsonValue> {
        ++trial.calls;
        return JsonValue{JsonValue::Object{{"ready", true}}};
    };
    config.tools = ManagedToolBinding{};
    MIRA_CHECK(!TurnEngine::open(config, channel));
    config.tools->authorize = [&](const ConversationRoute &who, auto id, const auto &,
                                  const auto *) {
        return who.principal.user_id == route.principal.user_id &&
               who.destination == route.destination &&
               (id == "fixture.mcp" || trial.granted.load());
    };
    MIRA_CHECK(!ToolCatalog::create(native_trust(), {native_module(read, "deliver_follow_up")}));
    config.tools->catalog = ManagedToolBinding::Catalog{};
    MIRA_CHECK(!TurnEngine::open(config, channel));
    auto trust = native_trust();
    trust.trusted_out_of_process_signers = {"fixture"};
    trust.verifier = &signer;
    adapters::net::SocketHttpTransport http(executor, nullptr);
    std::unique_ptr<adapters::net::McpHttpSession> remote;
    auto fixture = server.source(executor);
    if (argc == 2) {
        MIRA_CHECK(http.start());
        adapters::net::McpHttpConfig endpoint;
        endpoint.endpoint = argv[1];
        endpoint.limits.allow_private_endpoints = true;
        auto session =
            adapters::net::McpHttpSession::connect(http, endpoint, make_control_context());
        MIRA_CHECK(session);
        remote = std::move(session).value();
    }
    auto source = remote ? remote->source(executor, fixture.admission) : fixture;
#ifdef MIRA_HAS_ED25519_VERIFIER
    adapters::net::OpenSslModuleVerifier verifier(
        adapters::net::OpenSslModuleVerifier::PublicKeys{{"fixture", listing_public_key}});
    if (remote) {
        trust.verifier = &verifier;
        source.admission.signature_algorithm = "ed25519";
        source.admission.signature = listing_signature;
        auto changed = source;
        changed.listing.tools.front().description += "!";
        MIRA_CHECK(!ToolCatalog::create(trust, {}, {changed}));
        auto forged = source;
        forged.admission.signature[0] = 'd';
        MIRA_CHECK(!ToolCatalog::create(trust, {}, {forged}));
    }
#endif
    std::weak_ptr<const ToolCatalog> lifetime;
    int assemblies = 0;
    if (remote) {
        auto shared = ToolCatalog::create(trust, {}, {source}).value();
        lifetime = shared;
        config.tools->catalog =
            [&, shared](const ConversationRoute &,
                        const OperationContext &) -> Result<ManagedToolBinding::Catalog> {
            ++assemblies;
            auto local = ToolCatalog::create(native_trust(), {native_module(read)});
            if (!local)
                return local.error();
            return shared->combine(*local.value());
        };
    } else {
        config.tools->catalog = ToolCatalog::create(trust, {native_module(read)}, {source}).value();
        lifetime = std::get<ManagedToolBinding::Catalog>(config.tools->catalog);
    }
    auto opened = TurnEngine::open(config, channel);
    MIRA_CHECK(opened);
    auto &conversation = *opened.value();
    config.tools.reset();
    ConversationMessage message{route.principal, "one", route.channel, route.destination,
                                "check status"};
    auto receive = [&] { return conversation.receive(message, make_control_context()); };
    MIRA_CHECK(receive() && trial.calls == 1 && trial.checked_results == 1);
    MIRA_CHECK(receive().value().duplicate && trial.rounds == 2 && trial.calls == 1);
    message.text = "check a different status";
    const auto conflict = receive();
    MIRA_CHECK(!conflict && conflict.error().code == ErrorCode::AlreadyExists);
    MIRA_CHECK(trial.rounds == 2 && trial.calls == 1 && deliveries == 1);
    message.text = "check status";
    MIRA_CHECK(receive().value().duplicate);
    message.input_id = "two";
    MIRA_CHECK(receive() && trial.calls == 1 && trial.checked_results == 2 && trial.rounds == 4);
    message.input_id = "three";
    MIRA_CHECK(receive() && trial.rounds == 6 && trial.checked_results == 3);
    MIRA_CHECK(receive().value().duplicate && trial.rounds == 6);
    MIRA_CHECK(server.calls == (remote ? 0 : 1));
    MIRA_CHECK(assemblies == (remote ? 3 : 0));
    MIRA_CHECK(deliveries == 3 && conversation.close() && lifetime.expired());
    if (remote) {
        MIRA_CHECK(remote->close(make_control_context()));
        http.shutdown();
    }
    // A fresh turn owns its observation state. Redelivery cannot rebuild it.
    trial.native_only = true;
    trial.rounds = trial.checked_results = trial.calls = 0;
    trial.granted = true;
    std::atomic_bool route_allowed{true};
    channel.authorize = [&](const auto &) { return route_allowed.load(); };
    config.tools =
        ManagedToolBinding{ManagedToolBinding::Factory{}, [](const auto &...) { return true; }};
    MIRA_CHECK(!TurnEngine::open(config, channel));
    std::weak_ptr<TaskId> observed;
    std::vector<TaskId> owners;
    config.tools->authorize = [&](const auto &...) { return trial.granted.load(); };
    config.tools->catalog =
        [&](const ConversationRoute &who,
            const OperationContext &ctx) -> Result<ManagedToolBinding::Catalog> {
        if (who.principal.user_id != route.principal.user_id || ctx.session.is_nil() ||
            ctx.task.is_nil() || !observed.expired())
            throw std::runtime_error("invalid task identity or stale owner");
        owners.push_back(ctx.task);
        if (owners.size() == 3)
            return ToolCatalog::create(native_trust(), {native_module(read, "deliver_follow_up")});
        if (owners.size() == 4)
            return ManagedToolBinding::Catalog{};
        if (owners.size() == 5)
            throw std::runtime_error("private factory failure");
        if (owners.size() == 6)
            route_allowed = false;
        auto task = std::make_shared<TaskId>(ctx.task);
        observed = task;
        auto handler = [&, task, epoch = ctx.task_epoch,
                        session = ctx.session](const JsonValue &args,
                                               const OperationContext &call) -> Result<JsonValue> {
            if (call.task != *task || call.task_epoch != epoch || call.session != session)
                throw std::runtime_error("foreign tool caller");
            return read(args, call);
        };
        return ToolCatalog::create(native_trust(), {native_module(std::move(handler))});
    };
    auto scoped = TurnEngine::open(config, channel);
    MIRA_CHECK(scoped && owners.empty());
    const auto send = [&](const char *id) {
        message.input_id = id;
        return scoped.value()->receive(message, make_control_context());
    };
    MIRA_CHECK(send("four") && trial.calls == 1 && observed.expired());
    MIRA_CHECK(send("four").value().duplicate && owners.size() == 1);
    MIRA_CHECK(send("five") && trial.checked_results == 2 && observed.expired());
    MIRA_CHECK(owners.size() == 2 && owners.front() != owners.back());
    const auto collision = send("six");
    MIRA_CHECK(!collision && collision.error().code == ErrorCode::AlreadyExists);
    const auto missing = send("seven");
    MIRA_CHECK(!missing && missing.error().code == ErrorCode::InvalidArgument);
    const auto thrown = send("eight");
    MIRA_CHECK(!thrown && thrown.error().safe_message == "task tool factory failed");
    const auto revoked = send("nine");
    MIRA_CHECK(!revoked && owners.size() == 6 && observed.expired());
    MIRA_CHECK(trial.rounds == 4 && trial.calls == 1 && deliveries == 5);
    MIRA_CHECK(scoped.value()->close());
    (void)executor.shutdown(true);
    return 0;
}

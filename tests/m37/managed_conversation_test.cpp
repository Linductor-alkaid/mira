#include "m28/m28_support.hpp"
#include "support/harness_support.hpp"
#include "support/m3_support.hpp"

#include <mira/sqlite_goal_store.hpp>
#include <mira/turn_engine.hpp>

#include <algorithm>
#include <atomic>
#include <stdexcept>

namespace {
using namespace mira;
using namespace mira::testing;
using namespace std::chrono_literals;

void check(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

template <class T> T take(Result<T> result) {
    if (!result)
        throw std::runtime_error(result.error().safe_message);
    return std::move(result).value();
}

class FaultStore final : public IEventStore {
  public:
    Result<AppendReceipt> append(const AppendRequest &request) override {
        if (request.payload.type == reject)
            return Error{.code = ErrorCode::Unavailable,
                         .safe_message = "fixture append failed",
                         .diagnostic_artifact = {},
                         .operation_id = {}};
        return backing_.append(request);
    }
    Result<std::vector<AppendReceipt>>
    append_batch(std::span<const AppendRequest> requests) override {
        return backing_.append_batch(requests);
    }
    Result<EventPage> read(const EventQuery &query) const override { return backing_.read(query); }
    Result<StoreRecoveryReport> recover(const RecoveryOptions &options) override {
        return backing_.recover(options);
    }
    Result<void> flush(Durability durability) override { return backing_.flush(durability); }

    std::string reject;

  private:
    SimulatedDurableStore backing_{std::make_shared<MemoryEventStore>()};
};

void run() {
    m28::CoordinatorFixture host;
    check(host.start().has_value(), "coordinator starts");
    auto profile = std::make_shared<ModelProfile>(
        make_profile(ProtocolDialect::OpenAIChatCompletionsV1, "https://fixture.example"));
    ModelRouter router;
    router.register_profile(profile);
    ModelGateway gateway(host.executor_, router, nullptr, PriceTable{});
    auto provider = std::make_shared<RecordingProvider>(
        profile, std::vector<ModelResponse>(12, text_response("fixture reply")));
    gateway.register_provider(provider);

    auto journal = std::make_shared<FaultStore>();
    const auto agent = Id128::generate();
    std::atomic<bool> allowed{true};
    std::size_t sends = 0;
    auto delivery = ReplyDelivery::Delivered;
    ConversationChannel channel{
        [&](const ConversationRoute &) { return allowed.load(); },
        [&](const ConversationRoute &, const ConversationReply &reply,
            const OperationContext &context) {
            check(!context.cancelled() && reply.text == "fixture reply" &&
                      reply.delivery_id == context.operation,
                  "dispatch provides the authorized reply and its operation identity");
            ++sends;
            return delivery;
        }};
    auto make_turn = [&](const std::shared_ptr<IEventStore> &store) {
        return take(TurnEngine::start({host.executor_, *host.runtime_, *host.coordinator_, gateway,
                                       store, RuntimeId::generate(), agent, profile->id},
                                      channel));
    };
    auto turn = make_turn(journal);
    ConversationMessage message{m28::make_principal(), "first", "terminal", "route", "hello"};
    auto receive = [&] { return turn->receive(message, make_control_context()); };
    journal->reject = "mira.conversation.receive-reserved.v2";
    check(!receive() && sends == 0 && host.ledger_event_types().empty(),
          "an unconfirmed reservation blocks intake before creating work");
    journal->reject.clear();
    const auto first = take(receive());
    check(first.delivery == ReplyDelivery::Delivered && !first.duplicate, "first reply sent");
    const auto events = host.ledger_event_types();
    check(events.size() >= 4 && events[events.size() - 2] == "InputAnswered" &&
              events.back() == "InputTaskSettled",
          "the input ledger records answer and settlement");
    take(turn->close());
    take(turn->close());
    const auto after_close = receive();
    check(!after_close && after_close.error().code == ErrorCode::InvalidState && sends == 1,
          "closed conversation rejects input without producing output");
    turn = make_turn(journal);
    auto repeated = take(receive());
    check(repeated.duplicate && repeated.delivery == ReplyDelivery::Delivered &&
              repeated.delivery_id == first.delivery_id && sends == 1,
          "redelivery reads the original receipt");
    auto old = std::make_shared<FaultStore>();
    const auto stream = SessionId{first.delivery_id.value};
    const auto original = take(journal->read({stream, {}, 3}));
    check(original.events.size() == 3 && original.events.front().payload.data.size() == 128 &&
              original.events.front().payload.data.find(message.text) == std::string::npos,
          "the reservation only stores the two digests");
    for (const auto &event : original.events) {
        auto payload = event.payload;
        if (payload.type == "mira.conversation.receive-reserved.v2") {
            payload.type = "mira.conversation.receive-reserved.v1";
            payload.data = digest_string(message.destination).to_string();
        }
        take(old->append({event.event_id, event.runtime_id, stream, {}, payload}));
    }
    auto legacy = make_turn(old);
    const auto prior = take(legacy->receive(message, make_control_context()));
    check(prior.duplicate && prior.delivery_id == first.delivery_id && sends == 1,
          "read v1 receipts without admitting a new turn");
    take(legacy->close());
    message.text += "!";
    message.destination = "different route";
    auto conflict = receive();
    check(!conflict && conflict.error().code == ErrorCode::PermissionDenied && sends == 1,
          "redelivery cannot move the bound route");
    message.text = "hello";
    message.channel = "other-channel";
    check(take(receive()).delivery_id != first.delivery_id && sends == 2,
          "channels have distinct idempotency scopes");
    message.principal = m28::make_principal();
    check(!take(receive()).duplicate && sends == 3, "principals have distinct idempotency scopes");

    message.input_id = "uncertain";
    delivery = ReplyDelivery::Uncertain;
    check(take(receive()).delivery == ReplyDelivery::Uncertain, "adapter uncertainty is visible");
    check(take(receive()).duplicate && sends == 4, "uncertain sends are never retried");
    delivery = ReplyDelivery::Delivered;

    message.input_id = "lost-receipt";
    journal->reject = "mira.conversation.delivered.v1";
    const auto lost = receive();
    check(!lost && lost.error().code == ErrorCode::ExecutionUncertain && sends == 5,
          "a failed receipt write reports uncertainty");
    repeated = take(receive());
    check(repeated.duplicate && repeated.delivery == ReplyDelivery::Uncertain && sends == 5,
          "the durable fence survives a failed receipt write");

    message.input_id = "lost-fence";
    journal->reject = "mira.conversation.send-started.v1";
    const auto fence = receive();
    check(!fence && fence.error().operation_id && sends == 5,
          "a failed fence write blocks the adapter");
    repeated = take(receive());
    check(repeated.duplicate && repeated.delivery == ReplyDelivery::NotSent &&
              repeated.needs_reconciliation,
          "a reservation alone requires reconciliation");

    journal->reject.clear();
    message.input_id = "revoked";
    provider->on_after_response(6, [&] { allowed.store(false); });
    check(!receive() && sends == 5, "revocation during inference blocks late answer");
    conflict = receive();
    check(!conflict && conflict.error().code == ErrorCode::PermissionDenied,
          "revocation also blocks receipt access");
    allowed.store(true);
    check(take(receive()).delivery == ReplyDelivery::NotSent,
          "no-send is durable after revocation");

    message.input_id = "takeover";
    bool takeover_applied = false;
    provider->on_after_response(7, [&] {
        const auto state = host.coordinator_->principal_state(message.principal);
        if (!state || state.value().sessions.empty())
            return;
        const auto cmd = host.runtime_->request_human_takeover(state.value().sessions.back());
        const auto outcome = cmd ? cmd.value().outcome(5s) : Result<CommandOutcome>{cmd.error()};
        takeover_applied = outcome && outcome.value().status == SettlementStatus::Applied;
    });
    check(!receive() && takeover_applied && sends == 5, "takeover blocks late answer");
    repeated = take(receive());
    check(repeated.delivery == ReplyDelivery::NotSent && !repeated.needs_reconciliation,
          "takeover converges the bounded turn");

    message.input_id = "cancelled";
    std::atomic<bool> cancelled{false};
    auto context = make_control_context();
    context.cancellation_requested = [&] { return cancelled.load(); };
    provider->on_after_response(8, [&] { cancelled.store(true); });
    check(!turn->receive(message, context) && sends == 5,
          "caller cancellation prevents late model results from sending");
    check(take(receive()).delivery == ReplyDelivery::NotSent,
          "cancelled turn has a no-send record");

    message.input_id = "rejected";
    host.executor_.set_max_in_flight_tasks(1);
    std::promise<void> unblock;
    auto released = unblock.get_future();
    auto blocker = host.executor_.submit_auto([&] { (void)released.wait_for(5s); });
    const auto rejected = receive();
    unblock.set_value();
    blocker.get();
    host.executor_.set_max_in_flight_tasks(0);
    check(!rejected && rejected.error().code == ErrorCode::ResourceExhausted && sends == 5,
          "executor capacity rejection settles the turn without sending");
    check(take(receive()).delivery == ReplyDelivery::NotSent, "capacity rejection is durable");

    message.input_id = "stopping";
    (void)host.executor_.shutdown(true);
    const auto stopped = receive();
    check(!stopped && sends == 5, "executor shutdown blocks new work");
}

class FollowUpProvider final : public IModelProvider {
  public:
    explicit FollowUpProvider(std::shared_ptr<const ModelProfile> profile)
        : profile_(std::move(profile)) {}

    const ModelProfile &profile() const override { return *profile_; }
    Result<ModelResponse> infer(const ModelRequest &request, const OperationContext &context,
                                const ProviderInferOptions &options) override {
        auto response = text_response("fixture reply");
        if (!selected_) {
            const auto tool =
                std::ranges::find(request.tools, "decide_follow_up", &ExposedToolSpec::wire_name);
            check(tool != request.tools.end(), "managed follow-up decision is available");
            BuiltinToolSpec spec;
            spec.tool_id = tool->tool_id;
            spec.wire_name = tool->wire_name;
            response = tool_call_response(
                spec,
                R"({"choice":"accept","quote":"fixture reply","after_seconds":3600,"interval_seconds":0})");
            selected_ = true;
        }
        return RecordingProvider(profile_, std::vector{std::move(response)})
            .infer(request, context, options);
    }

  private:
    std::shared_ptr<const ModelProfile> profile_;
    bool selected_ = false;
};

void owned_conversation() {
    struct PrivateDirectory {
        std::filesystem::path path = std::filesystem::temp_directory_path() /
                                     ("mira-managed-" + Id128::generate().to_string());
        ~PrivateDirectory() {
            std::error_code ignored;
            std::filesystem::remove_all(path, ignored);
        }
    } root;
    std::filesystem::create_directory(root.path);
    kairo::Executor executor;
    auto profile = std::make_shared<ModelProfile>(
        make_profile(ProtocolDialect::OpenAIChatCompletionsV1, "https://fixture.example"));
    std::size_t creates = 0;
    std::size_t sends = 0;
    std::weak_ptr<IModelProvider> inbound_model;
    const ConversationRoute route{m28::make_principal(), "terminal", "private"};
    TurnEngineConfig config{.executor = executor,
                            .data_directory = root.path,
                            .agent_id = Id128::generate(),
                            .routes = {route},
                            .environment = std::make_shared<test::FakeEnvironment>(),
                            .create_model = [&]() -> Result<std::shared_ptr<IModelProvider>> {
                                ++creates;
                                std::shared_ptr<IModelProvider> model =
                                    std::make_shared<FollowUpProvider>(profile);
                                inbound_model = model;
                                return model;
                            }};
    ConversationChannel channel{
        [](const ConversationRoute &) { return true; },
        [&](const ConversationRoute &, const ConversationReply &, const OperationContext &) {
            ++sends;
            return ReplyDelivery::Delivered;
        }};
    const auto inactive = TurnEngine::open(config, channel);
    check(!inactive && inactive.error().code == ErrorCode::InvalidState && creates == 0,
          "owned startup requires an initialized external executor");
    check(static_cast<bool>(executor.initialize(kairo::ExecutorConfig{})), "start test executor");

    auto shared_model = config.create_model();
    auto dispatch = config;
    dispatch.create_model = [&] { return shared_model; };
    const auto shared = TurnEngine::open(dispatch, channel);
    check(!shared && shared.error().code == ErrorCode::InvalidArgument,
          "intake and dispatch cannot race on the same provider diagnostics");
    shared_model = std::shared_ptr<IModelProvider>{};

    // Fail after opening the memory, social and checkpoint workers. A clean
    // retry on the same database paths proves the partial owner released them.
    std::filesystem::create_directory(root.path / "conversation.db");
    check(!TurnEngine::open(config, channel) && inbound_model.expired(),
          "failed index startup releases the partial owner");
    std::filesystem::remove(root.path / "conversation.db");
    auto turn = take(TurnEngine::open(config, channel));
    ConversationMessage message{route.principal, "one", route.channel, "another", "hello"};
    auto blocked = turn->receive(message, make_control_context());
    check(!blocked && blocked.error().code == ErrorCode::PermissionDenied && sends == 0,
          "default composition restricts the bound route even when the adapter allows more");
    message.destination = route.destination;
    const auto first = take(turn->receive(message, make_control_context()));
    check(first.delivery == ReplyDelivery::Delivered && !first.memory_error && sends == 1,
          "default composition delivers a durably recorded turn");
    check(!first.needs_reconciliation && first.delegation &&
              first.delegation->choice == DelegationChoice::Accept &&
              first.delegation->obligation && !first.delegation->recurring,
          "accepted turn exposes its one-time obligation");
    check(turn->close() && turn->close() && inbound_model.expired(),
          "close releases owned resources and is idempotent");
    check(executor.submit_auto([] { return 7; }).get() == 7,
          "closing the conversation leaves the borrowed executor usable");
    auto reopened = take(TurnEngine::open(config, channel));
    message.text += " ";
    const auto conflict = reopened->receive(message, make_control_context());
    check(!conflict && conflict.error().code == ErrorCode::AlreadyExists && sends == 1,
          "reopening rejects changed text even if it only differs by whitespace");
    message.text.pop_back();
    const auto repeated = take(reopened->receive(message, make_control_context()));
    check(repeated.duplicate && repeated.delivery_id == first.delivery_id && sends == 1,
          "reopening owned services keeps the durable delivery identity");
    check(!repeated.needs_reconciliation && repeated.delegation == first.delegation,
          "reopening returns the original settled decision and obligation");
    check(static_cast<bool>(reopened->close()), "close reopened owned conversation");
    auto multi = config;
    multi.routes.push_back(route);
    check(!TurnEngine::open(multi, channel), "reject ambiguous user binding");
    auto &other = multi.routes.back();
    other.principal.user_id = UserId::generate();
    other.principal.tenant_id = TenantId::generate();
    check(!TurnEngine::open(multi, channel), "reject another tenant");
    other.principal.tenant_id = route.principal.tenant_id;
    other.destination = "second";
    std::vector<std::shared_ptr<RecordingProvider>> models;
    multi.create_model = [&]() -> Result<std::shared_ptr<IModelProvider>> {
        models.push_back(std::make_shared<RecordingProvider>(
            profile, std::vector<ModelResponse>(74, text_response("ok"))));
        return std::shared_ptr<IModelProvider>(models.back());
    };
    std::vector<SessionId> sessions;
    std::vector<UserId> recipients;
    ConversationChannel inbox{
        [](const auto &) { return true; },
        [&](const ConversationRoute &recipient, const auto &, const OperationContext &ctx) {
            sessions.push_back(ctx.session);
            recipients.push_back(recipient.principal.user_id);
            return ReplyDelivery::Delivered;
        }};
    auto shared_inbox = take(TurnEngine::open(multi, inbox));
    ConversationMessage alice{route.principal, "shared-id", route.channel, route.destination,
                              "private-alice-749"};
    ConversationMessage bob{other.principal, "shared-id", other.channel, other.destination,
                            "private-bob-823"};
    const auto a = take(shared_inbox->receive(alice, make_control_context()));
    const auto b = take(shared_inbox->receive(bob, make_control_context()));
    check(!a.duplicate && !b.duplicate && a.delivery_id != b.delivery_id && sessions.size() == 2 &&
              sessions[0] != sessions[1] && recipients[0] == alice.principal.user_id &&
              recipients[1] == bob.principal.user_id,
          "same input ID is scoped by principal");
    check(models.size() == 3 && models[0]->requests().size() == 2 &&
              models[0]->request_text(1).find(alice.text) == std::string::npos,
          "one input gateway keeps private prompts isolated");
    bob.destination = alice.destination;
    check(!shared_inbox->receive(bob, make_control_context()), "deny another user's destination");
    bob.destination = "second";
    check(shared_inbox->close().has_value(), "close both routes");
    std::ranges::reverse(multi.routes);
    models.clear();
    shared_inbox = take(TurnEngine::open(multi, inbox));
    check(take(shared_inbox->receive(bob, make_control_context())).duplicate &&
              models.front()->requests().empty(),
          "redelivery stays read-only after route reordering");
    for (auto who : {alice, bob}) {
        who.input_id = "recall";
        who.text = "repeat my private note";
        check(take(shared_inbox->receive(who, make_control_context())).delivery ==
                  ReplyDelivery::Delivered,
              "deliver recalled turn");
    }
    check(sessions.size() == 4 && sessions[0] == sessions[2] && sessions[1] == sessions[3],
          "restart restores each internal session independently of route order");
    const auto first_prompt = models.front()->request_text(0);
    const auto second_prompt = models.front()->request_text(1);
    check(first_prompt.find(alice.text) != std::string::npos &&
              first_prompt.find(bob.text) == std::string::npos &&
              second_prompt.find(bob.text) != std::string::npos &&
              second_prompt.find(alice.text) == std::string::npos,
          "only the sender's private history reaches the model after restart");
    check(shared_inbox->close().has_value(), "stop both dispatchers before closing storage");
    models.clear();
    shared_inbox = take(TurnEngine::open(multi, inbox));
    auto follow = bob;
    for (int i = 0; i < 66; ++i) {
        follow.input_id = "long-dialog-" + std::to_string(i);
        follow.text = "interlude " + std::to_string(i);
        const auto received = take(shared_inbox->receive(follow, make_control_context()));
        check(received.delivery == ReplyDelivery::Delivered && !received.memory_error &&
                  sessions.back() == sessions[1],
              "settled turns do not exhaust active task slots");
    }
    check(shared_inbox->close().has_value(), "close after long dialog");
    models.clear();
    shared_inbox = take(TurnEngine::open(multi, inbox));
    check(take(shared_inbox->receive(bob, make_control_context())).duplicate &&
              models.front()->requests().empty(),
          "archived turn retains delivery receipt");
    follow.input_id = "back-to-note";
    follow.text = "what was the private-bob note?";
    check(take(shared_inbox->receive(follow, make_control_context())).delivery ==
                  ReplyDelivery::Delivered &&
              models.front()->request_text(0).find(bob.text) != std::string::npos &&
              models.front()->request_text(0).find(alice.text) == std::string::npos,
          "restart recalls an older topic without exposing another sender");
    check(shared_inbox->close().has_value(), "close after archived recall");
    // A revoked route must block preparation of an existing due obligation, even
    // when no new inbound message is received after reopening the directory.
    const GoalKey key{{route.principal.tenant_id, route.principal.user_id}, Id128::generate()};
    auto goals = take(SqliteGoalStore::open(executor, {.path = root.path / "goals.db"}));
    const auto now = std::chrono::floor<std::chrono::milliseconds>(Timestamp::now().wall);
    take(goals->create(
        key, {GoalKind::Commitment, "follow up", EventId::generate(), now - 1h, now - 1min, {}}));
    check(goals->close().has_value(), "release preexisting commitment");
    goals.reset();
    for (const bool throws : {false, true}) {
        std::promise<void> checked;
        std::atomic<bool> observed{false};
        channel.authorize = [&](const ConversationRoute &) {
            if (!observed.exchange(true))
                checked.set_value();
            if (throws)
                throw std::runtime_error("fixture route probe failed");
            return false;
        };
        auto denied = take(TurnEngine::open(config, channel));
        check(checked.get_future().wait_for(5s) == std::future_status::ready,
              "background dispatch checks the live grant");
        const auto closed = denied->close();
        check(!closed && closed.error().code == ErrorCode::PermissionDenied && sends == 1,
              "route rejection is visible and does not send");
        goals = take(SqliteGoalStore::open(executor, {.path = root.path / "goals.db"}));
        check(!take(goals->read_dispatch(key)) &&
                  take(goals->read(key))->state == GoalState::Pending,
              "withdrawn grant leaves an unprepared, pending obligation");
        check(goals->close().has_value(), "release checked obligation");
        goals.reset();
    }
    (void)executor.shutdown(true);
}
} // namespace

int main() {
    try {
        run();
        owned_conversation();
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

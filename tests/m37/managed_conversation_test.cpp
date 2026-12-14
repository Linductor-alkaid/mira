#include "m28/m28_support.hpp"
#include "support/harness_support.hpp"
#include "support/m3_support.hpp"

#include <mira/managed_conversation.hpp>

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
        return take(
            ManagedConversation::start({host.executor_, *host.runtime_, *host.coordinator_, gateway,
                                        store, RuntimeId::generate(), agent, profile->id},
                                       channel));
    };
    auto turn = make_turn(journal);
    ConversationMessage message{m28::make_principal(), "first", "terminal", "route", "hello"};
    auto receive = [&] { return turn->receive(message, make_control_context()); };
    journal->reject = "mira.conversation.receive-reserved.v1";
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
    message.destination = "different route";
    auto conflict = receive();
    check(!conflict && conflict.error().code == ErrorCode::PermissionDenied && sends == 1,
          "redelivery cannot move the bound route");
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
} // namespace

int main() {
    try {
        run();
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

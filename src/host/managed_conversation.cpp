#include <mira/managed_conversation.hpp>

#include <mira/conversation_loop.hpp>
#include <mira/interaction_coordinator.hpp>
#include <mira/json.hpp>
#include <mira/memory_agent.hpp>

#include <kairo/executor.hpp>

#include <algorithm>

namespace mira {
namespace {

using namespace std::chrono_literals;
constexpr auto kReserved = "mira.conversation.receive-reserved.v1";
constexpr auto kSending = "mira.conversation.send-started.v1";
constexpr auto kDelivered = "mira.conversation.delivered.v1";
constexpr auto kNotSent = "mira.conversation.not-sent.v1";
constexpr auto kUncertain = "mira.conversation.send-uncertain.v1";

Error failure(ErrorCode code, const char *message, bool retryable = false) {
    return {.code = code,
            .domain = "mira.managed-conversation",
            .retryable = retryable,
            .safe_message = message,
            .diagnostic_artifact = {},
            .operation_id = {}};
}

Id128 turn_identity(std::string_view source, Id128 agent, const PrincipalContext &principal,
                    std::string_view channel, std::string_view input) {
    const auto digest = canonical_json_digest(
        JsonValue::Array{std::string(source), agent.to_string(), principal.tenant_id.to_string(),
                         principal.user_id.to_string(), std::string(channel), std::string(input)});
    Id128::Bytes key{};
    std::copy_n(digest.bytes.begin(), key.size(), key.begin());
    // Keep these journal streams separate from ordinary randomly issued IDs.
    key[6] = static_cast<std::uint8_t>((key[6] & 0x0fU) | 0x80U);
    return Id128{key};
}

Result<ManagedTurnReceipt> read_delivery(const EventPage &page, OperationId id,
                                         const std::string &destination_digest) {
    const auto &events = page.events;
    const auto invalid = failure(ErrorCode::DataLoss, "invalid managed conversation journal");
    if (page.has_more || events.empty() || events.front().payload.type != kReserved)
        return invalid;
    if (events.front().payload.data != destination_digest)
        return failure(ErrorCode::PermissionDenied, "message already belongs to another route");
    if (events.size() == 1)
        return ManagedTurnReceipt{id, ReplyDelivery::NotSent, true, true};
    if (events.size() == 2 && events[1].payload.type == kNotSent)
        return ManagedTurnReceipt{id, ReplyDelivery::NotSent, true};
    if (events[1].payload.type != kSending)
        return invalid;
    if (events.size() == 2 || events[2].payload.type == kUncertain)
        return ManagedTurnReceipt{id, ReplyDelivery::Uncertain, true};
    if (events[2].payload.type == kDelivered)
        return ManagedTurnReceipt{id, ReplyDelivery::Delivered, true};
    if (events[2].payload.type == kNotSent)
        return ManagedTurnReceipt{id, ReplyDelivery::NotSent, true};
    return invalid;
}

bool authorized(const ConversationChannel &channel, const ConversationRoute &route) {
    try {
        return channel.authorize(route);
    } catch (...) {
        return false;
    }
}

Result<void> append_delivery(IEventStore &events, RuntimeId runtime, OperationId id,
                             const char *type, std::string data = {}) {
    const AppendRequest request{EventId::generate(),
                                runtime,
                                SessionId{id.value},
                                {},
                                {type, std::move(data), EventClass::Critical}};
    const auto written = events.append(request);
    if (!written)
        return written.error();
    if (written.value().event_id != request.event_id ||
        written.value().achieved < Durability::ProcessCrash)
        return failure(ErrorCode::Unavailable, "managed conversation journal is not durable");
    return {};
}

Error with_delivery_id(Error error, OperationId id) {
    error.operation_id = id;
    error.retryable = false;
    return error;
}

bool valid_route(const ConversationRoute &route) {
    return !route.principal.tenant_id.is_nil() && !route.principal.user_id.is_nil() &&
           !route.channel.empty() && route.channel.size() <= 128 && !route.destination.empty() &&
           route.destination.size() <= 1024;
}

Result<void> await_memory_job(const InteractionCoordinator &coordinator,
                              const PrincipalContext &principal, const OperationContext &context,
                              MemoryAgentMode mode) try {
    const auto status = coordinator.memory_status(principal, context.task);
    if (!status)
        return status.error();
    if (status.value().error)
        return *status.value().error;
    if (!status.value().job)
        return failure(ErrorCode::InvalidState, "memory job was not submitted");
    const auto &future = status.value().job->result;
    while (future.wait_for(20ms) != std::future_status::ready) {
        if (context.cancelled())
            return failure(ErrorCode::Cancelled, "memory wait was cancelled");
        if (context.expired(Timestamp::now()))
            return failure(ErrorCode::DeadlineExceeded, "memory job exceeded the wait deadline");
    }
    const auto &result = future.get();
    if (!result)
        return result.error();
    if (result.value().mode != mode)
        return failure(ErrorCode::InvalidState, "unexpected conversation memory job");
    if (result.value().more_pending)
        return failure(ErrorCode::Unavailable, "settled memory has pages pending recovery");
    return {};
} catch (...) {
    return failure(ErrorCode::Unavailable, "conversation memory job failed");
}

} // namespace

Result<ManagedTurnReceipt> ManagedConversation::receive(const ConversationMessage &message,
                                                        const OperationContext &caller) {
    // Holding this lock also serializes Gateway use and read/append of the journal.
    const std::unique_lock turn(admission_, std::try_to_lock);
    if (!turn.owns_lock())
        return failure(ErrorCode::ResourceExhausted, "managed conversation is busy", true);
    if (shutdown_)
        return failure(ErrorCode::InvalidState, "managed conversation is closed");
    const ConversationRoute route{message.principal, message.channel, message.destination};
    if (!valid_route(route) || message.input_id.empty() || message.input_id.size() > 256 ||
        message.text.empty() || message.text.size() > 64 * 1024 || agent_id_.is_nil() || !events_ ||
        !channel_.authorize || !channel_.send)
        return failure(ErrorCode::InvalidArgument, "invalid managed conversation input or channel");
    const auto now = Timestamp::now();
    const auto deadline = now.monotonic + 90s;
    if (caller.cancelled())
        return failure(ErrorCode::Cancelled, "managed conversation was cancelled");
    if (caller.expired(now))
        return failure(ErrorCode::DeadlineExceeded, "managed conversation deadline elapsed");
    if (!authorized(channel_, route))
        return failure(ErrorCode::PermissionDenied, "managed conversation route is not authorized");

    const auto key = turn_identity("mira.managed-conversation.v1", agent_id_, route.principal,
                                   route.channel, message.input_id);
    const SessionId journal{key};
    const OperationId delivery_id{key};
    const auto destination = digest_string(message.destination).to_string();
    const auto page = events_->read({journal, {}, 3});
    if (!page)
        return page.error();
    if (!page.value().events.empty())
        return read_delivery(page.value(), delivery_id, destination);
    const auto with_id = [&](Error error) {
        return with_delivery_id(std::move(error), delivery_id);
    };
    const auto append = [&](const char *type, std::string data = {}) {
        return append_delivery(*events_, runtime_id_, delivery_id, type, std::move(data));
    };
    const auto no_send = [&]() -> Result<ManagedTurnReceipt> {
        if (const auto saved = append(kNotSent); !saved)
            return with_id(saved.error());
        return ManagedTurnReceipt{delivery_id, ReplyDelivery::NotSent};
    };
    if (const auto reserved = append(kReserved, destination); !reserved)
        return with_id(reserved.error());

    InputEnvelope envelope;
    envelope.principal = message.principal;
    envelope.input_id = delivery_id.to_string();
    envelope.content = message.text;
    envelope.requested_intent = RouteIntent::NewTask;
    const auto routed = coordinator_.submit_input(envelope);
    if (!routed)
        return with_id(routed.error());
    const auto &input = routed.value();
    if (input.error && input.stage == InputStage::Rejected && !input.task_id) {
        const auto saved = no_send();
        return saved ? with_id(*input.error) : saved.error();
    }
    if (input.error)
        return with_id(*input.error);
    if (input.duplicate || input.stage != InputStage::Routed || !input.session_id || !input.task_id)
        return with_id(
            failure(ErrorCode::InvalidState, "managed conversation did not admit a new turn"));

    const auto snapshot = runtime_.task_snapshot(*input.task_id);
    if (!snapshot)
        return with_id(snapshot.error());
    const auto initial_session = runtime_.session_snapshot(*input.session_id);
    if (!initial_session)
        return with_id(initial_session.error());
    auto context = caller;
    context.operation = delivery_id;
    context.session = *input.session_id;
    context.task = *input.task_id;
    context.task_epoch = snapshot.value().epoch;
    context.deadline = std::min(context.deadline.value_or(deadline), deadline);
    auto turn_context = context;
    turn_context.cancellation_requested = [&] {
        if (runtime_.state() != RuntimeState::Running || context.cancelled() ||
            !authorized(channel_, route))
            return true;
        const auto session = runtime_.session_snapshot(context.session);
        const auto task = runtime_.task_snapshot(context.task);
        return !session || session.value().state != SessionState::Autonomous ||
               session.value().environment_epoch != initial_session.value().environment_epoch ||
               !task || task.value().epoch != context.task_epoch ||
               task.value().state != TaskState::Idle;
    };
    auto answer = run_turn(route.principal, turn_context);
    if (answer && turn_context.cancelled())
        answer = failure(ErrorCode::Cancelled, "conversation turn lost admission");
    if (answer && turn_context.expired(Timestamp::now()))
        answer = failure(ErrorCode::DeadlineExceeded, "conversation deadline elapsed");
    const auto finalized = settle(input, turn_context, answer);
    if (!finalized)
        return with_id(finalized.error());
    if (!answer || finalized.value() != TaskState::Completed) {
        const auto saved = no_send();
        if (!saved)
            return saved.error();
        if (!answer)
            return with_id(answer.error());
        return with_id(failure(ErrorCode::Cancelled, "conversation task closed before sending"));
    }

    const auto can_send = [&] {
        const auto session = runtime_.session_snapshot(context.session);
        const auto task = runtime_.task_snapshot(context.task);
        return runtime_.state() == RuntimeState::Running && !context.cancelled() && session &&
               session.value().state == SessionState::Autonomous &&
               session.value().environment_epoch == initial_session.value().environment_epoch &&
               task && task.value().state == TaskState::Completed &&
               task.value().epoch == context.task_epoch + 1 && authorized(channel_, route);
    };
    auto send_context = context;
    send_context.task_epoch = context.task_epoch + 1;
    send_context.cancellation_requested = [&] { return !can_send(); };
    if (send_context.cancelled_or_expired(Timestamp::now()))
        return no_send();
    try {
        auto sent = executor_
                        .submit_auto([&] {
                            return dispatch(route, {delivery_id, answer.value()}, send_context);
                        })
                        .get();
        if (sent && coordinator_.managed_memory_service()) {
            auto record_context = context;
            record_context.deadline = std::min(*context.deadline, Timestamp::now().monotonic + 10s);
            if (const auto recorded = await_memory_job(coordinator_, route.principal,
                                                       record_context, MemoryAgentMode::Record);
                !recorded)
                sent.value().memory_error = recorded.error();
        }
        return sent;
    } catch (const kairo::CapacityExhaustedException &) {
        const auto saved = no_send();
        return saved ? with_id(failure(ErrorCode::ResourceExhausted,
                                       "conversation executor rejected send"))
                     : saved.error();
    } catch (const kairo::ExecutorStopping &) {
        const auto saved = no_send();
        return saved ? with_id(failure(ErrorCode::Unavailable, "conversation executor is stopping"))
                     : saved.error();
    } catch (...) {
        return with_id(failure(ErrorCode::ExecutionUncertain, "conversation dispatch failed"));
    }
}

bool ManagedConversation::follow_up_current(const ConversationRoute &route,
                                            const OperationContext &context) const {
    if (!valid_route(route) || !events_ || !channel_.authorize || !channel_.send ||
        agent_id_.is_nil() || context.operation.is_nil() || context.cancelled() ||
        runtime_.state() != RuntimeState::Running || !authorized(channel_, route))
        return false;
    const auto session = runtime_.session_snapshot(context.session);
    const auto task = runtime_.task_snapshot(context.task);
    return session && session.value().state == SessionState::Autonomous &&
           session.value().principal.tenant_id == route.principal.tenant_id &&
           session.value().principal.user_id == route.principal.user_id &&
           session.value().principal.host_id == route.principal.host_id &&
           session.value().principal.identity_version == route.principal.identity_version && task &&
           task.value().session_id == context.session &&
           task.value().admission_operation == context.operation &&
           task.value().epoch == context.task_epoch && task.value().state == TaskState::Idle;
}

Result<ManagedTurnReceipt> ManagedConversation::publish_follow_up(const ConversationRoute &route,
                                                                  std::string_view text,
                                                                  const OperationContext &context) {
    const std::unique_lock publication(follow_up_admission_);
    if (!valid_route(route) || text.empty() || text.size() > 64 * 1024 || agent_id_.is_nil() ||
        context.operation.is_nil() || !events_ || !channel_.authorize || !channel_.send)
        return failure(ErrorCode::InvalidArgument, "invalid managed conversation follow-up");
    if (!authorized(channel_, route))
        return failure(ErrorCode::PermissionDenied, "managed conversation route is not authorized");
    // A due operation reserves its first route, including the channel. Moving
    // the adapter to another channel cannot create a new delivery for that operation.
    const OperationId id{turn_identity("mira.managed-conversation.follow-up.v1", agent_id_,
                                       route.principal, {}, context.operation.to_string())};
    const auto destination =
        canonical_json_digest(JsonValue::Array{route.channel, route.destination}).to_string();
    const auto page = events_->read({SessionId{id.value}, {}, 3});
    if (!page)
        return page.error();
    if (!page.value().events.empty())
        return read_delivery(page.value(), id, destination);
    if (context.cancelled_or_expired(Timestamp::now()))
        return failure(ErrorCode::Cancelled, "follow-up lost its task admission");
    if (const auto reserved = append_delivery(*events_, runtime_id_, id, kReserved, destination);
        !reserved)
        return with_delivery_id(reserved.error(), id);
    return dispatch(route, {id, text, ConversationOutputKind::FollowUp}, context);
}

Result<ManagedTurnReceipt> ManagedConversation::dispatch(const ConversationRoute &route,
                                                         const ConversationReply &reply,
                                                         const OperationContext &context) {
    const std::lock_guard dispatch_lock(channel_dispatch_);
    const auto append = [&](const char *type) {
        return append_delivery(*events_, runtime_id_, reply.delivery_id, type);
    };
    const auto permitted = [&] {
        return !context.cancelled_or_expired(Timestamp::now()) && authorized(channel_, route);
    };
    if (!permitted()) {
        if (const auto saved = append(kNotSent); !saved)
            return with_delivery_id(saved.error(), reply.delivery_id);
        return ManagedTurnReceipt{reply.delivery_id, ReplyDelivery::NotSent};
    }
    if (const auto fence = append(kSending); !fence)
        return with_delivery_id(fence.error(), reply.delivery_id);
    auto delivery = ReplyDelivery::NotSent;
    if (permitted()) {
        try {
            delivery = channel_.send(route, reply, context);
        } catch (...) {
            delivery = ReplyDelivery::Uncertain;
        }
    }
    const char *receipt = kUncertain;
    if (delivery == ReplyDelivery::Delivered)
        receipt = kDelivered;
    else if (delivery == ReplyDelivery::NotSent)
        receipt = kNotSent;
    else
        delivery = ReplyDelivery::Uncertain;
    if (const auto saved = append(receipt); !saved)
        return with_delivery_id(
            failure(ErrorCode::ExecutionUncertain, "conversation send receipt was not saved"),
            reply.delivery_id);
    return ManagedTurnReceipt{reply.delivery_id, delivery};
}

Result<std::string> ManagedConversation::run_turn(const PrincipalContext &principal,
                                                  const OperationContext &context) {
    const ConversationLoopConfig config;
    ConversationLoop loop(gateway_, config);
    loop.set_event_store(events_, runtime_id_, context.session);
    const auto registered =
        coordinator_.register_sink(context.task, std::make_shared<ConversationLoopInputSink>(loop));
    auto result = Result<std::string>{failure(ErrorCode::Internal, "conversation task failed")};
    if (registered) {
        try {
            const AgentLoopSpec spec{context.task, context.session, context.task_epoch,
                                     "Respond to the incoming message.", model_profile_};
            auto run = [&]() -> Result<ConversationLoopResult> {
                const auto memory = coordinator_.managed_memory_service();
                if (!memory)
                    return executor_.submit_auto([&] { return loop.run(spec, context); }).get();
                const auto recalled =
                    await_memory_job(coordinator_, principal, context, MemoryAgentMode::Recall);
                if (!recalled)
                    return recalled.error();
                std::vector<MemoryUseReceipt> uses;
                uses.reserve(config.max_turns);
                struct ResetGateway {
                    ModelGateway &gateway;
                    ~ResetGateway() {
                        gateway.set_memory_use_sink({});
                        gateway.set_context_supplier({});
                    }
                } reset{gateway_};
                gateway_.set_context_supplier(memory->context_supplier());
                gateway_.set_memory_use_sink([&](const MemoryUseReceipt &use) -> Result<void> {
                    if (uses.size() == config.max_turns)
                        return failure(ErrorCode::ResourceExhausted, "memory use buffer is full");
                    uses.push_back(use);
                    return {};
                });
                return executor_
                    .submit_auto([&]() -> Result<ConversationLoopResult> {
                        auto outcome = loop.run(spec, context);
                        for (const auto &use : uses) {
                            const auto saved =
                                coordinator_.record_admitted_memory_use(principal, use, context);
                            if (!saved)
                                return saved.error();
                        }
                        return outcome;
                    })
                    .get();
            };
            auto outcome = run();
            if (!outcome)
                result = outcome.error();
            else if (context.cancelled())
                result = failure(ErrorCode::Cancelled, "conversation task was cancelled");
            else if (context.expired(Timestamp::now()))
                result = failure(ErrorCode::DeadlineExceeded, "conversation deadline elapsed");
            else if (outcome.value().outcome == ConversationOutcome::Answered &&
                     !outcome.value().answer.empty())
                result = std::move(outcome.value().answer);
        } catch (const kairo::CapacityExhaustedException &) {
            result =
                failure(ErrorCode::ResourceExhausted, "conversation executor rejected work", true);
        } catch (const kairo::ExecutorStopping &) {
            result = failure(ErrorCode::Unavailable, "conversation executor is stopping");
        } catch (...) {
            // Keep thrown adapter/model details out of the public diagnostic.
        }
    } else {
        result = registered.error();
    }
    // register_sink may have installed the sink before delivery failed.
    if (const auto removed = coordinator_.unregister_sink(context.task); !removed)
        return removed.error();
    return result;
}

Result<TaskState> ManagedConversation::settle(const InputDisposition &input,
                                              const OperationContext &context,
                                              const Result<std::string> &answer) {
    const auto snapshot = runtime_.task_snapshot(context.task);
    if (!snapshot)
        return snapshot.error();
    auto terminal = snapshot.value().state;
    if (!is_terminal(terminal)) {
        const bool current =
            snapshot.value().epoch == context.task_epoch && terminal == TaskState::Idle;
        const bool success = answer && !context.cancelled_or_expired(Timestamp::now());
        auto completion = current ? runtime_.complete_current_task(
                                        context.task,
                                        {success ? TaskState::Completed : TaskState::Failed,
                                         answer ? std::nullopt : std::optional{answer.error()}},
                                        context.task_epoch)
                                  : runtime_.cancel_task(context.task);
        if (!completion)
            return completion.error();
        auto outcome = completion.value().outcome(5s);
        if (!outcome)
            return outcome.error();
        // A pause, takeover, or recovery may win the race with completion.
        // This bounded turn has no suspended loop to resume.
        if (outcome.value().task && !is_terminal(outcome.value().task->state) &&
            outcome.value().task->epoch != context.task_epoch) {
            const auto cancelled = runtime_.cancel_task(context.task);
            if (!cancelled)
                return cancelled.error();
            outcome = cancelled.value().outcome(5s);
            if (!outcome)
                return outcome.error();
        }
        if (!outcome.value().task || !is_terminal(outcome.value().task->state))
            return outcome.value().error.value_or(
                failure(ErrorCode::InvalidState, "conversation task did not settle"));
        terminal = outcome.value().task->state;
    }
    // Close the input even when answer bookkeeping fails. A failed answer
    // record still blocks egress, independently of the Runtime outcome.
    Result<void> answer_record;
    if (answer && terminal == TaskState::Completed) {
        if (const auto recorded =
                coordinator_.record_answer(input.input_id, "Conversation answered");
            !recorded)
            answer_record = recorded.error();
    }
    const auto recorded = coordinator_.record_settlement(input.input_id, terminal);
    if (!recorded)
        return recorded.error();
    if (!answer_record)
        return answer_record.error();
    return terminal;
}

} // namespace mira

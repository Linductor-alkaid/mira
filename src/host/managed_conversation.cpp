#include "dialog_commitment.hpp"
#include "dialog_history.hpp"
#include "dialog_social.hpp"
#include <mira/managed_conversation_memory.hpp>

#include <mira/turn_engine.hpp>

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
constexpr auto kInputReserved = "mira.conversation.receive-reserved.v2";
constexpr auto kSending = "mira.conversation.send-started.v1";
constexpr auto kDelivered = "mira.conversation.delivered.v1";
constexpr auto kCheckDecision = "mira.delegation.check.v1";
constexpr auto kNotSent = "mira.conversation.not-sent.v1";
constexpr auto kUncertain = "mira.conversation.send-uncertain.v1";
constexpr auto kMemoryPending = "mira.conversation.memory-pending.v1";
constexpr auto kMemoryWritten = "mira.conversation.memory-written.v1";
constexpr auto kMemoryNotWritten = "mira.conversation.memory-not-written.v1";
constexpr auto kMemoryUncertain = "mira.conversation.memory-uncertain.v1";

Error failure(ErrorCode code, std::string message, bool retryable = false) {
    return {.code = code,
            .domain = "mira.managed-conversation",
            .retryable = retryable,
            .safe_message = std::move(message),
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

// The journal key must not depend on the body: changed text with the same ID
// is a conflict, never a new operation. Hash the unbounded body without copying it.
std::string input_fingerprint(OperationId id, std::string_view text) {
    return digest_string(id.to_string() + digest_string(text).to_string()).to_string();
}

Result<ManagedTurnReceipt> read_delivery(const EventPage &page, OperationId id,
                                         std::string_view destination_digest,
                                         std::optional<std::string_view> text = std::nullopt) {
    const auto &events = page.events;
    auto invalid = failure(ErrorCode::DataLoss, "invalid managed conversation journal");
    if (page.has_more || events.empty())
        return invalid;
    const auto &reservation = events.front().payload;
    const std::string_view data = reservation.data;
    const bool bound = reservation.type == kInputReserved;
    if (bound ? !text || data.size() != 128 || !digest_from_hex(data.substr(64))
              : reservation.type != kReserved || data.size() != 64)
        return invalid;
    if (data.substr(0, 64) != destination_digest)
        return failure(ErrorCode::PermissionDenied, "message already belongs to another route");
    if (bound && data.substr(64) != input_fingerprint(id, *text))
        return failure(ErrorCode::AlreadyExists, "message ID already used for different text");
    if (events.size() == 1)
        return ManagedTurnReceipt{id, ReplyDelivery::NotSent, true, true};
    if (events[1].payload.type == kNotSent)
        return ManagedTurnReceipt{id, ReplyDelivery::NotSent, true};
    if (events[1].payload.type != kSending)
        return invalid;
    if (events.size() == 2 || events[2].payload.type == kUncertain)
        return ManagedTurnReceipt{id, ReplyDelivery::Uncertain, true};
    if (events[2].payload.type == kNotSent)
        return ManagedTurnReceipt{id, ReplyDelivery::NotSent, true};
    if (events[2].payload.type != kDelivered)
        return invalid;
    const auto &marker = events[2].payload.data;
    if (!marker.empty() && marker != kCheckDecision)
        return invalid;

    const bool delegation_reconciliation_pending = marker == kCheckDecision;
    ManagedTurnReceipt receipt{id, ReplyDelivery::Delivered, true,
                               delegation_reconciliation_pending};
    for (std::size_t index = 3; index < events.size(); ++index) {
        const auto type = events[index].payload.type;
        if (type == kMemoryPending) {
            receipt.memory_write = MemoryWriteState::Unknown;
            receipt.memory_reconciliation_pending = true;
            receipt.needs_reconciliation = true;
        } else if (type == kMemoryUncertain) {
            receipt.memory_write = MemoryWriteState::Unknown;
            receipt.memory_reconciliation_pending = false;
            receipt.needs_reconciliation = delegation_reconciliation_pending;
        } else if (type == kMemoryNotWritten) {
            receipt.memory_write = MemoryWriteState::NotWritten;
            receipt.memory_reconciliation_pending = true;
            receipt.needs_reconciliation = true;
            receipt.memory_error.reset();
        } else if (type == kMemoryWritten) {
            receipt.memory_write = MemoryWriteState::Written;
            receipt.memory_reconciliation_pending = false;
            receipt.needs_reconciliation = delegation_reconciliation_pending;
            receipt.memory_error.reset();
        } else {
            return invalid;
        }
    }
    return receipt;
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

} // namespace

bool TurnEngine::authorized(const ConversationRoute &route) const noexcept {
    try {
        return channel_.authorize(route);
    } catch (...) {
        return false;
    }
}

struct TurnEngine::Turn {
    std::optional<ConversationLoopResult> outcome;
    std::optional<FollowUpDecision> commitment;
    std::vector<std::string> diagnostics;
};

Result<ManagedTurnReceipt> TurnEngine::receive(const ConversationMessage &message,
                                               const OperationContext &caller) {
    // Holding this lock also serializes Gateway use and read/append of the journal.
    const std::unique_lock turn(admission_, std::try_to_lock);
    if (!turn.owns_lock())
        return failure(ErrorCode::ResourceExhausted, "managed conversation is busy", true);
    if (dispatch_only_)
        return failure(ErrorCode::InvalidState, "follow-up dispatch has no inbox");
    if (shutdown_)
        return failure(ErrorCode::InvalidState, "managed conversation is closed");
    const ConversationRoute route{message.principal, message.channel, message.destination};
    if (!valid_route(route) || message.input_id.empty() || message.input_id.size() > 256 ||
        message.text.empty() || agent_id_.is_nil() || !events_ || !channel_.authorize ||
        !channel_.send)
        return failure(ErrorCode::InvalidArgument, "invalid managed conversation input or channel");
    const auto now = Timestamp::now();
    const auto deadline = now.monotonic + 90s;
    if (caller.cancelled())
        return failure(ErrorCode::Cancelled, "managed conversation was cancelled");
    if (caller.expired(now))
        return failure(ErrorCode::DeadlineExceeded, "managed conversation deadline elapsed");
    if (!authorized(route))
        return failure(ErrorCode::PermissionDenied, "managed conversation route is not authorized");

    const auto key = turn_identity("mira.managed-conversation.v1", agent_id_, route.principal,
                                   route.channel, message.input_id);
    const SessionId journal{key};
    const OperationId delivery_id{key};
    const auto destination = digest_string(message.destination).to_string();
    const auto page = events_->read({journal, {}, 8});
    if (!page)
        return page.error();
    if (!page.value().events.empty()) {
        auto prior = read_delivery(page.value(), delivery_id, destination, message.text);
        if (!prior || prior.value().delivery != ReplyDelivery::Delivered ||
            (!prior.value().needs_reconciliation && !prior.value().memory_reconciliation_pending))
            return prior;
        // The channel receipt, decision and memory write live in separate durable
        // stores. A restart can fall on either side of any transaction. Memory
        // repair is allowed here, but this path never calls the channel again.
        if (coordinator_.managed_memory_service() && prior.value().memory_reconciliation_pending &&
            prior.value().memory_write != MemoryWriteState::Written) {
            prior.value().memory_reconciliation_pending = false;
            prior.value().memory_write = MemoryWriteState::Unknown;
            auto repaired = reconcile_memory(route, delivery_id, caller, prior.value());
            if (repaired)
                prior = std::move(repaired);
            else
                prior.value().memory_error = repaired.error();
        }
        // The channel receipt and decision live in separate durable stores. A
        // restart can fall on either side of the decision transaction.
        if (auto *goals = commitment_records(route, std::nullopt)) {
            const auto checked = read_delegation_outcome(
                *goals, agent_id_, {route.principal.tenant_id, route.principal.user_id},
                delivery_id);
            if (checked) {
                prior.value().delegation = checked.value();
                prior.value().needs_reconciliation = !checked.value();
            } else
                prior.value().diagnostics.push_back(checked.error().safe_message);
        }
        return prior;
    }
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
    if (const auto reserved =
            append(kInputReserved, destination + input_fingerprint(delivery_id, message.text));
        !reserved)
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
    const auto &session_principal = initial_session.value().principal;
    if (session_principal.tenant_id != route.principal.tenant_id ||
        session_principal.user_id != route.principal.user_id ||
        session_principal.host_id != route.principal.host_id ||
        session_principal.identity_version != route.principal.identity_version) {
        const auto denied =
            failure(ErrorCode::PermissionDenied, "conversation session owner differs");
        const auto finalized = settle(input, context, denied);
        const auto saved = no_send();
        if (!saved)
            return saved.error();
        return with_id(finalized ? denied : finalized.error());
    }
    auto turn_context = context;
    turn_context.cancellation_requested = [&] {
        if (runtime_.state() != RuntimeState::Running || context.cancelled() || !authorized(route))
            return true;
        const auto session = runtime_.session_snapshot(context.session);
        const auto task = runtime_.task_snapshot(context.task);
        return !session || session.value().state != SessionState::Autonomous ||
               session.value().environment_epoch != initial_session.value().environment_epoch ||
               !task || task.value().epoch != context.task_epoch ||
               task.value().state != TaskState::Idle;
    };
    Turn turn_state;
    auto answer = run_turn(route, message.text, turn_context, turn_state);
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
               task.value().epoch == context.task_epoch + 1 && authorized(route);
    };
    auto send_context = context;
    send_context.task_epoch = context.task_epoch + 1;
    send_context.cancellation_requested = [&] { return !can_send(); };
    if (send_context.cancelled_or_expired(Timestamp::now()))
        return no_send();
    try {
        auto sent = executor_
                        .submit_auto([&] {
                            return dispatch(route, {delivery_id, answer.value()}, send_context,
                                            turn_state.commitment.has_value());
                        })
                        .get();
        if (sent) {
            auto settled_context = context;
            settled_context.cancellation_requested = [&] { return !can_send(); };
            record_turn(route, snapshot.value(), settled_context, sent.value(), turn_state);
            sent.value().diagnostics = std::move(turn_state.diagnostics);
        }
        if (sent && coordinator_.managed_memory_service()) {
            sent.value().memory_write = MemoryWriteState::Unknown;
            sent.value().memory_reconciliation_pending = true;
            if (const auto pending = append(kMemoryPending); !pending) {
                sent.value().memory_error = pending.error();
            } else {
                auto record_context = context;
                record_context.deadline =
                    std::min(*context.deadline, Timestamp::now().monotonic + 10s);
                if (const auto recorded = host_detail::await_memory_job(
                        coordinator_, route.principal, record_context, MemoryAgentMode::Record);
                    !recorded) {
                    sent.value().memory_error = recorded.error();
                    const auto marker = recorded.error().code == ErrorCode::InvalidState
                                            ? kMemoryNotWritten
                                            : kMemoryUncertain;
                    if (const auto saved = append(marker); !saved)
                        sent.value().memory_error = saved.error();
                    if (marker == kMemoryNotWritten) {
                        sent.value().memory_write = MemoryWriteState::NotWritten;
                    } else {
                        sent.value().memory_reconciliation_pending = false;
                    }
                } else {
                    if (const auto saved = append(kMemoryWritten); !saved)
                        sent.value().memory_error = saved.error();
                    else {
                        sent.value().memory_write = MemoryWriteState::Written;
                        sent.value().memory_reconciliation_pending = false;
                    }
                    if (history_index_)
                        sent.value().diagnostics.push_back(
                            "memory-record session=" + context.session.to_string() + " through=" +
                            std::to_string(recorded.value().through_event_sequence) + " applied=" +
                            std::to_string(recorded.value().recording_counts().applied));
                }
            }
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

bool TurnEngine::follow_up_current(const ConversationRoute &route,
                                   const OperationContext &context) const {
    if (!valid_route(route) || !events_ || !channel_.authorize || !channel_.send ||
        agent_id_.is_nil() || context.operation.is_nil() || context.cancelled() ||
        runtime_.state() != RuntimeState::Running || !authorized(route))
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

Result<ManagedTurnReceipt> TurnEngine::publish_follow_up(const ConversationRoute &route,
                                                         std::string_view text,
                                                         const OperationContext &context) {
    const std::unique_lock publication(follow_up_admission_);
    if (!valid_route(route) || text.empty() || agent_id_.is_nil() || context.operation.is_nil() ||
        !events_ || !channel_.authorize || !channel_.send)
        return failure(ErrorCode::InvalidArgument, "invalid managed conversation follow-up");
    if (!authorized(route))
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
    return dispatch(route, {id, text, ConversationOutputKind::FollowUp}, context, false);
}

Result<ManagedTurnReceipt> TurnEngine::dispatch(const ConversationRoute &route,
                                                const ConversationReply &reply,
                                                const OperationContext &context,
                                                bool has_decision) {
    const std::lock_guard dispatch_lock(channel_dispatch_);
    const auto append = [&](const char *type) {
        return append_delivery(*events_, runtime_id_, reply.delivery_id, type);
    };
    const auto permitted = [&] {
        return !context.cancelled_or_expired(Timestamp::now()) && authorized(route);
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
    const bool check = has_decision && delivery == ReplyDelivery::Delivered;
    if (const auto saved = append_delivery(*events_, runtime_id_, reply.delivery_id, receipt,
                                           check ? kCheckDecision : "");
        !saved)
        return with_delivery_id(
            failure(ErrorCode::ExecutionUncertain, "conversation send receipt was not saved"),
            reply.delivery_id);
    return ManagedTurnReceipt{reply.delivery_id, delivery, false, check};
}

namespace {

auto split_use(const ModelContextSnapshot &social, const MemoryUseReceipt &receipt) {
    auto work = receipt;
    auto advisory = receipt;
    const auto social_ref = [&](const auto &ref) {
        return std::ranges::any_of(social.memory_candidates, [&](const auto &candidate) {
            return std::ranges::find(candidate.records, ref) != candidate.records.end();
        });
    };
    std::erase_if(work.records, social_ref);
    std::erase_if(advisory.records, [&](const auto &ref) { return !social_ref(ref); });
    return std::pair{std::move(work), std::move(advisory)};
}

Result<void> record_use(InteractionCoordinator &coordinator, const PrincipalContext &principal,
                        const ModelContextSnapshot &social, SqliteMemoryStore *social_store,
                        const MemoryUseReceipt &receipt, const OperationContext &context,
                        std::vector<std::string> &diagnostics) {
    auto [work, advisory] = split_use(social, receipt);
    if (!work.records.empty()) {
        const auto saved = coordinator.record_admitted_memory_use(principal, work, context);
        if (!saved)
            return saved.error();
        const auto user_scope = memory_user_scope(principal);
        const auto session_scope = memory_session_scope(principal, context.session);
        const auto user_digest = memory_erasure_scope_digest(user_scope);
        for (const auto &ref : work.records) {
            const auto &scope = ref.scope_digest == user_digest ? user_scope : session_scope;
            const auto value =
                coordinator.read_memory_value(principal, scope, ref.record, ref.version, context);
            if (value && value.value()) {
                const auto &signals = *value.value();
                auto line = "memory-value record=" + ref.record.to_string() +
                            " version=" + std::to_string(ref.version) +
                            " use-count=" + std::to_string(signals.usage.use_count);
                if (signals.importance)
                    line += " confirmed-importance=" + std::to_string(signals.importance->value);
                diagnostics.push_back(std::move(line));
            } else if (!value) {
                diagnostics.push_back("memory-value read failed: " + value.error().safe_message);
            }
        }
    }
    if (social_store && !advisory.records.empty()) {
        const auto saved = social_store->record_memory_use(
            advisory, context, [&] { return !context.cancelled_or_expired(Timestamp::now()); });
        if (!saved)
            return saved.error();
    }
    for (const auto &ref : receipt.records)
        diagnostics.push_back("memory-use request=" + receipt.request.to_string() + " scope=" +
                              ref.scope_digest.to_string() + " record=" + ref.record.to_string() +
                              " version=" + std::to_string(ref.version));
    return {};
}

struct SocialTurn {
    dialog_social::SpeakerPreferences speaker;
    std::optional<SocialPreferenceEvidence> preference;
    std::optional<SocialPreferenceEvidence> inferred;
    std::optional<dialog_social::Selection> relationship;
    ModelContextSnapshot context;
    bool selected = false;
    bool queried_preference = false;
    bool queried_relationship = false;

    SocialTurn(const ManagedSocialBinding &binding, const PrincipalContext &principal,
               std::string_view message)
        : speaker(binding.directory, binding.store, principal, binding.reporter,
                  binding.time_offset),
          preference(extract_social_preference(message)) {}

    std::vector<BuiltinToolRegistration> tools(std::string_view message,
                                               const dialog_history::History &history) {
        return {preference ? dialog_social::retain_preference(selected)
                           : dialog_social::retain_social_preference(message, inferred),
                speaker.recall_tool(context, queried_preference),
                speaker.relationships.recall_tool(context, queried_relationship),
                speaker.relationships.neighbor_tool(context, queried_relationship),
                speaker.relationships.shared_mentors_tool(context, queried_relationship),
                select_dialog_relationship(message, history.user_turns, relationship)};
    }

    void retain(IEventStore &events, RuntimeId runtime, const OperationContext &operation,
                std::string_view message, bool answered, std::vector<std::string> &diagnostics) {
        if (operation.cancelled_or_expired(Timestamp::now()))
            return;
        const auto attributed = speaker.attribute_message(events, runtime, operation, message);
        if (!attributed) {
            diagnostics.push_back("social message attribution failed: " +
                                  attributed.error().safe_message);
            return;
        }
        const auto &evidence = attributed.value();
        diagnostics.push_back("social-message event=" + evidence.message.event.to_string() +
                              " speaker=" + evidence.speaker.object.to_string());
        if (!answered)
            return;
        const auto &chosen = selected ? preference : inferred;
        if (chosen) {
            const auto saved =
                speaker.retain(events, evidence.message, operation, *chosen, selected);
            diagnostics.push_back(
                saved ? "social-preference field=" + chosen->field + " applied=" +
                            std::to_string(saved.value().consolidation.recording_counts().applied) +
                            " decision=agent"
                      : "social preference write failed: " + saved.error().safe_message);
        }
        if (relationship) {
            const auto saved =
                speaker.relationships.retain(*relationship, evidence, events, operation);
            diagnostics.push_back(
                saved ? "social-relationship applied=" + std::to_string(saved.value()) +
                            " decision=agent"
                      : "social relationship write failed: " + saved.error().safe_message);
        }
    }
};

} // namespace

namespace {
// The coordinator delivers its pending input through a sink before recall.
// Embedded tasks supply their authenticated message directly instead.
Result<void> validate_turn(const ManagedTurnExecution &turn, const OperationContext &context) {
    if (context.task.is_nil() || context.session.is_nil() || turn.spec.task_id != context.task ||
        turn.spec.session_id != context.session || turn.spec.task_epoch != context.task_epoch ||
        !turn.events || turn.runtime.is_nil() || turn.event_session.is_nil() || !turn.tools)
        return failure(ErrorCode::InvalidArgument, "invalid conversation task binding");
    if (turn.social.has_value() != turn.social_principal.has_value())
        return failure(ErrorCode::InvalidArgument,
                       "social execution requires a bound principal and stores");
    if (turn.social_principal &&
        (turn.social_principal->tenant_id.is_nil() || turn.social_principal->user_id.is_nil() ||
         turn.social_principal->host_id.is_nil()))
        return failure(ErrorCode::InvalidArgument, "missing social identity");
    if ((turn.social || turn.record_memory_use) && !turn.diagnostic_sink)
        return failure(ErrorCode::InvalidArgument, "missing conversation diagnostic sink");
    if (context.cancelled())
        return failure(ErrorCode::Cancelled, "conversation task was cancelled");
    if (context.expired(Timestamp::now()))
        return failure(ErrorCode::DeadlineExceeded, "conversation deadline elapsed");
    return {};
}

Result<ConversationLoopResult> execute_bound_turn(ConversationLoop &loop,
                                                  ManagedTurnExecution &turn,
                                                  const OperationContext &context) try {
    if (auto valid = validate_turn(turn, context); !valid)
        return valid.error();
    loop.set_event_store(turn.events, turn.runtime, turn.event_session);
    loop.set_tool_registry(std::move(turn.tools));
    loop.set_model_input_supplier(std::move(turn.supply));
    loop.set_model_input_identity(std::move(turn.identity));
    loop.set_history_transformer(std::move(turn.history));
    return loop.run(turn.spec, context);
} catch (...) {
    return failure(ErrorCode::Internal, "conversation task failed");
}
} // namespace

Result<bool> ManagedSocialBinding::recover_local_erasure(const PrincipalContext &principal) const {
    const auto speaker =
        directory.environment_erased(dialog_social::speaker_environment(principal));
    if (!speaker)
        return speaker.error();
    const auto relations =
        directory.environment_erased(dialog_social::relationship_environment(principal));
    if (!relations)
        return relations.error();
    if (speaker.value() == relations.value())
        return speaker.value();
    const auto pending = speaker.value() ? dialog_social::relationship_environment(principal)
                                         : dialog_social::speaker_environment(principal);
    if (auto erased = directory.erase_environment(pending); !erased)
        return erased.error();
    return true;
}

Result<void> ManagedSocialBinding::erase_local_profile(const PrincipalContext &principal) const {
    const auto disabled = recover_local_erasure(principal);
    if (!disabled)
        return disabled.error();
    if (disabled.value())
        return {};
    if (auto erased = directory.erase_environment(dialog_social::speaker_environment(principal));
        !erased)
        return erased.error();
    return directory.erase_environment(dialog_social::relationship_environment(principal));
}

struct PendingFollowUp final {
    ConversationRoute route;
    RuntimeId runtime;
    SessionId session;
    TaskId task;
    std::uint64_t epoch;
    OperationId operation;
    EventId answer;
    EventId settlement;
    Sha256Digest input_digest;
    Sha256Digest reply_digest;
    FollowUpDecision decision;
};

Result<DelegationOutcome> TurnEngine::confirm_follow_up(const PendingFollowUp &pending,
                                                        const SettledConversationTurn &saved,
                                                        TaskId task) {
    const std::lock_guard lock(admission_);
    if (shutdown_ || !dispatch_only_ || !authorized(pending.route))
        return failure(ErrorCode::PermissionDenied, "follow-up route unavailable");
    auto *goals = commitment_records(pending.route, {});
    if (!goals || pending.decision.based_on.agent != agent_id_ || task != pending.task ||
        saved.settlement_event != pending.settlement || !saved.reply_text ||
        digest_string(saved.user_text) != pending.input_digest ||
        digest_string(*saved.reply_text) != pending.reply_digest)
        return failure(ErrorCode::InvalidArgument, "follow-up receipt does not match turn");
    OperationContext op;
    op.session = pending.session;
    op.task = task;
    op.task_epoch = pending.epoch;
    op.operation = pending.operation;
    op.started_at = Timestamp::now();
    op.deadline = op.started_at.monotonic + 10s;
    const auto settled = DeliveredFollowUp::settle(
        *goals, {pending.runtime, pending.decision.based_on.owner},
        {saved.sequence, saved.settlement_event}, pending.decision, op,
        [&](const auto &, const auto &) { return authorized(pending.route); }, pending.answer,
        std::chrono::time_point_cast<std::chrono::milliseconds>(saved.recorded_at),
        *saved.reply_text);
    if (!settled)
        return settled.error();
    return settled.value().outcome;
}
Result<ConversationLoopResult> TurnEngine::execute_turn(ModelGateway &gateway,
                                                        ManagedTurnExecution turn,
                                                        std::string message,
                                                        const OperationContext &context) try {
    if (turn.follow_up)
        turn.follow_up->pending.reset();
    if (auto valid = validate_turn(turn, context); !valid)
        return valid.error();
    std::optional<FollowUpDecision> decision;
    std::vector<ContextItem> pending;
    std::optional<SocialTurn> social;
    std::vector<MemoryUseReceipt> uses;
    bool overflow = false;
    struct ResetBindings {
        ModelGateway &gateway;
        bool history = false;
        bool usage = false;
        ~ResetBindings() {
            if (history)
                gateway.set_context_supplier({});
            if (usage)
                gateway.set_memory_use_sink({});
        }
    } reset{gateway};
    if (turn.social || turn.record_memory_use) {
        if (gateway.has_memory_use_sink())
            return failure(ErrorCode::InvalidState, "conversation usage sink already bound");
        gateway.set_memory_use_sink([&](const MemoryUseReceipt &use) -> Result<void> {
            if (uses.size() >= turn.config.max_turns) {
                overflow = true;
                return failure(ErrorCode::ResourceExhausted, "memory use buffer is full");
            }
            uses.push_back(use);
            return {};
        });
        reset.usage = true;
    }
    if (turn.social || turn.prepare_presentation || turn.follow_up) {
        // Only immutable entries are shared. Never publish stack-bound callbacks to the host.
        auto local = std::make_shared<BuiltinToolRegistry>();
        {
            const std::lock_guard lock(turn.tools->mutex_);
            local->tools_ = turn.tools->tools_;
        }
        turn.tools = std::move(local);
    }
    if (turn.social) {
        social.emplace(*turn.social, *turn.social_principal, message);
        dialog_history::History empty_history;
        for (auto &tool : social->tools(message, empty_history)) {
            auto added = turn.tools->register_tool(std::move(tool.spec), std::move(tool.handler));
            if (!added)
                return added.error();
        }
    }
    if (turn.follow_up) {
        auto &[owner, route, output] = *turn.follow_up;
        const auto &p = route.principal;
        const auto &speaker = turn.social_principal;
        if (context.operation.is_nil() ||
            (speaker &&
             (speaker->user_id != p.user_id || speaker->tenant_id != p.tenant_id ||
              speaker->host_id != p.host_id || speaker->identity_version != p.identity_version)))
            return failure(ErrorCode::InvalidArgument, "invalid follow-up identity");
        const std::lock_guard lock(owner.admission_);
        if (owner.shutdown_ || !owner.dispatch_only_ || !owner.authorized(route))
            return failure(ErrorCode::PermissionDenied, "follow-up route unavailable");
        auto *goals = owner.commitment_records(route, {});
        if (!goals)
            return failure(ErrorCode::InvalidState, "missing follow-up service");
        auto snapshot = delegation_snapshot(*goals, owner.agent_id_, {p.tenant_id, p.user_id});
        if (!snapshot)
            return snapshot.error();
        auto items = dialog_commitment::recall(*goals, snapshot.value());
        if (!items)
            return items.error();
        pending = std::move(items).value();
        auto tool = dialog_commitment::select(decision, snapshot.value());
        if (auto added = turn.tools->register_tool(std::move(tool.spec), std::move(tool.handler));
            !added)
            return added.error();
    }
    if (turn.prepare_presentation) {
        const auto tools = turn.tools->exposed_tools();
        auto &output = turn.config.max_output_tokens_per_turn;
        const auto ceiling = output;
        if (auto ready = turn.prepare_presentation({tools, turn.spec.goal, output, turn.history});
            !ready)
            return ready.error();
        if (output == 0 || output > ceiling)
            return failure(ErrorCode::InvalidArgument, "invalid conversation output budget");
        if (auto valid = validate_turn(turn, context); !valid)
            return valid.error();
    }
    const auto *social_turn = social ? &*social : nullptr;
    if (turn.memory || !turn.settled_history.empty() || social_turn != nullptr ||
        !pending.empty()) {
        if (gateway.has_context_supplier())
            return failure(ErrorCode::InvalidState, "conversation context already bound");
        const auto profile = gateway.router().find(turn.spec.profile_id);
        if (!profile)
            return failure(ErrorCode::NotFound, "conversation profile unavailable");
        auto selected =
            dialog_history::recall_settled(turn, message, context, gateway.context_admission(),
                                           profile->capabilities.limits.max_context_tokens);
        if (!selected)
            return selected.error();
        gateway.set_context_supplier(
            [task = context.task, items = std::move(selected).value(),
             limits = gateway.context_admission(),
             supply = turn.memory ? turn.memory->context_supplier() : ModelContextSupplier{},
             pending = std::move(pending),
             social_turn](const ModelRequest &request,
                          const OperationContext &operation) -> Result<ModelContextSnapshot> {
                if (request.task_id != task)
                    return ModelContextSnapshot{};
                const bool include = is_builtin_conversation_request(request);
                auto snapshot = dialog_history::request_memory(supply, request, operation, include);
                if (!snapshot)
                    return snapshot.error();
                auto &model = snapshot.value();
                if (include) {
                    dialog_history::append_settled(model, items, limits);
                    model.candidates.insert(model.candidates.end(), pending.begin(), pending.end());
                    if (social_turn) {
                        const auto &extra = social_turn->context;
                        model.candidates.insert(model.candidates.end(), extra.candidates.begin(),
                                                extra.candidates.end());
                        model.memory_candidates.insert(model.memory_candidates.end(),
                                                       extra.memory_candidates.begin(),
                                                       extra.memory_candidates.end());
                    }
                }
                model.current = [operation, current = std::move(model.current)] {
                    return !operation.cancelled_or_expired(Timestamp::now()) &&
                           (!current || current());
                };
                return snapshot;
            });
        reset.history = true;
    }
    ConversationLoop loop(gateway, turn.config);
    // Retention tools borrow the current message until settlement.
    std::string queued_message;
    if (social || turn.follow_up)
        queued_message = message;
    else
        queued_message.swap(message);
    if (auto queued = loop.enqueue_user_message(std::move(queued_message)); !queued)
        return queued.error();
    auto result = execute_bound_turn(loop, turn, context);
    if (turn.follow_up && decision && result &&
        result.value().outcome == ConversationOutcome::Answered && !result.value().answer.empty() &&
        !context.cancelled_or_expired(Timestamp::now())) {
        const auto &reply = result.value();
        if (reply.answer_event.is_nil() || reply.settlement_event.is_nil())
            return failure(ErrorCode::DataLoss, "follow-up event correlation unavailable");
        turn.follow_up->pending = std::make_shared<PendingFollowUp>(PendingFollowUp{
            turn.follow_up->route, turn.runtime, turn.event_session, context.task,
            context.task_epoch, context.operation, reply.answer_event, reply.settlement_event,
            digest_string(message), digest_string(reply.answer), std::move(*decision)});
    }
    if (overflow)
        turn.diagnostic_sink("memory use buffer is full");
    const ModelContextSnapshot empty;
    auto usage_context = context;
    if (!usage_context.deadline)
        usage_context.deadline = Timestamp::now().monotonic + 2s;
    for (const auto &use : uses) {
        auto [work, advisory] = split_use(social ? social->context : empty, use);
        if (!work.records.empty() && (!turn.record_memory_use || !turn.record_memory_use(work)))
            turn.diagnostic_sink("memory usage write failed");
        if (!advisory.records.empty() &&
            !turn.social->store.record_memory_use(advisory, usage_context, [&] {
                return !usage_context.cancelled_or_expired(Timestamp::now());
            }))
            turn.diagnostic_sink("social memory usage write failed");
    }
    if (social && (social->selected || social->inferred || social->relationship) && result &&
        result.value().outcome == ConversationOutcome::Answered && !result.value().answer.empty()) {
        auto evidence = context;
        evidence.session = turn.event_session;
        std::vector<std::string> diagnostics;
        social->retain(*turn.events, turn.runtime, evidence, message, true, diagnostics);
        for (auto &diagnostic : diagnostics)
            turn.diagnostic_sink(std::move(diagnostic));
    }
    return result;
} catch (...) {
    return failure(ErrorCode::Internal, "embedded conversation failed");
}
Result<std::string> TurnEngine::run_turn(const ConversationRoute &route, std::string_view message,
                                         const OperationContext &context, Turn &state) {
    const auto &principal = route.principal;
    ConversationLoopConfig config;
    config.model_call_deadline = 60s;
    const auto profile = gateway_.router().find(model_profile_);
    if (!profile)
        return failure(ErrorCode::InvalidArgument, "conversation profile is unavailable");
    const auto &limits = profile->capabilities.limits;
    config.max_output_tokens_per_turn =
        std::min(config.max_output_tokens_per_turn, limits.max_output_tokens);
    if (social_)
        config.system_prompt = dialog_social::conversation_prompt();
    ConversationLoop loop(gateway_, config);
    const auto registered =
        coordinator_.register_sink(context.task, std::make_shared<ConversationLoopInputSink>(loop));
    auto result = Result<std::string>{failure(ErrorCode::Internal, "conversation task failed")};
    if (registered) {
        try {
            const auto memory = coordinator_.managed_memory_service();
            Result<MemoryAgentResult> recalled = MemoryAgentResult{};
            if (memory)
                recalled = host_detail::await_memory_job(coordinator_, principal, context,
                                                         MemoryAgentMode::Recall);
            if (!recalled) {
                result = recalled.error();
            } else {
                result =
                    executor_
                        .submit_auto([&]() -> Result<std::string> {
                            if (context.cancelled_or_expired(Timestamp::now()))
                                return failure(ErrorCode::Cancelled,
                                               "conversation turn lost admission");
                            dialog_history::History history;
                            if (history_index_) {
                                (void)dialog_history::advance(*history_index_, *events_, principal,
                                                              context);
                                history = dialog_history::recall(
                                    *history_index_, *events_, principal, context.session, message,
                                    limits.max_context_tokens, config.max_output_tokens_per_turn,
                                    static_cast<bool>(owned_));
                            }
                            std::optional<SocialTurn> social;
                            auto view = turn_tools(route, context);
                            if (!view)
                                return view.error();
                            auto registry = std::move(view).value();
                            auto add = [&](BuiltinToolRegistration tool) {
                                return registry->register_tool(std::move(tool.spec),
                                                               std::move(tool.handler));
                            };
                            if (social_) {
                                social.emplace(*social_, principal, message);
                                for (auto &tool : social->tools(message, history)) {
                                    if (auto added = add(std::move(tool)); !added)
                                        return added.error();
                                }
                            }
                            std::vector<ContextItem> pending;
                            if (auto *goals = commitment_records(route, context.session)) {
                                auto snapshot = delegation_snapshot(
                                    *goals, agent_id_, {principal.tenant_id, principal.user_id});
                                if (!snapshot)
                                    return snapshot.error();
                                auto items = dialog_commitment::recall(*goals, snapshot.value());
                                if (!items)
                                    return items.error();
                                pending = std::move(items).value();
                                if (auto added = add(dialog_commitment::select(state.commitment,
                                                                               snapshot.value()));
                                    !added)
                                    return added.error();
                            }
                            std::vector<MemoryUseReceipt> uses;
                            uses.reserve(config.max_turns);
                            const bool bind_context =
                                memory || history_index_ || social || !pending.empty();
                            struct ResetGateway {
                                ModelGateway &gateway;
                                bool bound;
                                ~ResetGateway() {
                                    if (bound) {
                                        gateway.set_memory_use_sink({});
                                        gateway.set_context_supplier({});
                                    }
                                }
                            } reset{gateway_, bind_context};
                            if (bind_context) {
                                gateway_.set_context_supplier(
                                    [&, supply = memory ? memory->context_supplier()
                                                        : ModelContextSupplier{}](
                                        const ModelRequest &request,
                                        const OperationContext &operation)
                                        -> Result<ModelContextSnapshot> {
                                        const bool include =
                                            !request.input.empty() &&
                                            request.input.front().provenance.source !=
                                                "mira.conversation.read.v1";
                                        auto supplied = dialog_history::request_memory(
                                            supply, request, operation, include);
                                        if (!supplied || !include)
                                            return supplied;
                                        auto &model = supplied.value();
                                        model.prepend_history = static_cast<bool>(history_index_);
                                        model.candidates.insert(model.candidates.end(),
                                                                history.items.begin(),
                                                                history.items.end());
                                        model.candidates.insert(model.candidates.end(),
                                                                pending.begin(), pending.end());
                                        if (social) {
                                            const auto &extra = social->context;
                                            model.candidates.insert(model.candidates.end(),
                                                                    extra.candidates.begin(),
                                                                    extra.candidates.end());
                                            model.memory_candidates.insert(
                                                model.memory_candidates.end(),
                                                extra.memory_candidates.begin(),
                                                extra.memory_candidates.end());
                                        }
                                        return supplied;
                                    });
                                gateway_.set_memory_use_sink(
                                    [&](const MemoryUseReceipt &use) -> Result<void> {
                                        if (uses.size() == config.max_turns)
                                            return failure(ErrorCode::ResourceExhausted,
                                                           "memory use buffer is full");
                                        uses.push_back(use);
                                        return {};
                                    });
                            }
                            const AgentLoopSpec spec{context.task, context.session,
                                                     context.task_epoch, "Answer the user message.",
                                                     model_profile_};
                            ManagedTurnExecution bound{
                                spec,        config,          events_,
                                runtime_id_, context.session, std::move(registry)};
                            auto outcome = execute_bound_turn(loop, bound, context);
                            if (!outcome)
                                return outcome.error();
                            if (context.cancelled())
                                return failure(ErrorCode::Cancelled,
                                               "conversation task was cancelled");
                            if (context.expired(Timestamp::now()))
                                return failure(ErrorCode::DeadlineExceeded,
                                               "conversation deadline elapsed");
                            const ModelContextSnapshot empty;
                            for (const auto &use : uses) {
                                const auto saved = record_use(coordinator_, principal,
                                                              social ? social->context : empty,
                                                              social ? &social_->store : nullptr,
                                                              use, context, state.diagnostics);
                                if (!saved)
                                    return saved.error();
                            }
                            const bool answered =
                                outcome.value().outcome == ConversationOutcome::Answered &&
                                !outcome.value().answer.empty();
                            if (social)
                                social->retain(*events_, runtime_id_, context, message, answered,
                                               state.diagnostics);
                            if (!answered)
                                return failure(ErrorCode::Unavailable,
                                               "conversation did not produce an answer: " +
                                                   outcome.value().safe_summary);
                            state.outcome = std::move(outcome).value();
                            return state.outcome->answer;
                        })
                        .get();
            }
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
void TurnEngine::record_turn(const ConversationRoute &route, const TaskSnapshot &task,
                             const OperationContext &context, ManagedTurnReceipt &receipt,
                             Turn &state) {
    auto *goals = commitment_records(route, context.session);
    if (!history_index_ && !(goals && state.commitment))
        return;
    try {
        executor_
            .submit_auto([&] {
                if (receipt.delivery == ReplyDelivery::Delivered && goals && state.commitment &&
                    state.outcome) {
                    const auto &principal = route.principal;
                    const auto saved = dialog_commitment::record(
                        *goals, runtime_, *events_,
                        {runtime_id_, {principal.tenant_id, principal.user_id}}, task,
                        *state.outcome, *state.commitment, context);
                    if (!saved) {
                        state.diagnostics.push_back("commitment-record rejected: " +
                                                    saved.error().safe_message);
                    } else {
                        receipt.needs_reconciliation = false;
                        const auto &decision = saved.value();
                        receipt.delegation = decision.outcome;
                        const auto &outcome = decision.outcome;
                        const auto detail =
                            outcome.obligation
                                ? std::string(outcome.recurring ? "plan=" : "goal=") +
                                      outcome.obligation->to_string()
                            : outcome.choice == DelegationChoice::Counter ? "counter"
                                                                          : "declined";
                        state.diagnostics.push_back("commitment-record " + detail +
                                                    " source=" + decision.answer.to_string());
                    }
                }
                if (history_index_) {
                    const auto through = dialog_history::advance(*history_index_, *events_,
                                                                 route.principal, context);
                    state.diagnostics.push_back(
                        "conversation-index session=" + context.session.to_string() +
                        " through=" + std::to_string(through));
                }
            })
            .get();
    } catch (...) {
        state.diagnostics.push_back("conversation post-settlement work did not finish");
    }
}
Result<TaskState> TurnEngine::settle(const InputDisposition &input, const OperationContext &context,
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

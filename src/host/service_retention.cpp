#include "service_storage.hpp"

#include <algorithm>
#include <charconv>

namespace mira {
namespace {
std::optional<Error> retention_interruption(const OperationContext &operation) {
    if (operation.cancelled())
        return service_error(ErrorCode::Cancelled, "input expiry cancelled");
    if (operation.expired(Timestamp::now()))
        return service_error(ErrorCode::DeadlineExceeded, "input expiry deadline reached");
    return {};
}

Result<bool> memory_recording_reached(const FileEventStore &events, RuntimeId runtime,
                                      const EventEnvelope &injection,
                                      const OperationContext &operation) {
    // The record checkpoint is written to a derived partition, so its local
    // sequence cannot be compared with a role-session sequence. The durable
    // completion receipt, however, is emitted in the memory work's bound role
    // session/task and carries the source watermark in that same coordinate
    // system. Only a completed Record job proves that the injected event has
    // passed the memory agent; a started/page checkpoint is still retryable.
    if (!injection.task_id)
        return false;
    EventSliceQuery query;
    query.session_id = injection.session_id;
    query.task_id = injection.task_id;
    query.event_type = "mira.memory-agent.completed.v1";
    query.after_sequence = 0;
    query.byte_limit = EventSliceQuery::max_byte_limit;
    for (;;) {
        if (auto stop = retention_interruption(operation))
            return *stop;
        auto page = events.read_slice(query);
        if (!page)
            return page.error();
        for (const auto &event : page.value().events) {
            if (auto stop = retention_interruption(operation))
                return *stop;
            if (event.runtime_id != runtime)
                continue;
            const auto data = parse_json(event.payload.data);
            if (!data)
                return service_error(ErrorCode::DataLoss, "invalid memory completion receipt");
            const auto *mode = data.value().find("mode");
            const auto *through = data.value().find("through_sequence");
            if (!mode || !mode->is_integer() || !through || !through->is_string())
                return service_error(ErrorCode::DataLoss,
                                     "memory completion receipt is incomplete");
            // MemoryAgentMode::Record is the stable value 1.
            if (*mode->as_integer() != 1)
                continue;
            SessionSequence position = 0;
            const auto &text = *through->as_string();
            const auto parsed = std::from_chars(text.data(), text.data() + text.size(), position);
            if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size())
                return service_error(ErrorCode::DataLoss, "invalid memory completion watermark");
            if (position >= injection.session_sequence)
                return true;
        }
        if (!page.value().has_more)
            return false;
        query.after_sequence = page.value().scanned_through;
        query.through_sequence = page.value().snapshot_through;
    }
}

Result<bool> role_loop_settled(const FileEventStore &events, RuntimeId runtime,
                               const EventEnvelope &injection, const OperationContext &operation) {
    if (!injection.task_id)
        return true;
    const auto data = parse_json(injection.payload.data);
    const auto *detail = data ? data.value().find("detail") : nullptr;
    const auto *run = detail ? detail->find("run") : nullptr;
    if (!run || !run->is_string())
        return service_error(ErrorCode::DataLoss, "missing role processing identity");
    EventSliceQuery query;
    query.session_id = injection.session_id;
    query.task_id = injection.task_id;
    query.after_sequence = injection.session_sequence;
    query.byte_limit = EventSliceQuery::max_byte_limit;
    query.event_type = "MiraAgentRoleLoopSettled";
    for (;;) {
        if (auto stop = retention_interruption(operation))
            return *stop;
        auto page = events.read_slice(query);
        if (!page)
            return page.error();
        for (const auto &event : page.value().events) {
            if (auto stop = retention_interruption(operation))
                return *stop;
            if (event.runtime_id != runtime)
                continue;
            const auto settled = parse_json(event.payload.data);
            const auto *settled_run = settled ? settled.value().find("run") : nullptr;
            if (settled_run && *settled_run == *run)
                return true;
        }
        if (!page.value().has_more)
            return false;
        query.after_sequence = page.value().scanned_through;
        query.through_sequence = page.value().snapshot_through;
    }
}

// A scheduled revisit borrows the accepted original until delivery, not just
// until the turn that scheduled it leaves the working context.
Result<std::set<EventId>> pending_revisits(const FileEventStore &events, RuntimeId runtime,
                                           const OperationContext &operation) {
    std::map<std::string, EventId> reminders;
    EventSliceQuery query;
    query.session_id = agent_role_session(runtime);
    query.byte_limit = EventSliceQuery::max_byte_limit;
    // Read only scheduling and delivery postings, both at the same log cutoff.
    for (const auto type : {"MiraAgentMessageScheduled", "MiraAgentMessageDelivered"}) {
        query.event_type = type;
        query.after_sequence = 0;
        for (;;) {
            if (auto stop = retention_interruption(operation))
                return *stop;
            auto page = events.read_slice(query);
            if (!page)
                return page.error();
            query.through_sequence = page.value().snapshot_through;
            for (const auto &event : page.value().events) {
                if (auto stop = retention_interruption(operation))
                    return *stop;
                const auto data = parse_json(event.payload.data);
                const auto *id = data ? data.value().find("message_id") : nullptr;
                if (!id || !id->is_string())
                    continue;
                if (event.payload.type == "MiraAgentMessageDelivered") {
                    reminders.erase(*id->as_string());
                    continue;
                }
                const auto *ref = data.value().find("input_reference");
                if (ref && ref->is_string()) {
                    if (auto receipt = EventId::parse(*ref->as_string()))
                        reminders.emplace(*id->as_string(), *receipt);
                }
            }
            if (!page.value().has_more)
                break;
            query.after_sequence = page.value().scanned_through;
        }
        if (reminders.empty())
            break;
    }
    std::set<EventId> inputs;
    for (const auto &[id, receipt] : reminders)
        inputs.insert(receipt);
    return inputs;
}

// Validate the complete family, including injections not orphaned by this
// particular memory purge. The SQLite owner stays serialized through erasure.
Result<std::vector<EventId>> related_injections(FileEventStore &events, RuntimeId runtime,
                                                const InjectedInput &input,
                                                const OperationContext &operation,
                                                const MemoryEventCleanup *cleanup) {
    std::vector<EventId> eligible;
    EventSliceQuery query;
    query.session_id = agent_role_session(runtime);
    query.event_type = "RoleMessageInjected";
    query.byte_limit = EventSliceQuery::max_byte_limit;
    const JsonValue digest{input.original.digest.to_string()};
    for (;;) {
        if (auto stop = retention_interruption(operation))
            return *stop;
        auto page = events.read_slice(query);
        if (!page)
            return page.error();
        for (const auto &event : page.value().events) {
            if (auto stop = retention_interruption(operation))
                return *stop;
            if (event.runtime_id != runtime || event.payload.data.empty())
                continue;
            const auto data = parse_json(event.payload.data);
            const auto *detail = data ? data.value().find("detail") : nullptr;
            const auto *source = detail ? detail->find("original_digest") : nullptr;
            if (!source || *source != digest)
                continue;
            auto sibling = injected_input(events, runtime, event);
            if (!sibling || !sibling.value() || sibling.value()->receipt != input.receipt)
                return service_error(ErrorCode::DataLoss, "inconsistent input injection");
            // At withdrawal intent time collect the complete set. Only the
            // post-commit pass may drop payloads, once each turn has settled.
            if (!cleanup) {
                eligible.push_back(event.event_id);
                continue;
            }
            auto settled = role_loop_settled(events, runtime, event, operation);
            if (!settled)
                return settled.error();
            if (!settled.value())
                return std::vector<EventId>{};
            if (cleanup->withdrawn) {
                eligible.push_back(event.event_id);
                continue;
            }
            auto recorded = memory_recording_reached(events, runtime, event, operation);
            if (!recorded)
                return recorded.error();
            if (!recorded.value())
                return std::vector<EventId>{};
            auto active = cleanup->referenced(event.event_id);
            if (!active)
                return active.error();
            if (active.value())
                return std::vector<EventId>{};
            eligible.push_back(event.event_id);
        }
        if (!page.value().has_more)
            return eligible;
        query.after_sequence = page.value().scanned_through;
        query.through_sequence = page.value().snapshot_through;
    }
}
} // namespace

Result<std::vector<EventId>> withdrawal_sources(FileEventStore &events, RuntimeId runtime,
                                                const MemoryRecord &record) {
    if (!record.social_attribute ||
        record.social_attribute->source != SocialAttributeSource::SelfReported ||
        record.provenance.empty() || record.scope.tenant_id != runtime.to_string() ||
        !record.scope.subject_id.starts_with(runtime.to_string() + "/"))
        return std::vector<EventId>{};
    // Only the primary citation is the speaker's statement. Other citations
    // may identify a peer without containing the withdrawn assertion.
    const auto found = events.find(record.provenance.front());
    if (!found)
        return found.error();
    if (!found.value() || found.value()->runtime_id != runtime ||
        found.value()->payload.type != "RoleMessageInjected" || found.value()->payload.data.empty())
        return std::vector<EventId>{};
    const auto input = injected_input(events, runtime, *found.value());
    if (!input)
        return input.error();
    if (!input.value())
        return std::vector<EventId>{};
    const auto *text = input.value()->message.find("content");
    if (!text || !text->is_string() ||
        text->as_string()->find(record.statement) == std::string::npos)
        return service_error(ErrorCode::DataLoss, "unmatched self-report source");
    return related_injections(events, runtime, *input.value(), make_control_context(), nullptr);
}

// The episode and its acknowledgement live in different stores. Until the
// matching result is acknowledged, replay still needs the prepared original.
Result<bool> publication_reclaimable(const FileEventStore &events, MemoryId record,
                                     std::span<const EventId> sources,
                                     const std::function<bool()> &stop) {
    const EventId prepared{record.value};
    if (std::find(sources.begin(), sources.end(), prepared) == sources.end())
        return true;
    const auto source = events.find(prepared);
    if (!source)
        return source.error();
    if (!source.value() || source.value()->payload.type != "MiraExternalPublicationPrepared")
        return true;
    for (const auto id : sources) {
        if (id == prepared)
            continue;
        const auto result = events.find(id);
        if (!result)
            return result.error();
        if (!result.value())
            continue;
        const auto &event = *result.value();
        const auto outcome = resolved_publication(event.payload);
        if (!outcome || outcome->operation.value != record.value ||
            event.runtime_id != source.value()->runtime_id ||
            event.session_id != source.value()->session_id ||
            event.task_id != source.value()->task_id)
            continue;
        EventSliceQuery query;
        query.session_id = event.session_id;
        query.task_id = event.task_id;
        query.after_sequence = event.session_sequence;
        query.event_type = "MiraExternalPublicationRemembered";
        const JsonValue expected{id.to_string()};
        for (;;) {
            if (stop && stop())
                return service_error(ErrorCode::Cancelled, "publication cleanup cancelled");
            const auto page = events.read_slice(query);
            if (!page)
                return page.error();
            for (const auto &ack : page.value().events) {
                if (ack.runtime_id != event.runtime_id || ack.task_id != event.task_id)
                    continue;
                const auto data = parse_json(ack.payload.data);
                const auto *receipt = data ? data.value().find("resolution_event_id") : nullptr;
                if (!receipt || !receipt->is_string())
                    return service_error(ErrorCode::DataLoss, "invalid publication memory receipt");
                if (*receipt == expected)
                    return true;
            }
            if (!page.value().has_more)
                return false;
            query.after_sequence = page.value().scanned_through;
            query.through_sequence = page.value().snapshot_through;
        }
    }
    return service_error(ErrorCode::DataLoss, "missing publication resolution");
}

Result<void> validate_memory_source(FileEventStore &events, FileArtifactStore &artifacts,
                                    EventId id) {
    auto event = events.find(id);
    if (!event)
        return event.error();
    if (!event.value() || event.value()->payload.type != "RoleMessageInjected")
        return {};
    if (!event.value()->payload.data.empty()) {
        auto input = injected_input(events, event.value()->runtime_id, *event.value());
        if (!input)
            return input.error();
        if (!input.value())
            return {};
        std::string reason;
        auto state = artifacts.inspect_commit(input.value()->original, &reason);
        if (!state)
            return state.error();
        if (state.value() == FileArtifactCommitState::Committed)
            return {};
        if (state.value() != FileArtifactCommitState::Erased || reason != forgotten_input)
            return service_error(ErrorCode::DataLoss, "missing or unrelated input original");
    }
    return service_error(ErrorCode::PermissionDenied, "memory input source is no longer available");
}

Result<std::vector<EventId>> erase_memory_payloads(FileEventStore &events,
                                                   FileArtifactStore &artifacts,
                                                   std::span<const EventId> ids,
                                                   InputRevisitFence &fence,
                                                   const MemoryEventCleanup &cleanup) {
    const auto &operation = cleanup.operation;
    std::vector<EventId> content, completed;
    std::optional<std::set<EventId>> revisits;
    std::uint64_t revision = 0;
    std::set<EventId> cleared;
    for (auto id : ids) {
        if (auto stop = retention_interruption(operation))
            return *stop;
        auto event = events.find(id);
        if (!event)
            return event.error();
        if (!event.value() || event.value()->payload.data.empty() || cleared.contains(id)) {
            if (!cleanup.expected_receipt)
                completed.push_back(id);
            continue;
        }
        const auto &payload = event.value()->payload;
        if (payload.type == "RoleMessageInjected") {
            const auto runtime = event.value()->runtime_id;
            auto input = injected_input(events, runtime, *event.value());
            if (!input)
                return input.error();
            if (input.value()) {
                if (cleanup.expected_receipt && *cleanup.expected_receipt != input.value()->receipt)
                    return service_error(ErrorCode::DataLoss, "inconsistent input receipt");
                if (!revisits) {
                    {
                        std::unique_lock gate(fence.mutex, std::try_to_lock);
                        if (!gate)
                            continue;
                        revision = fence.revision;
                    }
                    auto pending = pending_revisits(events, runtime, operation);
                    if (!pending)
                        return pending.error();
                    revisits = std::move(pending).value();
                }
                if (revisits->contains(input.value()->receipt))
                    continue;
                auto siblings =
                    related_injections(events, runtime, *input.value(), operation, &cleanup);
                if (!siblings)
                    return siblings.error();
                if (siblings.value().empty())
                    continue;
                const auto &ref = input.value()->original;
                std::string reason;
                auto before = artifacts.inspect_commit(ref, &reason);
                if (!before)
                    return before.error();
                if (before.value() != FileArtifactCommitState::Committed &&
                    !(before.value() == FileArtifactCommitState::Erased &&
                      reason == forgotten_input))
                    return service_error(ErrorCode::DataLoss,
                                         "missing or unrelated input original");
                if (auto stop = retention_interruption(operation))
                    return *stop;
                {
                    std::unique_lock gate(fence.mutex, std::try_to_lock);
                    if (!gate || fence.revision != revision)
                        continue;
                    auto erased = artifacts.erase({ref.id, forgotten_input});
                    if (!erased)
                        return erased.error();
                }
                cleared.insert(siblings.value().begin(), siblings.value().end());
                completed.push_back(id);
                continue;
            }
        }
        if (cleanup.expected_receipt || cleanup.withdrawn)
            return service_error(ErrorCode::DataLoss, "missing input injection");
        // Preserve the text-free receipts used to reconstruct pending work.
        if (payload.type != accepted_type && payload.type != "MiraExternalPublicationPrepared" &&
            payload.type != "MiraExternalPublicationRemembered" &&
            payload.type != "MiraAgentRoleLoopSettled" && !resolved_publication(payload))
            content.push_back(id);
        completed.push_back(id);
    }
    if (auto stop = retention_interruption(operation))
        return *stop;
    content.insert(content.end(), cleared.begin(), cleared.end());
    if (auto cleared_payloads = events.erase_payloads(content); !cleared_payloads)
        return cleared_payloads.error();
    return completed;
}

Result<std::size_t> ServiceStorage::expire_unselected_inputs(std::chrono::milliseconds retention,
                                                             const OperationContext &operation,
                                                             SessionSequence *after) {
    if (retention.count() <= 0)
        return service_error(ErrorCode::InvalidArgument, "input retention must be positive");
    if (auto stop = retention_interruption(operation))
        return *stop;
    // The service drains this producer before closing the stores. Scan only
    // committed receipts. Never serialize incoming messages behind history I/O.
    if (!events || !artifacts || !memory)
        return service_error(ErrorCode::InvalidState, "service storage is closed");

    const auto now = Timestamp::now().wall;
    const auto expire_one = [&](const EventEnvelope &accepted) -> Result<bool> {
        auto original = intake_reference(accepted, runtime_id);
        if (!original)
            return original.error();
        const JsonValue digest{original.value().digest.to_string()};
        EventSliceQuery injections;
        injections.session_id = accepted.session_id;
        injections.after_sequence = accepted.session_sequence;
        injections.event_type = "RoleMessageInjected";
        injections.byte_limit = EventSliceQuery::max_byte_limit;
        for (;;) {
            if (auto stop = retention_interruption(operation))
                return *stop;
            auto found = events->read_slice(injections);
            if (!found)
                return found.error();
            for (const auto &event : found.value().events) {
                if (auto stop = retention_interruption(operation))
                    return *stop;
                if (event.runtime_id != runtime_id)
                    continue;
                const auto data = parse_json(event.payload.data);
                const auto *detail = data ? data.value().find("detail") : nullptr;
                const auto *source = detail ? detail->find("original_digest") : nullptr;
                if (!source || *source != digest)
                    continue;
                // Only identify the family here. The SQLite owner rechecks
                // all members together immediately before invalidation.
                return memory->expire_input(event.event_id, accepted.event_id, operation);
            }
            if (!found.value().has_more)
                break;
            injections.after_sequence = found.value().scanned_through;
            injections.through_sequence = found.value().snapshot_through;
        }
        return false;
    };

    EventSliceQuery query;
    query.session_id = agent_role_session(runtime_id);
    query.event_type = accepted_type;
    query.recorded_before = now - retention;
    query.after_sequence = after ? *after : 0;
    query.byte_limit = EventSliceQuery::max_byte_limit;
    std::size_t forgotten = 0;
    for (;;) {
        if (auto stop = retention_interruption(operation))
            return *stop;
        auto page = events->read_slice(query);
        if (!page)
            return page.error();
        for (const auto &accepted : page.value().events) {
            if (auto stop = retention_interruption(operation))
                return *stop;
            auto expired = expire_one(accepted);
            if (!expired)
                return expired.error();
            forgotten += expired.value() ? 1U : 0U;
            if (after)
                *after = accepted.session_sequence;
        }
        // One bounded page per periodic tick. Reconsider protected receipts
        // after wrapping. An interrupted item never advances the cursor.
        if (after) {
            *after = page.value().has_more ? page.value().scanned_through : 0;
            return forgotten;
        }
        if (!page.value().has_more)
            return forgotten;
        query.after_sequence = page.value().scanned_through;
        query.through_sequence = page.value().snapshot_through;
    }
}

} // namespace mira

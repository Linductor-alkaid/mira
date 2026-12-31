#include "memory_agent_support.hpp"

#include <algorithm>

namespace mira {
using memory_agent_support::error;
namespace {
constexpr auto preparing = "mira.memory-agent.selection-prepared.v1";
constexpr auto cleaned = "mira.memory-agent.selection-cleaned.v1";
constexpr auto selected = "mira.memory-agent.selected.v1";
constexpr auto settled = "mira.memory-agent.selection-settled.v1";

Error invalid_selection() {
    return error(ErrorCode::DataLoss, "memory selection is incomplete or corrupt");
}

Result<void> register_selection(IEventStore &events, RuntimeId runtime, const char *type,
                                const ArtifactDescriptor &ref) {
    AppendRequest request;
    request.event_id = EventId::generate();
    request.runtime_id = runtime;
    request.session_id = memory_agent_support::control_partition();
    request.payload = {type, to_json_string(json_artifact_reference(ref)), EventClass::Critical};
    request.required = Durability::ProcessCrash;
    auto receipt = events.append(request);
    if (!receipt)
        return receipt.error();
    if (receipt.value().achieved < request.required)
        return error(ErrorCode::DataLoss, "memory selection registration is not durable");
    return {};
}

// Event numbers are local to a session. The integrity digest also binds the original
// runtime, task, event id, type and payload. Never substitute another event at that slot.
enum class Evidence { Present, Missing, Cleared };
Result<Evidence> evidence_present(IEventStore &events, const JsonValue &source, EventId id) {
    const auto *session = source.find("session");
    const auto *sequence = source.find("sequence");
    const auto *digest = source.find("digest");
    auto parsed =
        session && session->is_string() ? SessionId::parse(*session->as_string()) : std::nullopt;
    if (!parsed || !sequence || !sequence->is_integer() || *sequence->as_integer() <= 0 ||
        !digest || !digest->is_string())
        return invalid_selection();
    const auto at = static_cast<SessionSequence>(*sequence->as_integer());
    auto page = events.read({*parsed, at - 1, 1});
    if (!page)
        return page.error();
    if (page.value().events.empty())
        return Evidence::Missing;
    const auto &event = page.value().events.front();
    if (event.session_id != *parsed || event.session_sequence != at || event.event_id != id)
        return Evidence::Missing;
    // Redaction keeps the envelope and clears only the payload. A missing
    // event or a different nonempty digest must still hold this selection.
    if (event.payload.type == "RoleMessageInjected" && event.payload.data.empty())
        return Evidence::Cleared;
    return event.integrity.to_string() == *digest->as_string() ? Evidence::Present
                                                              : Evidence::Missing;
}
} // namespace

Result<ArtifactId> MemoryAgentService::State::save_selection(std::vector<MemoryCandidate> &items,
                                                             std::span<const EventEnvelope> input,
                                                             const Positions &positions,
                                                             const Timestamp &now) {
    if (!config.artifacts)
        return error(ErrorCode::InvalidState, "durable selection requires memory artifacts");
    JsonValue::Array rows, ends;
    JsonValue::Object sources;
    std::set<EventId> cited;
    for (auto &item : items) {
        auto &record = item.proposed;
        // A rejected body must not survive even in the temporary artifact. The
        // normal pass still reports this rejection to the caller.
        if (config.consolidation.content_rejection(record, item.model_assisted ||
                                                               is_social_assertion(record.kind)))
            continue;
        if (item.model_assisted) {
            record.recorded_at =
                std::chrono::time_point_cast<std::chrono::system_clock::duration>(now.wall);
            record.validity.valid_from = record.recorded_at;
        }
        // Both ids are generated here in Mira, never supplied by the model. The
        // mutation keeps its identity even if the claim merges into another record.
        item.selection_id = MutationId{record.id.value};
        cited.insert(record.provenance.begin(), record.provenance.end());
        rows.emplace_back(JsonValue::Object{{"model", item.model_assisted},
                                            {"record", memory_record_to_json(record)}});
    }
    for (const auto &event : input) {
        if (cited.contains(event.event_id))
            sources.emplace_back(event.event_id.to_string(),
                                 JsonValue::Object{{"session", event.session_id.to_string()},
                                                   {"sequence", event.session_sequence},
                                                   {"digest", event.integrity.to_string()}});
    }
    for (const auto &[partition, cursor] : positions)
        ends.emplace_back(JsonValue::Object{{"partition", partition.to_string()},
                                            {"through", cursor.through},
                                            {"snapshot", cursor.snapshot.value_or(0)}});
    const auto body = to_json_string(JsonValue::Object{
        {"attempt", OperationId::generate().to_string()},
        {"items", std::move(rows)}, {"sources", std::move(sources)}, {"ends", std::move(ends)}});
    ArtifactWriteSpec spec;
    spec.media_type = "application/json";
    spec.encoding = ArtifactEncoding::Utf8;
    spec.sensitivity = Sensitivity::Sensitive;
    spec.content_schema = {1, 0};
    auto writer = config.artifacts->begin(spec);
    if (!writer)
        return writer.error();
    if (auto written = writer.value().write(body.data(), body.size()); !written)
        return written.error();
    std::optional<ArtifactDescriptor> expected;
    if (config.plan_selection) {
        auto planned = config.plan_selection(writer.value());
        if (!planned)
            return planned.error();
        expected = planned.value();
        if (auto saved = register_selection(*events, runtime, preparing, *expected); !saved)
            return saved.error();
    }
    auto ref = config.artifacts->commit(writer.value());
    if (!ref)
        return ref.error();
    if (expected && json_artifact_reference(*expected) != json_artifact_reference(ref.value()))
        return invalid_selection();
    if (auto saved = register_selection(*events, runtime, selected, ref.value()); !saved)
        return saved.error();
    selections.emplace(ref.value().id, ref.value());
    return ref.value().id;
}

Result<void> MemoryAgentService::State::restore_selection(const EventEnvelope &event) {
    const auto &type = event.payload.type;
    if (event.runtime_id != runtime ||
        (type != selected && type != settled && type != preparing && type != cleaned))
        return {};
    const auto body = parse_json(event.payload.data);
    auto ref = body ? sensitive_json_artifact(body.value()) : std::nullopt;
    if (!ref)
        return invalid_selection();
    const auto id = ref->id;
    const auto matches = [&](const ArtifactDescriptor &known) {
        return known.digest == ref->digest && known.byte_size == ref->byte_size;
    };
    const auto pending = selection_cleanup.find(id);
    if (pending != selection_cleanup.end() && !matches(pending->second.ref))
        return invalid_selection();
    if (type == selected) {
        selection_cleanup.erase(id);
        selections.emplace(id, *ref);
    } else if (type == settled) {
        const auto entry = selections.find(id);
        if (entry == selections.end() || !matches(entry->second))
            return invalid_selection();
        selections.erase(entry);
        if (config.plan_selection)
            selection_cleanup[id] = {*ref, true};
    } else if (type == preparing) {
        if (selections.contains(id))
            return invalid_selection();
        selection_cleanup[id] = {*ref, false};
    } else {
        selection_cleanup.erase(id);
    }
    return {};
}

Result<void> MemoryAgentService::State::clean_selections() {
    // Only after the whole log has been read can a prepare without a
    // corresponding selection be distinguished from recoverable work.
    while (!selection_cleanup.empty()) {
        const auto &[id, pending] = *selection_cleanup.begin();
        if (!config.artifacts || !config.selection_exists || selections.contains(id))
            return invalid_selection();
        const auto exists = config.selection_exists(pending.ref);
        if (!exists)
            return exists.error();
        if (!exists.value() && pending.committed)
            return invalid_selection();
        if (exists.value()) {
            auto erased = config.artifacts->erase({id, "memory-selection-settled"});
            if (!erased)
                return erased.error();
            if (!erased.value().payload_erased || !erased.value().tombstone_written)
                return error(ErrorCode::DataLoss, "selection cleanup incomplete");
        }
        if (auto saved = register_selection(*events, runtime, cleaned, pending.ref); !saved)
            return saved;
        selection_cleanup.erase(selection_cleanup.begin());
    }
    return {};
}

Result<void> MemoryAgentService::State::finish_selection(ArtifactId id) {
    const auto ref = selections.at(id);
    if (auto saved = register_selection(*events, runtime, settled, ref); !saved)
        return saved;
    selections.erase(id);
    if (config.plan_selection) {
        selection_cleanup[id] = {ref, true};
        return clean_selections();
    }
    auto erased = config.artifacts->erase({id, "memory-selection-settled"});
    if (!erased || !erased.value().payload_erased)
        return error(ErrorCode::DataLoss, "settled memory selection cleanup failed");
    return {};
}

Result<void> MemoryAgentService::State::resume_selections(Job *job) {
    if (auto result = clean_selections(); !result)
        return result;
    if (selections.empty())
        return {};
    if (!config.artifacts)
        return error(ErrorCode::InvalidState, "memory selection artifacts are unavailable");
    const auto current = job ? record_positions(*job, {}) : Positions{};
    for (auto it = selections.begin(); it != selections.end();) {
        const auto ref = (it++)->second;
        auto reader = config.artifacts->open(ref);
        if (!reader)
            return reader.error();
        const auto &bytes = reader.value().bytes();
        const std::string_view text(reinterpret_cast<const char *>(bytes.data()), bytes.size());
        if (bytes.size() != ref.byte_size || digest_string(text) != ref.digest)
            return invalid_selection();
        const auto decoded = parse_json(text);
        const auto *ends = decoded ? decoded.value().find("ends") : nullptr;
        const auto *items = decoded ? decoded.value().find("items") : nullptr;
        const auto *sources = decoded ? decoded.value().find("sources") : nullptr;
        if (!ends || !ends->as_array() || ends->as_array()->empty() || !items ||
            !items->as_array() || !sources || !sources->is_object())
            return invalid_selection();
        Positions positions;
        for (const auto &end : *ends->as_array()) {
            const auto *partition = end.find("partition");
            const auto *through = end.find("through");
            const auto *snapshot = end.find("snapshot");
            auto id = partition && partition->is_string()
                          ? SessionId::parse(*partition->as_string())
                          : std::nullopt;
            if (!id || !through || !through->is_integer() || *through->as_integer() < 0 ||
                !snapshot || !snapshot->is_integer() || *snapshot->as_integer() < 0)
                return invalid_selection();
            auto &cursor = positions[*id];
            cursor.through = static_cast<SessionSequence>(*through->as_integer());
            if (*snapshot->as_integer() > 0)
                cursor.snapshot = static_cast<SessionSequence>(*snapshot->as_integer());
        }
        if (job && std::ranges::none_of(positions,
                                        [&](const auto &p) { return current.contains(p.first); }))
            continue;
        bool pending = false;
        auto policy = config.consolidation;
        policy.allow_model_import_exemption = false;
        const MemoryConsolidator consolidator{policy};
        for (const auto &row : *items->as_array()) {
            if (job &&
                (job->cancelled.load() || job->context.cancelled_or_expired(Timestamp::now())))
                return error(ErrorCode::Cancelled, "memory selection retry interrupted");
            const auto *record = row.find("record");
            const auto *model = row.find("model");
            if (!record || !model || !model->is_boolean())
                return invalid_selection();
            auto parsed = memory_record_from_json(*record);
            if (!parsed || parsed.value().provenance.empty())
                return invalid_selection();
            MemoryCandidate item;
            item.proposed = std::move(parsed).value();
            item.model_assisted = *model->as_boolean();
            item.selection_id = MutationId{item.proposed.id.value};
            item.evidence = item.proposed.provenance;
            const auto scope = item.proposed.scope;
            const auto key = memory_agent_support::scope_key(scope);
            if (blocked_scopes.contains(key))
                continue;
            if (record_forget_holds.contains(key)) {
                pending = true;
                continue;
            }
            auto receipt = memory->mutation_receipt(*item.selection_id, scope);
            if (!receipt)
                return receipt.error();
            if (receipt.value())
                continue;
            bool complete = true, cleared = false;
            for (auto event : item.evidence) {
                const auto *source = sources->find(event.to_string());
                // A published deterministic fact may itself attest a prior event
                // outside this page. Every model citation must be in the page.
                if (!source && !item.model_assisted && !is_social_assertion(item.proposed.kind) &&
                    event != item.evidence.front())
                    continue;
                if (!source)
                    return invalid_selection();
                auto present = evidence_present(*events, *source, event);
                if (!present)
                    return present.error();
                if (present.value() == Evidence::Cleared) {
                    cleared = true;
                    break;
                }
                if (present.value() == Evidence::Missing)
                    complete = false;
            }
            if (cleared)
                continue;
            if (!complete) {
                pending = true;
                continue;
            }
            auto result =
                consolidator.consolidate_bound(*memory, {std::move(item)}, Timestamp::now());
            if (!result)
                return result.error();
            if (job && result.value().recording_counts().applied != 0) {
                if (auto refreshed = refresh_after_record(*job); !refreshed)
                    return refreshed;
            }
            pending |= memory_agent_support::record_page_needs_retry(result.value());
        }
        if (pending) {
            if (job)
                return error(ErrorCode::Unavailable,
                             "selected memory still requires evidence or a write receipt");
            continue;
        }
        if (auto saved = save_source_cursors(positions); !saved)
            return saved;
        if (auto finished = finish_selection(ref.id); !finished)
            return finished;
    }
    return {};
}
} // namespace mira

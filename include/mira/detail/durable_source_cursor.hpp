#pragma once

#include <mira/event_store.hpp>

#include <algorithm>
#include <charconv>

namespace mira::memory_recording_detail {

// Shared Core/Workflow implementation of typed memory source progress.
inline Id128 cursor_identity(std::string_view key) {
    const auto digest = digest_string(key);
    Id128::Bytes bytes{};
    std::copy_n(digest.bytes.begin(), bytes.size(), bytes.begin());
    return Id128{bytes};
}

struct DurableSourceCursor final {
    std::string_view type;
    RuntimeId runtime;
    SessionId partition;
    std::string_view error_domain;

    Result<SessionSequence> read(const IEventStore &events) const {
        EventSliceQuery query;
        query.session_id = partition;
        query.limit = 1;
        query.scan_limit = 1;
        query.byte_limit = 128;
        const auto first = events.read_slice(query);
        if (!first)
            return first.error();
        const auto head = first.value().snapshot_through;
        if (head == 0) {
            if (first.value().scanned_through != 0 || first.value().has_more ||
                !first.value().events.empty())
                return invalid("memory source cursor is invalid");
            return SessionSequence{0};
        }
        query.after_sequence = head - 1;
        query.through_sequence = head;
        const auto latest = events.read_slice(query);
        if (!latest)
            return latest.error();
        const auto &page = latest.value();
        if (page.events.size() != 1 || page.has_more || page.snapshot_through != head ||
            page.scanned_through != head)
            return invalid("memory source cursor is invalid");
        const auto &event = page.events.front();
        if (event.session_id != partition || event.runtime_id != runtime ||
            event.session_sequence != head || event.task_id || event.task_sequence ||
            event.payload.type != type || event.payload.classification != EventClass::Critical)
            return invalid("memory source cursor is invalid");
        SessionSequence through = 0;
        const auto &encoded = event.payload.data;
        const auto *end = encoded.data() + encoded.size();
        const auto parsed = std::from_chars(encoded.data(), end, through);
        if (parsed.ec != std::errc{} || parsed.ptr != end || through == 0 ||
            event.event_id != event_id(through))
            return invalid("memory source cursor is invalid");
        return through;
    }

    Result<void> commit(IEventStore &events, SessionSequence through) const {
        const AppendRequest request{
            event_id(through),
            runtime,
            partition,
            {},
            {std::string(type), std::to_string(through), EventClass::Critical},
            0,
            Durability::ProcessCrash};
        const auto saved = events.append(request);
        if (!saved)
            return saved.error();
        const auto &receipt = saved.value();
        if (receipt.event_id != request.event_id || receipt.session_sequence == 0 ||
            receipt.task_sequence || receipt.achieved < Durability::ProcessCrash)
            return invalid("memory source cursor was not confirmed");
        return {};
    }

  private:
    [[nodiscard]] EventId event_id(SessionSequence through) const {
        return EventId{cursor_identity(std::string(type) + ':' + partition.to_string() + ':' +
                                       std::to_string(through))};
    }

    [[nodiscard]] Error invalid(const char *message) const {
        Error error;
        error.code = ErrorCode::DataLoss;
        error.domain = error_domain;
        error.safe_message = message;
        return error;
    }
};

inline bool valid_source_page(const EventSliceQuery &query, const EventSlicePage &page) {
    return page.scanned_through >= query.after_sequence &&
           page.scanned_through <= page.snapshot_through &&
           (!query.through_sequence || page.snapshot_through == *query.through_sequence) &&
           page.has_more == (page.scanned_through < page.snapshot_through) &&
           (!page.has_more || page.scanned_through > query.after_sequence) &&
           page.events.size() <= query.limit;
}

} // namespace mira::memory_recording_detail

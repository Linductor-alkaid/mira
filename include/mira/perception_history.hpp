#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace mira::perception {

// Source filtering and consumer attention must agree on lifecycle events.
template <class Event, class Region> bool relevant(const Event &e, const Region &r) {
    return e.kind == "appeared" || e.kind == "disappeared" || e.kind == "source_reset" ||
           e.kind == "observed_unconfirmed" ||
           (e.x < r.x + r.width && r.x < e.x + e.width && e.y < r.y + r.height &&
            r.y < e.y + e.height);
}

// One serial owner per authorized source. Event and Preview are adapter value
// types. Snapshots contain historical evidence only, never input authority.
template <class Event, class Preview> class History {
    using Clock = std::chrono::steady_clock;
    using Time = Clock::time_point;
    struct Entry {
        Event event;
        std::optional<Time> read;
    };
    struct Frame {
        std::shared_ptr<const Preview> preview;
        std::size_t bytes;
        std::optional<Time> read;
    };
    struct Region {
        double x, y, width, height;
    };
    std::vector<Entry> entries_;
    std::vector<Frame> frames_;
    std::optional<Region> focus_;
    std::uint64_t next_ = 0, dropped_ = 0, filtered_ = 0, epoch_ = 0, upstream_dropped_ = 0;
    std::uint64_t gap_generation_ = 0;
    bool resync_ = false, active_ = false;

    std::size_t journal_bytes() const {
        std::size_t n = 0;
        for (const auto &e : entries_)
            n +=
                sizeof(Entry) + e.event.kind.size() + e.event.text.size() + e.event.frame_id.size();
        return n;
    }

  public:
    static constexpr std::size_t max_frame_bytes = 1u << 20;
    struct Snapshot {
        std::uint64_t newest, oldest, source_epoch, gap_generation, dropped, filtered;
        bool resync;
        std::size_t journal_bytes, preview_bytes;
        std::vector<Event> events;
        std::vector<std::pair<std::string, std::weak_ptr<const Preview>>> previews;
    };
    struct SampleStatus {
        bool accepted, changed_source, gap;
    };

    History() = default;
    History(const History &) = delete;
    History &operator=(const History &) = delete;
    void focus(double x, double y, double width, double height) {
        focus_ = Region{x, y, width, height};
    }
    void mark_gap() {
        ++gap_generation_;
        resync_ = true;
    }
    void clear() {
        if (epoch_)
            mark_gap();
        entries_.clear();
        frames_.clear();
        focus_.reset();
        active_ = false;
    }
    std::uint64_t source_epoch() const { return epoch_; }
    // Only the source owner advances the epoch. Late recognition can append
    // within the current epoch, but must never rewind the source or its counters.
    [[nodiscard]] SampleStatus begin_sample(std::uint64_t epoch, std::uint64_t lost, bool resync) {
        if (!epoch || epoch < epoch_)
            return {false, false, false};
        const bool changed = epoch_ && epoch != epoch_;
        if (changed) {
            clear();
            ++dropped_;
            upstream_dropped_ = 0;
        }
        epoch_ = epoch;
        active_ = true;
        const bool gap = resync || lost > upstream_dropped_;
        if (lost > upstream_dropped_)
            dropped_ += lost - upstream_dropped_;
        upstream_dropped_ = lost;
        if (gap)
            mark_gap();
        return {true, changed, changed || gap};
    }
    void collect(Time now) {
        std::erase_if(entries_, [&](const Entry &e) {
            const bool expired = e.read ? now - *e.read >= std::chrono::seconds(60)
                                        : now - e.event.observed_at >= std::chrono::seconds(120);
            if (expired && !e.read)
                ++dropped_;
            return expired;
        });
        std::erase_if(frames_, [&](const Frame &f) {
            return now - f.preview->observed_at >= std::chrono::seconds(120) ||
                   (f.read && now - *f.read >= std::chrono::seconds(60));
        });
    }
    // Pixel bytes are the allocation capacity, supplied by the adapter. The
    // event remains useful even if the corresponding image cannot be retained.
    bool append(std::vector<Event> events, std::shared_ptr<const Preview> preview,
                std::size_t pixel_bytes, Time now) {
        if (!active_)
            return false;
        collect(now);
        const auto observed = preview ? preview->observed_at : now;
        if (preview && (preview->id.empty() || preview->id.size() > 256 ||
                        pixel_bytes > max_frame_bytes || !pixel_bytes))
            preview.reset();
        bool retained = false;
        for (auto &e : events) {
            if (e.source_epoch && e.source_epoch != epoch_)
                continue;
            if (focus_ && !relevant(e, *focus_)) {
                ++filtered_;
                continue;
            }
            if (e.kind.size() > 64 || e.text.size() > 256 ||
                now - observed >= std::chrono::seconds(120)) {
                ++dropped_;
                mark_gap();
                continue;
            }
            e.source_epoch = epoch_;
            e.kind = std::string(e.kind);
            e.text = std::string(e.text);
            e.frame_id = preview ? preview->id : std::string{};
            e.sequence = ++next_;
            e.observed_at = observed;
            entries_.push_back({std::move(e), std::nullopt});
            retained = true;
            while (entries_.size() > 256 || journal_bytes() > 256 * 1024) {
                if (!entries_.front().read)
                    ++dropped_;
                entries_.erase(entries_.begin());
            }
        }
        if (retained && preview) {
            auto existing = std::find_if(frames_.begin(), frames_.end(), [&](const Frame &f) {
                return f.preview->id == preview->id;
            });
            if (existing != frames_.end())
                existing->read.reset();
            else {
                if (frames_.size() == 8)
                    frames_.erase(frames_.begin());
                frames_.push_back({std::move(preview), pixel_bytes, std::nullopt});
            }
        }
        return retained;
    }
    void acknowledge(std::uint64_t cursor, Time now) {
        if (cursor > next_)
            return;
        if (cursor == next_)
            resync_ = false;
        for (auto &e : entries_)
            if (e.event.sequence <= cursor && !e.read)
                e.read = now;
        for (auto &f : frames_) {
            const bool unread = std::any_of(entries_.begin(), entries_.end(), [&](const Entry &e) {
                return e.event.frame_id == f.preview->id && !e.read;
            });
            if (!unread && !f.read)
                f.read = now;
        }
    }
    void acknowledge_frame(const std::string &id) {
        std::erase_if(frames_, [&](const Frame &f) { return f.preview->id == id; });
    }
    [[nodiscard]] Snapshot snapshot() const {
        Snapshot out{next_,    entries_.empty() ? next_ + 1 : entries_.front().event.sequence,
                     epoch_,   gap_generation_,
                     dropped_, filtered_,
                     resync_,  journal_bytes(),
                     0,        {},
                     {}};
        out.events.reserve(entries_.size());
        for (const auto &e : entries_)
            out.events.push_back(e.event);
        for (const auto &f : frames_) {
            out.previews.emplace_back(f.preview->id, f.preview);
            out.preview_bytes += f.bytes;
        }
        return out;
    }
};
} // namespace mira::perception

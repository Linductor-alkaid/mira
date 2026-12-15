#include "support/test.hpp"
#include <mira/perception_history.hpp>

namespace {
using Time = std::chrono::steady_clock::time_point;
struct Event {
    std::uint64_t sequence = 0, source_epoch = 0;
    std::string kind = "changed", text, frame_id;
    double x = 12, y = 12, width = 8, height = 8;
    Time observed_at{};
};
struct Preview {
    std::string id;
    Time observed_at;
};
using History = mira::perception::History<Event, Preview>;
} // namespace

int main() {
    using namespace std::chrono_literals;
    History h;
    const Time now{};
    Event event;
    MIRA_CHECK(!h.begin_sample(0, 0, false).accepted);
    MIRA_CHECK(h.begin_sample(1, 0, false).accepted);
    h.focus(0, 0, 10, 10);
    MIRA_CHECK(!h.append({event}, {}, 0, now));
    event.kind = "appeared";
    auto preview = std::make_shared<Preview>("frame", now);
    MIRA_CHECK(h.append({event}, preview, 80, now));
    MIRA_CHECK(h.append({event}, preview, 80, now + 1s));
    preview.reset();
    const auto view = h.snapshot();
    MIRA_CHECK(view.previews.size() == 1 && view.preview_bytes == 80 && view.filtered == 1);
    MIRA_CHECK(view.events.back().observed_at == now && view.newest == 2);
    h.acknowledge(1, now + 1s);
    h.collect(now + 61s);
    MIRA_CHECK(h.snapshot().oldest == 2 && !view.previews.front().second.expired());
    h.acknowledge(2, now + 62s);
    h.collect(now + 120s);
    MIRA_CHECK(view.previews.front().second.expired() && h.snapshot().events.size() == 1);
    h.collect(now + 122s);
    MIRA_CHECK(h.snapshot().events.empty() && h.snapshot().dropped == 0);
    MIRA_CHECK(h.begin_sample(1, 3, false).gap);
    MIRA_CHECK(!h.begin_sample(1, 3, false).gap && h.snapshot().dropped == 3);
    h.acknowledge(3, now);
    MIRA_CHECK(h.snapshot().resync);
    h.acknowledge(2, now);
    MIRA_CHECK(!h.snapshot().resync);
    for (int n = 0; n < 260; ++n)
        MIRA_CHECK(h.append({event}, std::make_shared<Preview>(std::to_string(n), now),
                            History::max_frame_bytes, now));
    const auto full = h.snapshot();
    MIRA_CHECK(full.events.size() == 256 && full.dropped == 7 && full.preview_bytes == (8u << 20));
    h.acknowledge_frame("259");
    MIRA_CHECK(h.snapshot().previews.size() == 7);
    MIRA_CHECK(h.begin_sample(2, 0, false).changed_source);
    MIRA_CHECK(h.snapshot().events.empty() && h.snapshot().previews.empty());
    MIRA_CHECK(h.snapshot().gap_generation == 2 && h.snapshot().newest == full.newest);
    MIRA_CHECK(!h.begin_sample(1, 0, false).accepted && h.source_epoch() == 2);
    event.source_epoch = 1;
    MIRA_CHECK(!h.append({event}, {}, 0, now));
    event.source_epoch = 2;
    MIRA_CHECK(h.append({event}, std::make_shared<Preview>("big", now),
                        History::max_frame_bytes + 1, now));
    MIRA_CHECK(h.snapshot().events.front().frame_id.empty() && h.snapshot().previews.empty());
    h.collect(now + 120s);
    MIRA_CHECK(h.snapshot().events.empty() && h.snapshot().dropped == 9);
    event.text.assign(257, 'x');
    MIRA_CHECK(!h.append({event}, {}, 0, now) && h.snapshot().gap_generation == 3);
    h.clear();
    MIRA_CHECK(!h.append({Event{}}, {}, 0, now));
    return 0;
}

#pragma once

#include <mira/model_contracts.hpp>

#include <algorithm>
#include <cstdio>
#include <ranges>

namespace mira::context_time {

using namespace std::chrono;
inline constexpr auto interval = minutes{5};

inline auto distance(WallTimePoint earlier, WallTimePoint later) {
    // Unsigned subtraction preserves the full positive nanosecond distance.
    using UnsignedNs = duration<std::uint64_t, std::nano>;
    return UnsignedNs{static_cast<std::uint64_t>(later.time_since_epoch().count()) -
                      static_cast<std::uint64_t>(earlier.time_since_epoch().count())};
}

inline std::string clock_text(sys_time<minutes> time, bool year, bool month, bool day) {
    const auto date = floor<days>(time);
    const year_month_day calendar{date};
    const hh_mm_ss clock{time - date};
    char buffer[48];
    const auto length =
        std::snprintf(buffer, sizeof(buffer), "%04d-%02u-%02u %02d:%02d", int(calendar.year()),
                      unsigned(calendar.month()), unsigned(calendar.day()),
                      int(clock.hours().count()), int(clock.minutes().count()));
    const auto start = year ? 0 : month ? 5 : day ? 8 : 11;
    return std::string(buffer + start, static_cast<std::size_t>(length - start));
}

inline std::string current_time(WallTimePoint now, minutes offset) {
    const auto magnitude = abs(offset);
    char zone[16];
    std::snprintf(zone, sizeof(zone), "UTC%c%02d:%02d", offset < minutes{0} ? '-' : '+',
                  int(duration_cast<hours>(magnitude).count()),
                  int((magnitude % hours{1}).count()));
    return "Current time: " + clock_text(floor<minutes>(now) + offset, true, true, true) + " " +
           zone + ". Bracketed times are approximate in this timezone.";
}

inline std::string label(WallTimePoint stamp, WallTimePoint now, minutes offset) {
    const auto future = stamp > now;
    const auto elapsed = future ? distance(now, stamp) : distance(stamp, now);
    if (elapsed < interval)
        return {};
    const auto local = floor<minutes>(stamp) + offset;
    const auto current = floor<minutes>(now) + offset;
    if (floor<hours>(local) == floor<hours>(current)) {
        const auto delta = elapsed / interval * interval.count();
        return future ? "[in ~" + std::to_string(delta) + "m] "
                      : "[~" + std::to_string(delta) + "m ago] ";
    }
    const year_month_day source_date{floor<days>(local)};
    const year_month_day current_date{floor<days>(current)};
    const bool year = source_date.year() != current_date.year();
    const bool month = year || source_date.month() != current_date.month();
    const bool day = month || source_date.day() != current_date.day();
    const auto rounded = floor<hours>(local) + (local - floor<hours>(local)) / interval * interval;
    return "[" + clock_text(rounded, year, month, day) + "] ";
}

struct Location final {
    TextPart *part;
    ContextTextTime stamp;
    std::string label{};
};

inline void gather(std::vector<ModelContentPart> &parts, std::vector<Location> &locations) {
    for (auto &part : parts)
        if (auto *text = std::get_if<TextPart>(&part))
            for (const auto &stamp : text->context_times)
                if (stamp.offset < text->text.size())
                    locations.push_back({text, stamp});
}

inline void render(std::vector<Location> &locations, WallTimePoint now, minutes offset,
                   bool reduce) {
    if (reduce) {
        std::stable_sort(locations.begin(), locations.end(), [](const auto &lhs, const auto &rhs) {
            return lhs.stamp.time < rhs.stamp.time;
        });
    }
    std::optional<WallTimePoint> newest;
    for (auto &location : locations | std::views::reverse) {
        const auto stamp = location.stamp.time;
        if (reduce && newest && distance(stamp, *newest) < interval)
            continue;
        newest = stamp;
        location.label = label(location.stamp.time, now, offset);
    }
    // Insert back to front within each part so byte offsets remain valid.
    std::sort(locations.begin(), locations.end(), [](const auto &lhs, const auto &rhs) {
        if (lhs.part != rhs.part)
            return std::less<>{}(lhs.part, rhs.part);
        return lhs.stamp.offset > rhs.stamp.offset;
    });
    for (const auto &location : locations)
        location.part->text.insert(location.stamp.offset, location.label);
}

inline void reserve(std::vector<ModelContentPart> &parts, WallTimePoint now, minutes offset) {
    std::vector<Location> locations;
    gather(parts, locations);
    render(locations, now, offset, false);
}

} // namespace mira::context_time

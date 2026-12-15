#include "support/test.hpp"
#include <mira/perception_consumer.hpp>

namespace {
struct Box {
    int x = 0, y = 0, width = 10, height = 10;
};
struct Object {
    std::uint64_t id = 1, incarnation = 2, content_revision = 3;
    bool identity_confirmed = true, pending = false;
    Box bounds;
};
struct Row {
    Object object;
};
struct Scene {
    std::string source_session = "src";
    std::uint64_t context_revision = 2, frame_sequence = 1;
    bool ok = true, reset = true;
    std::vector<Row> updated{Row{}};
};
struct Target {
    struct Binding {
        std::string source_session = "src", model_request_id = "req", label;
        std::uint64_t object_id = 1, incarnation = 2, content_revision = 3, context_revision = 2,
                      frame_sequence = 1;
    } object;
    bool wake = true;
};
struct Focus {
    Box region;
    std::uint64_t entity = 0, instance_generation = 0, content_revision = 0;
    bool wake = true;
};
struct State : Focus {
    bool active = false;
    std::string mode, invalidation_reason;
    std::vector<Focus> targets;
};
struct Event {
    std::uint64_t sequence = 0, source_epoch = 1, entity = 1, instance_generation = 2;
    std::string kind = "changed", frame_id = "p";
    bool confirmed = true;
    double x = 20, y = 20, width = 1, height = 1;
};
struct Adapter {
    using Target = ::Target;
    using State = ::State;
    struct View {
        std::uint64_t source_epoch = 1, oldest = 1, newest = 1, dropped = 0, gaps = 0;
        bool stopped = false, recognition_deferred = false;
        std::optional<Scene> scene{Scene{}};
        std::chrono::steady_clock::time_point scene_observed_at = std::chrono::steady_clock::now();
        std::vector<Event> events{Event{1}};
        std::vector<std::pair<std::string, int>> previews{{"p", 0}};
        std::optional<State> attention;
    };
    static bool unavailable(const View &v) { return v.stopped; }
    static auto gap(const View &v) { return v.gaps; }
};
} // namespace
int main() {
    using namespace mira::perception;
    Adapter::View source;
    Consumer<Adapter> a(source), b(source);
    MIRA_CHECK(a.attention.object(Target{}.object, source));
    source.events.push_back(Event{++source.newest});
    auto left = source, right = source;
    a.project(left);
    b.project(right);
    MIRA_CHECK(left.events.empty() && left.previews.empty());
    MIRA_CHECK(right.events.size() == 1 && b.acknowledge_frame(right, "p"));
    a.attention.clear();
    left = right = source;
    a.project(left);
    b.project(right);
    MIRA_CHECK(left.previews.size() == 1 && right.previews.empty());
    MIRA_CHECK(a.attention.poll(source, left, 1) != nullptr);
    MIRA_CHECK(a.acknowledge(source, 2, 1, 1, 0) == Receipt::invalid_cursor);
    MIRA_CHECK(a.attention.objects({Target{}}, source));
    Target secondary;
    secondary.object.object_id = 2;
    secondary.wake = false;
    Row second;
    second.object.id = 2;
    second.object.bounds.x = 20;
    source.scene->updated.push_back(second);
    MIRA_CHECK(a.attention.objects({Target{}, secondary}, source));
    Event movement;
    movement.kind = "position_or_appearance_changed";
    movement.entity = 2;
    movement.x = 10;
    movement.y = 9.5;
    MIRA_CHECK(!a.attention.wakes(movement)); // Touches the right edge only.
    movement.x = 9.5;
    MIRA_CHECK(a.attention.wakes(movement));
    movement.y = 10;
    MIRA_CHECK(!a.attention.wakes(movement));
    ++source.gaps;
    MIRA_CHECK(a.acknowledge(source, 2, 2, 1, 0) == Receipt::source_gap);
    MIRA_CHECK(a.acknowledge(source, 2, 2, 1, 1) == Receipt::accepted);
    MIRA_CHECK(!a.needs_sync(source) && b.needs_sync(source));
    MIRA_CHECK(a.attention.update(source).invalidation_reason == "observation_gap");
    MIRA_CHECK(a.acknowledge(source, 1, 2, 1, 1) == Receipt::invalid_cursor);
    ++source.source_epoch;
    MIRA_CHECK(a.acknowledge(source, 2, 2, 1, 1) == Receipt::source_changed);
    MIRA_CHECK(a.attention.region(Box{}, source));
    source.stopped = true;
    MIRA_CHECK(a.acknowledge(source, 2, 2, 2, 1) == Receipt::unavailable);
    MIRA_CHECK(!a.attention.update(source).active);
    source.stopped = false;
    MIRA_CHECK(!a.attention.update(source).active);
    return 0;
}

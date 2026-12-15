#include "support/scene_environment.hpp"
#include "support/test.hpp"
#include <mira/recognition_schedule.hpp>
#include <mira/resident_observation.hpp>
#include <mira/scene_world.hpp>

int main() {
    using namespace std::chrono_literals;
    using namespace mira;
    using namespace mira::perception;
    Timestamp now;
    now.monotonic += 5s;
    const auto started = now.monotonic - 500ms;
    RecognitionSignals frame{now.monotonic, std::nullopt, 1s};
    MIRA_CHECK(schedule_recognition(frame).recognize);
    frame.recognized = started;
    MIRA_CHECK(!schedule_recognition(frame).recognize);
    frame.changed = true;
    MIRA_CHECK(schedule_recognition(frame).allow_region);
    frame.media_only = true;
    MIRA_CHECK(!schedule_recognition(frame).recognize);
    frame.tracking_uncertain = true;
    MIRA_CHECK(schedule_recognition(frame).recognize && !schedule_recognition(frame).allow_region);
    frame.tracking_uncertain = false;
    frame.fresh_requested = true;
    MIRA_CHECK(schedule_recognition(frame).recognize && !schedule_recognition(frame).allow_region);
    frame.fresh_requested = false;
    struct Entry {
        struct {
            bool pending = false, identity_confirmed = true;
        } object;
    };
    struct Event {
        std::string kind;
        bool temporal_keyframe = false;
    };
    struct {
        bool objects_complete = true, recognition_deferred = false;
        struct {
            bool active = false;
        } media;
        std::vector<Entry> objects;
        std::vector<Event> events;
    } result;
    result.events.push_back({"observed_unconfirmed"});
    MIRA_CHECK(needs_confirmation(result));
    result.events.front().kind = "visual_region_changed";
    MIRA_CHECK(!needs_confirmation(result));
    result.objects.emplace_back();
    frame.confirming = needs_confirmation(result);
    MIRA_CHECK(schedule_recognition(frame).recognize && !schedule_recognition(frame).allow_region);
    result.media.active = true;
    MIRA_CHECK(!needs_confirmation(result));
    result.media.active = false;
    result.events.front().temporal_keyframe = true;
    MIRA_CHECK(!needs_confirmation(result));
    result.events.clear();
    MIRA_CHECK(!needs_confirmation(result));
    result.objects.front().object.pending = true;
    MIRA_CHECK(needs_confirmation(result));
    result.objects_complete = false;
    MIRA_CHECK(!needs_confirmation(result));
    frame.confirming = false;
    frame.captured = started + 1s;
    MIRA_CHECK(schedule_recognition(frame).recognize);
    ObservationRequest request;
    request.required.perception = 1;
    SceneStamp sample{"source", 1, 8, 0, started, true};
    MIRA_CHECK(can_reuse(sample, sample, request, started, now.monotonic));
    for (int n = 0; n < 6; ++n) {
        auto live = sample;
        if (n == 0)
            live.complete = false;
        if (n == 1)
            ++live.epoch;
        if (n == 2)
            ++live.sequence;
        if (n == 3)
            ++live.gap;
        if (n == 4)
            live.source = "other";
        if (n == 5)
            live.captured += 1ns;
        MIRA_CHECK(!can_reuse(sample, live, request, started, now.monotonic));
    }
    request.mode = ObservationMode::Verification;
    MIRA_CHECK(!can_reuse(sample, sample, request, started, now.monotonic));
    sample.captured += 1ns;
    MIRA_CHECK(can_reuse(sample, sample, request, started, now.monotonic));
    request.max_age = 100ms;
    MIRA_CHECK(!can_reuse(sample, sample, request, started, now.monotonic));
    request.max_age = 0ms;
    MIRA_CHECK(can_reuse(sample, sample, request, started, now.monotonic));
    request.mode = ObservationMode::Full;
    request.max_age = 100ms;
    MIRA_CHECK(!can_reuse(sample, sample, request, started, now.monotonic));
    Observation observation;
    auto &span = observation.aggregate_span;
    span.normalized_begin = span.normalized_end = now;
    auto &capture = observation.perception.emplace_back().capture;
    capture = span;
    MIRA_CHECK(evaluate_observation(observation, request, now).satisfies_request);
    capture.normalized_end.monotonic -= 100ms + 1ns;
    capture.normalized_begin = capture.normalized_end;
    MIRA_CHECK(!evaluate_observation(observation, request, now).fresh_enough);
    capture.normalized_end.monotonic = now.monotonic + 1ns;
    MIRA_CHECK(!evaluate_observation(observation, request, now).fresh_enough);
    testing::SceneEnvironment environment;
    auto context = make_control_context();
    context.session = SessionId::generate();
    auto scene = observe_scene(environment, request, context);
    MIRA_CHECK(scene);
    auto world = project_scene(scene.value());
    MIRA_CHECK(world && world.value().entities.size() == 1);
    const auto &entity = world.value().entities.front();
    MIRA_CHECK(entity.element.source == ElementSource::Ocr && !entity.stale);
    MIRA_CHECK(entity.element.observation_id == scene.value().id);
    MIRA_CHECK(entity.element.stable_hint.hint.empty());
    MIRA_CHECK(world.value().to_json().find("Search") == std::string::npos);
    auto replay = project_scene(scene.value());
    MIRA_CHECK(replay && world.value().digest() == replay.value().digest());
    auto &items = scene.value().perception;
    items.push_back(items.front());
    MIRA_CHECK(!project_scene(scene.value()));
    items.back().value.label = "Other";
    MIRA_CHECK(!project_scene(scene.value()));
    items.back().value.id = EvidenceId::generate();
    auto pair = project_scene(scene.value());
    MIRA_CHECK(pair && pair.value().entities.size() == 2);
    items.back().capture.normalized_end.monotonic += 1ns;
    MIRA_CHECK(!project_scene(scene.value()));
    items.back().capture = items.front().capture;
    items.back().provenance.source = "other";
    MIRA_CHECK(!project_scene(scene.value()));
    return 0;
}

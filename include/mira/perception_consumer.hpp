#pragma once
#include <cmath>
#include <mira/perception_history.hpp>
#include <set>

namespace mira::perception {

// The adapter supplies value types and source-health projections. Each consumer
// is serialized by its task owner. No pixels or platform operations are retained.
template <class Adapter> class TaskAttention {
    using View = typename Adapter::View;
    using Target = typename Adapter::Target;
    using State = typename Adapter::State;
    using Region = decltype(State::region);
    using Binding = decltype(Target::object);
    using Clock = std::chrono::steady_clock;
    State state_;
    std::uint64_t epoch_ = 0, dropped_ = 0, gap_ = 0;
    std::string source_;
    std::optional<std::uint64_t> context_;
    std::vector<Target> objects_;
    static bool valid_region(const Region &r) {
        return r.x >= 0 && r.y >= 0 && r.width > 0 && r.height > 0 &&
               std::int64_t(r.x) + r.width <= 1000000 && std::int64_t(r.y) + r.height <= 1000000;
    }
    void bind_scope(const View &view) {
        epoch_ = view.source_epoch;
        dropped_ = view.dropped;
        gap_ = Adapter::gap(view);
        context_.reset();
        source_.clear();
        if (view.scene && view.scene->source_session.size() <= 128) {
            source_ = view.scene->source_session;
            context_ = view.scene->context_revision;
        }
    }
    void invalidate(const char *reason) {
        state_.active = false;
        state_.region = {};
        state_.invalidation_reason = reason;
        objects_.clear(); // No automatic resurrection, even on an ABA return.
        for (auto &target : state_.targets)
            target.region = {};
    }
    const char *object_status(const Binding &binding, const View &view, Clock::time_point now,
                              Region &bounds) const {
        if (!view.scene || !view.scene->ok || !view.scene->reset ||
            view.scene->updated.size() > 256 || view.recognition_deferred)
            return "object_unknown";
        const auto &scene = *view.scene;
        if (scene.source_session != binding.source_session ||
            scene.context_revision != binding.context_revision)
            return "context_changed";
        if (view.scene_observed_at > now ||
            now - view.scene_observed_at >= std::chrono::seconds(120))
            return "observation_expired";
        const auto it =
            std::find_if(scene.updated.begin(), scene.updated.end(),
                         [&](const auto &r) { return r.object.id == binding.object_id; });
        if (it == scene.updated.end())
            return "object_missing";
        const auto &o = it->object;
        if (o.incarnation != binding.incarnation || o.content_revision != binding.content_revision)
            return "object_version_changed";
        if (scene.frame_sequence < binding.frame_sequence || !o.identity_confirmed || o.pending ||
            !valid_region(o.bounds))
            return "object_unknown";
        bounds = o.bounds;
        return nullptr;
    }

  public:
    void clear() { *this = TaskAttention{}; }
    bool region(const Region &region, const View &view) {
        if (region.width <= 0 || region.height <= 0) {
            clear();
            return true;
        }
        if (!valid_region(region))
            return false;
        clear();
        state_.mode = "region";
        state_.active = true;
        state_.region = region;
        bind_scope(view);
        update(view);
        return state_.active;
    }
    bool object(const Binding &binding, const View &view, Clock::time_point now = Clock::now()) {
        return objects({{binding, true}}, view, now, false);
    }
    bool objects(const std::vector<Target> &targets, const View &view,
                 Clock::time_point now = Clock::now(), bool multiple = true) {
        if (targets.empty() || targets.size() > 4 || (!multiple && targets.size() != 1) ||
            std::none_of(targets.begin(), targets.end(), [](const auto &t) { return t.wake; }))
            return false;
        TaskAttention proposed;
        proposed.state_.mode = multiple ? "objects" : "object";
        proposed.state_.active = true;
        for (const auto &target : targets) {
            const auto &binding = target.object;
            if (binding.source_session.empty() || binding.source_session.size() > 128 ||
                binding.model_request_id.empty() || binding.model_request_id.size() > 128 ||
                binding.label.size() > 1024 || !binding.object_id || !binding.incarnation ||
                !binding.content_revision || !binding.context_revision || !binding.frame_sequence ||
                std::any_of(proposed.objects_.begin(), proposed.objects_.end(),
                            [&](const auto &t) { return t.object.object_id == binding.object_id; }))
                return false;
            proposed.objects_.push_back(target);
            std::string{}.swap(proposed.objects_.back().object.label); // Retain no label storage.
            if (multiple)
                proposed.state_.targets.push_back({{},
                                                   binding.object_id,
                                                   binding.incarnation,
                                                   binding.content_revision,
                                                   target.wake});
        }
        if (!multiple) {
            const auto &binding = targets.front().object;
            proposed.state_.entity = binding.object_id;
            proposed.state_.instance_generation = binding.incarnation;
            proposed.state_.content_revision = binding.content_revision;
        }
        proposed.bind_scope(view);
        proposed.update(view, now);
        if (!proposed.state_.active)
            return false; // A rejected replacement leaves prior attention intact.
        *this = std::move(proposed);
        return true;
    }
    // Only an explicitly lower-priority, confirmed identity can defer
    // a position/appearance wake. All events remain in the consumer view.
    bool wakes(const auto &event) const {
        if (!state_.active || state_.mode != "objects" ||
            event.kind != "position_or_appearance_changed" || !event.confirmed ||
            !event.source_epoch || !event.entity || !event.instance_generation ||
            !std::isfinite(event.x) || !std::isfinite(event.y) || !std::isfinite(event.width) ||
            !std::isfinite(event.height) || event.width <= 0 || event.height <= 0)
            return true;
        const auto overlaps = [&](const Region &r) {
            return event.x < static_cast<double>(r.x) + r.width &&
                   event.y < static_cast<double>(r.y) + r.height && event.x + event.width > r.x &&
                   event.y + event.height > r.y;
        };
        bool deferred = false;
        for (const auto &target : state_.targets) {
            const bool identity = event.source_epoch == epoch_ && event.entity == target.entity &&
                                  event.instance_generation == target.instance_generation;
            if (target.wake && (identity || overlaps(target.region)))
                return true;
            deferred = deferred || (!target.wake && identity);
        }
        return !deferred;
    }
    // An empty result means keep waiting on the existing source subscription.
    const char *poll(const View &initial, const View &current, std::uint64_t after) const {
        if (!state_.invalidation_reason.empty())
            return "attention_invalidated";
        if ((current.oldest > after && current.oldest - after > 1) ||
            current.source_epoch != initial.source_epoch || current.dropped != initial.dropped ||
            Adapter::gap(current) != Adapter::gap(initial))
            return "gap";
        for (const auto &event : current.events)
            if (event.sequence > after && wakes(event))
                return "event";
        return nullptr;
    }
    const State &update(const View &view, Clock::time_point now = Clock::now()) {
        if (!state_.active)
            return state_;
        if (Adapter::unavailable(view))
            invalidate("source_unavailable");
        else if (view.source_epoch != epoch_)
            invalidate("source_changed");
        else if (view.dropped != dropped_ || Adapter::gap(view) != gap_)
            invalidate("observation_gap");
        else if (context_ && view.scene &&
                 (*context_ != view.scene->context_revision ||
                  source_ != view.scene->source_session))
            invalidate("context_changed");
        else if (!objects_.empty()) {
            for (std::size_t i = 0; i < objects_.size(); ++i) {
                Region bounds;
                if (const auto *reason = object_status(objects_[i].object, view, now, bounds)) {
                    invalidate(reason);
                    break;
                }
                if (state_.mode == "objects")
                    state_.targets[i].region = bounds;
                else
                    state_.region = bounds;
            }
        }
        return state_;
    }
};
enum class Receipt { accepted, unavailable, source_changed, source_gap, invalid_cursor };

// A receipt applies only to this consumer and to the snapshot offered to it.
// It must never acknowledge the shared source journal on another task's behalf.
template <class Adapter> class Consumer {
    using View = typename Adapter::View;
    std::uint64_t start_, confirmed_, epoch_, gap_;
    std::set<std::string> consumed_;

  public:
    TaskAttention<Adapter> attention;
    explicit Consumer(const View &initial)
        : start_(initial.newest), confirmed_(start_), epoch_(initial.source_epoch),
          gap_(Adapter::gap(initial)) {}
    std::uint64_t start() const { return start_; }
    bool needs_sync(const View &v) const {
        return (epoch_ && v.source_epoch != epoch_) || Adapter::gap(v) != gap_ ||
               (v.oldest > confirmed_ && v.oldest - confirmed_ > 1);
    }
    [[nodiscard]] Receipt acknowledge(const View &current, std::uint64_t cursor,
                                      std::uint64_t offered, std::uint64_t epoch,
                                      std::uint64_t gap) {
        if (Adapter::unavailable(current))
            return Receipt::unavailable;
        if (current.source_epoch != epoch)
            return Receipt::source_changed;
        if (Adapter::gap(current) != gap)
            return Receipt::source_gap;
        if (!cursor || cursor < confirmed_ || cursor > offered || offered > current.newest)
            return Receipt::invalid_cursor;
        confirmed_ = cursor;
        epoch_ = epoch;
        gap_ = gap;
        return Receipt::accepted;
    }
    void project(View &v) {
        const auto &focus = attention.update(v);
        v.attention = focus;
        std::erase_if(v.events, [&](const auto &e) {
            return e.sequence <= start_ ||
                   (focus.active && focus.mode != "objects" && !relevant(e, focus.region));
        });
        // Evict retired ids before a still-resident preview can be offered again.
        std::erase_if(consumed_, [&](const auto &key) {
            return std::none_of(v.previews.begin(), v.previews.end(),
                                [&](const auto &e) { return e.first == key; });
        });
        std::erase_if(v.previews, [&](const auto &p) {
            return consumed_.contains(p.first) ||
                   std::none_of(v.events.begin(), v.events.end(),
                                [&](const auto &e) { return e.frame_id == p.first; });
        });
    }
    bool acknowledge_frame(const View &projected, const std::string &id) {
        if (Adapter::unavailable(projected) || id.empty() || id.size() > 256 ||
            std::none_of(projected.previews.begin(), projected.previews.end(),
                         [&](const auto &p) { return p.first == id; }))
            return false;
        if (consumed_.size() >= 8)
            consumed_.erase(consumed_.begin());
        return consumed_.insert(id).second;
    }
};
} // namespace mira::perception

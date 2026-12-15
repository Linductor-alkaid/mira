#include <mira/json.hpp>
#include <mira/scene_world.hpp>

#include <set>

namespace mira::perception {

Result<WorldState> project_scene(const Observation &observation) {
    WorldStateOptions options;
    options.max_entities = 256;
    const auto &items = observation.perception;
    if (items.empty() || items.size() > options.max_entities || !observation.environment_epoch)
        return make_world_state_error(WorldStateDomainCode::RecordInvalid,
                                      "invalid scene size or epoch");

    WorldObservationInput input;
    input.observation_id = observation.id;
    input.environment_epoch = observation.environment_epoch;
    input.observed_at = items.front().capture.normalized_begin;
    input.elements.reserve(items.size());
    std::set<EvidenceId> seen;
    const auto &span = items.front().capture;
    for (const auto &item : items) {
        const auto &value = item.value;
        if (item.quality != ComponentQuality::Good ||
            item.environment_epoch != input.environment_epoch || item.provenance.source.empty() ||
            item.provenance.source != items.front().provenance.source ||
            item.provenance.method != items.front().provenance.method ||
            item.capture.normalized_begin.monotonic != input.observed_at.monotonic ||
            item.capture.normalized_end.monotonic != span.normalized_end.monotonic ||
            item.capture.clock_domain != span.clock_domain ||
            span.normalized_duration().count() < 0 || value.space != items.front().value.space ||
            value.id.is_nil() || !seen.insert(value.id).second || !value.bounds.is_well_formed() ||
            value.bounds.is_empty())
            return make_world_state_error(WorldStateDomainCode::RecordInvalid,
                                          "inconsistent scene evidence");
        // Keep recognition text and platform locators out of the replayable
        // entity table. Only the original observation carries the label.
        auto &element = input.elements.emplace_back();
        element.observation_id = input.observation_id;
        element.environment_epoch = input.environment_epoch;
        element.source = value.kind.starts_with("ocr.")        ? ElementSource::Ocr
                         : value.kind.starts_with("detector.") ? ElementSource::Detector
                                                               : ElementSource::Unknown;
        element.space = value.space;
        element.bounds = value.bounds;
        element.evidence_digest =
            canonical_json_digest(JsonValue::Object{{"source", item.provenance.source},
                                                    {"method", item.provenance.method},
                                                    {"evidence_id", value.id.to_string()},
                                                    {"kind", value.kind},
                                                    {"label", value.label}});
    }
    auto world = apply_world_observation({}, input, options);
    if (world && world.value().entities.size() != items.size())
        return make_world_state_error(WorldStateDomainCode::RecordInvalid,
                                      "ambiguous scene evidence");
    return world;
}

} // namespace mira::perception

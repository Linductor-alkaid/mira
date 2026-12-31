#pragma once

#include <mira/memory_contracts.hpp>

namespace mira::importance_detail {

inline bool consistent(const MemoryRecord &record) {
    if (!record.importance_assessment)
        return true;
    const auto &score = *record.importance_assessment;
    const auto valid = [](std::optional<float> value) {
        return !value || (*value >= 0.0F && *value <= 1.0F);
    };
    return valid(score.uniqueness) && valid(score.mira_relevance) &&
           record.importance == score.aggregate();
}

inline void encode(const MemoryRecord &record, JsonValue::Object &object) {
    if (record.importance_assessment) {
        const auto &score = *record.importance_assessment;
        JsonValue::Object fields{{"version", 1}};
        if (score.uniqueness)
            fields.emplace_back("uniqueness", static_cast<double>(*score.uniqueness));
        if (score.mira_relevance)
            fields.emplace_back("mira_relevance", static_cast<double>(*score.mira_relevance));
        object.emplace_back("importance_assessment", std::move(fields));
        // A neutral retrieval prior is never an eviction score.
        if (!score.complete())
            return;
    }
    object.emplace_back("importance", static_cast<double>(record.importance));
}

inline Result<void> decode(const JsonValue &json, MemoryRecord &record) {
    const auto *scalar = json.find("importance");
    const auto value = scalar ? scalar->as_number() : std::nullopt;
    const bool usable = value && *value >= 0 && *value <= 1;
    if (usable)
        record.importance = static_cast<float>(*value);
    const auto *fields = json.find("importance_assessment");
    if (!fields)
        return {}; // Legacy scalar metadata degrades to a neutral retrieval prior.
    auto &score = record.importance_assessment.emplace();
    const auto read = [&](const char *key, std::optional<float> &component) {
        const auto *field = fields->find(key);
        if (!field)
            return true;
        const auto number = field->as_number();
        if (!number || !(*number >= 0 && *number <= 1))
            return false;
        component = static_cast<float>(*number);
        return true;
    };
    const auto *version = fields->find("version");
    if (!version || version->as_integer() != 1 || !read("uniqueness", score.uniqueness) ||
        !read("mira_relevance", score.mira_relevance) ||
        (score.complete() ? !usable : scalar != nullptr) || !consistent(record))
        return make_memory_error(MemoryDomainCode::InvalidRecord,
                                 "inconsistent memory importance assessment");
    return {};
}

} // namespace mira::importance_detail

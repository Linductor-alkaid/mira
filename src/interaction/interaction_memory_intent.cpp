#include "interaction_coordinator_support.hpp"

#include <mira/social_profile.hpp>
#include <mira/text_segmentation.hpp>

#include <algorithm>
#include <array>

namespace mira {
namespace {
enum class Intent {
    Remember,
    ReportPreference,
    ReportPreferenceChange,
    Correct,
    CorrectReply,
    CorrectPrevious,
    CorrectQuoted,
    CorrectMentioned,
    Importance
};

struct Command final {
    Intent intent;
    std::string_view key;
    std::string_view statement;
    double importance = 0.0;
    std::string_view quote{};
    std::string_view previous_value{};
};

struct CommandPhrase final {
    Intent intent;
    std::string_view prefix;
};

constexpr std::array phrases{
    CommandPhrase{Intent::Remember, "记住偏好"},
    CommandPhrase{Intent::Correct, "纠正偏好"},
    CommandPhrase{Intent::CorrectReply, "纠正这条偏好"},
    CommandPhrase{Intent::CorrectPrevious, "纠正刚才的偏好"},
    CommandPhrase{Intent::CorrectQuoted, "纠正之前的偏好"},
    CommandPhrase{Intent::CorrectMentioned, "纠正提到的偏好"},
    CommandPhrase{Intent::Importance, "标记偏好重要性"},
    CommandPhrase{Intent::Remember, "remember preference"},
    CommandPhrase{Intent::Correct, "correct preference"},
    CommandPhrase{Intent::CorrectReply, "correct this preference"},
    CommandPhrase{Intent::CorrectPrevious, "correct the preference i just stated"},
    CommandPhrase{Intent::CorrectQuoted, "correct the earlier preference"},
    CommandPhrase{Intent::CorrectMentioned, "correct the preference mentioning"},
    CommandPhrase{Intent::Importance, "mark preference importance"},
};

struct PreferenceSentence final {
    std::string_view prefix;
    std::string_view previous_prefix;
    std::string_view suffix;
    std::string_view key;
};

constexpr std::array preference_sentences{
    PreferenceSentence{"我更喜欢用", "我以前更喜欢用", "交流", "answer.language"},
    PreferenceSentence{"我喜欢用", "我以前喜欢用", "交流", "answer.language"},
    PreferenceSentence{"i prefer to converse in ", "i used to prefer to converse in ", "",
                       "answer.language"},
    PreferenceSentence{"i prefer to communicate in ", "i used to prefer to communicate in ", "",
                       "answer.language"},
    PreferenceSentence{"我更喜欢", "我以前更喜欢", "的回复", "answer.style"},
    PreferenceSentence{"我更喜欢", "我以前更喜欢", "的回答", "answer.style"},
    PreferenceSentence{"我喜欢", "我以前喜欢", "的回复", "answer.style"},
    PreferenceSentence{"我喜欢", "我以前喜欢", "的回答", "answer.style"},
    PreferenceSentence{"i prefer ", "i used to prefer ", " replies", "answer.style"},
    PreferenceSentence{"i prefer ", "i used to prefer ", " answers", "answer.style"},
};

Error intent_error(ErrorCode code, const char *message) {
    return interaction_error(code, InteractionDomainCode::InputInvalid, message);
}

std::string_view trim_spaces(std::string_view text) {
    if (const auto first = text.find_first_not_of(' '); first != std::string_view::npos)
        return text.substr(first, text.find_last_not_of(' ') - first + 1);
    return {};
}

bool key_character(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' ||
           c == '_' || c == '-';
}

bool has_unicode_line_break(std::string_view text) {
    return text.find("\xc2\x85") != std::string_view::npos ||
           text.find("\xe2\x80\xa8") != std::string_view::npos ||
           text.find("\xe2\x80\xa9") != std::string_view::npos;
}

bool references_preference(Intent intent) {
    return intent == Intent::CorrectReply || intent == Intent::CorrectPrevious ||
           intent == Intent::CorrectQuoted || intent == Intent::CorrectMentioned;
}

bool literal_preference_value(std::string_view value, std::string_view folded) {
    constexpr std::array boundaries{"。",        "，",       "、",     "；",   "：",    "！",
                                    "？",        "“",        "”",      "「",   "」",    "《",
                                    "》",        "或",       "还是",   "但是", "不过",  "我喜欢",
                                    "我更喜欢",  "的回复",   "的回答", " or ", " but ", "i prefer",
                                    " replies ", " answers "};
    return !value.empty() && value.find_first_of(".,;:!?\"=") == std::string_view::npos &&
           std::ranges::none_of(boundaries,
                                [&](std::string_view mark) {
                                    return folded.find(mark) != std::string_view::npos;
                                }) &&
           std::ranges::none_of(
               value, [](char c) { return static_cast<unsigned char>(c) < ' ' || c == '\x7f'; }) &&
           !has_unicode_line_break(value);
}

std::string ascii_fold(std::string_view text) {
    std::string folded(text);
    std::ranges::transform(folded, folded.begin(), [](char c) {
        return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    });
    return folded;
}

std::optional<Command> reported_preference(std::string_view text, bool previous = false) {
    text = trim_spaces(text);
    if (text.ends_with('.'))
        text.remove_suffix(1);
    else if (text.ends_with("。"))
        text.remove_suffix(std::string_view{"。"}.size());
    text = trim_spaces(text);

    const auto folded = ascii_fold(text);
    for (const auto &form : preference_sentences) {
        const auto prefix = previous ? form.previous_prefix : form.prefix;
        if (!folded.starts_with(prefix) || !folded.ends_with(form.suffix) ||
            text.size() <= prefix.size() + form.suffix.size())
            continue;
        const auto bytes = text.size() - prefix.size() - form.suffix.size();
        const auto value = trim_spaces(text.substr(prefix.size(), bytes));
        if (!literal_preference_value(value,
                                      std::string_view{folded}.substr(prefix.size(), bytes)) ||
            !parse_json(to_json_string(JsonValue{std::string(value)})) ||
            segment_lexically(value, LexicalUnits::IndexUnits).empty())
            return std::nullopt;
        return Command{Intent::ReportPreference, form.key, value};
    }
    return std::nullopt;
}

std::optional<Command> reported_preference_change(std::string_view text) {
    constexpr std::array<std::string_view, 4> separators{", but now ", ", now ", "，但现在",
                                                         "，现在"};
    const auto folded = ascii_fold(text);
    for (const auto separator : separators) {
        const auto at = folded.find(separator);
        if (at == std::string::npos)
            continue;
        const auto old = reported_preference(text.substr(0, at), true);
        const auto current = reported_preference(text.substr(at + separator.size()));
        if (old && current && old->key == current->key)
            return Command{Intent::ReportPreferenceChange,
                           current->key,
                           current->statement,
                           0.0,
                           {},
                           old->statement};
    }
    return std::nullopt;
}

Result<std::optional<Command>> quoted_preference_correction(Intent intent,
                                                            std::string_view argument) {
    constexpr auto message = "a preference correction needs a quote and a replacement value";
    std::string_view opening = "\"";
    std::string_view closing = "\"";
    if (argument.starts_with("「")) {
        opening = "「";
        closing = "」";
    }
    if (!argument.starts_with(opening))
        return intent_error(ErrorCode::InvalidArgument, message);
    argument.remove_prefix(opening.size());
    const auto end = argument.find(closing);
    if (end == std::string_view::npos)
        return intent_error(ErrorCode::InvalidArgument, message);
    const auto quote = argument.substr(0, end);
    auto replacement = trim_spaces(argument.substr(end + closing.size()));
    if (replacement.starts_with(':'))
        replacement.remove_prefix(1);
    else if (replacement.starts_with("："))
        replacement.remove_prefix(std::string_view{"："}.size());
    else
        return intent_error(ErrorCode::InvalidArgument, message);
    replacement = trim_spaces(replacement);
    if (trim_spaces(quote).empty() || replacement.empty())
        return intent_error(ErrorCode::InvalidArgument, message);
    return std::optional{Command{intent, {}, replacement, 0.0, quote}};
}

Result<std::optional<Command>> parse_command(std::string_view input) {
    auto text = trim_spaces(input);
    if (text.starts_with("请"))
        text = trim_spaces(text.substr(std::string_view{"请"}.size()));
    else if (memory_normalize_claim_key(text.substr(0, 7)) == "please" && text.size() >= 7 &&
             text[6] == ' ')
        text = trim_spaces(text.substr(7));

    for (const auto &phrase : phrases) {
        if (text.size() < phrase.prefix.size() ||
            memory_normalize_claim_key(text.substr(0, phrase.prefix.size())) != phrase.prefix)
            continue;
        auto argument = text.substr(phrase.prefix.size());
        const bool quoted =
            phrase.intent == Intent::CorrectQuoted || phrase.intent == Intent::CorrectMentioned;
        const bool direct_quote =
            quoted && (argument.starts_with("「") || argument.starts_with('"'));
        if (!argument.empty() && !argument.starts_with(' ') && !argument.starts_with(':') &&
            !argument.starts_with("：") && !direct_quote)
            continue;
        argument = trim_spaces(argument);
        if (argument.starts_with(':'))
            argument = trim_spaces(argument.substr(1));
        else if (argument.starts_with("："))
            argument = trim_spaces(argument.substr(std::string_view{"："}.size()));

        const bool single_line = std::ranges::none_of(argument, [](char character) {
            return static_cast<unsigned char>(character) < ' ' || character == '\x7f';
        });
        if (references_preference(phrase.intent)) {
            if (argument.empty() || !single_line || has_unicode_line_break(argument) ||
                !parse_json(to_json_string(JsonValue{std::string(argument)})))
                return intent_error(ErrorCode::InvalidArgument,
                                    "a preference reference requires a single replacement value");
            if (quoted)
                return quoted_preference_correction(phrase.intent, argument);
            return std::optional{Command{phrase.intent, {}, argument}};
        }
        const auto assignment = argument.find('=');
        const auto key = trim_spaces(argument.substr(0, assignment));
        if (key.empty() || !std::ranges::all_of(key, key_character) || !single_line)
            return intent_error(ErrorCode::InvalidArgument,
                                "memory command requires a single line and a preference key");
        if (assignment == std::string_view::npos ||
            trim_spaces(argument.substr(assignment + 1)).empty())
            return intent_error(ErrorCode::InvalidArgument, "memory command requires key=value");
        if (phrase.intent == Intent::Importance) {
            const auto value = parse_json(trim_spaces(argument.substr(assignment + 1)));
            const auto number = value ? value.value().as_number() : std::nullopt;
            if (!number || !(*number >= 0.0 && *number <= 1.0))
                return intent_error(ErrorCode::InvalidArgument,
                                    "preference importance requires a number between zero and one");
            return std::optional{Command{phrase.intent, key, argument, *number}};
        }
        if (!parse_json(to_json_string(JsonValue{std::string(argument)})))
            return intent_error(ErrorCode::InvalidArgument, "memory command is not valid text");
        return std::optional{Command{phrase.intent, key, argument}};
    }
    if (const auto change = reported_preference_change(input))
        return change;
    return reported_preference(input);
}

Result<void> validate_intent_source(ControlIngressId ingress, std::string_view text,
                                    const OperationContext &operation, std::size_t max_bytes) {
    if (ingress.is_nil() || text.size() > max_bytes || !operation.deadline)
        return intent_error(ErrorCode::InvalidArgument, "memory intent source is invalid");
    if (operation.cancelled())
        return intent_error(ErrorCode::Cancelled, "memory intent preparation was cancelled");
    if (operation.expired(Timestamp::now()))
        return intent_error(ErrorCode::DeadlineExceeded, "memory intent preparation expired");
    return {};
}

Result<std::string_view> preference_span_value(std::string_view text, PreferenceEvidenceSpan span) {
    if (span.byte_offset > text.size() || span.byte_count > text.size() - span.byte_offset)
        return intent_error(ErrorCode::InvalidArgument, "preference evidence is outside the input");
    const auto value = trim_spaces(text.substr(span.byte_offset, span.byte_count));
    if (!literal_preference_value(value, ascii_fold(value)) ||
        !parse_json(to_json_string(JsonValue{std::string(value)})) ||
        segment_lexically(value, LexicalUnits::IndexUnits).empty())
        return intent_error(ErrorCode::InvalidArgument,
                            "preference evidence is not a literal value");
    return value;
}

} // namespace

std::optional<std::string_view> social_preference_field(std::string_view key) noexcept {
    if (key == "answer.style")
        return "preferred_reply_style";
    if (key == "answer.language")
        return "preferred_language";
    return std::nullopt;
}

std::optional<SocialPreferenceEvidence> extract_social_preference(std::string_view message) {
    if (message.size() > 4096)
        return std::nullopt;
    const auto parsed = parse_command(message);
    if (!parsed || !parsed.value())
        return std::nullopt;
    const auto &command = *parsed.value();
    const auto field = social_preference_field(command.key);
    if (!field)
        return std::nullopt;
    auto value = command.statement;
    switch (command.intent) {
    case Intent::ReportPreference:
    case Intent::ReportPreferenceChange:
        break;
    case Intent::Remember:
    case Intent::Correct:
        value = trim_spaces(value.substr(value.find('=') + 1));
        break;
    default:
        return std::nullopt;
    }
    if (value.empty() || value.size() > 256 || !literal_preference_value(value, ascii_fold(value)))
        return std::nullopt;
    return SocialPreferenceEvidence{std::string(*field), std::string(value)};
}

std::optional<SocialPreferenceEvidence>
ground_social_preference(std::string_view message, std::string_view field, std::string_view quote) {
    if ((field != "preferred_language" && field != "preferred_reply_style") ||
        message.size() > 4096 || message.find('\0') != std::string_view::npos ||
        quote.size() > 256 || quote.find_first_not_of(" \t\r\n") == std::string_view::npos ||
        message.find(quote) == std::string_view::npos)
        return std::nullopt;
    return SocialPreferenceEvidence{std::string(field), std::string(quote)};
}

Result<InteractionCoordinator::Impl::MemoryWork *>
InteractionCoordinator::Impl::current_memory_input(const PrincipalContext &principal,
                                                   ControlIngressId ingress,
                                                   const OperationContext &operation) {
    if (!initialized || stopping.load() || !memory)
        return intent_error(ErrorCode::InvalidState, "memory intent owner is unavailable");
    const auto found = memory_works.find(operation.task);
    if (found == memory_works.end() || found->second.status.suspended ||
        found->second.status.terminal || !interaction_support::permitted(principal, config))
        return intent_error(ErrorCode::PermissionDenied, "memory input is unavailable");
    const auto &binding = found->second.binding;
    if (binding.principal.tenant_id != principal.tenant_id ||
        binding.principal.user_id != principal.user_id ||
        binding.principal.identity_version != principal.identity_version ||
        binding.work.session_id != operation.session ||
        binding.work.task_epoch != operation.task_epoch || ingress.is_nil() ||
        binding.input_source != ingress || (binding.request_current && !binding.request_current()))
        return intent_error(ErrorCode::PermissionDenied, "memory input is unavailable");
    return &found->second;
}

Result<std::optional<PreparedMemoryIntent>>
InteractionCoordinator::prepare_memory_intent(const PrincipalContext &principal,
                                              ControlIngressId ingress, std::string_view text,
                                              const OperationContext &operation) const try {
    if (auto source =
            validate_intent_source(ingress, text, operation, Impl::kMaxMemoryIntentInputBytes);
        !source)
        return source.error();

    std::shared_ptr<MemoryAgentService> service;
    std::uint64_t revision = 0;
    std::vector<ControlIngressId> reference_sources;
    const auto parsed = parse_command(text);
    const auto content = digest_string(text);
    {
        const std::lock_guard lock(impl_->submit_mutex);
        const auto work = impl_->current_memory_input(principal, ingress, operation);
        if (!work)
            return work.error();
        if (work.value()->input_digest != content)
            return intent_error(ErrorCode::PermissionDenied, "memory input is unavailable");
        if (work.value()->prepared_importance)
            return std::optional{PreparedMemoryIntent{*work.value()->prepared_importance}};
        if (!parsed)
            return parsed.error();
        if (!parsed.value())
            return std::optional<PreparedMemoryIntent>{};
        if (references_preference(parsed.value()->intent)) {
            const auto &frame = *work.value();
            const auto &command = *parsed.value();
            const Impl::MemoryWork::InputReference *matched = nullptr;
            const auto *reference = frame.reply_to ? &*frame.reply_to : nullptr;
            const auto delivered_source =
                [&](std::string_view input_id,
                    std::optional<ControlIngressId> expected) -> Result<ControlIngressId> {
                const auto source = impl_->ledger->lookup(input_id);
                if (!source && source.error().code != ErrorCode::NotFound)
                    return source.error();
                if (!source || source.value().ingress_id.is_nil() ||
                    (expected && source.value().ingress_id != *expected) ||
                    source.value().tenant_id != principal.tenant_id ||
                    source.value().user_id != principal.user_id ||
                    source.value().task_id != operation.task ||
                    source.value().session_id != operation.session ||
                    source.value().stage == InputStage::Accepted ||
                    source.value().stage == InputStage::Rejected)
                    return intent_error(ErrorCode::NotFound, "referenced input is unavailable");
                const auto delivery = source.value().delivery;
                // Without recovery stores, the applied proposal proves delivery.
                if (delivery != InputDeliveryState::Delivered &&
                    (impl_->artifacts || delivery != InputDeliveryState::NotDispatched))
                    return intent_error(ErrorCode::NotFound, "referenced input is unavailable");
                return source.value().ingress_id;
            };
            if (command.intent == Intent::CorrectQuoted) {
                const auto quote_digest = digest_string(command.quote);
                for (const auto &candidate : frame.recent_inputs) {
                    if (candidate.digest != quote_digest ||
                        (reference && candidate.input_id != *reference))
                        continue;
                    if (matched)
                        return make_memory_error(MemoryDomainCode::VersionConflict,
                                                 "preference quote matches multiple inputs");
                    matched = &candidate;
                }
                reference = matched ? &matched->input_id : nullptr;
            } else if (command.intent == Intent::CorrectPrevious && !reference &&
                       !frame.recent_inputs.empty()) {
                matched = &frame.recent_inputs.back();
                reference = &matched->input_id;
            }
            if (command.intent == Intent::CorrectMentioned) {
                for (const auto &candidate : frame.recent_inputs) {
                    if (reference && candidate.input_id != *reference)
                        continue;
                    const auto source = delivered_source(candidate.input_id, candidate.ingress);
                    if (source)
                        reference_sources.push_back(source.value());
                    else if (source.error().code != ErrorCode::NotFound)
                        return source.error();
                }
            } else if (reference && !reference->empty()) {
                const auto source = delivered_source(
                    *reference, matched ? std::optional{matched->ingress} : std::nullopt);
                if (!source)
                    return source.error();
                reference_sources.push_back(source.value());
            }
            if (reference_sources.empty() && command.intent != Intent::CorrectMentioned)
                return intent_error(ErrorCode::NotFound,
                                    "preference correction needs an evidenced reference");
        }
        revision = work.value()->revision;
        service = impl_->memory;
    }

    const auto &command = *parsed.value();
    if (command.intent != Intent::Importance) {
        const auto intent = command.intent == Intent::Correct ||
                                    command.intent == Intent::ReportPreferenceChange ||
                                    references_preference(command.intent)
                                ? PreferenceIntent::Correct
                                : PreferenceIntent::Remember;
        std::string statement(command.statement);
        if (command.intent == Intent::ReportPreference ||
            command.intent == Intent::ReportPreferenceChange)
            statement = std::string(command.key) + '=' + statement;
        if (statement.size() > Impl::kMaxMemoryIntentInputBytes)
            return intent_error(ErrorCode::InvalidArgument,
                                "preference statement exceeds its bound");
        auto prepared = service->prepare_preference_intent(
            principal, intent, std::move(statement), ingress, operation, reference_sources,
            command.intent == Intent::CorrectMentioned ? command.quote : std::string_view{},
            command.previous_value);
        if (!prepared)
            return prepared.error();
        return std::optional{PreparedMemoryIntent{std::move(prepared).value()}};
    }

    const auto target = service->resolve_memory_target(
        principal, {MemoryScopeKind::User, MemoryKind::Preference, std::string(command.key)},
        operation);
    if (!target)
        return target.error();
    if (!target.value())
        return intent_error(ErrorCode::NotFound, "no current preference matches the memory input");
    const auto &record = *target.value();
    const std::lock_guard lock(impl_->submit_mutex);
    const auto work = impl_->current_memory_input(principal, ingress, operation);
    if (!work)
        return work.error();
    if (work.value()->revision != revision || work.value()->input_digest != content)
        return intent_error(ErrorCode::PermissionDenied, "memory input was replaced");
    auto &prepared = work.value()->prepared_importance;
    if (!prepared)
        prepared =
            PreferenceImportanceIntent{ingress, record.record, record.version, command.importance};
    return std::optional{PreparedMemoryIntent{*prepared}};
} catch (...) {
    return intent_error(ErrorCode::Unavailable, "memory intent preparation failed");
}

Result<std::optional<PreparedMemoryIntent>>
InteractionCoordinator::prepare_memory_intent_with_model(const PrincipalContext &principal,
                                                         ControlIngressId ingress,
                                                         std::string_view text,
                                                         const OperationContext &operation,
                                                         const MemoryAgentModelConfig &model) const
    try {
    auto direct = prepare_memory_intent(principal, ingress, text, operation);
    if (!direct || direct.value())
        return direct;

    std::shared_ptr<MemoryAgentService> service;
    const auto content = digest_string(text);
    {
        const std::lock_guard lock(impl_->submit_mutex);
        const auto work = impl_->current_memory_input(principal, ingress, operation);
        if (!work)
            return work.error();
        if (work.value()->input_digest != content)
            return intent_error(ErrorCode::PermissionDenied, "memory input is unavailable");
        service = impl_->memory;
    }
    const auto candidate =
        service->interpret_preference(principal, ingress, text, operation, model);
    if (!candidate)
        return candidate.error();
    if (!candidate.value())
        return prepare_memory_intent(principal, ingress, text, operation);
    auto prepared =
        prepare_interpreted_preference(principal, ingress, text, *candidate.value(), operation);
    if (!prepared)
        return prepared.error();
    return std::optional{PreparedMemoryIntent{std::move(prepared).value()}};
} catch (...) {
    return intent_error(ErrorCode::Unavailable, "memory model interpretation failed");
}

Result<PreferenceIntentRequest> InteractionCoordinator::prepare_interpreted_preference(
    const PrincipalContext &principal, ControlIngressId ingress, std::string_view text,
    const InterpretedPreference &interpretation, const OperationContext &operation) const try {
    if (auto source =
            validate_intent_source(ingress, text, operation, Impl::kMaxMemoryIntentInputBytes);
        !source)
        return source.error();
    std::shared_ptr<MemoryAgentService> service;
    const auto content = digest_string(text);
    {
        const std::lock_guard lock(impl_->submit_mutex);
        const auto work = impl_->current_memory_input(principal, ingress, operation);
        if (!work)
            return work.error();
        if (work.value()->input_digest != content)
            return intent_error(ErrorCode::PermissionDenied, "memory input is unavailable");
        service = impl_->memory;
    }

    const auto direct = parse_command(text);
    if (!direct)
        return direct.error();
    if (direct.value())
        return intent_error(ErrorCode::InvalidArgument, "use the built-in memory intent");

    std::string statement;
    switch (interpretation.field) {
    case InterpretedPreferenceField::AnswerStyle:
        statement = "answer.style=";
        break;
    case InterpretedPreferenceField::ConversationLanguage:
        statement = "answer.language=";
        break;
    default:
        return intent_error(ErrorCode::InvalidArgument, "unsupported interpreted preference field");
    }
    const auto value = preference_span_value(text, interpretation.value);
    if (!value)
        return value.error();
    statement.append(value.value());
    if (statement.size() > Impl::kMaxMemoryIntentInputBytes)
        return intent_error(ErrorCode::InvalidArgument, "preference statement exceeds its bound");
    std::string_view previous;
    if (interpretation.previous_value) {
        const auto span = *interpretation.previous_value;
        const auto old = preference_span_value(text, span);
        if (!old)
            return old.error();
        if (span.byte_offset < interpretation.value.byte_offset + interpretation.value.byte_count &&
            interpretation.value.byte_offset < span.byte_offset + span.byte_count)
            return intent_error(ErrorCode::InvalidArgument, "preference evidence overlaps");
        previous = old.value();
    }
    return service->prepare_preference_intent(
        principal, previous.empty() ? PreferenceIntent::Remember : PreferenceIntent::Correct,
        std::move(statement), ingress, operation, {}, {}, previous);
} catch (...) {
    return intent_error(ErrorCode::Unavailable, "interpreted preference preparation failed");
}

Result<PreferenceImportanceReceipt> InteractionCoordinator::submit_preference_importance_intent(
    const PrincipalContext &principal, const PreferenceImportanceIntent &request,
    const OperationContext &operation) try {
    std::shared_ptr<MemoryAgentService> service;
    {
        const std::lock_guard lock(impl_->submit_mutex);
        const auto work = impl_->current_memory_input(principal, request.input_source, operation);
        if (!work)
            return work.error();
        if (work.value()->prepared_importance != request)
            return intent_error(ErrorCode::PermissionDenied,
                                "memory importance intent is unavailable");
        service = impl_->memory;
    }
    return service->confirm_preference_importance(principal, request, operation);
} catch (...) {
    return intent_error(ErrorCode::Unavailable, "memory importance submission failed");
}

Result<MemoryScopeForgetReceipt>
InteractionCoordinator::submit_scope_forget_intent(const PrincipalContext &principal,
                                                   const MemoryScopeForgetRequest &request,
                                                   const OperationContext &operation) try {
    const auto service = impl_->memory_intent_owner(principal);
    if (!service)
        return service.error();
    return service.value()->forget_scope(principal, request, operation);
} catch (...) {
    return intent_error(ErrorCode::Unavailable, "memory scope forget submission failed");
}

Result<std::shared_ptr<MemoryAgentService>>
InteractionCoordinator::Impl::memory_forget_status_owner(const PrincipalContext &principal) {
    const std::unique_lock lock(submit_mutex, std::try_to_lock);
    if (!lock.owns_lock())
        return interaction_error(ErrorCode::Unavailable, InteractionDomainCode::InputInvalid,
                                 "memory forget state is busy", true);
    if (!initialized || stopping.load() || !memory)
        return intent_error(ErrorCode::InvalidState, "memory intent owner is unavailable");
    if (!interaction_support::permitted(principal, config))
        return intent_error(ErrorCode::PermissionDenied, "memory forget state is unavailable");
    return memory;
}

Result<MemoryRecordForgetState>
InteractionCoordinator::record_forget_status(const PrincipalContext &principal,
                                             const MemoryForgetRequest &request,
                                             const OperationContext &operation) const try {
    const auto service = impl_->memory_forget_status_owner(principal);
    if (!service)
        return service.error();
    return service.value()->record_forget_status(principal, request, operation);
} catch (...) {
    return intent_error(ErrorCode::Unavailable, "memory record forget state could not be read");
}

Result<MemoryScopeForgetStatus>
InteractionCoordinator::scope_forget_status(const PrincipalContext &principal,
                                            const MemoryScopeForgetRequest &request,
                                            const OperationContext &operation) const try {
    const auto service = impl_->memory_forget_status_owner(principal);
    if (!service)
        return service.error();
    return service.value()->scope_forget_status(principal, request, operation);
} catch (...) {
    return intent_error(ErrorCode::Unavailable, "memory scope forget state could not be read");
}
} // namespace mira

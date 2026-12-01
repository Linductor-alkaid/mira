#include "interaction_coordinator_support.hpp"

#include <algorithm>
#include <array>

namespace mira {
namespace {
enum class Intent {
    Remember,
    Correct,
    Forget,
    Importance,
    ForgetUserScope,
    ForgetSessionScope,
    ForgetSessionEpisode,
};

struct Command final {
    Intent intent;
    std::string_view key;
    std::string_view statement;
    double importance = 0.0;
};

struct CommandPhrase final {
    Intent intent;
    std::string_view prefix;
};

constexpr std::array phrases{
    CommandPhrase{Intent::Remember, "记住偏好"},
    CommandPhrase{Intent::Correct, "纠正偏好"},
    CommandPhrase{Intent::Forget, "忘掉偏好"},
    CommandPhrase{Intent::Importance, "标记偏好重要性"},
    CommandPhrase{Intent::ForgetUserScope, "忘掉我的用户记忆"},
    CommandPhrase{Intent::ForgetSessionScope, "忘掉当前会话记忆"},
    CommandPhrase{Intent::ForgetSessionEpisode, "忘掉当前会话事件"},
    CommandPhrase{Intent::Remember, "remember preference"},
    CommandPhrase{Intent::Correct, "correct preference"},
    CommandPhrase{Intent::Forget, "forget preference"},
    CommandPhrase{Intent::Importance, "mark preference importance"},
    CommandPhrase{Intent::ForgetUserScope, "forget user memory"},
    CommandPhrase{Intent::ForgetSessionScope, "forget session memory"},
    CommandPhrase{Intent::ForgetSessionEpisode, "forget session episode"},
};

std::optional<MemoryScopeKind> forget_scope_kind(Intent intent) {
    if (intent == Intent::ForgetUserScope)
        return MemoryScopeKind::User;
    if (intent == Intent::ForgetSessionScope)
        return MemoryScopeKind::Session;
    return std::nullopt;
}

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
        if (!argument.empty() && !argument.starts_with(' ') && !argument.starts_with(':') &&
            !argument.starts_with("："))
            continue;
        argument = trim_spaces(argument);
        if (argument.starts_with(':'))
            argument = trim_spaces(argument.substr(1));
        else if (argument.starts_with("："))
            argument = trim_spaces(argument.substr(std::string_view{"："}.size()));

        if (forget_scope_kind(phrase.intent)) {
            if (!argument.empty())
                return intent_error(ErrorCode::InvalidArgument,
                                    "scope forget command requires a standalone scope name");
            return std::optional{Command{phrase.intent, {}, {}}};
        }
        const bool single_line = std::ranges::none_of(argument, [](char character) {
            return static_cast<unsigned char>(character) < ' ' || character == '\x7f';
        });
        if (phrase.intent == Intent::ForgetSessionEpisode) {
            if (argument.empty() || !single_line || argument.find("\u0085") != argument.npos ||
                argument.find("\u2028") != argument.npos ||
                argument.find("\u2029") != argument.npos ||
                !parse_json(to_json_string(JsonValue{std::string(argument)})))
                return intent_error(ErrorCode::InvalidArgument,
                                    "episode forget requires one claim key on a single line");
            return std::optional{Command{phrase.intent, argument, {}}};
        }
        const auto assignment = argument.find('=');
        const auto key = trim_spaces(argument.substr(0, assignment));
        if (key.empty() || !std::ranges::all_of(key, key_character) || !single_line)
            return intent_error(ErrorCode::InvalidArgument,
                                "memory command requires a single line and a preference key");
        if (phrase.intent == Intent::Forget) {
            if (assignment != std::string_view::npos)
                return intent_error(ErrorCode::InvalidArgument,
                                    "forget preference requires one key");
        } else if (assignment == std::string_view::npos ||
                   trim_spaces(argument.substr(assignment + 1)).empty()) {
            return intent_error(ErrorCode::InvalidArgument, "memory command requires key=value");
        }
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
    return std::optional<Command>{};
}

Id128 prepared_id(ControlIngressId source,
                  std::string_view domain = "mira.interaction.memory-input.v1/") {
    const auto digest = digest_string(std::string(domain) + source.to_string());
    std::array<std::uint8_t, 16> bytes{};
    std::copy_n(digest.bytes.begin(), bytes.size(), bytes.begin());
    return Id128{bytes};
}
} // namespace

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
    if (ingress.is_nil() || text.size() > Impl::kMaxMemoryIntentInputBytes || !operation.deadline)
        return intent_error(ErrorCode::InvalidArgument, "memory intent source is invalid");
    if (operation.cancelled())
        return intent_error(ErrorCode::Cancelled, "memory intent preparation was cancelled");
    if (operation.expired(Timestamp::now()))
        return intent_error(ErrorCode::DeadlineExceeded, "memory intent preparation expired");

    std::shared_ptr<MemoryAgentService> service;
    std::uint64_t revision = 0;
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
        if (work.value()->prepared_scope_forget)
            return std::optional{PreparedMemoryIntent{*work.value()->prepared_scope_forget}};
        revision = work.value()->revision;
        service = impl_->memory;
    }

    const auto parsed = parse_command(text);
    if (!parsed)
        return parsed.error();
    if (!parsed.value())
        return std::optional<PreparedMemoryIntent>{};
    const auto &command = *parsed.value();
    if (const auto scope = forget_scope_kind(command.intent)) {
        const std::lock_guard lock(impl_->submit_mutex);
        const auto work = impl_->current_memory_input(principal, ingress, operation);
        if (!work)
            return work.error();
        if (work.value()->revision != revision || work.value()->input_digest != content)
            return intent_error(ErrorCode::PermissionDenied, "memory input was replaced");
        const OperationId id{prepared_id(ingress, "mira.interaction.memory-scope-input.v1/")};
        const MemoryScopeForgetRequest request{id, *scope, ingress};
        work.value()->prepared_scope_forget = request;
        return std::optional{PreparedMemoryIntent{request}};
    }
    const auto id = prepared_id(ingress);
    if (command.intent == Intent::Remember)
        return std::optional{PreparedMemoryIntent{
            PreferenceIntentRequest{PreferenceIntent::Remember,
                                    {MutationId{id}, std::string(command.statement), {}, {}},
                                    ingress}}};

    if (command.intent == Intent::Forget || command.intent == Intent::ForgetSessionEpisode) {
        const bool episode = command.intent == Intent::ForgetSessionEpisode;
        const MemoryTargetSelector selector{
            episode ? MemoryScopeKind::Session : MemoryScopeKind::User,
            episode ? MemoryKind::Episode : MemoryKind::Preference, std::string(command.key)};
        const auto request = service->prepare_record_forget(principal, selector, OperationId{id},
                                                            ingress, operation);
        if (!request)
            return request.error();
        return std::optional{PreparedMemoryIntent{request.value()}};
    }
    const auto target = service->resolve_memory_target(
        principal, {MemoryScopeKind::User, MemoryKind::Preference, std::string(command.key)},
        operation);
    if (!target)
        return target.error();
    if (!target.value())
        return intent_error(ErrorCode::NotFound, "no current preference matches the memory input");
    const auto &record = *target.value();
    if (command.intent == Intent::Importance) {
        const std::lock_guard lock(impl_->submit_mutex);
        const auto work = impl_->current_memory_input(principal, ingress, operation);
        if (!work)
            return work.error();
        if (work.value()->revision != revision || work.value()->input_digest != content)
            return intent_error(ErrorCode::PermissionDenied, "memory input was replaced");
        auto &prepared = work.value()->prepared_importance;
        if (!prepared)
            prepared = PreferenceImportanceIntent{ingress, record.record, record.version,
                                                  command.importance};
        return std::optional{PreparedMemoryIntent{*prepared}};
    }
    return std::optional{PreparedMemoryIntent{PreferenceIntentRequest{
        PreferenceIntent::Correct,
        {MutationId{id}, std::string(command.statement), record.record, record.version},
        ingress}}};
} catch (...) {
    return intent_error(ErrorCode::Unavailable, "memory intent preparation failed");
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
    std::shared_ptr<MemoryAgentService> service;
    bool prepared_input = false;
    {
        const std::lock_guard lock(impl_->submit_mutex);
        if (!impl_->initialized || impl_->stopping.load() || !impl_->memory)
            return intent_error(ErrorCode::InvalidState, "memory intent owner is unavailable");
        if (!interaction_support::permitted(principal, impl_->config))
            return intent_error(ErrorCode::PermissionDenied, "memory scope forget is unavailable");
        const auto work = impl_->current_memory_input(principal, request.input_source, operation);
        prepared_input = work && work.value()->prepared_scope_forget == request;
        service = impl_->memory;
    }
    return service->forget_scope(principal, request, operation, prepared_input);
} catch (...) {
    return intent_error(ErrorCode::Unavailable, "memory scope forget submission failed");
}

Result<MemoryScopeForgetStatus>
InteractionCoordinator::scope_forget_status(const PrincipalContext &principal,
                                            const MemoryScopeForgetRequest &request,
                                            const OperationContext &operation) const try {
    std::shared_ptr<MemoryAgentService> service;
    {
        const std::unique_lock lock(impl_->submit_mutex, std::try_to_lock);
        if (!lock.owns_lock())
            return interaction_error(ErrorCode::Unavailable, InteractionDomainCode::InputInvalid,
                                     "memory scope forget state is busy", true);
        if (!impl_->initialized || impl_->stopping.load() || !impl_->memory)
            return intent_error(ErrorCode::InvalidState, "memory intent owner is unavailable");
        if (!interaction_support::permitted(principal, impl_->config))
            return intent_error(ErrorCode::PermissionDenied, "memory scope forget is unavailable");
        service = impl_->memory;
    }
    return service->scope_forget_status(principal, request, operation);
} catch (...) {
    return intent_error(ErrorCode::Unavailable, "memory scope forget state could not be read");
}
} // namespace mira

#include <mira/agent_persona.hpp>
#include <mira/json.hpp>

#include <istream>

namespace mira {
namespace {

Error persona_error(ErrorCode code, const char *message) {
    Error error;
    error.code = code;
    error.domain = "mira.persona";
    error.safe_message = message;
    return error;
}

} // namespace

Result<AgentPersonaConfiguration> read_agent_persona_config(std::istream &input) {
    // JSON escaping can expand the catalog's 8192-byte instruction limit.
    std::string text(64 * 1024 + 1, '\0');
    input.read(text.data(), static_cast<std::streamsize>(text.size()));
    if (!input.eof() || input.bad())
        return persona_error(ErrorCode::InvalidArgument, "cannot read agent persona within 64 KiB");
    text.resize(static_cast<std::size_t>(input.gcount()));
    const auto document = parse_json(text);
    if (!document)
        return persona_error(ErrorCode::InvalidArgument, "invalid agent persona JSON");
    const auto *id = document.value().find("agent_id");
    const auto *version = document.value().find("version");
    const auto *instructions = document.value().find("instructions");
    if (!id || !id->is_string() || !version || !instructions || !instructions->is_string())
        return persona_error(ErrorCode::InvalidArgument,
                             "agent persona requires agent_id, version and instructions");
    const auto agent = Id128::parse(*id->as_string());
    const auto revision = version->as_integer();
    if (!agent || agent->is_nil() || !revision || *revision <= 0)
        return persona_error(ErrorCode::InvalidArgument,
                             "invalid agent persona identity or version");
    return AgentPersonaConfiguration{
        *agent, {static_cast<std::uint64_t>(*revision), *instructions->as_string()}};
}

Result<void> AgentPersonaCatalog::activate(const AgentPersonaKey &key, AgentPersonaRevision next) {
    constexpr std::size_t kMaxInstructionBytes = 8192;
    if (key.tenant.is_nil() || key.agent.is_nil() || next.version == 0 ||
        next.instructions.size() > kMaxInstructionBytes ||
        next.instructions.find_first_not_of(" \t\r\n\f\v") == std::string::npos ||
        next.instructions.find('\0') != std::string::npos)
        return persona_error(ErrorCode::InvalidArgument, "invalid persona revision");

    const std::lock_guard lock(mutex_);
    const auto found = active_.find(key);
    if (found != active_.end() && found->second.revision->version == next.version) {
        if (found->second.revision->instructions == next.instructions)
            return {};
        return persona_error(ErrorCode::AlreadyExists, "active persona revision has other content");
    }
    if (found == active_.end() && active_.size() >= max_agents_)
        return persona_error(ErrorCode::ResourceExhausted, "persona catalog is at capacity");

    active_.insert_or_assign(key,
                             Entry{std::make_shared<const AgentPersonaRevision>(std::move(next)),
                                   std::make_shared<const bool>(true)});
    return {};
}

Result<AgentPersonaSnapshot> AgentPersonaCatalog::read(const AgentPersonaKey &key) const {
    const std::lock_guard lock(mutex_);
    const auto found = active_.find(key);
    if (found == active_.end())
        return persona_error(ErrorCode::NotFound, "persona has no active revision");
    return AgentPersonaSnapshot{key, found->second.revision, found->second.activation};
}

void AgentPersonaCatalog::deactivate(const AgentPersonaKey &key) {
    const std::lock_guard lock(mutex_);
    active_.erase(key);
}

} // namespace mira

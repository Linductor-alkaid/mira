#pragma once
#include "deployment_fixture.hpp"

namespace {
HostWait wait_limit() { return {std::chrono::steady_clock::now() + 5s, {}}; }
struct PublicDeployment final {
    Deployment deployment;
    DeploymentScript script;
    ServiceConfig &config = deployment.config;
    const HostRoute chat{"alice", "chat", "room"}, mail{"alice", "mail", "box"},
        other{"bob", "chat", "other"};
    const InboundMessage first{{chat, "1"}, "first-input", {}},
        second{{mail, "1"}, "correction", first.input};
    PublicDeployment() {
        config.environment = std::make_shared<adapters::simulator::SimulatorEnvironment>();
        config.models = {scripted_entry("main", script)};
        config.routes = {chat, mail, other};
        config.channel.authorized = [](const HostRoute &, HostAccess) { return true; };
        script.outward->resolve_tool_names = true;
    }
};

// Recalled context may follow the native tool exchange in the model request.
const ToolResultPart *receipt(const ModelRequest &request) {
    for (auto it = request.input.rbegin(); it != request.input.rend(); ++it)
        for (auto &part : it->content)
            if (const auto *r = std::get_if<ToolResultPart>(&part))
                return r;
    return nullptr;
}

bool completed(ManagedConversation &service, const IntakeReceipt &receipt) {
    if (!receipt.acceptance || receipt.reason)
        return false;
    const auto wait = wait_limit();
    do {
        auto progress = service.progress(receipt.input.route, *receipt.acceptance, wait);
        if (!progress)
            return false;
        if (!progress.value().empty()) {
            const auto &work = progress.value().front();
            if (work.state != TaskState::Reasoning)
                return work.state == TaskState::Completed && work.visible_result.empty() &&
                       work.generation && work.work != *receipt.acceptance;
        }
        std::this_thread::sleep_for(5ms);
    } while (std::chrono::steady_clock::now() < wait.deadline);
    return false;
}

bool logged(const std::filesystem::path &log, std::string_view type, std::uintmax_t offset = 0) {
    std::ifstream events(log, std::ios::binary);
    events.seekg(static_cast<std::streamoff>(offset));
    for (std::string line; std::getline(events, line);)
        if (line.find(type) != std::string::npos)
            return true;
    return false;
}

auto journal(const PublicDeployment &d) {
    return d.config.data_directory / d.config.agent_id.to_string() / "events/events.log";
}

// Simulate interruption by restoring the durable journal prefix. No service owns it here.
inline bool interrupt_after(const PublicDeployment &d, std::string_view type) {
    std::ifstream events(journal(d), std::ios::binary);
    for (std::string line; std::getline(events, line);)
        if (line.find(type) != std::string::npos) {
            auto end = events.tellg();
            events.close();
            if (end <= 0)
                return false;
            std::filesystem::resize_file(journal(d), static_cast<std::uintmax_t>(end));
            return true;
        }
    return false;
}

inline bool wait_logged(const PublicDeployment &d, std::string_view type,
                        std::uintmax_t offset = 0) {
    auto until = wait_limit().deadline;
    do {
        if (logged(journal(d), type, offset))
            return true;
        std::this_thread::sleep_for(10ms);
    } while (std::chrono::steady_clock::now() < until);
    return false;
}

inline bool in_order(const PublicDeployment &d, std::initializer_list<std::string_view> types) {
    std::ifstream events(journal(d), std::ios::binary);
    auto next = types.begin();
    for (std::string line; std::getline(events, line);)
        if (line.find(*next) != std::string::npos && ++next == types.end())
            return true;
    return false;
}

} // namespace

#include "support/test.hpp"

#include <mira/adapters/simulator/simulator_environment.hpp>
#include <mira/managed_conversation.hpp>

#include <kairo/executor.hpp>

#include <atomic>
#include <future>
#include <stdexcept>

namespace {
using namespace mira;
using namespace std::chrono_literals;
HostWait wait() { return {std::chrono::steady_clock::now() + 5s, {}}; }
const HostRoute route{"alice", "local", "device"};
const HostRoute other{"alice", "remote", "device"};
const HostRoute moved{"alice", "local", "other"};
const InboundMessage first{{route, "1"}, "原件", {}};
struct Fixture {
    std::filesystem::path root =
        std::filesystem::temp_directory_path() / Id128::generate().to_string();
    Id128 agent = Id128::generate();
    std::atomic<int> effects{0};
    Fixture() { std::filesystem::create_directory(root); }
    ~Fixture() { std::filesystem::remove_all(root); }
    ServiceConfig config(kairo::Executor &executor) {
        return {.executor = executor,
                .data_directory = root,
                .agent_id = agent,
                .routes = {route, other, moved},
                .channel = {[](const HostRoute &, HostAccess access) {
                                return access != HostAccess::Infer;
                            },
                            [this](const HostRoute &, DeliveryOffer &, const OperationContext &) {
                                ++effects;
                                return DeliveryReceipt{};
                            },
                            [this](const HostRoute &, OperationId, const HostWait &) {
                                ++effects;
                                return DeliveryReceipt{};
                            }},
                .environment = std::make_shared<adapters::simulator::SimulatorEnvironment>(),
                .create_model = [this]() -> Result<std::shared_ptr<IModelProvider>> {
                    ++effects;
                    return Error{};
                },
                .tools = {},
                .memory_bytes = 1024 * 1024,
                .pending_inputs = 2,
                .changed = {}};
    }
};

int tool_configuration(kairo::Executor &executor) {
    Fixture fixture;
    auto declaration = [](std::string name) {
        return HostTool{std::move(name), "status", {JsonValue::Object{{"type", "object"}}}, {}};
    };
    for (const auto *name : {"exec", "read", "write", "edit", "grep", "spawn.agent", "computer_use",
                             "read-status", "read.status", "read_status"}) {
        auto config = fixture.config(executor);
        config.tools.push_back(declaration("read_status"));
        config.tools.push_back(declaration(name));
        auto opened = ManagedConversation::open(std::move(config));
        MIRA_CHECK(!opened && opened.error().code == ErrorCode::AlreadyExists);
        MIRA_CHECK(std::filesystem::is_empty(fixture.root));
    }
    auto config = fixture.config(executor);
    config.tools.push_back(declaration("read_status"));
    auto unsupported = ManagedConversation::open(config);
    MIRA_CHECK(!unsupported && unsupported.error().code == ErrorCode::UnsupportedCapability);
    auto &tool = config.tools.front();
    tool.prepare_delivery = [&](const JsonValue &) -> Result<OutboundMessage> {
        ++fixture.effects;
        return OutboundMessage{route, "hello"};
    };
    tool.name = "send_message"; // No Core reservation for a host-chosen name.
    tool.parameters = {};
    MIRA_CHECK(ManagedConversation::open(config).error().code == ErrorCode::InvalidArgument);
    tool.parameters = {JsonValue::Object{{"type", "object"}}};
    config.channel.send = {};
    MIRA_CHECK(ManagedConversation::open(config).error().code == ErrorCode::InvalidArgument);
    MIRA_CHECK(std::filesystem::is_empty(fixture.root) && fixture.effects == 0);
    config.tools.clear();
    config.channel.lookup = {};
    auto intake = ManagedConversation::open(config);
    MIRA_CHECK(intake && intake.value()->close(wait()));
    return 0;
}

int receipts(kairo::Executor &executor) {
    Fixture fixture;
    auto service = ManagedConversation::open(fixture.config(executor));
    MIRA_CHECK(service);
    auto &api = *service.value();
    MIRA_CHECK(!ManagedConversation::open(fixture.config(executor)));
    MIRA_CHECK(api.inspect(first.input, wait()).error().code == ErrorCode::NotFound);
    MIRA_CHECK(api.receive(first, {}).reason->code == ErrorCode::DeadlineExceeded);
    auto stop = wait();
    stop.stop_requested = [] { return true; };
    MIRA_CHECK(api.receive(first, stop).reason->code == ErrorCode::Cancelled);
    MIRA_CHECK(!api.inspect(first.input, wait()));
    MIRA_CHECK(api.receive({first.input, "\xff", {}}, wait()).state == IntakeState::Rejected);
    std::promise<void> start;
    auto ready = start.get_future().share();
    auto send = [&] {
        ready.wait();
        return api.receive(first, wait());
    };
    auto a = executor.submit_auto(send);
    auto b = executor.submit_auto(send);
    start.set_value();
    auto original = a.get();
    auto same = b.get();
    MIRA_CHECK(original.state == IntakeState::Accepted && original.acceptance &&
               !original.acceptance->is_nil());
    MIRA_CHECK(same.state == IntakeState::Accepted && same.acceptance == original.acceptance);
    MIRA_CHECK(api.receive({first.input, "changed", {}}, wait()).reason->code ==
               ErrorCode::AlreadyExists);
    MIRA_CHECK(api.receive({{moved, "1"}, first.text, {}}, wait()).state == IntakeState::Rejected);
    MIRA_CHECK(api.inspect({moved, "1"}, wait()).error().code == ErrorCode::NotFound);
    MIRA_CHECK(api.receive({first.input, first.text, InputReference{route, "0"}}, wait()).state ==
               IntakeState::Rejected);
    const InboundMessage second{{other, "1"}, "更正", first.input};
    const auto accepted = api.receive(second, wait());
    MIRA_CHECK(accepted.acceptance && accepted.acceptance != original.acceptance);
    MIRA_CHECK(api.receive({{route, "2"}, "new", {}}, wait()).reason->code ==
               ErrorCode::ResourceExhausted);
    MIRA_CHECK(api.receive(first, wait()).acceptance == original.acceptance);
    const auto progress = api.progress(route, *original.acceptance, wait());
    MIRA_CHECK(progress && progress.value().size() == 1 &&
               progress.value()[0].work != *original.acceptance);
    MIRA_CHECK(api.progress(other, *original.acceptance, wait()).error().code ==
               ErrorCode::NotFound);
    MIRA_CHECK(api.progress(moved, *original.acceptance, wait()).error().code ==
               ErrorCode::NotFound);
    MIRA_CHECK(api.progress(route, {}, wait()).error().code == ErrorCode::InvalidArgument);
    MIRA_CHECK(api.progress(route, *original.acceptance, stop).error().code ==
               ErrorCode::Cancelled);
    MIRA_CHECK(api.progress(route, *original.acceptance, {}).error().code ==
               ErrorCode::DeadlineExceeded);
    const auto takeover = api.control(
        route, {OperationId::generate(), ControlKind::TakeOver, {}, "desktop", 1}, wait());
    MIRA_CHECK(takeover.state == ControlState::Rejected &&
               takeover.reason->code == ErrorCode::UnsupportedCapability);
    MIRA_CHECK(api.close(stop).value().state == CloseState::Draining);
    MIRA_CHECK(api.receive(first, wait()).reason->code == ErrorCode::InvalidState);
    MIRA_CHECK(!ManagedConversation::open(fixture.config(executor)));
    MIRA_CHECK(api.close(wait()).value().state == CloseState::Closed);
    MIRA_CHECK(api.close(wait()).value().pending_work == 2);
    auto wrong = fixture.config(executor);
    wrong.agent_id = Id128::generate();
    MIRA_CHECK(!ManagedConversation::open(std::move(wrong)));
    auto cfg = fixture.config(executor);
    cfg.pending_inputs = 1;
    auto again = ManagedConversation::open(std::move(cfg));
    MIRA_CHECK(again);
    MIRA_CHECK(again.value()->inspect(first.input, wait()).value().acceptance ==
               original.acceptance);
    MIRA_CHECK(again.value()->receive(second, wait()).acceptance == accepted.acceptance);
    MIRA_CHECK(again.value()->receive({{route, "2"}, "new", {}}, wait()).state ==
               IntakeState::Rejected);
    MIRA_CHECK(again.value()->close(wait()).value().pending_work == 2);
    MIRA_CHECK(fixture.effects == 0);
    return 0;
}

int permissions_and_wait(kairo::Executor &executor) {
    Fixture fixture;
    auto config = fixture.config(executor);
    std::atomic<bool> authorized = true;
    std::atomic<bool> fault = false;
    config.channel.authorized = [&](const HostRoute &, HostAccess access) {
        if (fault)
            throw std::runtime_error("secret");
        return authorized.load() && access != HostAccess::Infer;
    };
    auto opened = ManagedConversation::open(std::move(config));
    MIRA_CHECK(opened);
    auto &api = *opened.value();
    auto stop = wait();
    // Stop the caller on its first post-submission poll. Writer owns the original.
    int polls = 0;
    stop.stop_requested = [&] { return ++polls == 3; };
    const auto lost = api.receive(first, stop);
    MIRA_CHECK(lost.state == IntakeState::WriteUncertain && !lost.acceptance);
    const auto found = api.inspect(first.input, wait());
    MIRA_CHECK(found && found.value().state == IntakeState::Accepted);
    MIRA_CHECK(api.receive(first, wait()).acceptance == found.value().acceptance);
    authorized = false;
    MIRA_CHECK(api.progress(route, *found.value().acceptance, wait()).error().code ==
               ErrorCode::PermissionDenied);
    MIRA_CHECK(api.progress(route, Id128::generate(), wait()).error().code ==
               ErrorCode::PermissionDenied);
    MIRA_CHECK(api.inspect(first.input, wait()).error().code == ErrorCode::PermissionDenied);
    MIRA_CHECK(api.inspect({route, "absent"}, wait()).error().code == ErrorCode::PermissionDenied);
    MIRA_CHECK(!api.receive(first, wait()).acceptance);
    authorized = true;
    fault = true;
    const auto rejected = api.receive(first, wait());
    MIRA_CHECK(rejected.state == IntakeState::Rejected &&
               rejected.reason->safe_message.find("secret") == std::string::npos);
    fault = false;
    MIRA_CHECK(
        api.receive({{{"unknown", "local", "device"}, "x"}, "body", {}}, wait()).reason->code ==
        ErrorCode::PermissionDenied);
    MIRA_CHECK(api.close(wait()).value().pending_work == 1);
    return 0;
}

int file_budget(kairo::Executor &executor) {
    Fixture fixture;
    auto config = fixture.config(executor);
    config.memory_bytes = 96 * 1024;
    auto opened = ManagedConversation::open(std::move(config));
    MIRA_CHECK(opened);
    auto &api = *opened.value();
    const InboundMessage large{{route, "large"}, std::string(64000, 'x'), {}};
    const auto result = api.receive(large, wait());
    MIRA_CHECK(result.state == IntakeState::WriteUncertain ||
               result.state == IntakeState::Rejected);
    MIRA_CHECK(!result.acceptance);
    if (result.state == IntakeState::WriteUncertain) {
        MIRA_CHECK(api.inspect(large.input, wait()).error().code == ErrorCode::ExecutionUncertain);
        MIRA_CHECK(api.receive(first, wait()).state != IntakeState::Accepted);
    }
    std::uintmax_t bytes = 0;
    for (const auto &entry : std::filesystem::directory_iterator(fixture.root))
        bytes += entry.file_size();
    MIRA_CHECK(bytes <= 96 * 1024);
    MIRA_CHECK(api.close(wait()).value().state == CloseState::Closed);
    auto recovered = ManagedConversation::open(fixture.config(executor));
    MIRA_CHECK(recovered);
    MIRA_CHECK(recovered.value()->inspect(large.input, wait()).error().code == ErrorCode::NotFound);
    MIRA_CHECK(recovered.value()->receive(large, wait()).state == IntakeState::Accepted);
    MIRA_CHECK(recovered.value()->close(wait()).value().pending_work == 1);
    return 0;
}

int close_during_authorization(kairo::Executor &executor) {
    Fixture fixture;
    auto config = fixture.config(executor);
    ManagedConversation *api = nullptr;
    CloseState state{};
    config.channel.authorized = [&](const HostRoute &, HostAccess) {
        state = api->close(wait()).value().state;
        return true;
    };
    auto opened = ManagedConversation::open(std::move(config));
    MIRA_CHECK(opened);
    api = opened.value().get();
    const auto rejected = api->receive(first, wait());
    MIRA_CHECK(state == CloseState::Draining);
    MIRA_CHECK(rejected.state == IntakeState::Rejected &&
               rejected.reason->code == ErrorCode::InvalidState);
    MIRA_CHECK(api->close(wait()).value().pending_work == 0);
    return 0;
}

int closing(kairo::Executor &executor) {
    Fixture fixture;
    auto config = fixture.config(executor);
    std::promise<void> entered, release;
    auto gate = release.get_future().share();
    config.channel.authorized = [&](const HostRoute &, HostAccess) {
        entered.set_value();
        return gate.wait_for(5s) == std::future_status::ready;
    };
    auto opened = ManagedConversation::open(std::move(config));
    MIRA_CHECK(opened);
    auto &api = *opened.value();
    auto input = executor.submit_auto([&] { return api.receive(first, wait()); });
    const auto ready = entered.get_future().wait_for(2s);
    const auto closing = api.close({std::chrono::steady_clock::now() + 10ms, {}});
    release.set_value();
    const auto result = input.get();
    MIRA_CHECK(ready == std::future_status::ready && closing &&
               closing.value().state == CloseState::Draining);
    MIRA_CHECK(result.state == IntakeState::Rejected &&
               result.reason->code == ErrorCode::InvalidState);
    MIRA_CHECK(api.close(wait()).value().pending_work == 0);
    return 0;
}
} // namespace

int main() {
    kairo::Executor executor;
    kairo::ExecutorConfig config;
    config.min_threads = config.max_threads = 2;
    MIRA_CHECK(executor.initialize(config));
    MIRA_CHECK(tool_configuration(executor) == 0);
    MIRA_CHECK(receipts(executor) == 0);
    MIRA_CHECK(permissions_and_wait(executor) == 0);
    MIRA_CHECK(file_budget(executor) == 0);
    MIRA_CHECK(close_during_authorization(executor) == 0);
    MIRA_CHECK(closing(executor) == 0);
    MIRA_CHECK(executor.shutdown(true) == kairo::ShutdownResult::Completed);
    Fixture fixture;
    MIRA_CHECK(!ManagedConversation::open(fixture.config(executor)));
    MIRA_CHECK(std::filesystem::is_empty(fixture.root));
    return 0;
}

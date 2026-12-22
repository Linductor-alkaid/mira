#include "support/m3_support.hpp"
#include "support/test.hpp"

#include <kairo/executor.hpp>
#include <mira/adapters/simulator/simulator_environment.hpp>
#include <mira/managed_conversation.hpp>

#include <atomic>
#include <cstdlib>
#include <future>
#include <stdexcept>

namespace {
using namespace mira;
using namespace mira::testing;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
const HostRoute route{"someone", "local", "device"};
const InboundMessage first{{route, "1"}, "first original", {}};
const InboundMessage second{{route, "2"}, "second original", first.input};
HostWait wait() { return {Clock::now() + 5s, {}}; }

enum class Evidence { Normal, Unwritten, Empty, Stale, Contradictory };
class Model final : public IModelProvider {
  public:
    const ModelProfile &profile() const override { return profile_; }
    Result<ModelResponse> infer(const ModelRequest &request, const OperationContext &ctx,
                                const ProviderInferOptions &) override {
        ++calls;
        if (!ctx.deadline || ctx.operation != request.operation_id || !request.tools.empty())
            invalid = true;
        if (evidence != Evidence::Normal) {
            trace = {};
            if (evidence != Evidence::Empty) {
                trace.request_id =
                    evidence == Evidence::Stale ? ModelRequestId::generate() : request.request_id;
                trace.confirmed_unwritten = true;
                trace.write_started = evidence == Evidence::Contradictory;
            }
            return make_model_error(ModelDomainCode::ModelDeadlineExceeded, "fixture timeout", true,
                                    request.operation_id);
        }
        auto response = run(request, ctx);
        response.request_id = request.request_id;
        response.operation_id = request.operation_id;
        response.profile_id = request.profile_id;
        return response;
    }
    const TransportTrace &last_trace() const override { return trace; }
    TransportTrace trace;
    Evidence evidence = Evidence::Normal;
    void set_timeout(std::chrono::milliseconds timeout) { profile_.deadlines.total = timeout; }
    std::atomic<int> calls{0};
    std::atomic<bool> invalid{false};
    std::function<ModelResponse(const ModelRequest &, const OperationContext &)> run =
        [](const auto &, const auto &) { return text_response("private draft"); };

  private:
    ModelProfile profile_ =
        make_profile(ProtocolDialect::OpenAIChatCompletionsV1, "https://fixture.test");
};
struct Fixture {
    std::filesystem::path root =
        std::filesystem::temp_directory_path() / Id128::generate().to_string();
    Id128 agent = Id128::generate();
    std::shared_ptr<Model> model = std::make_shared<Model>();
    std::atomic<int> effects{0};
    std::atomic<int> factories{0};
    Fixture() { std::filesystem::create_directory(root); }
    ~Fixture() { std::filesystem::remove_all(root); }
    ServiceConfig config(kairo::Executor &executor) {
        return {.executor = executor,
                .data_directory = root,
                .agent_id = agent,
                .routes = {route},
                .channel = {[](const HostRoute &, HostAccess) { return true; },
                            [this](const HostRoute &, std::string_view, const OperationContext &) {
                                ++effects;
                                return DeliveryState::Delivered;
                            },
                            [this](const HostRoute &, OperationId, const HostWait &) {
                                ++effects;
                                return DeliveryState::Unknown;
                            }},
                .environment = std::make_shared<adapters::simulator::SimulatorEnvironment>(),
                .create_model = [this]() -> Result<std::shared_ptr<IModelProvider>> {
                    ++factories;
                    return std::shared_ptr<IModelProvider>(model);
                },
                .tools = {},
                .memory_bytes = 2 * 1024 * 1024,
                .pending_inputs = 10,
                .changed = {}};
    }
};
std::optional<WorkView> until(ManagedConversation &api, Id128 acceptance, TaskState expected,
                              const HostRoute &lookup = route) {
    const auto limit = wait();
    while (Clock::now() < limit.deadline) {
        auto progress = api.progress(lookup, acceptance, limit);
        if (!progress || progress.value().size() != 1)
            return {};
        auto view = progress.value().front();
        if (view.work.is_nil() || view.work == acceptance || view.generation != 1 ||
            !view.visible_result.empty())
            return {};
        if (view.state == expected)
            return view;
    }
    return {};
}
int busy(kairo::Executor &executor) {
    Fixture f;
    std::promise<void> entered, release;
    auto gate = release.get_future().share();
    f.model->run = [&](const ModelRequest &request, const OperationContext &ctx) {
        if (f.model->calls == 1) {
            bool found = false;
            for (const auto &item : request.input)
                for (const auto &part : item.content)
                    if (const auto *text = std::get_if<TextPart>(&part);
                        text && text->text.find(first.text) != std::string::npos)
                        found = true;
            if (!found)
                f.model->invalid = true;
            entered.set_value();
            if (gate.wait_for(5s) != std::future_status::ready || ctx.cancelled())
                f.model->invalid = true;
            return text_response("private draft");
        }
        auto thinking = text_response("");
        thinking.output.clear();
        thinking.output.emplace_back(ThinkingPart{"not an answer", {}, false});
        return thinking;
    };
    auto service = ManagedConversation::open(f.config(executor));
    MIRA_CHECK(service);
    auto &api = *service.value();
    auto lost = wait();
    int polls = 0;
    lost.stop_requested = [&] { return ++polls == 3; };
    MIRA_CHECK(api.receive(first, lost).state == IntakeState::WriteUncertain);
    MIRA_CHECK(entered.get_future().wait_for(3s) == std::future_status::ready);
    const auto id = *api.inspect(first.input, wait()).value().acceptance;
    const auto running = until(api, id, TaskState::Reasoning);
    MIRA_CHECK(running);
    const auto next = api.receive(second, wait());
    MIRA_CHECK(next.acceptance && until(api, *next.acceptance, TaskState::Idle));
    MIRA_CHECK(api.receive(first, wait()).acceptance == id && f.model->calls == 1);
    MIRA_CHECK(api.control(route,
                           {OperationId::generate(), ControlKind::TakeOver, {}, "desktop", 1},
                           wait())
                   .state == ControlState::Rejected);
    release.set_value();
    auto held = until(api, id, TaskState::Verifying);
    MIRA_CHECK(held && held->work == running->work);
    MIRA_CHECK(until(api, *next.acceptance, TaskState::Failed));
    MIRA_CHECK(api.close(wait()).value().state == CloseState::Closed);
    auto reopened = ManagedConversation::open(f.config(executor));
    MIRA_CHECK(reopened && reopened.value()->receive(first, wait()).acceptance == id);
    auto same = until(*reopened.value(), id, TaskState::Verifying);
    MIRA_CHECK(same && same->work == held->work);
    MIRA_CHECK(reopened.value()->close(wait()).value().pending_work == 2);
    MIRA_CHECK(f.model->calls == 2 && !f.model->invalid && !f.effects);
    return 0;
}
int restart(kairo::Executor &executor) {
    Fixture f;
    auto config = f.config(executor);
    std::atomic<int> checks{0};
    config.channel.authorized = [&](const HostRoute &, HostAccess access) {
        return access != HostAccess::Infer || ++checks == 1;
    };
    auto denied = ManagedConversation::open(std::move(config));
    MIRA_CHECK(denied);
    auto id = *denied.value()->receive(first, wait()).acceptance;
    auto paused = until(*denied.value(), id, TaskState::Paused);
    MIRA_CHECK(paused && checks == 2 && f.model->calls == 0);
    MIRA_CHECK(denied.value()->close(wait()).value().pending_effects.empty());
    auto removed = f.config(executor);
    removed.routes.front().source = "someone-else";
    auto isolated = ManagedConversation::open(std::move(removed));
    MIRA_CHECK(isolated);
    auto other = second;
    other.input.route.source = "someone-else";
    const auto other_id = isolated.value()->receive(other, wait()).acceptance;
    MIRA_CHECK(other_id &&
               until(*isolated.value(), *other_id, TaskState::Verifying, other.input.route));
    MIRA_CHECK(isolated.value()->close(wait()).value().pending_effects.empty());
    MIRA_CHECK(f.factories == 2 && f.model->calls == 1);
    f.model->calls = 0;
    auto broken = f.config(executor);
    broken.create_model = []() -> Result<std::shared_ptr<IModelProvider>> {
        throw std::runtime_error("secret");
    };
    auto unavailable = ManagedConversation::open(std::move(broken));
    MIRA_CHECK(unavailable);
    auto second_id = *unavailable.value()->receive(second, wait()).acceptance;
    MIRA_CHECK(until(*unavailable.value(), second_id, TaskState::Paused));
    MIRA_CHECK(unavailable.value()->close(wait()).value().pending_effects.empty());
    f.model->run = [&](const ModelRequest &, const OperationContext &) {
        if (f.model->calls == 1)
            throw std::runtime_error("unknown handoff");
        return text_response("done");
    };
    auto active = ManagedConversation::open(f.config(executor));
    MIRA_CHECK(active);
    auto unknown = until(*active.value(), id, TaskState::Recovering);
    MIRA_CHECK(unknown && unknown->work == paused->work);
    MIRA_CHECK(until(*active.value(), second_id, TaskState::Verifying));
    auto report = active.value()->close(wait()).value();
    MIRA_CHECK(report.state == CloseState::ClosedWithPendingEffects &&
               report.pending_effects.size() == 1);
    MIRA_CHECK(!report.pending_effects.front().is_nil() &&
               report.pending_effects.front().value != id &&
               report.pending_effects.front().value != paused->work);
    auto check = ManagedConversation::open(f.config(executor));
    MIRA_CHECK(check && check.value()->receive(first, wait()).acceptance == id);
    MIRA_CHECK(until(*check.value(), id, TaskState::Recovering));
    MIRA_CHECK(check.value()->close(wait()).value().pending_effects == report.pending_effects);
    MIRA_CHECK(f.model->calls == 2 && !f.effects);
    return 0;
}
int dispatch_evidence(kairo::Executor &executor) {
    for (const auto evidence :
         {Evidence::Unwritten, Evidence::Empty, Evidence::Stale, Evidence::Contradictory}) {
        Fixture f;
        f.model->evidence = evidence;
        auto service = ManagedConversation::open(f.config(executor));
        MIRA_CHECK(service);
        const auto id = service.value()->receive(first, wait()).acceptance;
        const bool unsent = evidence == Evidence::Unwritten;
        const auto phase = unsent ? TaskState::Failed : TaskState::Recovering;
        MIRA_CHECK(id && until(*service.value(), *id, phase));
        auto report = service.value()->close(wait()).value();
        MIRA_CHECK(report.pending_effects.size() == (unsent ? 0U : 1U) && f.model->calls == 1);
        f.model->evidence = Evidence::Normal;
        auto reopened = ManagedConversation::open(f.config(executor));
        MIRA_CHECK(reopened && reopened.value()->receive(first, wait()).acceptance == id);
        MIRA_CHECK(until(*reopened.value(), *id, phase));
        auto next = reopened.value()->receive(second, wait()).acceptance;
        MIRA_CHECK(next && until(*reopened.value(), *next, TaskState::Verifying));
        MIRA_CHECK(reopened.value()->close(wait()).value().pending_effects ==
                   report.pending_effects);
        MIRA_CHECK(f.model->calls == 2 && !f.effects);
    }
    return 0;
}
int incomplete(kairo::Executor &executor) {
    Fixture f;
    f.model->run = [](const ModelRequest &, const OperationContext &) {
        auto partial = text_response("truncated");
        partial.status = ModelCompletionStatus::Incomplete;
        return partial;
    };
    auto service = ManagedConversation::open(f.config(executor));
    MIRA_CHECK(service);
    const auto receipt = service.value()->receive(first, wait());
    MIRA_CHECK(receipt.acceptance &&
               until(*service.value(), *receipt.acceptance, TaskState::Failed));
    MIRA_CHECK(service.value()->close(wait()).value().pending_effects.empty());
    MIRA_CHECK(f.model->calls == 1 && !f.effects);
    return 0;
}
int deadline(kairo::Executor &executor) {
    Fixture f;
    f.model->set_timeout(250ms);
    std::promise<void> never;
    auto blocked = never.get_future();
    f.model->run = [&](const ModelRequest &, const OperationContext &ctx) {
        if (ctx.deadline && *ctx.deadline <= Clock::now() + 250ms)
            blocked.wait_until(*ctx.deadline);
        else
            f.model->invalid = true;
        return text_response("expired draft");
    };
    auto service = ManagedConversation::open(f.config(executor));
    MIRA_CHECK(service);
    const auto receipt = service.value()->receive(first, wait());
    MIRA_CHECK(receipt.acceptance &&
               until(*service.value(), *receipt.acceptance, TaskState::Failed));
    MIRA_CHECK(service.value()->close(wait()).value().pending_effects.empty());
    MIRA_CHECK(!f.model->invalid && f.model->calls == 1 && !f.effects);
    return 0;
}
int cancellation(kairo::Executor &executor) {
    Fixture f;
    std::promise<void> entered, release;
    auto gate = release.get_future().share();
    std::atomic<bool> cancelled{false};
    ManagedConversation *api = nullptr;
    f.model->run = [&](const ModelRequest &, const OperationContext &ctx) {
        const auto state = api->close(wait()).value().state;
        entered.set_value();
        if (gate.wait_for(5s) == std::future_status::ready)
            cancelled = ctx.cancelled() && state == CloseState::Draining;
        return text_response("too late");
    };
    auto service = ManagedConversation::open(f.config(executor));
    MIRA_CHECK(service);
    api = service.value().get();
    auto id = *api->receive(first, wait()).acceptance;
    MIRA_CHECK(entered.get_future().wait_for(2s) == std::future_status::ready);
    MIRA_CHECK(api->close({Clock::now() + 10ms, {}}).value().state == CloseState::Draining);
    MIRA_CHECK(!ManagedConversation::open(f.config(executor)));
    release.set_value();
    MIRA_CHECK(api->close(wait()).value().state == CloseState::Closed && cancelled);
    auto reopened = ManagedConversation::open(f.config(executor));
    MIRA_CHECK(reopened && until(*reopened.value(), id, TaskState::Failed));
    MIRA_CHECK(reopened.value()->close(wait()).value().pending_work == 1);
    MIRA_CHECK(f.model->calls == 1 && !f.effects);
    return 0;
}
// The child exits inside the actual provider, before the response can be recorded.
int crash_probe(kairo::Executor &executor, const char *directory, bool crash) {
    Fixture f;
    auto config = f.config(executor);
    std::filesystem::remove(f.root); // _Exit bypasses fixture cleanup.
    config.data_directory = directory;
    config.agent_id = *Id128::parse("11111111111111111111111111111111");
    if (crash) {
        f.model->run = [](const ModelRequest &request,
                          const OperationContext &ctx) -> ModelResponse {
            std::cerr << request.request_id.to_string() << std::endl;
            std::cout << ctx.operation.to_string() << std::endl;
            std::_Exit(42);
        };
    }
    auto service = ManagedConversation::open(std::move(config));
    MIRA_CHECK(service);
    auto &api = *service.value();
    auto receipt = api.receive(first, wait());
    MIRA_CHECK(receipt.acceptance);
    MIRA_CHECK(until(api, *receipt.acceptance, TaskState::Recovering));
    MIRA_CHECK(!crash);
    const auto next = api.receive(second, wait());
    MIRA_CHECK(next.acceptance && until(api, *next.acceptance, TaskState::Verifying));
    auto report = api.close(wait()).value();
    MIRA_CHECK(report.state == CloseState::ClosedWithPendingEffects &&
               report.pending_effects.size() == 1);
    MIRA_CHECK(f.model->calls == 1 && !f.effects);
    std::cout << report.pending_effects.front().to_string() << std::endl;
    return 0;
}
} // namespace
int main(int argc, char **argv) {
    kairo::Executor executor;
    kairo::ExecutorConfig config;
    config.min_threads = config.max_threads = 1;
    MIRA_CHECK(executor.initialize(config));
    if (argc == 3) {
        const int result = crash_probe(executor, argv[2], std::string_view(argv[1]) == "crash");
        MIRA_CHECK(executor.shutdown(true) == kairo::ShutdownResult::Completed);
        return result;
    }
    MIRA_CHECK(busy(executor) == 0);
    MIRA_CHECK(restart(executor) == 0);
    MIRA_CHECK(dispatch_evidence(executor) == 0);
    MIRA_CHECK(incomplete(executor) == 0);
    MIRA_CHECK(deadline(executor) == 0);
    MIRA_CHECK(cancellation(executor) == 0);
    MIRA_CHECK(executor.shutdown(true) == kairo::ShutdownResult::Completed);
    return 0;
}

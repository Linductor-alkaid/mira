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
    std::function<void(const OperationContext &)> before_take;
    bool refuse = false;
    bool commands = false;
    Result<ModelResponse> accept(ModelOffer &offer, const OperationContext &ctx,
                                 const ProviderInferOptions &options) override {
        if (refuse)
            return IModelProvider::accept(offer, ctx, options);
        if (before_take)
            before_take(ctx);
        const auto *request = offer.take();
        if (offer.take())
            invalid = true;
        if (!request)
            return text_response("not a real response");
        return infer(*request, ctx, options);
    }
    Result<ModelResponse> infer(const ModelRequest &request, const OperationContext &ctx,
                                const ProviderInferOptions &) override {
        ++calls;
        if (!ctx.deadline || ctx.operation != request.operation_id ||
            (commands ? request.tools.size() != 1 || request.tools.front().wire_name != "exec"
                      : !request.tools.empty()))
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
    ModelAttemptReceipt lookup_attempt(ModelRequestId id, const OperationContext &ctx) override {
        ++lookups;
        if (!ctx.deadline || ctx.operation.is_nil() || id.is_nil())
            invalid = true;
        return lookup ? lookup(id, ctx) : IModelProvider::lookup_attempt(id, ctx);
    }
    ModelAttemptReceipt proof(ModelRequestId id, const OperationContext &ctx) const {
        return {ModelAttemptState::Unsent, ctx.operation, id, profile_.profile_digest(), {}, {}};
    }
    void text_only() { profile_.capabilities.function_tools.supported = false; }
    void fixed_profile() {
        profile_.id = *ModelProfileId::parse("22222222222222222222222222222222");
    }
    std::function<ModelAttemptReceipt(ModelRequestId, const OperationContext &)> lookup;
    std::atomic<int> lookups{0};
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
int correction_during_check(kairo::Executor &executor, bool builtin) {
    Fixture f;
    auto config = f.config(executor);
    auto transport = std::make_shared<MockHttpTransport>(nullptr);
    if (builtin) {
        auto profile = std::make_shared<ModelProfile>(f.model->profile());
        transport->enqueue_json(
            200,
            R"({"choices":[{"index":0,"message":{"role":"assistant","content":"ok"},"finish_reason":"stop"}]})");
        config.create_model = [profile, transport] {
            return make_chat_provider(profile, transport);
        };
    }
    std::promise<void> checking, release;
    auto gate = release.get_future();
    int checks = 0;
    config.channel.authorized = [&](const HostRoute &, HostAccess access) {
        if (access == HostAccess::Infer && ++checks == 2) {
            checking.set_value();
            if (gate.wait_for(5s) != std::future_status::ready)
                f.model->invalid = true;
        }
        return true;
    };
    auto service = ManagedConversation::open(std::move(config));
    MIRA_CHECK(service);
    auto &api = *service.value();
    auto old = api.receive(first, wait()).acceptance;
    MIRA_CHECK(old && checking.get_future().wait_for(2s) == std::future_status::ready);
    auto correction = api.receive(second, wait()).acceptance;
    release.set_value();
    MIRA_CHECK(correction);
    auto latest = until(api, *correction, TaskState::Verifying);
    MIRA_CHECK(latest && !latest->held_by_newer_input);
    if (builtin) {
        auto requests = transport->recorded();
        MIRA_CHECK(requests.size() == 1 &&
                   requests.front().body.find(second.text) != std::string::npos &&
                   requests.front().body.find(first.text) == std::string::npos);
    } else {
        MIRA_CHECK(f.model->calls == 1);
    }
    auto held = until(api, *old, TaskState::Paused);
    MIRA_CHECK(held && held->held_by_newer_input);
    MIRA_CHECK(api.close(wait()).value().pending_effects.empty());
    f.factories = 0;
    auto reopened = ManagedConversation::open(f.config(executor));
    MIRA_CHECK(reopened && reopened.value()->receive(first, wait()).acceptance == old);
    auto next = reopened.value()->receive({{route, "3"}, "third", {}}, wait()).acceptance;
    MIRA_CHECK(next && until(*reopened.value(), *next, TaskState::Verifying));
    auto same = until(*reopened.value(), *old, TaskState::Paused);
    MIRA_CHECK(same && same->held_by_newer_input && same->work == held->work);
    MIRA_CHECK(reopened.value()->close(wait()).value().pending_effects.empty() && f.factories == 1);
    MIRA_CHECK(!f.model->invalid && !f.effects);
    return 0;
}
int corrections_before_handoff(kairo::Executor &executor) {
    for (bool in_factory : {true, false}) {
        Fixture f;
        auto config = f.config(executor);
        auto moved = second;
        moved.input.route.destination = "other-device";
        moved.refers_to.reset();
        config.routes.push_back(moved.input.route);
        const InboundMessage latest{{route, "3"}, "last original", {}};
        std::promise<void> entered, release;
        auto gate = release.get_future();
        int offers = 0;
        auto block = [&] {
            entered.set_value();
            if (gate.wait_for(5s) != std::future_status::ready)
                f.model->invalid = true;
        };
        config.create_model = [&]() -> Result<std::shared_ptr<IModelProvider>> {
            if (++f.factories == 1 && in_factory)
                block();
            return std::shared_ptr<IModelProvider>(f.model);
        };
        f.model->before_take = [&](const OperationContext &) {
            if (++offers == 1 && !in_factory)
                block();
        };
        auto service = ManagedConversation::open(std::move(config));
        MIRA_CHECK(service);
        auto &api = *service.value();
        auto old = api.receive(first, wait()).acceptance;
        MIRA_CHECK(old && entered.get_future().wait_for(2s) == std::future_status::ready);
        auto middle = api.receive(moved, wait()).acceptance;
        auto last = api.receive(latest, wait()).acceptance;
        release.set_value();
        MIRA_CHECK(middle && last && until(api, *last, TaskState::Verifying));
        auto a = until(api, *old, TaskState::Paused);
        auto b = until(api, *middle, TaskState::Paused, moved.input.route);
        MIRA_CHECK(a && a->held_by_newer_input && b && b->held_by_newer_input);
        MIRA_CHECK(!api.progress(route, *middle, wait()));
        MIRA_CHECK(api.close(wait()).value().pending_effects.empty());
        MIRA_CHECK(f.factories == 2 && offers == (in_factory ? 1 : 2));
        MIRA_CHECK(f.model->calls == 1 && !f.model->invalid && !f.effects);
    }
    return 0;
}
int unrelated_inputs(kairo::Executor &executor) {
    Fixture f;
    auto config = f.config(executor);
    auto stranger = second, separate = second;
    stranger.input.route.source = "other";
    separate.input.route.channel = "other";
    config.routes.push_back(stranger.input.route);
    config.routes.push_back(separate.input.route);
    config.pending_inputs = 3;
    std::promise<void> entered, release;
    auto gate = release.get_future();
    f.model->before_take = [&](const OperationContext &) {
        if (f.factories == 1) {
            entered.set_value();
            if (gate.wait_for(5s) != std::future_status::ready)
                f.model->invalid = true;
        }
    };
    auto service = ManagedConversation::open(std::move(config));
    MIRA_CHECK(service);
    auto &api = *service.value();
    auto old = api.receive(first, wait()).acceptance;
    MIRA_CHECK(old && entered.get_future().wait_for(2s) == std::future_status::ready);
    auto conflict = first;
    conflict.text = "different";
    MIRA_CHECK(api.receive(first, wait()).acceptance == old);
    auto duplicate = api.receive(conflict, wait());
    MIRA_CHECK(duplicate.reason && duplicate.reason->code == ErrorCode::AlreadyExists);
    auto a = api.receive(stranger, wait()).acceptance;
    auto b = api.receive(separate, wait()).acceptance;
    auto full = api.receive(second, wait());
    MIRA_CHECK(full.reason && full.reason->code == ErrorCode::ResourceExhausted);
    release.set_value();
    auto view = until(api, *old, TaskState::Verifying);
    MIRA_CHECK(view && !view->held_by_newer_input);
    MIRA_CHECK(a && until(api, *a, TaskState::Verifying, stranger.input.route));
    MIRA_CHECK(b && until(api, *b, TaskState::Verifying, separate.input.route));
    MIRA_CHECK(api.close(wait()).value().pending_effects.empty());
    MIRA_CHECK(f.model->calls == 3 && !f.model->invalid && !f.effects);
    return 0;
}
int refused_offers(kairo::Executor &executor) {
    enum class Cause { Unsupported, Revoked, Profile, Exception, Expired, Closing };
    for (auto cause : {Cause::Unsupported, Cause::Revoked, Cause::Profile, Cause::Exception,
                       Cause::Expired, Cause::Closing}) {
        Fixture f;
        auto config = f.config(executor);
        ManagedConversation *api = nullptr;
        bool offered = false;
        std::promise<CloseState> stopped;
        f.model->refuse = cause == Cause::Unsupported;
        if (cause == Cause::Expired)
            f.model->set_timeout(250ms);
        f.model->before_take = [&](const OperationContext &ctx) {
            offered = true;
            if (cause == Cause::Expired) {
                std::promise<void> never;
                if (ctx.deadline && *ctx.deadline <= Clock::now() + 250ms)
                    never.get_future().wait_until(*ctx.deadline);
                else
                    f.model->invalid = true;
            }
            if (cause == Cause::Exception)
                throw std::runtime_error("before take");
            if (cause == Cause::Closing)
                stopped.set_value(api->close(wait()).value().state);
        };
        config.channel.authorized = [&](const HostRoute &, HostAccess access) {
            if (access != HostAccess::Infer || !offered)
                return true;
            if (cause == Cause::Profile)
                f.model->set_timeout(5s);
            return cause != Cause::Revoked;
        };
        auto service = ManagedConversation::open(std::move(config));
        MIRA_CHECK(service);
        api = service.value().get();
        auto id = api->receive(first, wait()).acceptance;
        MIRA_CHECK(id);
        if (cause == Cause::Closing) {
            auto state = stopped.get_future();
            MIRA_CHECK(state.wait_for(2s) == std::future_status::ready &&
                       state.get() == CloseState::Draining);
        } else {
            auto paused = until(*api, *id, TaskState::Paused);
            MIRA_CHECK(paused && !paused->held_by_newer_input);
        }
        MIRA_CHECK(api->close(wait()).value().pending_effects.empty());
        MIRA_CHECK(!f.model->calls && !f.model->invalid && offered == !f.model->refuse);
        f.model->before_take = {};
        f.model->refuse = false;
        auto reopened = ManagedConversation::open(f.config(executor));
        MIRA_CHECK(reopened && until(*reopened.value(), *id, TaskState::Verifying));
        MIRA_CHECK(reopened.value()->close(wait()).value().pending_effects.empty());
        MIRA_CHECK(f.model->calls == 1 && !f.model->lookups && !f.effects);
    }
    return 0;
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
    MIRA_CHECK(running && !running->held_by_newer_input);
    const auto next = api.receive(second, wait());
    MIRA_CHECK(next.acceptance && until(api, *next.acceptance, TaskState::Idle));
    auto already_taken = until(api, id, TaskState::Reasoning);
    MIRA_CHECK(already_taken && already_taken->held_by_newer_input);
    MIRA_CHECK(api.receive(first, wait()).acceptance == id && f.model->calls == 1);
    MIRA_CHECK(api.control(route,
                           {OperationId::generate(), ControlKind::TakeOver, {}, "desktop", 1},
                           wait())
                   .state == ControlState::Rejected);
    release.set_value();
    auto held = until(api, id, TaskState::Verifying);
    MIRA_CHECK(held && held->held_by_newer_input && held->work == running->work);
    MIRA_CHECK(until(api, *next.acceptance, TaskState::Failed));
    MIRA_CHECK(api.close(wait()).value().state == CloseState::Closed);
    auto reopened = ManagedConversation::open(f.config(executor));
    MIRA_CHECK(reopened && reopened.value()->receive(first, wait()).acceptance == id);
    auto same = until(*reopened.value(), id, TaskState::Verifying);
    MIRA_CHECK(same && same->held_by_newer_input && same->work == held->work);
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
    // A bad tool deployment must not start recovery of an otherwise authorized input.
    auto conflict = f.config(executor);
    conflict.tools.emplace_back().name = "exec";
    auto rejected = ManagedConversation::open(std::move(conflict));
    MIRA_CHECK(!rejected && rejected.error().code == ErrorCode::AlreadyExists);
    MIRA_CHECK(f.factories == 1 && f.model->calls == 0 && !f.effects);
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
    auto independent = second;
    independent.input.route.channel = "separate";
    auto restored = f.config(executor);
    restored.routes.push_back(independent.input.route);
    auto broken = restored;
    broken.create_model = []() -> Result<std::shared_ptr<IModelProvider>> {
        throw std::runtime_error("secret");
    };
    auto unavailable = ManagedConversation::open(std::move(broken));
    MIRA_CHECK(unavailable);
    auto second_id = *unavailable.value()->receive(independent, wait()).acceptance;
    MIRA_CHECK(until(*unavailable.value(), second_id, TaskState::Paused, independent.input.route));
    MIRA_CHECK(unavailable.value()->close(wait()).value().pending_effects.empty());
    f.model->run = [&](const ModelRequest &, const OperationContext &) {
        if (f.model->calls == 1)
            throw std::runtime_error("unknown handoff");
        return text_response("done");
    };
    auto active = ManagedConversation::open(restored);
    MIRA_CHECK(active);
    auto unknown = until(*active.value(), id, TaskState::Recovering);
    MIRA_CHECK(unknown && unknown->work == paused->work);
    MIRA_CHECK(until(*active.value(), second_id, TaskState::Verifying, independent.input.route));
    auto report = active.value()->close(wait()).value();
    MIRA_CHECK(report.state == CloseState::ClosedWithPendingEffects &&
               report.pending_effects.size() == 1);
    MIRA_CHECK(!report.pending_effects.front().is_nil() &&
               report.pending_effects.front().value != id &&
               report.pending_effects.front().value != paused->work);
    auto check = ManagedConversation::open(std::move(restored));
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
int reconcile_attempts(kairo::Executor &executor) {
    Fixture f;
    f.model->evidence = Evidence::Empty;
    auto initial = ManagedConversation::open(f.config(executor));
    MIRA_CHECK(initial);
    std::vector<Id128> ids;
    for (int i = 0; i < 9; ++i) {
        InboundMessage input{{route, std::to_string(i + 1)}, "first original", {}};
        auto id = initial.value()->receive(input, wait()).acceptance;
        MIRA_CHECK(id && until(*initial.value(), *id, TaskState::Recovering));
        ids.push_back(*id);
    }
    auto original = initial.value()->close(wait()).value().pending_effects;
    MIRA_CHECK(original.size() == ids.size() && !f.model->lookups && f.model->calls == 9);
    // Two positive receipts surround unrelated, mismatched and contradictory
    // evidence. Removing the last pending operation for each would lose a debt.
    std::size_t seen = 0;
    f.model->lookup = [&](ModelRequestId id, const OperationContext &ctx) {
        const auto index = seen++;
        if (ctx.operation != original.at(index))
            f.model->invalid = true;
        auto reply = f.model->proof(id, ctx);
        switch (index) {
        case 0:
            break;
        case 1:
            reply.request_id = ModelRequestId::generate();
            break;
        case 2:
            reply.operation_id = original.front();
            break;
        case 3:
            reply.profile_digest = {};
            break;
        case 4:
            reply.usage.input_tokens = 0;
            break;
        case 5:
            throw std::runtime_error("lookup failed");
        case 6:
            reply.state = ModelAttemptState::Unknown;
            break;
        case 7:
            reply.state = ModelAttemptState::Responded;
            reply.usage.output_tokens = 2;
            reply.usage.reasoning_tokens = 3;
            break;
        case 8:
            reply.state = ModelAttemptState::Responded;
            break;
        }
        return reply;
    };
    auto config = f.config(executor);
    config.channel.authorized = [](const HostRoute &, HostAccess access) {
        return access == HostAccess::ReconcileModel || access == HostAccess::Inspect ||
               access == HostAccess::Receive;
    };
    auto reopened = ManagedConversation::open(std::move(config));
    MIRA_CHECK(reopened && until(*reopened.value(), ids.back(), TaskState::Failed));
    MIRA_CHECK(until(*reopened.value(), ids.front(), TaskState::Failed));
    MIRA_CHECK(reopened.value()->receive(first, wait()).acceptance == ids.front());
    original.pop_back();
    original.erase(original.begin());
    MIRA_CHECK(reopened.value()->close(wait()).value().pending_effects == original);
    MIRA_CHECK(f.model->lookups == 9 && !f.model->invalid && f.model->calls == 9);
    f.model->lookup = [&](ModelRequestId id, const OperationContext &ctx) {
        return f.model->proof(id, ctx);
    };
    auto final = ManagedConversation::open(f.config(executor));
    MIRA_CHECK(final && until(*final.value(), ids[7], TaskState::Failed));
    MIRA_CHECK(final.value()->close(wait()).value().pending_effects.empty());
    MIRA_CHECK(f.model->lookups == 16 && f.model->calls == 9 && !f.effects);
    return 0;
}

int lookup_guard(kairo::Executor &executor) {
    enum class Guard { Denied, Revoked, SourceChanged, Expired };
    for (auto mode : {Guard::Denied, Guard::Revoked, Guard::SourceChanged, Guard::Expired}) {
        Fixture f;
        f.model->evidence = Evidence::Empty;
        if (mode == Guard::Expired)
            f.model->set_timeout(100ms);
        auto initial = ManagedConversation::open(f.config(executor));
        MIRA_CHECK(initial);
        auto id = initial.value()->receive(first, wait()).acceptance;
        MIRA_CHECK(id && until(*initial.value(), *id, TaskState::Recovering));
        auto original = initial.value()->close(wait()).value().pending_effects;
        auto config = f.config(executor);
        int checks = 0;
        config.channel.authorized = [&](const HostRoute &, HostAccess access) {
            if (access != HostAccess::ReconcileModel)
                return access != HostAccess::Infer;
            ++checks;
            return mode != Guard::Denied && (mode != Guard::Revoked || checks == 1);
        };
        if (mode == Guard::SourceChanged)
            f.model->set_timeout(2s); // same profile id, different snapshot
        std::promise<void> timeout;
        f.model->lookup = [&](ModelRequestId request, const OperationContext &ctx) {
            timeout.get_future().wait_until(*ctx.deadline);
            return f.model->proof(request, ctx);
        };
        auto reopened = ManagedConversation::open(std::move(config));
        MIRA_CHECK(reopened);
        auto next = reopened.value()->receive(second, wait()).acceptance;
        MIRA_CHECK(next && until(*reopened.value(), *next, TaskState::Paused));
        MIRA_CHECK(until(*reopened.value(), *id, TaskState::Recovering));
        MIRA_CHECK(reopened.value()->close(wait()).value().pending_effects == original);
        MIRA_CHECK(checks == (mode == Guard::Denied || mode == Guard::SourceChanged ? 1 : 2));
        MIRA_CHECK(f.factories == (mode == Guard::Denied ? 1 : 2) &&
                   f.model->lookups == (mode == Guard::Expired ? 1 : 0));
        MIRA_CHECK(!f.effects && f.model->calls == 1);
    }
    return 0;
}

int lookup_close(kairo::Executor &executor) {
    Fixture f;
    f.model->evidence = Evidence::Empty;
    auto initial = ManagedConversation::open(f.config(executor));
    MIRA_CHECK(initial);
    auto id = initial.value()->receive(first, wait()).acceptance;
    MIRA_CHECK(id && until(*initial.value(), *id, TaskState::Recovering));
    auto original = initial.value()->close(wait()).value().pending_effects;
    std::promise<void> entered, release;
    f.model->lookup = [&](ModelRequestId request, const OperationContext &ctx) {
        entered.set_value();
        if (release.get_future().wait_for(5s) != std::future_status::ready || !ctx.cancelled())
            f.model->invalid = true;
        return f.model->proof(request, ctx);
    };
    auto reopened = ManagedConversation::open(f.config(executor));
    MIRA_CHECK(reopened && entered.get_future().wait_for(2s) == std::future_status::ready);
    MIRA_CHECK(reopened.value()->receive(second, wait()).acceptance);
    MIRA_CHECK(reopened.value()->receive(first, wait()).acceptance == id);
    MIRA_CHECK(until(*reopened.value(), *id, TaskState::Recovering));
    MIRA_CHECK(reopened.value()->close({Clock::now() + 10ms, {}}).value().state ==
               CloseState::Draining);
    release.set_value();
    MIRA_CHECK(reopened.value()->close(wait()).value().pending_effects == original);
    MIRA_CHECK(!f.model->invalid && f.model->calls == 1 && f.model->lookups == 1 && !f.effects);
    return 0;
}
ModelResponse propose(const ModelRequest &request) {
    auto response = text_response("");
    response.output.clear();
    ToolCallOutput call;
    call.provider_call_id.value = "command-1";
    call.tool_id = request.tools.at(0).tool_id;
    call.provider_name = "exec";
    call.arguments = JsonValue::Object{{"command", "fixture-private-command"}, {"cwd", "dir"}};
    call.arguments_digest = digest_string(to_json_string(call.arguments));
    response.output.emplace_back(std::move(call));
    return response;
}

bool feedback(const ModelRequest &request) {
    for (const auto &item : request.input)
        for (const auto &part : item.content)
            if (const auto *r = std::get_if<ToolResultPart>(&part)) {
                const auto *output = r->result.find("output");
                const auto *code = r->result.find("exit_code");
                return !r->failed && r->provider_call_id.value == "command-1" && output &&
                       output->as_string() && *output->as_string() == "fixture-private-output" &&
                       code && code->as_integer() && *code->as_integer() == 7;
            }
    return false;
}

enum class Scenario {
    Normal,
    Repeat,
    Reject,
    Revoke,
    Wrong,
    Oversize,
    InvalidText,
    Throw,
    RefuseFeedback,
    RevokeFeedback,
    Unsent
};
int commands(kairo::Executor &executor) {
    // Absence of a suitable model or route must not break plain text turns.
    for (bool text_only : {true, false}) {
        Fixture f;
        auto config = f.config(executor);
        if (text_only)
            f.model->text_only();
        config.channel.authorized = [text_only](const HostRoute &, HostAccess access) {
            return text_only || access != HostAccess::ExecuteCommand;
        };
        config.execute_command = [&](const HostRoute &, CommandOffer &,
                                     const OperationContext &) -> Result<CommandExit> {
            f.model->invalid = true;
            return Error{};
        };
        auto service = ManagedConversation::open(std::move(config));
        MIRA_CHECK(service);
        auto id = service.value()->receive(first, wait()).acceptance;
        MIRA_CHECK(id && until(*service.value(), *id, TaskState::Verifying));
        MIRA_CHECK(service.value()->close(wait()).value().state == CloseState::Closed);
        MIRA_CHECK(!f.model->invalid && f.model->calls == 1);
    }
    for (auto scenario :
         {Scenario::Normal, Scenario::Repeat, Scenario::Reject, Scenario::Revoke, Scenario::Wrong,
          Scenario::Oversize, Scenario::InvalidText, Scenario::Throw, Scenario::RefuseFeedback,
          Scenario::RevokeFeedback, Scenario::Unsent}) {
        Fixture f;
        auto config = f.config(executor);
        std::atomic<bool> authorized = true;
        std::atomic<int> taken = 0;
        ModelRequestId initial;
        OperationId first_op, command_op;
        f.model->commands = true;
        f.model->run = [&](const ModelRequest &request, const OperationContext &ctx) {
            if (f.model->calls == 1) {
                initial = request.request_id;
                first_op = ctx.operation;
                return propose(request);
            }
            if (!feedback(request) || request.request_id == initial || ctx.operation == first_op ||
                ctx.operation == command_op)
                f.model->invalid = true;
            return scenario == Scenario::Repeat ? propose(request) : text_response("after command");
        };
        config.channel.authorized = [&](const HostRoute &, HostAccess access) {
            return access != HostAccess::ExecuteCommand || authorized.load();
        };
        config.execute_command = [&](const HostRoute &r, CommandOffer &offer,
                                     const OperationContext &ctx) -> Result<CommandExit> {
            if (scenario == Scenario::Revoke)
                authorized = false;
            if (scenario == Scenario::Reject)
                return CommandExit{ctx.operation, 0, "fake"};
            const auto *command = offer.take();
            if (offer.take() || !ctx.deadline || r != route || ctx.operation == first_op)
                f.model->invalid = true;
            if (!command)
                return Error{};
            if (command->cwd != "dir" || command->command != "fixture-private-command")
                f.model->invalid = true;
            ++taken;
            command_op = ctx.operation;
            if (scenario == Scenario::Oversize)
                return CommandExit{ctx.operation, 0, std::string(8193, 'b')};
            if (scenario == Scenario::InvalidText)
                return CommandExit{ctx.operation, 0, "\xff"};
            if (scenario == Scenario::Throw)
                throw std::runtime_error("private error");
            if (scenario == Scenario::RevokeFeedback)
                authorized = false;
            if (scenario == Scenario::RefuseFeedback)
                f.model->refuse = true;
            if (scenario == Scenario::Unsent)
                f.model->evidence = Evidence::Unwritten;
            return CommandExit{scenario == Scenario::Wrong ? OperationId::generate()
                                                           : ctx.operation,
                               7, "fixture-private-output"};
        };
        auto opened = ManagedConversation::open(config);
        MIRA_CHECK(opened);
        const auto id = opened.value()->receive(first, wait()).acceptance;
        const bool uncertain = scenario == Scenario::Wrong || scenario == Scenario::Throw ||
                               scenario == Scenario::Oversize || scenario == Scenario::InvalidText;
        const bool refused = scenario == Scenario::Reject || scenario == Scenario::Revoke;
        const bool two = scenario == Scenario::Normal || scenario == Scenario::Repeat ||
                         scenario == Scenario::Unsent;
        const auto expected = uncertain                      ? TaskState::Recovering
                              : scenario == Scenario::Normal ? TaskState::Verifying
                                                             : TaskState::Failed;
        MIRA_CHECK(id && until(*opened.value(), *id, expected));
        MIRA_CHECK(opened.value()->receive(first, wait()).acceptance == id);
        auto closed = opened.value()->close(wait()).value();
        MIRA_CHECK(closed.pending_effects.size() == (uncertain ? 1u : 0u));
        if (uncertain)
            MIRA_CHECK(closed.pending_effects.front() == command_op);
        authorized = true;
        auto reopened = ManagedConversation::open(config);
        MIRA_CHECK(reopened && until(*reopened.value(), *id, expected));
        MIRA_CHECK(reopened.value()->close(wait()).value().pending_effects ==
                   closed.pending_effects);
        MIRA_CHECK(!f.model->invalid && f.model->calls == (two ? 2 : 1) &&
                   taken == (refused ? 0 : 1) && !f.model->lookups && !f.effects);
    }
    return 0;
}

// An input or close may win before the platform takes the command or after it
// has taken responsibility. In neither case may the result leave for the model.
int command_races(kairo::Executor &executor) {
    for (bool closing : {false, true})
        for (bool late : {false, true}) {
            Fixture f;
            auto config = f.config(executor);
            f.model->commands = true;
            f.model->run = [&](const ModelRequest &request, const OperationContext &) {
                if (f.model->calls == 1)
                    return propose(request);
                if (feedback(request))
                    f.model->invalid = true;
                return text_response("other work");
            };
            std::promise<void> entered, release;
            auto gate = release.get_future();
            std::atomic<int> taken = 0;
            config.execute_command = [&](const HostRoute &, CommandOffer &offer,
                                         const OperationContext &ctx) {
                if (late && offer.take())
                    ++taken;
                entered.set_value();
                if (gate.wait_for(5s) != std::future_status::ready || (closing && !ctx.cancelled()))
                    f.model->invalid = true;
                if (!late && offer.take())
                    ++taken;
                return CommandExit{ctx.operation, 7, "fixture-private-output"};
            };
            auto opened = ManagedConversation::open(config);
            MIRA_CHECK(opened);
            auto &api = *opened.value();
            auto id = api.receive(first, wait()).acceptance;
            MIRA_CHECK(id && entered.get_future().wait_for(2s) == std::future_status::ready);
            MIRA_CHECK(until(api, *id, TaskState::Acting));
            std::optional<Id128> other;
            if (closing) {
                MIRA_CHECK(api.close({Clock::now() + 10ms, {}}).value().state ==
                           CloseState::Draining);
            } else {
                other = api.receive(second, wait()).acceptance;
                MIRA_CHECK(other);
            }
            release.set_value();
            if (other)
                MIRA_CHECK(until(api, *other, TaskState::Verifying));
            MIRA_CHECK(api.close(wait()).value().state == CloseState::Closed);
            auto reopened = ManagedConversation::open(config);
            MIRA_CHECK(reopened && until(*reopened.value(), *id, TaskState::Failed));
            MIRA_CHECK(reopened.value()->close(wait()).value().state == CloseState::Closed);
            MIRA_CHECK(!f.model->invalid && taken == (late ? 1 : 0) &&
                       f.model->calls == (closing ? 1 : 2));
        }
    return 0;
}
int unexposed_tool(kairo::Executor &executor) {
    Fixture f;
    f.model->run = [](const ModelRequest &, const OperationContext &) {
        auto response = text_response("not a draft");
        ToolCallOutput call;
        call.provider_call_id.value = "unrequested";
        call.tool_id = ToolId::generate();
        call.provider_name = "exec";
        call.arguments = JsonValue::Object{};
        call.arguments_digest = digest_string("{}");
        response.output.emplace_back(std::move(call));
        return response;
    };
    auto opened = ManagedConversation::open(f.config(executor));
    MIRA_CHECK(opened);
    const auto receipt = opened.value()->receive(first, wait());
    MIRA_CHECK(receipt.acceptance &&
               until(*opened.value(), *receipt.acceptance, TaskState::Failed));
    MIRA_CHECK(opened.value()->close(wait()).value().pending_effects.empty());
    auto reopened = ManagedConversation::open(f.config(executor));
    MIRA_CHECK(reopened && until(*reopened.value(), *receipt.acceptance, TaskState::Failed));
    MIRA_CHECK(reopened.value()->close(wait()).value().pending_effects.empty());
    MIRA_CHECK(!f.model->invalid && f.model->calls == 1 && !f.effects);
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
int crash_probe(kairo::Executor &executor, const char *directory, std::string_view mode) {
    const bool crash = mode == "crash";
    const bool settle = mode == "settle";
    const bool settled = mode == "settled";
    Fixture f;
    auto config = f.config(executor);
    std::filesystem::remove(f.root); // _Exit bypasses fixture cleanup.
    config.data_directory = directory;
    config.agent_id = *Id128::parse("11111111111111111111111111111111");
    f.model->fixed_profile();
    const bool platform = mode == "crash-command";
    const bool feedback_crash = mode == "crash-feedback";
    const bool success = mode == "command-ok";
    const bool pending_command = mode == "command-pending";
    if (platform || feedback_crash || success || pending_command) {
        f.model->commands = true;
        config.execute_command = [&](const HostRoute &, CommandOffer &offer,
                                     const OperationContext &ctx) {
            if (!offer.take() || pending_command)
                std::_Exit(40);
            if (platform) {
                std::cout << ctx.operation.to_string() << std::endl;
                std::_Exit(43);
            }
            return CommandExit{ctx.operation, 7, "fixture-private-output"};
        };
        f.model->run = [&](const ModelRequest &request, const OperationContext &ctx) {
            if (pending_command)
                std::_Exit(41);
            if (f.model->calls == 1)
                return propose(request);
            if (!feedback(request))
                std::_Exit(44);
            if (feedback_crash) {
                std::cout << ctx.operation.to_string() << std::endl;
                std::cerr << request.request_id.to_string() << std::endl;
                std::_Exit(45);
            }
            auto answer = text_response("command draft");
            answer.usage.output_tokens = 8;
            return answer;
        };
    }
    if (settle) {
        f.model->lookup = [&](ModelRequestId id, const OperationContext &ctx) {
            std::cerr << id.to_string() << std::endl;
            std::cout << ctx.operation.to_string() << std::endl;
            auto proof = f.model->proof(id, ctx);
            proof.state = ModelAttemptState::Responded;
            proof.usage.input_tokens = 3;
            proof.usage.output_tokens = 7;
            proof.usage.quality = UsageQuality::ProviderReported;
            proof.resolved_model = "fixture-private-model";
            return proof;
        };
    }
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
    if (success) {
        MIRA_CHECK(until(api, *receipt.acceptance, TaskState::Verifying));
        MIRA_CHECK(api.close(wait()).value().state == CloseState::Closed);
        MIRA_CHECK(f.model->calls == 2 && !f.model->invalid);
        return 0;
    }
    if (pending_command) {
        MIRA_CHECK(until(api, *receipt.acceptance, TaskState::Recovering));
        auto report = api.close(wait()).value();
        MIRA_CHECK(report.pending_effects.size() == 1 && !f.factories && !f.model->lookups);
        std::cout << report.pending_effects.front().to_string() << std::endl;
        return 0;
    }
    if (settle || settled) {
        MIRA_CHECK(until(api, *receipt.acceptance, TaskState::Failed));
        MIRA_CHECK(api.close(wait()).value().state == CloseState::Closed);
        MIRA_CHECK(f.model->lookups == (settle ? 1 : 0) && !f.model->calls && !f.effects);
        return 0;
    }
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
        const int result = crash_probe(executor, argv[2], argv[1]);
        MIRA_CHECK(executor.shutdown(true) == kairo::ShutdownResult::Completed);
        return result;
    }
    MIRA_CHECK(correction_during_check(executor, false) == 0);
    MIRA_CHECK(correction_during_check(executor, true) == 0);
    MIRA_CHECK(corrections_before_handoff(executor) == 0);
    MIRA_CHECK(unrelated_inputs(executor) == 0);
    MIRA_CHECK(refused_offers(executor) == 0);
    MIRA_CHECK(busy(executor) == 0);
    MIRA_CHECK(restart(executor) == 0);
    MIRA_CHECK(dispatch_evidence(executor) == 0);
    MIRA_CHECK(reconcile_attempts(executor) == 0);
    MIRA_CHECK(lookup_guard(executor) == 0);
    MIRA_CHECK(lookup_close(executor) == 0);
    MIRA_CHECK(commands(executor) == 0);
    MIRA_CHECK(command_races(executor) == 0);
    MIRA_CHECK(unexposed_tool(executor) == 0);
    MIRA_CHECK(incomplete(executor) == 0);
    MIRA_CHECK(deadline(executor) == 0);
    MIRA_CHECK(cancellation(executor) == 0);
    MIRA_CHECK(executor.shutdown(true) == kairo::ShutdownResult::Completed);
    return 0;
}

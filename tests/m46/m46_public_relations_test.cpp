#include "public_work_fixture.hpp"

namespace {
using namespace mira;
using namespace mira::testing;
using namespace mira::testing::public_work;
const InboundMessage third{{route, "3"}, "third original", {}};
constexpr auto withdrawal = R"({"1":"withdraw"})";
constexpr auto accept = R"({"1":"accept"})";
constexpr auto independent = R"({"1":"unrelated"})";

ServiceConfig comparing(Fixture &f, kairo::Executor &executor) {
    auto config = f.config(executor);
    config.channel.authorized = [](const HostRoute &, HostAccess access) {
        return access != HostAccess::Send;
    };
    return config;
}
bool contains(const ModelRequest &request, std::string_view value) {
    for (const auto &item : request.input)
        for (const auto &part : item.content)
            if (const auto *text = std::get_if<TextPart>(&part);
                text && text->text.find(value) != std::string::npos)
                return true;
    return false;
}

// New input wins against an untaken offer. A classification is a separate,
// tool-free request; the original may run once, only after current permission.
int before_take(kairo::Executor &executor, bool revoke) {
    Fixture f;
    auto cfg = comparing(f, executor);
    std::atomic<bool> allowed{true};
    cfg.channel.authorized = [&](const auto &, HostAccess access) {
        if (access == HostAccess::Send)
            return false;
        return access != HostAccess::Infer || allowed.load();
    };
    f.model->commands = true;
    cfg.execute_command = [&](const auto &, CommandOffer &, const auto &) {
        ++f.effects;
        return CommandExit{};
    };
    auto service = ManagedConversation::open(cfg);
    MIRA_CHECK(service);
    auto &api = *service.value();
    std::promise<Id128> incoming;
    int offers = 0;
    f.model->before_take = [&](const auto &) {
        if (++offers == 1)
            incoming.set_value(*api.receive({second.input, second.text, {}}, wait()).acceptance);
    };
    f.model->run = [&](const ModelRequest &request, const auto &) {
        if (f.model->calls == 1) {
            if (!comparison(request) || !contains(request, first.text) ||
                !contains(request, second.text) || !contains(request, R"("cited":false)"))
                f.model->invalid = true;
            return text_response(independent);
        }
        const bool old = f.model->calls == 3;
        const auto frame = messages(request);
        if (comparison(request) || request.input.size() != 3 ||
            frame.find(first.text) >= frame.find(second.text) ||
            frame.find("Request: " + (old ? first.text : second.text)) == std::string::npos ||
            frame.find(second.text) == std::string::npos || contains(request, independent))
            f.model->invalid = true;
        if (!old && revoke)
            allowed = false;
        return text_response("draft");
    };
    auto id = api.receive(first, wait()).acceptance;
    auto future = incoming.get_future();
    MIRA_CHECK(id && future.wait_for(2s) == std::future_status::ready);
    auto next = future.get();
    MIRA_CHECK(until(api, next, TaskState::Completed));
    auto old = until(api, *id, revoke ? TaskState::Paused : TaskState::Completed);
    MIRA_CHECK(old && !old->held_by_newer_input);
    MIRA_CHECK(api.close(wait()).value().pending_work == (revoke ? 1u : 0u));
    MIRA_CHECK(f.model->calls == (revoke ? 2 : 3) && !f.model->invalid && !f.effects);
    allowed = true;
    auto again = ManagedConversation::open(cfg);
    MIRA_CHECK(again && again.value()->receive(first, wait()).acceptance == id);
    auto same = until(*again.value(), *id, TaskState::Completed);
    MIRA_CHECK(same && !same->held_by_newer_input && same->work == old->work);
    MIRA_CHECK(again.value()->close(wait()).value().pending_effects.empty());
    MIRA_CHECK(!f.model->invalid && f.model->calls == 3 && !f.effects);
    return 0;
}

int verdicts(kairo::Executor &executor) {
    for (std::string answer :
         {independent, R"({"1":"continue"})", R"({"1":"change"})", R"({"1":"withdraw"})",
          R"({"1":"unclear"})", "{}", R"({"1":"unrelated","1":"unrelated"})", R"({"1":"ok"})",
          R"({"2":"unrelated"})", R"({"1":"unrelated"} extra)"}) {
        Fixture f;
        auto cfg = comparing(f, executor);
        f.model->run = [&](const ModelRequest &request, const auto &) {
            if (decision(request)) {
                if (!contains(request, R"("unstarted":false)"))
                    f.model->invalid = true;
                return text_response(accept);
            }
            if (review_reply(request) &&
                (!contains(request, first.text) || !contains(request, R"("effect":"hold")") ||
                 request.budget.max_requests != (answer == R"({"1":"unclear"})" ? 2u : 3u)))
                f.model->invalid = true;
            if (!comparison(request))
                return text_response(independent); // ordinary replies never lift a hold
            if (!contains(request, R"("cited":true)"))
                f.model->invalid = true;
            return text_response(answer);
        };
        auto service = ManagedConversation::open(cfg);
        MIRA_CHECK(service);
        auto &api = *service.value();
        auto old = api.receive(first, wait()).acceptance;
        MIRA_CHECK(old && until(api, *old, TaskState::Completed));
        auto next = api.receive(second, wait()).acceptance;
        const bool valid = answer == independent || answer == R"({"1":"continue"})" ||
                           answer == R"({"1":"change"})" || answer == R"({"1":"withdraw"})" ||
                           answer == R"({"1":"unclear"})";
        MIRA_CHECK(next && until(api, *next, valid ? TaskState::Completed : TaskState::Failed));
        auto view = until(api, *old, TaskState::Completed);
        MIRA_CHECK(view && view->held_by_newer_input == (answer != independent));
        MIRA_CHECK(api.close(wait()).value().pending_effects.empty());
        MIRA_CHECK(!f.model->invalid &&
                   f.model->calls == (!valid ? 2
                                      : answer == independent || answer == R"({"1":"unclear"})"
                                          ? 3
                                          : 4) &&
                   !f.effects);
    }
    return 0;
}

int constraints(kairo::Executor &executor, bool race, bool invalid = false) {
    Fixture f;
    auto cfg = comparing(f, executor);
    auto service = ManagedConversation::open(cfg);
    MIRA_CHECK(service);
    auto &api = *service.value();
    std::promise<Id128> latest;
    f.model->run = [&](const ModelRequest &request, const auto &) {
        if (decision(request)) {
            if (!contains(request, third.text))
                return text_response(accept);
            if (contains(request, second.text) || !contains(request, first.text))
                f.model->invalid = true;
            return text_response(invalid ? R"({"1":"decline"})" : R"({"2":"decline"})");
        }
        if (!comparison(request))
            return text_response("draft");
        if (contains(request, third.text))
            return text_response(race ? R"({"2":"unrelated","1":"unrelated"})"
                                      : R"({"2":"withdraw","1":"unrelated"})");
        if (race)
            latest.set_value(*api.receive(third, wait()).acceptance);
        return text_response(race ? independent : R"({"1":"change"})");
    };
    auto old = api.receive(first, wait()).acceptance;
    MIRA_CHECK(old && until(api, *old, TaskState::Completed));
    auto next = api.receive(second, wait()).acceptance;
    MIRA_CHECK(next && until(api, *next, race ? TaskState::Failed : TaskState::Completed));
    if (!race)
        latest.set_value(*api.receive(third, wait()).acceptance);
    auto received = latest.get_future();
    MIRA_CHECK(received.wait_for(2s) == std::future_status::ready);
    MIRA_CHECK(until(api, received.get(), invalid ? TaskState::Failed : TaskState::Completed));
    auto a = until(api, *old, TaskState::Completed);
    auto b = until(api, *next, race ? TaskState::Failed : TaskState::Completed);
    MIRA_CHECK(a && a->held_by_newer_input && b && b->held_by_newer_input == invalid);
    MIRA_CHECK(api.close(wait()).value().pending_effects.empty());
    auto again = ManagedConversation::open(cfg);
    MIRA_CHECK(again);
    auto held = until(*again.value(), *old, TaskState::Completed);
    MIRA_CHECK(held && held->held_by_newer_input);
    MIRA_CHECK(again.value()->close(wait()).value().pending_effects.empty());
    MIRA_CHECK(f.model->calls == (race ? 4 : invalid ? 6 : 7) && !f.model->invalid);
    return 0;
}
int boundaries(kairo::Executor &executor) {
    enum class Case { Denied, Revoked, LateRevocation, Destination, Source, Incomplete, Mixed };
    for (auto scenario : {Case::Denied, Case::Revoked, Case::LateRevocation, Case::Destination,
                          Case::Source, Case::Incomplete, Case::Mixed}) {
        Fixture f;
        auto cfg = comparing(f, executor);
        auto other = second;
        if (scenario == Case::Destination)
            other.input.route.destination = "other";
        if (scenario == Case::Source)
            other.input.route.source = "stranger";
        if (other.input.route != route)
            cfg.routes.push_back(other.input.route);
        std::atomic<bool> allowed{scenario != Case::Denied};
        cfg.channel.authorized = [&](const auto &, HostAccess access) {
            if (access == HostAccess::Send)
                return false;
            return access != HostAccess::CompareInputs || allowed.load();
        };
        f.model->before_take = [&](const auto &) {
            if (scenario == Case::Revoked && f.model->calls == 1)
                allowed = false;
        };
        f.model->run = [&](const ModelRequest &request, const auto &) {
            if (comparison(request)) {
                if (scenario == Case::LateRevocation)
                    allowed = false;
                else if (scenario != Case::Incomplete && scenario != Case::Mixed)
                    f.model->invalid = true;
            } else if (f.model->calls > 1 && !contains(request, first.text)) {
                f.model->invalid = true;
            }
            auto result = text_response(independent);
            if (comparison(request) && scenario == Case::Incomplete) {
                result.status = ModelCompletionStatus::Incomplete;
                result.incomplete_reason = IncompleteReason::MaxOutputTokens;
            } else if (comparison(request) && scenario == Case::Mixed) {
                std::get<MessageOutput>(result.output.front())
                    .content.emplace_back(OutputRefusalPart{"cannot classify"});
            }
            return result;
        };
        auto service = ManagedConversation::open(cfg);
        MIRA_CHECK(service);
        auto &api = *service.value();
        auto old = api.receive(first, wait()).acceptance;
        MIRA_CHECK(old && until(api, *old, TaskState::Completed));
        auto next = api.receive(other, wait()).acceptance;
        auto expected = scenario == Case::Revoked ? TaskState::Paused
                        : scenario == Case::LateRevocation || scenario == Case::Incomplete ||
                                scenario == Case::Mixed
                            ? TaskState::Failed
                            : TaskState::Completed;
        MIRA_CHECK(next && until(api, *next, expected, other.input.route));
        auto view = until(api, *old, TaskState::Completed);
        MIRA_CHECK(view && view->held_by_newer_input == (scenario != Case::Source));
        MIRA_CHECK(api.close(wait()).value().pending_effects.empty());
        MIRA_CHECK(f.model->calls == (scenario == Case::Revoked ? 1 : 2) && !f.model->invalid);
    }
    return 0;
}

int window(kairo::Executor &executor, bool bytes) {
    Fixture f;
    auto cfg = comparing(f, executor);
    std::atomic<bool> compare{false};
    cfg.channel.authorized = [&](const auto &, HostAccess access) {
        if (access == HostAccess::Send)
            return false;
        return access != HostAccess::CompareInputs || compare.load();
    };
    const int count = bytes ? 1 : 8;
    f.model->commands = !bytes;
    if (!bytes)
        cfg.execute_command = [&](const HostRoute &, CommandOffer &offer,
                                  const OperationContext &ctx) -> Result<CommandExit> {
            if (!offer.take())
                return Error{};
            ++f.effects;
            return CommandExit{ctx.operation, 7, "fixture-private-output"};
        };
    f.model->run = [&](const ModelRequest &request, const auto &) {
        if (!bytes && f.model->calls == 1)
            return propose(request);
        if (!bytes && f.model->calls == 2 && !feedback(request))
            f.model->invalid = true;
        if (comparison(request) || decision(request)) {
            if (contains(request, first.text) || !contains(request, "included") ||
                contains(request, "fixture-private-output") ||
                contains(request, "fixture-private-command"))
                f.model->invalid = true;
            for (const auto &item : request.input)
                for (const auto &part : item.content)
                    if (std::holds_alternative<ToolResultPart>(part))
                        f.model->invalid = true;
        }
        if (decision(request)) {
            JsonValue::Object answers;
            for (int i = 2; i <= count; ++i)
                answers.emplace_back(std::to_string(i), "clarify");
            return text_response(to_json_string(answers));
        }
        if (!comparison(request))
            return text_response("draft");
        JsonValue::Object labels;
        for (int i = 1; i <= count; ++i)
            labels.emplace_back(std::to_string(i), i == 1 ? "unrelated" : "change");
        return text_response(to_json_string(labels));
    };
    auto service = ManagedConversation::open(cfg);
    MIRA_CHECK(service);
    auto &api = *service.value();
    auto old = first;
    if (bytes)
        old.text.resize(65536, 'x');
    auto id = api.receive(old, wait()).acceptance;
    MIRA_CHECK(id && until(api, *id, TaskState::Completed));
    Id128 recent;
    for (int i = 0; i < count; ++i) {
        auto accepted = api.receive({{route, "x" + std::to_string(i)}, "included", {}}, wait());
        MIRA_CHECK(accepted.acceptance && until(api, *accepted.acceptance, TaskState::Completed));
        recent = *accepted.acceptance;
    }
    compare = true;
    auto next = api.receive(second, wait()).acceptance;
    MIRA_CHECK(next && until(api, *next, TaskState::Completed));
    auto a = until(api, *id, TaskState::Completed);
    auto b = until(api, recent, TaskState::Completed);
    MIRA_CHECK(a && a->held_by_newer_input && b && !b->held_by_newer_input);
    MIRA_CHECK(api.close(wait()).value().pending_effects.empty());
    MIRA_CHECK(!f.model->invalid && f.effects == (bytes ? 0 : 1) &&
               f.model->calls == count + (bytes ? 3 : 5));
    return 0;
}

// Same proposed withdrawal, different decisions. Admit the second message
// just before the old provider would take the first, never by driving a task.
int withdrawals(kairo::Executor &executor) {
    enum class Case {
        Accept,
        Decline,
        Clarify,
        Missing,
        Extra,
        Duplicate,
        Invalid,
        Mixed,
        RevokeBefore,
        RevokeAfter,
        Superseded
    };
    for (auto scenario :
         {Case::Accept, Case::Decline, Case::Clarify, Case::Missing, Case::Extra, Case::Duplicate,
          Case::Invalid, Case::Mixed, Case::RevokeBefore, Case::RevokeAfter, Case::Superseded}) {
        Fixture f;
        auto cfg = comparing(f, executor);
        std::atomic<bool> allowed{true};
        cfg.channel.authorized = [&](const auto &, HostAccess access) {
            if (access == HostAccess::Send)
                return false;
            return access != HostAccess::CompareInputs || allowed.load();
        };
        f.model->commands = true;
        cfg.execute_command = [&](const auto &, CommandOffer &, const auto &) {
            ++f.effects;
            return CommandExit{};
        };
        auto service = ManagedConversation::open(cfg);
        MIRA_CHECK(service);
        auto &api = *service.value();
        std::promise<Id128> incoming, latest;
        int offers = 0;
        TaskId review_work;
        f.model->before_take = [&](const auto &) {
            if (++offers == 1)
                incoming.set_value(*api.receive(second, wait()).acceptance);
            if (offers == 3 && scenario == Case::RevokeBefore)
                allowed = false;
        };
        f.model->run = [&](const ModelRequest &request, const auto &) {
            if (comparison(request)) {
                if (contains(request, third.text))
                    return text_response(R"({"1":"unrelated","2":"unrelated"})");
                review_work = request.task_id;
                if (request.budget.max_requests != 1)
                    f.model->invalid = true;
                return text_response(withdrawal);
            }
            if (decision(request)) {
                if (request.task_id != review_work || request.budget.max_requests != 2)
                    f.model->invalid = true;
                if (!contains(request, first.text) || !contains(request, second.text) ||
                    !contains(request, R"("intent":"withdraw")") ||
                    !contains(request, R"("unstarted":true)"))
                    f.model->invalid = true;
                switch (scenario) {
                case Case::Decline:
                    return text_response(R"({"1":"decline"})");
                case Case::Clarify:
                    return text_response(R"({"1":"clarify"})");
                case Case::Missing:
                    return text_response("{}");
                case Case::Extra:
                    return text_response(R"({"1":"accept","2":"decline"})");
                case Case::Duplicate:
                    return text_response(R"({"1":"accept","1":"accept"})");
                case Case::Invalid:
                    return text_response(withdrawal);
                case Case::Mixed: {
                    auto result = text_response(accept);
                    std::get<MessageOutput>(result.output.front())
                        .content.emplace_back(OutputRefusalPart{"cannot decide"});
                    return result;
                }
                case Case::Superseded:
                    latest.set_value(*api.receive(third, wait()).acceptance);
                    break;
                case Case::RevokeAfter:
                    allowed = false;
                    break;
                default:
                    break;
                }
                return text_response(accept);
            }
            if (review_reply(request)) {
                // Comparison, decision, ordinary turn and one possible exec feedback.
                if (request.task_id != review_work || request.budget.max_requests != 4)
                    f.model->invalid = true;
                const auto effect = scenario == Case::Accept    ? "cancel"
                                    : scenario == Case::Decline ? "release"
                                                                : "hold";
                if (!contains(request, first.text) || !contains(request, second.text) ||
                    !contains(request, std::string("\"effect\":\"") + effect + "\""))
                    f.model->invalid = true;
            } else if (!(scenario == Case::Decline && contains(request, first.text)) &&
                       !(scenario == Case::Superseded && contains(request, third.text))) {
                f.model->invalid = true;
            }
            return text_response("draft");
        };
        auto id = api.receive(first, wait()).acceptance;
        auto future = incoming.get_future();
        MIRA_CHECK(id && future.wait_for(2s) == std::future_status::ready);
        auto next = future.get();
        const bool valid =
            scenario == Case::Accept || scenario == Case::Decline || scenario == Case::Clarify;
        MIRA_CHECK(until(api, next, valid ? TaskState::Completed : TaskState::Failed));
        if (scenario == Case::Superseded) {
            auto received = latest.get_future();
            MIRA_CHECK(received.wait_for(2s) == std::future_status::ready);
            MIRA_CHECK(until(api, received.get(), TaskState::Completed));
        }
        auto expected = scenario == Case::Accept    ? TaskState::Cancelled
                        : scenario == Case::Decline ? TaskState::Completed
                                                    : TaskState::Paused;
        auto old = until(api, *id, expected);
        MIRA_CHECK(old && old->held_by_newer_input == (scenario != Case::Decline));
        const int calls = scenario == Case::RevokeBefore                              ? 1
                          : scenario == Case::Superseded || scenario == Case::Decline ? 4
                          : valid                                                     ? 3
                                                                                      : 2;
        const auto closed = api.close(wait()).value();
        MIRA_CHECK(closed.pending_effects.empty());
        if (scenario == Case::Accept)
            MIRA_CHECK(closed.pending_work == 0);
        MIRA_CHECK(!f.model->invalid && !f.effects && f.model->calls == calls);
        allowed = true;
        auto again = ManagedConversation::open(cfg);
        MIRA_CHECK(again && again.value()->receive(first, wait()).acceptance == id);
        auto same = until(*again.value(), *id, expected);
        MIRA_CHECK(same && same->work == old->work &&
                   same->held_by_newer_input == old->held_by_newer_input);
        const auto restarted = again.value()->close(wait()).value();
        MIRA_CHECK(restarted.pending_effects.empty() &&
                   restarted.pending_work == closed.pending_work);
        MIRA_CHECK(f.model->calls == calls && !f.effects);
    }
    return 0;
}

int probe(kairo::Executor &executor, std::string_view mode, const char *root) {
    Fixture f;
    auto cfg = comparing(f, executor);
    std::filesystem::remove(f.root);
    cfg.data_directory = root;
    cfg.agent_id = *Id128::parse("11111111111111111111111111111111");
    f.model->fixed_profile();
    const bool crash = mode == "compare" || mode == "draft" || mode == "decide" || mode == "reply";
    const bool released = mode == "released";
    ManagedConversation *api = nullptr;
    f.model->before_take = [&](const auto &) {
        if (crash && f.factories == 1 && !api->receive(second, wait()).acceptance)
            std::_Exit(49);
    };
    f.model->run = [&](const ModelRequest &request, const auto &) {
        if (crash) {
            if (comparison(request) && mode == "draft")
                return text_response(independent);
            if (comparison(request) && mode != "compare")
                return text_response(withdrawal);
            if (decision(request) && mode == "reply")
                return text_response(accept);
            std::cout << request.operation_id.to_string() << std::endl;
            std::_Exit(comparison(request)     ? 50
                       : decision(request)     ? 52
                       : review_reply(request) ? 53
                                               : 51);
        }
        if (!released || comparison(request) || !contains(request, first.text))
            f.model->invalid = true;
        return text_response("resumed draft");
    };
    auto service = ManagedConversation::open(cfg);
    MIRA_CHECK(service);
    api = service.value().get();
    auto id = api->receive(first, wait()).acceptance;
    MIRA_CHECK(id);
    if (crash) {
        MIRA_CHECK(until(*api, *id, TaskState::Completed));
        return 1;
    }
    auto old = until(*api, *id,
                     released              ? TaskState::Completed
                     : mode == "cancelled" ? TaskState::Cancelled
                                           : TaskState::Paused);
    MIRA_CHECK(old && old->held_by_newer_input != released);
    auto next = api->receive(second, wait()).acceptance;
    MIRA_CHECK(next && until(*api, *next, TaskState::Recovering));
    auto report = api->close(wait()).value();
    MIRA_CHECK(report.pending_effects.size() == 1 && !f.model->invalid && !f.effects);
    std::cout << report.pending_effects.front().to_string() << " " << f.model->calls << std::endl;
    return 0;
}
} // namespace
int main(int argc, char **argv) {
    kairo::Executor executor;
    kairo::ExecutorConfig config;
    config.min_threads = config.max_threads = 1;
    MIRA_CHECK(executor.initialize(config));
    if (argc == 3) {
        const int result = probe(executor, argv[1], argv[2]);
        MIRA_CHECK(executor.shutdown(true) == kairo::ShutdownResult::Completed);
        return result;
    }
    MIRA_CHECK(withdrawals(executor) == 0);
    MIRA_CHECK(boundaries(executor) == 0);
    MIRA_CHECK(window(executor, true) == 0);
    MIRA_CHECK(window(executor, false) == 0);
    MIRA_CHECK(before_take(executor, false) == 0);
    MIRA_CHECK(before_take(executor, true) == 0);
    MIRA_CHECK(verdicts(executor) == 0);
    MIRA_CHECK(constraints(executor, true) == 0);
    MIRA_CHECK(constraints(executor, false) == 0);
    MIRA_CHECK(constraints(executor, false, true) == 0);
    MIRA_CHECK(executor.shutdown(true) == kairo::ShutdownResult::Completed);
}

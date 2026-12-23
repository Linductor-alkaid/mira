#include "public_work_fixture.hpp"

namespace {
using namespace mira;
using namespace mira::testing;
using namespace mira::testing::public_work;

const HostRoute other_route{"another", "remote", "other-device"};

// Only this fixture knows its address book and model-facing parameter names.
HostTool notes() {
    return {"post_note", "Post a note to this desk or the annex. Call last.",
            JsonSchema{parse_json(R"({"type":"object","properties":{
                "annex":{"type":"boolean"},"note":{"type":"string"}},
                "required":["annex","note"],"additionalProperties":false})")
                           .value()},
            [](const JsonValue &args) -> Result<OutboundMessage> {
                return OutboundMessage{*args.find("annex")->as_boolean() ? other_route : route,
                                       *args.find("note")->as_string()};
            }};
}

ModelResponse send_to(const ModelRequest &request, const HostRoute &target, std::string body) {
    auto response = text_response("internal note, not the message");
    ToolCallOutput call;
    call.provider_call_id.value = "send-1";
    call.tool_id = request.tools.back().tool_id;
    call.provider_name = "post_note";
    call.arguments = JsonValue::Object{{"annex", target == other_route}, {"note", std::move(body)}};
    call.arguments_digest = digest_string(to_json_string(call.arguments));
    response.output.emplace_back(std::move(call));
    return response;
}

bool direct(const HostRoute &r, HostAccess access) {
    return r == route && (access == HostAccess::Receive || access == HostAccess::Inspect ||
                          access == HostAccess::Infer || access == HostAccess::Send);
}

// The fixture channel carries an immutable attachment reference as text.
const std::string attachment = "attachment:report-v1";
const InboundMessage replacement{
    {route, "3"}, "replace the attachment with report-v2", first.input};

int timeline(kairo::Executor &executor) {
    for (auto result :
         {DeliveryState::Delivered, DeliveryState::Uncertain, DeliveryState::NotSent}) {
        Fixture f;
        auto cfg = f.config(executor);
        cfg.routes.push_back(other_route);
        cfg.channel.authorized = [](const auto &, HostAccess a) {
            return a != HostAccess::CompareInputs;
        };
        cfg.tools = {notes()};
        f.model->sending = true;
        const InboundMessage b{{other_route, "1"}, "remote original", {}};
        const auto &c = replacement;
        const InboundMessage d{{route, "4"}, "fourth original", {}};
        const auto &sent = attachment;
        ManagedConversation *api = nullptr;
        DeliveryReceipt proof;
        cfg.channel.send = [&](const auto &target, DeliveryOffer &offer, const auto &ctx) {
            ++f.effects;
            // B arrives after preparation, C after handoff but before receipt.
            if (target != other_route || !api->receive(b, wait()).acceptance)
                f.model->invalid = true;
            const auto *body = offer.take();
            if (!body || body->text != sent || !api->receive(c, wait()).acceptance) {
                f.model->invalid = true;
                return DeliveryReceipt{};
            }
            proof = {ctx.operation, body->binding, DeliveryState::Delivered};
            return DeliveryReceipt{ctx.operation, body->binding, result};
        };
        cfg.channel.lookup = [&](const auto &target, OperationId op, const auto &) {
            ++f.effects;
            if (target != other_route || op != proof.operation)
                f.model->invalid = true;
            return proof;
        };
        std::vector<std::string> frames;
        f.model->run = [&](const ModelRequest &request, const auto &) {
            frames.push_back(messages(request));
            if (frames.size() == 1)
                return send_to(request, other_route, sent);
            if (frames.size() == 5 && request.input.size() != 3)
                f.model->invalid = true;
            return text_response("private draft");
        };
        auto service = ManagedConversation::open(cfg);
        MIRA_CHECK(service);
        api = service.value().get();
        auto a = api->receive(first, wait()).acceptance;
        MIRA_CHECK(a && until(*api, *a,
                              result == DeliveryState::Uncertain   ? TaskState::Recovering
                              : result == DeliveryState::Delivered ? TaskState::Completed
                                                                   : TaskState::Failed));
        auto second_id = api->receive(b, wait()).acceptance;
        auto third_id = api->receive(c, wait()).acceptance;
        MIRA_CHECK(second_id && third_id &&
                   until(*api, *second_id, TaskState::Completed, other_route) &&
                   until(*api, *third_id, TaskState::Completed));
        MIRA_CHECK(api->close(wait()) && !f.model->invalid && f.model->calls == 3);
        cfg.tools.clear();
        f.model->sending = false;
        // B cannot start another turn. It still belongs to Mira's history for D.
        cfg.channel.authorized = [](const HostRoute &r, HostAccess access) {
            return access != HostAccess::CompareInputs &&
                   !(access == HostAccess::Infer && r == other_route);
        };
        auto reopened = ManagedConversation::open(cfg);
        MIRA_CHECK(reopened && reopened.value()->receive(first, wait()).acceptance == a);
        auto fourth = reopened.value()->receive(d, wait()).acceptance;
        MIRA_CHECK(fourth && until(*reopened.value(), *fourth, TaskState::Completed));
        MIRA_CHECK(reopened.value()->close(wait()).value().pending_work == 0 && !f.model->invalid);
        f.model->input_slots(3);
        auto limited = ManagedConversation::open(cfg);
        MIRA_CHECK(limited);
        auto fifth =
            limited.value()->receive({{route, "5"}, "fifth original", {}}, wait()).acceptance;
        MIRA_CHECK(fifth && until(*limited.value(), *fifth, TaskState::Completed));
        MIRA_CHECK(limited.value()->close(wait()) && !f.model->invalid && f.model->calls == 5 &&
                   f.effects == (result == DeliveryState::Uncertain ? 2 : 1));
        // Examine only after close: these are the actual provider inputs for B, C and D.
        for (std::size_t i = 1; i <= 3; ++i) {
            const auto &text = frames.at(i);
            auto once = [&](const auto &token) {
                return text.find(token) != std::string::npos &&
                       text.find(token) == text.rfind(token);
            };
            MIRA_CHECK(once(first.text) && once(b.text) && once(c.text));
            MIRA_CHECK(text.find(first.text) < text.find(b.text) &&
                       text.find(b.text) < text.find(c.text));
            MIRA_CHECK(once("Request: " + (i == 1 ? b.text : i == 2 ? c.text : d.text)));
            MIRA_CHECK(text.find(R"("source":"someone","channel":"local")") != std::string::npos);
            MIRA_CHECK(text.find("internal note") == std::string::npos &&
                       text.find("private draft") == std::string::npos);
            const bool visible = result == DeliveryState::Delivered ||
                                 (result == DeliveryState::Uncertain && i == 3);
            if (visible) {
                MIRA_CHECK(once(sent) && once("Delivered: "));
                MIRA_CHECK(text.find(b.text) < text.find(sent) &&
                           text.find(sent) < text.find(c.text));
                MIRA_CHECK(once(R"("target":{"source":"another","channel":"remote")"));
            } else {
                MIRA_CHECK(text.find(sent) == std::string::npos);
            }
        }
        // One optional slot: only the most recent original fits.
        const auto &limited_text = frames.back();
        MIRA_CHECK(limited_text.find(d.text) < limited_text.find("Request: fifth original") &&
                   limited_text.find("Request: fifth original") != std::string::npos &&
                   limited_text.find(c.text) == std::string::npos &&
                   limited_text.find(sent) == std::string::npos);
    }
    return 0;
}

int internal_text(kairo::Executor &executor) {
    Fixture f;
    auto cfg = f.config(executor);
    cfg.pending_inputs = 1;
    cfg.channel.authorized = direct;
    f.model->run = [](const auto &, const auto &) { return text_response("好"); };
    for (const auto &message : {first, second}) {
        // A writable channel alone must not supply any tools. Then repeat
        // with a host tool available: text is still not an action.
        if (message.input.input_id == second.input.input_id) {
            f.model->sending = true;
            cfg.tools = {notes()};
        }
        auto service = ManagedConversation::open(cfg);
        MIRA_CHECK(service);
        auto &api = *service.value();
        auto id = api.receive(message, wait()).acceptance;
        MIRA_CHECK(id);
        auto view = until(api, *id, TaskState::Completed);
        MIRA_CHECK(view && !view->delivery && view->reply_memory == ReplyMemoryState::None);
        MIRA_CHECK(api.receive(message, wait()).acceptance == id);
        MIRA_CHECK(api.close(wait()).value().pending_work == 0);
    }
    MIRA_CHECK(f.model->calls == 2 && !f.effects && !f.model->invalid);
    return 0;
}

int environment_catalog(kairo::Executor &executor) {
    for (bool page : {false, true}) {
        Fixture f;
        auto cfg = f.config(executor);
        cfg.channel.authorized = [](const auto &r, HostAccess access) {
            return direct(r, access) || access == HostAccess::ExecuteCommand;
        };
        cfg.execute_command = [&](const auto &, CommandOffer &,
                                  const auto &) -> Result<CommandExit> {
            ++f.effects;
            return Error{};
        };
        cfg.tools = {notes()};
        if (!page) {
            // The sole slot stays available to exec, even with a delivery tool.
            f.model->slots(1);
            f.model->commands = true;
        } else {
            f.model->slots(3);
            f.model->custom_catalog = true; // custom catalog checks below
            cfg.tools.push_back({"ring",
                                 "Notify the desk. Call last.",
                                 {JsonValue::Object{{"type", "object"}}},
                                 [](const JsonValue &) -> Result<OutboundMessage> {
                                     return OutboundMessage{route, "bell"};
                                 }});
            cfg.tools.push_back(notes());
            cfg.tools.back().name = "another_note";
            f.model->run = [&](const ModelRequest &req, const auto &) {
                const auto step = f.model->calls.load();
                const auto name = step == 1 ? "discover_tools" : step == 2 ? "load_tools" : "ring";
                auto response = text_response("");
                response.output.clear();
                ToolCallOutput call;
                call.provider_call_id.value = std::to_string(step);
                call.provider_name = name;
                for (const auto &tool : req.tools)
                    if (tool.wire_name == name)
                        call.tool_id = tool.tool_id;
                call.arguments = parse_json(step == 2 ? R"({"names":["ring"]})" : "{}").value();
                call.arguments_digest = digest_string(to_json_string(call.arguments));
                response.output.emplace_back(std::move(call));
                return response;
            };
            cfg.channel.send = [&](const auto &target, DeliveryOffer &offer, const auto &ctx) {
                ++f.effects;
                auto *body = offer.take();
                if (!body || target != route || body->text != "bell")
                    f.model->invalid = true;
                return DeliveryReceipt{ctx.operation, body ? body->binding : Sha256Digest{},
                                       DeliveryState::Delivered};
            };
        }
        auto service = ManagedConversation::open(cfg);
        MIRA_CHECK(service);
        auto id = service.value()->receive(first, wait()).acceptance;
        MIRA_CHECK(id && until(*service.value(), *id, TaskState::Completed));
        MIRA_CHECK(service.value()->close(wait()).value().pending_work == 0);
        MIRA_CHECK(f.effects == (page ? 1 : 0) && f.model->calls == (page ? 3 : 1) &&
                   !f.model->invalid);
    }
    return 0;
}

int invalid_action(kairo::Executor &executor) {
    for (bool nonterminal : {false, true}) {
        Fixture f;
        auto cfg = f.config(executor);
        cfg.channel.authorized = [](const auto &r, HostAccess a) {
            return direct(r, a) || a == HostAccess::ExecuteCommand;
        };
        cfg.execute_command = [&](const auto &, CommandOffer &,
                                  const auto &) -> Result<CommandExit> {
            ++f.effects;
            return CommandExit{};
        };
        f.model->commands = f.model->sending = true;
        cfg.tools = {notes()};
        f.model->run = [&](const ModelRequest &request, const auto &) {
            if (f.model->calls > 1)
                return text_response("do not send");
            auto result = send_to(request, nonterminal ? route : other_route, "not sent");
            if (nonterminal)
                result.output.emplace_back(std::move(propose(request).output.front()));
            return result;
        };
        auto service = ManagedConversation::open(cfg);
        MIRA_CHECK(service);
        auto id = service.value()->receive(first, wait()).acceptance;
        MIRA_CHECK(id);
        auto view =
            until(*service.value(), *id, nonterminal ? TaskState::Failed : TaskState::Completed);
        MIRA_CHECK(view && !view->delivery && view->reply_memory == ReplyMemoryState::None);
        MIRA_CHECK(service.value()->close(wait()).value().pending_work == 0);
        MIRA_CHECK(f.model->calls == (nonterminal ? 1 : 2) && !f.effects && !f.model->invalid);
    }
    return 0;
}

int outcomes(kairo::Executor &executor) {
    enum class Case {
        Delivered,
        Negative,
        WrongId,
        WrongBinding,
        Refused,
        Lost,
        Revoked,
        Expired,
        CloseBefore,
        CloseAfter,
        NewBefore,
        NewAfter
    };
    for (auto scenario : {Case::Delivered, Case::Negative, Case::WrongId, Case::WrongBinding,
                          Case::Refused, Case::Lost, Case::Revoked, Case::Expired,
                          Case::CloseBefore, Case::CloseAfter, Case::NewBefore, Case::NewAfter}) {
        Fixture f;
        auto cfg = f.config(executor);
        f.model->sending = true;
        cfg.tools = {notes()};
        f.model->run = [&](const auto &request, const auto &) {
            return f.model->calls == 1 ? send_to(request, route, attachment)
                                       : text_response("no send");
        };
        ManagedConversation *api = nullptr;
        std::atomic<bool> enabled = true;
        cfg.channel.authorized = [&](const auto &r, HostAccess a) {
            return direct(r, a) && (a != HostAccess::Send || enabled.load());
        };
        const bool closing = scenario == Case::CloseBefore || scenario == Case::CloseAfter;
        const bool newer = scenario == Case::NewBefore || scenario == Case::NewAfter;
        const bool refused = scenario == Case::Refused || scenario == Case::Revoked ||
                             scenario == Case::Expired || scenario == Case::CloseBefore ||
                             scenario == Case::NewBefore;
        const bool pending =
            scenario == Case::WrongId || scenario == Case::WrongBinding || scenario == Case::Lost;
        const bool negative = refused || scenario == Case::Negative;
        const auto expected = negative  ? TaskState::Failed
                              : pending ? TaskState::Recovering
                                        : TaskState::Completed;
        if (scenario == Case::Expired)
            f.model->set_timeout(250ms);
        OperationId op;
        std::promise<CloseState> stopped;
        cfg.channel.send = [&](const HostRoute &r, DeliveryOffer &offer,
                               const OperationContext &ctx) {
            ++f.effects;
            op = ctx.operation;
            if (r != route || op.is_nil() || !ctx.deadline)
                f.model->invalid = true;
            auto correct = [&] {
                if (!api->receive(replacement, wait()).acceptance)
                    f.model->invalid = true;
            };
            if (scenario == Case::Delivered) {
                auto same = api->receive(first, wait()).acceptance;
                auto view = same ? until(*api, *same, TaskState::Acting) : std::nullopt;
                if (!view || view->delivery != DeliveryState::Unknown ||
                    TaskId{view->work} != ctx.task)
                    f.model->invalid = true;
            }
            if (scenario == Case::CloseBefore)
                stopped.set_value(api->close(wait()).value().state);
            if (scenario == Case::NewBefore)
                correct();
            if (scenario == Case::Expired && ctx.deadline &&
                *ctx.deadline <= Clock::now() + 250ms) {
                std::promise<void> never;
                never.get_future().wait_until(*ctx.deadline);
            }
            if (scenario == Case::Revoked)
                enabled = false;
            const auto *body = scenario == Case::Refused ? nullptr : offer.take();
            if ((scenario != Case::Refused && offer.take()) || (body != nullptr) == refused ||
                (body && body->text != attachment))
                f.model->invalid = true;
            if (scenario == Case::CloseAfter)
                stopped.set_value(api->close(wait()).value().state);
            if (scenario == Case::NewAfter)
                correct();
            enabled = false;

            if (scenario == Case::Lost)
                throw std::runtime_error("lost receipt");
            return DeliveryReceipt{
                scenario == Case::WrongId ? OperationId::generate() : op,
                body && scenario != Case::WrongBinding ? body->binding : Sha256Digest{},
                scenario == Case::Negative ? DeliveryState::NotSent : DeliveryState::Delivered};
        };
        auto service = ManagedConversation::open(cfg);
        MIRA_CHECK(service);
        api = service.value().get();
        auto id = api->receive(first, wait()).acceptance;
        MIRA_CHECK(id);
        if (closing) {
            auto state = stopped.get_future();
            MIRA_CHECK(state.wait_for(3s) == std::future_status::ready &&
                       state.get() == CloseState::Draining);
        } else {
            auto view = until(*api, *id, expected);
            MIRA_CHECK(view && view->held_by_newer_input == newer);
            if (newer) {
                auto other = api->inspect(replacement.input, wait()).value().acceptance;
                MIRA_CHECK(other && until(*api, *other, TaskState::Completed));
            }
        }
        auto report = api->close(wait()).value();
        MIRA_CHECK(report.pending_work == static_cast<std::size_t>(pending));
        MIRA_CHECK(report.pending_effects.size() == (pending ? 1u : 0u));
        MIRA_CHECK(!pending || report.pending_effects.front() == op);
        enabled = true;
        auto reopened = ManagedConversation::open(cfg);
        MIRA_CHECK(reopened && reopened.value()->receive(first, wait()).acceptance == id);
        auto view = until(*reopened.value(), *id, expected);
        MIRA_CHECK(view && view->delivery == (negative  ? DeliveryState::NotSent
                                              : pending ? DeliveryState::Uncertain
                                                        : DeliveryState::Delivered));
        MIRA_CHECK(view->reply_memory ==
                   (negative || pending ? ReplyMemoryState::None : ReplyMemoryState::Recorded));
        auto reopened_report = reopened.value()->close(wait()).value();
        MIRA_CHECK(reopened_report.pending_effects == report.pending_effects &&
                   reopened_report.pending_work == report.pending_work);
        MIRA_CHECK(f.effects == 1 && f.model->calls == (newer ? 2 : 1) && !f.model->invalid &&
                   !f.model->lookups);
    }
    return 0;
}

int replies(kairo::Executor &executor) {
    for (bool revoke : {false, true}) {
        Fixture f;
        auto cfg = f.config(executor);
        std::atomic<bool> allowed = true;
        cfg.channel.authorized = [&](const auto &r, HostAccess access) {
            return direct(r, access) || (access == HostAccess::ExecuteCommand && allowed.load());
        };
        f.model->commands = true;
        f.model->sending = true;
        cfg.tools = {notes()};
        f.model->run = [&](const ModelRequest &request, const auto &) {
            if (f.model->calls == 1)
                return propose(request);
            if (!feedback(request))
                f.model->invalid = true;
            return send_to(request, route, "final answer");
        };
        cfg.execute_command = [&](const auto &, CommandOffer &offer,
                                  const auto &ctx) -> Result<CommandExit> {
            if (!offer.take())
                f.model->invalid = true;
            ++f.effects;
            return CommandExit{ctx.operation, 7, "fixture-private-output"};
        };
        cfg.channel.send = [&](const auto &, DeliveryOffer &offer, const auto &ctx) {
            ++f.effects;
            allowed = !revoke;
            const auto *body = offer.take();
            if (!body || body->text != "final answer")
                f.model->invalid = true;
            return DeliveryReceipt{ctx.operation, body ? body->binding : Sha256Digest{},
                                   DeliveryState::Delivered};
        };
        auto service = ManagedConversation::open(cfg);
        MIRA_CHECK(service);
        auto id = service.value()->receive(first, wait()).acceptance;
        MIRA_CHECK(id && until(*service.value(), *id, TaskState::Completed));
        MIRA_CHECK(service.value()->close(wait()).value().pending_effects.empty());
        MIRA_CHECK(f.effects == 2 && f.model->calls == 2 && !f.model->invalid);
    }
    return 0;
}

int mixed(kairo::Executor &executor) {
    Fixture f;
    auto cfg = f.config(executor);
    cfg.channel.authorized = direct;
    f.model->sending = true;
    cfg.tools = {notes()};
    f.model->run = [](const auto &, const auto &) {
        auto result = text_response("not a standalone reply");
        std::get<MessageOutput>(result.output.front())
            .content.emplace_back(OutputRefusalPart{"refused"});
        return result;
    };
    auto service = ManagedConversation::open(cfg);
    MIRA_CHECK(service);
    auto id = service.value()->receive(first, wait()).acceptance;
    MIRA_CHECK(id && until(*service.value(), *id, TaskState::Failed));
    MIRA_CHECK(service.value()->close(wait()).value().pending_effects.empty());
    MIRA_CHECK(!f.effects && !f.model->invalid);
    return 0;
}

int reviewed(kairo::Executor &executor) {
    Fixture f;
    auto cfg = f.config(executor);
    auto original = ManagedConversation::open(cfg);
    MIRA_CHECK(original);
    auto old = original.value()->receive(first, wait()).acceptance;
    MIRA_CHECK(old && until(*original.value(), *old, TaskState::Completed));
    MIRA_CHECK(original.value()->close(wait()));
    f.model->sending = true;
    cfg.tools = {notes()};
    cfg.channel.authorized = [](const auto &r, HostAccess a) {
        return direct(r, a) || a == HostAccess::CompareInputs;
    };
    f.model->run = [&](const ModelRequest &request, const auto &) {
        if (comparison(request))
            return text_response(R"({"1":"withdraw"})");
        if (decision(request))
            return text_response(R"({"1":"decline"})");
        if (!review_reply(request))
            f.model->invalid = true;
        return send_to(request, route, "only the answer");
    };
    cfg.channel.send = [&](const auto &, DeliveryOffer &offer, const auto &ctx) {
        ++f.effects;
        const auto *body = offer.take();
        if (!body || body->text != "only the answer")
            f.model->invalid = true;
        return DeliveryReceipt{ctx.operation, body ? body->binding : Sha256Digest{},
                               DeliveryState::Delivered};
    };
    auto service = ManagedConversation::open(cfg);
    MIRA_CHECK(service);
    auto id = service.value()->receive(second, wait()).acceptance;
    MIRA_CHECK(id && until(*service.value(), *id, TaskState::Completed));
    auto view = until(*service.value(), *old, TaskState::Completed);
    MIRA_CHECK(view && !view->delivery && service.value()->close(wait()));
    MIRA_CHECK(f.effects == 1 && f.model->calls == 4 && !f.model->invalid);
    return 0;
}

int single_slot(kairo::Executor &executor) {
    Fixture f;
    auto cfg = f.config(executor);
    cfg.pending_inputs = 1;
    cfg.channel.authorized = direct;
    f.model->sending = true;
    cfg.tools = {notes()};
    f.model->run = [](const auto &req, const auto &) { return send_to(req, route, "好"); };
    cfg.channel.send = [&](const auto &, DeliveryOffer &offer, const auto &ctx) {
        const auto *body = offer.take();
        if (!body)
            return DeliveryReceipt{};
        ++f.effects;
        return DeliveryReceipt{ctx.operation, body->binding,
                               f.effects == 2 ? DeliveryState::NotSent : DeliveryState::Delivered};
    };
    auto service = ManagedConversation::open(cfg);
    MIRA_CHECK(service);
    auto &api = *service.value();
    auto id = api.receive(first, wait()).acceptance;
    MIRA_CHECK(id);
    auto view = until(api, *id, TaskState::Completed);
    MIRA_CHECK(view && view->reply_memory == ReplyMemoryState::Recorded);
    auto next = api.receive(second, wait()).acceptance;
    MIRA_CHECK(next);
    view = until(api, *next, TaskState::Failed);
    MIRA_CHECK(view && view->delivery == DeliveryState::NotSent);
    auto third = first;
    third.input.input_id = "3";
    auto last = api.receive(third, wait()).acceptance;
    MIRA_CHECK(last);
    view = until(api, *last, TaskState::Completed);
    MIRA_CHECK(view && view->reply_memory == ReplyMemoryState::Recorded);
    MIRA_CHECK(api.receive(first, wait()).acceptance == id);
    auto changed = first;
    changed.text = "changed";
    auto conflict = api.receive(changed, wait());
    MIRA_CHECK(conflict.reason && conflict.reason->code == ErrorCode::AlreadyExists);
    MIRA_CHECK(api.close(wait()).value().pending_work == 0);
    auto again = ManagedConversation::open(cfg);
    MIRA_CHECK(again && again.value()->receive(first, wait()).acceptance == id);
    MIRA_CHECK(again.value()->close(wait()).value().pending_work == 0);
    MIRA_CHECK(f.effects == 3 && f.model->calls == 3 && !f.model->invalid);
    return 0;
}

// Run with a real storage fault between inserting the experience and sealing it.
int memory_probe(kairo::Executor &executor, std::string_view mode, const char *root) {
    Fixture f;
    auto cfg = f.config(executor);
    cfg.data_directory = root;
    cfg.agent_id = *Id128::parse("11111111111111111111111111111111");
    cfg.pending_inputs = 1;
    if (mode == "history" || mode == "repaired-history") {
        auto incoming = second;
        if (mode == "repaired-history")
            incoming = {{route, "3"}, "after repair", {}};
        // Inspect the same conversation before and after experience repair.
        // The previous channel and its tool need not be installed anymore.
        cfg.pending_inputs = 2;
        f.model->commands = true;
        cfg.execute_command = [&](const auto &, CommandOffer &offer,
                                  const auto &ctx) -> Result<CommandExit> {
            if (!offer.take())
                f.model->invalid = true;
            ++f.effects;
            return CommandExit{ctx.operation, 7, "fixture-private-output"};
        };
        f.model->run = [&](const ModelRequest &req, const auto &) {
            const auto text = messages(req);
            if (!(text.find(first.text) < text.find("final reply") &&
                  text.find("final reply") < text.find("Request: " + incoming.text)) ||
                text.find("final reply") != text.rfind("final reply") ||
                text.find("Request: " + incoming.text) == std::string::npos ||
                (f.model->calls == 2 &&
                 (!feedback(req) || req.input.back().provenance.source != "mira.tool-result.v1")))
                f.model->invalid = true;
            return f.model->calls == 1 ? propose(req) : text_response("internal");
        };
        auto service = ManagedConversation::open(cfg);
        MIRA_CHECK(service);
        auto id = service.value()->receive(incoming, wait()).acceptance;
        MIRA_CHECK(id && until(*service.value(), *id, TaskState::Completed));
        MIRA_CHECK(service.value()->close(wait()) && f.effects == 1 && f.model->calls == 2 &&
                   !f.model->invalid);
        return 0;
    }
    const bool live = mode == "confirm";
    cfg.routes.push_back(other_route);
    cfg.channel.authorized = [&](const auto &r, HostAccess access) {
        return live ? direct(r, access) || access == HostAccess::ExecuteCommand ||
                          (r == other_route && access == HostAccess::Send)
                    : access == HostAccess::Inspect;
    };
    f.model->commands = true;
    f.model->sending = true;
    if (live)
        cfg.tools = {notes()};
    f.model->run = [&](const ModelRequest &request, const auto &) {
        if (f.model->calls == 1)
            return propose(request);
        if (!feedback(request))
            f.model->invalid = true;
        return send_to(request, other_route, "final reply");
    };
    cfg.execute_command = [&](const auto &, CommandOffer &offer,
                              const auto &ctx) -> Result<CommandExit> {
        if (!live || !offer.take())
            std::_Exit(1);
        ++f.effects;
        return CommandExit{ctx.operation, 7, "fixture-private-output"};
    };
    cfg.channel.send = [&](const auto &r, DeliveryOffer &offer, const auto &ctx) {
        const auto *body = offer.take();
        if (!body || !live || r != other_route || body->text != "final reply")
            std::_Exit(1);
        ++f.effects;
        std::cout << ctx.operation.to_string() << ' ' << body->binding.to_string() << std::endl;
        return DeliveryReceipt{ctx.operation, body->binding, DeliveryState::Delivered};
    };
    auto service = ManagedConversation::open(cfg);
    MIRA_CHECK(service);
    auto &api = *service.value();
    if (mode == "init") {
        MIRA_CHECK(api.close(wait()).value().pending_work == 0);
        return 0;
    }
    if (live) {
        auto id = api.receive(first, wait()).acceptance;
        MIRA_CHECK(id);
        auto view = until(api, *id, TaskState::Completed);
        MIRA_CHECK(view && view->delivery == DeliveryState::Delivered &&
                   view->reply_memory == ReplyMemoryState::Pending &&
                   view->reply_memory_error == ErrorCode::Unavailable);
        auto full = api.receive(second, wait());
        MIRA_CHECK(full.reason && full.reason->code == ErrorCode::ResourceExhausted);
        MIRA_CHECK(api.receive(first, wait()).acceptance == id && f.effects == 2 &&
                   f.model->calls == 2 && !f.model->invalid);
        std::_Exit(56);
    }
    // Inspect only; no input or repeat delivery can wake the worker.
    auto checked = api.inspect(first.input, wait());
    MIRA_CHECK(checked && checked.value().acceptance);
    const bool blocked = mode == "blocked";
    const auto limit = wait();
    for (;;) {
        auto result = api.progress(route, *checked.value().acceptance, limit);
        MIRA_CHECK(result && result.value().size() == 1);
        const auto &view = result.value().front();
        MIRA_CHECK(view.delivery == DeliveryState::Delivered && view.visible_result.empty());
        if (blocked && view.reply_memory_error == ErrorCode::Unavailable) {
            MIRA_CHECK(view.reply_memory == ReplyMemoryState::Pending);
            break;
        }
        if (!blocked && view.reply_memory == ReplyMemoryState::Recorded) {
            MIRA_CHECK(!view.reply_memory_error);
            break;
        }
        MIRA_CHECK(Clock::now() < limit.deadline);
    }
    auto report = api.close(wait()).value();
    MIRA_CHECK(report.pending_work == (blocked ? 1u : 0u) && report.pending_effects.empty());
    MIRA_CHECK(!f.factories && !f.model->calls && !f.effects && !f.model->lookups);
    return 0;
}

int probe(kairo::Executor &executor, std::string_view mode, const char *root,
          std::string_view proof) {
    Fixture f;
    auto cfg = f.config(executor);
    cfg.data_directory = root;
    cfg.agent_id = *Id128::parse("11111111111111111111111111111111");
    const bool crash = mode == "before" || mode == "after" || mode == "write-fail";
    cfg.routes = crash ? std::vector<HostRoute>{route, other_route}
                       : std::vector<HostRoute>{other_route, route};
    f.model->sending = true;
    if (crash)
        cfg.tools = {notes()};
    f.model->run = [](const auto &req, const auto &) { return send_to(req, other_route, "好"); };
    std::atomic<bool> lookup = mode != "denied";
    cfg.channel.authorized = [&](const auto &r, HostAccess a) {
        if (crash)
            return a == HostAccess::Send ? r == other_route : direct(r, a);
        return a == HostAccess::Receive || a == HostAccess::Inspect ||
               (a == HostAccess::ReconcileDelivery && lookup.load());
    };
    cfg.channel.send = [&](const auto &r, DeliveryOffer &offer,
                           const auto &ctx) -> DeliveryReceipt {
        if (r != other_route)
            std::_Exit(1);
        std::cout << ctx.operation.to_string() << std::endl;
        if (mode == "before")
            std::_Exit(54);
        const auto *body = offer.take();
        if (mode == "write-fail" && !body)
            return {};
        if (!body)
            std::_Exit(1);
        std::cerr << body->binding.to_string() << std::endl;
        std::_Exit(55);
    };
    cfg.channel.lookup = [&](const auto &r, OperationId op, const HostWait &limit) {
        ++f.effects;
        if (r != other_route || limit.deadline <= Clock::now() || !limit.stop_requested ||
            limit.stop_requested())
            f.model->invalid = true;
        std::cout << op.to_string() << std::endl;
        if (mode == "throw")
            throw std::runtime_error("lookup failed");
        if (mode == "revoked")
            lookup = false;
        return DeliveryReceipt{op, digest_from_hex(proof).value_or(Sha256Digest{}),
                               mode == "negative" ? DeliveryState::NotSent
                                                  : DeliveryState::Delivered};
    };
    auto service = ManagedConversation::open(cfg);
    MIRA_CHECK(service);
    auto id = service.value()->receive(first, wait()).acceptance;
    MIRA_CHECK(id);
    if (mode == "write-fail") {
        auto limit = wait();
        while (true) {
            auto view = service.value()->progress(route, *id, limit);
            if (!view) {
                MIRA_CHECK(view.error().code == ErrorCode::Unavailable);
                break;
            }
            MIRA_CHECK(Clock::now() < limit.deadline);
        }
        MIRA_CHECK(service.value()->close(wait()).value().pending_effects.empty());
        return 0;
    }
    if (crash) {
        (void)until(*service.value(), *id, TaskState::Completed);
        return 1;
    }
    // A newer input acts as a reader barrier, and must not block read-only lookup.
    auto barrier = second;
    barrier.input.input_id = mode;
    auto other = service.value()->receive(barrier, wait()).acceptance;
    MIRA_CHECK(other && until(*service.value(), *other, TaskState::Paused));
    const bool resolved = mode == "positive" || mode == "negative" || mode == "settled";
    auto view = until(*service.value(), *id,
                      !resolved            ? TaskState::Recovering
                      : mode == "negative" ? TaskState::Failed
                                           : TaskState::Completed);
    MIRA_CHECK(view && view->held_by_newer_input);
    MIRA_CHECK(view->reply_memory == (resolved && mode != "negative" ? ReplyMemoryState::Recorded
                                                                     : ReplyMemoryState::None));
    auto report = service.value()->close(wait()).value();
    MIRA_CHECK(report.pending_effects.empty() == resolved);
    MIRA_CHECK(f.effects == (mode == "denied" || mode == "settled" ? 0 : 1));
    MIRA_CHECK(!f.factories && !f.model->invalid && !f.model->calls && !f.model->lookups);
    return 0;
}
} // namespace
int main(int argc, char **argv) {
    kairo::Executor executor;
    kairo::ExecutorConfig config;
    config.min_threads = config.max_threads = 1;
    MIRA_CHECK(executor.initialize(config));
    if (argc == 4) {
        if (std::string_view(argv[3]) == "memory") {
            MIRA_CHECK(memory_probe(executor, argv[1], argv[2]) == 0);
        } else {
            MIRA_CHECK(probe(executor, argv[1], argv[2], argv[3]) == 0);
        }
    } else {
        MIRA_CHECK(timeline(executor) == 0);
        MIRA_CHECK(internal_text(executor) == 0);
        MIRA_CHECK(environment_catalog(executor) == 0);
        MIRA_CHECK(invalid_action(executor) == 0);
        MIRA_CHECK(outcomes(executor) == 0);
        MIRA_CHECK(replies(executor) == 0);
        MIRA_CHECK(mixed(executor) == 0);
        MIRA_CHECK(reviewed(executor) == 0);
        MIRA_CHECK(single_slot(executor) == 0);
    }
    MIRA_CHECK(executor.shutdown(true) == kairo::ShutdownResult::Completed);
    return 0;
}

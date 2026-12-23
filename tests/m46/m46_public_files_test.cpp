#include "public_work_fixture.hpp"

#include <algorithm>
#include <set>

namespace {
using namespace mira;
using namespace mira::testing;
using namespace mira::testing::public_work;
using namespace std::chrono_literals;

struct Step {
    std::string name;
    std::string args;
    bool failed = false;
    std::string contains{};
};
const Step read_all{"read", R"({"path":"private-path"})", false, "abcdef"};
const Step replace_file{"write", R"({"path":"private-path","content":"private-new"})"};
const Step blocked{replace_file.name, replace_file.args, true};
const Step command{"exec", R"({"command":"direct change"})", false, "executed"};

struct Files : Fixture {
    std::optional<TextSnapshot> file = TextSnapshot{{"private-object", "v1"}, "abcdef"};
    std::set<std::string> operations;
    int snapshots = 0, writes = 0, commands = 0;
    std::vector<Step> script;
    std::size_t first_count = 4;
    std::function<void()> before_commit;
    std::function<void()> after_commit;
    std::function<void()> after_read;
    bool wrong_receipt = false;
    bool conflict = false;

    void check(const HostRoute &r, const OperationContext &ctx) {
        if (r != route || !ctx.deadline || ctx.operation.is_nil() ||
            !operations.insert(ctx.operation.to_string()).second)
            model->invalid = true;
    }
    ModelResponse propose(const ModelRequest &request, std::size_t index) {
        if (index == 0 && request.tools.size() != first_count)
            model->invalid = true;
        if (index > 0 && index <= script.size()) {
            const auto &last = script[index - 1];
            const auto &part = request.input.back().content.back();
            const auto *result = std::get_if<ToolResultPart>(&part);
            if (!result || result->provider_call_id.value != std::to_string(index) ||
                result->failed != last.failed ||
                to_json_string(result->result).find(last.contains) == std::string::npos)
                model->invalid = true;
        }
        if (index >= script.size())
            return text_response("file draft");
        const auto &step = script[index];
        const auto it = std::ranges::find(request.tools, step.name, &ExposedToolSpec::wire_name);
        if (it == request.tools.end()) {
            model->invalid = true;
            return text_response("missing tool");
        }
        ToolCallOutput call;
        call.provider_call_id.value = std::to_string(index + 1);
        call.provider_name = step.name;
        call.tool_id = it->tool_id;
        call.arguments = parse_json(step.args).value();
        call.arguments_digest = digest_string(to_json_string(call.arguments));
        auto reply = text_response("");
        reply.output.clear();
        reply.output.emplace_back(std::move(call));
        return reply;
    }
    ServiceConfig setup(kairo::Executor &executor, std::vector<Step> steps, bool exec = false) {
        script = std::move(steps);
        model->custom_catalog = true;
        model->run = [this](const ModelRequest &request, const OperationContext &ctx) {
            check(route, ctx);
            return propose(request, static_cast<std::size_t>(model->calls - 1));
        };
        auto cfg = config(executor);
        cfg.snapshot_file = [this](const HostRoute &r, SnapshotOffer &offer,
                                   const OperationContext &ctx) -> Result<SnapshotReceipt> {
            check(r, ctx);
            const auto *request = offer.take();
            if (offer.take() || !request || request->path != "private-path")
                model->invalid = true;
            ++snapshots;
            if (after_read)
                after_read();
            return SnapshotReceipt{ctx.operation, file};
        };
        cfg.commit_file = [this](const HostRoute &r, FileCommitOffer &offer,
                                 const OperationContext &ctx) -> Result<FileCommitReceipt> {
            check(r, ctx);
            if (before_commit)
                before_commit();
            const auto *request = offer.take();
            if (offer.take())
                model->invalid = true;
            if (!request)
                return Error{};
            if (request->path != "private-path" ||
                (file ? request->expected != file->revision : request->expected.has_value()))
                model->invalid = true;
            if (conflict) {
                file = TextSnapshot{{"other", "race"}, "changed elsewhere"};
                return FileCommitReceipt{ctx.operation, {}};
            }
            ++writes;
            file = TextSnapshot{{"private-object", "written" + std::to_string(writes)},
                                std::string(request->content)};
            if (after_commit)
                after_commit();
            return FileCommitReceipt{wrong_receipt ? OperationId::generate() : ctx.operation,
                                     file->revision};
        };
        if (exec) {
            first_count = 5;
            cfg.execute_command = [this](const HostRoute &r, CommandOffer &offer,
                                         const OperationContext &ctx) {
                check(r, ctx);
                if (!offer.take())
                    model->invalid = true;
                ++commands;
                file = TextSnapshot{{"private-object", "v2"}, "command changed"};
                return CommandExit{ctx.operation, 0, "executed"};
            };
        }
        return cfg;
    }
    int run(ServiceConfig cfg, TaskState state = TaskState::Completed) {
        auto opened = ManagedConversation::open(cfg);
        MIRA_CHECK(opened);
        const auto id = opened.value()->receive(first, wait()).acceptance;
        MIRA_CHECK(id && until(*opened.value(), *id, state));
        const auto report = opened.value()->close(wait()).value();
        MIRA_CHECK(report.pending_effects.size() == (state == TaskState::Recovering ? 1u : 0u));
        const auto count = operations.size();
        auto restarted = ManagedConversation::open(cfg);
        MIRA_CHECK(restarted && restarted.value()->receive(first, wait()).acceptance == id);
        MIRA_CHECK(until(*restarted.value(), *id, state));
        MIRA_CHECK(restarted.value()->close(wait()).value().pending_effects ==
                   report.pending_effects);
        MIRA_CHECK(operations.size() == count && !model->invalid && !model->lookups && !effects);
        MIRA_CHECK(state != TaskState::Completed || std::size_t(model->calls) == script.size() + 1);
        return 0;
    }
};

int paths(kairo::Executor &executor) {
    Files local;
    MIRA_CHECK(local.run(local.setup(
                   executor, {{"grep", R"({"path":"private-path","pattern":"b"})", false, "bcdef"},
                              blocked,
                              {"read", R"({"path":"private-path","limit":2})", false, "\"ab\""},
                              blocked,
                              {"edit", R"({"path":"private-path","old":"ab","new":"X"})"},
                              blocked})) == 0);
    MIRA_CHECK(local.file->text == "Xcdef" && local.writes == 1);
    Files ranges;
    MIRA_CHECK(ranges.run(ranges.setup(executor,
                                       {{"read", R"({"path":"private-path","offset":3})"},
                                        {"read", R"({"path":"private-path","limit":2})"},
                                        blocked,
                                        {"read", R"({"path":"private-path","offset":2,"limit":1})"},
                                        replace_file})) == 0);
    MIRA_CHECK(ranges.writes == 1 && ranges.file->text == "private-new");
    for (bool create : {true, false}) {
        Files race;
        race.conflict = true;
        if (create)
            race.file.reset();
        MIRA_CHECK(race.run(race.setup(executor, create ? std::vector<Step>{blocked}
                                                        : std::vector<Step>{read_all, blocked})) ==
                   0);
        MIRA_CHECK(!race.writes && race.file->text == "changed elsewhere");
    }
    Files fresh;
    fresh.file.reset();
    MIRA_CHECK(fresh.run(fresh.setup(executor, {replace_file, blocked})) == 0);
    MIRA_CHECK(fresh.writes == 1 && fresh.file->text == "private-new");
    Files combined;
    MIRA_CHECK(combined.run(combined.setup(executor, {read_all, command, blocked}, true)) == 0);
    MIRA_CHECK(combined.commands == 1 && combined.writes == 0);
    Files small;
    small.model->slots(3);
    auto page = small.setup(executor,
                            {{"discover_tools", "{}", false, "\"total\":5"},
                             {"load_tools", R"({"names":["exec"]})"},
                             command},
                            true);
    small.first_count = 2;
    MIRA_CHECK(small.run(page) == 0 && !small.snapshots && small.commands == 1);
    Files narrow;
    narrow.model->slots(2);
    auto direct = narrow.setup(executor, {command}, true);
    narrow.first_count = 1;
    MIRA_CHECK(narrow.run(direct) == 0 && !narrow.snapshots && narrow.commands == 1);
    Files incomplete;
    auto invalid = incomplete.setup(executor, {});
    invalid.snapshot_file = {};
    auto opened = ManagedConversation::open(invalid);
    MIRA_CHECK(!opened && opened.error().code == ErrorCode::InvalidArgument &&
               !incomplete.factories && std::filesystem::is_empty(incomplete.root));
    Files capped;
    auto steps = std::vector<Step>(8, read_all);
    steps.push_back(replace_file);
    MIRA_CHECK(capped.run(capped.setup(executor, std::move(steps)), TaskState::Failed) == 0);
    MIRA_CHECK(capped.snapshots == 8 && !capped.writes && capped.model->calls == 9);
    Files ro;
    auto cfg = ro.setup(executor, {read_all});
    cfg.channel.authorized = [](const auto &, HostAccess a) {
        return a != HostAccess::Send && a != HostAccess::CommitFile;
    };
    ro.first_count = 2;
    MIRA_CHECK(ro.run(cfg) == 0 && !ro.writes);
    return 0;
}

int interruptions(kairo::Executor &executor) {
    for (int i : {0, 1, 2}) {
        Files f;
        auto cfg = f.setup(executor, {read_all, replace_file});
        std::atomic<bool> allowed = true;
        cfg.channel.authorized = [&](const auto &, HostAccess a) {
            if (a == HostAccess::Send)
                return false;
            return allowed.load() || a != (i == 1 ? HostAccess::CommitFile : HostAccess::ReadFile);
        };
        auto revoke = [&] { allowed = false; };
        if (i == 0)
            f.after_read = revoke;
        else if (i == 1)
            f.before_commit = revoke;
        else
            f.after_commit = revoke;
        MIRA_CHECK(f.run(cfg, TaskState::Failed) == 0);
        MIRA_CHECK(f.model->calls == (i == 0 ? 1 : 2) && f.writes == (i == 2 ? 1 : 0));
    }
    Files uncertain;
    uncertain.wrong_receipt = true;
    MIRA_CHECK(uncertain.run(uncertain.setup(executor, {read_all, replace_file}),
                             TaskState::Recovering) == 0 &&
               uncertain.writes == 1);
    for (bool oversized : {false, true}) {
        Files malformed;
        malformed.file->text = oversized ? std::string(1048577, 'x') : "\xff";
        MIRA_CHECK(malformed.run(malformed.setup(executor, {replace_file}), TaskState::Failed) ==
                   0);
        MIRA_CHECK(!malformed.writes && malformed.model->calls == 1);
    }
    for (bool close : {false, true}) {
        Files f;
        auto cfg = f.setup(executor, {read_all, replace_file});
        f.model->run = [&, task = TaskId{}](const ModelRequest &request,
                                            const OperationContext &ctx) mutable {
            f.check(route, ctx);
            if (task.is_nil())
                task = ctx.task;
            return task == ctx.task
                       ? f.propose(request, static_cast<std::size_t>(f.model->calls - 1))
                       : text_response("corrected");
        };
        std::promise<void> entered, release;
        auto gate = release.get_future();
        f.before_commit = [&] {
            entered.set_value();
            if (gate.wait_for(5s) != std::future_status::ready)
                f.model->invalid = true;
        };
        auto opened = ManagedConversation::open(cfg);
        MIRA_CHECK(opened);
        auto &api = *opened.value();
        const auto id = api.receive(first, wait()).acceptance;
        MIRA_CHECK(id && entered.get_future().wait_for(3s) == std::future_status::ready);
        MIRA_CHECK(until(api, *id, TaskState::Acting));
        if (close)
            MIRA_CHECK(api.close({Clock::now() + 10ms, {}}).value().state == CloseState::Draining);
        else
            MIRA_CHECK(api.receive(second, wait()).acceptance);
        release.set_value();
        if (!close)
            MIRA_CHECK(until(api, *id, TaskState::Failed));
        MIRA_CHECK(api.close(wait()).value().state == CloseState::Closed);
        MIRA_CHECK(!f.writes && !f.model->invalid);
    }
    return 0;
}

int probe(kairo::Executor &executor, std::string_view mode, const char *root) {
    Files f;
    auto cfg = f.setup(executor, {read_all, replace_file});
    std::filesystem::remove(f.root);
    cfg.data_directory = root;
    cfg.agent_id = *Id128::parse("11111111111111111111111111111111");
    f.model->fixed_profile();
    if (mode == "read")
        f.after_read = [] { std::_Exit(46); };
    if (mode == "commit")
        f.after_commit = [] { std::_Exit(47); };
    auto api = ManagedConversation::open(cfg);
    MIRA_CHECK(api);
    auto id = api.value()->receive(first, wait()).acceptance;
    MIRA_CHECK(id);
    if (mode == "ok") {
        MIRA_CHECK(until(*api.value(), *id, TaskState::Completed));
        MIRA_CHECK(api.value()->close(wait()).value().state == CloseState::Closed);
        MIRA_CHECK(f.writes == 1 && !f.model->invalid);
    } else {
        bool pending = mode == "pending";
        MIRA_CHECK(until(*api.value(), *id, pending ? TaskState::Recovering : TaskState::Failed));
        auto report = api.value()->close(wait()).value();
        MIRA_CHECK(!f.factories && !f.snapshots && !f.writes && !f.model->lookups);
        MIRA_CHECK(report.pending_work == (pending ? 1u : 0u));
        MIRA_CHECK(report.pending_effects.size() == (pending ? 1u : 0u));
        if (pending)
            std::cout << report.pending_effects.front().to_string() << std::endl;
    }
    return 0;
}
} // namespace

int main(int argc, char **argv) {
    kairo::Executor executor;
    kairo::ExecutorConfig config;
    config.min_threads = config.max_threads = 1;
    MIRA_CHECK(executor.initialize(config));
    if (argc == 3)
        MIRA_CHECK(probe(executor, argv[1], argv[2]) == 0);
    else {
        MIRA_CHECK(paths(executor) == 0);
        MIRA_CHECK(interruptions(executor) == 0);
    }
    MIRA_CHECK(executor.shutdown(true) == kairo::ShutdownResult::Completed);
    return 0;
}

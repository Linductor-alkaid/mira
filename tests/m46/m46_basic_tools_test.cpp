#include "m40/host_tool_fixture.hpp"
#include "support/subagent_test_support.hpp"
#include "support/test.hpp"

#include <mira/basic_tools.hpp>

#include <algorithm>
#include <stdexcept>

namespace {
using namespace mira;
using namespace mira::testing;

ModelResponse call(std::string name, const std::string &args, const std::string &id) {
    BuiltinToolSpec spec;
    spec.wire_name = std::move(name);
    return tool_call_response(spec, args, id);
}

ModelResponse write(const std::string &id) {
    return call("write", R"({"path":"f","content":"replacement"})", id);
}

ModelResponse read_file(const std::string &id) { return call("read", R"({"path":"f"})", id); }

Error denied() {
    Error error;
    error.code = ErrorCode::PermissionDenied;
    error.safe_message = "resource unavailable";
    return error;
}

struct Fixture {
    ConversationFixture f;
    OperationContext work = conversation_context();
    std::shared_ptr<SubagentProbe> probe = std::make_shared<SubagentProbe>();
    std::vector<ModelRequest> requests;
    BasicToolOperations ops;
    std::shared_ptr<BuiltinToolRegistry> view = std::make_shared<BuiltinToolRegistry>();
    std::optional<TextSnapshot> file = TextSnapshot{{"object", "v1"}, "abcdef"};
    int snapshots = 0;
    int commits = 0;
    std::function<void()> before_commit;

    explicit Fixture(std::size_t slots = 64) {
        f.profile_->capabilities.limits.max_tools_per_request = slots;
        work.session = f.spec_.session_id;
        work.task = f.spec_.task_id;
        work.task_epoch = f.spec_.task_epoch;
        probe->resolve_tool_names = true;
        f.gateway_->register_provider(std::make_shared<SubagentProbeProvider>(*f.profile_, probe));
        ops.snapshot = [this](std::string_view, const auto &) {
            ++snapshots;
            return file;
        };
        ops.commit = [this](std::string_view, const std::optional<FileRevision> &expected,
                            std::string_view content, const auto &) -> Result<FileRevision> {
            ++commits;
            if (before_commit)
                before_commit();
            if (file ? expected != file->revision : expected.has_value())
                return denied();
            file = TextSnapshot{{"object", "written-" + std::to_string(commits)},
                                std::string(content)};
            return file->revision;
        };
    }

    bool run(std::vector<ModelResponse> script, HistoryTransformer transform = {}) {
        script.push_back(text_response("done"));
        probe->script = std::move(script);
        auto bound = std::move(ops).bind(*view, work);
        if (!bound) {
            std::cerr << bound.error().safe_message << '\n';
            return false;
        }
        auto loop = f.make_loop({});
        loop.set_tool_registry(view);
        loop.set_history_transformer(std::move(transform));
        const auto result = loop.run(f.spec_, work);
        requests = probe->recorded();
        if (!result || result.value().outcome != ConversationOutcome::Answered) {
            std::cerr << (result ? result.value().safe_summary : result.error().safe_message)
                      << '\n';
            return false;
        }
        return requests.size() == probe->script.size();
    }

    const ToolResultPart &receipt(std::string_view id) const {
        for (const auto &item : requests.back().input)
            for (const auto &part : item.content)
                if (const auto *r = std::get_if<ToolResultPart>(&part);
                    r && r->provider_call_id.value == id)
                    return *r;
        throw std::runtime_error("missing native result: " + std::string(id));
    }
};

int direct_commands() {
    Fixture t;
    std::vector<OperationId> ids;
    t.ops.exec = [&](std::string_view command, std::string_view cwd,
                     const OperationContext &context) -> Result<CommandOutput> {
        ids.push_back(context.operation);
        if (cwd != "workspace")
            return denied();
        if (command != "printf private-value > f")
            throw std::runtime_error("secret adapter detail");
        t.file = TextSnapshot{{"object", "command-" + std::to_string(ids.size())}, "private-value"};
        return CommandOutput{0, "done"};
    };
    const auto command = R"({"command":"printf private-value > f","cwd":"workspace"})";
    MIRA_CHECK(
        t.run({call("exec", command, "first"), write("unread"), read_file("read"),
               call("exec", command, "again"), write("stale"),
               call("exec", R"({"command":"printf private-value > f","cwd":"other"})", "other"),
               call("exec", R"({"command":"fail","cwd":"workspace"})", "exception")}));
    MIRA_CHECK(t.requests.front().tools.size() == 5);
    MIRA_CHECK(ids.size() == 4 && ids[0] != ids[1] && ids[0] != t.work.operation);
    MIRA_CHECK(t.snapshots == 3 && t.commits == 0 && t.file->text == "private-value");
    MIRA_CHECK(!t.receipt("first").failed && !t.receipt("again").failed);
    MIRA_CHECK(*t.receipt("first").result.find("output")->as_string() == "done");
    MIRA_CHECK(t.receipt("unread").failed && t.receipt("stale").failed);
    MIRA_CHECK(t.receipt("other").failed && t.receipt("exception").failed);
    MIRA_CHECK(t.receipt("exception").safe_error_summary.find("secret") == std::string::npos);
    EventQuery query;
    query.session_id = t.work.session;
    const auto events = t.f.events_->read(query);
    MIRA_CHECK(events);
    bool redacted = false;
    for (const auto &event : events.value().events) {
        MIRA_CHECK(event.payload.data.find("private-value") == std::string::npos);
        if (event.payload.type == "AssistantSpeech" &&
            event.payload.data.find("[redacted]") != std::string::npos)
            redacted = true;
    }
    MIRA_CHECK(redacted);
    return 0;
}

int independent_capabilities() {
    Fixture t;
    t.ops = {};
    t.ops.exec = [](std::string_view, std::string_view, const auto &) {
        return CommandOutput{7, std::string(8191, 'a') + "中"};
    };
    MIRA_CHECK(t.run({call("exec", R"({"command":"status"})", "a")}));
    const auto &tools = t.requests.front().tools;
    MIRA_CHECK(tools.size() == 1 && tools.front().wire_name == "exec" &&
               tools.front().has_side_effects);
    const auto &result = t.receipt("a").result;
    MIRA_CHECK(result.find("exit_code")->as_integer() == 7);
    MIRA_CHECK(result.find("output")->as_string()->size() == 8191);
    MIRA_CHECK(*result.find("truncated")->as_boolean());
    BuiltinToolRegistry empty;
    MIRA_CHECK(BasicToolOperations{}.bind(empty, t.work) && empty.size() == 0);
    Fixture ro;
    ro.ops.commit = {};
    MIRA_CHECK(ro.run({read_file("r")}));
    MIRA_CHECK(ro.requests[0].tools.size() == 2);
    MIRA_CHECK(std::ranges::none_of(ro.requests[0].tools, &ExposedToolSpec::has_side_effects));
    return 0;
}

int compact_profile() {
    Fixture t(3);
    int calls = 0;
    t.ops.exec = [&](auto, auto, const auto &) {
        ++calls;
        return CommandOutput{0, "ready"};
    };
    MIRA_CHECK(t.run({call("discover_tools", "{}", "browse"),
                      call("load_tools", R"({"names":["exec"]})", "load"),
                      call("exec", R"({"command":"status"})", "cmd")}));
    MIRA_CHECK(t.requests.front().tools.size() == 2);
    MIRA_CHECK(t.receipt("browse").result.find("total")->as_integer() == 5);
    MIRA_CHECK(!t.receipt("load").failed && t.requests[2].tools.size() == 3);
    MIRA_CHECK(t.requests[2].tools.back().wire_name == "exec");
    MIRA_CHECK(!t.receipt("cmd").failed && calls == 1 && t.snapshots == 0);
    return 0;
}

int shared_catalog() {
    Fixture t;
    int external = 0;
    auto module = native_module([&](const auto &, const auto &) -> Result<JsonValue> {
        ++external;
        return JsonValue{JsonValue::Object{{"status", "ready"}}};
    });
    auto catalog = ToolCatalog::create(native_trust(), {module}).value();
    t.view = catalog->view({}, [](auto, auto &, auto *) { return true; }).value();
    t.ops.exec = [](auto, auto, const auto &) { return CommandOutput{0, "ready"}; };
    MIRA_CHECK(t.run({call("exec", R"({"command":"status"})", "cmd"),
                      call("read_status", "{}", "ext"), read_file("r"), write("w")}));
    MIRA_CHECK(t.requests.front().tools.size() == 6 && external == 1 && t.commits == 1);
    MIRA_CHECK(!t.receipt("cmd").failed && !t.receipt("ext").failed && !t.receipt("w").failed);
    return 0;
}

int concise_search() {
    Fixture t;
    t.file->text = std::string(33, 'x') + std::string(8192, 'z');
    MIRA_CHECK(t.run({call("grep", R"({"path":"f","pattern":"x"})", "first"),
                      call("grep", R"({"path":"f","pattern":"x","offset":32})", "last")}));
    const auto &first = t.receipt("first").result;
    const auto &last = t.receipt("last").result;
    MIRA_CHECK(first.find("matches")->as_array()->size() == 32 &&
               first.find("next")->as_integer() == 32);
    MIRA_CHECK(last.find("matches")->as_array()->size() == 1 && !last.find("next"));
    MIRA_CHECK(last.find("matches")->as_array()->front().find("preview")->as_string()->size() ==
               192);
    return 0;
}

int range_coverage() {
    Fixture t;
    auto batch = call("read", R"({"path":"f","offset":2,"limit":1})", "bridge");
    batch.output.push_back(write("same-batch").output.front());
    MIRA_CHECK(t.run({call("grep", R"({"path":"f","pattern":"abc"})", "hits"), write("search"),
                      call("read", R"({"path":"f","offset":3})", "tail"),
                      call("read", R"({"path":"f","limit":2})", "head"), write("gap"),
                      std::move(batch), write("whole"), write("new-version")}));
    MIRA_CHECK(t.receipt("hits").result.find("matches")->as_array()->size() == 1);
    MIRA_CHECK(t.receipt("search").failed && t.receipt("gap").failed &&
               t.receipt("same-batch").failed);
    MIRA_CHECK(!t.receipt("whole").failed && t.receipt("new-version").failed);
    MIRA_CHECK(t.commits == 1 && t.file->text == "replacement");
    return 0;
}

int edits() {
    Fixture t;
    t.file->text = "中abcabc";
    const auto replace = R"({"path":"f","old":"abc","new":"x","all":true})";
    MIRA_CHECK(t.run(
        {call("read", R"({"path":"f","offset":1})", "invalid"),
         call("read", R"({"path":"f","limit":2})", "short"),
         call("read", R"({"path":"f","limit":3})", "partial"), call("edit", replace, "all-partial"),
         call("edit", R"({"path":"f","old":"中","new":"first"})", "local"), write("after-local"),
         read_file("full"), call("edit", R"({"path":"f","old":"abc","new":"x"})", "ambiguous"),
         call("edit", replace, "all")}));
    MIRA_CHECK(t.receipt("invalid").failed && t.receipt("short").failed);
    MIRA_CHECK(t.receipt("partial").result.find("next")->as_integer() == 3);
    MIRA_CHECK(t.receipt("all-partial").failed && !t.receipt("local").failed);
    MIRA_CHECK(t.receipt("after-local").failed && t.receipt("ambiguous").failed);
    MIRA_CHECK(!t.receipt("all").failed && t.commits == 2 && t.file->text == "firstxx");
    return 0;
}

int delivery_and_identity() {
    // A transform cannot replace the most recent receipt. Check the input
    // actually delivered to the model before allowing the overwrite.
    Fixture altered;
    MIRA_CHECK(altered.run({read_file("full"), write("w")}, [](auto history) {
        for (auto &item : history)
            for (auto &part : item.content)
                if (auto *r = std::get_if<ToolResultPart>(&part);
                    r && r->provider_call_id.value == "full")
                    r->result = JsonValue("summary");
        return history;
    }));
    const auto &delivered =
        std::get<ToolResultPart>(altered.requests[1].input.back().content.front());
    MIRA_CHECK(delivered.result.find("text") &&
               *delivered.result.find("text")->as_string() == "abcdef");
    MIRA_CHECK(!altered.receipt("w").failed && altered.commits == 1);
    // Same bytes, different revision: a read in this batch cannot qualify
    // a write until the model receives the new sample on the next turn.
    Fixture repeated;
    repeated.ops.exec = [&](auto, auto, const auto &) {
        repeated.file->revision.version = "v2";
        return CommandOutput{};
    };
    auto batch = read_file("two");
    batch.output.push_back(write("premature").output.front());
    MIRA_CHECK(repeated.run({read_file("one"), call("exec", R"({"command":"touch f"})", "touch"),
                             std::move(batch), write("overwrite")}));
    MIRA_CHECK(repeated.receipt("premature").failed && !repeated.receipt("overwrite").failed &&
               repeated.commits == 1);
    Fixture many;
    auto reads = read_file("first");
    for (int i = 1; i < 20; ++i)
        reads.output.push_back(read_file(std::to_string(i)).output.front());
    MIRA_CHECK(many.run({std::move(reads), write("after-reads")}));
    MIRA_CHECK(!many.receipt("19").failed && !many.receipt("after-reads").failed &&
               many.commits == 1);
    Fixture rebound;
    rebound.ops.snapshot = [&](auto, const auto &) {
        if (++rebound.snapshots == 2)
            rebound.file->revision.object = "different";
        return rebound.file;
    };
    MIRA_CHECK(rebound.run({read_file("original"), write("rebound")}));
    MIRA_CHECK(rebound.receipt("rebound").failed && rebound.commits == 0);
    for (bool create : {false, true}) {
        Fixture race;
        if (create)
            race.file.reset();
        race.before_commit = [&] { race.file = TextSnapshot{{"object", "v2"}, "other writer"}; };
        MIRA_CHECK(race.run({read_file("r"), write("w")}));
        MIRA_CHECK(race.receipt("r").failed == create && race.receipt("w").failed);
        MIRA_CHECK(race.commits == 1 && race.file->text == "other writer");
    }
    Fixture fresh;
    fresh.file.reset();
    MIRA_CHECK(fresh.run({write("create"), write("again")}));
    MIRA_CHECK(!fresh.receipt("create").failed && fresh.receipt("again").failed &&
               fresh.commits == 1);
    return 0;
}

int work_lifetime() {
    Fixture t;
    bool stopped = false;
    t.ops.snapshot = [&](auto, const auto &) {
        stopped = true;
        return std::optional<TextSnapshot>{};
    };
    MIRA_CHECK(std::move(t.ops).bind(*t.view, t.work));
    const auto tools = t.view->exposed_tools();
    const auto found = std::ranges::find(tools, "write", &ExposedToolSpec::wire_name);
    MIRA_CHECK(found != tools.end());
    auto invoke = [&](const OperationContext &context) {
        ToolProposal p;
        p.wire_name = found->wire_name;
        p.tool_id = found->tool_id;
        p.tool_version = found->version;
        p.has_side_effects = true;
        p.operation_id = OperationId::generate();
        p.arguments = parse_json(R"({"path":"f","content":"x"})").value();
        return t.view->execute(p, context);
    };
    auto other = t.work;
    ++other.task_epoch;
    MIRA_CHECK(invoke(other).value().failed);
    other = t.work;
    other.task = TaskId::generate();
    MIRA_CHECK(invoke(other).value().failed);
    other = t.work;
    other.deadline = std::chrono::steady_clock::now();
    MIRA_CHECK(invoke(other).value().failed && !stopped);
    t.work.cancellation_requested = [&] { return stopped; };
    auto cancelled = invoke(t.work);
    MIRA_CHECK(stopped && !cancelled && cancelled.error().code == ErrorCode::Cancelled &&
               t.commits == 0);
    return 0;
}
} // namespace

int main() {
    MIRA_CHECK(direct_commands() == 0);
    MIRA_CHECK(independent_capabilities() == 0);
    MIRA_CHECK(compact_profile() == 0);
    MIRA_CHECK(shared_catalog() == 0);
    MIRA_CHECK(concise_search() == 0);
    MIRA_CHECK(range_coverage() == 0);
    MIRA_CHECK(edits() == 0);
    MIRA_CHECK(delivery_and_identity() == 0);
    MIRA_CHECK(work_lifetime() == 0);
    return 0;
}

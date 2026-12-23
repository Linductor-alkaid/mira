#include <mira/basic_tools.hpp>

#include <algorithm>
#include <mutex>
#include <utility>
#include <vector>

namespace mira {
namespace {

using Ops = BasicToolOperations;

Error failure(std::string message, ErrorCode code = ErrorCode::InvalidArgument) {
    Error error;
    error.domain = "mira.basic_tools";
    error.code = code;
    error.safe_message = std::move(message);
    return error;
}

Result<void> check_stop(const OperationContext &context) {
    if (context.cancelled())
        return failure("operation cancelled", ErrorCode::Cancelled);
    if (context.expired(Timestamp::now()))
        return failure("operation deadline expired", ErrorCode::DeadlineExceeded);
    return {};
}

const std::string &field(const JsonValue &args, std::string_view name) {
    return *args.find(name)->as_string(); // required by the registered schema
}

std::size_t number(const JsonValue &args, std::string_view name, std::size_t fallback) {
    const auto *value = args.find(name);
    return value ? static_cast<std::size_t>(*value->as_integer()) : fallback;
}

struct Range {
    FileRevision revision;
    std::size_t begin;
    std::size_t end;
};

struct PendingRead {
    Range range;
    Sha256Digest digest;
};

// Never retain file content. The sample distinguishes identical slices read at
// different revisions (even when a provider reuses a call id across rounds).
class Observations final {
  public:
    Result<JsonValue> read(const TextSnapshot &file, const JsonValue &args) {
        const auto start = number(args, "offset", 0);
        const auto limit = number(args, "limit", Ops::max_output_bytes);
        if (start > file.text.size() || truncate_utf8(file.text, start).size() != start)
            return failure("offset must be a UTF-8 byte boundary within the file");
        const auto slice = truncate_utf8(std::string_view(file.text).substr(start), limit);
        if (slice.empty() && start != file.text.size())
            return failure("limit is too small for the next character");
        const auto end = start + slice.size();
        const std::lock_guard lock(mutex_);
        if (pending_.size() >= kDefaultToolBridgeLimits.max_calls_per_response)
            return failure("too many undelivered reads", ErrorCode::ResourceExhausted);
        JsonValue result{JsonValue::Object{{"sample", ++sample_},
                                           {"text", std::string(slice)},
                                           {"offset", start},
                                           {"next", end},
                                           {"size", file.text.size()}}};
        pending_.push_back({{file.revision, start, end}, canonical_json_digest(result)});
        return result;
    }

    void acknowledge(const std::vector<ModelInputItem> &input, ToolId read_id) {
        const std::lock_guard lock(mutex_);
        // New results are normally at the tail. Don't rehash a long history
        // of older reads once this round's samples have been accounted for.
        for (auto it = input.rbegin(); it != input.rend() && !pending_.empty(); ++it) {
            const auto &item = *it;
            if (item.provenance.source != "mira.tool-result.v1")
                continue;
            for (const auto &part : item.content) {
                const auto *result = std::get_if<ToolResultPart>(&part);
                if (!result || result->tool_id != read_id || result->failed ||
                    result->large_payload)
                    continue;
                const auto found = std::ranges::find(
                    pending_, canonical_json_digest(result->result), &PendingRead::digest);
                if (found != pending_.end()) {
                    merge(std::move(found->range));
                    pending_.erase(found);
                }
            }
        }
        pending_.clear(); // omitted or changed by a history transform: require a fresh read
    }

    bool covers(const FileRevision &revision, std::size_t begin, std::size_t end) const {
        const std::lock_guard lock(mutex_);
        return std::ranges::any_of(seen_, [&](const Range &r) {
            return r.revision == revision && r.begin <= begin && end <= r.end;
        });
    }

  private:
    void merge(Range next) {
        std::erase_if(seen_, [&](const Range &r) {
            if (r.revision != next.revision || r.end < next.begin || next.end < r.begin)
                return false;
            next.begin = std::min(next.begin, r.begin);
            next.end = std::max(next.end, r.end);
            return true;
        });
        // A long-running work can always read again after eviction.
        if (seen_.size() == 256)
            seen_.erase(seen_.begin());
        seen_.push_back(std::move(next));
    }

    mutable std::mutex mutex_;
    std::size_t sample_ = 0;
    std::vector<PendingRead> pending_;
    std::vector<Range> seen_;
};

Result<JsonValue> grep(const std::string &text, const JsonValue &args) {
    const auto &pattern = field(args, "pattern");
    const auto start = number(args, "offset", 0);
    if (start > text.size() || truncate_utf8(text, start).size() != start)
        return failure("offset must be a UTF-8 byte boundary within the file");
    JsonValue::Array hits;
    auto pos = text.find(pattern, start);
    while (pos != std::string::npos && hits.size() < 32) {
        const auto preview = truncate_utf8(std::string_view(text).substr(pos), 192);
        const auto line = preview.substr(0, preview.find('\n'));
        hits.emplace_back(JsonValue::Object{{"offset", pos}, {"preview", std::string(line)}});
        pos = text.find(pattern, pos + pattern.size());
    }
    JsonValue::Object result{{"matches", std::move(hits)}};
    if (pos != std::string::npos)
        result.emplace_back("next", pos);
    return JsonValue{std::move(result)};
}

Result<std::string> edit(const TextSnapshot &file, const JsonValue &args,
                         const Observations &observations, const OperationContext &context) {
    const auto &before = field(args, "old");
    const auto &after = field(args, "new");
    const bool all = args.find("all") && *args.find("all")->as_boolean();
    const auto &text = file.text;
    auto pos = text.find(before);
    if (pos == std::string::npos || before == after)
        return failure("no matching change");
    if (!all && text.find(before, pos + 1) != std::string::npos)
        return failure("edit needs a unique match or all=true");
    if (!observations.covers(file.revision, all ? 0 : pos, all ? text.size() : pos + before.size()))
        return failure("read the current edit range first", ErrorCode::StaleObservation);
    std::string changed;
    std::size_t cursor = 0;
    do {
        if (auto ok = check_stop(context); !ok)
            return ok.error();
        if (changed.size() + (pos - cursor) + after.size() > Ops::max_snapshot_bytes)
            return failure("edited text exceeds file limit");
        changed.append(text, cursor, pos - cursor).append(after);
        cursor = pos + before.size();
        pos = text.find(before, cursor);
    } while (pos != std::string::npos);
    if (changed.size() + (text.size() - cursor) > Ops::max_snapshot_bytes)
        return failure("edited text exceeds file limit");
    changed.append(text, cursor);
    return changed;
}

struct Work {
    SessionId session;
    TaskId task;
    std::uint64_t epoch;
    Ops operations;
    Observations observations;

    Work(const OperationContext &context, Ops ops)
        : session(context.session), task(context.task), epoch(context.task_epoch),
          operations(std::move(ops)) {}

    bool matches(const OperationContext &context) const {
        return session == context.session && task == context.task && epoch == context.task_epoch;
    }

    Result<JsonValue> call(std::string_view name, const JsonValue &args,
                           const OperationContext &context) {
        if (!matches(context))
            return failure("tool belongs to different work", ErrorCode::PermissionDenied);
        if (auto ok = check_stop(context); !ok)
            return ok.error();
        if (name == "exec") {
            const auto &command = field(args, "command");
            const auto cwd =
                args.find("cwd") ? std::string_view(field(args, "cwd")) : std::string_view{};
            if (command.find('\0') != std::string_view::npos ||
                cwd.find('\0') != std::string_view::npos)
                return failure("invalid command or directory");
            auto run = operations.exec(command, cwd, context);
            if (!run)
                return run.error();
            const auto &out = run.value();
            const auto output = truncate_utf8(out.output, Ops::max_output_bytes);
            return JsonValue{JsonValue::Object{
                {"exit_code", out.exit_code},
                {"output", std::string(output)},
                {"truncated", out.truncated || output.size() != out.output.size()}}};
        }
        const auto &path = field(args, "path");
        if (path.find('\0') != std::string_view::npos)
            return failure("invalid path");
        auto fetched = operations.snapshot({name, path, canonical_json_digest(args)}, context);
        if (!fetched)
            return fetched.error();
        if (auto ok = check_stop(context); !ok)
            return ok.error();
        const auto &file = fetched.value();
        if (file && (file->text.size() > Ops::max_snapshot_bytes || file->revision.object.empty() ||
                     file->revision.version.empty()))
            return failure("invalid or oversized file snapshot", ErrorCode::InvalidObservation);
        if (!file && name != "write")
            return failure("file not found", ErrorCode::NotFound);
        if (name == "read")
            return observations.read(*file, args);
        if (name == "grep")
            return grep(file->text, args);

        std::optional<FileRevision> expected;
        if (file)
            expected = file->revision;
        std::string content;
        if (name == "edit") {
            auto result = edit(*file, args, observations, context);
            if (!result)
                return result.error();
            content = std::move(result).value();
        } else {
            if (file && !observations.covers(file->revision, 0, file->text.size()))
                return failure("read the complete current file first", ErrorCode::StaleObservation);
            content = field(args, "content");
            if (file && file->text == content)
                return JsonValue{JsonValue::Object{{"changed", false}}};
        }
        if (auto ok = check_stop(context); !ok)
            return ok.error();
        auto committed = operations.commit(path, expected, content, context);
        if (!committed)
            return committed.error();
        const auto &revision = committed.value();
        if (revision.object.empty() || revision.version.empty() || revision == expected)
            return failure("commit returned no new revision", ErrorCode::ExecutionUncertain);
        return JsonValue{JsonValue::Object{{"changed", true}, {"size", content.size()}}};
    }
};

struct Definition {
    const char *name;
    const char *description;
    bool effect;
    const char *schema;
};

constexpr Definition definitions[] = {
    {"exec", "Run a command directly in optional cwd. Returns exit_code and bounded output.", true,
     R"({"type":"object","properties":{"command":{"type":"string","minLength":1},"cwd":{"type":"string"}},"required":["command"],"additionalProperties":false})"},
    {"read", "Read UTF-8 text at byte offset (default 0); continue at next until size.", false,
     R"({"type":"object","properties":{"path":{"type":"string","minLength":1},"offset":{"type":"integer","minimum":0,"maximum":1048576},"limit":{"type":"integer","minimum":1,"maximum":8192}},"required":["path"],"additionalProperties":false})"},
    {"grep", "Find literal text in one file. Returns byte offsets and previews; resume at next.",
     false,
     R"({"type":"object","properties":{"path":{"type":"string","minLength":1},"pattern":{"type":"string","minLength":1},"offset":{"type":"integer","minimum":0,"maximum":1048576}},"required":["path","pattern"],"additionalProperties":false})"},
    {"edit", "Replace a unique literal in a previously read range; all=true requires a full read.",
     true,
     R"({"type":"object","properties":{"path":{"type":"string","minLength":1},"old":{"type":"string","minLength":1},"new":{"type":"string"},"all":{"type":"boolean"}},"required":["path","old","new"],"additionalProperties":false})"},
    {"write", "Create a file or replace one after reading its complete current contents.", true,
     R"({"type":"object","properties":{"path":{"type":"string","minLength":1},"content":{"type":"string","maxLength":1048576}},"required":["path","content"],"additionalProperties":false})"},
};

} // namespace

bool is_runtime_tool(std::string_view name) noexcept {
    return name == "send_message" ||
           std::ranges::any_of(definitions,
                               [name](const Definition &def) { return name == def.name; });
}

Result<void> BasicToolOperations::bind(BuiltinToolRegistry &view,
                                       const OperationContext &context) && {
    if (context.task.is_nil() || context.session.is_nil())
        return failure("basic tools require a work identity");
    auto work = std::make_shared<Work>(context, std::move(*this));
    for (const auto &def : definitions) {
        const std::string_view name = def.name;
        const auto &ops = work->operations;
        if (name == "exec" ? !ops.exec : (!ops.snapshot || (def.effect && !ops.commit)))
            continue;
        BuiltinToolSpec spec;
        spec.wire_name = name;
        spec.description = def.description;
        spec.has_side_effects = def.effect;
        spec.parameters_schema = JsonSchema{parse_json(def.schema).value()};
        const auto id = spec.tool_id;
        auto added = view.register_tool(std::move(spec),
                                        [work, name](const auto &args, const auto &current) {
                                            return work->call(name, args, current);
                                        });
        if (!added)
            return added.error();
        if (name == "read") {
            view.acknowledge_reads_ = [work, id](const auto &input, const auto &current) {
                if (work->matches(current))
                    work->observations.acknowledge(input, id);
            };
        }
    }
    return {};
}

} // namespace mira

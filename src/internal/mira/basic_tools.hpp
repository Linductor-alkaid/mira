#pragma once

#include <mira/tool_executor.hpp>

#include <optional>
#include <string_view>

namespace mira {

[[nodiscard]] bool is_runtime_tool(std::string_view name) noexcept;

struct FileProbe final {
    std::string_view tool;
    std::string_view path;
    Sha256Digest arguments;
};

struct CommandOutput final {
    int exit_code = 0;
    std::string output;
    bool truncated = false;
};

// One fresh binding per working authority. Supply only available operations.
// Adapters recheck current resource access at handoff, honor cancellation and
// deadline, return UTF-8 and enforce the bounds while collecting data. No
// detached work or blocking process management on the calling loop worker.
struct BasicToolOperations final {
    static constexpr std::size_t max_snapshot_bytes = 1024 * 1024;
    static constexpr std::size_t max_output_bytes = 8192;

    std::function<Result<CommandOutput>(std::string_view command, std::string_view cwd,
                                        const OperationContext &)>
        exec;
    // nullopt means positively absent, never a read error.
    std::function<Result<std::optional<TextSnapshot>>(const FileProbe &, const OperationContext &)>
        snapshot;
    // Compare both identity and version atomically with replacement. An absent
    // expectation is create-only. Return the resulting revision on success.
    std::function<Result<FileRevision>(std::string_view path,
                                       const std::optional<FileRevision> &expected,
                                       std::string_view content, const OperationContext &)>
        commit;

    // Add to the same unpublished task view as catalog tools. Discard the
    // view on error; publish it to the loop only after assembly succeeds.
    [[nodiscard]] Result<void> bind(BuiltinToolRegistry &view, const OperationContext &work) &&;
};

} // namespace mira

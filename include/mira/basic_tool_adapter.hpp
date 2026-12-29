#pragma once
#include <mira/environment.hpp>
#include <string_view>
namespace mira {
// Platform facts, not model-supplied path aliases. A revision must never be reused
// for different contents, including changes made outside the file tools.
struct FileRevision final {
    std::string object;
    std::string version;
    bool operator==(const FileRevision &) const = default;
};

struct TextSnapshot final {
    FileRevision revision;
    std::string text;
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
struct BasicToolAdapter {
    static constexpr std::size_t max_snapshot_bytes = 1024 * 1024;
    static constexpr std::size_t max_output_bytes = 8192;

    std::function<Result<CommandOutput>(std::string_view command, std::string_view cwd,
                                        const OperationContext &)>
        exec;
    // nullopt means positively absent, never a read error.
    std::function<Result<std::optional<TextSnapshot>>(std::string_view path,
                                                      const OperationContext &)>
        snapshot;
    // Compare both identity and version atomically with replacement. An absent
    // expectation is create-only. Return the resulting revision on success.
    std::function<Result<FileRevision>(std::string_view path,
                                       const std::optional<FileRevision> &expected,
                                       std::string_view content, const OperationContext &)>
        commit;
};
} // namespace mira

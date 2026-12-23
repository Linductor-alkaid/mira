#pragma once

#include <mira/digest.hpp>
#include <mira/environment.hpp>
#include <mira/provider.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace kairo {
class Executor;
}

namespace mira {

// Opaque authenticated endpoint, never a display name, credential or session ID.
struct HostRoute final {
    std::string source;
    std::string channel;
    std::string destination;
    friend bool operator==(const HostRoute &, const HostRoute &) = default;
};

struct InputReference final {
    HostRoute route;
    std::string input_id;
};

struct InboundMessage final {
    InputReference input;
    std::string text;
    std::optional<InputReference> refers_to;
};

// Stopping the wait does not withdraw an accepted input or cancel a task.
struct HostWait final {
    std::chrono::steady_clock::time_point deadline;
    std::function<bool()> stop_requested;
};

enum class IntakeState { Unknown, Accepted, Rejected, WriteUncertain };
struct IntakeReceipt final {
    InputReference input;
    IntakeState state = IntakeState::Unknown;
    // Stable for identical redelivery; never an operation or task ID.
    std::optional<Id128> acceptance;
    std::optional<Error> reason;
};

// Infer permits submitting this route's text to the configured model source.
// ReconcileModel permits only checking a prior model attempt without its text.
// Authorize explicitly, not by a default-allow branch. Calls may be concurrent.
enum class HostAccess {
    Unknown,
    Receive,
    // Availability of this outbound endpoint; never an instruction to reply.
    Send,
    Inspect,
    Control,
    DefineWorkflow,
    // Start this turn. External context spans all endpoints of this Mira.
    Infer,
    ReconcileModel,
    // Each grant covers both the platform operation and feedback to this model.
    ExecuteCommand,
    ReadFile,
    CommitFile,
    // With Infer, allow comparing originals on this exact route and reviewing
    // proposed changes in separate, tool-free model requests.
    CompareInputs,
    // Check one previous delivery without granting a new send.
    ReconcileDelivery
};
enum class DeliveryState { Unknown, NotSent, Delivered, Uncertain };

// A trusted platform adapter takes responsibility synchronously. All views
// expire on return. A receipt confirms process exit, not the intended effect.
struct CommandRequest final {
    std::string_view command;
    std::string_view cwd;
};
template <class Request> class PlatformOffer {
  public:
    virtual ~PlatformOffer() = default;
    [[nodiscard]] virtual const Request *take() = 0;
};
// Take synchronously at irrevocable handoff; the request expires on return.
// Respect cancellation and deadlines. Persist the opaque binding with the
// operation; lookup must return the recorded evidence, never send again.
struct DeliveryRequest final {
    std::string_view text;
    Sha256Digest binding;
};
using DeliveryOffer = PlatformOffer<DeliveryRequest>;
struct DeliveryReceipt final {
    OperationId operation{};
    Sha256Digest binding{};
    DeliveryState state = DeliveryState::Unknown;
};
struct HostChannel final {
    std::function<bool(const HostRoute &, HostAccess)> authorized;
    std::function<DeliveryReceipt(const HostRoute &, DeliveryOffer &, const OperationContext &)>
        send;
    std::function<DeliveryReceipt(const HostRoute &, OperationId, const HostWait &)> lookup;
};

using CommandOffer = PlatformOffer<CommandRequest>;
struct CommandExit final {
    OperationId operation;
    int exit_code;
    std::string output; // at most 8192 UTF-8 bytes
    bool truncated = false;
};

// A snapshot is read-only and consistent. Absence is never a read failure.
struct SnapshotRequest final {
    std::string_view path;
};
using SnapshotOffer = PlatformOffer<SnapshotRequest>;
struct SnapshotReceipt final {
    OperationId operation;
    std::optional<TextSnapshot> file; // absent, or at most 1 MiB UTF-8
};

// Compare identity and version atomically, or create only if still absent.
struct FileCommitRequest final {
    std::string_view path;
    std::optional<FileRevision> expected;
    std::string_view content;
};
using FileCommitOffer = PlatformOffer<FileCommitRequest>;
struct FileCommitReceipt final {
    OperationId operation;
    std::optional<FileRevision> revision; // nullopt ONLY for a confirmed no-write conflict
};

struct OutboundMessage final {
    HostRoute target;
    std::string text;
};

// Trusted host definitions, not third-party tool declarations. The current
// service supports text delivery. Map validated arguments synchronously and
// without effects; only HostChannel::send may take the prepared message.
struct HostTool final {
    std::string name;
    std::string description;
    JsonSchema parameters;
    std::function<Result<OutboundMessage>(const JsonValue &)> prepare_delivery;
};

// Only confirmed replies require an experience. Recorded does not imply scoring.
enum class ReplyMemoryState { None, Pending, Recorded };

// Completed settles this input. Only a matching delivery receipt proves a send.
// Recovering requires reconciliation; querying never causes another dispatch.
struct WorkView final {
    Id128 work;
    std::uint64_t generation = 0;
    TaskState state{};
    std::string visible_result;
    // A newer input still constrains this work in its authenticated scope. Not a
    // cancellation, a disclosure of the new message, or permission to act.
    bool held_by_newer_input = false;
    // Absent without a delivery attempt, including internal text completions.
    std::optional<DeliveryState> delivery{};
    ReplyMemoryState reply_memory = ReplyMemoryState::None;
    // Diagnostic for a known failed write during this open, never a resend request.
    std::optional<ErrorCode> reply_memory_error{};
};
struct HistoryPage final {
    std::vector<std::string> entries;
    std::optional<std::string> next_cursor;
};

struct ServiceConfig final {
    kairo::Executor &executor;
    std::filesystem::path data_directory;
    Id128 agent_id;
    std::vector<HostRoute> routes;
    HostChannel channel;
    std::shared_ptr<IEnvironment> environment;
    // Bounded factory, called on a Kairo worker (also during startup recovery).
    // The provider must honor OperationContext cancellation and deadlines.
    std::function<Result<std::shared_ptr<IModelProvider>>()> create_model;
    // Optional environment tools. Send availability never creates a tool.
    // Providing tools requires both channel.send and channel.lookup.
    std::vector<HostTool> tools;
    std::uint64_t memory_bytes = 0;
    // Unsettled inputs, not retained originals. A delivered reply holds its
    // slot until the corresponding experience has been committed.
    std::size_t pending_inputs = 0;
    // A wake-up hint only, never proof of receipt or delivery.
    std::function<void()> changed;
    // Supply only for a trusted, bounded platform. Recheck actual resources,
    // respect cancellation/deadline and never execute without a successful take.
    std::function<Result<CommandExit>(const HostRoute &, CommandOffer &, const OperationContext &)>
        execute_command{};
    // Same synchronous take, lifetime and cancellation contract as commands.
    std::function<Result<SnapshotReceipt>(const HostRoute &, SnapshotOffer &,
                                          const OperationContext &)>
        snapshot_file{};
    std::function<Result<FileCommitReceipt>(const HostRoute &, FileCommitOffer &,
                                            const OperationContext &)>
        commit_file{};
};

enum class ControlKind { Unknown, CancelWork, TakeOver, Release };
struct HostControl final {
    OperationId request;
    ControlKind kind = ControlKind::Unknown;
    Id128 work;
    std::string resource;
    std::uint64_t generation = 0;
};
enum class ControlState { Unknown, Rejected, Draining, Applied, Unchanged, Failed, Uncertain };
struct ControlReceipt final {
    OperationId request;
    ControlState state = ControlState::Unknown;
    std::optional<Error> reason;
};
enum class CloseState { Unknown, Draining, Closed, ClosedWithPendingEffects };
struct CloseReport final {
    CloseState state = CloseState::Unknown;
    std::size_t pending_work = 0;
    std::vector<OperationId> pending_effects;
};

// Sole owner-created persistent service. Restricted B03 builds support durable
// intake, inspection and authorized replies. Acceptance is not delivery.
class ManagedConversation {
  public:
    ManagedConversation(const ManagedConversation &) = delete;
    ManagedConversation &operator=(const ManagedConversation &) = delete;
    virtual ~ManagedConversation() = default;
    [[nodiscard]] static Result<std::unique_ptr<ManagedConversation>> open(ServiceConfig config);
    [[nodiscard]] virtual IntakeReceipt receive(const InboundMessage &, const HostWait &) = 0;
    [[nodiscard]] virtual Result<IntakeReceipt> inspect(const InputReference &,
                                                        const HostWait &) const = 0;
    [[nodiscard]] virtual Result<std::vector<WorkView>>
    progress(const HostRoute &, Id128 acceptance, const HostWait &) const = 0;
    [[nodiscard]] virtual Result<HistoryPage> history(const HostRoute &, std::string_view cursor,
                                                      const HostWait &) const = 0;
    [[nodiscard]] virtual ControlReceipt control(const HostRoute &, const HostControl &,
                                                 const HostWait &) = 0;
    [[nodiscard]] virtual Result<ControlReceipt> inspect_control(const HostRoute &, OperationId,
                                                                 const HostWait &) const = 0;
    // Versioned definition only. This does not execute a workflow or choose a task mode.
    [[nodiscard]] virtual Result<WorkflowId>
    define_workflow(const HostRoute &, const JsonValue &definition, const HostWait &) = 0;
    [[nodiscard]] virtual Result<CloseReport> close(const HostWait &) = 0;

  private:
    class Service;
    ManagedConversation() = default;
};

} // namespace mira

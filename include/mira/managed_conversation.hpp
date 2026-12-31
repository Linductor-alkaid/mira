#pragma once

#include <mira/basic_tool_adapter.hpp>
#include <mira/provider.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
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

enum class HostAccess { Unknown, Receive, Send, Inspect, DefineWorkflow };
enum class DeliveryState { Unknown, NotSent, Delivered, Uncertain };

// Revalidate permission at handoff. A lookup must not send again.
// Call once, synchronously at irrevocable acceptance. False means do not send.
using PublicationHandoff = std::function<bool()>;
struct HostChannel final {
    std::function<bool(const HostRoute &, HostAccess)> authorized;
    std::function<DeliveryState(const HostRoute &, std::string_view, const OperationContext &,
                                const PublicationHandoff &)>
        send;
    std::function<DeliveryState(const HostRoute &, OperationId, const HostWait &)> lookup;
};

// Trusted local capabilities only. Social publication uses HostChannel.
struct HostTool final {
    std::string name;
    std::string description;
    JsonSchema parameters;
    std::function<Result<JsonValue>(const JsonValue &, const OperationContext &)> invoke;
    bool has_side_effects = true;
};

struct WorkView final {
    Id128 work;
    std::uint64_t generation = 0;
    TaskState state{};
    std::string visible_result;
};
struct HistoryPage final {
    std::vector<std::string> entries;
    std::optional<std::string> next_cursor;
};

// Stable host key for selection across restarts. The description is model-visible;
// provider credentials and endpoints stay inside the factory.
struct ModelEntry final {
    std::string key;
    std::string description;
    std::function<Result<std::shared_ptr<IModelProvider>>()> create;
};

struct AgentModelConfig final {
    std::string initial;
    bool autonomous_selection = false;
    // Additional keys. The initial key is always available.
    std::vector<std::string> candidates{};
};

// UTC coverage is [valid_from, valid_until). Each new offset applies from `at`.
struct TimeZoneSnapshot final {
    using Instant = std::chrono::sys_time<std::chrono::milliseconds>;
    struct Transition final {
        Instant at{};
        std::chrono::minutes offset{};
    };
    std::string rules_version;
    Instant valid_from{};
    Instant valid_until{};
    std::chrono::minutes initial_offset{};
    std::vector<Transition> transitions{};
};

struct ServiceConfig final {
    kairo::Executor &executor;
    std::filesystem::path data_directory;
    Id128 agent_id;
    std::vector<HostRoute> routes;
    HostChannel channel;
    std::shared_ptr<IEnvironment> environment;
    // First call per entry fixes its profile. Later calls may overlap; return fresh providers.
    std::vector<ModelEntry> models;
    AgentModelConfig outward, decision, task, memory;
    std::vector<HostTool> tools;
    std::uint64_t memory_bytes = 0;
    // A wake-up hint only, never proof of receipt or delivery.
    std::function<void()> changed;
    BasicToolAdapter basic_tools{};
    // Both positive to record settled prefixes by age as well as by context length.
    std::chrono::milliseconds memory_time_window{};
    std::chrono::milliseconds memory_time_scan_interval{};
    // The managed service owns one Executor-backed retention pass. A zero value
    // disables only the periodic trigger (explicit sweeps remain available).
    std::chrono::milliseconds memory_retention_scan_interval{std::chrono::hours(1)};
    // Originals of accepted messages that were not selected into active memory
    // are retained for this long after their accepted event. Pending work and
    // active provenance override this age.
    std::chrono::milliseconds unrecorded_input_retention{std::chrono::hours(24 * 30)};
    // Named offset rules for new and exhausted local schedules. Mira owns scheduling.
    std::map<std::string, TimeZoneSnapshot> time_zones{};
};

enum class CloseState { Unknown, Draining, Closed, ClosedWithPendingEffects };
struct CloseReport final {
    CloseState state = CloseState::Unknown;
    std::size_t pending_work = 0;
    std::vector<OperationId> pending_effects;
};

// Sole persistent service. Close from the external owner before Executor shutdown.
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
    // Versioned definition only. This does not execute a workflow or choose a task mode.
    [[nodiscard]] virtual Result<WorkflowId>
    define_workflow(const HostRoute &, const JsonValue &definition, const HostWait &) = 0;
    [[nodiscard]] virtual Result<CloseReport> close(const HostWait &) = 0;

  private:
    class Service;
    ManagedConversation() = default;
};

} // namespace mira

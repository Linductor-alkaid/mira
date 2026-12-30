#pragma once

#include <mira/core_contracts.hpp>
#include <mira/digest.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace mira {

using SessionSequence = std::uint64_t;
using TaskSequence = std::uint64_t;
using ControlSequence = std::uint64_t;
using DurableSequence = std::uint64_t;

enum class Durability : std::uint8_t { Buffered, ProcessCrash, PowerLoss };
enum class EventClass : std::uint8_t { Critical, State, Diagnostic };

[[nodiscard]] Result<EventClass> parse_event_class(std::uint8_t value);

struct EventPayload final {
    std::string type;
    std::string data;
    EventClass classification = EventClass::State;
};

enum class EventTimestampOrigin : std::uint8_t {
    AppendProcess,     // Both clocks captured by append in this process.
    PersistedWall,     // Exact stored wall; monotonic is unavailable after recovery.
    UnavailableLegacy, // Old file record never stored time; timestamp is default-valued.
};

struct EventEnvelope final {
    EventId event_id;
    RuntimeId runtime_id;
    SessionId session_id;
    std::optional<TaskId> task_id;
    SessionSequence session_sequence = 0;
    std::optional<TaskSequence> task_sequence;
    ControlSequence cause_control_sequence = 0;
    Timestamp timestamp;
    SchemaVersion schema_version;
    EventPayload payload;
    Sha256Digest integrity;
    EventTimestampOrigin timestamp_origin = EventTimestampOrigin::AppendProcess;
};

struct AppendRequest final {
    EventId event_id;
    RuntimeId runtime_id;
    SessionId session_id;
    std::optional<TaskId> task_id;
    EventPayload payload;
    ControlSequence cause = 0;
    Durability required = Durability::ProcessCrash;
};

struct AppendReceipt final {
    EventId event_id;
    SessionSequence session_sequence = 0;
    std::optional<TaskSequence> task_sequence;
    DurableSequence durable_watermark = 0;
    Durability achieved = Durability::Buffered;
};

struct EventQuery final {
    SessionId session_id;
    std::optional<SessionSequence> after_sequence;
    std::size_t limit = 1024;
};

struct EventPage final {
    std::vector<EventEnvelope> events;
    bool has_more = false;
};

// The caller authorizes the exact session before reading. Sequence bounds
// apply to that session even when filtering by task, type, or wall time.
struct EventSliceQuery final {
    static constexpr std::size_t max_byte_limit = 64 * 1024 * 1024;
    SessionId session_id;
    std::optional<TaskId> task_id;
    std::optional<std::string> event_type;
    std::optional<std::string> excluded_type_prefix;
    std::optional<WallTimePoint> recorded_from;   // Inclusive.
    std::optional<WallTimePoint> recorded_before; // Exclusive.
    SessionSequence after_sequence = 0;
    std::optional<SessionSequence> through_sequence;
    std::size_t limit = 128;
    std::size_t scan_limit = 1024;
    std::size_t byte_limit = 1024 * 1024; // Payload type and data bytes.
};

struct EventSlicePage final {
    std::vector<EventEnvelope> events;
    SessionSequence snapshot_through = 0;
    SessionSequence scanned_through = 0;
    // There are more candidates to examine, even if this page is empty.
    bool has_more = false;
};

struct EventSourceSession final {
    RuntimeId runtime;
    SessionId session;
    friend constexpr auto operator<=>(const EventSourceSession &,
                                      const EventSourceSession &) = default;
};

// Trusted host catalog. Authorize each source session before reading its events.
struct EventSourceQuery final {
    std::string event_type;
    std::optional<RuntimeId> runtime = {};
    std::optional<EventSourceSession> after = {};
    std::size_t limit = 32; // 1 to 128.
};

struct EventSourcePage final {
    std::vector<EventSourceSession> sources;
    bool has_more = false; // Continue after the last returned source.
};

enum class RecoveryStatus : std::uint8_t { Clean, TailTruncated, ReadOnlyDiagnostic, DataLoss };

struct StoreRecoveryReport final {
    RecoveryStatus status = RecoveryStatus::Clean;
    std::size_t events_recovered = 0;
    std::size_t bytes_discarded = 0;
    std::string diagnostic;
};

struct RecoveryOptions final {
    bool repair_uncommitted_tail = true;
};

class IEventStore {
  public:
    virtual ~IEventStore() = default;
    virtual Result<AppendReceipt> append(const AppendRequest &) = 0;
    virtual Result<std::vector<AppendReceipt>> append_batch(std::span<const AppendRequest>) = 0;
    virtual Result<EventPage> read(const EventQuery &) const = 0;
    // Removes only the opaque payload bytes for the selected events while
    // retaining event identity, ordering, and routing metadata. The operation
    // is idempotent; an empty or already-redacted payload is not counted.
    // Stores that cannot rewrite their durable representation report
    // UnsupportedCapability instead of pretending the source was erased.
    virtual Result<std::size_t> erase_payloads(std::span<const EventId>);
    // Optional indexed read. Older adapters report UnsupportedCapability.
    virtual Result<EventSlicePage> read_slice(const EventSliceQuery &) const;
    virtual Result<EventSourcePage> read_sources(const EventSourceQuery &) const;
    virtual Result<StoreRecoveryReport> recover(const RecoveryOptions &) = 0;
    virtual Result<void> flush(Durability) = 0;
};

class MemoryEventStore final : public IEventStore {
  public:
    explicit MemoryEventStore(std::size_t max_events = 100'000);
    ~MemoryEventStore() override;
    MemoryEventStore(const MemoryEventStore &) = delete;
    MemoryEventStore &operator=(const MemoryEventStore &) = delete;

    Result<AppendReceipt> append(const AppendRequest &) override;
    Result<std::vector<AppendReceipt>> append_batch(std::span<const AppendRequest>) override;
    Result<EventPage> read(const EventQuery &) const override;
    Result<std::size_t> erase_payloads(std::span<const EventId>) override;
    Result<EventSlicePage> read_slice(const EventSliceQuery &) const override;
    Result<EventSourcePage> read_sources(const EventSourceQuery &) const override;
    Result<StoreRecoveryReport> recover(const RecoveryOptions &) override;
    Result<void> flush(Durability) override;
    [[nodiscard]] std::size_t size() const noexcept;
    [[nodiscard]] std::optional<EventEnvelope> find(EventId) const;

  private:
    friend class FileEventStore;
    [[nodiscard]] std::vector<EventEnvelope> snapshot() const;
    Result<std::size_t> redact_payloads(std::span<const EventId>);
    Result<AppendReceipt> append_stamped(const AppendRequest &, Timestamp, EventTimestampOrigin);
    class Impl;
    std::unique_ptr<Impl> impl_;
};

class FileEventStore final : public IEventStore {
  public:
    // For an exclusively owned log, zero leaves the file-length cap disabled.
    FileEventStore(std::filesystem::path root, std::size_t max_events = 100'000,
                   std::uint64_t max_log_bytes = 0);
    ~FileEventStore() override;
    FileEventStore(const FileEventStore &) = delete;
    FileEventStore &operator=(const FileEventStore &) = delete;

    Result<AppendReceipt> append(const AppendRequest &) override;
    Result<std::vector<AppendReceipt>> append_batch(std::span<const AppendRequest>) override;
    Result<EventPage> read(const EventQuery &) const override;
    Result<std::size_t> erase_payloads(std::span<const EventId>) override;
    Result<EventSlicePage> read_slice(const EventSliceQuery &) const override;
    Result<EventSourcePage> read_sources(const EventSourceQuery &) const override;
    Result<StoreRecoveryReport> recover(const RecoveryOptions &) override;
    Result<void> flush(Durability) override;
    [[nodiscard]] const std::filesystem::path &root() const noexcept;
    [[nodiscard]] Result<std::optional<EventEnvelope>> find(EventId) const;
    [[nodiscard]] bool read_only() const noexcept;
    [[nodiscard]] Result<std::uint64_t> log_bytes() const;

  private:
    Result<void> ensure_loaded() const;
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace mira

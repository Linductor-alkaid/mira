#pragma once

#include <mira/memory_agent.hpp>
#include <mira/runtime.hpp>
#include <mira/tool_executor.hpp>
#include <mira/verified_fact.hpp>

#include <chrono>
#include <filesystem>
#include <limits>

namespace memory_chat_file {
using namespace mira;

inline constexpr auto kKey = "file.size_bytes.observed";
inline constexpr auto kVerifier = "host.regular-file-size.v1";

inline Error file_error(ErrorCode code, const char *message) {
    Error error;
    error.domain = "mira.memory-chat.file";
    error.code = code;
    error.safe_message = message;
    return error;
}

// This CLI settles or shuts down the task after draining the loop future.
// The caller's serial ownership pins the frame until publication completes.
class FileObservationLease final : public IVerifiedFactLease {
  public:
    FileObservationLease(const MiraRuntime &runtime, const TaskSnapshot &task, MemoryScope scope,
                         std::int64_t bytes)
        : runtime_(runtime), task_(task), scope_(std::move(scope)), bytes_(bytes) {}

    Result<void> validate(const PublishedTaskFact &fact, const EventEnvelope &evidence,
                          const OperationContext &) override {
        const auto session = runtime_.session_snapshot(task_.session_id);
        const auto task = runtime_.task_snapshot(task_.id);
        if (!session || session.value().state != SessionState::Autonomous || !task ||
            task.value().epoch != task_.epoch || is_terminal(task.value().state) ||
            task.value().state == TaskState::Paused ||
            task.value().environment_epoch != task_.environment_epoch || fact.scope != scope_ ||
            fact.claim.key != kKey || fact.claim.verifier != kVerifier ||
            fact.claim.value != std::to_string(bytes_))
            return file_error(ErrorCode::InvalidObservation, "file observation is not current");
        const auto decoded = parse_json(evidence.payload.data);
        const auto *size = decoded ? decoded.value().find("size_bytes") : nullptr;
        if (!size || !size->is_integer() || *size->as_integer() != bytes_)
            return file_error(ErrorCode::InvalidObservation, "evidence does not prove file size");
        return {};
    }

  private:
    const MiraRuntime &runtime_;
    const TaskSnapshot &task_;
    MemoryScope scope_;
    std::int64_t bytes_;
};

inline BuiltinToolRegistration
inspect_file(const std::filesystem::path &path, const MiraRuntime &runtime, TaskSnapshot task,
             const PrincipalContext &principal, std::shared_ptr<IEventStore> events,
             RuntimeId runtime_id, std::optional<EventId> &publication) {
    BuiltinToolSpec spec;
    spec.wire_name = "inspect_file_size";
    spec.description = "Measure the selected local regular file's byte size. Do not guess.";
    spec.parameters_schema = {JsonValue::Object{
        {"type", "object"}, {"properties", JsonValue::Object{}}, {"additionalProperties", false}}};
    return {
        std::move(spec),
        [&, path, task, events = std::move(events), runtime_id,
         scope = memory_session_scope(principal, task.session_id),
         size = std::optional<std::int64_t>{}](
            const JsonValue &, const OperationContext &op) mutable -> Result<JsonValue> {
            if (op.task != task.id || op.task_epoch != task.epoch ||
                op.session != task.session_id || op.cancelled_or_expired(Timestamp::now()))
                return file_error(ErrorCode::InvalidState, "file inspection frame expired");
            if (size)
                return JsonValue{JsonValue::Object{{"size_bytes", *size}}};
            std::error_code filesystem_error;
            const auto status = std::filesystem::symlink_status(path, filesystem_error);
            if (filesystem_error || !std::filesystem::is_regular_file(status))
                return file_error(ErrorCode::InvalidObservation,
                                  "selected file is not a regular file");
            const auto bytes = std::filesystem::file_size(path, filesystem_error);
            if (filesystem_error ||
                bytes > static_cast<std::uintmax_t>(std::numeric_limits<std::int64_t>::max()))
                return file_error(ErrorCode::InvalidObservation,
                                  "cannot measure the selected file");
            const auto observed = Timestamp::now();
            const auto measured = static_cast<std::int64_t>(bytes);
            const auto evidence = EventId::generate();
            const auto body = to_json_string(JsonValue::Object{
                {"observation_id", ObservationId::generate().to_string()},
                {"observed_at", wall_nanos(observed.wall)},
                {"task_epoch", static_cast<std::int64_t>(task.epoch)},
                {"environment_epoch", static_cast<std::int64_t>(task.environment_epoch)},
                {"size_bytes", measured}});
            const auto appended = events->append({evidence,
                                                  runtime_id,
                                                  task.session_id,
                                                  task.id,
                                                  {"ObservationRecorded", body, EventClass::State},
                                                  0,
                                                  Durability::ProcessCrash});
            if (!appended)
                return appended.error();
            if (appended.value().achieved < Durability::ProcessCrash)
                return file_error(ErrorCode::DataLoss, "file observation was not durably recorded");
            const VerifiedFactClaim claim{EventId::generate(),
                                          task.id,
                                          task.epoch,
                                          task.environment_epoch,
                                          kKey,
                                          std::to_string(measured),
                                          evidence,
                                          digest_string(body),
                                          kVerifier,
                                          observed.wall,
                                          observed.wall + std::chrono::hours(1)};
            VerifiedFactPublisher publisher(
                runtime_id, task.session_id, scope, events,
                [&](const PublishedTaskFact &, const EventEnvelope &,
                    const OperationContext &) -> Result<std::unique_ptr<IVerifiedFactLease>> {
                    return std::unique_ptr<IVerifiedFactLease>(
                        std::make_unique<FileObservationLease>(runtime, task, scope, measured));
                });
            const auto published = publisher.publish(claim, op);
            if (!published)
                return published.error();
            publication = claim.publication_id;
            size = measured;
            return JsonValue{JsonValue::Object{{"size_bytes", measured}}};
        }};
}
} // namespace memory_chat_file

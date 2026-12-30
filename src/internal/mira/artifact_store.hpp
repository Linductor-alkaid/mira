#pragma once

#include <mira/event_store.hpp>
#include <mira/json.hpp>
#include <mira/sensitivity.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace mira {

enum class ArtifactEncoding : std::uint8_t { Raw, Utf8, Binary };
struct ArtifactDescriptor final {
    ArtifactId id;
    Sha256Digest digest;
    std::uint64_t byte_size = 0;
    std::string media_type;
    ArtifactEncoding encoding = ArtifactEncoding::Binary;
    Sensitivity sensitivity = Sensitivity::Internal;
    SchemaVersion content_schema;
};

// Compact reference for sensitive UTF-8 JSON originals (schema 1.0).
inline JsonValue json_artifact_reference(const ArtifactDescriptor &ref) {
    return JsonValue::Object{
        {"id", ref.id.to_string()}, {"digest", ref.digest.to_string()}, {"bytes", ref.byte_size}};
}

inline std::optional<ArtifactDescriptor> sensitive_json_artifact(const JsonValue &json) {
    const auto *id = json.find("id");
    const auto *digest = json.find("digest");
    const auto *bytes = json.find("bytes");
    if (!id || !id->is_string() || !digest || !digest->is_string() || !bytes ||
        !bytes->is_integer() || bytes->as_integer().value() <= 0)
        return std::nullopt;
    const auto parsed_id = ArtifactId::parse(*id->as_string());
    const auto parsed_digest = digest_from_hex(*digest->as_string());
    if (!parsed_id || parsed_id->is_nil() || !parsed_digest)
        return std::nullopt;
    ArtifactDescriptor result;
    result.id = *parsed_id;
    result.digest = *parsed_digest;
    result.byte_size = static_cast<std::uint64_t>(bytes->as_integer().value());
    result.encoding = ArtifactEncoding::Utf8;
    result.media_type = "application/json";
    result.sensitivity = Sensitivity::Sensitive;
    result.content_schema = {1, 0};
    return result;
}

struct ArtifactWriteSpec final {
    std::string media_type = "application/octet-stream";
    ArtifactEncoding encoding = ArtifactEncoding::Binary;
    Sensitivity sensitivity = Sensitivity::Internal;
    SchemaVersion content_schema;
    std::size_t max_bytes = 16ULL * 1024ULL * 1024ULL;
};

struct ArtifactErasureRequest final {
    ArtifactId id;
    std::string reason;
};

struct ErasureReceipt final {
    ArtifactId id;
    bool payload_erased = false;
    bool tombstone_written = false;
};

class ArtifactWriter final {
  public:
    ArtifactWriter() = default;
    [[nodiscard]] bool valid() const noexcept { return static_cast<bool>(bytes_); }
    Result<void> write(const void *data, std::size_t size);
    Result<void> write(const std::vector<std::byte> &data);
    [[nodiscard]] std::size_t size() const noexcept;

  private:
    friend class MemoryArtifactStore;
    friend class FileArtifactStore;
    ArtifactWriter(std::shared_ptr<std::vector<std::byte>> bytes, ArtifactWriteSpec spec)
        : bytes_(std::move(bytes)), spec_(std::move(spec)) {}
    std::shared_ptr<std::vector<std::byte>> bytes_;
    ArtifactWriteSpec spec_;
};

class ArtifactReader final {
  public:
    ArtifactReader() = default;
    explicit ArtifactReader(std::shared_ptr<const std::vector<std::byte>> bytes)
        : bytes_(std::move(bytes)) {}
    [[nodiscard]] bool valid() const noexcept { return static_cast<bool>(bytes_); }
    [[nodiscard]] const std::vector<std::byte> &bytes() const noexcept;
    [[nodiscard]] std::size_t size() const noexcept;

  private:
    std::shared_ptr<const std::vector<std::byte>> bytes_;
};

class IArtifactStore {
  public:
    virtual ~IArtifactStore() = default;
    virtual Result<ArtifactWriter> begin(const ArtifactWriteSpec &) = 0;
    virtual Result<ArtifactDescriptor> commit(ArtifactWriter &) = 0;
    virtual Result<ArtifactReader> open(const ArtifactDescriptor &) const = 0;
    virtual Result<ErasureReceipt> erase(const ArtifactErasureRequest &) = 0;
};

class MemoryArtifactStore final : public IArtifactStore {
  public:
    explicit MemoryArtifactStore(std::size_t max_total_bytes = 256ULL * 1024ULL * 1024ULL);
    ~MemoryArtifactStore() override;
    Result<ArtifactWriter> begin(const ArtifactWriteSpec &) override;
    Result<ArtifactDescriptor> commit(ArtifactWriter &) override;
    Result<ArtifactReader> open(const ArtifactDescriptor &) const override;
    Result<ErasureReceipt> erase(const ArtifactErasureRequest &) override;
    [[nodiscard]] std::size_t size() const noexcept;

  private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

struct FileArtifactDirectoryBudget final {
    // Exclusive owner file-length budget. Zero preserves legacy behavior.
    std::uint64_t limit_bytes = 0;
    std::uint64_t erase_reserve_bytes = 0;
};

struct FileArtifactCapacity final {
    std::uint64_t file_bytes = 0;
    std::size_t entries_scanned = 0;
};

enum class FileArtifactCommitState : std::uint8_t { Missing, Committed, UnindexedObject, Erased };

class FileArtifactStore final : public IArtifactStore {
  public:
    FileArtifactStore(std::filesystem::path root,
                      std::size_t max_total_bytes = 2ULL * 1024ULL * 1024ULL * 1024ULL,
                      FileArtifactDirectoryBudget directory_budget = {});
    ~FileArtifactStore() override;
    [[nodiscard]] Result<void> recover_for_write();
    Result<ArtifactWriter> begin(const ArtifactWriteSpec &) override;
    Result<ArtifactDescriptor> commit(ArtifactWriter &) override;
    Result<ArtifactReader> open(const ArtifactDescriptor &) const override;
    Result<ErasureReceipt> erase(const ArtifactErasureRequest &) override;

    // Get the stable descriptor before commit and inspect its outcome after
    // restart. Neither call adopts or removes an unindexed object.
    [[nodiscard]] Result<ArtifactDescriptor> planned_descriptor(const ArtifactWriter &) const;
    // When requested, read the reason from the existing erasure receipt.
    [[nodiscard]] Result<FileArtifactCommitState>
    inspect_commit(const ArtifactDescriptor &, std::string *erasure_reason = nullptr) const;
    // Monotonic within this recovered store; no directory scan.
    [[nodiscard]] std::size_t erasure_count() const;
    [[nodiscard]] Result<FileArtifactCapacity> directory_capacity() const;

  private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace mira

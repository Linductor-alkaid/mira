#include "support/test.hpp"

#include <mira/artifact_store.hpp>
#include <mira/interaction_coordinator.hpp>

#include <filesystem>
#include <memory>
#include <string>
#include <utility>

namespace {
using namespace mira;

Error unavailable(std::string message) {
    Error result;
    result.code = ErrorCode::Unavailable;
    result.domain = "mira.m45.test";
    result.safe_message = std::move(message);
    result.retryable = true;
    return result;
}

class FaultingArtifactStore final : public IArtifactStore {
  public:
    enum class CommitFault { None, BeforeWrite, AfterWrite };

    explicit FaultingArtifactStore(std::shared_ptr<FileArtifactStore> inner)
        : inner_(std::move(inner)) {}

    Result<ArtifactWriter> begin(const ArtifactWriteSpec &spec) override {
        if (fail_begin)
            return unavailable("injected artifact begin failure");
        return inner_->begin(spec);
    }

    Result<ArtifactDescriptor> commit(ArtifactWriter &writer) override {
        if (commit_fault == CommitFault::BeforeWrite)
            return unavailable("injected artifact pre-commit failure");
        auto committed = inner_->commit(writer);
        if (!committed)
            return committed.error();
        if (commit_fault == CommitFault::AfterWrite)
            return unavailable("injected ambiguous artifact commit acknowledgement");
        return committed;
    }

    Result<ArtifactReader> open(const ArtifactDescriptor &descriptor) const override {
        return inner_->open(descriptor);
    }

    Result<ErasureReceipt> erase(const ArtifactErasureRequest &request) override {
        return inner_->erase(request);
    }

    [[nodiscard]] Result<ArtifactDescriptor>
    planned_descriptor(const ArtifactWriter &writer) const {
        return inner_->planned_descriptor(writer);
    }

    [[nodiscard]] Result<FileArtifactCommitState>
    inspect_commit(const ArtifactDescriptor &descriptor) const {
        return inner_->inspect_commit(descriptor);
    }

    bool fail_begin = false;
    CommitFault commit_fault = CommitFault::None;

  private:
    std::shared_ptr<FileArtifactStore> inner_;
};

class FaultingEventStore final : public IEventStore {
  public:
    explicit FaultingEventStore(std::shared_ptr<IEventStore> inner) : inner_(std::move(inner)) {}

    Result<AppendReceipt> append(const AppendRequest &request) override {
        if (fail_input_acceptance && request.payload.type == "InputAccepted") {
            --fail_input_acceptance;
            if (after_write) {
                auto written = inner_->append(request);
                if (!written)
                    return written.error();
            }
            return unavailable("injected ambiguous ledger acknowledgement");
        }
        return inner_->append(request);
    }

    Result<std::vector<AppendReceipt>>
    append_batch(std::span<const AppendRequest> requests) override {
        return inner_->append_batch(requests);
    }

    Result<EventPage> read(const EventQuery &query) const override { return inner_->read(query); }

    Result<EventSlicePage> read_slice(const EventSliceQuery &query) const override {
        return inner_->read_slice(query);
    }

    Result<EventSourcePage> read_sources(const EventSourceQuery &query) const override {
        return inner_->read_sources(query);
    }

    Result<StoreRecoveryReport> recover(const RecoveryOptions &options) override {
        return inner_->recover(options);
    }

    Result<void> flush(Durability durability) override { return inner_->flush(durability); }

    int fail_input_acceptance = 0;
    bool after_write = false;

  private:
    std::shared_ptr<IEventStore> inner_;
};

Result<ArtifactDescriptor> write_artifact(FileArtifactStore &store, std::string_view payload) {
    auto writer = store.begin(
        {"application/json", ArtifactEncoding::Utf8, Sensitivity::Sensitive, {1, 0}, 4096});
    if (!writer)
        return writer.error();
    if (auto wrote = writer.value().write(payload.data(), payload.size()); !wrote)
        return wrote.error();
    return store.commit(writer.value());
}

InputEnvelope input(std::string id, const PrincipalContext &principal) {
    InputEnvelope envelope;
    envelope.input_id = std::move(id);
    envelope.content = "remember this interaction";
    envelope.principal = principal;
    envelope.requested_intent = RouteIntent::NewTask;
    return envelope;
}

PrincipalContext principal() {
    PrincipalContext value;
    value.tenant_id = TenantId::generate();
    value.user_id = UserId::generate();
    return value;
}

bool same_descriptor(const ArtifactDescriptor &left, const ArtifactDescriptor &right) {
    return left.id == right.id && left.digest == right.digest &&
           left.byte_size == right.byte_size && left.media_type == right.media_type &&
           left.encoding == right.encoding && left.sensitivity == right.sensitivity &&
           left.content_schema == right.content_schema;
}

int artifact_commit_boundaries(const std::filesystem::path &root) {
    auto begin_store = std::make_shared<FileArtifactStore>(root / "artifact-begin");
    FaultingArtifactStore begin(begin_store);
    begin.fail_begin = true;
    const auto begin_failed = begin.begin(
        {"application/json", ArtifactEncoding::Utf8, Sensitivity::Sensitive, {1, 0}, 4096});
    MIRA_CHECK(!begin_failed);

    auto store = std::make_shared<FileArtifactStore>(root / "artifact-before");
    FaultingArtifactStore before(store);
    before.commit_fault = FaultingArtifactStore::CommitFault::BeforeWrite;
    auto writer = before.begin(
        {"application/json", ArtifactEncoding::Utf8, Sensitivity::Sensitive, {1, 0}, 4096});
    MIRA_CHECK(writer);
    MIRA_CHECK(writer.value().write("before", 6));
    const auto planned = before.planned_descriptor(writer.value());
    MIRA_CHECK(planned);
    MIRA_CHECK(!before.commit(writer.value()));
    MIRA_CHECK(before.inspect_commit(planned.value()).value() == FileArtifactCommitState::Missing);
    MIRA_CHECK(!before.open(planned.value()));

    auto ambiguous_store = std::make_shared<FileArtifactStore>(root / "artifact-after");
    FaultingArtifactStore after(ambiguous_store);
    after.commit_fault = FaultingArtifactStore::CommitFault::AfterWrite;
    auto ambiguous_writer = after.begin(
        {"application/json", ArtifactEncoding::Utf8, Sensitivity::Sensitive, {1, 0}, 4096});
    MIRA_CHECK(ambiguous_writer);
    MIRA_CHECK(ambiguous_writer.value().write("after", 5));
    const auto ambiguous = after.planned_descriptor(ambiguous_writer.value());
    MIRA_CHECK(ambiguous);
    MIRA_CHECK(!after.commit(ambiguous_writer.value()));
    MIRA_CHECK(after.inspect_commit(ambiguous.value()).value() ==
               FileArtifactCommitState::Committed);
    const auto available = after.open(ambiguous.value());
    MIRA_CHECK(available && available.value().size() == 5);

    FileArtifactStore reopened(root / "artifact-after");
    MIRA_CHECK(reopened.inspect_commit(ambiguous.value()).value() ==
               FileArtifactCommitState::Committed);
    MIRA_CHECK(reopened.open(ambiguous.value()));
    return 0;
}

int artifact_ledger_association_and_rebuild(const std::filesystem::path &root) {
    auto artifacts = std::make_shared<FileArtifactStore>(root / "associated-artifacts");
    const auto descriptor_result = write_artifact(*artifacts, "durable input body");
    MIRA_CHECK(descriptor_result);
    const auto descriptor = descriptor_result.value();
    const auto principal_value = principal();
    const auto envelope = input("ambiguous-input", principal_value);

    auto events = std::make_shared<FileEventStore>(root / "associated-events");
    MIRA_CHECK(events->recover({}));
    auto fault = std::make_shared<FaultingEventStore>(events);
    fault->after_write = true;
    fault->fail_input_acceptance = 1;
    EventStoreInputLedger uncertain(fault, RuntimeId::generate());
    const auto admitted = uncertain.admit_recoverable(envelope, descriptor);
    MIRA_CHECK(!admitted);
    MIRA_CHECK(!uncertain.check_writable());
    MIRA_CHECK(artifacts->open(descriptor));

    auto reopened_events = std::make_shared<FileEventStore>(root / "associated-events");
    MIRA_CHECK(reopened_events->recover({}));
    EventStoreInputLedger rebuilt(reopened_events, RuntimeId::generate());
    MIRA_CHECK(rebuilt.rebuild());
    const auto recovered = rebuilt.lookup(envelope.input_id);
    MIRA_CHECK(recovered && recovered.value().input_ref &&
               same_descriptor(*recovered.value().input_ref, descriptor));
    const auto duplicate = rebuilt.admit_recoverable(envelope, descriptor);
    MIRA_CHECK(duplicate && duplicate.value().duplicate && duplicate.value().input_ref &&
               same_descriptor(*duplicate.value().input_ref, descriptor));
    return 0;
}

int handoff_rejects_incomplete_memory_evidence(const std::filesystem::path &root) {
    auto events = std::make_shared<FileEventStore>(root / "handoff-events");
    MIRA_CHECK(events->recover({}));
    FileArtifactStore artifacts(root / "handoff-artifacts");
    const auto context_result = write_artifact(artifacts, "minimal context evidence");
    MIRA_CHECK(context_result);
    const auto context_ref = context_result.value();
    const auto principal_value = principal();
    const auto envelope = input("handoff-input", principal_value);
    EventStoreInputLedger ledger(events, RuntimeId::generate());
    const auto admitted = ledger.admit(envelope);
    MIRA_CHECK(admitted);

    const auto task = TaskId::generate();
    const auto session = SessionId::generate();
    LedgerTransition routed;
    routed.stage = InputStage::Routed;
    routed.task_id = task;
    routed.session_id = session;
    routed.intent = RouteIntent::NewTask;
    MIRA_CHECK(ledger.advance(envelope.input_id, routed));

    LedgerTransition missing_source;
    missing_source.stage = InputStage::TaskSettled;
    missing_source.task_id = task;
    missing_source.session_id = session;
    missing_source.note = "terminal: Completed";
    missing_source.settled_memory = SettledMemorySource{1, 1, 0};
    MIRA_CHECK(!ledger.advance(envelope.input_id, missing_source));
    const auto still_routed = ledger.lookup(envelope.input_id);
    MIRA_CHECK(still_routed && still_routed.value().stage == InputStage::Routed &&
               !still_routed.value().settled_memory);

    LedgerTransition complete;
    complete.stage = InputStage::TaskSettled;
    complete.task_id = task;
    complete.session_id = session;
    complete.note = "terminal: Completed";
    complete.context_ref = context_ref;
    complete.settled_memory = SettledMemorySource{1, 1, 7};
    MIRA_CHECK(ledger.advance(envelope.input_id, complete));
    const auto settled = ledger.lookup(envelope.input_id);
    MIRA_CHECK(settled && settled.value().stage == InputStage::TaskSettled &&
               settled.value().settled_memory && settled.value().settled_memory->through == 7);
    return 0;
}

} // namespace

int main() {
    const auto root = std::filesystem::temp_directory_path() /
                      ("mira-m45-reliability-" + mira::Id128::generate().to_string());
    std::error_code ignored;
    std::filesystem::remove_all(root, ignored);
    MIRA_CHECK(artifact_commit_boundaries(root) == 0);
    MIRA_CHECK(artifact_ledger_association_and_rebuild(root) == 0);
    MIRA_CHECK(handoff_rejects_incomplete_memory_evidence(root) == 0);
    std::filesystem::remove_all(root, ignored);
    return 0;
}

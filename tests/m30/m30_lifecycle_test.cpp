#include "m30_support.hpp"

#include <algorithm>

using namespace mira;
using namespace mira::testing;

int main() try {
    InteractionMemoryFixture host;
    MIRA_CHECK(
        approve_preference(*host.storage.memory, memory_user_scope(host.principal), "volume=30"));
    auto other = host.principal;
    other.user_id = UserId::generate();
    MIRA_CHECK(approve_preference(*host.storage.memory, memory_user_scope(other), "volume=90"));
    auto foreign_tenant = host.principal;
    foreign_tenant.tenant_id = TenantId::generate();
    MIRA_CHECK(
        approve_preference(*host.storage.memory, memory_user_scope(foreign_tenant), "volume=80"));
    auto first_input = host.input("first");
    const auto first = host.coordinator->submit_input(first_input);
    MIRA_CHECK(first && first.value().stage == InputStage::Routed);
    const auto task = *first.value().task_id;
    auto status = host.coordinator->memory_status(host.principal, task);
    MIRA_CHECK(status && status.value().suspended && !status.value().job);
    MIRA_CHECK(!host.coordinator->memory_status(other, task));
    auto revoked = host.principal;
    revoked.grants.clear();
    MIRA_CHECK(!host.coordinator->memory_status(revoked, task));
    MIRA_CHECK(!host.coordinator->set_memory_service(host.service));
    const auto sink = std::make_shared<m28::RecordingSink>();
    MIRA_CHECK(host.coordinator->register_sink(task, sink));
    const auto recalled = host.finish(task);
    // DEC-108: one recall renders all selected records as a single framed
    // block instead of one bare user message per record.
    MIRA_CHECK(recalled && recalled.value().candidates.size() == 1);
    const auto &block =
        std::get<TextPart>(recalled.value().candidates.front().content.front()).text;
    MIRA_CHECK(block.starts_with(
        "[recalled memory v1|count=1]\nUse recorded preferences as optional context."));
    const auto start = block.find("\n- ");
    MIRA_CHECK(start != std::string::npos);
    const auto row = parse_json(std::string_view(block).substr(start + 3));
    MIRA_CHECK(row);
    const auto field = [&](std::string_view key) -> std::string_view {
        const auto *value = row.value().find(key);
        const auto *text = value ? value->as_string() : nullptr;
        return text ? std::string_view(*text) : std::string_view{};
    };
    MIRA_CHECK(field("use") == "advisory" && field("applies_to") == "current-user" &&
               field("statement") == "volume=30");
    MemoryQuery user_preference;
    user_preference.scopes = {memory_user_scope(host.principal)};
    user_preference.claim_key = "volume";
    const auto stored = host.storage.memory->query(user_preference);
    MIRA_CHECK(stored && stored.value().records.size() == 1);
    const auto &record = stored.value().records.front();
    const std::vector<MemoryUseReference> expected{
        {memory_erasure_scope_digest(record.scope), record.id, record.version}};
    status = host.coordinator->memory_status(host.principal, task);
    MIRA_CHECK(status && !status.value().suspended && status.value().job);
    const auto operation = status.value().job->operation;
    const auto duplicate = host.coordinator->submit_input(first_input);
    MIRA_CHECK(duplicate && duplicate.value().duplicate);
    MIRA_CHECK(host.coordinator->memory_status(host.principal, task).value().job->operation ==
               operation);
    MIRA_CHECK(sink->deliveries.size() == 1);
    MemoryUseReceipt admitted_use;
    {
        ConversationFixture model;
        model.spec_ = host.spec(first.value());
        model.spec_.profile_id = model.profile_->id;
        model.use_provider({text_response("received scoped preference")});
        model.gateway_->set_context_supplier(host.service->context_supplier());
        std::vector<MemoryUseReceipt> receipts;
        model.gateway_->set_memory_use_sink([&](const MemoryUseReceipt &receipt) -> Result<void> {
            receipts.push_back(receipt);
            return {};
        });
        auto loop = model.make_loop({}, false);
        const std::string task_requirement = "Set volume=45 for this task.";
        MIRA_CHECK(loop.enqueue_user_message(task_requirement));
        MIRA_CHECK(loop.run(model.spec_, memory_context(model.spec_)));
        const auto text = model.provider_->request_text(0);
        MIRA_CHECK(text.find(task_requirement) != std::string::npos);
        MIRA_CHECK(text.find("volume=30") != std::string::npos);
        MIRA_CHECK(text.find("volume=90") == std::string::npos);
        MIRA_CHECK(text.find("volume=80") == std::string::npos);
        const auto requests = model.provider_->requests();
        const auto &messages = requests.front().input;
        const auto preference = std::ranges::find_if(messages, [](const ModelInputItem &item) {
            return item.provenance.source == "mira.context.retrieved-memory.v1";
        });
        MIRA_CHECK(preference != messages.end() && preference->role == ModelRole::User &&
                   preference->authority == Sensitivity::Public &&
                   std::get<TextPart>(preference->content.front()).text == block);
        MIRA_CHECK(requests.front().prompt_provenance.context_selection_digest != Hash{});
        MIRA_CHECK(receipts.size() == 1 && receipts.front().records == expected);
        MIRA_CHECK(receipts.front().attempt == requests.front().request_id &&
                   receipts.front().task == task &&
                   receipts.front().session == model.spec_.session_id &&
                   receipts.front().task_epoch == model.spec_.task_epoch &&
                   receipts.front().selection_digest ==
                       requests.front().prompt_provenance.context_selection_digest);
        admitted_use = receipts.front();
    }
    const auto persist = [&](const PrincipalContext &principal, const MemoryUseReceipt &receipt,
                             const OperationContext &use_operation) {
        return host.storage.executor
            .submit_auto([&] {
                return host.coordinator->record_admitted_memory_use(principal, receipt,
                                                                    use_operation);
            })
            .get();
    };
    const auto use_context = memory_context(host.spec(first.value()));
    const auto denied_use = persist(revoked, admitted_use, use_context);
    MIRA_CHECK(!denied_use && denied_use.error().code == ErrorCode::PermissionDenied);
    const auto foreign_owner = persist(other, admitted_use, use_context);
    MIRA_CHECK(!foreign_owner && foreign_owner.error().code == ErrorCode::PermissionDenied);
    auto foreign_scope = admitted_use;
    foreign_scope.records.front().scope_digest =
        memory_erasure_scope_digest(memory_user_scope(other));
    const auto invalid_scope = persist(host.principal, foreign_scope, use_context);
    MIRA_CHECK(!invalid_scope && invalid_scope.error().code == ErrorCode::PermissionDenied);
    auto wrong_epoch = use_context;
    ++wrong_epoch.task_epoch;
    const auto epoch_rejected = persist(host.principal, admitted_use, wrong_epoch);
    MIRA_CHECK(!epoch_rejected && epoch_rejected.error().code == ErrorCode::InvalidArgument);
    const auto recorded_use = persist(host.principal, admitted_use, use_context);
    MIRA_CHECK(recorded_use && recorded_use.value().recorded == 1);
    const auto duplicate_use = persist(host.principal, admitted_use, use_context);
    MIRA_CHECK(duplicate_use && duplicate_use.value().duplicates == 1 &&
               duplicate_use.value().recorded == 0);
    const auto read_value = [&](const PrincipalContext &principal, const MemoryScope &scope,
                                std::uint64_t version, const OperationContext &context) {
        return host.storage.executor
            .submit_auto([&] {
                return host.coordinator->read_memory_value(principal, scope, record.id, version,
                                                           context);
            })
            .get();
    };
    const auto value = read_value(host.principal, record.scope, record.version, use_context);
    MIRA_CHECK(value && value.value() && value.value()->usage.use_count == 1 &&
               value.value()->usage.last_used == admitted_use.used_at &&
               !value.value()->importance);
    const auto wrong_version =
        read_value(host.principal, record.scope, record.version + 1, use_context);
    MIRA_CHECK(wrong_version && !wrong_version.value());
    const auto other_scope_in_work =
        read_value(host.principal, memory_session_scope(host.principal, *first.value().session_id),
                   record.version, use_context);
    MIRA_CHECK(other_scope_in_work && !other_scope_in_work.value());
    const auto denied_scope =
        read_value(host.principal, memory_user_scope(other), record.version, use_context);
    MIRA_CHECK(!denied_scope && denied_scope.error().code == ErrorCode::PermissionDenied);
    const auto denied_owner = read_value(other, record.scope, record.version, use_context);
    MIRA_CHECK(!denied_owner && denied_owner.error().code == ErrorCode::PermissionDenied);
    const auto denied_grant = read_value(revoked, record.scope, record.version, use_context);
    MIRA_CHECK(!denied_grant && denied_grant.error().code == ErrorCode::PermissionDenied);
    const auto stale_epoch = read_value(host.principal, record.scope, record.version, wrong_epoch);
    MIRA_CHECK(!stale_epoch && stale_epoch.error().code == ErrorCode::PermissionDenied);

    auto correction = host.input("correction", "volume=30");
    correction.target_task = task;
    const auto current_snapshot = host.service->context_supplier()(
        memory_request(host.spec(first.value())), memory_context(host.spec(first.value())));
    MIRA_CHECK(current_snapshot && current_snapshot.value().current());
    MIRA_CHECK(host.coordinator->submit_input(correction));
    MIRA_CHECK(!current_snapshot.value().current());
    MIRA_CHECK(host.finish(task));
    MIRA_CHECK(sink->deliveries.size() == 2);
    const auto first_scope = memory_session_scope(host.principal, *first.value().session_id);
    MIRA_CHECK(host.service->invalidate_scope(first_scope));
    MIRA_CHECK(host.storage.seed(host.binding(first.value()), "volume=31"));

    auto second_input = host.input("second-session");
    second_input.requested_intent = RouteIntent::NewTask;
    const auto second = host.coordinator->submit_input(second_input);
    MIRA_CHECK(second && second.value().task_id != first.value().task_id);
    MIRA_CHECK(second.value().session_id != first.value().session_id);
    MIRA_CHECK(host.coordinator->register_sink(*second.value().task_id,
                                               std::make_shared<m28::RecordingSink>()));
    MIRA_CHECK(host.finish(*second.value().task_id).value().candidates.size() == 1);
    auto unauthorized = host.input("unauthorized");
    unauthorized.principal.grants.clear();
    const auto denied = host.coordinator->submit_input(unauthorized);
    MIRA_CHECK(denied && denied.value().stage == InputStage::Rejected);

    const auto old_spec = host.spec(first.value());
    const auto before_takeover =
        host.service->context_supplier()(memory_request(old_spec), memory_context(old_spec));
    MIRA_CHECK(before_takeover && before_takeover.value().current());
    const auto takeover = host.runtime.request_human_takeover(*first.value().session_id);
    MIRA_CHECK(takeover && takeover.value().outcome(3s));
    MIRA_CHECK(!before_takeover.value().current() && !before_takeover.value().refreshable());
    const auto late_use = persist(host.principal, admitted_use, memory_context(old_spec));
    MIRA_CHECK(!late_use && late_use.error().code == ErrorCode::PermissionDenied);
    const auto late_read =
        read_value(host.principal, record.scope, record.version, memory_context(old_spec));
    MIRA_CHECK(!late_read && late_read.error().code == ErrorCode::PermissionDenied);
    const auto stable_use =
        host.storage.memory->memory_usage(record.scope, record.id, record.version);
    MIRA_CHECK(stable_use && stable_use.value() && stable_use.value()->use_count == 1);
    MIRA_CHECK(
        !host.service->context_supplier()(memory_request(old_spec), memory_context(old_spec)));
    MIRA_CHECK(host.service->erase_scope(memory_user_scope(host.principal)));
    const auto erased = host.coordinator->memory_status(host.principal, *second.value().task_id);
    MIRA_CHECK(erased && erased.value().error && !erased.value().job);
    return 0;
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
} catch (...) {
    std::cerr << "memory lifecycle test raised an unknown exception\n";
    return 1;
}

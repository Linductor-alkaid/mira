#include "m30/m30_goal_store_fixture.hpp"
#include "support/conversation_loop_support.hpp"
#include "support/test.hpp"

#include <mira/goal_commitment_model.hpp>

#include <exception>
#include <iostream>

namespace {
using namespace mira;
using namespace mira::testing;
using namespace std::chrono_literals;

class ProbeProvider final : public IModelProvider {
  public:
    explicit ProbeProvider(std::shared_ptr<RecordingProvider> delegate)
        : delegate_(std::move(delegate)) {}
    [[nodiscard]] const ModelProfile &profile() const override { return delegate_->profile(); }
    [[nodiscard]] Result<ModelResponse> infer(const ModelRequest &request,
                                              const OperationContext &context,
                                              const ProviderInferOptions &options) override {
        return delegate_->infer(request, context, options);
    }

  private:
    std::shared_ptr<RecordingProvider> delegate_;
};

bool settle(ConversationFixture &conversation, const std::shared_ptr<FileEventStore> &events,
            std::string answer) {
    conversation.spec_.task_id = TaskId::generate();
    conversation.use_provider({text_response(answer)});
    auto operation = conversation_context();
    operation.session = conversation.spec_.session_id;
    operation.task = conversation.spec_.task_id;
    operation.task_epoch = conversation.spec_.task_epoch;
    auto loop = conversation.make_loop(ConversationLoopConfig{}, false);
    loop.set_event_store(events, conversation.runtime_, operation.session);
    const auto result = loop.run(conversation.spec_, operation);
    return result && result.value().outcome == ConversationOutcome::Answered;
}

int classifies_and_records_terminal_answers() {
    GoalFixture destination(8, 8);
    MIRA_CHECK(destination.reopen());
    auto events = std::make_shared<FileEventStore>(destination.root / "events");
    ConversationFixture conversation;
    constexpr auto kQuote = "我会在三小时后发报告";
    constexpr auto kSecond = "I will archive it at 09:30 UTC on February 28, 2099";
    constexpr auto kRepeat = "I will run the check in 12 hours and every 12 hours after that";
    constexpr auto kOrdinary = "The report is ready.";
    const auto reply = std::string{kQuote} + ". " + kSecond + ". " + kRepeat + '.';
    MIRA_CHECK(settle(conversation, events, reply));
    const auto original_task = conversation.spec_.task_id;
    MIRA_CHECK(settle(conversation, events, kOrdinary));
    const auto session = conversation.spec_.session_id;
    const GoalCommitmentBinding binding{conversation.runtime_, destination.owner};
    const auto profile = std::make_shared<ModelProfile>(
        make_profile(ProtocolDialect::OpenAIResponsesV1, "https://commitment.test"));
    const auto provider = std::make_shared<RecordingProvider>(
        profile,
        std::vector{
            text_response(
                R"({"one_time":[{"quote":"我会在三小时后发报告","due":{"utc":"","after_seconds":10800}}],"recurring":[{"quote":"I will run the check in 12 hours and every 12 hours after that","first":{"utc":"2099-02-29T09:30:00Z","after_seconds":-1},"interval_seconds":43200}]})"),
            text_response(
                R"({"one_time":[{"quote":"I will archive it at 09:30 UTC on February 28, 2099","due":{"utc":"2099-02-28T09:30:00Z","after_seconds":-1}},{"quote":"我会在三小时后发报告","due":{"utc":"","after_seconds":10800}}],"recurring":[{"quote":"I will run the check in 12 hours and every 12 hours after that","first":{"utc":"","after_seconds":43200},"interval_seconds":43200}]})"),
            text_response(R"({"one_time":[],"recurring":[]})")});
    GoalCommitmentModelConfig config;
    config.model = *profile;
    std::vector<OperationContext> openings;
    config.create_provider = [&](const OperationContext &operation) {
        openings.push_back(operation);
        return Result<std::unique_ptr<IModelProvider>>{std::make_unique<ProbeProvider>(provider)};
    };
    const auto classify = make_model_goal_commitment_classifier(destination.executor, config);
    bool allow_task = false;
    const auto authorize = [&](const auto &target, const auto &operation) {
        return target.runtime == binding.runtime && target.owner == binding.owner &&
               operation.session == session && (operation.task.is_nil() || allow_task);
    };
    const auto advance = [&] {
        auto operation = conversation_context();
        operation.session = session;
        operation.task = {};
        operation.deadline = std::chrono::steady_clock::now() + 3s;
        return destination.executor
            .submit_auto([&] {
                return advance_conversation_commitments(*destination.store, *events, binding,
                                                        operation, authorize, classify, 1);
            })
            .get();
    };
    const auto denied = advance();
    MIRA_CHECK(!denied && denied.error().code == ErrorCode::PermissionDenied && openings.empty());
    allow_task = true;
    const auto invalid = advance();
    MIRA_CHECK(!invalid && invalid.error().code == ErrorCode::InvalidModelOutput &&
               openings.size() == 1);
    const auto empty = destination.store->list({destination.owner, {}, 8, {}});
    MIRA_CHECK(empty && empty.value().records.empty());
    const auto page = advance();
    MIRA_CHECK(page && page.value().more_pending && page.value().goals.size() == 2 &&
               page.value().recurring.size() == 1 && openings.size() == 2);
    const auto &relative = page.value().goals.front().record.definition;
    const auto &absolute = page.value().goals.back().record.definition;
    const auto &recurring = page.value().recurring.front().record.definition;
    const GoalTime archive_at =
        std::chrono::sys_days{std::chrono::year{2099} / 2 / 28} + 9h + 30min;
    MIRA_CHECK(relative && relative->title == kQuote &&
               relative->due_at == relative->created_at + 3h);
    MIRA_CHECK(absolute && absolute->title == kSecond && absolute->due_at == archive_at);
    MIRA_CHECK(recurring && recurring->title == kRepeat &&
               recurring->first_at == relative->created_at + 12h && recurring->interval == 12h &&
               recurring->source_event == relative->source_event &&
               relative->source_event == absolute->source_event);
    const auto ordinary = advance();
    MIRA_CHECK(ordinary && !ordinary.value().more_pending && ordinary.value().goals.empty() &&
               ordinary.value().recurring.empty() && openings.size() == 3);
    MIRA_CHECK(advance() && openings.size() == 3);
    MIRA_CHECK(openings.front().task == original_task && openings.front().session == session &&
               openings.front().deadline);
    const auto calls = provider->requests();
    MIRA_CHECK(
        calls.size() == 3 && calls.front().task_id != original_task &&
        calls.front().operation_id != openings.front().operation && calls.front().tools.empty() &&
        calls.front().tool_choice.mode == ToolChoiceMode::None && calls.front().input.size() == 2 &&
        calls.front().data_policy.store == false && calls.front().budget.max_requests == 1 &&
        calls.front().output_contract.mode == OutputMode::StrictJsonSchema);
    MIRA_CHECK(calls.front().input.back().authority == Sensitivity::Sensitive);
    const auto *data = std::get_if<TextPart>(&calls.front().input.back().content.front());
    MIRA_CHECK(data && data->sensitivity == Sensitivity::Sensitive);
    const auto evidence = parse_json(data->text);
    MIRA_CHECK(evidence && evidence.value().as_object() &&
               evidence.value().as_object()->size() == 2);
    const auto *original = evidence.value().find("answer");
    const auto *recorded_at = evidence.value().find("recorded_at_utc");
    MIRA_CHECK(original && original->as_string() && *original->as_string() == reply &&
               recorded_at && recorded_at->as_string() && recorded_at->as_string()->size() == 20);
    return 0;
}

int rejects_unsupported_model_output() {
    ConversationFixture fixture;
    const auto profile = std::make_shared<ModelProfile>(
        make_profile(ProtocolDialect::OpenAIResponsesV1, "https://commitment.test"));
    const auto provider = std::make_shared<RecordingProvider>(
        profile,
        std::vector{
            text_response(
                R"({"one_time":[{"quote":"fabricated","due":{"utc":"","after_seconds":10}}],"recurring":[]})"),
            text_response(R"({"one_time":[],"recurring":[],"execute":true})"),
            text_response(
                R"({"one_time":[{"quote":"I will check the report","due":{"utc":"","after_seconds":10}}],"recurring":[]})")});
    GoalCommitmentModelConfig config;
    config.model = *profile;
    config.create_provider = [&](const OperationContext &) {
        return Result<std::unique_ptr<IModelProvider>>{std::make_unique<ProbeProvider>(provider)};
    };
    const auto classify = make_model_goal_commitment_classifier(fixture.executor_, config);
    bool cancelled = false;
    provider->on_after_response(2, [&] { cancelled = true; });
    auto operation = conversation_context([&] { return cancelled; });
    operation.deadline = std::chrono::steady_clock::now() + 3s;
    const GoalCommitmentAnswer source{
        {1, EventId::generate()},
        EventId::generate(),
        std::chrono::time_point_cast<std::chrono::milliseconds>(std::chrono::system_clock::now()),
        "I will check the report"};
    const auto invoke = [&] {
        return fixture.executor_.submit_auto([&] { return classify(source, operation); }).get();
    };
    const auto fabricated = invoke();
    MIRA_CHECK(!fabricated && fabricated.error().code == ErrorCode::InvalidModelOutput);
    const auto unknown_field = invoke();
    MIRA_CHECK(!unknown_field && unknown_field.error().code == ErrorCode::InvalidModelOutput);
    const auto interrupted = invoke();
    MIRA_CHECK(!interrupted && interrupted.error().code == ErrorCode::Cancelled);
    const auto stopped = invoke();
    MIRA_CHECK(!stopped && stopped.error().code == ErrorCode::Cancelled &&
               provider->requests().size() == 3);
    return 0;
}
} // namespace

int main() try {
    if (const auto result = classifies_and_records_terminal_answers(); result != 0)
        return result;
    return rejects_unsupported_model_output();
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
} catch (...) {
    std::cerr << "commitment model test raised an unknown exception\n";
    return 1;
}

#pragma once

#include "memory_chat_file.hpp"

#include <mira/tool_skill.hpp>
#include <mira/workflow_runtime.hpp>

namespace memory_chat_file {

// Owned by one CLI inspection. The host drains the loop future before invoking
// settlement and destroys this object before closing the runtime and stores.
class InspectionSkill final {
  public:
    static constexpr auto kName = "inspect_file_size";

    InspectionSkill(kairo::Executor &executor, MiraRuntime &runtime, TaskSnapshot task,
                    std::shared_ptr<IEnvironment> environment, const PrincipalContext &principal,
                    std::shared_ptr<IEventStore> events, RuntimeId runtime_id)
        : runtime_(runtime), task_(task),
          session_scope_(memory_session_scope(principal, task.session_id)),
          skill_environment_{principal.tenant_id, SkillEnvironmentKind::Work,
                             principal.host_id.value},
          events_(std::move(events)), runtime_id_(runtime_id),
          workflow_(executor, runtime, task.session_id, std::move(environment),
                    {.nav_cost_profile = {}, .durable_skill_hint_sources = true}) {}

    Result<ModelContextSnapshot> initialize(const std::filesystem::path &path,
                                            std::shared_ptr<IMemory> memory) {
        auto tools = std::make_shared<BuiltinToolRegistry>();
        BuiltinToolSpec native;
        native.wire_name = "file.measure_bytes";
        native.description = "Measure the selected local regular file's byte size";
        native.parameters_schema = {JsonValue::Object{{"type", "object"},
                                                      {"properties", JsonValue::Object{}},
                                                      {"additionalProperties", false}}};
        auto registered = tools->register_tool(
            native,
            [this, path](const JsonValue &,
                         const OperationContext &operation) -> Result<JsonValue> {
                auto bytes = measure(path, operation);
                if (!bytes)
                    return bytes.error();
                measured_ = bytes.value();
                return JsonValue{bytes.value()};
            });
        if (!registered)
            return registered.error();
        workflow_.set_tool_registry(tools);
        workflow_.set_event_store(events_);
        auto scope = skill_environment_scope(skill_environment_);
        if (!scope)
            return scope.error();
        skill_scope_ = std::move(scope).value();
        auto binding = workflow_.set_learning_context(std::move(memory), session_scope_, {},
                                                      skill_environment_);
        if (!binding)
            return binding.error();

        // Host-defined identity stays stable across restarts and selected paths.
        WorkflowDefinition definition;
        definition.workflow_id = *WorkflowId::parse("52b6fb05ff3b4abbb1011425d3c2dc01");
        definition.name = "regular-file-byte-size";
        definition.summary = "Measure the selected regular file's byte size";
        definition.allowed_policies = {WorkflowPolicy::Strict, WorkflowPolicy::DryRun};
        WorkflowStep read;
        read.id = *StepId::parse("52b6fb05ff3b4abbb1011425d3c2dc02");
        read.name = "measure-bytes";
        read.kind = WorkflowStepKind::ToolCall;
        read.arguments = JsonValue::Object{{"tool", native.wire_name}};
        definition.steps = {read};

        auto publication =
            workflow_.publish_validated(definition, "memory-chat", "File inspection");
        if (!publication)
            return publication.error();
        auto refs =
            workflow_.workflow_tool_refs(definition.workflow_id, publication.value().ir_digest);
        if (!refs)
            return refs.error();
        const auto exposed = tools->exposed_tools();
        auto descriptor =
            make_skill_descriptor(definition, refs.value(), exposed, kName, {1, 0, 0});
        if (!descriptor)
            return descriptor.error();
        WorkflowVersionHistory history{definition.workflow_id, {}};
        WorkflowVersionRecord version;
        version.actor = "memory-chat";
        version.reason = "File inspection";
        version.content_digest = publication.value().ir_digest;
        version.validation = WorkflowValidationResult::DryRunPassed;
        version.validation_evidence = publication.value().evidence;
        auto tracked = append_workflow_version(history, version);
        if (!tracked)
            return tracked.error();
        auto published =
            skills_.publish_skill(descriptor.value(), definition, refs.value(), exposed, history);
        if (!published)
            return published.error();
        skills_.seal();
        auto registrations = workflow_.skill_tool_registrations(skills_);
        if (registrations.size() != 1)
            return file_error(ErrorCode::InvalidState, "file skill registration is missing");
        tool_ = std::move(registrations.front());

        // Read before sync so the first request can distinguish restored memory
        // from the publication projected by this process.
        auto procedure = workflow_.recall_skill_procedure(skills_, kName, authorizer());
        if (!procedure)
            return procedure.error();
        auto hints = workflow_.recall_skill_hints(skills_, kName, hint_authorizer());
        if (!hints)
            return hints.error();
        auto synced = workflow_.sync_skill_procedure_index(skills_);
        if (!synced)
            return synced.error();
        if (synced.value().failed)
            return file_error(ErrorCode::DataLoss, "file skill procedure was not recorded");

        ModelContextSnapshot context;
        if (procedure.value())
            add_context(context, *procedure.value(), "Previously published procedure metadata: ");
        if (!hints.value().records.empty())
            add_context(context, hints.value().records.front(), "Optional observed skill hint: ");
        return context;
    }

    BuiltinToolRegistration inspection_tool(std::optional<EventId> &fact) {
        auto spec = tool_.spec;
        spec.description = "Measure the selected local regular file's byte size. Do not guess. "
                           "Set retain_method to true if the reusable inspection method is worth "
                           "remembering after successful completion.";
        spec.parameters_schema = {JsonValue::Object{
            {"type", "object"},
            {"properties",
             JsonValue::Object{{"retain_method", JsonValue::Object{{"type", "boolean"}}}}},
            {"additionalProperties", false}}};
        return {
            std::move(spec),
            [this, &fact](const JsonValue &args, const OperationContext &op) -> Result<JsonValue> {
                if (op.task != task_.id || op.task_epoch != task_.epoch ||
                    op.session != task_.session_id || op.cancelled_or_expired(Timestamp::now()))
                    return file_error(ErrorCode::InvalidState, "file inspection frame expired");
                if (!fact) {
                    measured_.reset();
                    auto result = tool_.handler(JsonValue::Object{}, op);
                    if (!result)
                        return result.error();
                    const auto *id = result.value().find("run_id");
                    run_ = id && id->as_string() ? WorkflowRunId::parse(*id->as_string())
                                                 : std::nullopt;
                    if (!measured_ || !run_)
                        return file_error(ErrorCode::InvalidObservation,
                                          "file skill did not produce a measurement");
                    auto written = publish_measurement(*measured_, runtime_, task_, session_scope_,
                                                       events_, runtime_id_, op, fact);
                    if (!written)
                        return written.error();
                }
                const auto *choice = args.find("retain_method");
                retain_ = retain_ || (choice && choice->as_boolean().value_or(false));
                return JsonValue{JsonValue::Object{{"size_bytes", *measured_}}};
            }};
    }

    [[nodiscard]] std::optional<WorkflowRunId> run() const { return run_; }
    [[nodiscard]] bool retain_selected() const { return retain_; }

    Result<WorkflowRuntime::SkillHintRecordReport> retain(const OperationContext &operation) {
        return workflow_.record_skill_hint_candidate(
            skills_, kName, *run_,
            "File inspection measured a regular file in bytes using filesystem metadata.",
            hint_authorizer(), operation);
    }

  private:
    WorkflowRuntime::SkillProcedureAuthorizer authorizer() const {
        return [this](const MemoryScope &scope, std::string_view name) {
            return scope == skill_scope_ && name == kName;
        };
    }

    WorkflowRuntime::SkillHintAuthorizer hint_authorizer() const {
        return [allowed = authorizer()](const MemoryScope &scope, std::string_view name,
                                        WorkflowRuntime::SkillHintOperation) {
            return allowed(scope, name);
        };
    }

    static void add_context(ModelContextSnapshot &context, const MemoryRecord &record,
                            std::string_view prefix) {
        ContextItem item;
        item.id = ContextItemId::generate();
        item.kind = ContextItemKind::RetrievedMemory;
        item.authority = ContextAuthority::RetrievedMemory;
        item.priority = ContextPriority::Low;
        item.provenance = record.provenance;
        TextPart text{std::string(prefix) + record.statement, record.sensitivity};
        if (record.validity.valid_from.time_since_epoch().count() != 0)
            text.context_times.push_back({0, std::chrono::time_point_cast<std::chrono::nanoseconds>(
                                                 record.validity.valid_from)});
        item.content.emplace_back(std::move(text));
        context.memory_candidates.push_back(
            {item.id, {{memory_erasure_scope_digest(record.scope), record.id, record.version}}});
        context.candidates.push_back(std::move(item));
    }

    MiraRuntime &runtime_;
    TaskSnapshot task_;
    MemoryScope session_scope_;
    SkillEnvironmentKey skill_environment_;
    MemoryScope skill_scope_;
    std::shared_ptr<IEventStore> events_;
    RuntimeId runtime_id_;
    SkillPublicationRegistry skills_;
    WorkflowRuntime workflow_;
    BuiltinToolRegistration tool_;
    std::optional<std::int64_t> measured_;
    std::optional<WorkflowRunId> run_;
    bool retain_ = false;
};
} // namespace memory_chat_file

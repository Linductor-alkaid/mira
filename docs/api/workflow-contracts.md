# Workflow 契约

从 create/start/wait 到只读工具验证与终态事件消费的可运行参考见
[Workflow 离线宿主](offline-composition-hosts.md#workflow结果和终态都被消费)。

> 适用头文件：`workflow_ir.hpp`、`workflow_run.hpp`、`workflow_versioning.hpp`、
> `workflow_events.hpp`、`workflow_tools.hpp`、`workflow_compiler.hpp`、
> `workflow_navigation.hpp`、`workflow_learning.hpp`、`workflow_runtime.hpp`、
> `workflow_recovery.hpp`（CMake 目标 `Mira::workflow`）
> 状态：Active（M8 契约层；M9 起含执行闭环 `WorkflowRuntime`；M11 起含编译层；
> M12 起含导航层；M13 起含学习层；M14 起含恢复编排层）
> 依据：[DEC-019](../decisions/DEC-019-workflow-ir-contract.md)、
> [DEC-020](../decisions/DEC-020-workflow-run-lifecycle.md)、
> [DEC-021](../decisions/DEC-021-workflow-tool-channel.md)、
> [DEC-022](../decisions/DEC-022-conversation-patch-semantics.md)、
> [DEC-023](../decisions/DEC-023-workflow-policy-set-runtime-semantics.md)、
> [DEC-024](../decisions/DEC-024-conversation-patch-execution.md)、
> [DEC-025](../decisions/DEC-025-success-trajectory-compilation-and-publish-gate.md)、
> [DEC-026](../decisions/DEC-026-task-induction-and-parameterization.md)、
> [DEC-027](../decisions/DEC-027-app-model-contract-and-confidence.md)、
> [DEC-028](../decisions/DEC-028-navigation-planner-and-navigate-resolution.md)、
> [DEC-128](../decisions/DEC-128-navigation-world-fact-refresh.md)、
> [DEC-029](../decisions/DEC-029-memory-domains-and-learning-contracts.md)、
> [DEC-030](../decisions/DEC-030-learning-loop-runtime-semantics.md)、
> [Workflow Runtime 设计](../design/workflow_runtime_design.md)

`Mira::workflow` 是 Workflow 双路径的契约层、（M9 起）执行层、（M11 起）编译层、
（M12 起）导航层与（M13 起）学习层：Workflow IR、WorkflowRun 状态视图、资产版本化、
事件载荷、Workflow 操作的 Tool 规格、`WorkflowRuntime` 执行闭环、成功轨迹编译/任务
归纳、App Model 导航与 Memory 学习闭环。
契约函数全部为**同步纯函数**；`WorkflowRuntime` 的 Executor 路由与关闭顺序见
[workflow_runtime_design](../design/workflow_runtime_design.md) 第 7/8 节。

维护轮 [DEC-082](../decisions/DEC-082-local-event-tls-reuse-and-public-retention.md)
仅共享 20 个事件编码器的 EventPayload 封装尾部，各事件仍显式指定字段顺序、schema
与分类，wire 字节保持。`parse_workflow_publish_rejected` 继续作为发布拒绝审计的公开
reader，支持宿主直接读取；不因内部无消费者删除，也不因共享封装改变解析或耐久语义。

## Workflow IR（`workflow_ir.hpp`）

- `WorkflowDefinition`：参数 Schema（`WorkflowParameterSpec`，类型
  `string|integer|number|boolean`、约束与默认值）、有序步骤（`WorkflowStep`，种类
  `ToolCall|Navigate|Verify|Control`）、默认与允许执行策略（`WorkflowPolicy`）。
- v1 控制流是「有序序列 + 前置条件跳过 + 受限后向跳转」：`Control` 步骤只能跳到序列中
  更早且标注 `loop_head` 的步骤，且携带 1..64 的 `max_iterations`；通用图、子 Workflow
  步骤是扩展位，未承诺。
- 步骤实参中的参数引用使用唯一封闭形式 `{"$param": "<name>"}`；`resolve_step_arguments`
  做纯函数替换，未声明引用与未知成员 fail closed。
- 序列化与解码：`workflow_definition_to_json` / `workflow_definition_from_json` /
  `parse_workflow_definition`。**未知字段与版本不匹配 fail closed**（IR 是可执行内容，
  不适用宽松跳过）；reader 支持的 minor 以内才可读，minor 提升（新增字段）要求 reader
  升级。容量上限由 `WorkflowLimits`（`RULE-08`，可收紧不可放宽）约束：文档 256 KiB、
  深度 16、步骤 256、参数 64 等。
- `bind_workflow_parameters`：参数绑定为纯函数，错误码是稳定
  `WorkflowBindError`（`UnknownParameter`/`MissingRequired`/`TypeMismatch`/
  `ConstraintViolated`/`InvalidDefault`）；声明的默认值必须通过自身约束。
- 谓词 DSL（`WorkflowPredicate`）：`{"signal": "<kind>:<ref>", "op": ..., "value": ...}`，
  signal 种类封闭为 `run_parameter|step_result|screen_state`（`screen_state` 在阶段 E 前
  不可求值）；`evaluate_workflow_predicate` 对缺信号与类型不匹配返回 `NotEvaluable`
  （fail closed），`Exists` 直接回答存在性。
- 内容寻址：`workflow_definition_digest` 返回 canonical JSON digest；版本记录与 Run
  引用 digest，不内联定义。
- `validate_workflow_definition`（M9）：对结构体定义执行与 JSON 解码同源的结构校验
  （经规范化往返实现）；宿主手工构建的定义与解码产物流经同一 fail-closed 检查。
- ToolCall 工具绑定（M9 冻结）：`arguments` 必须为对象且携带保留成员 `"tool"`
  （字符串，BuiltIn wire 名），其余成员构成工具输入并经注册表 schema 校验；与 Navigate
  的 `arguments["target"]` 同属按步骤种类的实参约定。

## WorkflowRun 视图与转换（`workflow_run.hpp`）

- `WorkflowRunState`：`Created/Running/Paused/WaitingUser/WaitingAgent/Completed/Failed/
  Cancelled`；`valid_workflow_run_transition` 是冻结转换表（DEC-020 §1），终态无出边。
- `apply_workflow_run_transition`：纯函数应用转换；终态重复提交同一终态是合法
  `NoOpTerminal`（epoch 不变），其余一律 `Rejected`（`InvalidState`）。合法转换推进
  `run_epoch`，离开 `WaitingUser` 时清空挂起决策点。
- `admit_workflow_run_completion`：迟到完成隔离（`W-01`/`RULE-03`）——终态 Run 对任何
  epoch 都结算 `Stale`，活动 Run 只接受当前 epoch。
- `task_state_for_run_state` / `run_task_state_compatible`：Run↔Task 两层视图映射
  （DEC-020 §2）：`WaitingUser → Paused`（区别是挂起原因）、`WaitingAgent → Recovering`、
  `Running` 覆盖五个执行相位加控制暂态（`Pausing/Cancelling/TakeoverSettling`）。
  `SuspendedForTakeover` 是 `Paused/WaitingUser` 在接管场景的合法承载态。
- `validate_workflow_policy_compatibility`：Run 创建时的策略门禁——策略必须在
  `allowed_policies` 内，`AgentEscalation` 恢复钩子要求 agent-capable 策略。

## 资产版本化（`workflow_versioning.hpp`）

- `WorkflowVersionRecord`：`Who/Why/What Changed/Validation Result/Timestamp`；`What
  Changed` 以内容 digest + 父 digest 链表达。
- `WorkflowVersionHistory` 只追加：版本必须严格递增、父 digest 必须链到当前头、首条父
  digest 为 nil；已验证记录必须携带证据 digest，`NotValidated` 记录不得携带。
- `resolve_workflow_version`：Run 回放与续跑按 digest 解析创建时版本（`W-03`），
  未知 digest fail closed。
- `workflow_version_is_runnable` / `latest_runnable_workflow_version`：只有
  `DryRunPassed`/`Validated` 的版本可被 Run 引用（`W-04`）。

## 事件载荷（`workflow_events.hpp`）

- 十三类 `mira.workflow.*.v1` 载荷（`to_event_payload`/`parse_*`）：RunStarted/StepStarted/
  StepSettled/RunSettled（Critical），patch 三事件、PolicySwitched、决策点两事件与
  publish 门禁三事件（State）。
- 解析 fail closed：schema 字符串不匹配、未知字段、非法 ID/digest/枚举、非终态的
  RunSettled 全部拒绝；摘要字段受 2 KiB 上限。
- 脱敏（DEC-022 §5）：载荷只含 ID、digest、枚举、原因码与受限摘要；参数明文与用户文本
  以 digest 或 `ArtifactRef` 引用，不内联。
- `is_workflow_event_type`：OfflineReplay 识别 workflow 事件；回放只重建投影，不产生
  副作用（`W-08`）。

## Workflow 操作 Tool 规格（`workflow_tools.hpp`）

- `workflow_operation_specs()`：五个操作（`run/patch/pause/resume/cancel_workflow`）的
  参数、结果、宿主 details 与统一错误信封 schema（`mira.workflow.tool.v1`）；只有
  `run_workflow` 标记 `has_side_effects`。
- `validate_workflow_operation`：本地 fail-closed 校验（JSON Schema 子集 + 语义检查：
  ID/digest 形状、枚举成员、`run_id` 必填性、patch 条目规则）。**只校验、不执行**；
  策略集合成员资格与参数绑定是 Runtime 检查（阶段 B）。
- patch 条目（`WorkflowPatchEntry`）：目标 `run_parameters|step_arguments|
  execution_policy` 与操作 `set|unset|skip` 的封闭组合；`execution_policy` 仅允许
  `set` 且 path 固定为 `policy`。幂等键为 `patch_id` + `workflow_patch_digest`
  （条目顺序敏感）。
- `workflow_operation_error_envelope`：统一错误信封 `{code, domain, domain_code,
  retryable, safe_message, operation_id}`；`safe_message` 必须已脱敏。
- `parse_workflow_patch_entries`：patch 条目数组的共享解码（`patch_workflow` 的
  `patch_entries` 与 `request_user_input` 的 `proposal` 同形）；未知形状 fail closed。
- `workflow_request_user_input_spec()`（M10，DEC-024 §4）：`request_user_input` 工具
  规格——arguments `{workflow_id, run_id, prompt, proposal?}`（prompt 为已脱敏摘要，
  ≤2 KiB；proposal 为可选 patch 条目数组，≤32 条），结果 `{decision_id,
  state:"waiting_user"}`；`validate_request_user_input_arguments` 本地校验（schema 子集
  + 条目规则），Run 准入（Interactive、非终态、无未决议决策点）是 Runtime 检查。

## WorkflowRuntime 执行闭环（`workflow_runtime.hpp`，M9）

- 构造绑定一个宿主 Executor、一个 `MiraRuntime` 会话与 `IEnvironment`；每个 Run 由一个
  承载 Task（经控制面创建）支撑，Run 视图变更全部经冻结转换表提交。Run 表容量、整 Run
  步执行预算与并发异步驱动上限由 `WorkflowRuntimeConfig` 约束（`RULE-08`）。
- `create_run`（宿主直达，宿主是信任边界）与 `create_run(workflow_id, ir_digest, ...)`
  （库路径，仅 `DryRunPassed`/`Validated` 版本可运行，`W-03`/`W-04`）。准入 fail closed：
  `allowed_policies` 成员资格、非 agent-capable 策略下的 `AgentEscalation` 钩子拒绝、
  dispatching 策略下 Navigate 步骤与缺失验证声明的副作用步骤拒绝、参数绑定确定性
  错误码透传（M9 的两策略限制已随 M10 移除，五种策略均可执行）。
- `execute_run`（调用线程同步驱动）与 `start_run`（异步驱动，受并发上限约束）；
  `wait_run` 有界等待当前驱动的结果。DryRun 不派发任何工具或环境动作，不可求值验证按
  「已规划、未宣称验证」结算并在结果中计数披露（`RULE-10`）。
- `pause_run` 在步边界安全点收敛：被截断步骤按 `Stale` 结算且游标不推进；
  `resume_run` 重新观察后从游标继续（无副作用工具或 DryRun 重执行；副作用工具复评验证
  谓词，不可恢复时按 `ExecutionUncertain` 失败，禁止盲目重发；`WaitingAgent` 经同一
  路径续跑，`WaitingUser` 自 M10 起拒绝并指引 `resolve_decision`）；`cancel_run` 幂等，
  迟到完成隔离为 `Stale`。Run/Task 终态保持一致（`run_task_state_compatible`）。
- `operation_tool_registrations()` 返回 run/pause/resume/cancel 四个 BuiltIn handler
  （`patch_workflow` 执行属阶段 C）；handler 捕获 `this`，Runtime 必须覆盖注册条目
  生命周期。
- `shutdown()`：停止生产者 → 经控制面取消活动 Run → 有界清算驱动 future → 返回
  `WorkflowShutdownReport`（含事件发射/任务结算失败计数）。不自行关闭 Executor；
  宿主关闭顺序：`WorkflowRuntime::shutdown` → `MiraRuntime` 停止 → Executor
  `shutdown(true)`。

## WorkflowRuntime 介入与策略全集（M10，DEC-023/024）

- 策略准入：五种策略全部可执行（`allowed_policies` 成员资格与 agent-capable 钩子校验
  沿用契约函数）。失败分流（恢复链耗尽点，步边界）：`Strict`/`DryRun` → `Failed`；
  `Recoverable`/`AgentAssisted` → `WaitingAgent`（载体任务经 `MiraRuntime::
  begin_task_recovery` 进入 `Recovering`）；`Interactive` → `WaitingUser` 决策点（载体
  走 pause 族）。升级预算 `max_escalations_per_run`（默认 32）耗尽按 `Failed`
  终态化（`escalation-budget-exceeded`）；检查点交出不消耗该预算。
- 检查点（`AgentAssisted`）：声明 `AgentEscalation` 钩子的步骤即检查点，到达驱动——
  每次到达先 `WaitingAgent` 交出再执行；「到达」按游标进入计（全新启动或驱动内移动），
  等待恢复消费既有到达。`AgentEscalation` 钩子在 agent-capable 策略下失败时立即升级。
- `agent_continuation(run_id)`：仅 `WaitingAgent`；返回当前步（ID/种类/尝试数）、有效
  参数（宿主边界明文，进模型上下文走既有脱敏）、步历史、失败原因与 pending 决策。
- Patch 平面：`patch_run`（宿主直达）与 `patch_workflow` handler 同源。准入矩阵：
  `Interactive` 在全部边界态接受；agent-capable 策略在 `WaitingAgent` 接受（修复）；
  其余拒绝（`policy-not-interactive`）；终态拒绝（幂等重放除外）。`Running` Run 的
  patch 排队至步边界（上限 `max_pending_patches_per_run`，默认 16）；等待态直达应用。
- Patch 语义：整 patch 原子生效（任一条目校验失败全部拒绝，`run_patch_epoch` 每
  patch +1）；幂等键 `patch_id`+digest 写前与应用双检（同 ID 同 digest NoOp、异
  digest `id-conflict`）；参数 Set/Unset 以绑定纯函数整体重建（Unset 回落默认值，
  必选缺失拒绝），未执行步骤重解析、已结算不回溯；`step_arguments` Set 经 `$param`
  解析与工具绑定校验、Unset 清除该步覆盖（含跳过）、Skip 入跳过集；`execution_policy`
  Set 校验 `allowed_policies` 成员资格与 Navigate 剩余门禁（含 Navigate 步骤的定义
  拒绝切换到 dispatching 策略）并发出 `WorkflowPolicySwitched`。审计：逐条目
  `WorkflowPatchProposed` → `WorkflowPatchApplied`/`Rejected`（原因码稳定命名）。
- 回退：`rollback_run_patch(run_id, target_patch_id)` 从应用前快照构造差异条目，以新
  `patch_id` 走同一管线（无隐式快照恢复；无差异时报 `InvalidArgument`）。
- 决策点：`StepFailure`（Interactive 失败，提议=跳过失败步骤）与 `AgentPrompt`
  （`request_user_input`）两类；`pending_decision_request` 读取当前决策（含类别、
  提议与 payload digest）；`resolve_decision(run_id, decision_id, payload_digest,
  resolution)` 按 ID+digest 匹配（不匹配 `decision-mismatch` 拒绝）——accept 应用提议
  并续跑、reject 按类别终态化（StepFailure 经 `Running` 边转 `Failed`）或直接续跑、
  cancel_run 取消；每 Run 至多一个 pending 决策；无自动超时（宿主可取消）。
  `WaitingUser` 的唯一出口是决议：`resume_run` 对其拒绝并指引 `resolve_decision`。
- `decision_tool_registrations()` 返回 `request_user_input` 的 BuiltIn handler
  （捕获 `this`，生命周期约束同五操作 handler）；`operation_tool_registrations()`
  自 M10 起返回全部五个操作（含 `patch_workflow`）。

## 轨迹编译与任务归纳（`workflow_compiler.hpp`，M11，DEC-025/026）

- `WorkflowTrajectory`：一次**真实成功执行**的结构化快照——溯源三元组（workflow、
  钉住版本 digest、来源 Run）、有效参数表、有效策略、生效步骤序列（字面量生效实参 +
  含 `$param` 的原始实参作为归纳 provenance）。宿主可直接构造（Agent 工具调用路径）。
- `WorkflowRuntime::capture_trajectory(run_id)`：仅对 `Completed` 且实际派发副作用的 Run
  开放（DryRun 完成的 Run 从未真实执行，`RULE-10` 诚实声明下 fail closed）；
  跳过步剔除、patch 覆盖后的生效态入快照。确定性错误码
  `WorkflowCompileError::CaptureNotCompleted/CaptureNotExecuted`。
- `compile_workflow(trajectory, options)`：字面量编译纯函数——生效实参原样落步、
  参数默认值固化为观测值（`required` 转可选）、谓词/钩子/循环结构保留、
  `allowed_policies` 沿用来源集合、跳过步的 `jump_to` fail closed
  （`CompileJumpTargetSkipped`）、产物过 `validate_workflow_definition` 同源校验；
  同输入同 digest（确定性）。产物是**宿主可编辑草稿**。
- `WorkflowParameterCandidate` / `induce_parameters(trajectories)`：任务归纳提议。
  结构 diff 要求 2..16 条同骨架轨迹（步数/种类/名称/实参树同形，递归校验）；类型相同、
  值不同的标量叶成候选，常量叶保持字面量；命名优先取 `$param` provenance（多步引用
  同名合并），否则按稳定路径序生成 `param_N`（避开已用名）。类型不一致
  （`InductTypeMismatch`）与骨架不同形（`InductSkeletonMismatch`）fail closed。
- `compile_workflow(trajectory, options, candidates)`：参数化编译——候选叶重写为
  `{"$param": name}`（复用既有绑定纯函数），新增参数规格按观测类型推断
  （`required=false`，默认值取 anchor 观测值）；provenance 候选复用来源参数规格，
  名字冲突（`InductNameConflict`）、保留成员 `"tool"`（`InductReservedMember`）、
  非标量叶（`InductLeafNotScalar`）与超上限（`InductLimitExceeded`）fail closed。
  候选与观测值是宿主侧草稿数据，不入 IR、版本记录与事件（归纳是提议而非事实）。
- `WorkflowRuntime::publish_validated(definition, actor, reason, source_run_id?)`：
  入库门禁——结构校验 → 空参数 DryRun Run（调用线程同步驱动，草稿必须默认值完备）→
  要求 `Completed` → **内容派生**证据摘要（ir digest、逐步结算、unevaluable 计数；同
  定义 + 同 DryRun 结算序列 ⇒ 同证据）→ 幂等（head 同容同证 NoOp 返回
  `WorkflowPublishOutcome{idempotent=true}`）→ 追加 `DryRunPassed` + 证据的版本记录。
  门禁失败**不触碰库**（head 不变、无 Rejected 记录），仅以事件与错误可见；该 API 是
  宿主 API，模型不可直达（`W-04`）。`publish_workflow` 维持宿主信任边界原始路径
  （`NotValidated` 缺省、无事件）。
- Publish 审计事件：`WorkflowPublishProposed`（workflow_id、ir_digest、source_run_id）/
  `WorkflowPublishApplied`（含 evidence 与 dry_run_id）/`WorkflowPublishRejected`
  （机器可读原因码 `validation-failed|gate-run-failed|publish-dryrun-failed|
  append-failed`）；会话级（无 Run 上下文）。源 Run 绑定与门禁 Run 绑定经事件审计
  承载，证据摘要保持内容派生。
- Executor 路由（设计 §7）：捕获 = 调用线程互斥下快照；编译/归纳 = 调用线程纯函数；
  门禁驱动 = 复用 `execute_run` 宿主同步路径（不得在持有宿主关键锁的上下文调用）。

## App Model 与导航（`workflow_navigation.hpp`，M12，DEC-027/028）

- `AppModel`：UI 状态图公共契约（v1，内容寻址 digest）——状态节点
  （`AppModelState`：id + 层次描述 page/modal/context + summary + 置信度）与迁移边
  （`AppModelTransition`：id、from/to、action（保留成员 `"tool"`，与 ToolCall 步骤同一
  约定）、可选 guard（v1 谓词 DSL 复用）、代价向量 `NavigationCosts`、置信度）。
  `app_model_to_json/from_json/parse` 往返无损；未知字段、悬垂引用、重复 ID、越界数值
  与 `AppModelLimits` 上限 fail closed（`AppModelError` 确定性错误码）；
  `validate_app_model` 与解码同源（结构构造模型同受检）；`app_model_digest` 同内容同
  digest。
- `ConfidenceRecord` + 纯函数（DEC-027 §2）：`note_transition_outcome`（拉普拉斯平滑，
  成功/失败分别单调推高/压低）、`apply_confidence_decay`（自 `last_verified_ms` 起指数
  衰减，单调不增、`Δt<=0` 或零半衰期为 NoOp、不动计数与时间戳）、`needs_exploration`
  （阈值判定）。时间由调用方传入，同输入同输出（投影可从事件重建，`W-03`）。
  `source` 是封闭集 `host|agent|trajectory` 的溯源标注，不构成授权（`RULE-09`）。
- `plan_navigation(model, from, to, profile, context, options)`：确定性 Dijkstra 纯函数。
  代价 = `NavigationCostProfile` 权重线性和（权重是配置，缺省全 1 为**暂定默认值**，
  未经目标平台校准，`RULE-10`）；guard 以谓词上下文求值，`NotSatisfied` 计
  `guards_blocked`、`NotEvaluable` 计 `guards_unevaluable`（均使边不可用但分开披露）；
  等代价按边序列 `(edge_cost, edge_id, to_state)` 字典序打破平局；`agent_required` 边
  缺省不可用（`allow_agent_edges` 为宿主保留口）；`max_edge_evaluations`（缺省 4096）
  与 `max_path_edges`（缺省 64）预算（`RULE-08`）；`NavigationError` 区分未知端点、
  同状态空路径、无路径（消息携带 guard 计数，可分辨图不连通与 guard 全挡）与预算
  超限；`NavigationPlan.plan_digest` 为边 ID 序列的规范化 digest。
- `ScreenStateProvider` / `ScreenStateSnapshot`（DEC-027 §3）：宿主侧 UI 状态识别
  边界——宿主决定如何得出状态名（Accessibility/OCR/VLM/人），Core 只消费快照
  `{state_id, observed_at_ms}`；回调在驱动/调用线程同步执行，**必须廉价非阻塞**；
  缺席或返回空时一切依赖当前状态的判定 fail closed。
- `WorkflowRuntime::set_navigation_context(model, provider)` / `set_app_model(model)` /
  `app_model_snapshot()`：安装/重装（如衰减后内容）/读回置信度演化的投影。模型必须
  过 `validate_app_model`（fail closed，`Result<void>`）。
- `set_navigation_world_facts(binding)`：在已安装的导航上下文中绑定宿主的世界事实
  查询、授权探针、观察请求和实际观察识别器。Runtime 按安装时的 AppModel 内容摘要
  构造应用 scope。事实失效或未获读屏佐证时，会主动观察并依识别结果规划。
  到达验证也使用新观察。工具派发前复核世代和授权。见[宿主接入](durable-memory-host.md#导航重新观察)。
- Navigate 步骤解析（DEC-028 §3）：准入——`arguments["target"]` 必须解析为非空字符串
  （`NavigateTargetInvalid`）；派发策略额外要求导航上下文已安装（否则维持 M9 的
  `navigate-unresolvable` 拒绝；policy patch 切入派发策略的门禁同条件放松）。执行——
  读屏（缺席 `navigate-no-screen-state`）→ 目标已声明
  （`navigate-target-unknown`）→ 规划（失败原因码透出 `navigate-no-path`/
  `navigate-budget-exceeded` 等）→ 逐边经工具注册表派发（同 ToolCall 通道与 schema
  校验、计入 Run 步预算、同一取消探针）→ 每边后读屏到达验证
  （`navigate-arrival-unverified`，禁盲目重发边动作，恢复钩子照常）→ 步级
  verification 谓词在到达后求值。置信度按边成败回写投影（纯函数，互斥下更新、事件
  锁外发射）。
- `screen_state` 谓词绑定（设计 §4.1 兑现）：快照存在时谓词上下文注入
  `screen_state:<state_id>`（true，仅当前状态）与 `screen_state:current`（ID 字符串）；
  Provider 缺席时不注入任何条目，全部 `screen_state` 谓词维持 `NotEvaluable`
  （fail closed 不变）。
- DryRun 语义：不派发边动作、不回写置信度；有导航上下文时执行**真实规划**并以
  `WorkflowNavigationPlanned` 留痕，规划失败即步失败（`publish_validated` 门禁因此对
  导航可达性有约束力）；无上下文维持 M9 形状规划结算（`planned navigation`）。
- 导航事件（DEC-028 §4，v1 闭集扩展两员，State 类）：
  `WorkflowNavigationPlanned`（run/step、from/to、edge_count、plan_digest、total_cost、
  guards_blocked/unevaluable；DryRun 与派发策略都发）与
  `WorkflowNavigationObserved`（run/step、transition_id、from/to、success、回写后
  confidence；仅真实派发后发）。OfflineReplay 识别且无副作用。
- `WorkflowRuntimeConfig` 新增：`nav_cost_profile`（权重）、`nav_max_edge_evaluations`、
  `nav_max_path_edges`（预算）。
- Executor 路由（设计 §7）：规划 = 调用线程纯函数；读屏 = 宿主回调（同步、无锁调用，
  宿主保证非阻塞）；边动作派发 = 复用步骤执行 `submit_auto` 通道（计入步预算）；
  置信度回写 = 调用线程互斥下投影更新。

## Memory 四类组织与学习闭环（`workflow_learning.hpp`，M13，DEC-029/030）

- `MemoryDomain`（封闭集 `environment|user|procedural|episodic`）：`MemoryKind` 之上的
  确定性全映射 `memory_domain_of`（与 DEC-014 §10.2 逐行一致）与逆视图
  `memory_kinds_of_domain`（供 `MemoryQuery::kinds` 域级过滤）。组织视图而非新存储分层：
  不新增表、不改变 `IMemory` 与 M4 的 scope/ACL/审批规则；域不承载授权（`RULE-09`）。
- 学习契约（DEC-029 §2–§4）：`WorkflowEpisodeRecord`（终态 Run 的结构化情景：身份、
  钉住 digest、有效策略、outcome、失败签名、升级/检查点计数）、
  `WorkflowRecoveryLesson`（失败签名 + 恢复动作序列 + 恢复完成；只在观察到成功恢复后
  记录）与 `WorkflowFailureSignature`（消毒标识符：`[A-Za-z0-9._:-]`、≤128，超集字符
  fail closed）。JSON 往返无损；未知字段/版本/枚举、空 ID、负计数与
  `WorkflowLearningLimits` 上限（`RULE-08`）全部 fail closed（`WorkflowLearningError`
  确定性错误码）；内容寻址 digest；确定性 ID 派生（SHA-256 前 16 字节，mutation-id
  幂等友好）。
- 纯转换：`episode_to_memory_record` / `recovery_lesson_to_memory_record` 产出
  `kind=Episode|RecoveryLesson`、`verification=Verified`、`confidence=1.0`（「发生过」，
  不是「有用」）、事件 provenance 的 `MemoryRecord`（时间由调用方传入）；
  `recovery_lesson_from_record` 只接受 canonical statement 并对其他文本 fail closed。
  statement 只含 ID/digest/枚举/原因码/计数器（DEC-022 §5 同源脱敏面）。
- `failure_retrieval_query(signature, scope, limits)`：确定性查询构建——kinds 恒为
  `{Episode, RecoveryLesson}`、exact_terms 为签名标识、无 embedding 腿；检索条数/
  token/deadline 缺省 8/1024/250ms（**暂定默认值**，未经目标语料校准，`RULE-10`）。
- `WorkflowRuntime::set_learning_context(memory, scope, limits)`（DEC-030 §1）：安装即
  启用学习闭环；scope 拒绝 `User`（Episode/Lesson 是自动运行经验，User 域保持人工审批
  通道）；未安装时一切学习路径 NoOp（M12 行为不变）。
- 结算期 Episode 记录（DEC-030 §2）：非 DryRun 终态在结算线程同步写入（溯源锚点 =
  `WorkflowRunSettled` 事件 ID；无事件存储则无可锚定记录，按设计跳过）；DryRun 跳过
  （设计行为，无事件）；写失败不影响已结算终态，转诊断计数器与
  `WorkflowEpisodeRecorded`（failed + 原因码）。
- 失败检索（DEC-030 §3、DEC-137）：仅失败驱动升级在驱动线程按当前版本与失败签名先查
  `RecoveryLesson`，再用剩余条数、文本额度和软截止查询 `Episode`。结果经
  `agent_continuation().relevant_lessons` 暴露。故障计入诊断，保留已取得的有效结果。
  检查点让渡不查询。退出本次等待、学习绑定变化或载体撤回后丢弃迟到结果。
- `WorkflowRuntime::record_recovery_lesson(run_id)`（DEC-030 §4）：宿主专用（不注册为
  模型工具，`W-04`）；准入 = `Completed` + 非 DryRun + 失败升级计数 > 0 + 学习上下文
  已安装；恢复动作 = 最后一次失败升级后应用的 patch（patch_id/digest/目标摘要，无
  参数值），无 patch 时 `resumed_without_patch`；同 run mutation-id 幂等；失败对调用方
  可见（`Result` 错误）+ `WorkflowLessonRecorded` 审计。
- 学习事件（DEC-030 §5，v1 闭集扩展两员，State 类）：`WorkflowEpisodeRecorded` 与
  `WorkflowLessonRecorded`（run/workflow、digest、outcome=recorded|failed、原因码）。
  OfflineReplay 识别且不调用 IMemory；学习投影按 DEC-030 §5 配方从事件流重建
  （`W-03`）。
- Executor 路由（设计 §7）：episode/lesson 写与失败检索均为同步 IMemory 门面调用
  （后端自路由 store worker，M4 §17）；无新任务类别、timer 或私有并发；关闭顺序不变。

## 当前技能记忆

宿主在串行控制面管理 `SkillPublicationRegistry`，并用 `sync_skill_procedure_index`
将发布投影写入当前学习 scope。用精确技能名读取时，可指定预期描述符摘要。

```cpp
auto memory = workflow.recall_skill_procedure(
    skills, "workspace.export_notes", check_current_skill_access, expected_descriptor_digest);
```

`check_current_skill_access` 是宿主的有界授权探针，接收精确 `MemoryScope` 和技能名，
读取前后检查当前访问权。读取期间学习绑定发生变化时返回 `InvalidState`，授权失效返回
`PermissionDenied`。未发布、已撤回、版本不符或当前记忆尚未同步时返回空。旧记录仍可按
自身权限查证。宿主从已授权注册表解析后续执行入口。见
[DEC-134](../decisions/DEC-134-current-skill-procedure-recall.md)。

SQLite 可以在宿主分别配置的学习 scope 内同步同一发布。新投影的记录和写入 ID 都绑定
完整 scope。旧投影保留原 ID，当前读取先查新 ID，缺失时在同一 scope 查旧 ID。
已擦除的投影仍保留幂等回执，重复同步不会恢复同一发布版本。已有自定义 `IMemory`
后端沿用旧身份，支持独立写入需实现 `apply_add_with_legacy_identity`。见
[DEC-135](../decisions/DEC-135-scoped-skill-procedure-writes.md)。

## 按版本读取恢复经验

宿主从工作流版本和已知失败构造 `RecoveryLessonKey`，使用 `recall_recovery_lessons`
查询当前学习 scope。缺少步骤 ID 或类型只匹配对应字段为空的旧经验。

```cpp
const RecoveryLessonKey key{workflow_id, ir_digest, failed_step_id, step_kind, reason_code};
auto lessons = workflow.recall_recovery_lessons(key, check_current_recovery_access);
```

`check_current_recovery_access` 接收 scope 和完整失败键，在读取前后校验权限。学习绑定
变更时旧结果失效。查询使用现有学习检索额度，返回记录 ID、来源事件和检索状态；结果仍需
宿主按当前运行约束解释。自动失败升级使用同一精确查询，并以剩余额度补充 Episode。
同步后端耗时受后端约束，软截止耗尽后停止启动后续查询。见
[DEC-136](../decisions/DEC-136-exact-recovery-lesson-recall.md)、
[DEC-137](../decisions/DEC-137-exact-recovery-during-escalation.md)。

## 记录和读取技能提示

技能工具调用成功后，宿主可用结果中的 `run_id` 为当前发布保存一条 `SkillHint`。
源 run 必须在当前学习绑定内完成并已有结算事件。提示上限为 512 字节，经保留与指令形态
检查后作为 `Observed` 记录保存。重复提交同一来源会返回第一次写入的回执。
沿单范围接线时，允许的学习 scope 为 `TaskSkill`、`Task` 和 `Session`。宿主也可以绑定
独立的 `SkillEnvironment`。

```cpp
auto receipt = workflow.record_skill_hint(skills, skill_name, skill_run_id, observation,
                                          check_current_hint_access);
auto hints = workflow.recall_skill_hints(skills, skill_name, check_current_hint_access);
```

授权探针收到精确学习 scope、技能名及读或写操作。读取按当前发布摘要标签过滤，可传入
预期摘要以约束版本。已撤回或换版的提示可在原范围内做历史查证。见
[DEC-138](../decisions/DEC-138-evidenced-skill-hints.md)。

宿主需要汇总候选处置时，可在已有 Executor 作业内调用 `record_skill_hint_candidate`。

```cpp
auto candidate = workflow.record_skill_hint_candidate(
    skills, skill_name, skill_run_id, observation, check_current_hint_access, operation);
// Result 错误表示准入失败，成功时由 consolidation.entries 查看候选处置。
```

报告提供候选记录 ID 和 `ConsolidationReport`，可区分首次生效、幂等重放及策略拒绝。
候选 ID 在策略拒绝时也可用于关联处置。即使重放旧回执表示成功，源记录仍可能已擦除。
进入授权检查前和提交前检查 `operation` 的取消与截止。见
[DEC-163](../decisions/DEC-163-skill-hint-candidate-report.md)。

宿主也可开启 `WorkflowRuntimeConfig::durable_skill_hint_sources`，用支持索引切片
和进程崩溃持久性的事件库保存技能调用证据。宿主从原获准任务流中按
`WorkflowRuntime::kSkillHintSourceEvent` 读取来源。续跑时重开原事件库和记忆库，
恢复学习范围与当前技能目录。操作上下文携带原任务、会话与本次作业的期限。

```cpp
const WorkflowRuntime::SkillHintSource source{
    event.runtime_id, event.session_id, *event.task_id, event.session_sequence, event.event_id};
auto candidate = workflow.record_settled_skill_hint_candidate(
    skills, original_events, source, observation, check_current_hint_access, operation);
```

此入口使用原成功结算作为提示的溯源，复核原事件位置、学习范围和当前技能发布。
原事件库由调用者显式提供，恢复期间可继续使用当前 Runtime 的事件库。宿主在同一授权边界
处理来源撤回、技能目录更新和擦除。提示文本由宿主提供，仍按原
规则校验。证据提交失败可从 WorkflowRuntime 关停诊断查询，原技能调用保留其结果。
见 [DEC-222](../decisions/DEC-222-durable-skill-hint-source.md)。

### 按原会话推进持久技能提示

调用 `advance_settled_skill_hints` 可以从原会话发现多项已结算技能来源。作业上下文
填写原会话、操作 ID 和截止时间。每个候选回调收到其实际载体任务。宿主按原 Runtime、
会话和学习 scope 独占推进，重开时使用原事件库和记忆库。封闭的结算范围可传
`through_sequence`，同一恢复周期使用相同上界。

```cpp
auto job = executor.submit_auto([&] {
    return workflow.advance_settled_skill_hints(
        skills, original_events, original_runtime, session_operation, authorize_source,
        provide_skill_hint, {.limit = 8, .through_sequence = settlement_through});
});
auto page = job.get();
```

宿主授权原会话，并单独核对每个来源和目标的当前授权。提供器在结算和版本复核后取到
`SettledSkillHintEvidence`，可以给出提示、明确无候选或返回错误。提供器应当有界并响应
操作取消，故障续跑时可能再次调用它。返回的 `Candidate` 保留原写入处置和回执，
`NoCandidate` 表示明确无候选，`Obsolete` 表示原发布已撤回或换版。整页处置成功后
保存 `committed_through`，并报告范围内是否还有后页。见
[DEC-223](../decisions/DEC-223-durable-skill-hint-source-pages.md)。

### 跨会话发现待续技能来源

开启持久技能来源后，成功调用先登记当前学习范围的原 Runtime 与会话，再提交原任务的
技能来源。重启后的宿主可按当前获准学习范围调用 `pending_settled_skill_hints`。
发现作业只填写操作 ID 和截止时间。宿主提供每个原会话的当前授权。

```cpp
auto job = executor.submit_auto([&] {
    return workflow.pending_settled_skill_hints(
        original_events, discovery_operation, authorize_session,
        {.after_sequence = directory_after, .through_sequence = directory_through, .limit = 8});
});
auto pending = job.get();
```

结果的 `next_sequence` 与 `snapshot_through` 位于学习范围目录内。宿主按该目录水位分页，
下一轮从目录起点重扫，发现已登记会话中新提交的来源。每项的 `through` 位于原会话内，
可交给 `advance_settled_skill_hints`。原流超出本轮探测窗口时，宿主可继续按该水位分页。
某个已授权会话的读取错误随该项返回。

早期日志可继续按原会话消费，也可由宿主持有一条已授权的原来源，调用
`register_skill_hint_recovery_source` 幂等补登目录。见
[DEC-224](../decisions/DEC-224-durable-skill-hint-session-discovery.md)。

### 周期推进技能提示恢复

`SkillHintRecoveryPoller::start` 在宿主已有的 Executor 上启动恢复，并固定当前学习
绑定。每次到期通过 `refresh_access` 取得当前的会话及来源授权。宿主尚未取得授权时，
可以返回空值暂停本轮。每次最多读取一页会话目录，每个获准会话最多消费一页来源。

```cpp
auto recovery = SkillHintRecoveryPoller::start(
    executor, workflow, original_events, skills, refresh_access, provide_skill_hint,
    observe_skill_recovery, {.interval = std::chrono::seconds{1}});
// 外部 owner 在关闭 WorkflowRuntime、原事件库和 Executor 前排空推进器。
auto closed = recovery.value()->close();
```

一个会话失败时，其余会话可以继续。原会话的游标仍由写入路径持久化，重启从目录起点
复查。会话结果由观察回调提供，`status()` 提供完成页数、授权暂不可用次数、回调重叠
及 Executor 派发失败。授权、提示提供器和观察回调需有界，取消时应及时返回。改绑前由
宿主排空旧推进器，再为新绑定启动。关闭超时后保留依赖，并由外部 owner 继续排空。
见 [DEC-225](../decisions/DEC-225-periodic-skill-hint-recovery.md)。

## 按环境隔离技能记忆

宿主可在 `set_learning_context` 的第四个参数传入已授权的 `SkillEnvironmentKey`。
地址由租户、`Work` 或 `Social` 域及环境的内部稳定 ID 组成。事件 scope 与技能环境
需要属于同一租户。

```cpp
const SkillEnvironmentKey environment{principal.tenant_id, SkillEnvironmentKind::Work, workspace_id};
auto bound = workflow.set_learning_context(memory, authorized_episode_scope, limits, environment);
```

发布投影、技能提示和恢复经验使用该环境 ID 派生的 scope，Episode 继续使用事件 scope。
读取授权探针收到实际技能环境 scope。宿主可以用 `skill_environment_key_of` 解出地址，按
当前环境策略授权。改换环境、事件 scope 或后端后，已接纳的运行仍可执行，其经验读取和
写入会失效。没有传入环境时使用现有单范围接线。见
[DEC-139](../decisions/DEC-139-environment-scoped-skill-memory.md)。

## Workflow 恢复编排（`workflow_recovery.hpp`，M14，DEC-031）

- `WorkflowRecoveryOrchestrator`（Core，`mira_workflow` 目标内）：把一次失败升级变成
  有界工作单元——脱敏上下文装配与 lesson 三层过滤 → 一次有界模型请求（归属载体
  Task）→ 四动作闭集决策解析 → 经既有 `patch_run`/`resume_run`/`cancel_run` 出口提交 →
  `WorkflowRecoveryAttempted` 审计事件。依赖 `WorkflowRuntime`/`ModelGateway`/
  `MiraRuntime`/`IEventStore` 公开接口，不接触平台 API 与 `IMemory`；由宿主装配，
  唯一触发面是通知（`attempt_recovery` 同步原语 / `start_recovery_tracked`
  异步面，后者经 `submit_auto` 承载并受 `max_concurrent_attempts` 约束）。
- 每次异步准入返回独立 `WorkflowRecoveryHandle`。工具/模型异常经安全结果结算，
  `handle.wait(timeout)` 可重复读取同一尝试，超时可继续等待。其 `attempt_id`
  同时是本次审计 envelope 的 EventId，即使两次未推进 attempt ordinal 也可区分。
  兼容 `start_recovery` / `wait_recovery(run, timeout)`，按 Run 等待读取最新一次
  已接受的尝试。未知 Run、饱和或 Executor 拒绝在启动入口返回错误。
- `WorkflowRecoveryConfig`（构造时 fail closed：零/负值、空 profile 拒绝）：
  `max_attempts_per_run`（默认 8，耗尽 `DeferredToHost`）、`model_call_deadline`
  （默认 30 s，经 `OperationContext.deadline` 传达，同时构成 shutdown drain 预算）、
  `max_decision_repairs`（默认 1，决策解析失败与 patch 拒绝共用）、
  `max_lessons_in_context`（默认 8）、`max_rationale_bytes`（默认 2 KiB）、
  `max_concurrent_attempts`（默认 1）、`max_tracked_runs`（默认 32，优先淘汰已终态
  Run）、`profile_id`（必填）。全部数值为**暂定默认值**（`RULE-10`），随
  `MNT-202609-28/29` 评估校准。
- 准入（阶段 1，全部满足才受理，拒绝确定性命名并审计）：Run 处于 `WaitingAgent`
  （否则 `not-waiting-agent`——迟到/重复通知的幂等出口）、无在途 attempt（否则
  `attempt-in-progress`，重复通知吸收不排队）、attempt 预算未耗尽（否则
  `attempt-budget-exhausted` 上交宿主）、追踪表未超限（淘汰终态 Run 后仍超限则
  `ResourceExhausted` 错误）。
- 前置状态检查（阶段 2）：载体 Task 经 `MiraRuntime::task_snapshot` 复核——
  `Recovering` 通过；`SuspendedForTakeover`/`TakeoverSettling` 出口 `takeover`
  （DEC-018：被接管任务不准入导向新自主动作的工作）；终态/其余状态出口
  `run-state-changed`（fail closed，不猜测）。
- 上下文装配（阶段 3）：`agent_continuation` 的脱敏投影（run/workflow/digest、当前
  步骤、失败 safe 摘要、已结算步骤历史、pending_decision、`escalations` 计数）；
  **有效参数缺省只透出名称、值类型与 SHA-256 前 16 hex 内容摘要，不透出值**，宿主可经
  `WorkflowRecoveryHooks::project_parameters` 提供白名单投影。lesson 三层处理：
  解析层（`workflow_episode_from_json`/`recovery_lesson_from_json`，失败即丢弃并计数
  fail closed）、失效层（`workflow_id` 或 `ir_digest` 漂移判失效，无跨版本复用开关）、
  预算层（按 runtime 返回序截取 `max_lessons_in_context`，不重排）。过滤计数
  `lessons_offered/stale/unparseable/kept` 全部进入审计事件。
- 模型请求（阶段 4）：归属载体 Task（`carrier_task_id`/`carrier_task_epoch`，宿主
  `TaskAdmissionGate` 对恢复请求与普通请求施加同一准入；epoch 隔离迟到响应）；每
  attempt 至多 `1 + max_decision_repairs` 次请求；不暴露工具
  （`ToolChoice::None`，恢复请求不得成为触达其他能力的旁路，`W-04`）；协作取消经
  `OperationContext.cancellation_requested` 探针（`cancel_recovery`/`shutdown` 置位；
  检查点在请求前、每次修复回合前、决策执行前）。
- 决策 schema `mira.workflow.recovery-decision.v1`
  （`workflow_recovery_decision_schema()`，通过 `gate_schema_subset`）：四动作闭集
  `patch_and_resume|resume|cancel|need_user`；`patch_entries` 形状同 `patch_workflow`
  并经 `parse_workflow_patch_entries` + `validate_workflow_patch_entry` 先期校验
  （`patch_and_resume` 必须非空、其余动作不得携带）；`used_lessons` 为审计引用
  （不构成任何权限，`RULE-09`）；`rationale` 有界（≤ `max_rationale_bytes`）且
  **不进入任何事件**。解析失败（Malformed/Ambiguous/NoExecutableOutput/Incomplete/
  ContentFiltered/Failed/ToolProposals）进入修复回合（携带 violation 摘要重新请求），
  耗尽后 `DeferredToHost`（`decision-invalid`）；`Refused`（模型拒答）不消耗修复回合
  直接 `decision-invalid`。
- 决策执行（阶段 6，提交前重核 `run_snapshot`：状态非 `WaitingAgent` 出口
  `run-state-changed`，`run_epoch` 与采样不一致出口 `epoch-advanced`——迟到模型响应
  不可能作用到已变化的 Run，`RULE-03`；自身的 patch 提交合法推进 epoch 后基线更新）：
  `patch_and_resume` = `patch_run`（生成 patch_id）成功后 `resume_run`（patch 拒绝进入
  修复回合，耗尽 `DeferredToHost`（`patch-rejected:<code>`）；resume 拒绝
  `resume-rejected`）；`resume` = 直接 `resume_run`；`cancel` = `cancel_run`（幂等）；
  `need_user` = 不动 Run，`DeferredToHost`（`decision-need-user`，不升 `WaitingUser`
  决策点）。
- `WorkflowRecoveryOutcome` 五值闭集（`workflow_events.hpp`）：
  `PatchedAndResumed`/`ResumedWithoutPatch`/`CancelRequested`（改变了 Run，经既有出口）；
  `DeferredToHost`（请宿主决断）与 `Aborted`（外部条件终止：cancelled、takeover、
  shutdown、run-state-changed、epoch-advanced、model-unavailable、resume-rejected、
  not-waiting-agent/attempt-in-progress）共同不变量：**Run 保持 `WaitingAgent`**。
- 审计事件 `WorkflowRecoveryAttempted`（v1 闭集扩展，State 类，
  `mira.workflow.recovery-attempted.v1`，未知字段 fail closed）：run/workflow、ordinal、
  载体 task_id、outcome、reason_code、可选 decision_digest/patch_id/model_request_id、
  lesson 过滤计数——全链路关联键（ModelRequestPrepared 事件 → 决策 digest → patch 三
  事件 → Run 升级上下文）。事件发射在编排器互斥锁外，失败转诊断计数器（结果不受
  影响）；宿主回调 `on_attempt_settled` 异常隔离转诊断。
- `WorkflowAgentContinuation` 增量字段（DEC-031 §7）：`carrier_task_id`、
  `carrier_task_epoch`、`run_epoch`、`escalations`——既有 RunRecord 内部值透出，源码
  兼容（同 DEC-030 `relevant_lessons` 先例）；`enter_waiting_agent` 在载体进入
  `Recovering` 后刷新缓存的 task epoch，保证透出值为当前值。
- 生命周期与关闭（设计 §7）：编排器互斥锁为叶子锁（runtime/gateway/控制面/事件调用
  在锁外）；`shutdown()` 拒绝新通知 → 置位全部取消 → 有界 drain 在途 future（预算 =
  `model_call_deadline × (2 + max_decision_repairs) + 2 s`）→ 报告
  （clean/cancelled/drained 与诊断计数器）；编排器是 WorkflowRuntime 的任务生产者，
  必须在其之前完成 `shutdown()`；若排空超时继续保留依赖并重试，析构等待已接受的
  工作释放。Verify 归运行时（resume 后每步验证照常）、lesson 记录
  归宿主（`record_recovery_lesson` 不变，DEC-030 §4）。

## 普通会话执行到草稿（`workflow_trajectory_capture.hpp`）

`capture_conversation_trajectory` 读取宿主有权访问的同一 Session / Task /
epoch 的有界 ConversationLoop 事件。完整成功终态中，每次工具成功须有匹配
的 OperationId、已获准保留的原始 JSON 实参（序列化后须匹配执行 digest），以及
宿主验证事件。返回轨迹和对应的执行、验证、结算 EventId，可交给现有编译器。
缺页、失败、缺证据、取消和超时均通过 Result 报告。宿主管理 EventStore 的读取
生命周期，并负责验证证据真实、权限有效和保留内容经过审查。输出需要产品审阅和
Workflow 版本发布门禁，不能从仅存摘要的旧历史还原实参。

## 兼容性与限制

### 显式恢复输出协议（DEC-117 / M14-08）

见 [DEC-117](../decisions/DEC-117-recovery-output-mode.md)。

WorkflowRecoveryConfig.decision_output_mode 默认 StrictJsonSchema，也可显式指定
JsonObject 或 Text；StrictFunctionTool 拒绝。非严格模式提供同一决策 schema 的系统
约束，仍无工具授权；Text 的 canonical response 会再次调用同源本地 schema parser，
只有通过 schema/决策解码/patch/权限/epoch 校验才可续跑，不能将纯文本当命令。
不会因服务端拒绝而自动切换协议。Messages 目前只映射 Text，宿主应据此选择模式。

max_output_tokens 为 128～8192，默认 2048；thinking 可显式 Disabled/Adaptive，否则
沿模型默认。期限、尝试数与修复预算仍独立。实际模型质量和目标环境必须另外验收。

- IR 的 minor 升级要求 reader 升级（未知字段不跳过）；这是本模块相对通用事件 schema
  更强的承诺。
- `Navigate` 解析与 `screen_state` 谓词自 M12 起落地（DEC-028）：**前提是宿主安装了
  导航上下文**（App Model + ScreenStateProvider）。未安装时 dispatching 策略仍在创建
  Run 时拒绝含 Navigate 步骤的定义（`navigate-unresolvable`），DryRun 维持形状规划，
  全部 `screen_state` 谓词维持不可求值（fail closed）。UI 状态识别本身始终在宿主侧
  （DEC-011）；代价权重与置信度参数（缺省全 1 / 半衰期由宿主传入）为暂定默认值，
  未经目标平台校准（`RULE-10`）。
- `Strict` 为 IR 未声明默认策略时的默认值（DEC-019/020，暂定状态已于 M9 冻结）。
- Workflow 库与 Run 表为进程内投影（EventStore 仍是权威记录）；SQLite Workflow Library
  存储与跨进程续跑未交付（`RISK-2026-038`）。publish 门禁三事件自 M11 起为库变更提供了
  可审计事件流，持久化载体仍推迟。
- 自然语言 → patch 条目的解释编排（含三类目标判定）与 Workflow 定义/偏好两类目标属
  Agent 侧与后续阶段（DEC-024 §7）；M10 交付的是解释结果的机器侧闭环。定义级「本次 ->
  默认」的机器侧路径自 M11 起经轨迹编译与门禁入库承载（DEC-025 §2），其对话解释编排
  仍属 Agent 侧。
- Agent 工具调用轨迹的事件流自动抽取与「何时编译」的 harness 编排不在 M11（宿主构造
  入口与门禁已交付，编排属后续里程碑）。
- 异步驱动上限必须小于 Executor worker 数（一个驱动占用一个 worker 等待步 future）。
- 学习闭环自 M13 起落地（DEC-029/030）：**前提是宿主安装了学习上下文**
  （`set_learning_context`）且 Run 结算有事件溯源锚点（接了事件存储的
  `WorkflowRunSettled`）。未安装时学习路径全部 NoOp。失败检索为 exact+FTS 两腿的保守
  首期（无 embedding 腿、无召回质量声明，`RULE-10`）；`relevant_lessons` 是
  `WorkflowAgentContinuation` 的**增量字段**（旧消费者源码兼容，紧序列化消费者需留意）；
  Agent 对 lesson 的采纳编排属 Agent Harness 侧（数据面只到续跑上下文为止）。
- 恢复编排自 M14 起落地（DEC-031）：**前提是宿主装配编排器并传递升级通知**
  （`WaitingAgent` 不会自动触发模型请求；升级可经 drive 结果与载体 Task 的
  `Recovering` 转换观察）。模型修复质量不可预测（`RISK-2026-052`）：三层预算与
  `DeferredToHost` 上交为缓解，无 `MNT-202609-29` 对照证据前不宣称恢复率改善；
  参数投影缺省不带值可能降低修复质量（`RISK-2026-053`，宿主可经 hooks 放开白名单）。
  按 DEC-030 §2，Completed Run 的 Episode 不携带失败签名标识（`failed_step_id` 仅
  failure 结局记录），签名检索命中的 Episode 来自失败结局的 Run；成功恢复的经验经其
  Lesson 检索复用。`epoch-advanced` 出口在现行公开语义下为防御性守卫（`run_epoch`
  仅在状态转换时推进，状态检查已覆盖可观测竞态），保留 fail closed。

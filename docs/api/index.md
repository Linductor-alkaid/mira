# Mira API 手册

> 状态：Active
> 版本：0.1.0（对应 `Mira 0.1` 安装包）
> 更新日期：2026-11-25（确定性文本原语 `text_segmentation.hpp`；文件日志 v2 时间来源、Checkpoint 2.0 与离线宿主）
> 适用范围：`include/mira/` 全部公共头文件与随包安装的 CMake 目标

本手册按模块描述 Mira 的公共 API。实现细节、设计动机和状态机推导见
[设计文档](../design/mira_runtime_design.md)；能力声明与证据见
[发布说明](../releases/stateful-agent-beta.md)。

## 模块地图

受管记忆代理、完整请求预算准入、纠正/删除失效和关闭见
[记忆代理与最终准入](memory-agent.md)（M36/M30，DEC-101/107/109）。

`durable_memory_recovery_host.hpp` 可装配结算 Record、技能提示、世界事实和对话承诺的恢复消费者。
见[持久记忆宿主接入](durable-memory-host.md#装配持久记忆恢复宿主)。

单层子代理的宿主接线、模型工具、结果回流和关闭契约见
[受管子代理](subagents.md)（`mira/subagent.hpp`，M34–M35/DEC-099、DEC-100）。

| 页面 | 头文件 | 职责 |
| --- | --- | --- |
| [核心契约与 Runtime](core-runtime.md) | `core_contracts.hpp`、`runtime.hpp`、`runtime_baseline.hpp`、`action_journal.hpp` | ID、时间戳、错误模型、三层状态机、命令/操作生命周期、动作日志 |
| [环境与 Observation](environment-observation.md) | `environment.hpp`、`observation.hpp`、`coordinates.hpp`、`observation_pipeline.hpp`、`perception_history.hpp`、`adapters/` | `IEnvironment` 契约、Observation 快照、坐标变换、Simulator/Android/Replay 适配器 |
| [模型层与 Agent Loop](model-agent-loop.md) | `model_*.hpp`、`embedding_provider.hpp`、`reranker_provider.hpp`、`agent_loop.hpp`、`action_dispatcher.hpp`、`tool_executor.hpp`、`conversation_loop.hpp`、`conversation_log.hpp` | OpenAI-compatible Provider、路由/重试/熔断/预算网关、决策解析、离散闭环、Journal 输入派发、BuiltIn 工具边界、有限/持续会话循环、会话对话投影 |
| [人格配置](model-agent-loop.md#宿主管理的人格dec-120)、[人格建议](model-agent-loop.md#从用户消息提交人格建议) | `agent_persona.hpp`、`agent_persona_suggestion.hpp` | 宿主管理的生效版本、Gateway 准入和带原文证据的待审建议 |
| [六类记忆写入汇总](memory-agent.md#汇总六类写入结果)、[批量候选](memory-agent.md#按批处理六类候选) | `memory_recording_report.hpp`、`memory_recording_batch.hpp` | 类型化候选批处理、回执、幂等重放与入口错误 |
| [结算记忆恢复推进](interaction-coordinator.md#m30-memory-lifecycle) | `settled_memory_recovery.hpp` | 宿主分批发现与续跑、收取作业结果和可关闭的周期调度 |
| [Workflow 契约](workflow-contracts.md) | `workflow_ir.hpp`、`workflow_run.hpp`、`workflow_versioning.hpp`、`workflow_events.hpp`、`workflow_tools.hpp`、`workflow_compiler.hpp`、`workflow_navigation.hpp`、`workflow_learning.hpp`、`workflow_runtime.hpp`、`workflow_recovery.hpp` | Workflow IR 序列化与校验、参数绑定、WorkflowRun 状态视图与转换表、资产版本化、事件载荷、操作 Tool 规格、执行/介入/编译/导航/学习/恢复编排各层 |
| [事件、Checkpoint 与恢复](events-recovery.md) | `event_store.hpp`、`artifact_store.hpp`、`json.hpp`、`replay.hpp`、`task_checkpoint.hpp`、`task_recovery.hpp`、`state_store.hpp` | EventStore 事实源、Artifact 存储、崩溃恢复规划、SQLite 参考后端 |
| [持久会话片段](durable-memory-host.md#持久会话片段索引) | `sqlite_conversation_index.hpp`、`context_retrieval.hpp` | 固定水位重建、按会话全文检索、联合擦除 |
| [社交对象目录](durable-memory-host.md#社交对象目录)、[来源账号](durable-memory-host.md#按来源账号定位交谈对象)、[消息证据](durable-memory-host.md#索引社交消息证据)、[擦除恢复](durable-memory-host.md#社交记忆擦除恢复) | `sqlite_social_directory.hpp` | 环境内身份、精确账号与画像查找、消息发言者证明及跨库擦除恢复 |
| [社交消息参与者](durable-memory-host.md#解析当前发言者和引用对象) | `sqlite_social_directory.hpp` | 当前发言者、账号提及、引用消息和带歧义的正文别名候选 |
| [社交正文引用提取](durable-memory-host.md#自动提取正文中的对象引用) | `social_mention_inference.hpp` | 从已索引消息推断正文中的名称和前序发言指代，返回证据候选 |
| [社交画像字段](durable-memory-host.md#社交画像字段)、[社交关系](durable-memory-host.md#社交关系断言) | `social_profile.hpp` | 字段和有向关系断言、来源与时态检索 |
| [世界事实](durable-memory-host.md#世界事实的新鲜度)、[从验证事件写入](durable-memory-host.md#从已提交的验证事件写入)、[按会话消费](durable-memory-host.md#按会话消费验证事件)、[周期消费](durable-memory-host.md#在宿主中周期消费世界事实) | `world_fact.hpp`、`world_fact_recording.hpp`、`world_fact_recovery_poller.hpp` | 环境与应用事实、证据写入及分页恢复、实体属性索引和新鲜度 |
| [目标与承诺](durable-memory-host.md#目标与承诺)、[派发回执](durable-memory-host.md#一次性目标的派发回执)、[目标兑现](durable-memory-host.md#按任务完成证据兑现一次性目标)、[重复计划](durable-memory-host.md#重复计划与触发回执)、[目标存储授权](durable-memory-host.md#目标存储授权) | `sqlite_goal_store.hpp` | 持久目标、派发、兑现、提醒与当前授权 |
| [从已结算终答记录承诺](durable-memory-host.md#从已结算终答记录承诺)、[从终答记录重复计划](durable-memory-host.md#从已结算终答记录重复计划) | `goal_commitment_recording.hpp` | 终答取证、一次性承诺批量接纳和重复计划创建回执 |
| [到期目标周期检查](durable-memory-host.md#周期检查到期目标和计划) | `goal_dispatch_poller.hpp` | 有界检查、按稳定 ID 交给宿主派发、回执及关闭 |
| [技能提示周期恢复](workflow-contracts.md#周期推进技能提示恢复) | `skill_hint_recovery_poller.hpp` | 跨会话发现、授权刷新、分页消费及外部关闭 |
| [日历及时区](durable-memory-host.md#日历及时区) | `goal_calendar.hpp` | 本地日期规则、固定时区快照和 UTC 触发时间 |
| [当前技能记忆](workflow-contracts.md#当前技能记忆) | `workflow_runtime.hpp`、`tool_skill.hpp` | 按当前授权、归属和发布版本查技能 `Procedure` |
| [按版本读取恢复经验](workflow-contracts.md#按版本读取恢复经验) | `workflow_runtime.hpp`、`memory_contracts.hpp` | 按当前归属、工作流版本和失败签名查 `RecoveryLesson` |
| [记录和读取技能提示](workflow-contracts.md#记录和读取技能提示) | `workflow_runtime.hpp`、`memory_consolidation.hpp` | 按已结算技能调用写入 `SkillHint` 并报告候选处置，按当前发布版本读取 |
| [按环境隔离技能记忆](workflow-contracts.md#按环境隔离技能记忆) | `skill_environment.hpp`、`workflow_runtime.hpp` | 工作或社交环境内的技能经验范围，事件与技能独立读写 |
| [确定性文本原语](context-memory.md#text_segmentationhpp确定性文本原语) | `text_segmentation.hpp` | 止于码点边界的 UTF-8 截断、无词典的确定性分词（词、汉字单字、相邻两字），供进程内词法腿与耐久 FTS5 索引共用（DEC-147） |
| [Context 与 Memory](context-memory.md) | `context_contracts.hpp`、`context_manager.hpp`、`context_retrieval.hpp`、`embedding_math.hpp`、`content_markers.hpp`、`verified_fact.hpp`、`memory_contracts.hpp`、`sqlite_memory_store.hpp`、`memory_consolidation.hpp`、`memory_embedding.hpp`、`provider_continuation.hpp`、`context_memory_supervisor.hpp`、`stateful_replay.hpp`、`context_curator.hpp` | 上下文预算与装配、Layer 1 检索召回（M17）、共享向量数值边界、长期记忆、consolidation、Provider continuation、supervisor、Working Context Curator（M21）与分析回放 |
| [安全与权限](security.md) | `security.hpp` | Principal、能力授权、风险分级、PolicyEngine、Human Confirmation、脱敏 |
| [交互协调层](interaction-coordinator.md) | `interaction_coordinator.hpp` | 主体级统一输入入口：输入信封与阶段、幂等台账、确定性路由裁决、Loop 输入汇、上下文归属、`mira.interaction.*.v1` 事件族（M28 / M29 / M30，DEC-068/102/106/107；含澄清回收、只读回补、恢复许可、P3 候选与记忆生命周期） |
| [受管文本收发](managed-conversation.md) | `managed_conversation.hpp` | 已认证收件、模型执行、任务结算、主动外发和生命周期（M37，DEC-282、DEC-284） |
| [Temporal Policy](temporal-policy.md) | `temporal_policy.hpp` | `TemporalHistory` 有界观测环、`ReactiveRule` schema v1（`mira.policy.rule.v1`）、`ReactivePolicyRuntime` 确定性评估与宿主显式归纳/采纳/测试/晋升生命周期（M26，DEC-037 Stage T1） |
| [World State 投影](world-state.md) | `world_state.hpp` | 会话世界状态确定性投影：前台/页面 `Believed`/`Stale`/`Unknown` 三态假设、有界存活实体表与变化环、六类输入 + 八个纯函数算子 + `rebuild_world_state` 重放重建、`mira.worldstate.v1` wire 与 `mira.world_state` 八码错误域（M27，DEC-041/DEC-046） |

普通常驻宿主从 [受管文本收发](managed-conversation.md) 接入。需要自定义调度、存储或平台集成时，
参阅对应模块手册。各入口的实际消费者和收敛判断见 [宿主接口审计](host-api-surface.md)。

## 通用约定

模型价格的显式注入、known/unknown 与取消结算的可运行参考见
[价格与预算宿主](model-price-host.md)。

路由累计值、命令拒绝和当前未决数的消费边界见
[Runtime 调度诊断宿主](runtime-scheduling-host.md)。

Workflow 终态、Layer 0 请求与持久化恢复规划的实际下游消费见
[三个离线组合宿主](offline-composition-hosts.md)。

### 错误模型

所有可失败操作返回 `Result<T>`（`core_contracts.hpp`）：

- `Result<T>` 持有值或 `Error`，二选一；`has_value()` / `operator bool` 判别，
  `value()` / `error()` 取用。
- `Result<void>` 只表达成功或错误。
- 对未激活的一侧调用 `value()` 或 `error()` 会抛出 `std::bad_optional_access`。
- `Error` 携带 `ErrorCode`（稳定枚举，如 `Cancelled`、`DeadlineExceeded`、
  `SafetyRejected`、`ExecutionUncertain`）、`domain`/`domain_code`（分层定位）、
  `retryable`、`safe_message`（已脱敏、可直接入日志）以及可选
  `diagnostic_artifact` / `operation_id`。
- 正常操作失败通过 `Result` 返回；调用方先判别结果再取用。

### 标识与时间

- 实体 ID 是强类型 128 位值（`RuntimeId`、`SessionId`、`TaskId`、`StepId`、
  `OperationId`、`EventId` 等），经 `MIRA_DEFINE_ID` 生成，支持 `generate()` /
  `parse()` / `to_string()`，nil 值可显式判别。
- `Timestamp` 同时携带 wall clock 与 monotonic clock 读数；时效判断用 monotonic。
- `EnvironmentEpoch` 由环境侧维护的单调计数：拓扑、权限或宿主会话任何不连续都会
  递增它并使旧坐标失效。

### Schema 与兼容性

- 可版本化数据结构携带 `SchemaVersion{major, minor}`；`validate_schema_version()`
  实现"current/previous 读取、拒绝更老 major 与未知更新 major"策略
  （[DEC-002](../decisions/DEC-002-public-contract-versioning.md)）。
- 未知字段解码为"未声明"而非错误；公共头文件不暴露 SQLite、TLS 库或平台类型。

### 并发与生命周期

- Mira 内部所有异步、阻塞 I/O、定时与维护任务由 Executor 承载；宿主是 Executor 的
  外部 owner（[DEC-001](../decisions/DEC-001-runtime-executor-ownership.md)）：由非
  worker 线程 `initialize()` 与 `shutdown(true)`。
- 取消是协作式的：`OperationContext.cancellation_requested` 与绝对 `deadline` 驱动；
  长操作在阻塞步骤之间轮询，deadline 不是抢占保证。
- 终态幂等：`TaskState`/`SessionState`/`RuntimeState` 的终态不可复活，迟到的完成
  按 `CompletionDisposition`（`Stale`/`Duplicate`/`NotFound`）丢弃。

### CMake 消费

```cmake
find_package(Mira 0.1 CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE Mira::core Mira::state_store)
```

常用导出目标包括 `Mira::memory_host`、`Mira::core`、`Mira::workflow`、`Mira::state_store`、
`Mira::simulator_adapter`、`Mira::android_adapter` 和 `Mira::net_transport`。图片与 TLS 适配器按
构建选项导出。`MiraConfig` 自动解析 `kairo 0.6` 与 `Threads` 依赖。
当前为 0.x（`SameMajorVersion`），无 API 稳定性承诺；消费方应钉住安装版本。

## 使用示例

仓库内提供两个编译进 CI 的示例：

- [`examples/minimal_consumer.cpp`](../../examples/minimal_consumer.cpp)：Simulator 观察
  与离散输入、`RuntimeBaseline` 生命周期。
- [`examples/stateful_agent_consumer.cpp`](../../examples/stateful_agent_consumer.cpp)：
  durable Checkpoint 与 Memory、确定性 consolidation、supervised 调度与关闭、
  分析回放；`seed/inspect <directory>` 验证独立进程恢复，显式目录保留数据，见
  [持久记忆宿主接入](durable-memory-host.md)。
- [`tests/consumer/`](../../tests/consumer/)：安装包最小外部消费者。

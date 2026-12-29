# 唯一宿主服务：ManagedConversation

> 状态：Active · 版本：1.0.0 开发契约 · 更新日期：2026-12-21 · 负责人：Mira Maintainers
>
> 工作项：[M46-04、M46-05](../plans/m46-conversation-capability.md) · 依据：[DEC-301](../decisions/DEC-301-conversation-cutover.md)、[DEC-321](../decisions/DEC-321-real-service-dependencies.md)

**B03 仍阻塞。M46-05 已删除临时线路，只能验证契约和拒绝启动。** 当前 [`open`](../../src/host/host_service.cpp) 固定返回 `ErrorCode::UnsupportedCapability`，不打开数据目录、不调用宿主回调、不创建服务或启动工作。以下是[公开声明](../../include/mira/managed_conversation.hpp)约定的使用方式，**不是**已通过的运行验收。旧版签名已撤，不迁移旧数据、不回退到独立循环。仅使用隔离的测试目录。

## 宿主交给 Mira 什么

链接 `Mira::memory_host`。外部所有者初始化 Kairo 后，将 `ServiceConfig` 交给 `ManagedConversation::open`；成功结果类型为 `std::unique_ptr<ManagedConversation>`。不能自行构造、传入另一套运行时或另开到期派发器。

| 配置 | 职责与限制 |
| --- | --- |
| `executor`、`data_directory`、`agent_id` | 借用已初始化的执行器，指定独占私有目录与稳定的 Mira 身份。不是对话窗口或联系人身份 |
| `routes`、`channel` | `HostRoute` 绑定认证来源、渠道和目的地。适配器按当前权限核对 `HostAccess`，凭据不进消息。不能用显示名、消息内容或原件引用证明身份 |
| `environment`、`models` | 交付 `IEnvironment` 与一份具名模型目录，不向宿主开放路由器或可写存储 |
| `outward`、`decision`、`task`、`memory` | 各自指定初始模型、是否自主选模和额外候选 |
| `tools` | `HostTool` 提供名称、说明、参数、资源和代次等元数据。声明不等于获准执行；Mira 负责准入与派发 |
| `memory_bytes`、`changed` | 文件字节预算和可选变化通知。通知仅提醒重新查询，不表示受理或送达；不得阻塞回调 |

[M46-04b](../plans/m46-conversation-capability.md) 的内部装配要求 `memory_bytes` 为正且满足 SQLite 容量要求。记忆库与事件日志各有该字节上限，不是目录总限额。公开入口仍未启用。

### 一份模型目录，四个角色各自选择

[M46-04c](../plans/m46-conversation-capability.md) 已在服务内部装配。以下示例填充已有的 `ServiceConfig config`，`make_*` 是宿主提供的无参工厂；公开 `open` 仍被阻塞，不会调用这些工厂。

```cpp
config.models = {{"chat", "低延迟交互", make_chat},
                 {"planner", "复杂规划", make_planner},
                 {"worker", "常规执行", make_worker},
                 {"notes", "记忆整理", make_notes}};
config.outward  = {"chat", true, {"planner"}};
config.decision = {"planner"};
config.task     = {"worker", true, {"planner"}};
config.memory   = {"notes", true, {"worker"}};
```

`ModelEntry{key, description, create}` 的键是部署内唯一、跨启动稳定的非空名字。键和说明可被模型看到，不能含凭据。`AgentModelConfig{initial, autonomous_selection, candidates}` 的初始键始终可选，额外候选无需重复它。四个角色可以指定同一个键，见 [memory_chat](../../examples/memory_chat.cpp)。

- 对外和决策模型需支持函数工具，任务还需严格 JSON Schema；记忆只需严格 JSON Schema，不使用业务工具。示例中的 `planner` 因可执行任务，须同时支持两者。
- 默认不自主换模。启用且有多个选项时，对外、决策和任务用 `list_models` 查看自己当前的模型及候选说明和能力，用 `select_model({"model":"…"})` 选择。记忆角色在[原整理提案](memory-agent.md)中选择，不额外推理。
- `task` 有多个选项时，决策可在 `create_task` 的 `model` 指定其中一个，省略则用任务初始键。即使任务不允许自主切换也能指定。每个任务独立，不改变其他任务或后续新任务的默认值。
- 选择从下一次请求生效，沿用原上下文与工具结果；不改变在途请求及其重试，不因推理失败自动换源。重开同一部署时按角色或任务 ID 恢复显式选择，已撤回的选择清除并改用当前初始键，重新提供也不会自动切回。这不代表未完成任务会自动续跑。

### 工厂与推理实例

- 每个目录项首次创建只读取配置，不发推理。本次运行内固定各自的 profile ID 和内容，各项 ID 不得重复。能力来自声明，不等同于端点互操作验证。
- 后续调用可能并发。每次交出一个由 Mira 独占的新 provider，不在宿主缓存该实例。可以像 [memory_chat](../../examples/memory_chat.cpp) 那样复用配置和支持并发的传输，调用 `make_chat_provider` 创建实例；不要每次重新生成 profile ID。工厂只做装配，不在其中发起推理。
- 返回错误时直接报告；工厂抛出的异常不转发原文。空实例、交出时仍被共享的实例或与快照不一致的模型不能用于推理。模型正文仍不会自动对外发送。

## 收件与核对

[M46-04f](../plans/m46-conversation-capability.md) 已验证内部首次受理及重投核对，**尚不能从宿主调用**。交给对外角色失败时，内部回执仍为 `Accepted`，`reason` 说明这次交接为何未完成。不要根据 `reason` 另发新件，也不要把重投时没有错误解释成角色已处理。

[M46-04g/h](../plans/m46-conversation-capability.md) 将受理与读取分开。对外角色忙碌或积压条数多，不是拒绝新件的理由。所有来源按受理顺序排队，循环分批读取原件，正常运行时自动续取。宿主无需重投，也不配置积压条数。实际存储不足、写入结果不明等仍通过回执区分。

内部重开只补交尚未取出的原件引用。装配时检查工件登记和交接结果；文件损坏可能到读取时才报错。取件不代表模型已读、已响应或已完成。[内部阅读选择](../design/host-intake.md)已接通：短文直入、长文预览、超窗时按来源概览；对外智能体可用原有 `context_recall` / `context_remove` 按受理号阅读或忽略。宿主不预裁正文、不指定阅读顺序。对外智能体也可用 `send_message` 定时自发关联原受理号，到期优先回看；未送达的提醒重开续办。它不是新来信或处理完成回执。外发中断后的原操作查证见下文，公开查询尚未接通。

`receive(InboundMessage, HostWait)` 是唯一消息入口。`InputReference` 携带路由和来源内稳定的输入 ID；消息另含正文和可选原件引用。更正使用新 ID，可引用旧件。宿主不能指定会话、任务模式、历史或如何记忆。等待使用单调时钟期限和可选停止信号，停止等待不等于取消已受理工作。

| `IntakeReceipt.state` | 宿主如何处理 |
| --- | --- |
| `Accepted` | 原件和受理事实已耐久关联。同一部署、来源、渠道与 ID 的相同重投复用受理依据 `acceptance`。不代表承诺、答复、送达或记忆完成 |
| `Rejected` | 此次确定未新增受理。检查 `reason`；同号改文、改地址或改引用不能覆盖原件。只有确定未收且原因解除才按原 ID 重试 |
| `WriteUncertain` | 可能已写。用 `inspect` 按原件核对，不能换号重发。查询失败也不证明未收 |

`Unknown` 是未指定值，不是第四种业务结论，不能当成功。详见[收件 §2–3](../design/host-intake.md)。

### 丢失回执后核对（M46-04n，仅内部接线）

`inspect(InputReference, HostWait)` 使用原路由和输入 ID，不需要重发正文。当前路由须有 `HostAccess::Inspect`，仅有收件权限不够。查询不唤醒智能体。公开 `open` 尚未放通。

- `Accepted` 返回原受理号，只证明这条输入已受理。不校验调用方记得的正文，不重现上次交接错误，也不表示已处理。
- `NotFound` 表示当前没有匹配的受理依据，包括目的地不符。不能据此认定原提交已经结束或可以重投。
- `WriteUncertain` 表示记录或原件无法核实，附原因但不给受理号。无权、等待取消或超时等属于查询错误，不是拒收。

## 显式对外发布与查证（M46-04k 至 04m，内部接线）

`receive` 不等回复，普通模型正文不会自动发送。对外智能体在决策智能体给出的行动范围内选择是否、向谁发布。配置非空 `routes`、`channel.authorized` 与 `channel.send` 时，Mira 将现有 `publish_external` 接到该渠道。没有发送能力时不提供这个工具。宿主无需也不应把 `receive` 返回值作为答复发送。

例如，两个渠道都有 `room`，对外智能体可以调用 `publish_external({"destination":"room","source":"second","channel":"mail","content":"已完成"})`。目标唯一时只需 `destination` 与 `content`。给出的字段都必须匹配；目标缺失或仍有歧义时不发送。目标不必是来信者，受理号不是地址。

Mira 在调用 `send` 前核对 `HostAccess::Send`。回调收到选定的 `HostRoute`、正文和带工具原操作号的 `OperationContext`，须在实际交接时复核权限、支持协作取消并有界返回。`Delivered` 表示渠道确认送达，不等于已读；`NotSent` 表示确定未发。`Unknown`、`Uncertain` 或发送抛异常时，Mira 可立即查一次；仍不明则反馈 `ExecutionUncertain`，不自动重发。

`channel.lookup(route, operation, wait)` 可选，须按原路由和原操作号只读查询，不能再发。只有渠道确知该操作未发且不会稍后执行时才返回 `NotSent`；查不到不等于未发。Mira 在查证前核对 `HostAccess::Inspect`。重开时，即使已移除 `send`，只要原路由仍在并有查询权限，就可核对未决操作（包括仅有准备记录的操作）。同名目的地不能代替原路由。缺权限、回调异常、仍不明或未能开始查询时保留未决。明确结果存入原部署日志，之后重开不再查。

重开查明的结果由 Mira 按原操作号补入经历记忆，宿主不必重新提供正文或触发模型。若查证已落日志而补记失败，内部装配返回错误；下次重开即使撤下 `lookup` 也能继续补记，不重发。记忆中的时间是查明时间，不是送达时间。

查询须响应 `HostWait`。当前内部实现即时查证使用原调用取消信号，期限取原截止时间与 5 秒后的较早者；重开时整批共享 5 秒，执行器停止时请求结束等待。期限依赖回调协作，不会强制终止。见[效果设计 §3](../design/capability-effects.md)与[验收记录](../plans/m46-conversation-capability.md)。

## 同一服务的其他操作

部署者启停实例，不控制执行中的步骤。对 Mira 的请求走 `receive`，工具与平台适配器负责共享设备让出和恢复。见 [DEC-324](../decisions/DEC-324-internal-role-handoff-boundary.md)。

| 操作 | 边界 |
| --- | --- |
| `inspect`、`progress`、`history` | 按原件核对受理、按受理依据看工作与可见结果、按游标只读查历史。受理依据不是工作 ID 或操作 ID。查询不派发工作 |
| `define_workflow` | 仅提交带版本的人工流程定义，返回 `WorkflowId`。不在宿主启动流程、不选择执行器 |
| `close` | 关闭本实例，不撤销承诺。`Draining` 时保留依赖和回收责任，继续核对同一次关闭，不并行重开。`Closed` 表示本地已回收；`ClosedWithPendingEffects` 另列尚未查清的操作。两者都不等于全部业务成功 |

只有所有借用方退出后，外部非 worker 所有者才能执行 `shutdown(true)` 并核对结果。关闭出错或超时不能作为回收完成的依据。详见[生命周期 §3–4](../design/runtime-lifecycle.md)。

## 终端接线示例

启用 `MIRA_BUILD_EXAMPLES` 和 `MIRA_WITH_MBEDTLS` 构建 [`mira_memory_chat`](../../examples/memory_chat.cpp)。指定已存在的私有目录与稳定的非空 `MIRA_MEMORY_AGENT_ID`（32 位十六进制），使用 `mira_memory_chat PRIVATE_DATA_DIRECTORY [--message-ids]`。当前应报告服务不可用并退出，不请求模型、不写入目录。见[拒绝启动测试](../../tests/contract/host_entry_test.py)。

示例展示两种输入格式而非两个入口：普通行生成 ID，`--message-ids` 使用 `ID<TAB>正文` 以便按原件核对。示例没有注册发送回调。模型工厂延迟读取 `MIRA_MEMORY_ENDPOINT_ORIGIN`、`MIRA_MEMORY_MODEL`、`MIRA_MEMORY_API_KEY`；HTTPS 还需 `MIRA_MEMORY_CA_FILE`，回环 HTTP 仅限占位密钥 `local`。可选 `MIRA_MEMORY_API_PREFIX`、`MIRA_MEMORY_CONTEXT_TOKENS`、`MIRA_MEMORY_MAX_OUTPUT_TOKENS`。这些设置不能启用服务。

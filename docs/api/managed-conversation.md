# 唯一宿主服务：ManagedConversation

> 状态：Active · 版本：1.0.0 开发契约 · 更新日期：2026-12-31 · 负责人：Mira Maintainers
>
> 工作项：[B05-01c、02b、05j 至 05q、06a 至 06f](../plans/b05-memory.md)、[M46-04、M46-05](../plans/m46-conversation-capability.md)、[M47-02m、02o](../plans/m47-task-convergence.md) · 依据：[DEC-301](../decisions/DEC-301-conversation-cutover.md)、[DEC-321](../decisions/DEC-321-real-service-dependencies.md)

[`ManagedConversation::open`](../../src/host/host_service.cpp) 装配同一部署的存储、记忆、任务与对外/决策角色。`receive` 只负责收件。**只有显式工具行动能产生渠道输出；收到普通模型正文时没有默认收件人。** 以下是[公开接口](../../include/mira/managed_conversation.hpp)的开发契约，验证范围见 [M46 §2.16](../plans/m46-conversation-capability.md)。只使用隔离目录，不迁移旧数据，不回退到独立循环。

## 宿主交给 Mira 什么

链接 `Mira::memory_host`。外部所有者初始化 Kairo 后，将 `ServiceConfig` 交给 `ManagedConversation::open`；成功结果类型为 `std::unique_ptr<ManagedConversation>`。不能自行构造、传入另一套运行时或另开到期派发器。

| 配置 | 职责与限制 |
| --- | --- |
| `executor`、`data_directory`、`agent_id` | 借用已初始化的执行器，指定独占私有目录与稳定的 Mira 身份。不是对话窗口或联系人身份 |
| `routes`、`channel` | `HostRoute` 绑定认证来源、渠道和目的地。适配器按当前权限核对 `HostAccess`，凭据不进消息。不能用显示名、消息内容或原件引用证明身份 |
| `environment`、`models` | 交付 `IEnvironment` 与一份具名模型目录，不向宿主开放路由器或可写存储 |
| `outward`、`decision`、`task`、`memory` | 各自指定初始模型、是否自主选模和额外候选 |
| `tools` | 仅可信本地工具：`HostTool{name, description, parameters, invoke, has_side_effects}`。`invoke` 接收结构化参数与 `OperationContext`，返回 `Result<JsonValue>`；缺处理器、重复或占用保留名会导致启动失败 |
| `basic_tools` | 可选[平台操作](../../include/mira/basic_tool_adapter.hpp)。提供 `exec` 即可用命令；`snapshot` 支持 `read`、`grep`；再提供原子比较并替换的 `commit` 才有 `write`、`edit` |
| `memory_time_window`、`memory_time_scan_interval` | 时间窗口与扫描间隔（毫秒）。两者均为正时由 Mira 周期整理已结算的历史前缀。默认均为零，关闭按时间整理角色历史。已结算任务的补记失败仍由同一维护定时器重试，间隔未设时每秒检查一次 |
| `memory_retention_scan_interval`、`unrecorded_input_retention` | 遗忘清扫默认每小时触发，间隔为零关闭触发。未选记来信的原件默认从受理起保留 30 天，保留期应为正。未结工作、有效引用和待送回看仍受保护 |
| `time_zones` | 可选的具名时区规则快照，用于新建周约和续接已耗尽的周约。默认空，不影响一次约定、固定间隔或原规则内的排期 |
| `memory_bytes`、`changed` | 文件字节预算和可选变化通知。通知仅提醒重新查询，不表示受理或送达；不得阻塞回调 |

[M46-04b](../plans/m46-conversation-capability.md) 的内部装配要求 `memory_bytes` 为正且满足 SQLite 容量要求。记忆库与事件日志各有该字节上限，不是目录总限额。SQLite 主库、WAL、SHM 与回滚日志合计受同一硬上限约束，回收和检查点期间也计入。`changed` 会在受理或对外处理结算后提示，可能重复或并发，不能从中同步关闭服务。回调抛异常不改变结果。

[B05-06](../plans/b05-memory.md#b05-06d) 的 SQLite 回收由触顶或实际容量拒写触发，关闭周期清扫仍会执行。截断 WAL 后先清失效项，再按可比较的分数淘汰，每项提交后复测，降至预算 70% 以内即停。此比例指回收结束时的目标，随后接纳的写入仍可增长。仅欠评分的完整事项可召回，补评仍无法比较或文件没有缩小时停止按分清理。后台选记有未完成写入时沿用原凭据续办，无须重投来信。

[长期缺分续评](memory-agent.md#长期缺分续评)随受管记忆维护运行。关闭历史时间窗口或遗忘清扫不关闭续评。没有新来信时也可能调用已配置的记忆模型。无需宿主添加任务或接口。`MiraMemoryCapacityMeasured` 在回收结束、重试写入前报告 `database`、`wal`、`shm`、`journal`、`bytes`、`peak`、`limit`、`target`（字节）、`purged`（条数）、`blocked` 和 `reason`。`peak` 为本次打开以来的准入峰值。

平台操作由 Mira 封装成工具，与可信本地工具共用目录、派发和反馈。适配器在实际操作时复核资源、协作取消并返回有界结果。读错不能报不存在，文件版本须能识别外部修改；局部观察不授予整写资格。`exec` 无须先尝试专用工具。这里不接受用第三方工具自述替代副作用审查，也不从 `HostTool` 自动派生社会渠道。

### 为周约提供时区数据

宿主在 `open` 前填入需要的 [TimeZoneSnapshot](../../include/mira/managed_conversation.hpp#L108)。以下只示范数据格式，实际部署应使用平台取得的有版本的规则：

```cpp
using namespace std::chrono;
config.time_zones["Asia/Shanghai"] = {
    "example-2026", sys_days{year{2026}/1/1}, sys_days{year{2028}/1/1}, hours{8}, {}};
```

`valid_from`、`valid_until` 是 UTC 毫秒时刻，覆盖左闭右开区间。`initial_offset` 和每个转换点的 `offset` 是当地时间相对 UTC 的分钟差，从转换时刻 `at` 起使用新值。按[日历规则](../../src/context/goal_calendar.cpp#L48)，名称和版本各为 1–64 个 ASCII 字母、数字或 `/ - _ + .`；覆盖最多 1830 天，转换点按时刻严格递增，最多 128 个。规则须覆盖首次排期下界之前至少两天，并能算出首期。

Mira 只向决策角色列出通过格式校验的名称。无效快照不阻止启动；缺少指定规则或算不出首期时建约失败，不回退到设备本地时区或固定间隔。宿主不解析承诺、不计算到期日，也不定时调用 `receive`。

**续供示例**：上例的规则止于 2028-01-01 00:00 UTC（不含）。下次 `open` 可在同一 `Asia/Shanghai` 键提供覆盖 2027-12-30 00:00 UTC 至 2030-01-01 00:00 UTC 的快照。Mira 按原表用完已排期次，才从 2028-01-01 00:00 UTC（含）继续计算。新表必须延长覆盖、在交界前两天与原表偏移一致，并能算出下期；否则只暂停该计划。版本字符串不决定新旧，不支持运行中热换。见[决策工具与通知](../design/task-convergence.md)和 [DEC-132](../decisions/DEC-132-calendar-goal-plans.md)。

### 一份模型目录，四个角色各自选择

[M46-04c](../plans/m46-conversation-capability.md) 已在服务内部装配。以下示例填充已有的 `ServiceConfig config`，`make_*` 是宿主提供的无参工厂。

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

[B05-02b](../plans/b05-memory.md) 的任务观察、技能选记和重开召回由服务内部完成。适配器声明支持前台应用时，任务可请求可选前台组件。决策模型可用只读 [`context_history`](memory-agent.md) 查询自我旧版、目标改约与计划期次。对外模型可用只读 [`social_history`](memory-agent.md) 沿已认证来信查属性或当前相邻关系的变化。宿主无新增参数或操作，历史命中不触发执行。

任务结算后，服务自动整理采纳的决策、动作准备与实际回执、效果核验和任务结果。决策轮、内部消息和工具经历随角色窗口关闭整理。时间扫描默认关闭，可在达到窗口阈值或启用时间扫描后整理。跨窗口比较社会属性或关系时，旧值只供对照，新断言仍需当前发言证据。平台报告动作完成不能单独证明任务成功。

同一轮有多封来信时，服务按取出顺序保留前文和新消息。[统一召回](memory-agent.md)逐条核对来源和检索词，共享记录在本批只占一个候选位置。候选超过数量、字节或模型输入位置上限时，服务先缩减可选候选。必要输入本身超出预算仍按原有请求准入规则处理。宿主无需合并来信或分配候选配额。

## 收件与核对

[M46-04f](../plans/m46-conversation-capability.md) 使用同一份原件核对重投。受理后交给对外角色失败时，回执仍为 `Accepted`，`reason` 说明这次交接为何未完成。不要根据 `reason` 另发新件，也不要把重投时没有错误解释成角色已处理。

[M46-04g/h](../plans/m46-conversation-capability.md) 将受理与读取分开。对外角色忙碌或积压条数多，不是拒绝新件的理由。所有来源按受理顺序排队，循环分批读取原件，正常运行时自动续取。宿主无需重投，也不配置积压条数。实际存储不足、写入结果不明等仍通过回执区分。

重开只补交尚未取出的原件引用。装配时检查工件登记和交接结果；文件损坏可能到读取时才报错。取件不代表模型已读、已响应或已完成。[内部阅读选择](../design/host-intake.md)已接通：短文直入、长文预览、超窗时按来源概览；对外智能体可用原有 `context_recall` / `context_remove` 按受理号阅读或忽略。宿主不预裁正文、不指定阅读顺序。对外智能体也可用 `send_message` 定时自发关联原受理号，到期优先回看；未送达的提醒重开续办。它不是新来信或处理完成回执。外发中断后的原操作查证见下文。

`receive(InboundMessage, HostWait)` 是唯一消息入口。`InputReference` 携带路由和来源内稳定的输入 ID；消息另含正文和可选原件引用。更正使用新 ID，可引用旧件。宿主不能指定会话、任务模式、历史或如何记忆。等待使用单调时钟期限和可选停止信号，停止等待不等于取消已受理工作。

| `IntakeReceipt.state` | 宿主如何处理 |
| --- | --- |
| `Accepted` | 原件和受理事实已耐久关联。同一部署、来源、渠道与 ID 的相同重投复用受理依据 `acceptance`。不代表承诺、答复、送达或记忆完成 |
| `Rejected` | 此次确定未新增受理。检查 `reason`；同号改文、改地址或改引用不能覆盖原件。只有确定未收且原因解除才按原 ID 重试 |
| `WriteUncertain` | 可能已写。用 `inspect` 按原件核对，不能换号重发。查询失败也不证明未收 |

`Unknown` 是未指定值，不是第四种业务结论，不能当成功。详见[收件 §2–3](../design/host-intake.md)。

### 丢失回执后核对（M46-04n）

`inspect(InputReference, HostWait)` 使用原路由和输入 ID，不需要重发正文。当前路由须有 `HostAccess::Inspect`，仅有收件权限不够。查询不唤醒智能体。

- `Accepted` 返回原受理号，只证明这条输入已受理。不校验调用方记得的正文，不重现上次交接错误，也不表示已处理。
- `NotFound` 表示当前没有匹配的受理依据，包括目的地不符或原件已按记忆规则清除。不能据此认定原提交已经结束或可以重投。
- `WriteUncertain` 表示记录或原件无法核实，附原因但不给受理号。无权、等待取消或超时等属于查询错误，不是拒收。

**来信清理后。** 已结清来信的原件被明确遗忘后，`history` 跳过该件，`inspect` 和 `progress` 返回 `NotFound`。用原 ID 重投完全相同的消息仍返回原 `acceptance`，不恢复正文、不再唤醒角色；改正文、目的地或引用会被拒绝。意外丢件不作遗忘处理，`receive` 和 `inspect` 返回 `WriteUncertain`。[清扫](../design/memory-continuity.md)若在原件擦除后中断，后续清扫会核对擦除凭据并补清关联注入正文。

同一来信多次进入角色时，每次都要完成结算与记忆整理。仍有有效记忆引用或待送回看时保留原件。登记回看与清扫交错时，已成功登记的回看继续有效，已清理的来信无法再登记回看。清扫可能推迟到后续轮次。已交给模型的请求不会被撤回。

从同一句话独立登记的提醒按目标号和版本继续管理。擦除已选记的自述属性不会取消提醒，也不授权删除任务的必要条件。若执行依赖该属性，应保留待办并重新确认。受管服务重开会清理未登记完成或已结清的临时选记工件，只有正式登记且尚未结清的选记才会恢复处理。见[同源遗忘验证](../plans/b05-memory.md#b05-05o)。

## 显式对外发布与查证（M46-04k 至 04m）

`receive` 不等回复，普通模型正文不会自动发送。对外智能体在决策智能体给出的行动范围内选择是否、向谁发布。配置非空 `routes`、`channel.authorized` 与 `channel.send` 时，Mira 将现有 `publish_external` 接到该渠道。没有发送能力时不提供这个工具。宿主无需也不应把 `receive` 返回值作为答复发送。

例如，两个渠道都有 `room`，对外智能体可以调用 `publish_external({"destination":"room","source":"second","channel":"mail","content":"已完成"})`。目标唯一时只需 `destination` 与 `content`。给出的字段都必须匹配；目标缺失或仍有歧义时不发送。目标不必是来信者，受理号不是地址。

Mira 在调用 `send` 前核对 `HostAccess::Send`。回调收到选定路由、正文、带原操作号的 `OperationContext` 和一次性 `PublicationHandoff`。**调用 `send` 不是交接。** 在渠道不可撤回接单时同步调用 `handoff()`，失败不得发送；不能保留它供异步使用。适配器须能协作取消并有界返回。例如：

```cpp
config.channel.send = [](const mira::HostRoute& route, std::string_view body,
                         const mira::OperationContext& op, const mira::PublicationHandoff& handoff) {
    if (!handoff()) return mira::DeliveryState::NotSent;
    return deliver_once(route, body, op); // 宿主按原操作号交付，返回 DeliveryState
};
```

Mira 在交接点再核 `Send`。目标来源或本次对外处理来源有尚未展示的新件时，原尝试不得交接，交回模型判断；不同来源不因同名显示而合并。若已交接，新件不能撤回该操作。`Delivered` 表示渠道确认送达，不等于已读；`NotSent` 表示确定未发。`Unknown`、`Uncertain` 或交接后发送抛异常时，Mira 可立即查一次；仍不明则反馈 `ExecutionUncertain`，不自动重发。

`channel.lookup(route, operation, wait)` 可选，须按原路由和原操作号只读查询，不能再发。只有渠道确知该操作未发且不会稍后执行时才返回 `NotSent`；查不到不等于未发。Mira 在查证前核对 `HostAccess::Inspect`。重开时，即使已移除 `send`，只要原路由仍在并有查询权限，就可核对未决操作（包括仅有准备记录的操作）。同名目的地不能代替原路由。缺权限、回调异常、仍不明或未能开始查询时保留未决。明确结果存入原部署日志，之后重开不再查。

重开查明的结果由 Mira 按原操作号补入经历记忆，宿主不必重新提供正文或触发模型。若查证已落日志而补记失败，`open` 返回错误；下次重开即使撤下 `lookup` 也能继续补记，不重发。记忆中的时间是查明时间，不是送达时间。交付经历已写入、补记回执尚未落盘时，自动清扫保留恢复所需的原件。补记结清后才可回收。

查询须响应 `HostWait`。即时查证使用原调用取消信号，期限取原截止时间与 5 秒后的较早者；重开时整批共享 5 秒，执行器停止时请求结束等待。期限依赖回调协作，不会强制终止。见[效果设计 §3](../design/capability-effects.md)与[验收记录](../plans/m46-conversation-capability.md)。

## 同一服务的其他操作

部署者启停实例，不控制执行中的步骤。对 Mira 的请求走 `receive`，工具与平台适配器负责共享设备让出和恢复。见 [DEC-324](../decisions/DEC-324-internal-role-handoff-boundary.md)。

| 操作 | 边界 |
| --- | --- |
| `inspect`、`progress`、`history` | 按原件核对受理、按受理依据看工作与可见结果、按游标只读查历史。受理依据不是工作 ID 或操作 ID。查询不派发工作 |
| `define_workflow` | 人工流程定义属 B06，当前返回 `UnsupportedCapability`，不执行流程 |
| `close` | 关闭本实例，不撤销承诺。`Draining` 时保留依赖和回收责任，继续核对同一次关闭，不并行重开。`Closed` 表示本地已回收；`ClosedWithPendingEffects` 另列尚未查清的操作。两者都不等于全部业务成功 |

`progress(route, acceptance, wait)` 先核 `Inspect` 与原件路由。已受理未取出返回空集合；取出后返回对外工作号和取件顺序 `generation`。`Reasoning` 表示有取件证据、尚无同次结算，并不保证仍在运行；`Completed`、`Failed` 或 `Cancelled` 仅指该轮，不代表后续任务或交付。`visible_result` 不暴露内部回答。不能跨路由查进度。

`history(route, cursor, wait)` 同样要求 `Inspect`。首个游标传空串，后续原样传回 `next_cursor`；每页最多 64 条，按日志顺序返回 JSON 字符串。入站为 `acceptance` 与 `content`，已确认送达为 `operation` 与 `content`。迟到查证按查明顺序，不代表真实发送时间。无未决发送或私有模型历史，不参与上下文装配。

`close` 先停收再等待在途调用，要求外部非 worker 所有者调用。周期清扫分批读取受理记录，不持有收件锁遍历历史。关闭计时器与等待记忆监督器共用本次宿主期限，等待超时返回 `Draining`。取消在操作边界生效，不能强制打断单次底层 I/O。`Draining` 后继续使用同一实例关闭，不能据此释放依赖。终态 `pending_work` 是尚未取出的受理原件数，不是所有未完成的任务数；`pending_effects` 是未查清的渠道操作号。终态重复查询返回同一报告。只有所有借用方退出后，外部非 worker 所有者才能执行 `shutdown(true)` 并核对结果。关闭出错或超时不能作为回收完成的依据。详见[生命周期 §3–4](../design/runtime-lifecycle.md)。

## 终端接线示例

启用 `MIRA_BUILD_EXAMPLES` 和 `MIRA_WITH_MBEDTLS` 构建 [`mira_memory_chat`](../../examples/memory_chat.cpp)。指定已存在的私有目录与稳定的非空 `MIRA_MEMORY_AGENT_ID`（32 位十六进制），使用 `mira_memory_chat PRIVATE_DATA_DIRECTORY [--message-ids]`。只有模型显式调用 `publish_external` 选择 `stdout` 才写标准输出，回执与诊断写标准错误。见[回环 HTTP 测试](../../tests/contract/host_entry_test.py)。

示例展示两种输入格式而非两个入口：普通行生成 ID，`--message-ids` 使用 `ID<TAB>正文` 以便按原件核对。模型工厂在打开时读取 `MIRA_MEMORY_ENDPOINT_ORIGIN`、`MIRA_MEMORY_MODEL`、`MIRA_MEMORY_API_KEY`；HTTPS 还需 `MIRA_MEMORY_CA_FILE`，回环 HTTP 仅限占位密钥 `local`。可选 `MIRA_MEMORY_API_PREFIX`、`MIRA_MEMORY_CONTEXT_TOKENS`、`MIRA_MEMORY_MAX_OUTPUT_TOKENS`。输入 EOF 会触发关闭；需要观察异步结果时保持输入流打开。

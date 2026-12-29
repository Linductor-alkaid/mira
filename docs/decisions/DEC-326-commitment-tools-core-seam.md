# DEC-326：约定工具只经 Core 抽象接入，持久化与证据由状态层负责

> 状态：Accepted · 日期：2026-12-21 · 负责人：Mira Maintainers · 冻结里程碑：M48
>
> 依据：[DEC-325](DEC-325-role-messages-and-continuity.md)、
> [DEC-129](DEC-129-durable-goals-and-commitments.md)

## 背景

Mira 的约定已经有状态存储、revision、履行证据和授权边界，但这些实现位于
`mira_state_store`，不能直接被 SQLite-free 的 `mira_core` 链接。把 `SqliteGoalStore`
直接 include 到角色运行时会破坏 Core/状态层边界，也会把约定工具变成一条绕过既有存储
和授权的第二路线。

M48-12 需要由决策智能体查询、调整、撤销和记录履行约定，但不应因此新增宿主入口、第二
调度器或第二套约定状态。

## 决策

1. **Core 只依赖 `ICommitmentService`。**
   `src/internal/mira/commitment_service.hpp` 描述显式建约、约定快照、revision 调整、终态结算和
   证据 ID；具体存储、授权、SQLite 和事件事务由状态/宿主层实现。`AgentRoleRuntime` 不得
   include `SqliteGoalStore`。
2. **只有决策智能体获得约定工具。**
   `commitment_list` 是只读工具；`commitment_create`、`commitment_adjust`、`commitment_cancel` 和
   `commitment_fulfill` 是有副作用工具。M47-02h 按 DEC-325 第 5 条解除 M48 切片的建约限制：
   仅显式建约才写入一次约定或固定间隔计划，M47-02m 扩展到指定时区周约。文字答复和定时消息不建约。建约与到期均不建任务，
   决策智能体仍需通过 `create_task` 自主决定是否执行工作。
3. **建约产生初始 revision，修改既有约定携带期望 revision。**
   Core 为建约、调整或结算生成唯一 `EventId`，交给 `ICommitmentService`。服务只有在
   通过授权、适用的 revision 校验并将状态变化与证据可靠关联后才能返回成功；冲突必须显式返回，
   不得静默覆盖其他决定。
4. **调整字段支持显式清除。**
   未提供字段表示不变；时间字段提供 `null` 表示清除，提供正的 Unix 纳秒时间戳表示设置。
   这不引入新的日期模型，仍由状态层解释并校验约定语义。
5. **到期通知分为持久准入与运行时投递两个阶段。**
   运行时投递必须复用现有 `send_message` 和 Kairo one-shot timer，并保证重启恢复、只唤醒
   决策角色和不自动建任务。状态层先以 `(owner, commitment, due_at)` 持久记录一次通知
   evidence；重复发现只能返回首次 receipt，不能产生第二条通知记录。持久准入完成不等于
   角色已被唤醒；在统一调度接线完成前，不添加临时扫描器或宿主补偿路径。

## 实施证据

- `src/internal/mira/commitment_service.hpp`：Core-facing 抽象及 mutation receipt。
- `src/internal/mira/agent_role_runtime.hpp`：运行时仅持有 `ICommitmentService`，不持有
  SQLite 类型。
- `src/model/agent_role_runtime.cpp`：决策角色的约定工具、参数校验和 revision/evidence
  传递；统一 Kairo one-shot timer 的到期发现、持久 receipt 到统一 `send_message` 的投递、
  关闭/调整/结算后的重新挂载，以及重启后的消息与 timer 恢复。
- `tests/m48/m48_agent_architecture_test.cpp`：Fake service 验证决策角色可以按顺序查询、
  调整和履行；对外角色不会因该服务获得约定工具。


## 追加实施证据（M48-12 状态适配器切片）

- `src/internal/mira/sqlite_commitment_service.hpp` 与 `src/storage/sqlite_commitment_service.cpp`
  将 Core 约定服务绑定到一个明确的 `GoalOwner`。列表只返回该 owner 的未擦除 Commitment；
  调整复用 `SqliteGoalStore::correct`，结算复用 `SqliteGoalStore::settle`，因此 revision、
  evidence 和 SQLite 事务仍由既有状态 owner 管理。
- `tests/m48/m48_sqlite_commitment_service_test.cpp` 验证不同 owner 不可互读/互写、调整证据与
  revision 递增、陈旧 revision 被拒绝、履行结算和取消操作的边界，以及取消上下文被拒绝。
- `ICommitmentService::due(cutoff)` 与适配器的到期发现复用同一状态查询：只返回绑定 owner、
  `Pending`、`due_at <= cutoff` 且尚未超过 `expires_at` 的约定；它是只读发现，不负责唤醒、建任务
  或改变状态。测试覆盖未来约定和已过期约定均不进入结果。

## 首次切片的限制（后续进展见下节）

- `SqliteCommitmentService` 已提供 `SqliteGoalStore` 到 `ICommitmentService` 的状态层适配器，
  在构造时固定绑定 `GoalOwner`，并复用现有列表、修订和结算事务；未新增约定存储或 Core 到 SQLite 的依赖。
- 已实现持久到期通知去重和同一 SQLite 状态库重开后的 receipt 恢复：
  `goal_due_notifications` 由 schema `1.13` 创建/迁移，`notify_due` 对同一 `due_at` 返回首次
  evidence。运行时使用该 evidence 作为稳定消息 ID，因此 receipt 重放不会重复唤醒角色。
- 已实现统一 Kairo one-shot timer 驱动的到期发现：timer 只挂载下一次未来到期，发现后调用
  `due`/`notify_due`，并通过统一 `send_message` 只发送给 `decision`；不创建任务，不增加第二
  个 AgentLoop 或扫描器。消息关闭时保持未结，重启恢复未投递 timer；已交付消息恢复为 settled，
  commitment-due 的可重试 skipped 仍可再次投递。
- 该切片当时未装配 `GoalOwner`，也未接唯一 `open + receive`。不得用宿主临时 callback 或第二扫描器填补这些缺口。
- 本切片不宣称 Mirage/Miracle 接入，也不宣称真实模型或设备验证已完成。

## M48 内部装配收口（2026-12-21）

运行时以已绑定环境的部署主体构造约定服务，SQLite 适配器将其映射为唯一 GoalOwner，
不从对话对象或模型参数取得 owner。Core 不依赖 SQLite。[B03](../plans/m46-conversation-capability.md) 已验证受控部署，真实平台身份和渠道效果另验。

周期计划使用 `plan:` 标识，保留原间隔或日历规则，允许改期、撤销，不把某一期通知当作整个计划履行。
一次约定先取得原通知凭据；周期计划以运行时、计划、修订、到期时刻生成稳定消息 ID，先把消息写入同一待投队列，
再由 `record_occurrence` 登记该期并推进 `next_at`，最后才投递决策。旧定时回调不能覆盖决策刚改期的新定时器。
不写任务派发，不建立第二套调度器。见[通知实现](../../src/model/agent_role_runtime_commitments.cpp)及
[连续两期与重开验证](../../tests/m48/m48_role_integration_test.cpp)。这是两处持久写入，不宣称跨库事务。

[M47-02h](../plans/m47-task-convergence.md) 已从空部署经 `open + receive` 验证决策建约、到期仅通知决策且可暂不履行。该入口验收限一次和固定间隔，不覆盖当地日历规则或实际履约。

## M47-02l · 只调整固定间隔计划的下一期（2026-12-21）

决策沿用 `commitment_adjust`。传入 `id`、`revision` 和 `occurrence_at_unix_nanos`（列表或回执中当前的 `due_at_unix_nanos`），另以 `due_at_unix_nanos` 指定新时刻，显式 `null` 只撤销本期。不带期次时，单独改名保留当前进度和单期改期；显式给出新起点则按 [DEC-130](DEC-130-durable-recurring-goal-plans.md) 重设整项。`commitment_cancel` 撤销整项。单期不修改标题、期限或重复规则。正常推进不递增版本，所以仅凭版本不能识别本期。

本次实现限尚未到期的下一期。新时刻须在未来且早于原下期；跨期重排不在本项内。目标库 1.14 在原计划行保留改期前的 `original_at`，实际通知仍读 `next_at`。再次改期沿用原时刻；撤销或通知后回到原节奏。复用计划修订与证据，不拆出一次性约定、不新增调度器，不把撤销写成已通知或已履行。依据 [G-02](../design/product-requirements.md)、[S05](../design/implementation-sequence.md)。

## M47-02m · 显式建立当地时间周约（2026-12-21）

按 [G-02](../design/product-requirements.md)、[DEC-132](DEC-132-calendar-goal-plans.md) 和 [DEC-303](DEC-303-task-convergence.md)，`ServiceConfig.time_zones` 只提供按名称索引的时区规则快照。决策角色沿用 `commitment_create`，指定 `time_zone`、`weekday`（周一至周日为 1–7）、`local_hour`、`local_minute`，与固定间隔互斥。`due_at_unix_nanos` 在周约中仅作首次 UTC 下界，省略从现在算。模型不生成偏移表，宿主不解析承诺、不调度任务。

目标库沿用日历计划与期次事务，计划保存当时选用的规则，重开不重解释。无匹配规则或不能计算首期，工具直接反馈失败，不建替代计划。既有计划耗尽覆盖后保留在列表，下一期为空，不影响其他约定。只复用已有决策通知，不恢复终答分类器。规则续供和在途改撤另验。

## M47-02n · 周约沿用单期改撤（2026-12-21）

沿用 M47-02l 的 `commitment_adjust` 和 `original_at`。若从提前后的时刻重新搜索，可能再次选中本期；若加 168 小时，偏移变化后当地时刻会漂移。因此改期上界、撤销后和通知后的下期都从本期**原定时刻**之后查找，使用计划持有的时区快照，不依赖重开时的宿主配置。

新时刻必须在未来、在规则覆盖内且严格早于原定下期。覆盖内已无下期时，仍可把本期改至覆盖结束前，或撤销本期。末期通知或撤销后保留暂停的计划，不编造下期。此项不做规则续供、跨期重排或在途操作撤回。

## M47-02o · 只续接已耗尽的周约（2026-12-21）

`open` 提供的同名快照也可供 Mira 在排程时续接。只处理仍有效且已无下一期的日历计划，不覆盖仍有期次的旧表或已改期的本期。以旧表排他上界为新表的首次 UTC 下界：从现在起算会漏掉停机期间的期次；从最后通知起算会复活没有通知记录的撤销期。

新表必须覆盖更远，且在交界前两天与旧表的实际偏移一致，避免跨边界回拨时重复选中同一当地时刻。版本名仅标识数据，不按字符串比较先后。缺少连续覆盖、偏移冲突或仍算不出下一期就保持暂停。可续接时沿用计划换版事务，保留计划标识、标题、当地星期和时分，记录新来源事件。逾期仍走原到期通知，只唤醒决策。宿主不补派，模型不重建计划，不引入热更新接口或第二个定时器。

## M47-02p–r · 目标与交付沿用现有工具（2026-12-21）

`commitment_create` 允许 `autonomous:true`，登记无排期的自主目标；不能同时传入排期参数。`commitment_list` 同时返回两类目标并标明 `autonomous`。自主目标不参加约定到期派发。改撤和履行的 `notify` 是独立的通知决定，不是渠道命令。`create_task` 与 `publish_external` 绑定周期计划时，除标识和版本外，须将到期通知的 `due_at_unix_nanos` 传作 `occurrence_at_unix_nanos`。非周期目标不传期次。版本绑定、重开复核与续办见 [DEC-303](DEC-303-task-convergence.md) 和[正式任务接线](../design/task-convergence.md)。

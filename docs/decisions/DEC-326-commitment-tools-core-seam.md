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
   `src/internal/mira/commitment_service.hpp` 只描述约定快照、revision 调整、终态结算和
   证据 ID；具体存储、授权、SQLite 和事件事务由状态/宿主层实现。`AgentRoleRuntime` 不得
   include `SqliteGoalStore`。
2. **只有决策智能体获得约定工具。**
   `commitment_list` 是只读工具；`commitment_adjust`、`commitment_cancel` 和
   `commitment_fulfill` 是有副作用工具。工具不创建约定，也不直接创建任务；决策智能体
   仍需通过 `create_task` 自主决定是否执行工作。
3. **每个变更携带期望 revision 和证据 ID。**
   Core 为一次成功的调整或结算生成唯一 `EventId`，交给 `ICommitmentService`。服务只有在
   通过授权、revision 校验并将状态变化与证据可靠关联后才能返回成功；冲突必须显式返回，
   不得静默覆盖其他决定。
4. **调整字段支持显式清除。**
   未提供字段表示不变；时间字段提供 `null` 表示清除，提供正的 Unix 纳秒时间戳表示设置。
   这不引入新的日期模型，仍由状态层解释并校验约定语义。
5. **到期通知不在本切片伪造完成。**
   到期通知必须复用现有 `send_message` 和 Kairo one-shot timer，并保证重启恢复、重复到期
   去重、只唤醒决策角色和不自动建任务。Core 工具接线完成不等于 M48-12 完成；没有状态层
   适配器和持久幂等证据前，不添加临时扫描器或宿主补偿路径。

## 实施证据

- `src/internal/mira/commitment_service.hpp`：Core-facing 抽象及 mutation receipt。
- `src/internal/mira/agent_role_runtime.hpp`：运行时仅持有 `ICommitmentService`，不持有
  SQLite 类型。
- `src/model/agent_role_runtime.cpp`：决策角色的四个工具、参数校验和 revision/evidence
  传递。
- `tests/m48/m48_agent_architecture_test.cpp`：Fake service 验证决策角色可以按顺序查询、
  调整和履行；对外角色不会因该服务获得约定工具。

## 未完成与风险

- 尚未提供 `SqliteGoalStore` 到 `ICommitmentService` 的状态层适配器。
- 尚未实现约定到期查询、持久通知去重和重启后的通知恢复。
- 尚未接唯一 `open + receive`；B03 继续阻塞。
- 本切片不宣称 Mirage/Miracle 接入，也不宣称真实模型或设备验证已完成。

# DEC-219：Runtime 发布终态前记录记忆来源

> 状态：Accepted
> 日期：2026-12-03
> 负责人：Mira Maintainers
> 所属工作项：M30-38
> 依据：[DEC-155](DEC-155-durable-before-live-task-completion.md)、[DEC-218](DEC-218-repair-settled-memory-ledger-after-crash.md)

## 决策

启用持久 Record 的协调层在创建任务时绑定 Runtime 内部终态记录器。完成输入对账后，协调层
更新记录器的工作版本。补充输入未确认、工作已撤销或授权过期时，不能据此追加记忆来源。
Runtime 发布 `Completed` 或 `Failed` 前，沿既有串行完成路径持久化 DEC-218 的会话事件。
记录器仅使用每任务的已确认版本和有界本地事件库。它与协调层提交锁及 Runtime 记录锁解耦。

任务的原始入口承载可跨重启发现的回执，来源工作资产取自终态之前最后确认的输入版本。
已有会话证据时，宿主结算沿用原水位。宿主通过同一任务的另一个输入结算时，同时保留该输入
的终态回执。持久写入失败时 Runtime 命令返回错误，重复提交同一终态复用原证据。
宿主在 Runtime 发布该终态前调用结算时收到可重试错误，输入台账保留原状态。

进程重启后，DEC-218 从原事件补齐台账。完成回调仅确认终态来源，Record 的当前授权、擦除
和提取仍由已有恢复推进器处理。宿主结算可触发进程内的首次批次，周期触发见
[DEC-220](DEC-220-project-runtime-memory-settlement-during-recovery.md)。目标的验证完成契约沿用
DEC-155，未启用持久 Record 的任务保留原 Runtime 提交行为。

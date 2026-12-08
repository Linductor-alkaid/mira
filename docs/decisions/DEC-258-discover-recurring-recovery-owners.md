# DEC-258 重启时发现待恢复重复任务的归属

> 状态：Accepted
> 日期：2026-12-08
> 负责人：Mira Maintainers
> 所属工作项：M30-37
> 依据：[DEC-174](DEC-174-dispatch-owner-discovery.md)、[DEC-255](DEC-255-poll-started-recurring-occurrence-recovery.md)、[DEC-257](DEC-257-reconcile-recurring-occurrence-completion.md)

`dispatch_owners` 将未关闭的重复触发恢复记录纳入归属发现。记录须已有任务准入回执，且属于
当前活跃计划版本。目标库按 `RecurringPlan` 的集合权限 `ReadOccurrenceRecovery` 检查这类
工作，宿主可据此发现需要恢复的用户，即使其常驻授权只允许读取恢复队列。

计划到期读取仍由 `ReadDue` 控制。发现结果只提供租户和用户 ID，宿主随后按各路径的授权
启动派发器或读取恢复队列。归属列表按租户和用户去重排序。完成对账、计划修订、计划取消
会使相应记录退出恢复发现。未来计划仍可通过 `ReadDue` 被发现。

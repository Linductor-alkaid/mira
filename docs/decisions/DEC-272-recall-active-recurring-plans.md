# DEC-272：在普通对话中召回活跃重复计划

> 状态：Accepted
> 日期：2026-12-10
> 负责人：Mira Maintainers
> 所属工作项：M30-38
> 依据：[DEC-130](DEC-130-durable-recurring-goal-plans.md)、[DEC-133](DEC-133-goal-store-live-authorization.md)、[DEC-271](DEC-271-cli-recurring-commitments.md)

`SqliteGoalStore::list_active_plans` 按归属和计划 ID 分页读取当前活跃版本。查询包括尚未到期的计划以及
日历规则覆盖耗尽的活跃计划。取消和擦除后的计划退出结果。授权型目标库对每页复核
`RecurringPlan/List`，沿用既有计划表和 StoreChannel worker。

CLI 普通对话读取同一 tenant 和 user 的前八条活跃计划，并将其作为低优先级记忆候选送入 Gateway。
超过八条时上下文注明结果有所省略。每条携带当前标题、固定间隔或本地日历规则，以及精确的下一次触发
Unix 毫秒值。日历规则覆盖耗尽时下一次时间为空。原始终答事件作为候选的来源。
Mira 自行决定是否参考这些计划。触发授权、任务准入和交付继续由现有派发器处理。

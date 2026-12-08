# DEC-260 按重复触发恢复队列发现归属

> 状态：Accepted
> 日期：2026-12-08
> 负责人：Mira Maintainers
> 所属工作项：M30-37
> 依据：[DEC-258](DEC-258-discover-recurring-recovery-owners.md)、[DEC-259](DEC-259-run-recurring-recovery-without-due-dispatch.md)

`GoalDispatchOwnerQuery::recover_recurring_only` 将归属发现限制为当前活跃计划版本中已有
准入回执、仍待恢复的触发。宿主使用同名派发选项消费这些归属的恢复队列。两个选项分别
控制发现与轮询，便于宿主独立安排生命周期。发现仍按租户和用户去重分页，仅检查对应的
`ReadOccurrenceRecovery` 集合权限。

默认查询保留全部工作来源。仅恢复模式在 SQL 中过滤候选，确保无待恢复触发的归属不占用
分页名额。调用方翻页时保持查询模式。数据库 schema 和派发生命周期沿用现有实现。
验收见 [M30 恢复归属筛选验收](../plans/m30-memory-acceptance.md#history-recurring-recovery-only-owner-discovery)。

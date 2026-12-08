# DEC-254 跨进程重新交付尚未启动的重复任务续跑

> 状态：Accepted
> 日期：2026-12-08
> 负责人：Mira Maintainers
> 所属工作项：M30-37
> 依据：[DEC-236](DEC-236-redeliver-unstarted-goal-continuations.md)、[DEC-253](DEC-253-continue-verified-recurring-occurrences.md)

宿主确认旧执行者退出后，可通过周期派发器重新交付尚无任务事件的重复续跑。协调层重放
原核验来源，在目标自主会话重新准入，原子切换派发，再把源检查点和新任务上下文交给
宿主的 `start_occurrence_continuation` 回调。新绑定保留原核验引用和原触发登记。

目标库 schema 1.10 将带续跑来源的旧绑定重新纳入恢复扫描。当前任务已有持久事件时，
扫描关闭该绑定的启动恢复，宿主可继续评估该任务。空任务流可在后续进程再次交付。

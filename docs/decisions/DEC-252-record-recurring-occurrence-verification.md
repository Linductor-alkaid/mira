# DEC-252 持久记录重复触发任务的核验结果

> 状态：Accepted
> 日期：2026-12-08
> 负责人：Mira Maintainers
> 所属工作项：M30-37
> 依据：[DEC-233](DEC-233-record-coordinated-goal-verification.md)、[DEC-251](DEC-251-evaluate-interrupted-recurring-occurrences.md)

宿主通过 `verify_coordinated_occurrence_recovery` 在原重复任务流中记录核验。入口取得新观察，
将当前派发、任务投影和原任务上下文交给宿主回调。宿主确认全部待核验结果及未决动作后，
入口复核当前授权、计划版本、派发绑定和事件水位，再写入恢复观察及核验结果。一次性和重复
任务复用 DEC-233 的事件协议。返回的检查点包含可在重启后重放的核验事件序号。

核验暂未确认时保留未决状态。单独持久化的观察可用于诊断，仍须有可重放的核验结论才能
消除未决状态。该操作只更新原任务流，重复调度仍以原触发回执为准。M30-37 继续跟踪
核验后的续跑及生产宿主联验。

# DEC-255 在派发周期恢复已启动的重复任务

> 状态：Accepted
> 日期：2026-12-08
> 负责人：Mira Maintainers
> 所属工作项：M30-37
> 依据：[DEC-235](DEC-235-poll-interrupted-coordinated-goals.md)、[DEC-252](DEC-252-record-recurring-occurrence-verification.md)、[DEC-254](DEC-254-redeliver-unstarted-occurrence-continuations.md)

宿主停止旧执行者后，可为协调层派发器配置 `verify_occurrence` 和
`start_occurrence_continuation`。扫描对账验证完成证据。任务已经从 Runtime 丢失且目标会话
处于自主状态时，扫描可对原任务进行核验，再按同一触发准入新任务并交给宿主执行。

未配置自动核验或核验尚未通过时保留当前绑定。完成证据可关闭扫描。开启自动核验后，
重放到终态也会关闭扫描。目标库 schema 1.11 重新登记被早期版本关闭的已派发触发，
这些回执只记录关闭布尔值，扫描须重新判断。恢复队列按当前活跃计划版本筛选。

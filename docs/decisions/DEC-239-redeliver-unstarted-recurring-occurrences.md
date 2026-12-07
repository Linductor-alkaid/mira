# DEC-239 跨进程重新交付尚未启动的重复触发

> 状态：Accepted
> 日期：2026-12-07
> 负责人：Mira Maintainers
> 所属工作项：M30-37
> 依据：[DEC-230](DEC-230-coordinated-recurring-goal-dispatch.md)、[DEC-238](DEC-238-redeliver-unstarted-goal-dispatches.md)

重复计划在登记准入时已推进 `next_at`。恢复扫描独立分页读取当前活跃计划版本已登记的触发。
宿主确认旧生产者退出后，协调层核对旧准入回执和任务流。若旧任务缺失且任务流为空，则在新的
自主会话准入，并通过同一触发回执交给宿主的首次启动回调。新操作 ID 由上一派发操作和目标
会话派生。SQLite 比对当前绑定和计划版本，再切换派发。原触发登记时间与 `next_at` 保持原值。

一旦看到持久任务事件，恢复扫描便结束该触发的自动启动恢复。宿主负责已有执行记录的重复
任务。尚无任务事件的绑定在后续进程中仍可重新交付。目标库 schema 1.7 为已登记触发新增
恢复扫描索引，旧回执也可进入扫描。配置沿用 `dispatch_recurring`、`recover_interrupted` 与
`start_task`，接收重新交付的任务后计入 `continued`。

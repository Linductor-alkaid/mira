# DEC-237 向宿主交付已登记的到期任务

> 状态：Accepted
> 日期：2026-12-07
> 负责人：Mira Maintainers
> 所属工作项：M30-37
> 依据：[DEC-229](DEC-229-coordinated-goal-dispatch.md)、[DEC-230](DEC-230-coordinated-recurring-goal-dispatch.md)、[DEC-235](DEC-235-poll-interrupted-coordinated-goals.md)
>
> 2026-12-21：[DEC-303](DEC-303-task-convergence.md) 修订下述启动失败的处理。保留派发回执，未接手的执行尝试由 Mira 内部结算，不再交宿主接管。

宿主可为一次性目标与重复计划共用同一个启动回调。派发器先获得 Runtime 的持久准入证据，
再登记提交回执。登记成功后，现有 Executor 扫描交付目标标题和任务上下文。协调层确认任务
仍在所绑定的自主会话中等待执行，并刷新常驻授权。回调带有该任务的 Runtime 世代及扫描的
取消和截止时间。只读准入对账补记回执时，也可交付当前会话中仍等待执行的任务。

回调返回已接收时增加启动计数。启动错误计入扫描失败，已登记的回执保留供宿主处理。后续
周期对账继续使用原有完成证据。首次派发的启动跨进程恢复由 M30-37 跟踪。

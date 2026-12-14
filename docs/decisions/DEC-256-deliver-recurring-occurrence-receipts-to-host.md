# DEC-256 向任务启动回调交付重复触发回执

> 状态：Accepted
> 日期：2026-12-08
> 负责人：Mira Maintainers
> 所属工作项：M30-37、M30-38
> 依据：[DEC-237](DEC-237-start-dispatched-goal-tasks.md)、[DEC-239](DEC-239-redeliver-unstarted-recurring-occurrences.md)、[DEC-247](DEC-247-dispatch-due-commitments-from-memory-host.md)

宿主可通过 `start_occurrence` 接收计划标题、当前持久派发回执和执行上下文。回执标识具体计划
版本、计划触发时间和当前准入任务。同名计划或同一计划的多次触发可直接按回执区分。首次派发和
空任务流的跨进程重新交付共用这一回调，后者传入切换后的派发身份。协调层在启动前复核授权和
Runtime 任务世代。宿主已有的 `start_task` 仍服务一次性任务，并作为重复任务的默认入口。
带核验检查点的续跑继续使用 `start_occurrence_continuation`。

参考宿主用普通对话产生一次性承诺和重复计划。两种任务在各自的启动入口执行，重复任务按回执
读取完成证据。重开目标库和宿主后复查，无需再次接纳原对话结算。

# DEC-250 查询重复触发历史及验证完成证据

> 状态：Accepted
> 日期：2026-12-08
> 负责人：Mira Maintainers
> 所属工作项：M30-37
> 依据：[DEC-230](DEC-230-coordinated-recurring-goal-dispatch.md)、[DEC-239](DEC-239-redeliver-unstarted-recurring-occurrences.md)

宿主可按计划归属分页查询历史触发。列表按计划版本和触发时间升序排列，包含已准备的派发、
已登记的准入和由宿主直接登记的触发。新授权操作 `ReadOccurrenceHistory` 约束列表读取。
擦除计划时沿用原有触发清理路径。

宿主可依据当前触发派发的操作 ID，从可信事件库核对具体任务的完成证据。核对复用一次性
目标的证据规则，读取前后均检查原派发绑定。提交回执和完成证据各自可查询，重复计划的调度
仍在登记准入时推进。证据查询复用持久任务事件与现有 SQLite 行。

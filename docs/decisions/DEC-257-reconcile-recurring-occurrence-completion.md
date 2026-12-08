# DEC-257 重启后核验重复任务的完成回执

> 状态：Accepted
> 日期：2026-12-08
> 负责人：Mira Maintainers
> 所属工作项：M30-37
> 依据：[DEC-231](DEC-231-recover-coordinated-goal-completion.md)、[DEC-255](DEC-255-poll-started-recurring-occurrence-recovery.md)、[DEC-256](DEC-256-deliver-recurring-occurrence-receipts-to-host.md)

重复任务若在写入交付结果后丢失 Runtime，宿主可在恢复扫描中按当前触发的派发回执定位
原任务流的结果事件。目标库复用一次性任务的完成核验与事件发布逻辑。源事件、派发操作、
任务和完成时间须匹配，宿主验证结果后复核授权和原派发。完成证据绑定到该次触发，扫描
确认后关闭恢复队列中的记录，并增加 `completed_occurrences`。首次派发登记和下次触发
继续由原有的计划推进事务负责。

在协调层成对配置 `find_occurrence_completion_source` 和
`verify_occurrence_completion_source` 后，完成核验先于环境核验及续跑。源结果尚未找到时，
已配置的续跑路径仍可评估中断。验证拒绝或失败会进入扫描错误状态。重启可先读取已发布的
完成证据，避免再次调用宿主校验器。

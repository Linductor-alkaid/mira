# DEC-251 评估已中断的重复触发任务

> 状态：Accepted
> 日期：2026-12-08
> 负责人：Mira Maintainers
> 所属工作项：M30-37
> 依据：[DEC-232](DEC-232-evaluate-inflight-goal-recovery.md)、[DEC-239](DEC-239-redeliver-unstarted-recurring-occurrences.md)、[DEC-250](DEC-250-read-recurring-occurrence-history.md)

宿主可从触发历史选择当前活跃计划版本中已经准入的触发。在停止旧执行者后，宿主通过
`evaluate_coordinated_occurrence_recovery` 取得原任务的恢复投影。评估独立于自动启动恢复扫描，
因此已退出该扫描的触发也可评估。已验证完成的任务通过完成证据查询处理。

入口复用一次性目标的原准入核对、任务重放和核验观察。它返回当前触发的派发回执、检查点及
待核验副作用。历史为空或已到终态时直接返回投影。当前授权、计划版本和派发绑定均在返回前
重新核对。评估本身只读，持久核验和恢复执行仍由 M30-37 跟踪。

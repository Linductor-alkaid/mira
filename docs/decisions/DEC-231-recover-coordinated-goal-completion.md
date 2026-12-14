# DEC-231 用持久结果恢复一次性目标兑现

> 状态：Accepted
> 日期：2026-12-07
> 负责人：Mira Maintainers
> 所属工作项：M30-37
> 依据：[DEC-155](DEC-155-durable-before-live-task-completion.md)、[DEC-173](DEC-173-host-verified-goal-completion.md)、[DEC-229](DEC-229-coordinated-goal-dispatch.md)

宿主可以给协调层派发器提供结果定位器和验证器。派发器先查原任务的完成证明，当完成证明
缺失且当前 Runtime 查不到原任务时，凭有效授权核对原操作的持久准入。宿主定位并核验已写入
任务事件库的结果。派发器复核当前授权，用现有登记路径补写完成证明并兑现一次性目标。

缺少结果时，目标保持待兑现。恢复保留原操作、会话和任务标识，同样适用于当前会话处于
人工接管的情况。生产宿主的结果适配及缺少结果时的执行恢复继续由 M30-37 跟踪。

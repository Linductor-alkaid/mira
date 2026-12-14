# DEC-269 重启中断的文本承诺评估

> 状态：Accepted
> 日期：2026-12-10
> 负责人：Mira Maintainers
> 所属工作项：M30-37
> 依据：[DEC-231](DEC-231-recover-coordinated-goal-completion.md)、[DEC-238](DEC-238-redeliver-unstarted-goal-dispatches.md)

`CoordinatedGoalAutomaticRecovery::can_restart_evaluation` 为一次性派发启用重新评估模式。
派发器先对账已有完成证据和宿主结果。宿主确认原进程已退出，为当前主体打开新的自主会话，
并给出原任务的持久事件是否证明外部交付尚未开始。协调器在准入前后核对授权、派发和该结论，
切换派发后通过 `start_task` 调用同一执行入口。空任务流沿用 DEC-238。其余任务事件由宿主分类，
返回 `false` 时保留原派发。动作核验和重复计划仍沿各自的恢复契约处理。

CLI 在进入模型循环前写入 `CommitmentEvaluationStarted`。模型只能暂存候选文本。若原任务流
仅包含评估起点及该循环已知的评估事件，新的 CLI 进程可重新评估同一承诺。评估形成终态决定后
写入 `CommitmentEvaluationClosed`，它也标记了输出的开始边界。成功写 stdout 后，宿主持久
记录 `CommitmentDelivered`，再提交 Runtime 完成命令。该交付回执可独立用于重启后的兑现对账。

如果进程在评估关闭与交付回执之间中断，stdout 可能已写出。此时保留待兑现目标和原派发绑定，
等待可核对的交付证据。stdout 无法查询接收方是否收到结果。

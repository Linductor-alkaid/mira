# DEC-235 在派发周期恢复中断的一次性目标

> 状态：Accepted
> 日期：2026-12-07
> 负责人：Mira Maintainers
> 所属工作项：M30-37
> 依据：[DEC-231](DEC-231-recover-coordinated-goal-completion.md)、[DEC-233](DEC-233-record-coordinated-goal-verification.md)、[DEC-234](DEC-234-continue-verified-coordinated-goals.md)
>
> 2026-12-21：[DEC-303](DEC-303-task-convergence.md) 修订下述启动失败的处理。保留派发回执，未接手的执行尝试由 Mira 内部结算，不再交宿主接管。

宿主显式为协调层派发器配置原任务环境、检查点库、核验器和新任务启动回调。现有待兑现扫描
先处理完成证明及宿主已持久化的结果，再尝试恢复已从 Runtime 丢失的一次性任务。当前会话进入
自主状态后，派发器在同一个 Executor 扫描内观察、核验并切换派发。宿主收到新任务和源检查点
后接入现有执行循环。回调应在返回成功前确认执行入口已接受任务。

核验无法确认时保留原派发，允许下一次扫描重新观察。派发切换后，完成对账读取新任务的证明。
启动回调失败由扫描状态报告，宿主可通过回调收到的续跑回执接管已准入任务。参考宿主验收自动
核验、准入、交付及兑现，生产环境的启动和结果适配由 M30-37 跟踪。

2026-12-07 的 Linux 参考宿主验收把新任务交给 `AgentLoop`。循环根据动作后的新观察
验证目标后，宿主才提交 Runtime 完成命令。派发器在后续扫描消费该任务的持久完成证据。
见[续跑执行验收](../plans/m30-memory-acceptance.md#history-inflight-goal-agent-loop)。

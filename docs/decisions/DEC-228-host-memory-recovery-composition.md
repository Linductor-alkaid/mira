# DEC-228 宿主装配三条持久记忆恢复路径

> 状态：Accepted
> 日期：2026-12-07
> 负责人：Mira Maintainers
> 所属工作项：M30-38
> 依据：[DEC-216](DEC-216-periodic-settled-memory-recovery.md)、[DEC-225](DEC-225-periodic-skill-hint-recovery.md)、[DEC-227](DEC-227-periodic-world-fact-consumption.md)

集成宿主可用同一入口启动结算 Record、技能提示和世界事实的周期恢复。三个消费者沿用各自的
授权、进度和持久回执，共用宿主给定的 Executor。每条路径独立推进并保留单独的状态与错误，
一种授权暂不可用时，其他路径仍可进展。

启动失败后回收本次已启动的消费者。关闭依反向装配顺序尝试关闭全部消费者，返回首个错误。
每条路径使用自己的关闭超时。宿主须在关闭成功后再关闭协调器、WorkflowRuntime、存储和
Executor。参考宿主验证三条路径共用事件库和记忆库，以及授权恢复后接续消费。

包含对话承诺的宿主装配见 [DEC-246](DEC-246-compose-durable-memory-recovery-host.md)。

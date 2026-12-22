# DEC-259 为已有重复触发单独启动恢复扫描
> 状态：Retired（M47）
> 该历史装配已由唯一 `open + receive` 服务内部接管；本文仅保留决策背景。

> 状态：Accepted
> 日期：2026-12-08
> 负责人：Mira Maintainers
> 所属工作项：M30-37
> 依据：[DEC-255](DEC-255-poll-started-recurring-occurrence-recovery.md)、[DEC-257](DEC-257-reconcile-recurring-occurrence-completion.md)、[DEC-258](DEC-258-discover-recurring-recovery-owners.md)

协调派发器增加 `recover_recurring_only`。宿主可用 `dispatch_owners` 找到待恢复的归属，
然后为该归属启动一个仅消费已有重复触发恢复队列的派发器。模式覆盖已发布完成证据的对账，
以及宿主配置的结果核验、重新交付和核验续跑。后两条执行路径沿用现有的会话、当前授权和
任务启动检查。待对账记录保留首次登记时间与计划的下一触发时间。

`recover_recurring_only` 默认为 `false`。开启时跳过一次性到期和待兑现扫描以及新到期重复
计划。宿主可以把恢复派发器装入 `DurableMemoryRecoveryHost`，也可以单独持有该派发器。
仅进行完成对账时，沿用原事件库、任务准入和恢复队列授权，启动回调可省略。配置执行恢复时，
仍需提供 Runtime ID、检查点库和环境，一次性任务的核验和续跑回调可省略。
验收见 [M30 独立恢复验收](../plans/m30-memory-acceptance.md#history-recurring-recovery-only)。

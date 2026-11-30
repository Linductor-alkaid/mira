# DEC-188：用世界事实的验证证据确认记忆重要性

> 状态：Accepted
> 日期：2026-11-30
> 负责人：Mira Maintainers
> 冻结里程碑：M30
> 依据：[DEC-156](DEC-156-m30-implementation-freeze.md)、[DEC-162](DEC-162-verified-world-fact-recording.md)、[DEC-187](DEC-187-durable-memory-usage.md)

## 决策

宿主明确给出 `[0,1]` 内的评估值，引用现有的已提交 `TaskFactVerified` 来源，以及已写入
世界事实的精确记录 ID 和版本。确认入口复用事实记录的事件验证与授权租约。SQLite 在
同一写事务复核记录当前性、范围、擦除屏障、结构化属性、事实内容与该事件的 provenance。
确认同时要求可信事实和明确评估。重复观察沿既有证据契约处理，检索先验独立保存。

SQLite schema 1.12 为确认值建立独立表。同版本、同来源、同评估值重投为幂等成功；
同一存活版本上的其他评估返回冲突，保留已确认的值。版本变更、离开 Active 和擦除
按与计数相同的生命周期条件清理投影。存储等待超时后撤销尚未开始的写入，已经开始的
事务结算前保持租约。宿主可重新取得授权后提交原评估重试。

`memory_value` 在一个读快照内返回精确版本的可选确认值、使用次数与最近使用时间。
既有记录迁移后确认值为空。确认值供 M31 的价值策略消费。显式用户意图的接入见
[DEC-189](DEC-189-explicit-preference-importance.md)。

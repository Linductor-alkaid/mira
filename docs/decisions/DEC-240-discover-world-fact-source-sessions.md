# DEC-240 从持久目录发现世界事实来源会话

> 状态：Accepted
> 日期：2026-12-07
> 负责人：Mira Maintainers
> 所属工作项：M30-38
> 依据：[DEC-224](DEC-224-durable-skill-hint-session-discovery.md)、[DEC-226](DEC-226-session-world-fact-consumption.md)、[DEC-228](DEC-228-host-memory-recovery-composition.md)

`VerifiedFactPublisher` 在证据核验及授权通过后，为 Environment 或 Application 范围的事实按
来源范围和键写入持久会话目录。目录每个 Runtime 和会话只登记一次。先确认目录已持久化，再
发布事实。若进程在两次写入之间退出，消费端会看到一个可轮询的空来源。后续发布可复用原条目。

宿主可在世界事实周期恢复及组合入口启用会话发现，并按映射指定来源范围、键和可选的 Runtime
过滤。消费者分页轮询目录，先请求宿主授权，再读取会话。沿用每个 Runtime、会话和目标映射的
持久进度及逐事件写入租约。宿主仍可按已知会话消费早期事件。旧日志在对应来源再次通过发布器
登记后也可进入发现路径，已有的会话游标可继续复用。

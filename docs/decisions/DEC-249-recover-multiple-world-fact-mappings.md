# DEC-249 同一宿主恢复多项世界事实映射

> 状态：Accepted
> 日期：2026-12-08
> 负责人：Mira Maintainers
> 所属工作项：M30-38
> 依据：[DEC-226](DEC-226-session-world-fact-consumption.md)、[DEC-240](DEC-240-discover-world-fact-source-sessions.md)、[DEC-246](DEC-246-compose-durable-memory-recovery-host.md)

宿主可在主要世界事实映射之外配置其他映射。每项映射复用现有恢复器及宿主提供的
Kairo Executor、事件库和长期记忆库。配置分别提供来源读取授权、逐事件写入租约和观察器，
每项映射按现有游标格式恢复。宿主拒绝指向同一游标且覆盖范围重叠的配置。

`world` 提供主要映射的状态，`additional_world` 按配置顺序提供其余映射的状态。
宿主按启动顺序的反向排空映射，向调用者返回首个关闭错误。启动失败时已启动的消费者
在返回前退出。

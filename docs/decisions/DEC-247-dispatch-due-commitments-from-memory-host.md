# DEC-247 在持久记忆宿主中派发到期承诺
> 状态：Retired（M47）
> 该历史装配已由唯一 `open + receive` 服务内部接管；本文仅保留决策背景。

> 状态：Accepted
> 日期：2026-12-08
> 负责人：Mira Maintainers
> 所属工作项：M30-37、M30-38
> 依据：[DEC-229](DEC-229-coordinated-goal-dispatch.md)、[DEC-237](DEC-237-start-dispatched-goal-tasks.md)、[DEC-246](DEC-246-compose-durable-memory-recovery-host.md)

宿主通过 `DurableMemoryRecoveryHost::start_with_dispatch` 显式启用到期派发，使用承诺恢复的
目标归属、目标库、事件库和 Kairo Executor。宿主绑定已经打开的自主会话，分别提供承诺
来源授权和派发时的常驻授权。来源授权允许记录承诺，派发授权在准入和启动前由协调层复核。
宿主提供任务启动回调，协调层在持久派发回执登记后交付任务。扫描再读可信完成证据推进兑现。

组合入口复用既有派发器和四路恢复入口，将派发最后启动、最先关闭。关闭等待派发回调协作
退出，四路恢复各自使用 `timeout_per_path`。外部 owner 在所有路径排空前保留 Runtime、协调器、
长期记忆、技能目录和 Executor，并将同一事件库配置给协调器。各路径的状态可独立查询。

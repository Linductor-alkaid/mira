# DEC-246 在持久记忆宿主中装配对话承诺
> 状态：Retired（M47）
> 该历史装配已由唯一 `open + receive` 服务内部接管；本文仅保留决策背景。

> 状态：Accepted
> 日期：2026-12-08
> 负责人：Mira Maintainers
> 所属工作项：M30-38
> 依据：[DEC-228](DEC-228-host-memory-recovery-composition.md)、[DEC-242](DEC-242-discover-conversation-commitment-sources.md)、[DEC-244](DEC-244-commit-conversation-goals-with-receipts.md)

`Mira::memory_host` 提供 `DurableMemoryRecoveryHost`。宿主一次启动即可装配结算 Record、技能提示、
世界事实与对话承诺。承诺消费者从共享持久事件库发现来源会话，并使用宿主给定的目标库、归属、
来源授权和分类器。四条路径共用宿主的 Kairo Executor，各自保留持久进度和状态。

新的宿主模块依赖 Workflow 和 State Store 的公共接口。原三路宿主入口继续由 Workflow 提供。
启动失败时回收已启动的消费者。关闭时先排空承诺消费者，再尝试关闭其余路径，返回首个错误。
关闭超时后由外部宿主保留依赖并重试。四路装配覆盖参考宿主的运行验证，生产接线仍归 M30-38。

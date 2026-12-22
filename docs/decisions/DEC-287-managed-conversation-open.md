# DEC-287 持久文本会话的默认装配

> 状态：Accepted
> 日期：2026-12-14
> 工作项：M37-08、MNT-202612-CONS-05

**2026-12-21 新阶段适用范围**（[DEC-294](DEC-294-product-baseline.md)）：
`P-03` 在 [DEC-290](DEC-290-unified-agent-host.md) 收回会话选择权的基础上，
将默认装配收窄为唯一的 `open` + `receive`。下文的 `start` 等旧装配不是新产品入口。

普通文本宿主通过 `ManagedConversation::open` 提交私有数据目录、会话与渠道身份、外部 Executor、
环境和已配置的模型 Provider。Mira 使用现有文件布局连接事件、检查点、工件、会话索引、社交和记忆存储，
并负责 Runtime、Coordinator、Gateway 及承诺服务的启动和逆序关闭。宿主负责会话 ID 选择、凭据、
模型传输、渠道授权与发送。轮询模式由启动配置选择。收发接口仍为 `receive` 和渠道 `send` 回调。

保留接受预装配服务的 `start` 供自定义部署，以及文件技能、记忆维护等专用入口。把固定装配留在示例会让
每个渠道重复打开存储并维护初始化和退出顺序。新入口沿用 `Mira::memory_host` 的现有模块依赖和稳定数据布局，
并借用已初始化的 kairo Executor。调用方在非 worker 线程关闭会话后回收外部 Executor 和适配器。

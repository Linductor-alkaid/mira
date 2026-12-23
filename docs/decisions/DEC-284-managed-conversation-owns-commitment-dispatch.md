# DEC-284 受管对话拥有承诺派发

> 状态：Accepted
> 日期：2026-12-11
> 负责人：Mira Maintainers
> 冻结里程碑：M37
> 2026-12-21 复核：下述 `run_admitted_task` 属于待撤测试装配。任务归属与推进以 [DEC-303](DEC-303-task-convergence.md) 和 [DEC-321](DEC-321-real-service-dependencies.md) 为准。
> 依据：[DEC-283](DEC-283-shared-conversation-egress.md)、[DEC-246](DEC-246-compose-durable-memory-recovery-host.md)

`ManagedConversation` 发布于 `Mira::memory_host`。`start` 接收已配置的 Runtime 服务与渠道，按可选的
承诺绑定启动到期派发。类内固定接线包括 SQLite 权限范围、kairo 调度、承诺评估、完成事件核验及
中断恢复。`close` 停止派发并在释放 SQLite 之前等待扫描退出。关闭结果汇总派发诊断。

渠道授权和真实派发取决于部署，继续由宿主提供。承诺绑定包含接收地址与恢复所需的会话、数据目录、
Checkpoint、Environment 和独立 Gateway。单次扫描、履约查询及 `run_admitted_task` 都属于内部执行。
对已有 Goal store 或自定义执行器进行组合的消费者仍可使用通用派发 API。

复用现有 memory_host 层可以维持 Core 与 SQLite 的依赖方向，并沿用已导出的 CMake 目标。示例新增目标
依赖 `memory_host`；`memory_host` 通过 kairo 公共头消费运行任务。同步 `receive` 沿用原来的有界等待。

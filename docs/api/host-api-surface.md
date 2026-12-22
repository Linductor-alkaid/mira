# Mira 宿主接口审计

> 状态：Active
> 更新日期：2026-12-21
> 工作项：M37-08、M37-12、M40-04i、MNT-202612-CONS-05、M44-02
> 决策：[DEC-284](../decisions/DEC-284-managed-conversation-owns-commitment-dispatch.md)、[DEC-290](../decisions/DEC-290-unified-agent-host.md)、[DEC-307](../decisions/DEC-307-asset-convergence.md)

## 安装面与常用入口

M44-02 开发树有 129 个 `include/mira` 下的 `.hpp` 文件。顶层 116 个、适配器 11 个、`detail` 2 个。
[CMake 安装规则](../../CMakeLists.txt) 复制整棵 `include/`。Linux Debug 构建导出 10 个 `Mira::`
目标，包括 SQLite 链接依赖。PNG 和 TLS 选项会改变导出列表。头文件数用于度量安装面，
常驻对话路径的调用数和安装面分别记录。

常驻文本从 [`Mira::memory_host`](managed-conversation.md) 接入，调用 `open`、`receive`、`close`，
提供 `authorize` 和 `send`。普通宿主传入私有目录、稳定 Agent 身份、认证路由集合、外部 Executor、环境和模型 Provider 工厂。
Mira 装配 Runtime、Coordinator、Gateway 和持久层。到期工作独立于入站调用。工厂提供一个入站 Provider，每个主体的到期工作各用一个独立的同 Profile Provider。
终端所有输入格式都走同一个 `receive`。外部消息 ID 只用于重投识别。

单环境嵌入属于存量低层实现，见[绑定与接管测试](../../tests/m1/m1_core_test.cpp#L333)。由外部 owner 调用 `MiraRuntime::initialize(environment, command_wait, principal)`，成功后发布实例。`submit_task(TaskSpec)` 分配独立任务，必须检查命令结算。初始化返回的内部身份可供 Workflow 和接管使用。无绑定、接管中和绑定关闭后的提交无法执行，其他会话不会被自动选用。停机仍由 owner 调用 `finish_shutdown()` 并检查报告。该低层接纳仅供已授权的执行目标使用，保留上层消息的认证和重投检查。

## 按消费者核对

| 现有入口 | 仓库内的使用场景与功能 | 接线判断 |
| --- | --- | --- |
| `ManagedConversation` 和 `ConversationChannel` | [受管终端模式](../../examples/memory_chat.cpp) 把已认证文本交给 `receive`，把普通回复及到期通知写入 stdout。进程测试在零入站时验证主动外发。 | 生命周期和消息进出属于常驻宿主契约。渠道身份校验、发送凭据、目的地权限和最终送达证据由适配器决定。 |
| `GoalDispatchPoller`、`start_coordinated_goal_dispatch` 与自动恢复配置 | [协调派发测试](../../tests/m30/m30_coordinated_goal_dispatch_test.cpp) 用自定义执行与回执验证消费已接纳任务。普通输入、显式消息 ID 输入和仅派发进程共用恢复和履约证据。 | 固定的文本承诺流程已移入 `ManagedConversation`。通用派发扩展保留任务执行、完成证据和存储组合。后续按外部用量评估其安装位置。 |
| `InteractionCoordinator`、`ConversationLoop`、`MemoryAgentService` | [默认记忆 CLI](../../examples/memory_chat.cpp) 通过受管入口获得准入、历史、社交、承诺和记忆写回。[交互恢复示例](../../examples/interaction_recovery_host_consumer.cpp) 直接编排澄清、检查点与恢复。 | 常驻文本轮次由 Mira 装配。自定义恢复、文件技能和遗忘命令使用专用接口。 |
| `DurableMemoryRecoveryHost`、状态库与 Workflow | [持久记忆组合入口](../../src/host/durable_memory_recovery_host.cpp) 管理恢复消费者，配置可携带自定义任务执行和证据回调。[Workflow 示例](../../examples/workflow_runtime_host_consumer.cpp) 提交自己的 IR 与运行策略。 | 普通会话的目录布局、事件库、checkpoint 与调用顺序由 `open` 装配。存储替换、Workspace 数据策略和直接运行 IR 属于专门接入。 |
| `MiraRuntime`、kairo | [内部压力测试](../../tests/stress/runtime_ordering_stress_test.cpp)直接验证命令顺序与终态。[调度诊断宿主](../../examples/runtime_scheduling_host_consumer.cpp) 消费路由、队列和拒绝诊断。 | 普通宿主可经受管层间接使用 Session、Task 与状态转换。kairo 生命周期仍由外部 owner 管理，常驻入口收到已初始化的实例。现有低层声明不代表新版宿主契约。 |
| `IEnvironment`、模型 Provider、适配器与工具注册 | [终端](../../examples/memory_chat.cpp) 为模型配置 Socket、TLS 与 Provider。[Android 适配器](../../include/mira/adapters/android/android_host_adapter.hpp) 接入设备观察与输入。 | 设备能力、凭据、渠道和部署策略属于外部输入。各部署相同的超时传播、能力校验、路由与任务状态收敛到 Mira。 |

## M37-08 后续顺序

[DEC-287](../decisions/DEC-287-managed-conversation-open.md) 已将固定启动接线移入 `open`。
异步收件和持久唤醒仍待验收，届时分别定义接纳回执与后续输出。[M44](../plans/m44-public-contract-and-retirement.md) 按新版宿主契约收窄安装面，不提供旧版兼容或迁移。

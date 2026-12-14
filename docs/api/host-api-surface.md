# Mira 宿主接口审计

> 状态：Active
> 更新日期：2026-12-14
> 工作项：M37-08、MNT-202612-CONS-05
> 决策：[DEC-284](../decisions/DEC-284-managed-conversation-owns-commitment-dispatch.md)

## 安装面与常用入口

本次工作区有 120 个 `include/mira` 下的 `.hpp` 文件。顶层 111 个、适配器 7 个、`detail` 2 个。
[CMake 安装规则](../../CMakeLists.txt) 复制整棵 `include/`。Linux Debug 构建导出 10 个 `Mira::`
目标，包括 SQLite 链接依赖。PNG 和 TLS 选项会改变导出列表。头文件数用于度量安装面，
常驻对话路径的调用数和安装面分别记录。

常驻对话从 [`Mira::memory_host`](managed-conversation.md) 接入，按 `start`、`receive`、`close`
管理实例，提供 `authorize` 和 `send` 两个渠道回调。到期工作无须入站调用。调用方目前仍需提供已经
装配好的 Runtime、Coordinator、Gateway 和事件库。启用承诺派发时还需绑定会话与恢复资源。

## 按消费者核对

| 现有入口 | 仓库内的使用场景与功能 | 接线判断 |
| --- | --- | --- |
| `ManagedConversation` 和 `ConversationChannel` | [受管终端模式](../../examples/memory_chat.cpp) 把已认证文本交给 `receive`，把普通回复及到期通知写入 stdout。进程测试在零入站时验证主动外发。 | 生命周期和消息进出属于常驻宿主契约。渠道身份校验、发送凭据、目的地权限和最终送达证据由适配器决定。 |
| `GoalDispatchPoller`、`start_coordinated_goal_dispatch` 与自动恢复配置 | [协调派发测试](../../tests/m30/m30_coordinated_goal_dispatch_test.cpp) 用自定义执行与回执验证消费已接纳任务。受管终端两种模式的承诺评估共用相同恢复和履约证据。 | 固定的文本承诺流程已移入 `ManagedConversation`。通用派发扩展保留任务执行、完成证据和存储组合。后续按外部用量评估其安装位置。 |
| `InteractionCoordinator`、`ConversationLoop`、`MemoryAgentService` | [默认记忆 CLI](../../examples/memory_chat.cpp) 逐轮准入、注册消息 sink、召回、运行、结算及记录记忆。[交互恢复示例](../../examples/interaction_recovery_host_consumer.cpp) 直接编排澄清、检查点与恢复。 | 受管入口已接入记忆召回、使用登记和写回。默认 CLI 的历史索引、社交、承诺记录、澄清和遗忘仍需用进程测试对齐。保留专用恢复和路由组合能力。 |
| `DurableMemoryRecoveryHost`、状态库与 Workflow | [持久记忆组合入口](../../src/host/durable_memory_recovery_host.cpp) 管理恢复消费者，配置可携带自定义任务执行和证据回调。[Workflow 示例](../../examples/workflow_runtime_host_consumer.cpp) 提交自己的 IR 与运行策略。 | 普通宿主的数据目录、事件库、checkpoint 和调用顺序可由受管层统一绑定。存储替换、Workspace 数据策略和直接运行 IR 属于专门接入。 |
| `MiraRuntime`、`RuntimeBaseline`、kairo | [最小宿主](../../examples/minimal_consumer.cpp) 直接驱动生命周期和模拟器。[调度诊断宿主](../../examples/runtime_scheduling_host_consumer.cpp) 消费路由、队列和拒绝诊断。 | 普通宿主可经受管层间接使用 Session、Task 与状态转换。kairo 生命周期仍由外部 owner 管理，常驻入口收到已初始化的实例。细粒度控制与诊断供专用宿主使用。 |
| `IEnvironment`、模型 Provider、适配器与工具注册 | [终端](../../examples/memory_chat.cpp) 为模型配置 Socket、TLS 与模型路由。[Android 适配器](../../include/mira/adapters/android/android_host_adapter.hpp) 接入设备观察与输入。 | 设备能力、凭据、渠道和部署策略属于外部输入。各部署相同的超时传播、能力校验、路由与任务状态收敛到 Mira。 |

## M37-08 后续顺序

普通 CLI 已复用受管记忆轮次。会话索引、社交工具和承诺创建使用启动时绑定的部署资源。
见 [DEC-286](../decisions/DEC-286-managed-dialog-turn.md)。

1. 把同一受管入口内部的实例装配集中起来。为正常部署收敛到数据位置、外部能力和策略参数，按仓库
   约定保留 Executor 外部所有权。
2. 验收异步收件和持久唤醒，再把常驻入口的接纳回执与后续输出分别定义。专用组合与适配器仍有
   独立入口。安装包的裁剪需要外部消费者清单与迁移验证。

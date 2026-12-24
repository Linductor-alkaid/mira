# DEC-323：所有任务来源共用 Mira 内部任务智能体激活边界

> 状态：Superseded · 2026-12-21 由 [DEC-325](DEC-325-role-messages-and-continuity.md) 替代。任务建立由决策决定，到期不再直启任务。原内部统一执行边界保留。
>
> 历史记录 · 日期：2026-12-21 · 负责人：Mira Maintainers
>
> 依据：[M48 智能体架构计划](../plans/m48-agent-architecture.md)、
> [DEC-322](DEC-322-internal-agent-activation.md)。

## 背景

Mira 已经有由 `MiraRuntime` 持有的 `TaskAgentRuntime`，但决策立即派发、到期、自主派发
仍可能以不同的回调或宿主装配形式进入执行循环。与此同时，外部对话入口还没有完成对外
智能体的正式内部接线；如果把外部输入直接当作任务激活，就会跳过对外智能体和决策智能体，
把“接收社会消息”和“执行内部任务”错误地合并。

## 决定

1. `MiraRuntime::activate_task_agent(TaskAgentActivationRequest)` 是任务智能体的唯一内部
   激活边界。它只能由 Mira 内部的决策/自主调度路径调用，不能由对话入口或宿主直接把外部
   消息转成任务执行。
2. 请求只携带任务 ID、触发来源和执行上下文；触发来源只能作为审计元数据，不创建不同的
   循环、调度器、预算或生命周期设施。
3. 触发来源固定为 `Immediate`、`Scheduled`、`Autonomous` 和 `Decision`。四者都复用
   `TaskAgentRuntime`、`SubagentCoordinator` 和现有共享 `ConversationLoop`。
   其中 `Immediate` 表示 Mira 内部决策的立即派发，不表示 `open + receive` 的外部输入。
4. 当运行时已经配置了内部 `TaskAgentRuntime`，到期/递归到期派发必须由该内部边界激活，
   不再使用调用方提供的 starter 回调。未配置内部运行时的旧测试夹具仍可以使用回调，以便
   在后续删除测试专用兼容面前维持存储派发器本身的回归覆盖；这不构成生产装配路线。
5. 该决定不把任务智能体激活解释为任务完成。真实观察、动作效果、目标验证和对外交付仍
   由后续 M48 工作项分别确认。

## 代码证据

- `src/internal/mira/task_agent_runtime.hpp`：触发来源和统一请求类型。
- `src/runtime/runtime.cpp`：Runtime 只转交给 Mira-owned `TaskAgentRuntime`。
- `src/model/task_agent_runtime.cpp`：所有触发来源进入同一个 `SubagentCoordinator::start_parent()`。
- `src/storage/coordinated_goal_dispatch.cpp`：配置了内部任务运行时后，到期派发使用
  `TaskAgentTrigger::Scheduled`，不采用外部 starter。
- `src/interaction/interaction_coordinator.cpp`：外部输入只进入接纳、路由和待处理队列，
  不直接调用 `MiraRuntime::activate_task_agent()`。
- `tests/m48/m48_agent_architecture_test.cpp`：验证交互入口不会激活任务智能体；内部决策/自主
  激活和重复激活仍由同一内部所有者处理。

## 当前边界

本决定完成了统一激活契约和到期派发的内部接线，但不宣称决策智能体的立即派发、自主状态
触发、外部对话进入对外智能体、四类智能体交接或完整任务闭环已经完成。未接通部分继续由
M48-03、M48-04 和 M48-05 跟踪。此前把对话入口直接接到任务智能体的实现已撤销。

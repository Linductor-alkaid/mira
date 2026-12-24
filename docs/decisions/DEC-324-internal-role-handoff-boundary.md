# DEC-324：先建立 Mira 内部角色交接，再接唯一对话入口

> 状态：Accepted · 日期：2026-12-21 · 负责人：Mira Maintainers
>
> 依据：[M48 智能体架构计划](../plans/m48-agent-architecture.md)、
> [DEC-317](DEC-317-role-context-and-action.md)、[DEC-322](DEC-322-internal-agent-activation.md)

## 决定

1. `open + receive` 在本阶段不直接接任务智能体，也不绕过角色边界。先由 Mira 内部建立
   对外、决策、任务、记忆四类角色的最小交接和独立上下文所有权，内部边界稳定后再接公开
   对话服务。
2. 外部消息只进入对外智能体维护的单一、按时间排序的序列。接纳外部消息不会自动唤起
   决策智能体、创建任务或产生工具副作用；对外智能体是否向决策智能体提供某条信息，必须
   通过显式交接。
3. 决策智能体派发任务只能调用 `MiraRuntime::dispatch_decision_task()`，该函数再进入
   已有的 `activate_task_agent()`，并把审计触发来源固定为 `Decision`。对话入口不得把
   外部输入转换为任务激活。
4. 记忆智能体接收显式记录候选，处于主消息路径之外。其评分、整理和清扫可以异步装配，
   但不改变已发生的对外事实，也不能作为外部消息接纳的隐式前置条件。
5. 四类角色继续复用现有 AgentLoop/ConversationLoop 实现；本决定只增加角色交接边界，
   不增加角色专用循环、线程、调度器、恢复器或 Harness 预算。
6. **2026-12-21 纠正（M48-06）**：部署者直接控制 Mira 的启动与停止，不接管角色或指挥
   运行中的步骤。角色只需要内部协作取消与关闭。撤销 `8d848b8` 引入的角色接管开关：它会
   中断无关推理，又不能证明设备已经停止。按 [DEC-300](DEC-300-runtime-lifecycle.md)，
   共享资源的工具及平台适配器负责让出、确认释放、空闲后恢复可用；再次动作前重新观察。
   任务可以据工具结果等待或改换做法，资源占用本身不取消任务、不暂停角色。

## 代码证据

- `src/internal/mira/agent_role_runtime.hpp`：角色独立上下文、外部消息接纳、显式决策提供、
  决策任务派发和记忆候选边界。
- `src/model/agent_role_runtime.cpp`：外部消息只写入对外上下文；决策提供和记忆提供分别
  产生角色事件；决策任务经 `MiraRuntime::activate_task_agent()` 进入同一任务运行时。
- `src/runtime/runtime.cpp`、`src/internal/mira/runtime.hpp`：MiraRuntime 持有并关闭角色
  运行时，不向宿主暴露 AgentLoop 装配权。
- `tests/m48/m48_agent_architecture_test.cpp`：验证显式决策交接、外部接纳前任务保持
  `Idle`，以及决策派发使用 `Decision` 触发。

## 当前未完成

本决定不宣称对外/决策角色已经完成工具授权、社会行为交付、任务结果交接或记忆评分；也不宣称
`ManagedConversation::open + receive` 已经接入。当前已补齐显式的共享 ConversationLoop 推进
边界，并补齐角色循环的内部协作取消和 owner 关闭语义；入口仍需
由后续内部编排调用，且 Executor 提交拒绝专项验证、迟到动作结果验证和结果交接仍需在
M48-06 后续切片完成，再接唯一公开对话入口。

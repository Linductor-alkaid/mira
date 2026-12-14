# DEC-288 对外会话调度任务，任务会话按步骤选择执行方式

> 状态：Accepted
> 日期：2026-12-14
> 负责人：Mira Maintainers
> 冻结里程碑：M37-08、M37-09、M37-11
> 关联决策：细化 [DEC-014](DEC-014-agent-harness-workflow-dual-plane.md) 第 2、3 条与
> [DEC-202](DEC-202-outward-and-task-conversations.md) 第 1～3 条，保留两者的分层与生命周期。

## 背景与问题

当前受管文本入口为一轮输入创建任务并驱动 `ConversationLoop`。宿主还可以单独启动
`AgentLoop` 或 `WorkflowRuntime`。一轮答复结束后，设备上的工作可能刚开始。界面变化时，
原本适用的流程也可能只能完成一部分。需要明确由谁选路，谁持有进度，以及何时允许交接。

## 决策

1. 同一 Mira 个体通过逻辑对外会话决定回复、澄清、关联已有任务或提出新工作。接纳后，
   Runtime 持有独立任务的生命周期。对外会话取得任务标识和接纳回执即可继续交谈，按当前
   授权查询进度、传递指导和反馈结果。轮次结束不取消工作，接纳回执不代表目标完成。
2. 任务会话持有目标、计划版本、步骤、尝试和完成证据。在步骤边界，Mira 根据当前观察、
   已发布流程的适用条件、经验和可用能力选择下一步。已知步骤优先复用适用的 Workflow，
   局部匹配时只复用可独立执行的已验证段，未知环境交给 `AgentLoop`。分析、工具和受管
   子代理按各自能力调用。缺少必要信息时等待或澄清。已知流程仍可独立执行，无须逐步调用模型。
3. 受管宿主的编排层负责把结构化决定交给现有准入与调度机制。每次派发重新检查任务代次、
   计划版本、授权、能力、策略、资源与预算。模型不得从自然语言直接派发动作。保留
   [DEC-047](DEC-047-conversational-loop-and-canonical-tool-parts.md) 的两种循环契约，
   `Answered` 只结算对话，环境目标须经独立观察或可信检测核验。
4. 交接保留逻辑任务身份。Workflow Run 仍有自己的载体 Task，编排层关联其尝试与上层步骤。
   先停止原执行方派发、核对未决副作用并释放动作租约，再重新观察、准入下一执行方。同一
   环境不得并发操作。取消、撤权和 Human Takeover 优先封住新动作，迟到结果只供核对。
5. 遵守 [DEC-023](DEC-023-workflow-policy-set-runtime-semantics.md) 的策略和
   [DEC-031](DEC-031-agent-recovery-orchestration.md) 的无工具恢复协议。`WaitingAgent`
   由宿主显式处理。需要环境探索时，在任务层单独准入。不得给恢复模型增开设备工具、
   将 `Strict` 失败暗改为探索许可，或让 `DryRun` 触达环境。

## 备选方案

将设备操作并入对话循环会混淆答复与目标验证。把长任务作为同步工具等待会占住对外轮次。
创建任务时固定唯一执行方式则无法在界面变化后保留进度并局部换路。

## 影响与风险

新增的父子关联和交接记录需要跨重启对账，尤其要防止重复派发。工作统一由 kairo 管理，
沿用 `Mira::memory_host` 的装配方向，Core 不反向依赖 Workflow。现有宿主直达入口保留。

## 验证方式与工作项

按[会话设计](../design/outward-and-task-conversations.md)与
[M37](../plans/m37-independent-agent-and-delegation.md) 验收执行中继续对话、局部换路、
并发接管与重启对账。探索结果的使用见 [DEC-289](DEC-289-incremental-workflow-learning.md)。

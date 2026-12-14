# DEC-202：对外会话调度、任务会话与按轮上下文

> 状态：Accepted
> 日期：2026-12-01
> 负责人：Mira Maintainers
> 落地计划：[M37](../plans/m37-independent-agent-and-delegation.md)、[M32](../plans/m32-attention-focus-and-safe-switch.md)
> 详细设计：[对外会话和任务会话](../design/outward-and-task-conversations.md)

## 背景

同一个 Mira 可以同时履行多个委托，与不同的人持续交谈，也可以发起自己的工作。外部交谈、
任务执行及其证据拥有不同的生命周期。工作期间到达的新事实应能影响下一步行动，交谈焦点
变化后也应能从模型请求中移除已经无关的信息。

## 决策

1. 每个 Mira 个体有一个持久的逻辑对外会话。各通道把消息交给它，它根据个体状态、交谈对象、
   已接受的承诺、任务进度和记忆决定回复、等待、提供新证据给既有任务、协商或调度新工作。
   结构化决定走既有准入、调度和输出权限边界。模型请求和发送地址均按当前交谈对象及授权确定。
2. 每个 Task 拥有独立的任务会话。Mira 持久记录执行计划、步骤、完成条件、尝试和核验证据，
   在执行、重规划和恢复时读取。对外会话从 Runtime 的有界进度投影了解工作状态和可反馈结果。
3. 已路由的消息在目标会话的下一次安全边界进入，当前单次模型请求、单次工具调用或连续平台动作
   结算后接纳下一条消息，再决定下一步。可信停止、撤权和接管继续走独立安全入口。
4. 对外会话每次向模型发送请求时，按当前焦点重组相关的近期对话、已核验的任务状态和六类
   记忆证据。通常以所用模型总上下文窗口的 20%～50% 为输入占用目标，短请求按需取用。
   失去相关性的内容从请求中退出。数据库留存和可再召回性仍按 M30/M31 与
   [DEC-195](DEC-195-autonomous-memory-and-data-erasure.md) 管理，物理容量由 Layer 0 校验。
5. 2026-12-14 按 [DEC-288](DEC-288-task-execution-strategy.md) 补充。对外会话提交工作并取得
   回执后可继续交谈。任务会话按步骤调度适用的 Workflow、环境探索、推理或工具。用户可
   针对指定草稿提供指导，按 [DEC-289](DEC-289-incremental-workflow-learning.md) 处理。

## 参考与代价

采用 ZCode 的会话内持久 Todo 和步骤尝试关联思路，Mira 使用已有 Task 检查点、事件和工作流
记录。参考 MiniMax Code 的 Steer 在步骤结算点消费输入。显式维护消息接纳、执行进度和外发
回执会增加恢复状态及测试场景，因此复用已有协调与 Runtime 的所有权。会话迁移按
[DEC-196](DEC-196-agent-owned-decisions-and-social-participation.md) 保留 Mira 的接纳、
判断和履约责任。

- ZCode v4.0.0（`a4b44451`）的 `apps/zcode-cli/docs/design/v2/tool/10-todo.md` 和
  `apps/zcode-cli/docs/design/v2/workflow-session-linking.md`。
- MiniMax Code 的 [交互快捷键](https://github.com/MiniMax-AI/minimax-code/blob/main/README.md)与
  [步骤事件及外部续接实现](https://github.com/MiniMax-AI/minimax-code/blob/main/packages/agent-core/src/pi-turn-runner/events.ts)。

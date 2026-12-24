# M48：Mira 内部智能体架构正式接线

> 状态：In Progress
> 负责人：Mira Maintainers
> 所属计划：[Mira 实施总计划](mira-implementation-plan.md)
> 前置：M47 任务推进收敛；B02 已完成；B03 仍等待真实内部能力
> 更新日期：2026-12-21

## 目标

在不恢复旧入口、宿主编排或第二套 AgentLoop 的前提下，建立 Mira 内部统一的智能体运行
协调边界。决策智能体的立即派发、到期任务和自主状态触发最终使用同一个任务激活入口；
外部对话入口先进入对外智能体，不直接激活任务智能体。四类
智能体共用循环实现、分别维护上下文；任务只有在真实观察、动作效果和目标验证完成后才结算。

## 范围与非目标

### 范围

- 显式记录对外、决策、任务、记忆四类角色身份。
- 建立 Mira 内部角色运行协调者和统一任务激活入口。
- 将现有任务角色能力从显式外部装配收敛到内部激活路径。
- 让即时任务、到期任务和自主任务复用同一任务执行闭环。
- 接通任务观察、工具动作、效果查证、目标验证和 Runtime 终态。
- 明确角色结果交接、取消、Human Takeover、关闭和迟到结果边界。

### 非目标

- 不改 Mirage 或 Miracle。
- 不维护旧版本、双入口、回退路线或临时兼容线路。
- 不新增角色专用 AgentLoop、Workflow 专用恢复循环或到期任务专用循环。
- 不给 Harness 增加工具轮次、Agent 轮次、Token 或任务总时长预算。
- 不把平台工具下沉进 Core；环境工具由宿主提供或 Mira 自建。

## 工作项

- [x] `M48-01` 在共享循环规格中显式记录四类角色身份；任务角色默认使用 Task，事件
  审计携带角色身份。该切片不宣称正式自动接线。

### M48-01 验证记录

2026-12-21：`cmake --build build/debug -j10` 通过；`ctest --test-dir build/debug -j4
--timeout 90 --output-on-failure` 全量通过（224/224）；`python3 tools/check_architecture.py .`、
`python3 tools/check_platform_boundary.py .`、`python3 tools/check_docs.py .` 和 `git diff --check`
通过。该验证只确认角色字段、共享循环和事件审计的编译及现有回归兼容性，不把角色身份
字段解释为 M48 正式生产自动接线。
- [x] `M48-02` 建立 Mira 内部角色运行协调者，持有模型、工具、事件和工件依赖，统一
  创建任务角色上下文；`start_parent()` 不再作为宿主任务入口。

### M48-02 验证记录

2026-12-21：新增 `TaskAgentRuntime` 作为 Mira Core 的唯一任务角色激活边界。
`MiraRuntime::configure_task_agent_runtime()` 一次性持有模型路由、Provider、事件和工件
依赖；`activate_task_agent()` 复制内部协调器所有权后再调用现有
`SubagentCoordinator::start_parent()`，避免 Runtime admission lock 与任务认领重入死锁。
触发来源和到期派发接线遵循 [DEC-323](../decisions/DEC-323-task-activation-triggers.md)。
激活仅接受 `Idle` 任务，重复激活由内部所有者返回 `AlreadyExists`；关闭路径先请求
取消，再关闭并回收已有协调器。没有新增 AgentLoop、线程池、调度器或 Harness 预算。

验证证据：`cmake --build build/debug --target mira_m48_agent_architecture_test -j10`
通过；`./build/debug/tests/mira_m48_agent_architecture_test` 通过。测试覆盖 Runtime
内部激活、共享任务循环执行、重复激活拒绝和关闭回收。该切片尚未接入决策立即派发和
自主状态触发；到期派发接线在 M48-03 第一切片中验证，也尚未接入 Mirage/Miracle。
- [ ] `M48-03` 将决策智能体的立即派发、到期任务和自主任务接入同一个内部任务激活入口；
  移除生产路径对任务 starter 的外部装配依赖。对话入口不属于本项的任务激活来源。

  2026-12-21：完成统一激活契约和到期派发的第一切片。新增
  `TaskAgentActivationRequest` 和四种触发来源，`MiraRuntime` 统一转交给 Mira-owned
  `TaskAgentRuntime`；当 Runtime 已配置任务运行时，到期与递归到期派发改用
  `TaskAgentTrigger::Scheduled`，不再选择传入的 starter 回调。

  复核后撤销错误的第二切片：`InteractionCoordinator` 曾把新外部输入直接以
  `TaskAgentTrigger::Immediate` 激活任务智能体。这违反对话入口应先进入对外智能体、再由
  决策智能体决定是否派发任务的架构，因此已移除。当前对话/交互协调边界只接纳并记录输入，
  不负责唤起任务智能体；对话进入对外智能体的正式内部运行边界属于后续 M48-05，不能用任务
  激活临时替代。`Immediate` 仅保留为 Mira 内部决策路径的审计触发类型。

  验证记录：`mira_m48_agent_architecture_test`、`mira_m30_coordinated_goal_dispatch_test`
  构建并通过；M48 测试明确验证交互入口不会激活任务智能体。`check_architecture.py`、
  `check_platform_boundary.py`、`check_docs.py` 和 `git diff --check` 通过。未执行带参数的
  crash probe；该程序无参数运行按设计返回用法状态 2，不作为失败回归。
- [ ] `M48-04` 完成任务闭环：观察、模型决策、工具/环境动作、重新观察、效果查证、目标
  验证、Runtime 终态和必要交付相互区分。
- [ ] `M48-05` 建立四类角色最小交接：对外消息时间序列、决策指导范围、任务执行结果和
  记忆智能体主路径外整理；不要求每次输入唤醒全部角色。

  2026-12-21：完成 M48-05 第一切片。新增 Mira-owned `AgentRoleRuntime`，由
  `MiraRuntime::configure_agent_role_runtime()` 持有四类角色的独立上下文和交接记录。
  外部消息只能进入对外角色的单一时间序列；对决策角色的提供必须通过显式
  `offer_agent_signal_to_decision()`，不会因为接纳外部消息而自动唤起决策、创建任务或
  触发工具。决策派发只能经 `dispatch_decision_task()` 进入既有唯一
  `activate_task_agent()`，强制审计为 `Decision` 触发；记忆角色通过显式记录候选接收主路径
  外的整理输入。该切片只建立职责和接线边界，不把模型输出、记忆评分或 `open + receive`
  公开入口提前接入，也没有新增 AgentLoop、调度器或预算。

  验证证据：`mira_m48_agent_architecture_test` 构建并通过；测试证明外部接纳只改变对外
  上下文，显式提供后才进入决策上下文，且任务在决策派发前保持 `Idle`。事件记录不写入
  外部正文，仅记录角色、输入 ID、顺序和字节数。该切片仍不宣称对外角色已经完成模型推理、
  工具调用或渠道交付；这些能力需在后续 M48-05/M48-06 完成后接入唯一 `open + receive`。

  2026-12-21：完成 M48-05 第二切片。`AgentRoleRuntime` 可选装配一个共享
  `ModelGateway`，并为对外、决策角色分别持有同一 `ConversationLoop` 实现的独立实例。
  `accept_external()` 与 `offer_to_decision()` 仍只接纳和记录；只有内部显式调用
  `advance_outward_agent()` 或 `advance_decision_agent()` 才会把已接纳内容送入对应循环。
  两个循环均由 Kairo blocking worker 管理，返回共享 future，完成后记录角色结算事件；不创建
  角色专用 loop、第二调度器或公开对话入口。该切片未接入外部工具授权、渠道交付、任务结果回传
  或记忆评分。

  验证证据：`mira_m48_agent_architecture_test` 构建并通过；测试证明模型 provider 在外部
  接纳后仍无调用，显式推进后对外和决策各完成一轮，并复用同一个 provider/ConversationLoop
  实现。
- [ ] `M48-06` 验证取消、接管、关闭、迟到模型响应、迟到动作结果和 Executor 提交拒绝；
  通过后才恢复 B03 唯一 `open + receive` 装配。

  2026-12-21：完成 M48-06 第一切片。角色循环现在支持显式协作取消、Human Takeover
  期间停止已有循环并阻止新的角色推进、释放接管后恢复推进，以及由外部 owner 统一关闭。
  Provider 在停止请求之后才返回的迟到结果会被统一结算为 `Cancelled`，不能以
  `Answered` 重新激活角色；关闭后的推进也会被拒绝。关闭使用独立串行化锁，避免并发关闭
  重复等待或由 worker 自等待。Executor 启动拒绝会返回 `ResourceExhausted` 并记录拒绝事件。

  验证证据：`mira_m48_agent_architecture_test` 构建并通过；测试覆盖显式取消、活动中的
  Human Takeover、接管期间拒绝新推进、释放接管后的恢复以及关闭后的拒绝。该切片仍未完成
  Executor 提交拒绝的可控专项测试、迟到动作结果边界和四类角色结果交接，因此不标记
  M48-06 完成，也不提前接入唯一 `open + receive`。

## 验收证据

M48 不以类、接口或单元测试存在作为完成依据。退出前必须提供：

1. 即时、到期、自主三类任务走同一内部激活函数的代码路径证据；
2. 任务角色由 Mira 内部接手，宿主不创建 AgentLoop 的生产边界证据；
3. 新鲜观察、原操作效果和目标验证都能独立影响终态；
4. 模型回答、工具调用、工具执行、外部效果、目标完成和对外交付分别可审计；
5. 取消、接管和关闭后不存在迟到结果重新激活任务；
6. Linux 构建、相关测试、架构检查、文档检查和 `git diff --check` 结果；
7. 未接入 Mirage/Miracle 的范围说明。

## 风险与阻塞

- `SubagentCoordinator::start_parent()` 仍是现有共享循环的内部能力；生产代码尚未发现
  Mirage/Miracle 直接调用它，但 M48-03 仍需核对并移除任务 starter 的外部装配依赖。
- 当前 `GoalDispatchPoller` 仍保留 starter 回调形态；它只作为未配置内部任务运行时的
  低层测试隔离面，生产 Mira Runtime 已不选择该回调路线。M48-03 完成前仍需移除不再有
  生产用途的外部装配 API。
- `InteractionCoordinator` 仍是历史的主体级输入协调/测试边界，不是新的唯一
  `open + receive` 对话服务，也不应通过配置 `TaskAgentRuntime` 获得任务入口语义。
- `TaskAgentRuntime` 当前已统一持有任务角色激活所需的模型、工具、事件和工件依赖；
  `AgentRoleRuntime` 已建立四类角色的最小交接边界；对外/决策的模型推理、工具授权、记忆评分以及正式
  `open + receive` 入口仍未接入，属于 M48-05/M48-06 的后续范围。

## 设计与决策依据

- [DEC-322](../decisions/DEC-322-internal-agent-activation.md)
- [角色、任务和执行交接](../design/task-handoff.md)
- [目标架构与状态所有权](../design/target-architecture.md)
- [新版实施顺序](../design/implementation-sequence.md)
- [DEC-317](../decisions/DEC-317-role-context-and-action.md)
- [DEC-321](../decisions/DEC-321-real-service-dependencies.md)

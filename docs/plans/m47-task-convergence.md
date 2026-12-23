# M47：任务推进收敛

> 状态：In Progress
> 负责人：Mira Maintainers
> 所属计划：[Mira 实施总计划](mira-implementation-plan.md)
> 前置：[M46 §26](m46-conversation-capability.md) 已通过 B03 受控验收；B04 尚未验收
> 更新日期：2026-12-21

## 目标

为 B04 做内部准备，先把“从已结算文字事后猜测承诺”的旧设施从 Mira 生产构建中移除，确保任务安排只能来自 Mira 在唯一 `open + receive` 处理过程中形成的明确 `FollowUpDecision`。到期派发继续保留，但后续将改由统一任务推进完成目标核验与交付，而不是继续扩大旧的独立文本循环。

## 范围与非目标

本阶段首个切片只处理历史事后分类/恢复装配：

- 移除 `GoalCommitmentClassifier`、`GoalCommitmentPoller` 及其发现会话的实现和安装头。
- 移除只依赖该设施的 `DurableMemoryRecoveryHost` 装配；记忆 Record/Recall 服务仍由 Mira 内部协调器提供。
- 保留明确决定的 `settle_follow_up_decision`、目标/周期计划记录、到期读取与恢复数据结构。
- 不在本切片重写到期派发、SubAgent、Workflow 或 Mirage；也不迁移旧数据或维护双入口。

## 设计与决策依据

- [任务收敛](../design/task-convergence.md) §2–4：明确决定建约，撤事后分类和独立宿主编排。
- [DEC-303](../decisions/DEC-303-task-convergence.md)：不从终答文字猜测是否应安排；到期执行逐步收敛到统一任务推进。
- [实施顺序](../design/implementation-sequence.md) §2：B04 依赖 B03，先移除历史旁路再合并任务推进。
- 根 `AGENTS.md`：所有异步与生命周期仍由 Kairo Executor 管理；本切片不新增异步设施。

## 工作项

- [x] `M47-01` 移除没有 Mira 生产调用方的事后承诺分类器、轮询器和恢复宿主；保留明确安排的记录与到期派发数据面。
- [ ] `M47-02` 让到期工作进入统一任务推进和验证，撤 `run_due_follow_up` 的专用文本循环。
  - [x] 首个切片：到期任务改用 `TurnEngine::execute_turn` 共享的受管对话执行边界，不再自行装配第二个 `ConversationLoop`。
  - [x] 第二个切片：到期任务的模型、工具、事件或准入准备失败也必须经 Mira 统一结算，不能留下已领取但未结算的 Runtime task。
  - [x] 第三个切片：把目标存储中的实际工作目标传入受管轮次的 `AgentLoopSpec.goal`，不再用泛化的“评估承诺”标签替代任务目标。
  - [x] 第四个切片：为已领取任务的准备阶段失败增加独立的 `Preparation` 结果阶段，区分准入/工具装配失败与实际对话失败。
  - [x] 第五个切片：有副作用的到期工具调用前持久预留，重启一次性任务时不重跑可能已生效的操作。
  - [ ] 后续切片：把到期任务的工具授权、观察/验证和交付结算纳入统一任务推进，不再以文本跟进专用逻辑作为任务完成判据。
- [ ] `M47-03` 验证父执行与一层子工作交接，区分“已领取”和“已用于判断”。

## 决策与冻结回答

| 决策点 | 选择 | 被否备选 | 依据 |
| --- | --- | --- | --- |
| 承诺来源 | 仅接受 `FollowUpDecision` 在唯一对话处理中的明确决定 | 从历史终答文本分类出承诺 | DEC-303 |
| 状态所有者 | 目标/周期计划存储与 Mira 任务推进 | 恢复宿主复制一份待处理状态 | 任务收敛 §2–4 |
| 删除边界 | 删除无生产调用方的 classifier/poller/recovery host；保留 goal store 和 dispatch 数据面 | 保留旧接口等待未来接线 | 用户确认：没有接口的不保留 |
| 时序/幂等 | 复用事件日志，先持久记录工具操作，再调用；效果不明禁止自动重跑 | 另起恢复线程或双入口 | DEC-302、根 AGENTS.md |
| Executor 路由 | 无新增异步工作；剩余到期派发继续使用 Kairo timer/worker | 私有 timer 或 fire-and-forget | 根 AGENTS.md |
| 依赖登记 | 不新增跨模块依赖 | 刷新架构基线 | architecture policy |

## 验收与退出条件

- [x] 源码、CMake 和安装文档不再提供事后 classifier/poller/recovery-host 入口。
- [x] 明确安排记录、到期派发数据面和内部对话测试继续构建并通过。
- [x] [M46](m46-conversation-capability.md) 公开服务接通并通过 B03。
- [ ] M47-02/M47-03 完成并补充任务交接行为证据后关闭 M47。

## 实施记录

- 删除 `GoalCommitmentClassifier`、`GoalCommitmentPoller`、`advance_conversation_commitments`
  及模型分类器；删除其专用测试和 kill matrix。
- 删除 `DurableMemoryRecoveryHost`、`MemoryRecoveryHost` 及其独立 CMake/安装装配；
  `mira_memory_host` 在 [M46-04](m46-conversation-capability.md) 中已可持久收件、核对并在授权后生成私有草稿，未派发业务任务。下述受管轮次仅编入 `mira_turn_fixture`。
- 保留 `settle_follow_up_decision`、`record_conversation_commitment(s)`、
  `record_conversation_recurring_plan`、目标/计划存储、到期读取与协调派发数据面。
- 删除边界不接 Mirage/Miracle，不迁移旧数据，不维护双入口或回退路径。

## 验证记录

- 2026-12-21：冻结 M47-01；仅 Mira Core，未接 Mirage/Miracle。
- 2026-12-21：启动 M47-02 首个切片；`run_due_follow_up` 已移除，`GoalDispatchPoller` 交给 `TurnEngine::run_admitted_task`，并复用 `TurnEngine::execute_turn` 的统一受管执行边界。
- 2026-12-21：补齐到期任务的早期失败结算；模型 profile、工具目录、工具注册和评估事件写入失败现在都走 `ManagedTaskResult` 的统一 Runtime 终态，不再在准备阶段直接返回而遗留活动任务。
- 2026-12-21：把到期目标的持久文本传入 `AgentLoopSpec.goal`；到期任务不再以泛化的“评估承诺”作为模型目标，后续仍需补齐环境观察、目标验证和交付效果语义。
- 2026-12-21：目标传递切片验证；`cmake --build build/debug -j 8`、到期对话进程测试（1/1）与文档测试（1/1）通过，`check_docs`、`check_architecture` 和 `git diff --check` 通过。
- 2026-12-21：将到期任务的 profile、工具投影、工具注册等循环前失败标记为独立的 `Preparation` 阶段，避免与模型对话失败混淆；相关构建、进程测试和静态检查在同一切片中重新通过。
- 2026-12-21：完成工具准入与交付证据切片；`open_follow_ups` 允许受管工具目录，`run_admitted_task` 通过 `turn_tools` 按当前任务和路由授权投影工具，并保留 `deliver_follow_up` 作为对外交付选择工具。最终回答文本不再作为交付完成判据；环境观察、目标验证和通用任务结算仍未完成。
- 2026-12-21：完成任务结果语义切片；`run_admitted_task` 在 Mira 内部返回 `ManagedTaskResult`，区分
  `Completed`、`Cancelled`、`Failed`、`Uncertain` 及对话/交付/结算/取消阶段；通用派发布尔值仅表示已消费，
  不再被解释为任务成功。环境观察、目标验证和普通任务的完整终态统一仍未完成。
- 2026-12-21：`cmake --build build/debug -j 8` 通过。
- 2026-12-21：`cmake --build build/debug -j 8` 通过；全量 `ctest --test-dir build/debug -j 4 --output-on-failure` 通过（230/230）；`python3 tools/check_docs.py .`、`python3 tools/check_architecture.py .` 和 `git diff --check` 通过。
- 2026-12-21：在早期失败结算修改后的最终工作树重新验证；`cmake --build build/debug -j 8` 通过，全量 `ctest --test-dir build/debug -j 4 --output-on-failure` 通过（230/230），`python3 tools/check_docs.py .`、`python3 tools/check_architecture.py .` 和 `git diff --check` 通过。
- 2026-12-21：核对生产与测试目标后，将公开 `open + receive` 联验明确归还 M46-04。M47-02 仅为内部实现；
  [到期任务](../../src/host/managed_conversation_follow_up.cpp)启用工具操作预留，选择待发文字不产生外部效果。
  [恢复判断](../../src/host/managed_conversation_commitments.cpp)拒绝预留后未查明效果、未知事件和不明确的工具记录。
  不新增无条件设备采集。原操作查证、一般目标验证、M47-03 及 Mirage 联验均未执行，由 Mira Maintainers 在相应接线后补验。
- 2026-12-21：第五个切片的聚焦验证通过（5/5：`mira_m47_task_effect_test`、`mira_m3_conversation_loop_test`、
  `mira_managed_tools_test`、`mira_m46_restricted_conversation_test`、`mira_memory_chat_process_test`）。随后补测：
  - [工具中断边界](../../tests/m47/m47_task_effect_test.cpp)：持久级别不足或写预留时取消，工具执行 0 次；
    在 handler 内检查中断前缀，重开文件再核对操作 ID；只读允许重启，副作用不明或记录畸形不重启。
    预留中断用事件前缀模拟，不等于真实外部工具崩溃或断电实验。
  - [受管工具](../../tests/m40/managed_tools_test.cpp#L563)：重开内部到期服务，经目录执行一次可改变状态的工具、投递一次，
    文件中恰有一份预留且操作 ID 与工具收到的一致。补测单独运行通过（1/1）。
  - [进程场景](../../tests/m30/memory_chat_process_test.py#L870)：仅选择文字无外部工具预留；验证发送与回执的先后，保留选择后中断重开的单次交付检查。
- 2026-12-21：补测后 Linux Debug `cmake --build build/debug -j 8` 与 `ctest --test-dir build/debug -j 4 --output-on-failure` 全量通过（231/231）。
  `python3 tools/check_docs.py .`、`python3 tools/check_architecture.py .`、变更行 clang-format 及 `git diff --check` 通过。仅内部路径，M47-02 不关闭。

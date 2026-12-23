# M47：任务推进收敛

> 状态：In Progress
> 负责人：Mira Maintainers
> 所属计划：[Mira 实施总计划](mira-implementation-plan.md)
> 前置：B02 已完成；内部任务推进不等待 B03。B03 阻塞，B04 尚未验收
> 更新日期：2026-12-21

## 目标

保留明确决定建约与到期唤醒。即时、到期和自主工作共用任务推进，按目标核验；完成任务与决定是否对外通知分开。不从终答猜测承诺，也不要求到期时有新来信。

## 范围与非目标

M47-01 只处理历史事后分类/恢复装配：

- 移除 `GoalCommitmentClassifier`、`GoalCommitmentPoller` 及其发现会话的实现和安装头。
- 移除只依赖该设施的 `DurableMemoryRecoveryHost` 装配；记忆 Record/Recall 服务仍由 Mira 内部协调器提供。
- 保留明确决定的 `settle_follow_up_decision`、目标/周期计划记录、到期读取与恢复数据结构。
- 不在本切片重写到期派发、SubAgent、Workflow 或 Mirage；也不迁移旧数据或维护双入口。

M47-02a 只修复内部派发已登记、执行未接手时的任务结算。复用原派发和 Runtime，不新建角色替身、宿主入口或独立调度器。

M47-02b 只收敛环境输入的核验和重开投影，不替代真实任务执行、外部效果查证或交付。

M47-02c 只合并现有环境和对话循环中的工具批次执行，并让子工作效果记录沿用原提案号。两种外层推进尚未合一。

M47-02d 收敛现有循环的模型调用期限、停止与刷新判断。格式修复不再绕开网关失败和拒绝终态，不另建模型调用或任务入口。

## 设计与决策依据

- [任务收敛](../design/task-convergence.md) §2–4：明确决定建约，撤事后分类和独立宿主编排。
- [DEC-303](../decisions/DEC-303-task-convergence.md)：不从终答文字猜测是否应安排；到期执行逐步收敛到统一任务推进。
- [实施顺序](../design/implementation-sequence.md) §2、[DEC-321](../decisions/DEC-321-real-service-dependencies.md)：先具备真实内部能力，入口场景与 B03 联验。
- 根 `AGENTS.md`：所有异步与生命周期仍由 Kairo Executor 管理；本切片不新增异步设施。

## 工作项

- [x] `M47-01` 移除没有 Mira 生产调用方的事后承诺分类器、轮询器和恢复宿主；保留明确安排的记录与到期派发数据面。
- [ ] `M47-02` 当下与到期工作共用真实任务执行，验证准备失败结算、真实目标、原操作效果和交付。旧 `TurnEngine` 的五个切片撤销进度认定，不在该路径上续做。[M46-05 §28](m46-conversation-capability.md) 已清除该装配及其专测，不恢复旧专用循环。
  - [x] `M47-02a` Completed：按 DEC-303，在已登记且配置启动的任务上统一处理拒绝、异常和取消。验证原绑定、无假完成、迟到失败不覆盖已推进任务。只覆盖实时 Runtime 启动交接，不用测试回调代替正式角色、目标验证或重开查证。
  - [x] `M47-02b` Completed：普通验证按原动作号生效；即时及到期恢复共用一份待核动作，覆盖只写开始、已完成未验证、结果未知和明确拒绝。
  - [x] `M47-02c` Completed：共用整批预算、逐项停止、插话与回执处理，按原提案号关联子工作授权、派发和核验。
  - [x] `M47-02d` Completed：环境与对话共用模型调用期限、终止与刷新判断。修复遇到网关错误或明确拒绝时不再重发，取消优先于新消息刷新。
- [ ] `M47-03` 验证父执行与一层子工作交接，区分“已领取”和“已用于判断”。

## 决策与冻结回答

| 决策点 | 选择 | 被否备选 | 依据 |
| --- | --- | --- | --- |
| 承诺来源 | Mira 明确决定安排，保留决定依据 | 从历史终答文本分类出承诺 | DEC-303 |
| 状态所有者 | 目标/周期计划存储与 Mira 任务推进 | 恢复宿主复制一份待处理状态 | 任务收敛 §2–4 |
| 删除边界 | 删除无生产调用方的 classifier/poller/recovery host；保留 goal store 和 dispatch 数据面 | 保留旧接口等待未来接线 | 用户确认：没有接口的不保留 |
| 时序/幂等 | 保留原操作依据，效果不明禁止自动重跑 | 另起恢复线程或双入口 | DEC-302、根 AGENTS.md |
| Executor 路由 | 无新增异步工作；剩余到期派发继续使用 Kairo timer/worker | 私有 timer 或 fire-and-forget | 根 AGENTS.md |
| 依赖登记 | 不新增跨模块依赖 | 刷新架构基线 | architecture policy |

## 验收与退出条件

- [x] 源码、CMake 和安装文档不再提供事后 classifier/poller/recovery-host 入口。
- [x] M47-01 删除时验证明确安排记录与到期数据面仍可构建并通过相应用例。
- [ ] 由 Mira Maintainers 在 [M46-04](m46-conversation-capability.md) 真实装配后补验入口与任务交接；旧公开工作未派发业务任务。
- [ ] M47-02/M47-03 完成并补充任务交接行为证据后关闭 M47。

## 实施记录

- 删除 `GoalCommitmentClassifier`、`GoalCommitmentPoller`、`advance_conversation_commitments`
  及模型分类器；删除其专用测试和 kill matrix。
- 删除 `DurableMemoryRecoveryHost`、`MemoryRecoveryHost` 及其独立 CMake/安装装配；
  下述受管轮次当时仅编入 `mira_turn_fixture`，不是生产目标 `mira_memory_host` 的任务接线。
- 保留 `settle_follow_up_decision`、`record_conversation_commitment(s)`、
  `record_conversation_recurring_plan`、目标/计划存储、到期读取与协调派发数据面。
- 删除边界不接 Mirage/Miracle，不迁移旧数据，不维护双入口或回退路径。
- 2026-12-21：[M46-05 §28](m46-conversation-capability.md) 删除旧到期执行、交付和 `ToolEffectIntent` 专用装配。[目标存储测试](../../tests/m30/m30_recurring_commitment_test.cpp) 单独核对明确决定须引用真实结算事件、同一决定重投只建一项。该证据不覆盖任务执行或对外履约；下述五个切片不抵扣 M47-02。

## M47-02a 实施与验证（2026-12-21）

- 复现：在 [原派发测试](../../tests/m30/m30_coordinated_goal_dispatch_test.cpp) 的 `Refuse launch` 场景补查 Runtime。修改前扫描已报失败，但任务 `Failed` 断言不成立。目标仍待兑现与任务尝试失败可以同时成立。
- 修改：[派发扫描](../../src/storage/goal_dispatch_poller.cpp)在回执登记后即使停止也通知协调层。[协调派发](../../src/storage/coordinated_goal_dispatch.cpp)统一一次性、周期、续跑的交接失败处理。[Runtime](../../src/runtime/runtime.cpp) 在既有串行命令内判断是否还在等待启动，复用失败和取消终态。不新增公共头、执行循环或持久状态。
- [派发测试](../../tests/m30/m30_coordinated_goal_dispatch_test.cpp)：拒接、异常脱敏、取消、截止错误、登记后授权撤回；核对原绑定、无成功凭据、再次扫描不重启、无启动回调时仍为纯准入。写回执时关闭扫描，启动 0 次，原任务取消。
- [Runtime 生命周期测试](../../tests/contract/runtime_lifecycle_test.cpp)：已推进、暂停、取消、完成、接管后迟到拒接不改状态、世代和控制序号。完成回执丢失时即使状态仍显示 `Idle`，也不会用拒接或取消清掉待确认记录。
- [进程探针](../../tests/m30/m30_coordinated_goal_crash_probe.cpp)：一次性续跑及一次性、周期重交付拒接后，原进程内对应任务失败且无完成凭据。保留原进程重开场景；空历史不证明外部效果未发生。
- Linux x86_64、GCC 13.3、CMake 3.28.3、Debug。`cmake --build build/debug -j9` 通过；`ctest --test-dir build/debug -R 'mira_runtime_lifecycle_test|mira_m30_coordinated_goal' --repeat until-fail:3 --output-on-failure` 三项各连续通过 3 次。最终全量 `ctest --test-dir build/debug -j4 --output-on-failure` 通过（224/224）。
- `python3 tools/check_architecture.py .`（原基线 16 项，新增 0）、`python3 tools/check_platform_boundary.py .`、`python3 tools/check_docs.py .`、变更 C++ 文件 `clang-format --dry-run --Werror`、`git diff --check` 通过。
- 局限：结算命令被拒或超时只报告错误或未确认，不新建重试队列。本次未验证真实角色共用任务推进、原操作跨进程查证、目标核验及外部交付。由 Mira Maintainers 在 M47-02 真实执行接线后补验，入口与 Mirage 分别待 B03、B08，不据本切片解除阻塞。

## M47-02b 实施与验证（2026-12-21）

- 复现：[检查点测试](../../tests/m4/m4_checkpoint_test.cpp) 先写 A 丢回执、再写 B 成功。修改前 `ctest --test-dir build/debug -R '^mira_m4_checkpoint_test$' --output-on-failure` 在应保留 1 项处失败。现在即使最近动作摘要容量为零，B 也不能清除 A；覆盖错误或缺失动作号、无效验证、未满足、重复结果、诊断事件和增量重建。恢复时同时有三种待核状态，少报或重复列号均不能结清，完整集合不要求排序。
- [派发](../../src/model/action_dispatcher.cpp)返回日志原号，[循环测试](../../tests/m3/m3_agent_loop_test.cpp)验证无效时仅输入一次且仍待核。明确拒绝不留未决；[检查点](../../src/storage/checkpoint_store.cpp)合并摘要和序列化的字段生成，私有 v3 不读旧版。未新增宿主接口、调度、存储表或执行线路。
- [即时恢复](../../tests/m29/m29_recovery_verification_test.cpp)核对已完成和结果未知两种动作在观察、验证前后的身份；[到期进程探针](../../tests/m30/m30_coordinated_goal_crash_probe.cpp)检查仅派发开始和结果未知的原动作在重开后仍可见；[输入进程探针](../../tests/m1/m1_journal_crash_probe.cpp)核对带号验证后的终态不再待核，重开不重发。
- Linux x86_64、GCC 13.3、CMake 3.28.3、Debug。`cmake --build build/debug -j10` 通过。`ctest --test-dir build/debug -R 'mira_m1_.*journal|mira_m3_(agent_loop|action_dispatch)|mira_m4_(checkpoint|recovery|contracts|sqlite_checkpoint)|mira_m29_recovery|mira_m30_coordinated_goal|verified_fact|internal_components' --output-on-failure -j4` 通过（16/16）。
- `ctest --test-dir build/debug -j4 --output-on-failure` 全量通过（224/224）。`python3 tools/check_architecture.py .`（存量 16，新增 0）、`python3 tools/check_platform_boundary.py .`、`python3 tools/check_docs.py .`、变更 C++ 文件 `clang-format --dry-run --Werror`、`git diff --check` 通过。
- 未验：恢复回调能否查明真实外部效果、正式角色共用任务执行、目标完成和对外交付。由 Mira Maintainers 在 M47-02 接入真实执行后补验；唯一入口与 Mirage 分别待 B03、B08。测试不作为正式接线证据。

## M47-02c 实施与验证（2026-12-21）

- 修改前新增两个反例，`mira_m3_tool_loop_test` 和 `mira_m35_subagent_tools_test` 均失败：首项返回时已到期，环境循环仍调用第二项；同一子操作的 `ToolExecuted` 与效果记录编号不同。共用[工具批次](../../src/model/loop_support.hpp)和[注册表传入的提案号](../../src/model/tool_executor.cpp)后，两项通过。
- [环境测试](../../tests/m3/m3_tool_loop_test.cpp)在同步处理函数中改变截止时间、取消或插话，不靠睡眠；另验整批拒绝、正常顺序和同工具不同调用号。[对话测试](../../tests/m3/m3_assistant_speech_test.cpp)核对有限和持续模式的执行次数、发言状态和下一轮未执行回执。[子工作测试](../../tests/m35/m35_subagent_tools_test.cpp)核对授权、派发开始、核验与工具事件的操作号。
- Linux x86_64、GCC 13.3、CMake 3.28.3、Debug。`cmake --build build/debug -j10` 通过，`ctest --test-dir build/debug -j4 -R 'mira_m3_(tool|agent_loop|conversation|continuous|assistant_speech)|mira_m3[45]_subagent|mira_m40_.*tool|agent_harness' --output-on-failure` 通过（19/19）。
- `ctest --test-dir build/debug -j4 --output-on-failure` 全量通过（224/224）。`python3 tools/check_architecture.py .`（存量 16，新增 0）、`python3 tools/check_platform_boundary.py .`、`python3 tools/check_docs.py .`、变更 C++ 文件 `clang-format --dry-run --Werror`、`git diff --check` 通过。
- 未验：正式角色共用任务推进、重开查证真实外部效果、目标和对外交付。由 Mira Maintainers 在 M47-02 真实执行接线后补验；父子交接待 M47-03，入口与 Mirage 分别待 B03、B08。

## M47-02d 实施与验证（2026-12-21）

- 修改前 `ctest --test-dir build/debug -R '^mira_m3_(tool_loop|conversation_loop)_test$' --output-on-failure` 两项均失败：[环境循环](../../tests/m3/m3_tool_loop_test.cpp)在第二次请求（修复）返回不可重试错误后继续请求；[对话循环](../../tests/m3/m3_conversation_loop_test.cpp)在取消和更正同时到达且恢复预算为零时未返回 `Cancelled`。
- 修改后核对修复时网关错误、拒绝和过滤均止于第二次请求，恢复次数为零；正常修复、修复中更正、共用绝对期限、修复工具不执行、过期不观察。对话覆盖供应商失败、取消优先、可刷新时合并更正和不可刷新时不重启。使用脚本模型和模拟环境，执行现有循环及网关。
- Linux x86_64、GCC 13.3、CMake 3.28.3、Debug。`cmake --build build/debug -j10` 通过；`ctest --test-dir build/debug -j4 -R 'mira_m3_(agent_loop|tool_loop|conversation|continuous|assistant_speech|gateway|schema)|mira_m3[45]_subagent|agent_harness' --output-on-failure` 通过（19/19）。原 DEC-067 的过滤回归现与供应商失败共用 `terminal_provider_status_never_requests_another_answer`。
- `ctest --test-dir build/debug -j4 --output-on-failure` 全量通过（224/224）。`python3 tools/check_architecture.py .`（存量 16，新增 0）、`python3 tools/check_platform_boundary.py .`、`python3 tools/check_docs.py .`、变更 C++ 文件 `clang-format --dry-run --Werror`、`git diff --check` 通过。
- 未验：没有正式角色接线，不能通过本轮证明即时、到期和自主工作由同一任务推进，也未验证实际外部效果和交付。由 Mira Maintainers 在 M47-02 接线后补验，父子交接待 M47-03；入口和 Mirage 分别待 B03、B08。

## 验证记录（历史）

2026-12-21 复核：M47-01 证据有效；以下旧轮次五个切片的测试仅作反例来源，不代表 M47-02 已接通。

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
  到期任务（`0cb17c0:src/host/managed_conversation_follow_up.cpp`）启用工具操作预留，选择待发文字不产生外部效果。
  恢复判断（`0cb17c0:src/host/managed_conversation_commitments.cpp`）拒绝预留后未查明效果、未知事件和不明确的工具记录。
  不新增无条件设备采集。原操作查证、一般目标验证、M47-03 及 Mirage 联验均未执行，由 Mira Maintainers 在相应接线后补验。
- 2026-12-21：第五个切片的聚焦验证通过（5/5：`mira_m47_task_effect_test`、`mira_m3_conversation_loop_test`、
  `mira_managed_tools_test`、`mira_m46_restricted_conversation_test`、`mira_memory_chat_process_test`）。随后补测：
  - 工具中断边界（`0cb17c0:tests/m47/m47_task_effect_test.cpp`）：持久级别不足或写预留时取消，工具执行 0 次；
    在 handler 内检查中断前缀，重开文件再核对操作 ID；只读允许重启，副作用不明或记录畸形不重启。
    预留中断用事件前缀模拟，不等于真实外部工具崩溃或断电实验。
  - 受管工具（`0cb17c0:tests/m40/managed_tools_test.cpp:563`）：重开内部到期服务，经目录执行一次可改变状态的工具、投递一次，
    文件中恰有一份预留且操作 ID 与工具收到的一致。补测单独运行通过（1/1）。
  - 进程场景（`0cb17c0:tests/m30/memory_chat_process_test.py:870`）：仅选择文字无外部工具预留；验证发送与回执的先后，保留选择后中断重开的单次交付检查。
- 2026-12-21：补测后 Linux Debug `cmake --build build/debug -j 8` 与 `ctest --test-dir build/debug -j 4 --output-on-failure` 全量通过（231/231）。
  `python3 tools/check_docs.py .`、`python3 tools/check_architecture.py .`、变更行 clang-format 及 `git diff --check` 通过。仅内部路径，M47-02 不关闭。

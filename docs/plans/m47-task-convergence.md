# M47：任务推进收敛

> 状态：Completed
> 负责人：Mira Maintainers
> 所属计划：[Mira 实施总计划](mira-implementation-plan.md)
> 前置：B02、B03 已完成；本批 B04 已通过 Mira 受控验收
> 更新日期：2026-12-21

## 目标

保留明确决定建约与到期唤醒。即时、到期和自主工作共用任务推进，按目标核验；完成任务与决定是否对外通知分开。不从终答猜测承诺，也不要求到期时有新来信。

## 范围与非目标

M47-01 只处理历史事后分类/恢复装配：

- 移除 `GoalCommitmentClassifier`、`GoalCommitmentPoller` 及其发现会话的实现和安装头。
- 移除只依赖该设施的 `DurableMemoryRecoveryHost` 装配；记忆 Record/Recall 服务仍由 Mira 内部协调器提供。
- 保留明确决定的 `settle_follow_up_decision`、目标/周期计划记录、到期读取与恢复数据结构。
- 不在本切片重写到期派发、SubAgent、Workflow 或 Mirage；也不迁移旧数据或维护双入口。

M47-02a（已由 M48-03 替代）当时只修复内部派发已登记、执行未接手时的任务结算。复用原派发和 Runtime，不新建角色替身、宿主入口或独立调度器。

M47-02b 只收敛环境输入的核验和重开投影，不替代真实任务执行、外部效果查证或交付。

M47-02c 只合并现有环境和对话循环中的工具批次执行，并让子工作效果记录沿用原提案号。当时两种外层推进尚未合一。

M47-02d 收敛现有循环的模型调用期限、停止与刷新判断。格式修复不再绕开网关失败和拒绝终态，不另建模型调用或任务入口。

M47-02e 移除 Harness 工作预算。模型和存储容量、调用者停止、单次 I/O 期限、并发背压及效果核验不属于任务工作预算。

M47-02f 将已有环境和对话的外层循环合为一个。保留不同的输入与核验方式，不另建任务入口，不把内部循环复用计作正式角色已接线。

M47-02g 当时将既有父执行绑定到 Runtime 已准入任务，只验证首次接手和停止，不用答复代替任务核验。

M47-02h 通过唯一服务验证决策建约和到期通知，覆盖选择暂不履行的分支，不证明实际履约。

M47-02k 依据 [DEC-325 §5](../decisions/DEC-325-role-messages-and-continuity.md)、[DEC-326](../decisions/DEC-326-commitment-tools-core-seam.md) 和 S05，仅验证固定间隔约定连续三期的通知及选择执行。首期执行后正常重开，核对不重派、跳过第二期后第三期仍可执行、原计划仍有效。不覆盖单期改撤、周约或异常断电。

M47-02l 依据 [DEC-326](../decisions/DEC-326-commitment-tools-core-seam.md)、G-02 与 S05，只处理固定间隔计划尚未到期的下一期改期和撤销。验证正常重开后按原定下期继续；不处理在途任务或已提交的操作。

M47-02m 依据 G-02、S05、[DEC-132](../decisions/DEC-132-calendar-goal-plans.md) 与 [DEC-326](../decisions/DEC-326-commitment-tools-core-seam.md)，接通决策建当地时间周约和到期通知，验证时区偏移变化及规则不足。不做日历单期改撤、规则自动换版或 Mirage 数据采集。

M47-02n 依据 G-02、S05、[DEC-132](../decisions/DEC-132-calendar-goal-plans.md) 和 [DEC-326](../decisions/DEC-326-commitment-tools-core-seam.md)，只改撤尚未到期的周约本期。验证重开后按原当地时间跨偏移变化继续，以及末期改撤后的暂停。

M47-02o 依据 G-02、S05、[DEC-132](../decisions/DEC-132-calendar-goal-plans.md) 和 [DEC-326](../decisions/DEC-326-commitment-tools-core-seam.md)，从宿主已有时区数据续接耗尽的周约，验证原当地时间、离线漏期、末期撤销和重复重开。不处理热更新、平台取数或在途任务。

## 设计与决策依据

- [任务收敛](../design/task-convergence.md) §2–4：明确决定建约，撤事后分类和独立宿主编排。
- [DEC-303](../decisions/DEC-303-task-convergence.md)：不从终答文字猜测是否应安排；到期执行逐步收敛到统一任务推进。
- [实施顺序](../design/implementation-sequence.md) §2、[DEC-321](../decisions/DEC-321-real-service-dependencies.md)：先具备真实内部能力，入口场景与 B03 联验。
- 根 `AGENTS.md`：所有异步与生命周期仍由 Kairo Executor 管理；本切片不新增异步设施。

## 工作项

> [M48-03](m48-agent-architecture.md) 按 [DEC-325](../decisions/DEC-325-role-messages-and-continuity.md)
> 撤销了到期预建、启动回调和专用续派。以下涉及旧派发的测试仅为历史证据，不抵扣决策建任务或约定通知的验收。

- [x] `M47-01` 移除没有 Mira 生产调用方的事后承诺分类器、轮询器和恢复宿主；保留明确安排的记录与到期派发数据面。
- [x] `M47-02` Completed：当下与到期工作共用真实任务执行，验证准备失败结算、真实目标、原操作效果和交付。旧 `TurnEngine` 的五个切片撤销进度认定，不在该路径上续做。[M46-05 §28](m46-conversation-capability.md) 已清除该装配及其专测，不恢复旧专用循环。
  - `M47-02a` Superseded：按 DEC-303，在已登记且配置启动的任务上统一处理拒绝、异常和取消。验证原绑定、无假完成、迟到失败不覆盖已推进任务。只覆盖实时 Runtime 启动交接，不用测试回调代替正式角色、目标验证或重开查证。
  - [x] `M47-02b` Completed：普通验证按原动作号生效；即时及到期恢复共用一份待核动作，覆盖只写开始、已完成未验证、结果未知和明确拒绝。
  - [x] `M47-02c` Completed：共用批次执行、逐项停止、插话与回执处理，按原提案号关联子工作授权、派发和核验。
  - [x] `M47-02d` Completed：环境与对话共用模型调用期限、终止与刷新判断。修复遇到网关错误或明确拒绝时不再重发，取消优先于新消息刷新。
  - [x] `M47-02e` Completed：取消环境、对话与委派循环的工作配额，计数只作诊断；不维护有限与持续两种路径。
  - [x] `M47-02f` Completed：共用外层推进与消息队列实现。准备时取消优先于组装错误，更正在模型调用前到达时只发送新请求。
  - [x] `M47-02g` Completed：任务角色按 Runtime 身份领取原目标与约束，验证首代、重复领取、拒接和取消。
  - [x] `M47-02h` Completed：从空部署由决策角色显式建立一次或固定间隔约定，复用现有到期通知，不自动建任务。
  - [x] `M47-02i` Completed：从唯一入口对照即时与一次到期任务，用同一模拟环境和基础工具验证原操作、目标判断及任务结算。不新增到期执行路径。
  - [x] `M47-02j` Completed：从唯一入口验证一次到期任务取回报表后，经角色自主消息、对外工具回执和决策角色结算，区分已送达与明确未发送。
  - [x] `M47-02k` Completed：唯一入口建固定间隔约定，跨正常重开验证三期通知与执行、跳过、再执行。
  - [x] `M47-02l` Completed：决策工具改撤固定间隔计划的下一期，保留后续节奏。
  - [x] `M47-02m` Completed：由决策角色按指定时区、星期和当地时分建立周约，按原规则跨偏移变化推进。
  - [x] `M47-02n` Completed：决策角色用原工具改期或撤销周约下一期，不改变后续当地星期和时刻。
  - [x] `M47-02o` Completed：规则耗尽后按原计划续排，不重复通知或恢复已撤期次。
  - [x] `M47-02p` 在途任务随目标改撤；渠道交接核对目标，是否另行通知独立记录。
  - [x] `M47-02q` 自主目标登记、查询、重开复核与显式续办。
  - [x] `M47-02r` 原交付查证、补登记和不重发。周期计划按原期次区别交付。
- [x] `M47-03` Completed（组件）：区分“已领取”和“已进入父模型请求”；请求审计失败保留 `claimed=true, used_for_judgment=false`，不把结果升级为完成凭据。
  - [x] `M47-03a` 正式任务派遣一层子工作、收齐、判断及续接。
- [x] `M47-04` 角色协作及 B04 受控验收复核。跨批记忆验收留 B05。

## 决策与冻结回答

| 决策点 | 选择 | 被否备选 | 依据 |
| --- | --- | --- | --- |
| 承诺来源 | Mira 明确决定安排，保留决定依据 | 从历史终答文本分类出承诺 | DEC-303 |
| 状态所有者 | 目标/周期计划存储与 Mira 任务推进 | 恢复宿主复制一份待处理状态 | 任务收敛 §2–4 |
| 删除边界 | 删除无生产调用方的 classifier/poller/recovery host；保留 goal store 和 dispatch 数据面 | 保留旧接口等待未来接线 | 用户确认：没有接口的不保留 |
| 时序/幂等 | 保留原操作依据，效果不明禁止自动重跑 | 另起恢复线程或双入口 | DEC-302、根 AGENTS.md |
| Executor 路由 | 继续使用 Kairo timer/worker 和 Runtime 串行命令；首次接手复用父 worker | 私有 timer 或 fire-and-forget | 根 AGENTS.md |
| 依赖登记 | 不新增跨模块依赖 | 刷新架构基线 | architecture policy |

## 验收与退出条件

- [x] 源码、CMake 和安装文档不再提供事后 classifier/poller/recovery-host 入口。
- [x] M47-01 删除时验证明确安排记录与到期数据面仍可构建并通过相应用例。
- [x] [M46 §2.16](m46-conversation-capability.md) 已从正式入口验证对外角色通知决策角色、决策角色创建任务、任务结算及重开召回。[该用例](../../tests/m48/m46_managed_service_test.cpp#L110)使用脚本 `done`，不证明已执行约定中的工作。
- [x] M47-03 已验证[父子组件](../../tests/m34/m34_subagent_test.cpp)的结果交接和请求审计失败。`used_for_judgment` 不证明语义采纳。
- [x] [M47-02i](../../tests/m48/m46_managed_service_test.cpp#L348)：一次约定从空部署建约、无新输入到期，决策选择 `create_task`。与即时任务对照，已核对模拟器动作、基础工具回执、原操作核验和任务结算。
- [x] [M47-02j](../../tests/m48/m46_managed_service_test.cpp#L475)：一次到期工作经任务消息、显式发布、回执转告和决策查询，对照送达后记录履行与明确未发送后保留待履行。只验受控渠道、正常运行和单一约定。
- [x] [M47-02k](../../tests/m48/m46_managed_service_test.cpp#L631)：固定间隔计划经正常重开，三次通知、两次任务完成，第二期不建任务，无重复投递，第四期仍待到期。
- [x] [M47-02l](../../tests/m48/m46_managed_service_test.cpp#L770)：固定间隔计划在首期到期前改期或撤销本期，正常重开后旧时刻不通知，第二、三期仍按原节奏安排。
- [x] [M47-02m](../../tests/m48/m46_managed_service_test.cpp#L831)：决策建周约，按持久化规则跨偏移变化推进；离线重开只补未通知期，覆盖耗尽保留计划并暂停。
- [x] [M47-02n](../../tests/m48/m46_managed_service_test.cpp#L831)：决策从列表取当前期次，推迟或撤销本周后下周仍按原当地时间到期；[提前与末期](../../tests/m48/m48_sqlite_commitment_service_test.cpp#L287)不重复登记。
- [x] [M47-02o](../../tests/m48/m46_managed_service_test.cpp#L941)：已耗尽的周约从旧表截止时刻续排，正常重开只补未通知期；[撤销末期](../../tests/m48/m46_managed_service_test.cpp#L1022)不复活该期。
- [x] M47-02p–r：验证[交接前后改撤](../../tests/m48/m47_managed_tasks_test.cpp#L291)、[无来信续办](../../tests/m48/m47_managed_tasks_test.cpp#L178)、[未明查证](../../tests/m48/m47_managed_tasks_test.cpp#L237)及[相邻期次交付](../../tests/m48/m47_managed_tasks_test.cpp#L429)。
- [x] M47-03a、04：在[正式任务](../../src/model/task_agent_runtime.cpp#L473)验证派遣、领取、判断及取消收尾。按[实施顺序 §2–3](../design/implementation-sequence.md)通过 B04 的 S01、S05、S06；S04、S07 目标来源及 S08 仍需与 B05 合验。

## 实施记录

以下“待 B03”“待 M47-03”等均指各次验证时的限制；当前范围以上方工作项和退出条件为准。

- 删除 `GoalCommitmentClassifier`、`GoalCommitmentPoller`、`advance_conversation_commitments`
  及模型分类器；删除其专用测试和 kill matrix。
- 删除 `DurableMemoryRecoveryHost`、`MemoryRecoveryHost` 及其独立 CMake/安装装配；
  下述受管轮次当时仅编入 `mira_turn_fixture`，不是生产目标 `mira_memory_host` 的任务接线。
- 保留 `settle_follow_up_decision`、`record_conversation_commitment(s)`、
  `record_conversation_recurring_plan`、目标/计划存储、到期读取与协调派发数据面。
- 删除边界不接 Mirage/Miracle，不迁移旧数据，不维护双入口或回退路径。
- 2026-12-21：[M46-05 §28](m46-conversation-capability.md) 删除旧到期执行、交付和 `ToolEffectIntent` 专用装配。[目标存储测试](../../tests/m30/m30_recurring_commitment_test.cpp) 单独核对明确决定须引用真实结算事件、同一决定重投只建一项。该证据不覆盖任务执行或对外履约；下述五个切片不抵扣 M47-02。

## M47-02a 实施与验证（2026-12-21）

- 复现：在 原派发测试（`a636079:tests/m30/m30_coordinated_goal_dispatch_test.cpp`） 的 `Refuse launch` 场景补查 Runtime。修改前扫描已报失败，但任务 `Failed` 断言不成立。目标仍待兑现与任务尝试失败可以同时成立。
- 修改：派发扫描（`a636079:src/storage/goal_dispatch_poller.cpp`）在回执登记后即使停止也通知协调层。协调派发（`a636079:src/storage/coordinated_goal_dispatch.cpp`）统一一次性、周期、续跑的交接失败处理。[Runtime](../../src/runtime/runtime.cpp) 在既有串行命令内判断是否还在等待启动，复用失败和取消终态。不新增公共头、执行循环或持久状态。
- 派发测试（`a636079:tests/m30/m30_coordinated_goal_dispatch_test.cpp`）：拒接、异常脱敏、取消、截止错误、登记后授权撤回；核对原绑定、无成功凭据、再次扫描不重启、无启动回调时仍为纯准入。写回执时关闭扫描，启动 0 次，原任务取消。
- [Runtime 生命周期测试](../../tests/contract/runtime_lifecycle_test.cpp)：已推进、暂停、取消、完成、接管后迟到拒接不改状态、世代和控制序号。完成回执丢失时即使状态仍显示 `Idle`，也不会用拒接或取消清掉待确认记录。
- 进程探针（`a636079:tests/m30/m30_coordinated_goal_crash_probe.cpp`）：一次性续跑及一次性、周期重交付拒接后，原进程内对应任务失败且无完成凭据。保留原进程重开场景；空历史不证明外部效果未发生。
- Linux x86_64、GCC 13.3、CMake 3.28.3、Debug。`cmake --build build/debug -j9` 通过；`ctest --test-dir build/debug -R 'mira_runtime_lifecycle_test|mira_m30_coordinated_goal' --repeat until-fail:3 --output-on-failure` 三项各连续通过 3 次。最终全量 `ctest --test-dir build/debug -j4 --output-on-failure` 通过（224/224）。
- `python3 tools/check_architecture.py .`（原基线 16 项，新增 0）、`python3 tools/check_platform_boundary.py .`、`python3 tools/check_docs.py .`、变更 C++ 文件 `clang-format --dry-run --Werror`、`git diff --check` 通过。
- 局限：结算命令被拒或超时只报告错误或未确认，不新建重试队列。本次未验证真实角色共用任务推进、原操作跨进程查证、目标核验及外部交付。由 Mira Maintainers 在 M47-02 真实执行接线后补验，入口与 Mirage 分别待 B03、B08，不据本切片解除阻塞。

## M47-02b 实施与验证（2026-12-21）

- 复现：[检查点测试](../../tests/m4/m4_checkpoint_test.cpp) 先写 A 丢回执、再写 B 成功。修改前 `ctest --test-dir build/debug -R '^mira_m4_checkpoint_test$' --output-on-failure` 在应保留 1 项处失败。现在即使最近动作摘要容量为零，B 也不能清除 A；覆盖错误或缺失动作号、无效验证、未满足、重复结果、诊断事件和增量重建。恢复时同时有三种待核状态，少报或重复列号均不能结清，完整集合不要求排序。
- [派发](../../src/model/action_dispatcher.cpp)返回日志原号，[循环测试](../../tests/m3/m3_agent_loop_test.cpp)验证无效时仅输入一次且仍待核。明确拒绝不留未决；[检查点](../../src/storage/checkpoint_store.cpp)合并摘要和序列化的字段生成，私有 v3 不读旧版。未新增宿主接口、调度、存储表或执行线路。
- [即时恢复](../../tests/m29/m29_recovery_verification_test.cpp)核对已完成和结果未知两种动作在观察、验证前后的身份；到期进程探针（`a636079:tests/m30/m30_coordinated_goal_crash_probe.cpp`）检查仅派发开始和结果未知的原动作在重开后仍可见；[输入进程探针](../../tests/m1/m1_journal_crash_probe.cpp)核对带号验证后的终态不再待核，重开不重发。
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

## M47-02e 实施与验证（2026-12-21）

- [环境循环](../../src/model/agent_loop.cpp)与[对话循环](../../src/model/conversation_loop.cpp)不再按步骤、轮次、单批或累计工具数、恢复、续写、历史长度或阅读页数结算。移除按轮预扣模型请求和 token、框架指定的生成长度、配额耗尽终态及有限/持续分流。保留原操作回执、取消、更正、目标核验及明确失败语义。独立网关显式限额与协议容量不变。
- [子工作](../../src/model/subagent.cpp)不另设任务总期限或累计派遣额度。[结果回流](../../src/model/subagent_child.cpp)不再预设内容和编码大小；产物存储失败仍失败。[续接](../../tests/m34/m34_continuation_test.cpp)验证同批超过 16 项和 64 KiB；[委派](../../tests/m34/m34_subagent_bounds_test.cpp)验证单槽重用 20 次、连续 20 次空输出后完整交回 50 KiB 结果。
- [环境推进](../../tests/m3/m3_agent_loop_test.cpp)、[工具回执](../../tests/m3/m3_tool_loop_test.cpp)、[对话](../../tests/m3/m3_continuous_conversation_test.cpp)覆盖 20 次动作、40 轮工具、单批 40 次调用、大回执末项、长历史与 1024 轮压缩。保留主动取消、拒绝和不完整工具调用不派发的检查。
- 首轮定向暴露 Messages 编码缺必填 `max_tokens`，改由[方言](../../src/model/model_anthropic.cpp)取模型档案的输出容量。首轮全量 220/224，修正模型窗口留位、已撤双模式及工具历史条数预期；[文件工具回归](../../tests/m46/m46_basic_tools_test.cpp)按实际进入请求的原文验证覆盖资格，压缩器不得改写最近完整轮，局部读取仍不授权整文件覆盖。
- 移除委派内容配额后，原本预期拒绝 17 KiB 委派与 20,000 字节结果的两项测试失败。改验长委派可达、空委派拒绝、大结果完整进入父请求以及存储失败仍可见。
- Linux x86_64、GCC 13.3、CMake 3.28.3、Debug。`cmake --build build/debug -j10` 通过；`ctest --test-dir build/debug -j4 --timeout 90 -R 'mira_m3_(agent_loop|tool_loop|tool_selection|conversation|continuous|assistant_speech|gateway|schema|tool_test|anthropic|supervisor_budget)|mira_m3[45]_(subagent|continuation)|mira_m29_(loop|restart_replay)|agent_harness|loop_discovery|mira_m30_persona|mira_m36_memory_agent_model|mira_m46_basic_tools' --output-on-failure` 通过（30/30）。
- `ctest --test-dir build/debug -j4 --timeout 90 --output-on-failure` 全量通过（224/224）。`python3 tools/check_architecture.py .`（存量 16，新增 0）、`python3 tools/check_platform_boundary.py .`、`python3 tools/check_docs.py .`、变更 C++ 文件 `clang-format --dry-run --Werror`、`git diff --check` 通过。90 秒是测试运行器的超时，不是 Mira 的工作期限。
- 未验：使用脚本模型与模拟环境，未接正式角色、公开入口或真实服务和平台；未做长期驻留资源测试，环境步骤、已领取子工作快照仍可能随工作量增长。由 Mira Maintainers 在 M47-02/03 接线及目标服务、平台可用后补验真实交接、长期运行和外部效果，入口与 Mirage 分别待 B03、B08。此次不关闭 M47-02、M47-03 或 B04。

## M47-02f 实施与验证（2026-12-21）

- [共用推进](../../src/model/loop_support.hpp)取代[环境](../../src/model/agent_loop.cpp)与[对话](../../src/model/conversation_loop.cpp)各自的外层循环。准备、协议修复、应用结果和记录诊断均在原调用栈执行，不新增异步工作。两个适配器使用相同的队列实现，不共享会话历史。
- [中断回归](../../tests/m29/m29_loop_interruption_test.cpp)：在工具选择中取消并返回错误，修改前对话分支未得到 `Cancelled`，修正后两种路径均取消，模型请求和环境输入都是零。经协调器在组装中发更正，只发送一次含更正的请求；另覆盖推理中、格式修复中、工具批次中、已执行动作后收到更正。
- Linux x86_64、GCC 13.3、CMake 3.28.3、Debug。`cmake --build build/debug -j10` 通过；`ctest --test-dir build/debug -j4 --timeout 90 -R 'mira_m3_(agent_loop|tool_loop|tool_selection|conversation|continuous|assistant_speech|gateway|schema)|mira_m3[45]_(subagent|continuation)|mira_m29_(loop|restart_replay)|agent_harness|loop_discovery|mira_m30_persona|mira_m36_memory_agent_model|mira_m46_basic_tools|mira_m25_loop' --output-on-failure` 定向通过（28/28）。
- `ctest --test-dir build/debug -j4 --timeout 90 --output-on-failure` 全量通过（224/224）。`python3 tools/check_architecture.py .`（存量 16，新增 0）、`python3 tools/check_platform_boundary.py .`、`python3 tools/check_docs.py .`、变更 C++ 文件 `clang-format --dry-run --Werror`、`git diff --check` 通过。
- 限制：脚本模型和模拟环境不证明正式角色接线。由 Mira Maintainers 在任务角色接通即时与到期交接后补验目标、原操作效果和交付，在 M47-03 验证子结果采纳，在 B03/B08 补验唯一入口和 Mirage。本次不关闭 M47-02 或 B04。

## M47-02g 实施与验证（2026-12-21）

- 改前复现两处问题：原父执行拒绝首代 `0`，`mira_m34_subagent_test` 在注册 profile 时失败；首次实现直接写状态，新增 `control_sequence` 递增断言失败。现由 [Runtime](../../src/runtime/runtime.cpp) 的 `StartTask` 串行交接，[任务角色](../../src/model/subagent.cpp)使用原目标与约束，不接收上层装配的父循环。
- 即时与到期交接（`a636079:tests/m30/m30_coordinated_goal_dispatch_test.cpp`）：测试显式将即时受理、一次到期、周期期次交给同一内部方法。先关闭并销毁扫描器，再释放脚本模型，检查三项原目标、任务身份、首代、未结算及承诺仍待履行。
- [父执行](../../tests/m34/m34_subagent_test.cpp)与[生命周期](../../tests/m34/m34_subagent_lifecycle_test.cpp)：核对原约束、旧代与重复接手、迟到拒接、启动前暂停、排队超时、worker 拒绝，以及运行中暂停、取消、接管、关闭与 shutdown。父子共用失效信号，不回调 Runtime 查询状态。
- 验证环境：`d9c4075` 后的本项工作树，Linux x86_64、GCC 13.3、CMake 3.28.3、Kairo v0.7.4，Debug，测试和示例开启。`cmake --build build/debug -j10` 通过。新增排队超时测试初次因夹具未提供持久准入需要的操作号而失败；补上真实操作号并确认阻塞命令已生效后，`ctest --test-dir build/debug -j4 --timeout 90 -R 'mira_m3[45]_(subagent|continuation)|mira_m30_coordinated_goal_dispatch|mira_m1_core|agent_harness|mira_m29_loop' --output-on-failure` 通过 9/9；`ctest --test-dir build/debug --repeat until-fail:5 --timeout 90 -R '^mira_m34_subagent_lifecycle_test$' --output-on-failure` 连续 5 次通过。
- `ctest --test-dir build/debug -j4 --timeout 90 --output-on-failure` 全量通过（224/224，38.68 秒）。`python3 tools/check_architecture.py .`（存量 16，新增 0）、`python3 tools/check_platform_boundary.py .`、`python3 tools/check_docs.py .`、变更 C++ 文件 `clang-format --dry-run --Werror`、`git diff --check` 通过。
- 未覆盖：上述交接由测试显式调用，不是生产服务自动装配，也未验证真实供应商或平台。Mira Maintainers 待任务角色接入正式运行协调后补验自动交接、目标及效果核验、任务终态与交付；M47-03 补验子结果采纳，B03/B08 补验唯一入口与 Mirage。本项不关闭 M47-02 或 B04。

## M47-03 实施与验证（2026-12-21）

- [子工作协调器](../../src/model/subagent_child.cpp)在结果进入父续接批次时记录 `SubagentResultClaimed`；[对话循环](../../src/model/conversation_loop.cpp)在 continuation items 成功组装进父模型请求后通过观察器记录 `SubagentResultUsedForJudgment`。`ConversationContinuationObserver` 只表达请求组装边界，不把模型语义采纳、外部效果或任务完成混入该状态。
- 处理了“等待 child 后将结果写入下一轮历史”的路径：父循环保留待续接批次，避免下一次 collect 的空结果覆盖待标记批次。父请求审计失败时不重派 child，快照保持 `claimed=true, used_for_judgment=false`，父 future 和关闭路径报告 `DataLoss`。
- [M34 子工作测试](../../tests/m34/m34_subagent_test.cpp)覆盖成功交接、父请求审计失败、事件计数和快照状态；成功路径验证 child finding 出现在父模型请求中，失败路径验证没有误报 `SubagentResultUsedForJudgment`。
- 验证：`cmake --build build/debug -j10 --target mira_m34_subagent_test` 通过；`ctest --test-dir build/debug -R '^mira_m34_subagent_test$' --output-on-failure` 通过。随后需运行本阶段聚焦与全量验证；本项不宣称正式角色自动接线、真实供应商、Mirage 或外部效果已验收。

## M47-02h 决策角色显式建约（2026-12-21）

- 依据 [DEC-325 第 5 条](../decisions/DEC-325-role-messages-and-continuity.md) 与 [DEC-326](../decisions/DEC-326-commitment-tools-core-seam.md)，仅决策角色获得 `commitment_create`。通过现有约定服务写入一次目标或固定间隔计划，复用变更回执和 Kairo 到期调度；不增加宿主操作，不解析文字承诺。
- [公开入口验证](../../tests/m48/m46_managed_service_test.cpp)：每组从空部署打开、收件，由对外角色发消息给决策。相同承诺正文、不调用建约工具时查询为空；显式建约的回执与列表一致。一次约定在到期前关闭，到期后重开无需来信；周期约定在运行中首次到期。两者只唤醒决策，通知带原约定号，决策选择暂不履行，任务模型零调用。
- [存储验证](../../tests/m48/m48_sqlite_commitment_service_test.cpp)：建约证据写入计划，改期保留间隔，撤销后无到期项；拒绝过去的首次时间、无效间隔及已取消的请求。
- 验证：`cmake --build build/debug -j10` 通过；`ctest --test-dir build/debug -j4 --timeout 100 --output-on-failure` 223/223 通过（52.17 秒）；`mira_m46_managed_service_test`、`mira_m48_sqlite_commitment_service_test`、`mira_m48_agent_architecture_test`、`mira_m48_role_integration_test` 并行 `--repeat until-fail:3` 各三次通过。架构（16 条存量、无新增）、平台边界、文档、变更行格式与 `git diff --check` 通过。
- 边界：Linux Debug 脚本模型、文件事件库与 SQLite，不证明真实模型或渠道履约。Mira Maintainers 在 M47-02 后续真实工具场景验任务与交付，在 B07/B08 具备环境时补验外部平台；本项不关闭 B04。

## 2026-12-21 · M47-02h 后文档状态核对

以 `649099e` 为准，核对[总计划](mira-implementation-plan.md)、唯一入口、角色接线及上述退出条件。按 [DEC-303](../decisions/DEC-303-task-convergence.md) 撤销工作预算后的要求，S06 核对父请求审计失败或判断前取消，不再假设父任务预算耗尽。

`python3 tools/check_docs.py .`、`ctest --test-dir build/debug -R '^mira_docs_test$' --output-on-failure`（1/1）及 `git diff --check` 通过。仅同步文档，未重跑运行时或设备测试，不扩大验收范围。

## M47-02i · 即时与到期任务执行对照（2026-12-21）

- 基准 `27ff961`。按 [DEC-303](../decisions/DEC-303-task-convergence.md) 和 [DEC-325](../decisions/DEC-325-role-messages-and-continuity.md)，本次只补入口联验，不改生产代码。[正式接线](../../src/model/task_agent_runtime.cpp#L331)已复用任务准入、环境循环和基础工具，不需要额外的到期执行器。
- [三个场景](../../tests/m48/m46_managed_service_test.cpp#L348)各只调用一次 `receive`。即时执行和一次到期执行都模拟点击导出，再读 `report.csv`。核对建约与通知 ID、到期时间、`create_task` 与读取及结算的任务 ID、动作回执与核验的原动作 ID。回读新报表且脚本确认效果时，目标满足并完成；回读旧报表且脚本给出 `done` 和 `effect_confirmed=false` 时，任务失败，无成功核验，不重复点击。
- Linux Debug，脚本模型、模拟器、受控文件快照、SQLite 和文件事件库。加强断言时曾从事件顶层读取 `VerificationResult` 字段而失败，改读 `detail` 后，`cmake --build build/debug --target mira_m46_managed_service_test -j8` 通过，`ctest --test-dir build/debug -R '^mira_m46_managed_service_test$' --repeat until-fail:3 --output-on-failure` 连续三次通过。`ctest --test-dir build/debug -L '^m4[678]$' -j4 --timeout 100 --output-on-failure` 命中 M46/M48 共 12 项，12/12 通过。架构（16 条存量、无新增）、平台边界、文档、变更 C++ 文件格式及 `git diff --check` 通过。
- 此处只验工具结果进入判断及判断后的执行语义，不证明真实模型识别旧文件或真实应用成功导出。Mira Maintainers 按上述退出条件补验交付、约定结算和周期任务，真实平台留 B07/B08。M47-02 和 B04 保持进行中。

## M47-02j · 一次约定的报表交付和结算（2026-12-21）

- 基准 `be1c5a8`。依 [DEC-325](../decisions/DEC-325-role-messages-and-continuity.md)、[DEC-326](../decisions/DEC-326-commitment-tools-core-seam.md)，只补[正式入口联验](../../tests/m48/m46_managed_service_test.cpp#L475)和[脚本模型按请求续答](../../tests/support/subagent_test_support.hpp#L98)，不改生产代码。两组从空部署分别 `receive` 一次，唯一变量是渠道结果。到期后决策选择建任务，任务模拟点击导出并 `read`，把核对的行发给对外角色。对外角色显式发布到 `room` 并将结果发给决策。没有宿主派发、代发消息或代结算。
- 两组各尝试发布一次，核对任务 ID、`MiraTaskAgentSettled` 为 `Completed` 且无结算错误，决策查询时原约定仍为 `pending`。`Delivered`：通知与对外历史中操作号匹配，脚本调用 `commitment_fulfill`，SQLite 记录 `Fulfilled`、revision 加一，证据号与工具回执一致。`NotSent`：脚本收到明确未发送消息后不结算，历史只有来信，约定仍 `Pending`、revision 不变、无结算凭据。区别来自角色判断，不是新增框架规则。
- Linux Debug、受控快照与渠道、模拟器、SQLite 和文件事件库。`cmake --build build/debug -j8` 通过，`ctest --test-dir build/debug -R '^mira_m46_managed_service_test$' --repeat until-fail:3 --output-on-failure` 连续三次通过。`ctest --test-dir build/debug -j4 --timeout 100 --output-on-failure` 全量 223/223 通过（50.80 秒）。架构检查（16 条存量、无新增）、平台边界、文档、变更 C++ 文件格式以及 `git diff --check` 通过。
- 关闭后只读回持久记录，不证明故障恢复、渠道结果未知时的处理或真实模型的判断质量。Mira Maintainers 按上述退出条件补验多期与恢复，B07/B08 在真实模型和平台可用时复验。M47-02、B04 仍进行中。

## M47-02k · 固定间隔约定跨重开逐期处理（2026-12-21）

- [服务联验](../../tests/m48/m46_managed_service_test.cpp#L631)只调用一次 `receive`。决策脚本创建间隔 1500 ms 的计划，第一期调用 `create_task` 刷新仪表盘，任务完成后正常关闭并重开同一部署。第二期不建任务，第三期再次创建任务。期间无新来信、无宿主派发或直接写库。未修改生产代码。
- 核对决策输入中的计划 ID 和三个到期时间；角色日志共四个不同的投递 ID（一次对外转决策、三次到期），模拟器累计点击两次，两个不同任务 ID 分别与完成事件一致。SQLite 中一项活动计划、三条同版本期次记录，无旧路径直接派发，下一到期点为第四期。记录期次不能证明当期履约。
- `cmake --build build/debug -j8` 通过；`ctest --test-dir build/debug -R '^mira_m46_managed_service_test$' --repeat until-fail:3 --output-on-failure` 连续三次通过；`ctest --test-dir build/debug -j4 --timeout 100 --output-on-failure` 全量 223/223 通过（51.04 秒）。架构检查（16 条存量、无新增）、平台边界、文档、变更 C++ 文件格式和 `git diff --check` 通过。
- 范围：Linux Debug、脚本模型、模拟器、SQLite 与文件事件库。正常重开不替代异常中断、单期改撤或当地时间周约验证。Mira Maintainers 按 S04、S05 另验，真实模型与平台待 B07/B08。M47-02、B04 尚未关闭。

## M47-02l · 固定间隔约定的单期改撤（2026-12-21）

- 基准 `6c6020e`。[决策工具](../../src/model/agent_role_runtime.cpp#L365)沿用 `commitment_adjust`；[单期事务](../../src/storage/sqlite_goal_occurrence.cpp#L412)按版本及当前时刻定位。目标库 1.14 在原计划上保留改期前的时刻，不另建约定或调度器。见 [DEC-326](../decisions/DEC-326-commitment-tools-core-seam.md)。
- [服务联验](../../tests/m48/m46_managed_service_test.cpp#L770)每例仅一次 `receive`。对外角色通知决策，决策建约后从回执取期次，首期推迟 500 ms 或撤销。首期前关闭并重开，无新来信。设原首期为 T，间隔 1500 ms：改期只在 T+500、T+1500 ms 两个到期点通知，撤销只在 T+1500 ms 通知。决策输入和期次记录一致，两例均无任务，唯一活动计划下一期均为 T+3000 ms。
- [状态层用例](../../tests/m48/m48_sqlite_commitment_service_test.cpp#L199)核对提前、再次推迟、改名、旧版本或旧时刻不能误改、拒绝跨期、改后撤销、证据与整项显式重设。
- `cmake --build build/debug -j8` 通过；`ctest --test-dir build/debug -R '^mira_m(46_managed_service|48_sqlite_commitment_service)_test$' --repeat until-fail:3 --output-on-failure` 两项各连续三次通过。`ctest --test-dir build/debug -j4 --timeout 100 --output-on-failure` 全量 223/223 通过（51.68 秒）。架构检查（16 条存量、无新增）、平台边界、文档、增量 C++ 格式和 `git diff --check` 通过。
- 范围：Linux Debug、脚本模型、模拟器、SQLite 正常重开。不支持跨期重排；未验证在途操作改撤、已产生的外部效果、异常中断和当地时间周约。Mira Maintainers 按 B04 的 S04、S05 补验，真实模型与平台待 B07/B08。M47-02、B04 尚未关闭。

## M47-02m · 指定时区的当地时间周约（2026-12-21）

- 基准 `1a6f786`。按 [DEC-326](../decisions/DEC-326-commitment-tools-core-seam.md)，[宿主配置](../../include/mira/managed_conversation.hpp#L108)只提供具名偏移快照。[决策工具](../../src/model/agent_role_runtime_commitments.cpp#L113)把星期和时分交给[原计划存储](../../src/storage/sqlite_commitment_service.cpp#L275)，无新工具、调度器或数据库表。
- [建约与跨周计算](../../tests/m48/m46_managed_service_test.cpp#L831)：空部署一次 `open + receive`，对外角色唤醒决策。未知时区、混用固定间隔均失败；按每周一当地 09:15 建约，回执与列表一致且仅一项。关闭后不再提供时区表，重开同库，用显式查询截止时间逐期核对到期及登记。模拟偏移 −05 → −04 → −05，UTC 为 14:15 → 13:15 → 14:15，相隔 167、169 小时。覆盖耗尽后不再到期。不是连续运行三周。
- [无来信重开](../../tests/m48/m46_managed_service_test.cpp#L941)：预置日历计划和第一期已处理记录，第二期跨偏移变化且已到期。`open` 后只向决策角色补发第二期，查询显示 `calendar_paused`；两期历史均无任务派发。没有把预置记录当作第一期实际通知。
- [状态层验证](../../tests/m48/m48_sqlite_commitment_service_test.cpp#L259)：省略首次下界从当前时间算，超过候选点 1 ns 选下周，覆盖内无首期不建约。跳过不存在的时刻与回拨仅取较早时刻见[原日历测试](../../tests/m30/m30_goal_store_test.cpp#L633)。
- `cmake --build build/debug -j8` 通过；`ctest --test-dir build/debug -j4 --timeout 100 --output-on-failure` 全量 223/223 通过（53.72 秒）。另单独运行 `build/debug/tests/mira_m46_managed_service_test` 三次、`mira_m48_sqlite_commitment_service_test` 用 CTest `--repeat until-fail:3` 三次，均通过。API 时区示例以服务测试编译参数执行 `-fsyntax-only` 通过；架构检查（16 条存量、无新增）、平台边界、文档、增量 C++ 格式与 `git diff --check` 通过。
- 范围：Linux Debug、脚本模型、模拟时区数据与 SQLite。Mira Maintainers 按 B04 的 S04、S05 补验周约单期改撤、续供、在途操作和异常中断；真实模型、平台时区数据与 Mirage 接入待 B07/B08。M47-02、B04 尚未关闭。

## M47-02n · 周约单期改期和撤销（2026-12-21）

- 基准 `253c901`。决策沿用 [commitment_adjust](../../src/model/agent_role_runtime.cpp#L365)。[单期事务](../../src/storage/sqlite_goal_occurrence.cpp#L412)与[重开读取](../../src/storage/sqlite_goal_plan_query.cpp#L85)共用改期规则。下期始终从本期原定时刻计算，不新增表、宿主接口或调度器。见 [DEC-326](../decisions/DEC-326-commitment-tools-core-seam.md)。
- [入口与重开验证](../../tests/m48/m46_managed_service_test.cpp#L831)：每例一次 `open + receive`，对外角色唤醒决策，建每周一当地 09:15 的周约。从列表取期次，分别不变、推迟至周二或撤销本期。关闭并移除宿主规则后重开存储，用显式截止时刻查询到期并登记。改撤后原周一均不到期；后两期均为当地周一 09:15（UTC 13:15、14:15）。仅有一个计划，历史分别为 3、3、2 条，撤销不算通知。
- [状态层验证](../../tests/m48/m48_sqlite_commitment_service_test.cpp#L287)：提前到周日后原周一不再到期。原下期相隔 167 小时，不可改到该点；快照起点之前和结束时刻均不可用。末期改到覆盖结束前 1 ms 后撤销，原计划暂停，不增加通知记录。
- `cmake --build build/debug -j8` 通过；`ctest --test-dir build/debug -R '^mira_m(46_managed_service|48_sqlite_commitment_service)_test$' --repeat until-fail:3 --output-on-failure` 两项各连续三次通过。`ctest --test-dir build/debug -j4 --timeout 100 --output-on-failure` 全量 223/223 通过（50.54 秒）。架构检查（16 条存量、无新增）、平台边界、文档、增量 C++ 格式及 `git diff --check` 通过。
- 范围：Linux Debug、脚本模型、模拟时区与 SQLite 正常重开，未实际跨周等待。Mira Maintainers 按 B04 的 S04、S05 补验规则续供、在途改撤、自主目标续办和交付中断；真实模型、平台时区与 Mirage 待 B07/B08。M47-02、B04 尚未关闭。

## M47-02o · 周约规则续供（2026-12-21）

- 基准 `f49fde1`。按 [DEC-326](../decisions/DEC-326-commitment-tools-core-seam.md)，[Mira 排程](../../src/model/agent_role_runtime_commitments.cpp#L418)使用 `open` 时提供的同名快照，通过[原计划换版](../../src/storage/sqlite_commitment_service.cpp#L371)续接。无新工具、宿主接口、表或定时器。
- [离线重开](../../tests/m48/m46_managed_service_test.cpp#L941)：首期已登记，第二期恰在旧表截止时刻。提供新表后不调用 `receive`，只唤醒决策一次；再次重开不新增请求。两条历史仍属同一个计划，分别在 UTC 14:00 和 13:00，均为当地周一 09:00。
- [撤销末期](../../tests/m48/m46_managed_service_test.cpp#L1022)：新表不抢先替换仍有下期的计划。决策从列表取版本 1，撤销本期后得到续表版本 3；移除宿主快照重读，原计划下期为下周一当地 09:00，历史为空。
- [日历验证](../../tests/m48/m48_sqlite_commitment_service_test.cpp#L340)：同版本可延长覆盖。当地 09:00 在交界前后各出现一次，下一次选中下周的 09:00。交界前覆盖少 1 ms、偏移冲突、延长后仍无下期均不续表。
- `cmake --build build/debug -j8` 通过。`ctest --test-dir build/debug -R '^mira_m(46_managed_service|48_sqlite_commitment_service)_test$' --repeat until-fail:3 --output-on-failure` 两项各连续三次通过；`ctest --test-dir build/debug -j4 --timeout 100 --output-on-failure` 全量 223/223 通过（49.74 秒）。架构检查（16 条存量、无新增）、平台边界、文档、增量 C++ 格式与 `git diff --check` 通过。
- 范围：Linux Debug、脚本模型、模拟时区和 SQLite 正常重开。未实际跨周等待，不覆盖热更新或异常断电。Mira Maintainers 按 B04 的 S04、S05 补验在途改撤、自主目标续办及交付中断；真实模型和平台时区数据待 B07/B08 接入后实测。M47-02、B04 尚未关闭。

## M47-02p–r、03a 与 04 · B04 验收（2026-12-21）

基准 `0ea9a78`。按 [DEC-303](../decisions/DEC-303-task-convergence.md)、[DEC-326](../decisions/DEC-326-commitment-tools-core-seam.md) 与 [G-01–05](../design/product-requirements.md)，从 `open + receive` 验证。模型为脚本，渠道为受控适配器，任务使用模拟器和原工具；真实 SQLite 和事件日志。没有新增宿主入口、父循环或调度器。

| 场景 | 可复核证据和观察 |
| --- | --- |
| S01 角色协作 | [两路来信](../../tests/m48/m47_managed_tasks_test.cpp#L337)共 12 次问候，决策请求 0 次。决策发起任务后，对外角色读两次库存并直返原任务。任务模型实际收到两个值；决策收到进展，没有复制问候或两次工具长输出。 |
| S05 约定和自主意向 | [相同答复](../../tests/m48/m46_managed_service_test.cpp#L4)不触发话术建约。一次、间隔、周约见上述 02i–o。[自主目标](../../tests/m48/m47_managed_tasks_test.cpp#L178)在没有新来信时重开，决策获知原任务并显式续办；[恢复](../../src/model/task_agent_runtime.cpp#L93)取回指令、约束、子结果及原操作依据，正常与领取后中断两种路径均只执行一次模拟输入。 |
| S05 改撤和交付 | [渠道交接前调整](../../tests/m48/m47_managed_tasks_test.cpp#L291)旧内容发送 0 次，已交接后撤销保留 1 次；分别核对不通知、通知的决定。[相邻两期](../../tests/m48/m47_managed_tasks_test.cpp#L429)同版本分别交付一次，无效期次、重复和重开重发均未新增交付。 |
| S06 子工作 | [父执行](../../tests/m48/m47_managed_tasks_test.cpp#L39)按派遣、子结算、领取、进入判断请求、父结算排序，核对请求正文。[撤销](../../tests/m48/m47_managed_tasks_test.cpp#L138)后迟到结果不进入判断，子工作先收齐，父为 Cancelled。领取后请求审计失败由[组件用例](../../tests/m34/m34_subagent_test.cpp#L91)注入，正式服务另验领取后中断续接。 |
| S04 的交付部分 | [交付准备后中断](../../tests/m48/m47_managed_tasks_test.cpp#L237)，在原操作号上共查证 3 次，从未决到送达；再重开累计发送 1 次，补登记和记忆回执存在。确认履行由决策工具完成，不是渠道自动结算。 |

- 环境：Linux x86_64，GCC 13.3.0、CMake 3.28.3、Debug。`cmake --build build/debug -j8` 成功。`ctest --test-dir build/debug -R '^mira_m47_managed_tasks_test$' --repeat until-fail:3 --timeout 60 --output-on-failure` 连续三次通过；`ctest --test-dir build/debug -j4 --timeout 100 --output-on-failure` 全量 224/224 通过（52.41 秒）。
- 门禁：`python3 tools/check_architecture.py .`（16 条存量、无新增）、`python3 tools/check_platform_boundary.py .`、`python3 tools/check_docs.py .`、`git clang-format --diff HEAD -- src tests`、`git diff --check` 均通过。
- 限制：中断由关闭后恢复日志前缀模拟，不是真实断电。去重仅适用于显式绑定的最终交付；未验证多期同时在途时更换整个计划版本。Mira Maintainers 在 B05 接齐记忆来源和清理后合验 S04、S07 目标部分及 S08；B07 以同一候选版本复验全服务及多期交错，B08 在 Mirage 接入后核对真实模型、时区和渠道。未将这些计为已验。

## 验证记录（历史）

- 2026-12-21：M47-03 合并后的最终工作树复验通过：`cmake --build build/debug -j10`、`ctest --test-dir build/debug -j4 --timeout 90 --output-on-failure`（224/224）、`python3 tools/check_architecture.py .`、`python3 tools/check_platform_boundary.py .`、`python3 tools/check_docs.py .`、变更 C++ 文件 `clang-format --dry-run --Werror` 及 `git diff --check` 均通过。该结果只证明 Linux 离线构建、测试和静态门禁，不把显式测试交接升级为正式生产自动接线，也不关闭 M47-02。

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

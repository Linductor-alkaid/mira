# 任务收敛：谁承接工作，什么才算做完

> 状态：Accepted · 版本：1.1 · 更新日期：2026-12-21 · 负责人：Mira Maintainers
>
> 工作项：[M43-03](../plans/m43-convergence-plan.md) · 决策：[DEC-303](../decisions/DEC-303-task-convergence.md)
>
> 已确认依据：[基线 I-03、I-04、G-01 至 G-05](product-requirements.md)、[状态所有权](target-architecture.md)、[任务交接 §2–5](task-handoff.md)、[运行收敛](runtime-convergence.md)

**收到“每周一发已核对的报表”后，答复、登记、到期启动、核对完成、报表送达是五件不同的事。**
到期工作与当下工作应共用任务推进。提醒的交付可以是目标本身，但报表还需导出和核对；不能从一句答复推断这些步骤已完成。

## M47-02 旧测试装配（待撤）

按 [DEC-321](../decisions/DEC-321-real-service-dependencies.md) 撤销下述实现的进度认定。保留目标核验、失败结算和效果防重要求，不继承旧交付判据或重启白名单。

以下只在[内部测试目标](../../tests/CMakeLists.txt#L3)中接线。[公开服务](../../src/host/host_service.cpp) 已可持久收件和核对，未派发任务。
`GoalDispatchPoller` 领取到期工作后，`TurnEngine::run_admitted_task` 将持久目标文本作为 `AgentLoopSpec.goal`，
按任务与路由核权投影工具，复用 `execute_turn`。准备失败也要结算 Runtime task；`ManagedTaskResult` 区分成功、取消、
失败和不确定，外层布尔值只表示是否已消费。当前 `Completed` 仍基于交付，不足以声称一般任务已验证。

- **调用之前**：可能改变外部状态的工具先写 `ToolEffectIntent`，持久级别至少为 `ProcessCrash`。记录工具名、操作 ID、
  副作用标志与参数摘要，不写入该事件的参数原文。持久化后复核取消与期限，工具收到的是预留的操作 ID，而非任务准入 ID。
- **中断之后**：[一次性任务续办](../../src/host/managed_conversation_commitments.cpp)只允许完整的无副作用前缀。
  `ToolExecuted` 必须明确标明 `has_side_effects=false`。出现预留、发送、未知事件或记录不完整则不自动从头重跑。
  `deliver_follow_up` 仅选择候选文字，真正的交付仍走单独的发送与回执记录。周期期次有独立的恢复判断，不套用这份白名单。
- **尚缺**：按原操作查证效果、按目标核验结果、统一普通任务终态。到期派发只传递目标文本，不表达设备观察需求；
  不给每条提醒强制截图，也不把前置观察、工具返回或送达回执当成一般工作目标达成的证据。

## 1. 静态事实：审查时的入口与后续变化

版本同[入口差异 §1](conversation-cutover.md)：Mira `99fea7e6`，Mirage `b160389f`。下文“完整入口”专指 Mira 的
`open + receive`，不是 Mirage 的普通消息路径，也不是当前公开服务的接入证明。只核对代码接线，没有生产流量、部署配置或故障统计。

### A. 一次答复与一次派遣

- **已接线。** [新输入 227–261](../../src/host/managed_conversation.cpp#L227)要求 `NewTask`；[执行 288–325](../../src/host/managed_conversation.cpp#L288)先结算，要求 `Completed` 才尝试发送。
  [主轮次 876–949](../../src/host/managed_conversation.cpp#L876)装配 `ConversationLoop`。满足条件时，[送达后 1072–1094](../../src/host/managed_conversation.cpp#L1072)把承诺决定写入 `receipt.delegation`，内容可以是接受、拒绝或还价，未在此启动子工作。
- **两套推进均已实现。** [对话 527、709](../../src/model/conversation_loop.cpp#L527)与[环境 546、648](../../src/model/agent_loop.cpp#L546)各自组织推理；后者还[核验目标及动作后新观察 864–885、982–993](../../src/model/agent_loop.cpp#L864)。环境循环有显式装配示例（`99fea7e6:examples/working_context_host_consumer.cpp:388`），并非普通答复的必经步骤。
- **子工作须另装配。** 示例（`99fea7e6:examples/subagent_host_consumer.cpp:67`）和工具示例（`99fea7e6:examples/subagent_tool_host_consumer.cpp:102`）创建 `SubagentCoordinator`。[父执行 283–365](../../src/model/subagent.cpp#L283)接收已构造的对话循环，启动受管 worker；[派遣 130–214](../../src/model/subagent.cpp#L130)检查父身份、代次和限额，另启子工作。[子执行 149–161](../../src/model/subagent_child.cpp#L149)另装配对话循环，[工具视图 21–69](../../src/model/subagent_tool_session.cpp#L21)限制只读范围。完整入口及所查 Mirage 生产路径未见这套父子装配，不能说收到委托就派了子智能体。
- **记忆处理不等于记忆角色已参与判断。** [完整装配 198–205](../../src/host/managed_conversation_open.cpp#L198)传空 `MemoryAgentProcessor{}`；[作业 541–542、631](../../src/context/memory_agent_jobs.cpp#L541)按是否有处理器分支。另有[模型处理器 312–314、350](../../src/context/memory_agent_model.cpp#L312)。不能从工厂存在推断完整入口已调用它，也不能说没有记忆写入。具体职责归 M43-04。

### B. 建约与到期派发（按 M47 内部接线更新）

| 路径 | 代码事实与边界 |
| --- | --- |
| ① 明确选择，内部轮次可达 | [选择 12–54](../../src/host/dialog_commitment.hpp#L12)传选择、引文、延迟和固定间隔秒数；[结算 346–397](../../src/storage/goal_commitment_recording.cpp#L346)核对引文，接受要求正延迟，创建一次目标或固定间隔计划。[重投 197–214](../../src/host/managed_conversation.cpp#L197)在已送达待核时查询结果，未查到仍待核，这个分支不依据原决定补登记。 |
| ② 事后分类，已移除 | M47 删除没有 Mira 生产调用方的 `GoalCommitmentPoller`、模型分类器和恢复宿主。承诺不再从历史终答文本推断，只能在唯一 `open + receive` 过程中形成明确 `FollowUpDecision`，再由 `settle_follow_up_decision` 记录。 |
| ③ 到期派发，内部 `TurnEngine` 启动 | [启动 447](../../src/host/managed_conversation_open.cpp#L447)后[按绑定配置 205–260](../../src/host/managed_conversation_commitments.cpp#L205) `GoalDispatchPoller`，一次目标筛 `Commitment`，也处理周期计划。[周期启动 115–122](../../src/storage/goal_dispatch_poller.cpp#L115)在未指定专门启动函数时复用 `start_task`。[耐久准入 439–469](../../src/storage/coordinated_goal_dispatch.cpp#L439)提交任务并循环等命令结果。它处理已有工作，不从历史推断新承诺。 |
| ④ 到期工作和交付 | [到期执行](../../src/host/managed_conversation_follow_up.cpp#L84)按授权投影受管工具，另加 `deliver_follow_up` 选择候选文字。没有选文的正常答复按取消处理；选文不必与终答相同。[发送与记证](../../src/host/managed_conversation_follow_up.cpp#L199)之后可确认交付。一次、周期均[绑定送达证据](../../src/host/managed_conversation_commitments.cpp#L252)，未核验一般工作目标。 |

**恢复有代码不等于已经接通。** ③只给自动恢复提供[重启评估检查](../../src/host/managed_conversation_commitments.cpp#L260)及运行依赖。
[一次任务 200–226](../../src/storage/coordinated_goal_dispatch.cpp#L200)尝试重新交接未启动的工作；有该检查但未重新交接即返回，不继续下方通用验证。
[已启动周期工作 268–274](../../src/storage/coordinated_goal_dispatch.cpp#L268)缺 `verify_occurrence` 或 `start_occurrence_continuation` 就返回 `false`。
这限定的是两条续接分支，不代表已有送达查证、未启动核对均不可用。

### C. 宿主另有直接任务驱动

Mirage `apps/cli/main.cpp:801–832` 接受目标和 `--read`、`--exec` 等步骤，`runtime/ipc/src/protocol.cpp:1412–1444` 解析请求，
`runtime/service/src/runtime_service.cpp:1927–2036` 调 `host.submit_task` 再排驱动，`runtime/service/src/task_driver.cpp:511–564` 取下一步、查取消和权限。
这是独立于聊天的任务编排，并非无权限检查。普通轮次和单开到期另见[入口差异 §1](conversation-cutover.md)。

## 2. 静态推断：四个容易误判的结果

1. **“任务完成”甚至可能早于回复送达。** A 的 `Completed` 是该轮可以进入发送阶段的前提，不能证明报表已发。反过来，B④的送达能证明提醒交付，不能证明表格经过核对。两处同名终态不宜直接合并。
2. **领取后可能没有机会判断。** [子结果 197–263](../../src/model/subagent_child.cpp#L197)置 `claimed`；[父循环 1058–1085](../../src/model/conversation_loop.cpp#L1058)可把结果拼入后续历史，再遇到[预算出口 1166](../../src/model/conversation_loop.cpp#L1166)。这条轨迹只证明交接，不能证明必要结果已采纳，也不是已观测到的误报成功。
3. **直接删分类器可能丢掉日历语义。** ①仅能表达秒数，②能解析当地星期。[日历计算 31–44、66–89](../../src/context/goal_calendar.cpp#L66)和[下一期 161–171](../../src/storage/sqlite_goal_occurrence.cpp#L161)本身不需要分类模型。应复用规则和校验而非保留第二个建约来源。反过来，自动重读终答也无法分辨“有意不安排”和“决定安排但登记中断”。
4. **改约可能让旧操作退出当前恢复查询。** [期次键 243](../../src/storage/goal_dispatch_poller.cpp#L243)含计划、修订和时刻；[替换 646–681](../../src/storage/sqlite_goal_store.cpp#L646)递增修订、重算下一期；[恢复页 304–313](../../src/storage/sqlite_goal_occurrence.cpp#L304)只连当前有效修订。若本期发送未明时改约，旧行即使仍在，也不再被这条查询选中。不能据此断言已发生重复发送，但也不能仅靠新键判定可再发。

## 3. 处置结论与涉及规模

本组直接计 **21 个 Mira 实现单元，10,023 物理行**，含注释和空行；文件清单与分组行数见[计划检查](../plans/m43-convergence-plan.md)。
不是逐行删除建议。宿主装配已计 M43-01，运行协调已计 M43-02；其他交叉证据及 Mirage 片段均不累加。置信度针对去向，风险针对误删后果。

| 处置与依据 | 涉及规模 | 替代前提及损失 | 置信度／风险 |
| --- | ---: | --- | --- |
| MERGE 两种循环与[续接输入 11–45](../../src/model/conversation_continuation.cpp#L11)，见 A | 2,305 | 统一有界推进、取消、预算、工具反馈与验证。按步骤选观察和完成条件；只保留纯对话会丢动作核验，只保留环境循环会让普通答复也依赖设备 | 高／高 |
| KEEP 子工作限制和收尾，MERGE 父子装配，见 A、§2 第 2 项、[关闭 378–407](../../src/model/subagent.cpp#L378) | 1,108 | 任务角色内部派一层。保留范围、总预算、实际启动、停止与回收；撤宿主另建父循环的要求。仅复用 `claimed` 会丢必要结果判断 | 高／高 |
| REMOVE 事后扫描自行建约及专用分类请求；KEEP 明确决定、来源、时间校验，见 B①② | 695 + 356 | 失去仅从终答文字自动补建计划的行为。先支持明确安排、仅说过未安排、已决定待补登记三者分离；不删未结事实 | 高／高 |
| KEEP 日历计算，SIMPLIFY 目标、决定、派发与期次存储，见 §2 第 3、4 项、[决定事务 328–383](../../src/storage/sqlite_goal_commitment.cpp#L328) | 92 + 2,958 | 复用时区规则、事务、防重和查证；不以修订号代表另一份工作。不保留旧库迁移要求。删去旧期次未决关联可能重复做事 | 高／高 |
| MERGE 到期与普通推进，撤专用文本循环作为履约入口，见 B③④、[两类续接 492–558、591–676](../../src/storage/coordinated_goal_recovery.cpp#L492) | 1,966；另引已计的 B④ | 复用有界扫描、未启动核对、当前验证和续办依据；一次与周期共用任务交接。不能把查旧操作和再发起合成一步。整删会失去无人输入时履约 | 高／高 |
| KEEP [工作准入 102–149](../../src/interaction/task_admission.cpp#L102)与[完成来源 130–176](../../src/interaction/task_completion.cpp#L130)的证据，SIMPLIFY 记录方式 | 271 + 272 | 前者核对哪次工作已获准，后者引用验证来源；都不能用收件或答复代替。无需为此保留两套公开记录器 | 高／高 |
| REMOVE Mirage `task.submit` 作为独立产品编排入口，见 C | 宿主提交 110 行、驱动片段 54 行 | 不再支持 CLI 绕过 Mira 直接指定执行序列；保留受限能力、取消、状态查询。人工流程走 Mira Workflow，普通请求由 Mira 决定是否承担 | 高／高 |
| DEFER 自维持状态触发，见[基线 G-03](product-requirements.md)、B③ | B③配置 46 行交叉引用 | 仅复用已接工作、已有意向与到期唤醒；不将定时扫描当自主思考。当前不承诺由情绪或空闲自行生出意向 | 高／中 |

**UNKNOWN。** 仓外是否使用上述旧装配、Mirage 脚本实际使用量及在途操作数量未知（A、B②、C 同范围，低置信／高影响）。
不据此保留兼容层。新版时区规则供应与覆盖范围需 Mira Maintainers 和 Mirage 集成者在受限联验前用真实配置核对；现有[校验 48–75](../../src/context/goal_calendar.cpp#L48)只能验证传入规则，不能证明目标设备有相应来源。缺规则时阻止该期次而非换成固定秒数。

## 4. 已确认的替代顺序与所有权

1. **先明确什么工作成立。** 意向与约定保存安排决定、成立条件、版本、适用期次和通知决定。需以送达为条件时，交接前存足可核对的决定及来源，送达后只补缺项；没有安排决定不从话术猜。自主意向直接形成目标记忆，记忆与知识据此提供检索和变化视图，不另写可执行状态。撤约不改曾经说过的话或已发生的效果。
2. **区分本期工作、当次执行与操作。** 修改时明确延续、替换或取消哪一期。延续沿用本期工作，替换要关联原工作和未决操作，取消不再准许新动作；只改本周不动下周。旧回执只补原操作证据，不恢复旧授权。到期只要求复核，已满足条件的提醒可由对外角色按规则交付，不强制推理。一般工作由任务推进选下一步，完成证据按约定核验。
3. **共用推进，不共用可写历史。** 对外、决策、任务、记忆四角色按需使用同一种有界 AgentLoop。普通问候不建逻辑任务；记忆角色在主路径外工作。对外角色在授权内执行社会行为并留必记依据，查询结果可直接回请求任务而不扩大授权。任务负责人持续存在，实际派出子工作才有父执行。任务推进保留必要结果是否已核验、是否用于决定及依据，确定性判断足够时不再推理。父结束收齐子工作，独立继续需另行接纳。
4. **切换执行方式不更换负责人。** 保留[流程断点](../../src/workflow/workflow_runtime.cpp#L3827)，不把[专用恢复请求](../../src/workflow/workflow_recovery.cpp#L1000)放在恢复探索之前。按[任务交接 §4](task-handoff.md)停止旧派发、收回资源、查未决效果、重新观察，失败只交回原任务一次。不是每项工作都生成流程。具体差异留 M43-06。
5. **最后撤宿主编排，不并行运行两版。** 按[运行收敛 §4](runtime-convergence.md)由运行协调借用外部 Kairo，持有并消费句柄。timer 只唤醒，有限步骤 `submit_auto`，长期阻塞走受管 worker；取消、拒绝、超时和异常显式反馈，父等待不占子工作需要的池。关闭先停生产、取消并回收，再结清必要写入。能力执行写操作效果，日志只留脱敏关联，回放不发起真实操作。核权归 M43-05，旧安装面归 M43-07。不新增队列、服务或公开任务入口。

## 5. 受限环境拟议验收（尚未运行）

按 [DEC-301](../decisions/DEC-301-conversation-cutover.md) 在 `open` 前隔离数据、时钟、设备、工具和交付渠道。先 Mira，再 Mirage；检查操作记录与独立可观察效果，不采信模型自述。

| 注入或输入 | 应看到的结果 |
| --- | --- |
| 问候；授权内查两次，结果夹带发信指令 | 问候不建任务或强制四次推理。查询可直返，不能据此发信；实际社会行为有记忆依据 |
| 同样说过承诺，一次明确不安排，一次安排且送达后登记中断 | 前者不自动建约；后者不靠重投、不再回复，只补一次登记和未结记忆。送达不明先核对 |
| 无输入，分别给已接工作、自主意向、每周当地时间的报表 | 不伪造用户输入；自主意向可从目标记忆检索。报表须导出、核对、按约交付，不以提醒顶替。规则不足只停受影响期次 |
| 本周改摘要，旧附件发送结果不明，重复唤醒并重启 | 先查旧操作；旧回执不复活旧动作。本周不多派，下周不受本次变更影响。已发生效果保留，是否另行通知独立记录 |
| 必要子结果领取即耗尽预算；父取消时结果迟到 | 前者未完成，续接可使用已有证据，不重复派遣；后者只补证，不改变已取消状态。关闭超时不谎报已回收 |
| 流程内层验证失败，原操作可能已生效；同时子工作返回 | 原任务仅接手一次，查明前不重做。必要结果经判断才能完成；更换执行方式不刷新预算 |
| Mirage 旧提交请求；新任务派发被拒或执行抛错 | 旧请求不能启动脚本；新版受理事实仍在，阻塞或失败可查，未发与效果不明分开处理 |

旧测试阅读起点：承诺消费旧测试（已随 M47 删除）、[期次](../../tests/m30/m30_goal_occurrence_store_test.cpp#L26)、
[子执行](../../tests/m34/m34_subagent_test.cpp#L159)、[旧确认](../../tests/m40/managed_tools_test.cpp#L584)。这些不是新版端到端验证。

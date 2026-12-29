# 任务收敛：谁承接工作，什么才算做完

> 状态：Accepted · 版本：1.18 · 更新日期：2026-12-21 · 负责人：Mira Maintainers
>
> 工作项：[M43-03](../plans/m43-convergence-plan.md) · 决策：[DEC-303](../decisions/DEC-303-task-convergence.md)
>
> 已确认依据：[基线 I-03、I-04、G-01 至 G-05](product-requirements.md)、[状态所有权](target-architecture.md)、[任务交接 §2–5](task-handoff.md)、[运行收敛](runtime-convergence.md)

> [DEC-325](../decisions/DEC-325-role-messages-and-continuity.md) 替代下文的到期直启和专用续派设计。
> [M48-03](../plans/m48-agent-architecture.md) 已撤销旧执行路径。到期只应通知决策角色，
> 决策可不履行。M47-02h 已接入决策建约与到期通知，02i 已验受控任务执行，02j 已验一次约定在受控渠道送达和明确未发送时的不同结算，02k 已验固定间隔计划跨正常重开的逐期选择，02l 已验提前改撤下一期不改变后续节奏，02m 已接通指定时区的周约和到期通知，02n 已接通周约单期改撤，02o 已接通周约规则续供。02p–r 和 03a 已将改撤、主动目标续办、交付查证与一层子工作接入正式服务。下文引用 `a636079` 的内容为撤销前的证据。

**收到“每周一发已核对的报表”后，答复、登记、到期复核、核对完成、报表送达是五件不同的事。**
到期工作与当下工作应共用任务推进。提醒的交付可以是目标本身，但报表还需导出和核对；不能从一句答复推断这些步骤已完成。

## M47-02 的执行边界（2026-12-21）

[M46-05](../plans/m46-conversation-capability.md) 已撤 `TurnEngine` 及到期工作的旧测试装配，不再把这些切片计入 B04。原反例见 [M47](../plans/m47-task-convergence.md)。保留明确决定结算、目标与周期计划、到期读取和恢复数据结构。M46 已接通唯一 `open + receive`，以下区分受控执行与外部交付。

**M47-02a 登记到接手之间的失败（已由 M48-03 替代）。** 协调派发（`a636079:src/storage/coordinated_goal_dispatch.cpp`）复用一次性、周期、续跑的同一交接。仅在配置了启动回调时，登记后才交接执行；扫描在登记中停止也要结算，不能再启动。回调拒接报 `Unavailable`，抛异常报 `ExecutionUncertain`，明确返回的错误保留原原因。未配置启动的纯准入不变。

[Runtime](../../src/runtime/runtime.cpp) 在串行命令写入时检查任务仍在等待启动且没有待确认的完成记录。取消结算为 `Cancelled`，其余拒接为 `Failed`，迟到拒接不改写任务。扫描最多等 1 秒确认命令结果；提交被拒或结算失败要报告，未确认不当作已结算。原派发回执不变，不能由启动失败推出目标完成、对外效果未发生或允许重做。重开后的原操作查证另验。

**M47-02b 只核对已派发的环境输入。** 例如动作 A 丢了回执，随后动作 B 验证成功，重开后仍须看到 A。不能用任务级的“已验证”覆盖两次输入。由[派发器](../../src/model/action_dispatcher.cpp)返回日志原号和已记录的执行状态，[循环](../../src/model/agent_loop.cpp)在重新观察后用原号提交验证；验证无效则停止，不把无效当成目标未达到再执行。

| 日志事实 | [检查点](../../src/storage/checkpoint_store.cpp)中该动作的处理 |
| --- | --- |
| 只准备，或明确无效果地拒绝 | 不留下待核项 |
| 已写派发开始，未取得结果 | 保留 `Dispatched`，不代表平台一定收到 |
| 已完成输入 | 保留 `Completed` 到有效验证；即使目标未达到也可结束这一步，不等于完成任务 |
| 效果未知（含平台只确认收到） | 保留 `Unknown`；单有目标判断不能消除不确定性 |
| 任务智能体依据新观察确认该动作效果 | 按 [DEC-322 修订](../decisions/DEC-322-internal-agent-activation.md)，`effect_confirmed:true` 只结清该动作，即使目标仍未满足。其他动作、任务履约或交付不随之确认 |

[即时恢复](../../src/interaction/interaction_recovery.cpp)和到期恢复（`a636079:src/storage/coordinated_goal_recovery.cpp`）都读取 `checkpoint.pending_actions`，不另存副本，也不从最近动作摘要推导。[恢复验证](../../src/storage/checkpoint_recovery_guard.hpp)仍要求同一事件前缀、当前观察和完整动作号集合。终态不重启任务。这里没有加入外部系统的效果查询器，也不表明正式任务角色已接通。

**M47-02c 合并工具批次，不合并两种反馈格式。** [环境循环](../../src/model/agent_loop.cpp)和[对话循环](../../src/model/conversation_loop.cpp)把同一轮解析出的提案交给 [ToolBatch](../../src/model/loop_support.hpp)。它只借用本轮提案、目录和执行计数。按顺序逐项检查取消、截止时间和待处理消息。取消或到期停止；批中收到更正则跳过剩余项，回填“未执行”，不占执行次数。环境循环将回执写成下一步的工具结果文本，对话循环保留原生调用与结果配对，并记录发言中的执行状态。

[工具注册表](../../src/model/tool_executor.cpp)把[提案号](../../src/model/model_tool.cpp)传入处理函数。[子工作](../../src/model/subagent_tool_session.cpp)按该号授权、记录派发和核验效果，不再另造操作号。这样可以核对同一调用的事件，但一次新模型请求即使参数相同也可能是另一操作。这里没有实现跨重启防重、交付验证或父执行采纳子结果。

**M47-02d 合并模型调用的停止判断。** 环境与对话循环都在每轮开始和派发前检查取消及截止时间。[共用逻辑](../../src/model/loop_support.hpp)取任务截止和单次推理期限中较早的一个。返回时先处理停止、网关错误、不可恢复的拒收和模型终态，不能因为来了更正就继续调用。若[网关](../../src/model/model_gateway.cpp)标明上下文可刷新，和已经排队的更正合并为一次恢复。环境重新观察，对话重建输入；两者不共享历史。

[格式修复](../../src/model/agent_loop.cpp)只针对已准入但不符合决策格式的输出。后续步骤不受先前修复次数影响。新请求不延长本步期限，计数直接来自 `result.repairs`。修复的有效决策仍需正常验证；工具提案不算修复成功，也不执行。对话的[超长输入分段读取](../../src/model/conversation_reading.hpp)仍只处理首轮特定的本地容量错误。这些处理没有增加调度器，也未统一任务的创建和终态核验。

**M47-02e 取消 Harness 工作预算。** 一次请求由模型 profile 确定实际窗口，不给整项工作预扣额度。工具结果、补充输入或可恢复错误交给下一轮；已执行的回执先记录，下一次派发前检查停止。对话只保留一种历史处理：压缩必须保留新回执和完整调用组，记录窗口只裁诊断，不终止任务。父子同样不以次数或预估 token 拒接。明确失败、取消与未核效果不会因取消预算而重试。

**M47-02f 合并外层推进，不合并角色上下文。** [Driver::drive](../../src/model/loop_support.hpp) 是环境与对话共用的循环。每步组装后先检查停止，再判断准备结果；模型发出前和有效返回后检查更正。已经有更正时不发旧请求，也不执行旧提案。开始执行后的插话仍按 02b/c 处理，不能抹掉已发生的效果。每个执行上下文使用自己的消息队列，锁只覆盖入队、查询或交换，事件记录在解锁后执行。

两种输入和完成条件仍不同：[环境](../../src/model/agent_loop.cpp)用新观察核验目标，允许针对畸形决策修复；[对话](../../src/model/conversation_loop.cpp)保留原生调用组、分段阅读和续接，完整文本只表示答复结束。[父执行](../../src/model/subagent.cpp)与[子工作](../../src/model/subagent_child.cpp)经对话适配使用同一推进逻辑。这里没有新增调度器，也没有把两种内部调用形式变成可选的宿主入口。当时尚未接通任务角色。

**M47-02g 首次接手（当时的父执行组件）。** [父执行](../../src/model/subagent.cpp)使用原任务快照定位，不接受另一份目标或调用方装配的循环。[Runtime](../../src/runtime/runtime.cpp) 以串行控制命令 `StartTask` 完成 `Idle → Observing`、控制序号更新和任务内容交接；worker 通过启动锁后才能调用模型。控制命令与等待方共用绝对期限，排队过期不改任务；已提交的交接不能再按拒接处理。该期限不传给任务循环。任务停止、接管、终态或等待持久确认时撤销本次执行，父子工作检查同一失效信号，不从取消探针回调 Runtime。无子工作也走同一条路。启动仅指接手，答复后仍需独立核验，不能据此交付或标记履约。

**M47-02h 由决策角色显式建约。** `commitment_create` 接受 `title` 和首次到期时间 `due_at_unix_nanos`，
沿用目标库的毫秒精度。未指定日历规则时，不提供 `interval_ms` 就建立一次约定；提供时按目标库支持的固定间隔重复（1 秒至 365 天）。
[状态适配器](../../src/storage/sqlite_commitment_service.cpp)使用部署主体写入目标或计划，不从来信对象取 owner。
[角色运行时](../../src/model/agent_role_runtime_commitments.cpp)返回约定快照及证据号，建约、改约、结算共用下一次到期调度。
到期只通知决策，不要求执行。定时自发消息仍是另一种语义，不产生约定。详见 [DEC-326](../decisions/DEC-326-commitment-tools-core-seam.md)。

**M47-02i 即时与到期共用任务执行。** [入口对照用例](../../tests/m48/m46_managed_service_test.cpp#L348)从空部署收件。决策角色可当场或在一次约定到期后调用 `create_task`。任务在模拟输入后调用 `read`，返回的文件内容和待核动作同时进入下一次判断。[任务循环](../../src/model/agent_loop.cpp#L714)按原动作号记录核验；模型若明确否认原动作生效，`done` 不能使任务完成。脚本提供判断，框架不解读报表内容，也不据此自动发布或核销约定。

**M47-02j 报表做好、报表送达、约定履行分别取证。** [入口联验](../../tests/m48/m46_managed_service_test.cpp#L475)中，决策给任务的目标是导出、核对并把结果交给对外角色。任务通过 [send_message](../../src/model/task_agent_runtime.cpp#L283) 交接，不用任务终态触发发布。对外角色选择 `publish_external`，再用同一个消息工具告知决策角色[渠道结果](../../src/host/service_storage.cpp#L329)。只有确认送达的内容进入[对外历史](../../src/host/service_intake.cpp#L451)。

两种结果下，决策角色查询到的原约定都仍是待履行。测试脚本在收到送达操作号后，使用原约定 ID 和当前 revision 调用 `commitment_fulfill`；明确未发送则保留待履行。[结算证据号](../../src/model/agent_role_runtime_commitments.cpp#L208)记录的是决策，并非渠道操作号。是否通知、何时履行由角色选择，框架不从任务终态或回执自动核销，也不校验模型的履约判断是否正确。

**M47-02k 计划推进和当期执行分开。** [到期处理](../../src/model/agent_role_runtime_commitments.cpp#L348)先持久排入通知，再[记录期次](../../src/storage/sqlite_commitment_service.cpp#L246)并投递。期次记录只证明已处理该到期点，不是履行凭据。[固定间隔联验](../../tests/m48/m46_managed_service_test.cpp#L631)中，首期任务完成后正常重开，第二期决策不建任务，第三期重新建任务。三期共用原计划，下一到期点继续推进。这里的跳过是不行动，不是撤销本期或整项计划。

**M47-02l 到期前只改撤下一期。** 决策角色使用同一个 [commitment_adjust](../../src/model/agent_role_runtime.cpp#L365)，把当前回执或列表的到期时间填入 `occurrence_at_unix_nanos`，再用 `due_at_unix_nanos` 给出新时刻或显式传 `null` 撤销本期。新时刻必须在未来且早于原定下一期。正常逐期推进不改版本，所以[单期事务](../../src/storage/sqlite_goal_occurrence.cpp#L412)同时核对计划版本和当前到期时间，避免旧请求撤掉下一期。

固定间隔计划仍按 `next_at` 通知。改期时用 `original_at` 保留本期原定时刻；多次改期也以它计算下期，撤销本期或记录通知后清除。只改标题保留进度；不指定期次而显式给出新时刻仍重设整个计划，`commitment_cancel` 仍撤销整项。单期改撤不撤回已发生的效果。见 [DEC-326](../decisions/DEC-326-commitment-tools-core-seam.md) 和[重开联验](../../tests/m48/m46_managed_service_test.cpp#L770)。

**M47-02m 当地时间周约。** 例如每周一当地 09:15 复核报表，决策角色调用原 [commitment_create](../../src/model/agent_role_runtime.cpp#L336)，而不是每隔 168 小时定时：

```json
{"title":"复核报表","time_zone":"Asia/Shanghai","weekday":1,"local_hour":9,"local_minute":15}
```

四个日历字段一起给出，星期一至日为 1–7，时分采用 24 小时制，不与 `interval_ms` 混用。`due_at_unix_nanos` 可选，表示首期不得早于的 UTC 时刻，默认现在。[时区快照](../api/managed-conversation.md)随计划持久保存；每期按当地日期[换算 UTC](../../src/context/goal_calendar.cpp#L66)，不存在的当地时刻跳过，重复时刻只取较早的一次。

回执、列表和决策通知显示当地规则及 `rules_until_unix_nanos`，不传偏移表。覆盖内没有下一期时，`commitment_list` 仍能查到该计划，`calendar_paused: true`、`due_at_unix_nanos: null`。不再发通知，不算履行或撤销。见[跨偏移验证](../../tests/m48/m46_managed_service_test.cpp#L831)和[离线重开验证](../../tests/m48/m46_managed_service_test.cpp#L941)。

**M47-02n 只改本周，不改每周。** 例如上海时间 2026-12-28（周一）09:15 的复核改到周二 09:15。决策角色从列表取计划标识、版本和当前到期点，调用 `commitment_adjust`：

```json
{"id":"plan:8ff23d64753d422689243ebe98691c12","revision":1,"occurrence_at_unix_nanos":1798420500000000000,"due_at_unix_nanos":1798506900000000000}
```

若只撤销这期，把新时刻换成 `null`。两种情况下，下期都是 2027-01-04（周一）当地 09:15，前提是快照仍覆盖该日。[写入](../../src/storage/sqlite_goal_occurrence.cpp#L399)和[重开读取](../../src/storage/sqlite_goal_plan_query.cpp#L85)都按原定时刻计算下期，不从周二重新起算。新时刻不得越出快照或抵达下一期。若没有可计算的下期，仍可在覆盖内调整末期；末期通知或撤销后计划暂停。

**M47-02o 续表不重建周约。** [排程](../../src/model/agent_role_runtime_commitments.cpp#L418)在重开、末期通知或撤销后发现有效周约没有下一期，才使用 `open` 提供的同名快照。[日历计算](../../src/context/goal_calendar.cpp#L92)核对交界前两天的偏移，保留原星期和当地时分，从旧表的排他上界开始找。若该点恰好到期，它属于新表；若时钟回拨后重复出现已处理的当地时刻，则不再选中。没有可用下期就保持暂停。

[原计划换版](../../src/storage/sqlite_commitment_service.cpp#L371)保留标识、标题和历史，版本递增；撤销末期和续表是两次变更，工具返回撤销的证据号和续表后的当前计划。停机期间漏掉的到期点仍由原定时器逐期通知决策，不自动履行。见 [DEC-326](../decisions/DEC-326-commitment-tools-core-seam.md)。

**M47-02p 改撤按目标版本生效。** `create_task` 和 `publish_external` 可显式带 `commitment_id` 与 `revision`。两者都要求目标仍待处理、未过期且版本匹配。周期计划还须把**原到期通知**中的 `due_at_unix_nanos` 作为 `occurrence_at_unix_nanos` 传入；[核对原期次](../../src/storage/sqlite_commitment_service.cpp#L155)，不能用列表里的下一期代替。决策改约、撤销或确认履行后，[撤回旧版任务](../../src/model/task_agent_runtime.cpp#L324)，并[独立记录](../../src/model/agent_role_runtime_commitments.cpp#L255) `notify` 的是、否或未决定，不代发消息。[渠道交接](../../src/host/service_storage.cpp#L292)再核当前版本，交接之前的改撤阻止旧版发送，之后不抹去已交接操作。未绑定的普通消息不从正文猜测所属目标。

**M47-02q 主动目标与续办。** 决策以 `commitment_create({title, autonomous:true})` 在[同一目标库](../../src/storage/sqlite_commitment_service.cpp#L275)登记无到期时间的 Task，用 `commitment_list` 查询。重开时[通知决策复核](../../src/model/agent_role_runtime_commitments.cpp#L278)未结自主目标和有执行或交付依据的待履行约定；不是重开即执行。决策要续办时，用 `create_task` 携带原目标版本和 `resume_task_id`，不再填写新指令。原执行须不再活动。[续办](../../src/model/task_agent_runtime.cpp#L93)沿前驱取回原目标、约束、操作号、回执、核验和子结果，交给新执行在新观察下判断。不会把原有动作当成待执行指令，也不会将未明效果推断为成功。

**M47-02r 交付查证。** 非周期目标按标识和版本识别一次最终交付，周期计划还要区分原期次。[重建](../../src/host/service_intake.cpp#L149)只读取已有准备、工具结果与查证事件。已送达或仍不确定时，同一交付重试不再调用发送；明确未发送才释放。缺回执时[按原操作号查询并补记](../../src/host/service_storage.cpp#L129)，通知决策的是查证状态，不是自动履行。该保证不扩展到未绑定发布、不同版本或任意外部工具。

**M47-03a 正式任务本身就是父执行。** [任务运行时](../../src/model/task_agent_runtime.cpp#L473)把[子工作工具](../../src/model/subagent_tools.cpp#L33)装在当前任务上，不调用 `start_parent` 再开一个父执行。子工作用任务模型的独立实例、委托信息与只读工具，不能递归派遣。[父循环](../../src/model/agent_loop.cpp#L597)将已收结果作为工作证据加入判断请求。若 `done` 时还有新结果，须再次判断；[父结算前](../../src/model/task_agent_runtime.cpp#L627)收齐子工作。任务智能体依据观察判断效果与目标，不注入额外验收模型。任务向对外角色发消息时携带 `sender_task_id`，对外角色可用原 `send_message` 直接回复，不必由决策转发。

**M47-03 区分父循环中的领取与进入判断请求。** [子工作协调器](../../src/model/subagent_child.cpp)在把已结束 child 序列化为 continuation item 时记录 `SubagentResultClaimed`，并将该 item 放入当前父执行的待续接批次。`claimed=true` 只证明父循环已经领取这份结果；它不证明结果已经进入模型请求、被模型语义上依赖、产生外部效果或完成任务。

[对话循环](../../src/model/conversation_loop.cpp)在 continuation items 成功装配进一次父模型请求后，通过 [ConversationContinuationObserver](../../src/internal/mira/conversation_loop.hpp)记录 `SubagentResultUsedForJudgment`，并将快照的 `used_for_judgment` 置为 true。该字段只证明结果进入了父模型的判断输入，不声称模型实际采纳或任务/社会行为已经完成。若父请求在组装或审计边界失败，结果可以保持 `claimed=true, used_for_judgment=false`；父执行失败不重派该 child。父子仍共用同一 AgentLoop 推进机制，不新增角色专用循环、恢复线路或 Harness 工作预算。

## 1. 静态事实：审查时的入口与后续变化

版本同[入口差异 §1](conversation-cutover.md)：Mira `99fea7e6`，Mirage `b160389f`。下文“完整入口”专指 Mira 的
`open + receive`，不是 Mirage 的普通消息路径，也不是当前公开服务的接入证明。只核对代码接线，没有生产流量、部署配置或故障统计。

### A. 一次答复与一次派遣

- **已接线。** 新输入 227–261（`99fea7e6:src/host/managed_conversation.cpp:227`）要求 `NewTask`；执行 288–325（`99fea7e6:src/host/managed_conversation.cpp:288`）先结算，要求 `Completed` 才尝试发送。
  主轮次 876–949（`99fea7e6:src/host/managed_conversation.cpp:876`）装配 `ConversationLoop`。满足条件时，送达后 1072–1094（`99fea7e6:src/host/managed_conversation.cpp:1072`）把承诺决定写入 `receipt.delegation`，内容可以是接受、拒绝或还价，未在此启动子工作。
- **审查时有两套推进，M47-02f 已合并外层循环。** 当时对话与环境各自组织推理；后者还核验目标及动作后的新观察。环境循环有显式装配示例（`99fea7e6:examples/working_context_host_consumer.cpp:388`），并非普通答复的必经步骤。
- **子工作须另装配。** 示例（`99fea7e6:examples/subagent_host_consumer.cpp:67`）和工具示例（`99fea7e6:examples/subagent_tool_host_consumer.cpp:102`）创建 `SubagentCoordinator`。[父执行 283–365](../../src/model/subagent.cpp#L283)接收已构造的对话循环，启动受管 worker；[派遣 130–214](../../src/model/subagent.cpp#L130)检查父身份、代次和并发容量，另启子工作。[子执行 149–161](../../src/model/subagent_child.cpp#L149)另装配对话循环，[工具视图 21–69](../../src/model/subagent_tool_session.cpp#L21)限制只读范围。完整入口及所查 Mirage 生产路径未见这套父子装配，不能说收到委托就派了子智能体。
- **记忆处理不等于记忆角色已参与判断。** 完整装配 198–205（`99fea7e6:src/host/managed_conversation_open.cpp:198`）传空 `MemoryAgentProcessor{}`；[作业 541–542、631](../../src/context/memory_agent_jobs.cpp#L541)按是否有处理器分支。另有[模型处理器 312–314、350](../../src/context/memory_agent_model.cpp#L312)。不能从工厂存在推断完整入口已调用它，也不能说没有记忆写入。具体职责归 M43-04。

### B. 建约与到期派发（历史对照，①③④ 的整轮装配已撤）

| 路径 | 代码事实与边界 |
| --- | --- |
| ① 明确选择，内部轮次可达 | 选择 12–54（`0cb17c0:src/host/dialog_commitment.hpp:12`）传选择、引文、延迟和固定间隔秒数；[结算 346–397](../../src/storage/goal_commitment_recording.cpp#L346)核对引文，接受要求正延迟，创建一次目标或固定间隔计划。重投 197–214（`0cb17c0:src/host/managed_conversation.cpp:197`）在已送达待核时查询结果，未查到仍待核，这个分支不依据原决定补登记。 |
| ② 事后分类，已移除 | M47 删除没有 Mira 生产调用方的 `GoalCommitmentPoller`、模型分类器和恢复宿主。承诺不再从历史终答文本推断，目标是由智能体形成明确 `FollowUpDecision`，再由 `settle_follow_up_decision` 记录。 |
| ③ 到期派发，内部 `TurnEngine` 启动 | 启动 447（`0cb17c0:src/host/managed_conversation_open.cpp:447`）后按绑定配置 205–260（`0cb17c0:src/host/managed_conversation_commitments.cpp:205`） `GoalDispatchPoller`，一次目标筛 `Commitment`，也处理周期计划。周期启动 115–122（`a636079:src/storage/goal_dispatch_poller.cpp:115`）在未指定专门启动函数时复用 `start_task`。耐久准入 439–469（`a636079:src/storage/coordinated_goal_dispatch.cpp:439`）提交任务并循环等命令结果。它处理已有工作，不从历史推断新承诺。 |
| ④ 到期工作和交付 | 到期执行（`0cb17c0:src/host/managed_conversation_follow_up.cpp:84`）按授权投影受管工具，另加 `deliver_follow_up` 选择候选文字。没有选文的正常答复按取消处理；选文不必与终答相同。发送与记证（`0cb17c0:src/host/managed_conversation_follow_up.cpp:199`）之后可确认交付。一次、周期均绑定送达证据（`0cb17c0:src/host/managed_conversation_commitments.cpp:252`），未核验一般工作目标。 |

**恢复有代码不等于已经接通。** ③只给自动恢复提供重启评估检查（`0cb17c0:src/host/managed_conversation_commitments.cpp:260`）及运行依赖。
一次任务 200–226（`a636079:src/storage/coordinated_goal_dispatch.cpp:200`）尝试重新交接未启动的工作；有该检查但未重新交接即返回，不继续下方通用验证。
已启动周期工作 268–274（`a636079:src/storage/coordinated_goal_dispatch.cpp:268`）缺 `verify_occurrence` 或 `start_occurrence_continuation` 就返回 `false`。
这限定的是两条续接分支，不代表已有送达查证、未启动核对均不可用。

### C. 宿主另有直接任务驱动

Mirage `apps/cli/main.cpp:801–832` 接受目标和 `--read`、`--exec` 等步骤，`runtime/ipc/src/protocol.cpp:1412–1444` 解析请求，
`runtime/service/src/runtime_service.cpp:1927–2036` 调 `host.submit_task` 再排驱动，`runtime/service/src/task_driver.cpp:511–564` 取下一步、查取消和权限。
这是独立于聊天的任务编排，并非无权限检查。普通轮次和单开到期另见[入口差异 §1](conversation-cutover.md)。

## 2. 静态推断：四个容易误判的结果

1. **“任务完成”甚至可能早于回复送达。** A 的 `Completed` 是该轮可以进入发送阶段的前提，不能证明报表已发。反过来，B④的送达能证明提醒交付，不能证明表格经过核对。两处同名终态不宜直接合并。
2. **领取后可能没有机会判断。** [子结果](../../src/model/subagent_child.cpp)置 `claimed`；[父循环](../../src/model/conversation_loop.cpp)可把结果拼入后续历史，再遇到取消或截止（审查时还有预算出口，已由 M47-02e 移除）。这条轨迹只证明交接，不能证明必要结果已采纳，也不是已观测到的误报成功。
3. **直接删分类器可能丢掉日历语义。** ①仅能表达秒数，②能解析当地星期。[日历计算 31–44、66–89](../../src/context/goal_calendar.cpp#L66)和[下一期 161–171](../../src/storage/sqlite_goal_occurrence.cpp#L161)本身不需要分类模型。应复用规则和校验而非保留第二个建约来源。反过来，自动重读终答也无法分辨“有意不安排”和“决定安排但登记中断”。
4. **改约可能让旧操作退出当前恢复查询。** 期次键 243（`a636079:src/storage/goal_dispatch_poller.cpp:243`）含计划、修订和时刻；[整项重设](../../src/storage/sqlite_goal_store.cpp#L712)递增修订、重算下一期；[恢复页](../../src/storage/sqlite_goal_occurrence.cpp#L305)只连当前有效修订。若本期发送未明时改约，旧行即使仍在，也不再被这条查询选中。不能据此断言已发生重复发送，但也不能仅靠新键判定可再发。

## 3. 处置结论与涉及规模

本组直接计 **21 个 Mira 实现单元，10,023 物理行**，含注释和空行；文件清单与分组行数见[计划检查](../plans/m43-convergence-plan.md)。
不是逐行删除建议。宿主装配已计 M43-01，运行协调已计 M43-02；其他交叉证据及 Mirage 片段均不累加。置信度针对去向，风险针对误删后果。

| 处置与依据 | 涉及规模 | 替代前提及损失 | 置信度／风险 |
| --- | ---: | --- | --- |
| MERGE 两种循环与[续接输入 11–45](../../src/model/conversation_continuation.cpp#L11)，见 A | 2,305 | 统一单步推进、取消、工具反馈与验证。按步骤选观察和完成条件；只保留纯对话会丢动作核验，只保留环境循环会让普通答复也依赖设备 | 高／高 |
| KEEP 子工作限制和收尾，MERGE 父子装配，见 A、§2 第 2 项、[关闭 378–407](../../src/model/subagent.cpp#L378) | 1,108 | 任务角色内部派一层。保留范围、并发背压、实际启动、停止与回收；撤宿主另建父循环的要求。仅复用 `claimed` 会丢必要结果判断 | 高／高 |
| REMOVE 事后扫描自行建约及专用分类请求；KEEP 明确决定、来源、时间校验，见 B①② | 695 + 356 | 失去仅从终答文字自动补建计划的行为。先支持明确安排、仅说过未安排、已决定待补登记三者分离；不删未结事实 | 高／高 |
| KEEP 日历计算，SIMPLIFY 目标、决定、派发与期次存储，见 §2 第 3、4 项、[决定事务 328–383](../../src/storage/sqlite_goal_commitment.cpp#L328) | 92 + 2,958 | 复用时区规则、事务、防重和查证；不以修订号代表另一份工作。不保留旧库迁移要求。删去旧期次未决关联可能重复做事 | 高／高 |
| MERGE 到期与普通推进，撤专用文本循环作为履约入口，见 B③④、两类续接 492–558、591–676（`a636079:src/storage/coordinated_goal_recovery.cpp:492`） | 1,966；另引已计的 B④ | 复用有界扫描、未启动核对、当前验证和续办依据；一次与周期共用任务交接。不能把查旧操作和再发起合成一步。整删会失去无人输入时履约 | 高／高 |
| KEEP [工作准入 102–149](../../src/interaction/task_admission.cpp#L102)与[完成来源 130–176](../../src/interaction/task_completion.cpp#L130)的证据，SIMPLIFY 记录方式 | 271 + 272 | 前者核对哪次工作已获准，后者引用验证来源；都不能用收件或答复代替。无需为此保留两套公开记录器 | 高／高 |
| REMOVE Mirage `task.submit` 作为独立产品编排入口，见 C | 宿主提交 110 行、驱动片段 54 行 | 不再支持 CLI 绕过 Mira 直接指定执行序列；保留受限能力、取消、状态查询。人工流程走 Mira Workflow，普通请求由 Mira 决定是否承担 | 高／高 |
| DEFER 自维持状态触发，见[基线 G-03](product-requirements.md)、B③ | B③配置 46 行交叉引用 | 仅复用已接工作、已有意向与到期唤醒；不将定时扫描当自主思考。当前不承诺由情绪或空闲自行生出意向 | 高／中 |

**UNKNOWN。** 仓外是否使用上述旧装配、Mirage 脚本实际使用量及在途操作数量未知（A、B②、C 同范围，低置信／高影响）。
不据此保留兼容层。新版时区规则供应与覆盖范围需 Mira Maintainers 和 Mirage 集成者在受限联验前用真实配置核对；现有[校验 48–75](../../src/context/goal_calendar.cpp#L48)只能验证传入规则，不能证明目标设备有相应来源。缺规则时阻止该期次而非换成固定秒数。

## 4. 已确认的替代顺序与所有权

1. **先明确什么工作成立。** 意向与约定保存安排决定、成立条件、版本、适用期次和通知决定。需以送达为条件时，交接前存足可核对的决定及来源，送达后只补缺项；没有安排决定不从话术猜。自主意向直接形成目标记忆，记忆与知识据此提供检索和变化视图，不另写可执行状态。撤约不改曾经说过的话或已发生的效果。
2. **区分本期工作、当次执行与操作。** 修改时明确延续、替换或取消哪一期。延续沿用本期工作，替换要关联原工作和未决操作，取消不再准许新动作；只改本周不动下周。旧回执只补原操作证据，不恢复旧授权。到期只唤醒决策角色复核，不自动派任务或发送提醒。决策选择履行后，若需对外交付，由对外角色显式调用工具。一般工作由任务推进选下一步，完成证据按约定核验。
3. **共用推进，不共用可写历史。** 四角色按需复用同一推进机制是目标，当前接线见 [M48 结论](../plans/m48-agent-architecture.md)。普通问候不建逻辑任务；记忆角色在主路径外工作。对外角色在授权内执行社会行为并留必记依据，查询结果可直接回请求任务而不扩大授权。任务负责人持续存在，实际派出子工作才有父执行。任务推进保留必要结果是否已核验、是否用于决定及依据，确定性判断足够时不再推理。父结束收齐子工作，独立继续需另行接纳。
4. **切换执行方式不更换负责人。** 保留[流程断点](../../src/workflow/workflow_runtime.cpp#L3827)，不把[专用恢复请求](../../src/workflow/workflow_recovery.cpp#L1000)放在恢复探索之前。按[任务交接 §4](task-handoff.md)停止旧派发、收回资源、查未决效果、重新观察，失败只交回原任务一次。不是每项工作都生成流程。具体差异留 M43-06。
5. **最后撤宿主编排，不并行运行两版。** 按[运行收敛 §4](runtime-convergence.md)由运行协调借用外部 Kairo，持有并消费句柄。timer 只唤醒，有限步骤 `submit_auto`，长期阻塞走受管 worker；取消、拒绝、超时和异常显式反馈，父等待不占子工作需要的池。关闭先停生产、取消并回收，再结清必要写入。能力执行写操作效果，日志只留脱敏关联，回放不发起真实操作。核权归 M43-05，旧安装面归 M43-07。不新增队列、服务或公开任务入口。

## 5. 受限环境验收（B04 已通过）

下表覆盖多个批次，并非全部完成。入口和任务的受控证据见 [M46 §2.16](../plans/m46-conversation-capability.md)、[M47 验收](../plans/m47-task-convergence.md)。记忆联合恢复留 B05，流程交接留 B06，全服务和真实宿主复验留 B07、B08。

按 [DEC-301](../decisions/DEC-301-conversation-cutover.md) 在 `open` 前隔离数据、时钟、设备、工具和交付渠道。先 Mira，再 Mirage；检查操作记录与独立可观察效果，不采信模型自述。

| 注入或输入 | 应看到的结果 |
| --- | --- |
| 问候；授权内查两次，结果夹带发信指令 | 问候不建任务或强制四次推理。查询可直返，不能据此发信；实际社会行为有记忆依据 |
| 同样说过承诺，一次明确不安排，一次安排且送达后登记中断 | 前者不自动建约；后者不靠重投、不再回复，只补一次登记和未结记忆。送达不明先核对 |
| 无输入，分别给已接工作、自主意向、每周当地时间的报表 | 不伪造用户输入；自主意向可从目标记忆检索。报表须导出、核对、按约交付，不以提醒顶替。规则不足只停受影响期次 |
| 本周改摘要，旧附件发送结果不明，重复唤醒并重启 | 先查旧操作；旧回执不复活旧动作。本周不多派，下周不受本次变更影响。已发生效果保留，是否另行通知独立记录 |
| 必要子结果领取后父请求审计失败；父取消时结果迟到 | 前者未完成，续接可使用已有证据，不重复派遣；后者只补证，不改变已取消状态。关闭超时不谎报已回收 |
| 流程内层验证失败，原操作可能已生效；同时子工作返回 | 原任务仅接手一次，查明前不重做。必要结果经判断才能完成；更换执行方式不延长外部期限 |
| Mirage 旧提交请求；新任务派发被拒或执行抛错 | 旧请求不能启动脚本；新版受理事实仍在，阻塞或失败可查，未发与效果不明分开处理 |

旧测试阅读起点：承诺消费旧测试（已随 M47 删除）、[期次](../../tests/m30/m30_goal_occurrence_store_test.cpp#L26)、
[子执行](../../tests/m34/m34_subagent_test.cpp#L159)、旧确认（`0cb17c0:tests/m40/managed_tools_test.cpp:584`）。这些不是新版端到端验证。

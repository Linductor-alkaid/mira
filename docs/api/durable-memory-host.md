# 持久记忆宿主接入

> 状态：Active
> 更新日期：2026-12-11
> 关联：[存储研究](../design/memory-storage-reference-study.md)、
> [记忆代理 API](memory-agent.md)、[存储维护计划](../plans/maintenance-2026-11-memory-storage.md)

## 数据分别存在哪里

Mira 不会因为宿主保存了聊天事件就自动启用长期记忆。需要显式装配以下 owner：

| 能力 | 实现与宿主责任 |
| --- | --- |
| 事件事实源 | `FileEventStore(data_root / "events")`，文件是 `events/events.log`；先持久事件，再推进投影 |
| 长期记忆 | `SqliteMemoryStore::open(executor, options)`，设置稳定的 `options.path`；通过 consolidation/promotion 写入 |
| 任务恢复 | `SqliteCheckpointStore::open(executor, options)`，独立数据库；从 EventStore 构建 checkpoint |
| 压缩/偏好提案正文 | `FileArtifactStore`；配置给 MemoryAgentService 的 artifact owner，不能只用进程内 store |
| 交互与请求 | `InteractionCoordinator::set_memory_service()`；Gateway `set_context_supplier()`；ConversationLoop 的 history/input seams 见记忆代理 API |

`SqliteMemoryStore::open` 与 `SqliteCheckpointStore::open` 均返回 `Result`。失败应向宿主
返回明确错误；不可悄悄换成 MemoryEventStore/InMemoryContextIndex 后继续宣称持久化。
应用构建需链接 `Mira::core`、`Mira::state_store` 与宿主使用的 kairo 目标。

### 接入普通对话和任务

宿主启动时打开持久事件、记忆、检查点和工件存储。用同一事件库创建 `MemoryAgentService`，配置
持久页面消费所需的 `MemoryAgentConfig::durable_record_pages` 与工件库，在协调器初始化前调用
`set_event_store`、`set_recovery_stores` 和 `set_memory_service`。配置 `ModelGateway` 的长期记忆
供给。已有的工作上下文和会话历史应与之一起供给。配置真实模型处理器时使用现有
`make_model_memory_agent`，保留确定性取证和既有写入校验。

普通消息通过 `InteractionCoordinator::submit_input` 接纳。宿主使用原来的 `ConversationLoop` 或
`AgentLoop` 执行并注册对应的 input sink。循环和协调器写同一个事件库，宿主将答案和真实任务结果
交给协调器结算。已确认输入触发 Recall，已结算事件触发 Record。Recall 完成后，在后续获准模型
请求上核对记忆候选和准入回执。默认自动 Record 写原 Session scope，跨 Session 的偏好通过有出处的
偏好意图路径写到 User scope。需要后台推进跨重启消费时，装配下述恢复宿主。

仓内的 CLI 与离线验收程序在单次串行 Loop 期间收集有界回执，Loop 返回后通过同一工作的授权
和上下文登记。CLI 在登记前按原归属处理它供给的社交和技能记忆。
[回执接线示例](../../examples/memory_use_handoff.hpp) ·
[DEC-209](../decisions/DEC-209-authorized-memory-use-recording.md)

保留数据根目录和稳定主体，正常关闭并重启一次。对同一获准 Session 验证自动记录的结果，对新
Session 验证当前 User 偏好。使用宿主独立入口完成擦除并检查回执，再发起模型请求验证可见性。
具体接口见[协调层生命周期](interaction-coordinator.md#m30-memory-lifecycle)，真实宿主取证要求见
[M30 现场验收](../plans/m30-memory-acceptance.md#production-memory-lifecycle)。

### 接入宿主自有对话循环

使用宿主自己的对话 driver 时，在宿主接纳成功终态后调用
`append_answered_conversation(events, runtime, settlement, context)`。由宿主授权并提供原 Session、
Task 和 epoch，结算事件 ID 需稳定。调用成功返回可跨进程恢复的回执。用相同的 Session、Task、
epoch 及已结算工作绑定提交 Memory Agent Record，写入获准的 Session scope。普通和工具对话
都可使用此入口。已经由 `ConversationLoop` 向同一事件库提交 `ConversationSettled` 的工作直接
消费该事件，每次结算只登记一次。事件只包含归属和成功结果，宿主会话库继续保存发言正文。

下一轮输入接纳后，宿主在当前授权范围内执行 Recall，再把候选和 `memory_candidates` 一起交给
Gateway 的上下文供给。工具对话可用 `is_builtin_conversation_request` 识别有限和 Continuous
内置请求。宿主仍需核对所属任务、会话和当前取消状态。实际使用以 Gateway 的 `MemoryUseReceipt`
为准。关闭宿主时先停止输入并回收对话 driver，再关闭记忆 owner 与其存储，最后关闭 Executor。
见 [DEC-264](../decisions/DEC-264-admit-host-conversation-settlements.md)。

### 删除宿主会话的记忆

在独立的产品删除入口核对当前会话的授权，等待已接纳的对话及其结算写入结束。绑定带有精确
`mira.memory.manage` 授权的管理工作，调用 `MemoryAgentService::forget_scope`，消费联合完成
回执。使用同一操作 ID 续办该次擦除。产品会话仍需继续使用时，在擦除完成后用
`append_conversation_memory_reset` 持久记录新的记忆 Session ID。宿主按产品会话串行处理重置
和输入准入。

每次 Recall 与 Record 前用 `conversation_memory_session` 解析当前的记忆 Session。首次使用
产品 Session ID。重置后的新输入使用新 ID，已擦除的旧范围保留原有屏障。停止使用已退役的结算
和来源，产品会话自己的历史由宿主清理。`session.delete` 成功回执需要两边都完成。
见 [DEC-265](../decisions/DEC-265-reset-external-dialog-memory-sessions.md)。

### 运行命令行记忆宿主

`mira_memory_chat` 可使用 OpenAI-compatible Chat Completions 模型验证上述对话链路。
普通文本与带消息 ID 的输入共用受管文本收发和主动履约入口，详见[受管文本收发](managed-conversation.md#运行-cli-参考宿主)。
使用 `MIRA_WITH_MBEDTLS=ON` 构建该目标，为一个本地用户创建独占目录并配置模型。

```sh
cmake --build build/debug --target mira_memory_chat
mkdir -m 700 "$PWD/memory-chat-data"
# 从宿主凭据配置注入 MIRA_MEMORY_API_KEY，另设置下列非机密配置。
MIRA_MEMORY_ENDPOINT_ORIGIN='https://your-model-endpoint' \
MIRA_MEMORY_MODEL='your-model' \
MIRA_MEMORY_CA_FILE='/etc/ssl/certs/ca-certificates.crt' \
  build/debug/mira_memory_chat "$PWD/memory-chat-data"
```

将 `MIRA_MEMORY_CONTEXT_TOKENS` 和 `MIRA_MEMORY_MAX_OUTPUT_TOKENS` 配置为服务实际支持的正整数。
未配置时沿用 ModelProfile 的 128000 和 16384。示例没有自动探测远端窗口或精确分词器，
默认按每字节一个 token 保守估算。每次请求按实际申请的输出量预留，并计入工具和提示成本。
普通输入和 `--message-ids` 共享[受管对话上下文策略](managed-conversation.md#上下文与连续性)。
单条纯文本超窗时先逐段阅读，再带着笔记、历史和工具回答。笔记可能遗漏细节，完整原文留在事件库中。
阅读消耗同一任务的时间和请求预算。中断或预算不足时明确失败。

`agent-id` 保存当前目录的稳定投递身份，`principal` 标识当前交谈对象及宿主。新目录独立生成两者。
旧目录升级时应先以原主体打开一次，首次迁移沿用原用户 UUID 以识别已投递消息。备份和恢复时
保留这两个文件。`agent-persona.json` 仍提供独立的人格配置。更换交谈对象不会重写 `agent-id`。

`MIRA_MEMORY_API_PREFIX` 默认为 `/v1`。回环兼容服务可用 `http://127.0.0.1:<port>` 和
占位 key `local`。只有一个进程应使用同一数据目录。目录保存身份、当前会话、事件、工件、
检查点、会话索引和长期记忆。每个非空输入行在当前会话创建新 Task。结束输入后以同一目录
再次启动，即可从该会话已索引的片段续聊。Mira 保留最多三个近期片段，同时用当前问题在该会话内
检索一个相关历史片段，未命中时用第四个近期片段补足。片段按资产 ID 去重，合计受同一检索预算
限制，Gateway 按原始发言顺序和角色插入当前消息之前。启动时加 `--new-session` 切换到新会话。
从旧版示例升级时，首次运行会建立当前会话。旧 User 偏好可以通过原键擦除。

模型请求包含当前时分和 UTC 偏移。CLI 默认使用 UTC，设置 `MIRA_MEMORY_TIME_OFFSET_MINUTES=480`
可使用 UTC+08:00。同一小时内的历史消息和有时间属性的记忆采用五分钟粒度的相对时间。
更早的消息逐级补充时分、日、月和年。距当前不足五分钟的条目省略标注，同一组只在最新条目上标注。

对话启动时，宿主从独占目录加载已有的 `agent-persona.json`。例如，以下文件提供版本 1 的
初始配置。同一个 Mira 实例在更新配置时沿用 `agent_id` 并使用新的版本号。

```json
{
  "agent_id": "112233445566778899aabbccddeeff00",
  "version": 1,
  "instructions": "Your name is Mira Cedar."
}
```

有配置时，Gateway 通过当前 Task、Session 和 epoch 绑定读取该版本，在模型请求中组装为
独立的 System 项。空目录沿用默认会话提示。无效配置会在发送任何模型请求前报错。文件
在下一次启动时重读，`--new-session` 可用同一人格开始新的会话。Mira 自主形成人格并持久化
自我修订的路径由 M37-02/04 交付。参见[人格准入决策](../decisions/DEC-120-agent-persona-admission.md)。

配置支持函数工具调用的模型。输入 `我更喜欢用中文交流。` 时，Mira 从当前输入准备偏好证据，
模型可以选择调用 `retain_preference`。工具只接受空参数，选中的证据在本轮成功答复后提交。
输入 `请纠正偏好：answer.language=英文` 可提供纠正证据，是否替换也由模型决定。
如果普通对话的当前输入未匹配固定句式，Mira 可调用 `retain_social_preference` 选择交流语言或
回答风格，并引用发言原文。Mira 核对引文来自最新发言，在成功答复后按受信入口账号存入社交画像。
固定句式的记录标记为自述，模型解读的记录标记为未验证推断。Mira 为已注入轮次的普通消息自动登记
发言者。标准错误中的 `social-message` 提供源事件 ID 和稳定发言对象 ID。目录保存事件位置和摘要，
画像证据复用原始 `UserMessageInjected` 事件。
使用 `--new-session` 重启后发送普通问题，Mira 从同一发言者的精确字段查询结果中选取最新记录，
经 Gateway 进入可选上下文。
是否参考由 Mira 根据当轮交互决定。

自动生成的 Episode 留在来源 Session。终答在标准输出。标准错误中的 `decision=agent` 标记
Mira 选中的偏好写入，`memory-use` 列出实际准入的记录和版本，`conversation-index` 和
`memory-record` 分别报告会话索引水位和写入计数。对当前任务召回的 User 和 Session 记录，Mira
在入账后、任务结算前经协调层读取精确版本。`memory-value` 报告持久使用次数，有确认值时也报告
`confirmed-importance`。受控提供的社交画像和技能继续由各自的范围入账。
见 [DEC-261](../decisions/DEC-261-run-persistent-memory-chat.md)、
[DEC-262](../decisions/DEC-262-reopen-owned-conversation-sessions.md) 和
[DEC-267](../decisions/DEC-267-admit-host-dialog-preference-evidence.md)。

在同一独占目录执行以下命令可擦除当前发言者的交流语言画像，以及该键的既有 User 记录。
命令使用本地宿主归属和当前授权，
可在无模型配置时运行。

```sh
build/debug/mira_memory_chat "$PWD/memory-chat-data" --forget-preference answer.language
```

`social-preference-erasure` 逐条报告该字段断言的记录 ID 和状态。`preference-erasure` 报告既有
User 事务的结果，无记录时显示 `status=not-found`。用 `--new-session` 再次发问可验证长期召回。
历史对话和来源事件按各自的保留契约处理。对话中的自然语言遗忘表达仍由
Mira 处理。见 [独立数据擦除契约](memory-agent.md#宿主数据擦除与结算状态)。

### 擦除当前会话的记忆

在同一独占目录执行整会话记忆擦除。操作者保留标准输出里的 `session` 和 `operation`。
进程重启后可用同一对 ID 续办已登记的操作或重取完成回执。当前会话选择仅影响首次提交。
这两种调用均可在无模型配置时运行。

```sh
build/debug/mira_memory_chat "$PWD/memory-chat-data" --forget-session-memory
build/debug/mira_memory_chat "$PWD/memory-chat-data" --forget-session-memory SESSION OPERATION
```

回执报告当前 Session 记忆记录和版本的删除计数，以及会话索引是否已擦除。
会话索引保留旧来源屏障，原始事件日志仍按自身保留策略管理。完成后用 `--new-session`
启动另一会话继续对话。原 Session 范围保持封锁，DEC-156 的同范围新世代由 M30-09 交付。

### 委托的状态与决定

`goal_commitment_recording.hpp` 的 `delegation_snapshot(store, agent, owner)` 读取该个体在同一目标库中
的决定版本和当前委托方的待办数量。授权器须允许两个集合的 `List` 和以个体 ID 为对象的
`ReadDelegationState`。不要向交谈者显示内部版本。`settle_follow_up_decision` 另需
`SettleDelegation`、原会话的当前授权以及接受时目标或计划的 `Create`。调用方确认送达后
传入收件 Operation ID、结算事件和基于快照的 `FollowUpDecision`。`DelegationReceipt` 给出
决定、来源、版本和可选的义务键。重放相同证据只返回原决定，不能凭回执重派执行。
即使决定版本与总数不变，待办修订、替换和周期下次触发时间变化也会使旧快照失效。
对话可见当前委托方的负荷总数，明细仍受上下文预算约束。内部 `workload_digest` 不进入提示。

### 保存并召回对话承诺

默认对话用 `decide_follow_up` 对未来的文本跟进作出决定。`choice` 取 `accept`、`decline` 或
`counter`，`quote` 必须在交付的完整终答中唯一出现。接受时 `after_seconds` 为首次等待秒数，
从终答事件计时，`interval_seconds` 为零表示一次性，正数表示固定周期。拒绝或提出其他条件时
两个时间均填零，不创建任务。送达后 Mira 校验来源和状态，`commitment-record` 报告决定或错误。
对带决定的已送达消息，重投会通过 `read_delegation_outcome(store, agent, owner, operation)` 核对
原决定和来源回执（需要 `ReadDelegationState`）。首次与重投的 `ManagedTurnReceipt::delegation`
给出相同的决定、可选义务 ID 和是否为周期计划，不表示任务已履约或可以执行。
缺少决定或无法核对时，`delegation` 为空，`needs_reconciliation` 仍为真。
终端输出 `reconcile` 和交付 ID。该查询不执行补发或代为接纳。
到期派发和恢复时，`ConversationChannel::authorize` 会在后台对原路线再次求值。授权拒绝或异常
阻止新派发，保留已有义务，派发错误由 `close()` 返回。
`ManagedConversation` 在一次性目标的召回、派发和恢复时只读取 `GoalKind::Commitment`，
普通任务仍计入当前委托方的负荷。通用派发器的 `one_shot_kind` 同时约束新工作和恢复扫描，
默认覆盖全部一次性目标。`due`、`due_for_dispatch`、`list` 及 `pending_fulfillments`
可用 `kind` 在分页前筛选，翻页时保留同一筛选条件。
见 [DEC-292](../decisions/DEC-292-versioned-delegation.md)。

在同一私有目录重启并使用 `--new-session`，待处理的一次性承诺和活跃重复计划可作为低优先级上下文
进入新对话。一次性跟进按 ID 读取前八条待办，按当前修订的派发回执区分 `pending`、`prepared`
和 `submitted_unverified`。`recent_fulfillments(owner, kind, limit)` 按履约时间倒序返回已履约目标，
需要 `List` 权限，范围为 1～128 条。对话取最近八条已履约跟进，标为 `fulfilled`，即使没有待办
也可召回。证据事件和原始来源保留在上下文元数据，模型只看到跟进内容、状态和时间。
重复计划按 ID 读取前八条，提供当前定义、周期规则及下一次触发的 Unix 毫秒值。
目标归属按 tenant 和 user 绑定。`--forget-session-memory` 的清理范围为会话记忆和会话索引。
见 [DEC-268](../decisions/DEC-268-record-cli-agent-selected-commitments.md)、
[DEC-271](../decisions/DEC-271-cli-recurring-commitments.md) 和
[DEC-272](../decisions/DEC-272-recall-active-recurring-plans.md)。

### 运行 CLI 到期承诺

普通对话退出后，用相同的模型设置和私有目录启动常驻入口。目录由此进程独占。保持 stdin 开放，
输入任意一行或关闭 stdin 后宿主有序退出。

```bash
build/debug/mira_memory_chat "$PWD/memory-chat-data" --serve-commitments
```

Kairo 每秒安排一次扫描，协调器在当前主体的自主会话下登记到期目标的任务和派发回执。Mira 用配置的
模型和人格评估承诺，可以选择调用 `deliver_follow_up`。可交付的任务限于文本本身即可完成的事项，
例如提醒或计算结果。宿主核对所选内容与已结算终答一致后，向 stdout 输出带 `operation`、`session`、
`task` 和 `message` 的 JSON 行。宿主在输出成功后持久记录交付回执，Runtime 再写入可信完成事件。
扫描消费完成证据，将一次性目标标为 `Fulfilled`，或完成重复计划中该次触发的对账。正常退出后
重新启动，后续触发仍沿原定间隔执行。关闭时 stderr 给出 `submitted`、`started`、`fulfilled`、
`failures`、`continued` 和 `completed-occurrences`。

模型跳过交付时，宿主取消执行任务，一次性目标保留为 `Pending`。`--serve-commitments` 每次启动打开新的
自主会话。前一个进程退出后，派发器可以重新评估此前仍处于模型评估阶段的承诺，成功接手计入
`continued`。已有持久交付回执时，派发器恢复兑现。若进程在进入交付后、回执写入前退出，目标保持
待兑现，派发器保留原任务绑定。见 [DEC-269](../decisions/DEC-269-restart-interrupted-commitment-evaluation.md)。

### 验证真实任务的自动记忆

`--inspect-file PATH` 在当前会话执行一轮只读检查，需要支持函数工具的模型和一行用户输入。
操作者指定普通文件。模型调用 `inspect_file_size` 执行宿主发布的只读 Workflow 技能，工具参数
不包含路径。工具结果及文件观测证据仅包含字节数。缺失文件、无有效观测或任务无法完成时，
命令以失败退出。

```sh
printf '%s\n' 'Call inspect_file_size on the selected file and reply only ACK.' | \
  build/debug/mira_memory_chat "$PWD/memory-chat-data" --inspect-file "$PWD/sample.bin"
printf '%s\n' 'What file size in bytes was previously observed?' | \
  build/debug/mira_memory_chat "$PWD/memory-chat-data"
```

宿主用 `ObservationRecorded` 和 `TaskFactVerified` 保存证据，协调层在结算时触发 Record。
`file-observation` 报告验证事件 ID。后续相关提问通过 Recall 读取仍有效的同会话观测，
`memory-use` 报告实际入模的记录 ID 和版本。示例只在一小时内提供该次历史观测。再用
`--new-session` 可验证会话隔离。详见 [DEC-263](../decisions/DEC-263-record-session-verified-task-observations.md)。

### 验证技能记忆

`--inspect-file` 在发布验证后同步 `Procedure`，并启用技能子 run 的持久结算来源。模型可以在调用
`inspect_file_size` 时设置可选的 `retain_method: true`。工具与任务均成功结算后，宿主基于该子 run
写入一条 `SkillHint`。提示描述已观察到的测量方法，文件路径、正文和观测字节数都不进入技能记录。

重启后选定文件再次执行 `--inspect-file`。宿主在同步当前发布投影之前检索同一工作环境、当前描述符
的已存 `Procedure` 和可用提示，向 Gateway 提供低优先级候选。模型可自主参考这些候选，新的字节数
来自当次工具调用。`file-skill-run` 打印技能 run ID，`skill-memory` 打印提示的写入结果，`memory-use`
报告实际准入的版本。普通对话没有这组技能候选。工作环境由独占目录的 tenant 和 host 标识，技能
记录随环境保存。`--forget-session-memory` 擦除的范围仍为 Session 中的文件观测和对话索引。

### 装配持久记忆恢复宿主

应用链接 `Mira::memory_host` 后，可通过 `durable_memory_recovery_host.hpp` 一起启动结算 Record、
技能提示、世界事实和对话承诺。协调器、WorkflowRuntime、目标库和长期记忆库由宿主初始化。
四条路径使用同一个持久事件库和 Executor。承诺配置提供目标归属、原会话和原任务的当前授权、
分类器及可选的页观察器。来源发现可限于指定的 Runtime，也可将绑定中的 Runtime 留空。

```cpp
auto commitment = GoalCommitmentHostRecoveryConfig{
    .binding = {{}, goal_owner},
    .authorize = authorize_commitment_source,
    .classify = make_model_goal_commitment_classifier(executor, model_config),
};
auto recovery = DurableMemoryRecoveryHost::start(
    executor, coordinator, workflow, *events, *memory_store, skills, *goals,
    {record_config, skill_config, world_config, std::move(commitment)});
if (!recovery)
    return recovery.error();
// At shutdown, the external owner checks close before releasing dependencies.
if (auto closed = recovery.value()->close(); !closed)
    return closed.error();
```

`status().memory` 返回原三路的状态，`status().commitment` 返回承诺扫描的状态。每条路径独立推进。
装配失败会回收已启动的消费者。关闭先尝试排空承诺消费者，再尝试排空其他路径。即使关闭超时，
宿主也须保留依赖并重试，直至全部排空。见 [DEC-246](../decisions/DEC-246-compose-durable-memory-recovery-host.md)。

### 恢复多项世界事实

宿主可在 `DurableMemoryRecoveryConfig::additional_world` 中配置其他世界事实映射。
每项映射提供来源事实键、目标属性、来源授权及写入租约。配置为固定会话或自动发现会话，
可以在同一宿主混用。`status().memory.world` 返回主要映射的状态，
`status().memory.additional_world` 按配置顺序返回其他状态。启动时检查同一游标的覆盖范围
是否重叠。各项映射使用现有持久游标，关闭时按启动顺序的反向排空。
使用 `MemoryRecoveryHost::start` 单独装配时，可通过最后一个参数传入其他映射。
见 [DEC-249](../decisions/DEC-249-recover-multiple-world-fact-mappings.md)。

### 启用到期任务派发

`start_with_dispatch` 为同一宿主启用协调层派发。宿主持有并传入共享的事件库和目标库，将同一事件库
配置给协调器。派发范围取自 `config.commitment.binding.owner`。宿主绑定已打开的自主会话，指定
当前常驻授权的提供器，以及接收任务的启动回调。来源会话与执行会话可分别配置。

```cpp
auto recovery = DurableMemoryRecoveryHost::start_with_dispatch(
    executor, coordinator, workflow, events, *memory_store, skills, goals,
    std::move(recovery_config),
    {.runtime = runtime,
     .session = autonomous_session,
     .authorize = current_dispatch_principal,
     .options = {.start_task = launch_admitted_task}});
```

启动回调在派发回执持久化后收到任务及其世代，负责执行并发布完成证据。`status().dispatch` 提供
派发的扫描、提交、启动、兑现和错误状态。通过 `start` 启动且未装配派发器时该字段为空。派发关闭等待执行中的扫描回调
协作退出，`close(timeout_per_path)` 的超时预算分别适用于每个恢复消费者。宿主的 `close` 依次关闭派发及恢复，
外部 owner 在全部排空后释放依赖。见 [DEC-247](../decisions/DEC-247-dispatch-due-commitments-from-memory-host.md)。

重复计划启用 `dispatch_recurring` 后，可在 `CoordinatedGoalDispatchOptions` 中指定
`start_occurrence(title, receipt, context)`。组合宿主仍需配置 `start_task` 来启动一次性任务。
首次派发和空任务流重新交付均传入启动时的持久回执。宿主可将 `receipt.key` 用于完成证据查询，
其中的计划版本和触发时间也可用于区分同名计划或同一计划的多次触发。省略该回调时沿用
`start_task`。带源核验检查点的续跑使用 `start_occurrence_continuation`。见
[DEC-256](../decisions/DEC-256-deliver-recurring-occurrence-receipts-to-host.md)。

`start_with_dispatch` 也接受 `.options = {.recover_recurring_only = true}`，可在重启后对账已有
重复触发。仅对账时可以省略 `start_task`，并绑定处于人工接管的已打开会话。执行重新交付或
续跑时仍需相应启动回调和自主会话。见[仅恢复已有重复触发](#仅恢复已有重复触发)。

### 装配三条周期恢复路径

宿主可通过 `memory_recovery_host.hpp` 启动结算 Record、技能提示和世界事实的周期恢复。
应用还需链接 `Mira::workflow`。宿主先完成协调器和 WorkflowRuntime 的配置，再传入三类
配置，分别提供当前授权、适用的存储和相应回调。

```cpp
auto recovery = MemoryRecoveryHost::start(executor, coordinator, workflow, *events, *memory_store,
                                         skills, record_config, skill_config, world_config);
if (!recovery)
    return recovery.error();
auto status = recovery.value()->status();
// The external owner drains the three pollers before closing their dependencies.
auto closed = recovery.value()->close();
```

三个消费者各自推进持久进度，`status()` 分别返回各自的扫描和错误。启动中途失败时，已启动
消费者随本次装配回收。`close()` 尝试排空全部消费者，每条路径使用各自的等待时限。关闭失败
后保留依赖，外部宿主再次关闭后再结束 Runtime 与存储。见
[DEC-228](../decisions/DEC-228-host-memory-recovery-composition.md)。

### 有界 SQLite 文件

见 [DEC-116](../decisions/DEC-116-bounded-sqlite-memory-files.md)。

SqliteMemoryStoreOptions.max_storage_bytes 默认为 0（保持旧行为）；设为 1 MiB～1 TiB
开启独占文件接纳，capacity_reserve_bytes 必须小于限额。范围是数据库、WAL、SHM、
rollback journal 四个文件的长度总和，不包含 Artifact/EventStore、目录元数据或块分配。
不能让其他 SQLite 连接/进程修改这些文件；独占冲突明确拒绝。应用不要用自身计数替代
实际存储接纳，也不要自动删除超额旧库来绕过打开失败。

新 mutation 受限额减 reserve 约束，已有幂等重放优先读取原账本；erase/compact/sweep
可使用预留，但不保证一定成功。真实写入前超过限额返回 ResourceExhausted，事务与
mutation-id/WAL 恢复沿既有实现。capacity_snapshot() 在 StoreChannel 上返回逐文件
长度、合计和进程内 peak_admitted_file_bytes；这个峰值含已接纳但底层失败的预留，
不是文件系统物理占用或持久跨重启峰值。未配置容量/已关闭时查询明确拒绝。

先停止生产/排空调用，再 close 并销毁实际 Store，最后关闭外部 Executor。这里只是
M31-13 的元数据首增量，跨层清理、自动归档、价值遗忘、工件共享回收仍按 M31 推进。

### 有界工件目录

给独占的 `FileArtifactStore` 设置 `FileArtifactDirectoryBudget`，可按目录内文件
逻辑长度总和接纳正文、manifest、临时文件和墓碑。常规提交保留
`erase_reserve_bytes`；写墓碑可使用预留。目录原有文件超预算时返回
ResourceExhausted。`directory_capacity()` 返回当前总量和扫描计数，有界盘点拒绝
符号链接和异常目录项。

提交前可保留 `planned_descriptor(writer)`，失败后或重开通过 `inspect_commit`
区分 Missing、Committed、UnindexedObject、Erased。获准重试的相同 writer 可以
为字节一致的未索引对象追加账本记录；异常账本以 DataLoss 暴露。先发布墓碑再删除
正文，重试 erase 可以清理残留正文。预算覆盖逻辑长度，跨存储引用、回收策略和
断电物理持久性仍由 M31 及宿主部署验收。

### 事件日志准入

`FileEventStore(root, max_events, max_log_bytes)` 对独占日志提供可选逻辑字节上限，
0 保留原有配置。写入前同时检查索引条目和完整编码记录的容量。达到上限后读取、
既有 EventId 的幂等重放仍可用。重开时立刻拒绝超过上限的旧日志，保留源文件。
`log_bytes()` 可查询实际文件长度；分段归档和共享引用回收由 M31 跟踪。
对已授权任务取证时，可使用[事件切片](events-recovery.md#有界事件切片)分批读取任务、
事件类型和时间窗口。FileEventStore 重开时从日志重建位置索引。

## 当前主张精确查找

在上层已校验工作和授权的前提下，`SqliteMemoryStore::find_current_claim` 使用准确的
User 或 Session、记录类型和规范化主张键查找当前记录。只在完整检查后报告单条或空结果，
同一键下两个当前 ID 会返回 `VersionConflict`。索引首先限定范围和状态，随后检查主张键。
查找使用绝对单调时钟截止时间，复用擦除屏障和 SQLite worker。面向宿主的协调层入口只返回
目标的 ID 和版本。见 [DEC-183](../decisions/DEC-183-exact-memory-intent-target.md)。

## 存储层逐记录擦除

已核对当前授权的宿主可对 User 或 Session 记录调用 `erase_record`。调用提供稳定操作
ID、精确范围、记录 ID 和先前确认的正版本。SQLite 在登记擦除前核对范围和版本，范围外
与缺失记录返回相同拒绝。版本过时返回 `VersionConflict`。后端通过既有 StoreChannel
执行；宿主从已受管的有限作业消费结果。

```cpp
const MemoryRecordErasureRequest request{operation_id, scope, record_id, expected_version};
const auto receipt = executor.submit_auto([&] { return memory->erase_record(request); }).get();
```

SQLite schema 1.10 持久保存操作身份及状态。`Pending` 封闭该范围的记录读写和保留期清理，
可在重开后使用相同请求续办。`Complete` 返回移除记录、历史版本、全文索引、嵌入和当前
证据工件的计数；再次提交同一操作返回原回执及 `idempotent_replay`。完成的记录 ID 保留
擦除身份。该回执适用于 SQLite 和其已绑定工件，交互层的缓存、提案正文、会话索引和源
事件分别由其所有者处理。见 [DEC-181](../decisions/DEC-181-scoped-record-erasure.md)。

### 整范围擦除回执

宿主确认 User 或 Session 范围的当前授权后，可在 Executor 作业中交给 SQLite 整范围擦除。
保存原 `OperationId` 和精确范围，续办时提交同一请求。

```cpp
const MemoryScopeErasureRequest request{operation_id, authorized_scope};
const auto receipt = executor.submit_auto([&] { return memory->erase_scope(request); }).get();
```

SQLite schema 1.14 持久登记 `Pending` 后执行擦除。待完成时，同一范围的读取、写入、
索引修改和保留期清理暂停；单条擦除及兼容擦除路径也遵守该屏障。数据库删除与 `Complete`
计数在同一事务发布。工件所有者须确认当前证据工件已清除。同一操作重投返回原回执，
同 ID 失配范围或擦除类型时返回拒绝。`idempotent_replay` 表示返回已结算的结果。

需要当前证据工件清理时，宿主负责绑定有相应权限的工件所有者，并按该所有者的契约处理
共享引用。会话索引、摘要和偏好提案正文可随[协调层整范围遗忘](memory-agent.md#显式忘掉一个范围)
结算。原始事件的保留由事件所有者管理。见 [DEC-190](../decisions/DEC-190-durable-scope-erasure-receipts.md)。

## 持久会话片段索引

将 `SqliteConversationIndex` 接到宿主的授权会话和现有 Executor。使用独占 SQLite
数据库文件。宿主选定已授权 Session 和 Tenant，消费有限重建任务的 future，再按精确
Session 和其配对的 Session scope 走 IContextRetriever。重建要求支持
`read_slice` 的事件源并固定本轮来源上界。`rebuild` 从已发布水位续建，`max_source_events`
和 `max_source_bytes` 约束本轮新增来源。超过预算时返回 `ResourceExhausted` 并保留已发布
快照。积压可以反复用 `advance` 追平，直到结果的 `through` 等于 `snapshot_through`。
单个事件超过整轮字节预算时还需调整预算。`capacity_warning` 可接收每次打开后首次容量
拒绝的诊断。续建固定既有会话的分段选项，并在一个事务发布片段和水位。并发推进或
擦除会拒绝失效的批次。SQLite 已接纳的写入可能在等待超时后完成，再次调用会核对
已发布水位。

```cpp
auto built = executor.submit_auto([&] {
    return conversation_index->rebuild(principal.tenant_id, session, *events, task_context);
}).get();
// 确认 built 成功，随后从已授权会话构造查询。
ContextQuery query;
query.session = session;
query.scopes = {memory_session_scope(principal, session)};
query.text = "project update";
auto recalled = conversation_index->retrieve(query, RetrievalBudget{});
```

召回包含原生角色、来源事件和片段水位。全文与 `exact_terms` 使用用户发言和
`AssistantSpeech` 文本作为可检索正文。工具参数和结算仍随来源片段留存。纯工具发声的
通道可将真实发言以 `AssistantSpeech` 文本入事件源。

查询按确定性分词提取词和相邻双字，单字查询使用单字。查询单元逐个加引号并以 OR
匹配。片段按 bm25 相关度排序，同分按来源序号倒序和 ID。无文本时按最近序号和 ID
排序。超过 128 个单元时标记 `degraded` 并在 `note` 说明。`lexical_matches` 列出
FTS5 命中的单元，`lexical_bm25` 提供未转换的 rank。`lexical_score` 仍可由
`m / (1 + m)` 复算，其中 `m = max(0, -lexical_bm25)`。
所有声明的 `exact_terms` 均须命中。角色转换及最终准入使用 `context_items_from_candidate`
和 Gateway。重建触发、授权复核与候选发布由宿主管理。

将同一个索引赋给 `MemoryAgentConfig::conversation_index`，先初始化 MemoryAgent
重放持久擦除意图，再对外开放索引。会话擦除会持久封闭索引 scope，旧日志重建被拒。
索引擦除失败时当前实例封闭读取与重建。宿主处理失败原因，关闭服务和索引，重开后
重放擦除意图。原始事件、备份与磁盘回收由各自生命周期管理。
schema 1.3 打开旧文件时恢复已投影条目数。1.0 和 1.1 文件同时从历史片段重建派生正文和
全文索引。水位与擦除屏障继续有效。旧片段依据既有工具调用行边界恢复发言。
[DEC-122](../decisions/DEC-122-durable-conversation-index.md)
[DEC-147](../decisions/DEC-147-lexical-segmentation-and-query-composition.md)
[DEC-171](../decisions/DEC-171-conversation-speech-search.md)
[DEC-172](../decisions/DEC-172-incremental-conversation-index.md)

## 社交对象目录

`SqliteSocialDirectory` 保存宿主核准的对象身份和别名。数据库由宿主独占并在
Executor 关闭前排空。调用前从当前授权绑定确定租户和社交环境。对象键包含
完整环境键及稳定内部 ID。宿主把认证来源账号转换为不透明 ID，目录在环境内持久解析。

```cpp
const SocialEnvironmentKey environment{principal.tenant_id, authorized_environment_id};
const SocialObjectKey object{environment, internal_object_id};
auto saved = directory->activate(object, SocialObjectIdentity{3, {"陈工", "Alicia Chen"}});
auto resolved = directory->resolve(environment, "陈工");
// 检查 saved 和 resolved，Ambiguous 时交宿主澄清。
```

别名每项上限 256 字节，每个对象最多 16 项。索引折叠 ASCII 大小写与空白，
非 ASCII 字符保留。完整对象版本和别名同事务更新，旧版本拒绝，同版本重放要求
别名内容一致。同名结果包含完整对象键和读取时的版本。即使只返回一条，也可能
标为 Ambiguous 和 truncated。宿主延后使用候选时重新核对授权和当前版本。

`erase_object` 清理别名并持久封闭该对象；`erase_environment` 清理整个社交环境
并封闭重建。目录的对象及环境配额计入保留的擦除屏障。擦除失败会封闭当前实例。
宿主处理原因并关闭实例。与记忆库配对时，重开自动恢复已提交的意图。独立目录的宿主
可按原目标重试擦除。
见 [DEC-123](../decisions/DEC-123-social-identity-directory.md)。

### 按来源账号定位交谈对象

已持久化消息到达时，宿主从已认证的信封读取来源命名空间和稳定账号 ID。命名空间
使用 1 到 64 个 ASCII 小写字母、数字、点、短横线或下划线。每个来源的账号 ID 由宿主
经过稳定映射后作为非空 `Id128` 传入，账号显示名仍使用别名入口。

```cpp
const SocialAccountKey sender{message_source, opaque_sender_id};
auto participant = directory->observe_account(environment, sender, committed_message_id);
auto exact = directory->resolve_account(environment, sender);
auto team = directory->recall_account_attribute(environment, sender, "team");
```

首次观察原子创建内部对象和账号索引，重复接纳返回原绑定和首个来源事件。宿主已有
可靠绑定证据时，可将同环境内的对象作为 `observe_account` 的第四个参数，将新账号
绑定到该对象。已有其他绑定时返回 `AlreadyExists`。读取画像字段需要配对的记忆库，
按当前账号解析出的精确对象 scope 查询。返回前复核对象和绑定来源，分别取一致的画像
快照和最新目录版本。读期间仅更新别名时仍可返回画像。对象或绑定来源变化需要重读。

账号容量 `max_accounts` 默认为 16384，包含被擦除对象留下的账号屏障。对象擦除清除
其绑定和事件引用，旧消息重试被拒。擦除环境清除该环境全部账号索引，重放由环境屏障
拦截。消息网关负责来源验证与授权，自动身份推断与已建对象归并属于 M30-36。
见 [DEC-140](../decisions/DEC-140-source-account-identity.md)。

### 索引社交消息证据

宿主在入站消息事件持久化后，从认证信封取得环境、会话和发送账号，用事件回执构造
`SocialMessageLocator`。在 Executor 管理的有限任务中调用 `index_message` 并消费结果。
目录从指定 EventStore 的精确位置核对会话、序号、事件 ID 和摘要，再原子提交账号接纳
和发言证据。对象、来源账号摘要、事件位置和内容完整性摘要均可用于后续引用。

```cpp
const SocialMessageLocator message{authorized_session, committed.session_sequence,
                                   committed.event_id};
auto indexed = executor.submit_auto([&] {
    return directory->index_message(environment, sender, message, *events);
}).get();
auto page = directory->read_message_evidence(environment, authorized_session, 0,
                                             committed.session_sequence, 16);
```

读证据按 `(after, through]` 的会话序号顺序返回，`has_more` 为真时可以用最后一条
证据的序号继续。历史消息补录时重查相应区间。重放要使用相同来源账号和已保存事件。
事件内容、账号或会话位置发生冲突时返回 `AlreadyExists`。会话授权与来源认证由宿主
决定。消息正文保留在原 EventStore 中，证据索引只引用位置和摘要。社交提取支持原文事件
`mira.social.message.received.v1` 及对话的 `UserMessageInjected`，后者按会话投影读取正文。

`max_messages` 默认 65536，含擦除屏障。对象擦除会清理发言证据并阻止已擦除事件重新
归因。环境擦除清理全部相关索引，由环境屏障拦截旧事件。见
[DEC-142](../decisions/DEC-142-social-message-evidence.md)。

### 解析当前发言者和引用对象

宿主按已授权会话调用 `resolve_message_participants`，并传入该消息的结构化提及、引用
位置和正文提取出的别名。结果中的 `speaker` 对应当前消息。`mentions` 与输入顺序一致，
每次最多 16 条。

```cpp
const std::vector<SocialMentionReference> mentions{
    authenticated_tagged_account, earlier_message, std::string{"陈工"}};
auto participants = directory->resolve_message_participants(environment, message, mentions);
```

显式提及返回 `SocialAccountBinding`，引用更早的已索引消息返回 `SocialMessageEvidence`。
两种身份均保留已记录的证据，缺失或已擦除的引用返回 `std::monostate`。引用必须在同一
会话中，且序号早于当前消息。文本别名返回 `SocialAliasResult`，即使只有一个候选，
结果类型也保留别名来源。同名候选被截断时仍返回 `Ambiguous`。见
[DEC-143](../decisions/DEC-143-social-message-references.md)。

### 自动提取正文中的对象引用

入站适配器可在完成 `index_message` 后调用 `infer_social_message_mentions`。
`kSocialMessageTextEvent` 标识正文为纯文本的事件。传入本次消息的 `OperationContext`
和授权环境后，入口先从当前正文匹配环境内的已知别名。传入 `nullptr` 可直接只查正文。
配置获准的模型时，模型可结合前六个事件位置中已索引的同会话消息补充引用。独立的 `kSocialMessageTextEvent`
适配器限制每条正文最多 4096 字节。受管对话用 `UserMessageInjected` 回查原始发言，工具可用性
不受此限制。推断复用同一取消请求和截止时间。

```cpp
auto inferred = executor.submit_auto([&] {
    return infer_social_message_mentions(*directory, *events, *provider, environment,
                                         message, operation);
}).get();
```

每个候选保留原文、可选的前序发言位置和目录解析结果。同名返回歧义及候选。
`claims.rows` 按原始行号记录模型候选是否被采纳、丢弃或未解析。`rejected` 保留抽取
校验的拒因，`claims.truncated_rows` 统计超过前八行的模型条目，`truncated` 也涵盖
正文扫描或合并后的候选容量。模型响应格式错误、服务
不可用或缺所需能力时，有效别名可随 `model_error` 一起返回。未获准的会话、取消和
来源失效仍返回错误。模型请求关闭工具、存储和上传。宿主也可对准备好的文本调用
`extract_social_mentions_with_report`。[DEC-175](../decisions/DEC-175-literal-social-mentions.md)

## 社交画像字段

宿主查验当前租户和环境授权，从目录读取对象并确认歧义，再将已核准的来源事件转换为
`SocialAttribute`。字段键由 1～48 个 ASCII 小写字母、数字、下划线或连字符组成，
首字符为字母。值为非空 UTF-8 文本，上限 2048 字节。自述、用户确认和推断分别对应
`Observed`、`HumanConfirmed` 和 `Unverified`。断言按 `Sensitive` 保存。

```cpp
auto assertion = make_social_attribute(
    object, {"team", SocialAttributeSource::SelfReported}, verified_event_value,
    source_event, ValidityInterval{valid_from, valid_until}, recorded_at);
// 检查 assertion 后，在 Executor 管理的有限任务内提交，消费任务结果。
MemoryCandidate candidate;
candidate.proposed = assertion.value();
candidate.evidence = candidate.proposed.provenance;
auto report = MemoryConsolidator{}.consolidate_candidates(
    memory, {candidate}, candidate.proposed.scope, Timestamp::now());
// 检查报告中的处置。宿主再次确认授权与目录状态后读取。
MemoryQuery query;
query.scopes = {candidate.proposed.scope};
query.social_attribute_field = "team";
auto matching = memory.query(query);
```

同一来源事件的相同断言可重试，内容或区间发生变化时需使用新的来源事件。查询默认
取当前已记录且有效的断言，可用 `as_of_recorded` 与 `as_of_valid` 分别选择记忆知道的
时点和事实生效的时点。有效区间左闭右开。`Tombstone` 停用后，只有停用前的知悉时间
能查到历史断言。此类型无默认保留期限，宿主可设置 `expires_at`。物理擦除同时清空历史。

宿主负责同步授权撤销、目录状态和访问，通用 MemoryAgent 工作绑定拒绝画像 scope。
画像擦除接入下述配对目录。见 [DEC-124](../decisions/DEC-124-social-attribute-assertions.md)。

### 从已索引消息推断并记录画像字段

宿主可用 `extract_social_preference` 从当轮正文取得交流语言或回答风格的原文值。选择保留后，
受信宿主以 `record_self_reported_message_attributes` 提交带精确原文摘录的发言者自述。
自然表达由 Mira 自行选择字段及引文。`ground_social_preference` 只接受 `preferred_language`
和 `preferred_reply_style`，要求引文来自当前正文，且非空白、至多 256 字节。受管轮次在持久的完整正文中核对引文。
宿主在成功结算后用 `record_inferred_message_attributes` 提交选中的引文，保留 `Inferred` 和
`Unverified` 标记。身份绑定来自宿主的受信入口。
对话宿主可通过同一环境和账号的 `recall_account_attribute` 读取字段并提供可选社交上下文。
`SqliteMemoryStore::erase_record` 支持宿主已授权的精确 `SocialObject` 记录和版本。
见 [DEC-267](../decisions/DEC-267-admit-host-dialog-preference-evidence.md)。

入站宿主在 `index_message` 成功后，可通过 `mira/social_attribute_inference.hpp` 传入当前
会话、字段词表和获准的模型。入口在同一受管作业内提取、复核并提交画像候选。

```cpp
const std::vector<SocialAttributeField> fields{
    {"team", "发言者自述所属的团队"},
    {"name", "发言者自己的名字，排除宠物和其他人的名字", {"我叫", "我的名字是"}},
};
auto report = executor.submit_auto([&] {
    return infer_and_record_social_message_attributes(
        *directory, *events, *provider, environment, message, fields, operation);
}).get();
```

目录须与记忆库配对。字段和值来自本次候选，对象和来源由已索引消息确定。字段说明随
模型请求发送，现有只传字段键的调用仍可使用。每个值必须逐字出现在原文中。字段设置了
`value_prefixes` 时，值前必须紧跟其中一个前缀，二者之间允许 ASCII 空白。上例中，
“我养了一只橘猫，它叫胖虎”无法提供 `name` 字段所需的证据。

断言以 `Inferred`、`Unverified` 保存。已有结构化候选也可直接调用
`record_inferred_message_attributes`。模型入口的 `claims.rows` 按模型从零起算的原始行号
报告写入或丢弃及其原因，`claims.truncated_rows` 统计超过前八行的条目。整份输出无法解析、
授权失效和存储失败通过 `Result` 返回。报告保留发言证据和 `ConsolidationReport`。
同一来源和内容可幂等重试，画像擦除或授权作业取消后，迟到结果无法写入。
见 [DEC-159](../decisions/DEC-159-evidenced-social-attribute-recording.md) 和
[DEC-176](../decisions/DEC-176-social-claim-row-results.md)。

## 社交关系断言

宿主在同一租户和社交环境中核对两个对象的当前目录版本、授权和证据。关系有方向，
有序端点不同的断言分别保存。谓词采用与画像字段相同的 ASCII 标识符规则。

```cpp
const SocialRelationshipKey pair{from, to};
auto assertion = make_social_relationship(
    pair, {"mentors", SocialAttributeSource::UserConfirmed}, approved_statement,
    source_event, ValidityInterval{valid_from, valid_until}, recorded_at);
// 检查 assertion 后沿画像字段的宿主 consolidation 管线提交。
auto scope = social_relationship_scope(pair);
// 检查 scope，复核两个端点的权限和目录状态后查询。
MemoryQuery query;
query.scopes = {scope.value()};
query.social_relationship_predicate = "mentors";
query.as_of_valid = valid_at;
auto matching = memory.query(query);
```

关系保留各自证据，支持相同断言重试、按记录时点和有效时点查询以及停用。
按任一个对象的 `SocialObject` scope 擦除会清理它作为起点或终点的关系及历史。
若擦除仍处于 `Pending`，两端关系查询、记录 ID 读取和关系写入均要通过端点的擦除检查。
宿主排空在途操作，查询返回后再次确认两个端点可发布。
见 [DEC-125](../decisions/DEC-125-social-relationship-assertions.md)。

Linux CLI 另接入 [DEC-273](../decisions/DEC-273-cli-social-relationship-memory.md) 的
普通对话链路。Mira 通过工具选择一条带原文的关系报告。CLI 从已索引发言获取来源与时间，
核对两端后用现有关系记录和合并 API 保存。报告的状态随引用正文一同保存在记忆记录中。
[DEC-274](../decisions/DEC-274-on-demand-social-memory-in-cli.md) 接通按需召回。CLI 在 Mira 调用
`recall_social_relationship` 时按对象对和谓词查询最近报告，调用 `recall_social_preference` 时按当前
发言者和字段查询。两种工具的命中结果进入本轮后续 Gateway 请求的候选，实际入模时生成使用回执。

[DEC-275](../decisions/DEC-275-social-relationship-neighbor-recall.md) 增加单对象查询。宿主核对
对象及其邻接读取权限后，使用一个 `social_object_scope`、一个 `social_relationship_predicate` 和
`social_relationship_direction` 查询当前记录。`Outgoing` 以该对象为起点，`Incoming` 以该对象为终点，
`Either` 查询两侧。SQLite 在同租户和社交环境内按记录时间倒序，返回每个有向对象对最近的一条可见
报告，并检查两个端点的擦除屏障。查询支持计数和令牌预算，历史时点查询仍使用精确对象对。

CLI 的 `recall_social_neighbors` 与 `recall_social_relationship` 共享每轮一次的查询额度。单对象查询
最多返回四条报告作为候选。对导师关系，`incoming` 找导师，`outgoing` 找学员。对称关系查询两侧。
缺少可用目录身份的另一端不进入上下文。

[DEC-276](../decisions/DEC-276-cli-social-relationship-coreference.md) 接通跨轮指代。Mira 可以根据
本会话的前文选定查询对象。写入关系时，`retain_social_relationship` 接受 `from_prior_name`、
`to_prior_name` 和 `prior_quote`，分别指明早期姓名和引用的原文。宿主从当轮会话历史中定位该用户
发言，按已索引的发言者和事件摘要复核。关系记录依次引用本轮报告和前序发言。未使用前序发言时，
三个字段均传空字符串。

[DEC-277](../decisions/DEC-277-cli-shared-mentor-evidence.md) 接通 `recall_shared_mentors`。Mira 提供
两名学员，CLI 查询各自的入向 `mentors` 关系，按导师对象标识匹配最新报告。两条最新报告均为持续时，
同一位导师的两条记录合成一个 Gateway 候选，准入时记录两条实际版本。查询范围有限，未找到支持的
关系时返回 `insufficient_evidence`。推断结果随本轮退出。

[DEC-278](../decisions/DEC-278-cli-social-relationship-reporters.md) 接通多个发言来源。操作者可为本次
`mira_memory_chat` 进程设置 `MIRA_MEMORY_SPEAKER`。来源名最多 32 个字符，允许小写 ASCII 字母、数字、
下划线和连字符，缺省为 `local`。这适用于同一私有目录中的本地发言者切换，账号归属由本地操作者提供。

CLI 按发言来源绑定画像和发言归因，并为关系记录加上 `reported-by:` 标签。SQLite 当前关系查询可设置
`MemoryQuery::social_relationship_latest_by_reporter`，按有向对象对和来源各取最新报告。旧报告归入
`local`。同一关系的不同说法成组供 Gateway 准入，模型看到 `reported_by` 和各自的状态。共同导师推断
在支持关系有结束报告时返回证据不足。

[DEC-279](../decisions/DEC-279-cli-social-relationship-effective-dates.md) 接通关系状态的生效日期。
`retain_social_relationship` 使用 `effective_on`，`recall_social_relationship` 使用 `as_of`。
空字符串分别表示无明确生效日和查询当前状态。
两者接收 `YYYY-MM-DD`，按 `MIRA_MEMORY_TIME_OFFSET_MINUTES` 换算为当地零点。CLI 仅回看截至
今天的日期。保留工具每次选择
一条关系状态报告，引用支持该状态和日期的原文。`valid_from` 记录关系状态何时生效，`recorded_at`
始终取发言事件时间。无明确日期时二者相同。

精确对象对查询可同时设置 `as_of_valid` 和 `social_relationship_latest_by_reporter`。SQLite 使用当前
已知、可读取的版本，按生效时间筛选，再为每个来源选最新报告。空 `as_of` 使用当前时间。邻接和
共同导师查询沿用当前视图。CLI 记忆时间标签采用紧凑格式，标示所报告状态的生效时间。

### 外部普通对话的发言来源

[DEC-280](../decisions/DEC-280-external-dialog-speaker-evidence.md) 提供
`SqliteSocialDirectory::index_received_message`。适配器在已经授权的 Kairo 对话任务中传入当前记忆
Session、Task、入口认证账号、消息事件 ID 和原文。正文大小上限为 `kMaxSocialMessageTextBytes`。
接口先持久写入 `mira.social.message.received.v1`，再按该事件的完整性摘要归因。返回的 `message`
定位可交给现有画像或关系候选 API。复用原始事件时，已有 Mira `UserMessageInjected` 证据的宿主
使用 `index_message`。

发言归因独立于模型记忆选择。相同入口账号在同一环境内沿用对象 ID，不同账号的同一性由宿主的
可信绑定提供。宿主必须确保入站账号和作用域由已授权的入口确定。只在收到归因回执后使用该证据
提交社交主张。

### 对话宿主的关系工具

链接 `Mira::state_store` 并包含 `mira/dialog_relationships.hpp`。`DialogRelationships` 绑定目录、
记忆存储、授权关系图、发言者账号、Mira 的账号、报告者标签、日期偏移。存量宿主可显式传入同租户的
归因环境，以保留现有图与消息索引。嵌入宿主负责按账号与会话授权，并在已有 Executor 任务中调用。

- 用 `select_dialog_relationship` 生成 `retain_social_relationship` 注册。它暂存一条有引文的选择。
  成功结算时调用 `retain`，并传入 `SocialMessageEvidence`、事件库和当前记忆 Session 的操作上下文。
  同一来源文件支持普通入站文本事件与 CLI 的用户消息事件。
- 用 `recall_tool` 生成精确对象对查询。可选的 `neighbor_tool` 和 `shared_mentors_tool` 沿用同一轮
  的查询标志。宿主只在本轮模型调用工具后，把新增的候选和记录版本提供给 Gateway。保持注册所引用
  的选中状态、会话摘录和快照存活到该轮结束。

宿主接线与验证证据见 [DEC-281](../decisions/DEC-281-shared-dialog-relationship-memory.md) 和
[Mirage 普通对话关系记忆](../plans/m30-memory-acceptance.md#mirage-dialog-relationship-memory)。

### 从已索引消息推断有向关系

入站宿主可在配对目录中索引消息后，从 `mira/social_relationship_inference.hpp` 调用
`infer_and_record_social_message_relationships`。谓词词表由宿主给出，模型提取另一端
在原文中的指称、证据摘录和关系方向。宿主已有结构化候选时，也可直接调用目录的
`record_inferred_message_relationships`。

```cpp
const std::vector<std::string> predicates{"mentors"};
auto report = executor.submit_auto([&] {
    return infer_and_record_social_message_relationships(
        *directory, *events, *provider, environment, message, predicates, operation);
}).get();
```

当前发言者与目录核准的另一端共同确定有序端点。另一端可以是唯一别名，也可以是同一
授权会话中更早的一条已索引消息的发言者。自动提取读取当前消息及前六个事件位置中已索引的
文本。宿主直接提交前序引用时，在候选的 `prior_message` 中给出消息定位。

`participants` 依通过提取校验的候选顺序保留发言者和另一端解析结果。模型入口的
`claims.rows` 按模型从零起算的原始行号报告写入、丢弃或未解析及其原因，
`claims.truncated_rows` 统计超过前八行的条目。`unresolved` 使用相同行号标出缺失、歧义及
自环。直接提交结构化候选的入口使用宿主候选行号。已写入断言保持 `Inferred`、`Unverified`。
使用前序发言时，`provenance` 依次保留当前主张事件和前序发言事件。旧单证据断言仍可读取。
同一证据可幂等重试，目录变化或擦除使提交前的旧结果失效。
见 [DEC-160](../decisions/DEC-160-evidenced-social-relationship-recording.md)、
[DEC-161](../decisions/DEC-161-social-relationship-reference-evidence.md) 和
[DEC-176](../decisions/DEC-176-social-claim-row-results.md)。

## 社交记忆擦除恢复

先打开可写的 `SqliteMemoryStore`，再将同一实例传给社交目录。只有配对目录成功打开后，
宿主才对外提供相关读写。原始记忆接口由宿主在当前授权和目录版本内调用。

```cpp
auto opened_memory = SqliteMemoryStore::open(executor, memory_options, artifact_store);
// 检查 opened_memory 后，由宿主持有同一个记忆库实例。
std::shared_ptr<SqliteMemoryStore> memory_store{std::move(opened_memory).value()};
auto opened_directory = SqliteSocialDirectory::open(executor, directory_options, memory_store);
// 检查 opened_directory，并停止和排空擦除范围内的访问。
auto erased = opened_directory.value()->erase_environment(authorized_environment);
```

配对目录在同一事务保存擦除意图、关闭目录身份，随后清理记忆库。对象擦除覆盖该对象
与两端关系。环境擦除按租户及环境清理全部社交记忆，也覆盖目录里无当前版本的对象。
记忆库尚未确认完成时，意图保留。完成后确认意图清除失败，重开会再次执行幂等清理。
启动恢复失败时目录不会开放。若初始事务未持久登记意图，宿主处理错误后应按原目标
提交擦除。以前以独立模式执行的擦除可由宿主使用原键补做配对擦除。

配对写入持久库 ID，随后要求同一个数据库。宿主先关闭目录，再关闭记忆库和 Executor。
恢复备份时以同一一致边界恢复两库。生产授权与撤权传播仍由宿主管理。
见 [DEC-126](../decisions/DEC-126-social-erasure-recovery.md)。

## 世界事实的新鲜度

宿主从授权范围构造稳定的租户、环境和应用键，从已提交的观察取来源事件。在一个环境或
应用范围内，使用实体 ID 加属性标识符定位观察。属性为以 ASCII 小写字母开头的 1～48
字节标识符，其余字符可含数字、下划线和连字符。观察需要明确的有效结束时间。

```cpp
auto scope = world_application_scope(principal.tenant_id, environment_id, application_id);
// 检查 scope，并使用宿主确认的来源事件和有效时间。
WorldProperty property{entity_id, "display_scale"};
auto observed = make_world_observation(scope.value(), property, value, source_event,
                                       {observed_at, expires_for_use}, recorded_at);
// 检查 observed 后，通过 MemoryConsolidator 提交并消费结果。
auto fact = memory_store->lookup_world_fact({scope.value(), property, {}, {}});
// 检查 fact。requires_observation() 为真时，当前调用方应收集新的环境证据。
```

`lookup_world_fact` 先选截至查询时点已知的最新观察，再判断是否有效。`Current` 附带
记录及事件引用，`Missing`、`Expired`、`Ambiguous` 需要重新观察且省略正文。最近一次
观察过期时，即便还有有效期更长的旧观察，结果仍为 `Expired`。重新观察后用新的来源事件
写入，即使新旧值相同也保留各自的有效期。调用方可独立指定 `as_of_valid` 和
`as_of_recorded`，历史读取仍受保留期限约束。环境事实和应用事实分别使用各自的精确
scope，擦除按所提交的 scope 执行。

结构化观察通过宿主专用入口读取。宿主仍负责当前授权、观察和动作验证。
见 [DEC-127](../decisions/DEC-127-world-fact-address-and-freshness.md)。

### 从已提交的验证事件写入

`world_fact_recording.hpp` 提供 `record_verified_world_fact`。适用于宿主已通过
`VerifiedFactPublisher` 提交带观察证据的 `TaskFactVerified` v1 事件，并拥有来源和目标
的精确授权。宿主负责配置可信事件库、事实键到世界属性的映射，以及写入租约。

```cpp
const WorldFactRecordingBinding binding{
    runtime_id, authorized_verifier_scope, "screen.display_scale", authorized_world_scope,
    {entity_id, "display_scale"}};
const WorldFactSource source{publication.session_sequence, publication.event_id};
auto report = record_verified_world_fact(*memory_store, *events, binding, source, operation,
                                         acquire_world_write_lease);
// 检查 report 的错误或候选处置，再推进宿主处理进度。
```

在已有的 Executor 作业中调用，`operation` 携带来源的会话、任务和任务世代。入口按单个
事件位置取证，使用验证主张的值和有效区间，并沿 `MemoryConsolidator` 提交。观察引用该
验证事件，可沿事件继续追溯原始观察。复查或跨重启重试使用同一事件位置和映射。租约在
读取前取得，在提交前复核，并持有至写入结束。宿主通过同一权限边界处理撤权、擦除和
来源失效。见 [DEC-162](../decisions/DEC-162-verified-world-fact-recording.md)。

宿主也可以在同一 Executor 节奏下调用 `advance_verified_world_facts`，按任务索引发现验证事件。
调用方授权该来源流，将同一绑定交给一个宿主串行推进，并在重开后继续使用原目标存储和事件库。
每轮使用新期限，结算恢复时沿用封闭的 `through_sequence`。

```cpp
auto job = executor.submit_auto([&] {
    return advance_verified_world_facts(*memory_store, *events, binding, operation,
                                        acquire_world_write_lease,
                                        {.limit = 8, .through_sequence = settlement_through});
});
auto page = job.get();
```

每个匹配事件仍单独取得写入租约。整页完成后保存 `committed_through`，`more_pending` 表示
当前来源上界内还有后页。失败时同一页可续跑，已生效的观察沿用原证据身份。宿主处理撤权和
擦除时同步撤回相关租约，关闭前停止推进并消费在途结果。见
[DEC-221](../decisions/DEC-221-durable-world-fact-source-pages.md)。

### 按会话消费验证事件

宿主只掌握会话和事实映射时，可在现有 Executor 作业中调用
`advance_verified_world_session_facts`。宿主先授权读取该会话。推进器从持久验证事件
取得原任务和世代，并分别传给每条匹配事件的写入租约。

```cpp
auto operation = make_control_context();
operation.session = authorized_session;
operation.deadline = operation.started_at.monotonic + std::chrono::seconds{3};
auto job = executor.submit_auto([&] {
    return advance_verified_world_session_facts(*memory_store, *events, binding, operation,
                                                acquire_world_write_lease);
});
auto page = job.get();
```

会话游标与任务游标独立。两种入口都以原事件身份写入，重叠观察幂等重放。
宿主按会话和映射串行推进，重开后沿用原存储和映射。租约拒绝或写入失败时保留该页，
授权恢复后可重试。见 [DEC-226](../decisions/DEC-226-session-world-fact-consumption.md)。

### 在宿主中周期消费世界事实

`WorldFactRecoveryPoller` 绑定一个会话和事实映射。每次到期先调用宿主的会话授权，
获准后推进一页。每条匹配事实仍沿原入口核发写入租约。观察回调接收页结果，`status()`
返回扫描次数、重叠跳过、Executor 派发失败及最近的回调或扫描错误。

```cpp
auto recovery = WorldFactRecoveryPoller::start(
    executor, *memory_store, *events, authorized_session, binding, authorize_session,
    acquire_world_write_lease, observe_result);
if (!recovery)
    return recovery.error();
// The host runs and publishes verified facts.
auto closed = recovery.value()->close();
if (!closed)
    return closed.error();
```

授权函数、租约和观察回调运行在 Kairo 的周期任务中，需要遵守本轮期限和协作取消。
宿主在关闭依赖前从外部排空推进器。关闭超时时保留依赖并继续排空。
见 [DEC-227](../decisions/DEC-227-periodic-world-fact-consumption.md)。

### 从持久目录发现世界事实会话

`VerifiedFactPublisher` 先在日志中登记已核验的 Environment 或 Application 来源，再发布事实。
宿主可调用 `WorldFactRecoveryPoller::start_discovering` 按 `binding.verified_scope` 和
`binding.verified_key` 发现来源。`binding.runtime` 可限定来源 Runtime，空值匹配目录中各个
Runtime。组合入口使用 `WorldFactHostRecoveryConfig::discover_sessions`，并将 `session` 留空。

每轮最多检查 `directory_limit` 个来源。读取各会话前调用宿主的会话授权，写入时继续用原事件的
任务和世代核发租约。发现入口与指定会话入口共享每个来源和映射的进度。同一映射由一个宿主
串行推进。仍需消费未登记的旧日志时，可由宿主指定已知会话。
见 [DEC-240](../decisions/DEC-240-discover-world-fact-source-sessions.md)。

### 确认世界事实的重要性

宿主可以在已提交事实后用同一来源和授权租约确认其重要性。在原事实的授权范围内读取
目标 ID 与存储版本，并由宿主策略明确给出 `[0,1]` 内的评估。

```cpp
const WorldFactImportanceTarget assessment{record.id, record.version, 0.8};
auto confirmed = confirm_verified_world_importance(*memory_store, *events, binding, source,
                                                  assessment, operation, acquire_world_write_lease);
// 消费 confirmed 的错误或回执。读取使用与确认信号时重新验证当前范围授权。
auto signals = memory_store->memory_value(binding.world_scope, record.id, record.version);
```

入口沿用已有 Executor 作业和 `TaskFactVerified` 校验。SQLite 核对精确范围、存活版本、
结构化属性、事实内容和记录中的事件引用。同版本、同值和同证据的重试返回幂等回执。
存储等待达到超时时会撤销尚未开始的写入。写作业一旦开始，调用会等待该事务结算以维持
授权租约。宿主可以重新取得授权后重投。版本替换或擦除会清除确认值。见
[DEC-188](../decisions/DEC-188-verified-world-memory-importance.md)。

## 导航重新观察

在 `set_navigation_context` 安装 AppModel 和读屏入口后，可使用
`WorkflowRuntime::set_navigation_world_facts` 安装导航专用绑定。读和写使用同一个由
`world_application_model_scope` 构造的应用 scope。传入宿主安装的 AppModel 摘要，
运行中演化的置信度投影可通过 `app_model_snapshot()` 单独检查。

```cpp
const auto digest = app_model_digest(model);
auto scope = world_application_model_scope(tenant, environment, application, digest);
// 检查 scope，并按它提交后续的已核准观察。
NavigationWorldFacts binding;
binding.tenant = tenant;
binding.environment = environment;
binding.application = application;
binding.app_id = model.app_id;
binding.screen_state = {entity, "screen_state"};
binding.observation_request.required.structure = true;
binding.authorized = check_host_authorization;
binding.lookup = lookup_authorized_world_fact;
binding.recognize = identify_screen_from_observation;
auto installed = workflow.set_navigation_world_facts(std::move(binding));
```

只在当前读屏快照与事实一致且时间落在有效区间内时复用该快照。其他情况下由现有
`IEnvironment::observe` 请求新观察，再把观察交给识别器。识别器使用本次传入的观察，
并尊重操作截止和取消。查询回调可使用 `SqliteMemoryStore::lookup_world_fact`。
授权探针会在派发工作进入工具注册表时复核。AppModel 重新安装
会废止旧计划；已接纳动作的结果也经过世代复核后才用于导航。见
[DEC-128](../decisions/DEC-128-navigation-world-fact-refresh.md)。

## 目标与承诺

`SqliteGoalStore` 保存一次性任务和承诺，宿主传入已授权的租户、用户和稳定目标 ID。
`GoalDefinition` 保存标题、来源事件和创建时间，承诺需要 `due_at`。所有时点使用 UTC
毫秒。`expires_at` 可选，若指定则须晚于截止时间。普通任务可不设截止时间。

```cpp
const GoalOwner owner{principal.tenant_id, principal.user_id};
const GoalKey key{owner, internal_goal_id};
auto started = goals->create(key, {GoalKind::Commitment, title, source_event,
                                  created_at, due_at, expires_at});
auto pending = goals->list({owner, GoalState::Pending, 32, {}});
auto due = goals->due({owner, cutoff, 32, {}});
// 检查 started 后，以已提交的结算事件推进版本。
auto settled = goals->settle(key, started.value().revision,
                            {GoalState::Fulfilled, resolution_event, fulfilled_at});
```

`list` 按稳定 ID 分页，也能取得未指定 `due_at` 的任务和历史终态。`due` 按截止时间和
ID 分页，返回截至指定时点已到期、仍为 Pending 且未超过 `expires_at` 的目标。两者
翻页时沿用原归属和筛选条件，页之间可观察到新的写入和结算。`Expired` 需要宿主通过
证据事件显式结算。过期的定义也可在 `list` 中看到原状态与 `expires_at`。

重试以原稳定 ID 及原内容创建，以原版本与原证据结算。擦除后仍可查询 `Erased` 状态，
正文与事件引用已清理，旧 ID 不能再创建。全库配额计入删除屏障，每主体的 Pending 项
独立限额。宿主在 Executor 关闭前关闭目标库。到期查询产生待处理候选，执行授权沿
宿主既有策略。见 [DEC-129](../decisions/DEC-129-durable-goals-and-commitments.md)。

### 从已结算终答记录承诺

`goal_commitment_recording.hpp` 提供 `record_conversation_commitment`。在 Executor 作业中，
宿主从已授权对话提取承诺原文和绝对截止时间，并传入持久结算位置。`operation` 使用
结算所属的会话、任务和任务世代。来源探针检查这些标识与目标归属的当前绑定，目标库
沿 `open_authorized` 单独检查创建权限。

```cpp
const GoalCommitmentBinding binding{runtime_id, owner};
const GoalCommitmentSource source{settled_event.session_sequence, settled_event.event_id};
const GoalCommitmentCandidate candidate{exact_quote, due_at, expires_at};
auto recorded = record_conversation_commitment(*goals, *events, binding, source, candidate,
                                               operation, check_current_source_access);
```

入口核对成功结算记录指向的完整 `AssistantSpeech`，标题必须是终答逐字摘录。宿主解释
承诺语义和日期。单项入口按归属和终答事件派生第一项目标 ID。相同定义
重放返回 `GoalCreationReceipt.idempotent_replay`，已纠正、已结束或已擦除的目标沿原
创建语义拒绝旧定义。普通 `create` 保留原有返回类型。见
[DEC-164](../decisions/DEC-164-evidenced-conversation-commitments.md)。

同一终答有多项承诺时，可用 `record_conversation_commitments` 一次提交最多八项。
重复摘录使用可选的 `quote_offset` 指定终答正文的 UTF-8 字节偏移。

```cpp
const std::array excerpts{
    GoalCommitmentExcerpt{{first_quote, first_due, first_expiry}},
    GoalCommitmentExcerpt{{second_quote, second_due, second_expiry}, second_offset}};
auto recorded = record_conversation_commitments(*goals, *events, binding, source, excerpts,
                                                operation, check_current_source_access);
```

摘录的原文区间须互不重叠。回执按终答顺序返回，第一项与单项入口共用 ID。重放时保留
已登记项的原顺序与原定义，可在其后追加新项。任一项授权、容量或身份冲突时整批失败，
已存记录保持当前状态。见 [DEC-165](../decisions/DEC-165-batched-conversation-commitments.md)。

### 周期消费会话承诺

宿主可为已授权的会话启动 `GoalCommitmentPoller`。来源授权回调先收到只有会话的扫描上下文，
然后收到结算所属的原任务和世代。分类器只接收授权通过的完整终答，可返回最多八条一次性承诺、
一个重复计划，或空分类。未成功、缺失终答引用或正文截断的结算会被跳过。

```cpp
auto consumer = GoalCommitmentPoller::start(executor, *goals, *events, session_id, binding,
                                           check_current_source_access, classify_commitments,
                                           observe_commitment_page);
// Check startup and close the poller before closing its stores or the Executor.
```

宿主也可在 Executor 作业中调用 `advance_conversation_commitments` 手动推进一页。传入会话、
操作 ID 和截止时间，任务 ID 留空，世代为零。每个来源绑定由一个消费者推进。重开后使用原
Runtime、会话和归属。目标库 schema 1.8 将一次性承诺、重复计划与终答回执在同一事务提交，
空分类也保留回执。整页处理成功后才提交游标。重试仍复核原来源授权，已有回执的终答跳过分类，
只返回仍处于初始版本且当前允许创建的目标和计划。已擦除、纠正或结算的记录可随页推进。
升级前没有回执的记录继续沿用既有创建冲突规则。`max_commitment_receipts` 限制目标库的
回执总量，触顶时未处理的终答返回 `ResourceExhausted` 并保留原游标。见
[DEC-241](../decisions/DEC-241-consume-conversation-commitments-from-settlements.md) 和
[DEC-244](../decisions/DEC-244-commit-conversation-goals-with-receipts.md)。

宿主也可以从 `ConversationSettled` 的事件索引发现来源会话，示例中的空 Runtime 允许扫描
原日志中的多个 Runtime。回调收到目录条目的原 Runtime 和会话，逐条核对目标归属和当前访问权。
每轮访问数由 `source_limit` 控制，每会话最多推进一页，再轮询其余来源。重启后读取原有游标。
见 [DEC-242](../decisions/DEC-242-discover-conversation-commitment-sources.md)。

```cpp
auto consumer = GoalCommitmentPoller::start_discovering(
    executor, *goals, *events, GoalCommitmentBinding{{}, owner},
    check_current_source_access, classify_commitments, observe_commitment_page);
```

### 模型分类对话承诺

`goal_commitment_model.hpp` 提供 `make_model_goal_commitment_classifier`。配置支持严格 JSON 的
模型 profile 和按次创建 Provider 的工厂，即可把分类器传给会话消费者。来源授权还须覆盖向该
Provider 提交终答的权限。模型请求只携带完整终答和原记录时间，工具及远端留存选项均关闭。

```cpp
auto classify = make_model_goal_commitment_classifier(
    executor, GoalCommitmentModelConfig{commitment_profile, create_commitment_provider, 2048});
auto consumer = GoalCommitmentPoller::start_discovering(
    executor, *goals, *events, GoalCommitmentBinding{{}, owner},
    authorize_commitment_model_input, std::move(classify), observe_commitment_page);
```

模型用逐字摘录提出一次性承诺和固定间隔计划。时间可用 UTC 或自原终答起算的秒数。宿主给
`GoalCommitmentModelConfig::calendar_zone` 设置可信的 `GoalCalendarRule` 快照后，分类器也可提议每日或
每周的本地时分。模型只收到时区名称，宿主规则的版本、偏移和转换随计划持久化。分类器用提议的
时分和星期填充规则，从终答记录时间起计算首次触发。使用原固定间隔契约时，省略 `calendar_zone`。

```cpp
GoalCommitmentModelConfig config{commitment_profile, create_commitment_provider, 2048};
config.calendar_zone = authorized_time_zone_rules;
auto classify = make_model_goal_commitment_classifier(executor, std::move(config));
```

单条终答最多入库一个重复计划。空分类正常推进游标。结构、摘录或时间校验失败时返回
`InvalidModelOutput`。日历快照无法覆盖首次触发时返回 `Unavailable`，宿主可以用覆盖该终答的
新快照重新装配分类器。两种失败均保留待处理页。已有终答回执时直接复用写入结果，尚无回执时
可重新分类。见
[DEC-243](../decisions/DEC-243-interpret-conversation-commitments-with-model.md) 和
[DEC-245](../decisions/DEC-245-interpret-local-calendar-commitments.md)。

### 纠正与提醒回执

`SqliteGoalStore` schema 1.2 支持纠正 Pending 目标。宿主保留目标类型与创建时间，以
新来源事件提交标题、截止时间和过期时间。成功后版本递增，到期页反映新期限；可用
`correction_history` 读取先前的定义及其来源事件。

```cpp
auto corrected = goals->correct(key, current_revision, revised_definition);
auto previous = goals->correction_history(key);
// 检查 corrected，并在新版本的提醒送达后登记。
auto receipt = goals->record_reminder(key, corrected.value().revision,
                                      {delivery_event, delivered_at});
```

`record_reminder` 登记已经送达的提醒。调用方传入送达时目标的版本、证据和送达时间。
相同回执重试保持幂等，已存在的证据若带不同时间或版本则拒绝。`GoalRecord.reminder_count`
来自已登记的回执，纠正后继续计数。已结算目标可重试已有回执，不能登记新的回执。
擦除目标会一并清理定义历史、提醒回执和计数。见 [DEC-131](../decisions/DEC-131-goal-corrections-and-reminder-receipts.md)。

### 一次性目标的派发回执

目标库 schema 1.4 提供 `due_for_dispatch`，以同样的截止时间和 ID 规则分页。已有提交
回执、准备记录属于旧版本，以及取消、兑现或已经过期的目标从待派发查询中排除。
`prepare_dispatch` 在事务中复核目标版本和期限，并持久分配 `key.operation`。同版本
重试复用这个 ID，宿主可在提交结果不明或重启时用它对账。

```cpp
auto pending_dispatch = goals->due_for_dispatch({owner, cutoff, 32, {}});
// 从已检查的查询结果中取出 due_goal。
auto prepared = goals->prepare_dispatch(due_goal.key, due_goal.revision, cutoff);
// 提交端确认任务和会话归属后登记原回执。
auto submitted = goals->record_dispatch_submission(prepared.value().key,
                                                    {session_id, task_id, submitted_at});
```

`read_dispatch` 可查询原准备时点和已记录的任务归属。相同回执可重放，已记录的会话、
任务或时间冲突时返回 `AlreadyExists`。已取消或已纠正的目标仍可补记先前实际提交的
任务。擦除时清除准备记录和提交回执。承诺兑现由独立结算事件推进。

`open_authorized` 分别用 `ReadDispatchDue`、`PrepareDispatch`、`ReadDispatch` 和
`RecordDispatchSubmission` 核对授权。集合查询依归属授权，其他操作带目标 ID。
实际任务提交由协调层接线负责。见 [DEC-145](../decisions/DEC-145-durable-goal-dispatch-receipts.md)。

宿主直接承接任务提交时，可通过 `prepare_dispatch_attempt` 或
`prepare_occurrence_dispatch_attempt` 同时取得准备回执和 `newly_prepared`。只有首次插入
准备记录的调用得到 `true`。重开或并发重试时通过回执中的同一操作 ID 查询已提交任务。
见 [DEC-152](../decisions/DEC-152-goal-submission-reconciliation.md)。

### 按任务完成证据兑现一次性目标

任务实际进入无错误的 `Completed` 终态后，宿主通过协调层保存完成证据。该事件和目标
派发回执共同确定哪一个任务完成了原版本的目标。

```cpp
auto evidence = coordinator.record_verified_task_completion(principal, task_id);
// 确认 evidence 成功，或在重启后从同一持久事件库补跑结算。
auto fulfilled = goals->fulfill_dispatch(dispatch_key, task_events);
```

`fulfill_dispatch` 按回执中的会话和任务读取唯一完成证据，并检查证据归属、持久化及完成
时间。已授权的重试返回原结算。目标被纠正、取消、擦除，或完成发生在过期时间之后时，
原派发无法覆盖当前状态。授权型目标库分别核对 `ReadDispatch` 和 `Settle`。
见 [DEC-149](../decisions/DEC-149-verified-goal-fulfillment.md)。

直接使用 `ConversationLoop` 的宿主可先把渠道送达回执或环境验证结果写入同一任务事件库，
再在宿主的 Executor 作业中登记完成证据。

```cpp
const GoalDispatchCompletionSource source{runtime_id, delivery.session_sequence, delivery.event_id};
auto operation = make_control_context();
operation.session = dispatch_submission.session;
operation.task = dispatch_submission.task;
auto recorded = goals->record_dispatch_completion(dispatch_key, task_events, source,
                                                   verify_delivery, operation);
```

`verify_delivery` 接收已提交的派发和读取到的原始事件，验证实际结果并返回完成时间。
登记检查原事件位置、Runtime、会话、任务、提交时间和持久化，随后将带来源的位置和
派发 operation 写入完成证明。记录成功后即可通过 `fulfill_dispatch` 兑现，也可重启后
用相同的派发和事件库对账。授权型目标库对登记使用 `RecordDispatchCompletion`。
[DEC-173](../decisions/DEC-173-host-verified-goal-completion.md)

### 周期检查到期目标和计划

重开目标库后，宿主可用 `dispatch_owners` 获取需要派发器的归属。查询包括未来待派发
目标、已提交待核对的目标、启用的重复计划，以及当前计划版本下已提交且待恢复的重复触发。
每页使用相同的启动时点，按 `next` 继续。

```cpp
GoalDispatchOwnerQuery query{startup_time};
auto page = goals->dispatch_owners(query);
// 为 page.value().owners 中的归属启动并持有派发器。
// 若 page.value().next 存在，将其赋给 query.after 后继续查询。
```

授权型目标库按实际存在的工作检查集合读取权限。一次性派发使用 `ReadDispatchDue`，
待核对使用 `ReadPendingFulfillments`。重复计划派发和重复触发恢复分别使用 `RecurringPlan`
上的 `ReadDue` 和 `ReadOccurrenceRecovery`。具有任一对应权限的归属只返回一次。宿主按
实际授权配置后续执行和恢复路径。见 [DEC-174](../decisions/DEC-174-dispatch-owner-discovery.md)
和 [DEC-258](../decisions/DEC-258-discover-recurring-recovery-owners.md)。

`GoalDispatchPoller` 通过宿主的 Executor 定时检查一个已授权归属的目标。每轮最多读取
一页待派发目标、一页重复计划和一页待结算目标，各自沿索引继续，轮换处理顺序。
上一轮结束后才登记下一轮。`status()` 提供检查、提交、兑现和失败总计及最近错误。

```cpp
auto poller = GoalDispatchPoller::start(executor, shared_goals, owner, submit_goal_task,
                                        {}, submit_recurring_task);
// 关闭执行器或存储前，从外部 owner 关闭派发器并检查结果。
auto drained = poller.value()->close();
```

`submit_goal_task` 是宿主的 `GoalDispatchSubmitter`，须按 `GoalDispatchKey::operation`
核对和去重任务提交。已受理的重复调用返回原任务、会话和时间，并在常驻授权策略下
复核是否可以执行。该接口接收协作取消和截止时间。确认提交后，即使当轮正在关闭，
派发器也会登记回执。`submit_recurring_task` 接收 `RecurringPlanRecord`、
`GoalOccurrenceDispatchKey` 与同样的 `OperationContext`，沿用稳定操作 ID 的对账和
当前授权规约。宿主可只绑定其中一个提交入口。未知结果保留稳定身份供后续检查，未就绪的
触发仍占用原到期位置。见
[DEC-146](../decisions/DEC-146-goal-dispatch-polling.md) 与 [DEC-148](../decisions/DEC-148-recurring-goal-dispatch.md)。

#### 宿主接通协调层

`start_coordinated_goal_dispatch` 为到期目标装配 `GoalDispatchPoller`。宿主提供一个
已打开的归属会话、与协调器相同的任务事件库和当前常驻授权。授权型目标库需要授予
`ReadDispatch` 以区分首次准备和对账。首次准备前检查授权、协调器准入权限及会话是否处于
自主状态。暂未获准的目标可在后续周期重新检查。

```cpp
auto poller = start_coordinated_goal_dispatch(executor, shared_goals, owner, runtime, coordinator,
                                               session, task_events, current_dispatch_principal,
                                               {.dispatch_recurring = true,
                                                .start_task = start_dispatched_task});
if (!poller)
    return poller.error();
```

授权回调返回当前获准主体，或返回拒绝原因。获准的目标通过 Runtime 提交并绑定持久准入
及完成记录器。派发不明时凭有效授权按原操作 ID 对账，人工接管期间也可运行该只读查询。
一次性目标在成功完成后由派发器按事件证据兑现。

`start_task` 是可选的 `GoalDispatchTaskStarter`，接收目标标题和任务上下文。回执登记后，
协调层检查绑定的 Runtime 任务是否仍在自主会话中等待执行，并刷新授权。启动回调在现有
Executor 扫描内运行，可用上下文的任务、会话与世代构造 `AgentLoopSpec`。标题的视图仅在
调用期间有效。回调遵循扫描的取消与截止时间。返回 `true` 时增加 `status().started`，
返回错误时由扫描报告失败并保留回执。宿主用同一回调执行一次性目标与重复触发。
见 [DEC-237](../decisions/DEC-237-start-dispatched-goal-tasks.md)。

宿主可同时设置 `find_completion_source` 和 `verify_completion_source`，恢复进程退出前
已记录结果的一次性目标。原任务从当前 Runtime 消失且缺少完成证明时，派发器先凭当前
常驻授权核对原准入回执。定位器用原操作、会话和任务查找同一事件库中的结果，返回空值时
目标保持待兑现。验证器复用 `GoalDispatchCompletionVerifier`。这两个回调在派发周期内
运行，须遵守传入的取消和截止时间。完成证明写入前复核授权，授权型目标库也须允许
`RecordDispatchCompletion`。该流程保留原任务和派发回执，人工接管期间也可运行。
见 [DEC-231](../decisions/DEC-231-recover-coordinated-goal-completion.md)。

`dispatch_recurring` 默认为 `false`。启用时，授权型目标库也需允许重复计划资源的
`ReadDue`、`ReadDispatch`、`PrepareDispatch` 和 `RecordDispatchSubmission`。
重复计划写入本次触发的确认准入回执后推进到下一预定时间，任务完成由 Runtime 单独记录。

宿主在关闭 Runtime、协调器、事件库或目标库前先关闭派发器。
见 [DEC-229](../decisions/DEC-229-coordinated-goal-dispatch.md) 和
[DEC-230](../decisions/DEC-230-coordinated-recurring-goal-dispatch.md)。

#### 仅恢复已有重复触发

宿主启动时可用 `GoalDispatchOwnerQuery{.as_of = startup_time, .recover_recurring_only = true}`
调用 `dispatch_owners`。该查询只返回当前活跃计划版本下存在已提交待恢复触发的归属，并检查
`RecurringPlan` 上的 `ReadOccurrenceRecovery` 集合权限。沿 `next` 翻页时保持 `as_of` 与查询
模式。见 [DEC-260](../decisions/DEC-260-discover-only-recurring-recovery-owners.md)。

为返回的归属启动派发器时，向 `start_coordinated_goal_dispatch` 传入
`{.recover_recurring_only = true}`。派发选项覆盖 `dispatch_recurring`，仅分页处理已提交的
重复触发。对账已有完成证据使用原事件库、持久准入与当前授权。授权型目标库需要在
`RecurringPlan` 上允许 `ReadOccurrenceRecovery`、`ReadDispatch` 和 `UpdateOccurrenceRecovery`。

宿主可选择配置 `find_occurrence_completion_source` 和 `verify_occurrence_completion_source`
以补写完成证据，或使用 `recover_interrupted` 重新交付和续跑。后者仍需提供 Runtime ID、
检查点库和环境，但可省略一次性任务的 `verify` 和 `start_continuation`。
在自主会话下，`start_occurrence` 或 `start_task` 可用于重新交付空任务流的原任务，
`start_occurrence_continuation` 可交付已切换的续跑。核验已有执行历史时同时配置
`verify_occurrence`。这些路径沿用各自的额外授权和宿主停机约束。
见 [DEC-259](../decisions/DEC-259-run-recurring-recovery-without-due-dispatch.md)。

#### 评估缺少完成证明的在途任务

宿主可在 Executor 作业中调用 `evaluate_coordinated_goal_recovery`。先停止原执行者，并提供
原任务对应的环境适配器、事件库与检查点库。授权型目标库需允许 `Read` 和 `ReadDispatch`。

```cpp
CoordinatedGoalRecoveryHost host{*shared_goals, runtime, coordinator, *task_events,
                                 checkpoints, original_environment, {.screen = true}};
auto context = make_control_context();
context.deadline = context.started_at.monotonic + std::chrono::seconds{3};
auto report = evaluate_coordinated_goal_recovery(host, dispatch_key, current_dispatch_principal,
                                                 context);
```

入口核对原准入回执和当前目标版本。`NoState` 或 `AlreadyTerminal` 直接返回历史投影。
活跃历史返回一次 `Verification` 观察，供宿主核对 `ResumeVerifying` 或
`pending_side_effects`。`verification_components` 指定适配器必须采集的组件，示例要求截图。
有完成证明的目标走完成对账。见 [DEC-232](../decisions/DEC-232-evaluate-inflight-goal-recovery.md)。

#### 持久记录未决副作用的核验结果

在同一个宿主执行边界内调用 `verify_coordinated_goal_recovery(host, runtime_id, dispatch_key,
current_dispatch_principal, verifier, context)`。入口重新观察，并把原任务的投影、新观察和带原任务
身份的 `OperationContext` 传给宿主 `verifier`。回调应以观察核对待核验结果和全部未决动作，
只有全部确认才返回 `true`，暂时无法判断时返回 `false` 以保留待核验状态。回调保持只读并协作
响应取消和截止时间。`runtime_id` 是当前宿主写入原任务事件流时使用的标识。

返回的 `recovery_verification_sequence` 可在重放时定位最近接受的核验回执。单独写入的恢复
观察不会清除待核验状态。宿主在写入失败或回执不明确时可重新评估原任务。核验回执只处理
原任务的待核验状态。
见 [DEC-233](../decisions/DEC-233-record-coordinated-goal-verification.md)。

#### 从已核验的一次性目标续跑

在宿主 Executor 作业中调用 `continue_coordinated_goal_recovery(host, dispatch_key,
target_session, current_dispatch_principal, context)`，为同一归属指定自主会话和带截止时间的
上下文。入口重放原任务并确认最新水位是有效的核验回执。新任务沿用当前版本的目标标题和
检查点中的用户约束。授权型目标库需要 `Read`、`ReadDispatch` 和 `RecordDispatchSubmission`。

宿主先暂停原派发的完成对账，按目标串行调用。收到结果后，从 `dispatch.submission` 取新任务
ID，从 `source_checkpoint` 取恢复上下文，开始新的 Observe 与 Plan。新任务完成后，继续由
既有派发器核对完成证据。若调用失败，先读取当前派发。原派发仍有效时，在同一会话重试会
对账已经持久准入的新任务。见 [DEC-234](../decisions/DEC-234-continue-verified-coordinated-goals.md)。

#### 让派发器恢复中断的一次性目标

将 `CoordinatedGoalAutomaticRecovery` 设为 `CoordinatedGoalDispatchOptions::recover_interrupted`，
并绑定写入者的 Runtime ID、共享检查点库、原任务环境和核验器。派发器优先处理已有完成证据。
当前会话可自主运行且原任务已从 Runtime 丢失时，派发周期才观察并核验原任务。核验暂不通过
会保留原派发，后续周期可重新观察。

`start_continuation` 在派发切换后，同步运行于现有 Executor 扫描。回调接收新任务上下文和
源检查点，负责把任务交给现有执行循环，并遵循扫描的取消和截止时间。回调确认接收后计入
`status().continued`。启动失败计入 `failures`，宿主可凭回调收到的续跑回执接管已准入任务。
启动后的任务沿用既有完成对账。见 [DEC-235](../decisions/DEC-235-poll-interrupted-coordinated-goals.md)。

目标库 schema 1.6 在派发切换时原子写入 `GoalDispatchReceipt::continuation_source`，其中包含
源会话、源任务及核验序列。宿主重启时须先确认旧执行生产者已停止。新派发器优先检查完成证据，
并在会话自主时重新交付 Runtime 中缺失且任务流为空的续跑任务。回调收到当前会话的新任务及
原核验检查点。若当前任务已有事件，派发器评估该任务自身的历史。宿主在执行有副作用的动作前
将其持久写入同一任务流。见 [DEC-236](../decisions/DEC-236-redeliver-unstarted-goal-continuations.md)。

同时配置 `recover_interrupted` 和 `start_task` 时，待兑现扫描也能重新交付尚无任务事件的
一次性派发。完成证据和宿主结果优先。宿主确认旧进程已退出后，协调层在新的自主会话中核对旧
准入、按当前目标标题准入，然后原子切换派发。`start_task` 收到新任务的 `task_epoch` 及扫描
的取消与截止时间。回调接受后计入 `status().continued`。启动失败时，新绑定留在目标库，宿主
可接手处理。若进程退出时该任务流仍为空，下个进程可再次交付。
见 [DEC-238](../decisions/DEC-238-redeliver-unstarted-goal-dispatches.md)。

`CoordinatedGoalAutomaticRecovery::can_restart_evaluation` 可选用一次性任务的重新评估策略。该
回调只检查旧任务的持久记录，确证外部交付还未开始才返回 `true`。派发器在原授权与准入检查通过后
调用它，并在切换派发前再次检查。新任务由 `start_task` 执行。配置此策略时，宿主可省略一次性任务的
`verify` 和 `start_continuation`。见 [DEC-269](../decisions/DEC-269-restart-interrupted-commitment-evaluation.md)。

同时启用 `dispatch_recurring` 或 `recover_recurring_only` 时，目标库 schema 1.7 的独立分页扫描可找回已登记、`next_at`
已推进的重复触发。宿主确认旧进程已退出后，协调层可在新自主会话重新准入空任务流的触发。
派发回执切换到新任务后交给 `start_task`，接受后计入 `continued`。计划修订和预定时间仍定位
同一个触发，原登记时间及 `next_at` 保持原值。已有持久任务事件时，扫描关闭该触发的自动启动
恢复，后续处理由宿主负责。主机侧访问策略应为恢复通道授予 `ReadOccurrenceRecovery` 和
`UpdateOccurrenceRecovery`。见 [DEC-239](../decisions/DEC-239-redeliver-unstarted-recurring-occurrences.md)。

Linux 参考宿主在扫描作业内运行有界的 `AgentLoop`。它用新任务的 ID、会话和 Runtime 世代
构造循环，取源检查点的目标和 Runtime 已恢复的约束，并沿用扫描的取消和截止时间。模型网关、
循环和动作派发器写入同一任务事件流。宿主在循环基于新观察返回 `Completed` 后提交并等待
Runtime 完成命令，后续扫描凭新任务的持久完成证据兑现原承诺。参考实现使用脚本模型和模拟器，
见[续跑执行验收](../plans/m30-memory-acceptance.md#history-inflight-goal-agent-loop)。

#### 按原操作 ID 对账

宿主可按通道启用只读对账，复用现有的提交回调处理首次准备的操作。

```cpp
GoalDispatchPollerOptions options;
options.reconcile_submission = find_goal_submission;
options.reconcile_recurring_submission = find_occurrence_submission;
auto poller = GoalDispatchPoller::start(executor, shared_goals, owner, submit_goal_task,
                                        options, submit_recurring_task);
```

每个查询回调按原操作 ID 查询宿主的持久准入结果，返回已受理的原会话、任务和时间，或
返回空值继续等待。已有准备身份的派发只走查询回调。`status().unresolved_reconciliations`
累加未查到回执的次数，派发器继续检查后续目标。离开到期集合的历史回执仍可显式登记。
未配置查询回调的通道由提交回调按原操作 ID 去重。见
[DEC-152](../decisions/DEC-152-goal-submission-reconciliation.md)。

宿主可用[协调层任务准入回执](interaction-coordinator.md#持久任务准入回执)实现查询回调。
提交任务时把 `key.operation` 带入 `TaskSpec::admission_operation`。宿主可使用
[发布前持久化准入](interaction-coordinator.md#发布前持久化准入)让 Runtime 在确认任务前保存回执，
或在既有路径的命令生效后显式登记。对账取得回执后，将 `session`、`task` 和以 UTC 毫秒
表示的 `admitted_at` 映射为 `GoalDispatchSubmission`。

#### 自动核对完成证据

在 `GoalDispatchPollerOptions::completion_events` 绑定受信的任务事件库即可周期核对已派发
目标。仅启用结算时，两个提交回调均可为空。待结算查询 `pending_fulfillments` 按目标 ID
分页，只返回仍为 Pending 且当前版本有提交回执的身份。没有完成事件时该目标留待后续
检查。即使停机期间过了目标的过期时间，之前实际完成的任务也可以补结算。

```cpp
GoalDispatchPollerOptions options;
options.completion_events = shared_task_events;
auto poller = GoalDispatchPoller::start(executor, shared_goals, owner, {}, options);
```

授权型目标库以 `ReadPendingFulfillments` 控制归属内的分页发现，以 `ReadDispatch` 和
`Settle` 控制每条结算。使用 `reconcile_dispatch_completion` 手动核对时，空值表示
尚无提交回执或完成证据。事件读取和持久化的其他失败返回原错误。宿主从外部关闭派发器
后再关闭事件库、目标库和 Executor。见 [DEC-150](../decisions/DEC-150-goal-fulfillment-polling.md)。

任务还在当前 Runtime 时，宿主可用 `GoalDispatchPollerOptions::publish_completion` 自动
补齐证据。派发器先查持久证据，再在需要时调用宿主。回调使用回执的任务、会话和操作 ID，
从当前宿主认证上下文取得归属主体，与协调层共用 `completion_events`。回调须遵守截止
时间和取消，并在同一 Executor 的工作线程内有界返回。

```cpp
options.publish_completion = [&] (const GoalDispatchKey &key,
                                  const GoalDispatchSubmission &submission,
                                  const OperationContext &context) -> Result<bool> {
    auto principal = current_principal(key.goal.owner);
    if (!principal)
        return principal.error();
    return coordinator.publish_verified_task_completion_if_ready(
        principal.value(), submission.session, submission.task, context);
};
```

回调返回 `true` 后，派发器再从事件库验证证据并结算。协调层忙时返回可重试的背压，
后续分页继续核对。已经失去 live 快照的任务只能依靠先前持久化的完成证据补结算。
见 [DEC-151](../decisions/DEC-151-live-goal-completion-publication.md)。

## 重复计划与触发回执

`SqliteGoalStore` schema 1.1 为固定 UTC 间隔的重复计划保存独立命名空间。计划的
首次触发时间、间隔和来源事件由当前授权的宿主确定。间隔为 1 秒至 365 天。
`due_plans` 按计划的下一次触发时间和 ID 分页，调用方沿用同一归属与截止时点。

```cpp
const GoalKey key{owner, internal_plan_id};
auto created = goals->create_plan(key, {title, source_event, first_at, interval});
auto active = goals->list_active_plans({owner, 32, {}});
auto due = goals->due_plans({owner, cutoff, 32, {}});
// 核对授权与 due 结果，再登记其中计划的本次触发。
auto receipt = goals->record_occurrence({key, active_revision, scheduled_at}, recorded_at);
```

`list_active_plans` 按 ID 分页，下一页使用返回的 `next`。计划到期前即可列出。日历规则覆盖耗尽时
仍返回活跃定义和空的 `next_at`。授权型存储每页检查 `RecurringPlan/List`。
见 [DEC-272](../decisions/DEC-272-recall-active-recurring-plans.md)。

登记一次只推进一个预定时间。重启后可用相同 `GoalOccurrenceKey` 查询或重试，回执保留
首次登记时间。回执与下次到期时间同事务写入。若有多次积压，宿主按已登记后的新时间
决定何时处理下一次。回执额度达到上限时，登记返回错误并保留原到期时间。

使用 `replace_plan` 和 `cancel_plan` 提交期望版本。换版从新定义的首次触发时间开始，
取消移除到期候选。两种操作都会拦截旧版未登记的触发，已有回执仍可查证。`erase_plan`
清理计划定义与回执，保留 ID 屏障。同 ID 的一次性任务使用单独的命名空间。回执供宿主
判断去重；派发前仍须核对现行授权和计划版本。见 [DEC-130](../decisions/DEC-130-durable-recurring-goal-plans.md)。

### 从已结算终答记录重复计划

`goal_commitment_recording.hpp` 提供 `record_conversation_recurring_plan`，复用一次性承诺的
结算和终答取证。宿主解释间隔、首次时间或日历规则，提交终答逐字摘录。重复摘录用
`quote_offset` 标明 UTF-8 字节位置。目标库继续执行 `RecurringPlan/Create` 授权。

```cpp
const GoalRecurringPlanCandidate plan{exact_quote, first_at, interval};
auto receipt = record_conversation_recurring_plan(*goals, *events, binding, source, plan,
                                                  operation, check_current_source_access);
```

日历计划传入 `calendar` 快照，并令 `interval` 为零。同一归属的每条终答可接纳一个
重复计划，计划和该终答的一次性承诺使用各自 ID。创建回执通过 `idempotent_replay`
区分首次创建和重放。重放当前定义时返回计划的现有进度。改动规则沿 `replace_plan`
换版，取消或擦除的计划拒绝旧创建。见 [DEC-166](../decisions/DEC-166-evidenced-recurring-plan-recording.md)。

### 重复计划派发回执

目标库 schema 1.5 在触发记录上保存准备身份和任务提交回执。`prepare_occurrence_dispatch`
需要当前计划版本的下一次到期触发，准备成功后占用一个触发额度，原到期位置保持待处理。
触发仍待提交时，再次准备会返回原操作 ID。`read_occurrence_dispatch` 查询准备记录及已确认的
任务归属，早期版本的手动回执仍通过 `read_occurrence` 查询。

```cpp
auto prepared = goals->prepare_occurrence_dispatch({key, active_revision, scheduled_at}, cutoff);
// 宿主按 prepared.value().key.operation 对账，确认准入后保存原提交信息。
auto saved = goals->record_occurrence_submission(prepared.value().key,
                                                {session_id, task_id, submitted_at});
```

回执和下一次时间在同一事务写入。重复提交相同回执可重放，冲突返回 `AlreadyExists`。
换版或取消会关闭对旧触发的准备，宿主仍可补记已确认的历史提交，并保留当前版本的计划
进度。擦除会清理准备身份和已登记回执。`open_authorized` 在 `RecurringPlan` 资源上
分别核对 `PrepareDispatch`、`ReadDispatch` 和 `RecordDispatchSubmission`。
见 [DEC-148](../decisions/DEC-148-recurring-goal-dispatch.md)。

### 查询触发历史和完成证据

`list_occurrence_history({plan, limit, after})` 按计划版本和触发时间升序分页，包含旧版本。
每行的 `recorded` 表示已有手动登记或持久准入，`dispatch` 提供准备和准入身份。授权型目标库
对计划检查 `ReadOccurrenceHistory`。

对于有准入回执的行，可调用 `read_occurrence_completion(entry.dispatch->key, events, context)`。
查询在 `ReadDispatch` 授权下，从可信任务事件库返回验证完成事件的 ID 和毫秒级完成时间。
缺少验证完成事件、准备尚未提交、触发已擦除或派发身份已替换时返回空值。证据扫描有界，
冲突、超出扫描范围等情况以错误返回。时间表在登记准入时已推进。
见 [DEC-250](../decisions/DEC-250-read-recurring-occurrence-history.md)。

### 评估已中断的重复触发任务

宿主停止原执行者后，可从历史页选择当前活跃版本的已准入触发，在带截止时间的 Executor
作业中调用 `evaluate_coordinated_occurrence_recovery(host, entry.dispatch->key,
current_dispatch_principal, context)`。`host` 提供原任务的事件库、检查点库和环境。授权型
目标库需允许在 `RecurringPlan` 资源上执行 `Read` 和 `ReadDispatch`。

结果包括原派发回执和恢复投影。非终态且已有任务历史时，还会返回一次针对原任务的核验观察，
供宿主辨别待核验动作和未决副作用。即使触发已退出自动启动恢复扫描，也可使用此入口。
已有验证完成证据的触发使用 `read_occurrence_completion` 查询。评估本身没有写入或执行动作。
见 [DEC-251](../decisions/DEC-251-evaluate-interrupted-recurring-occurrences.md)。

### 持久核验重复触发任务

`verify_coordinated_occurrence_recovery(host, runtime_id, entry.dispatch->key,
current_dispatch_principal, verifier, context)` 使用同一宿主环境与原任务流。回调获得新观察、当前
派发和原任务上下文。确认全部待核验结果和未决动作时返回 `true`，需要更多证据时返回 `false`。
回调只读，并响应取消和截止时间。

核验成功后，从 `report.recovery.checkpoint->recovery_verification_sequence` 读取已接受的核验
事件序号。若写入中断，可重新评估原任务，按持久投影判断是否仍需核验。已接受的核验可直接
重放，重复调用会返回原见证。完成结果仍通过 `read_occurrence_completion` 单独查询。
见 [DEC-252](../decisions/DEC-252-record-recurring-occurrence-verification.md)。

### 续跑已核验的重复触发任务

宿主停止原执行者后，在带截止时间的 Executor 作业中调用
`continue_coordinated_occurrence_recovery(host, entry.dispatch->key, target_session,
current_dispatch_principal, context)`。目标会话须处于自主状态并属于同一用户。入口要求原任务的
最新持久事件为有效核验回执，并按当前计划标题及恢复出的约束准入新任务。授权型目标库还需在
`RecurringPlan` 资源上允许 `RecordOccurrenceContinuation`。

宿主按触发串行处理原任务和续跑。收到已提交的新派发与源检查点后，可以在新任务中重新观察、
规划并执行。触发历史保留原登记时间，并在派发回执中公开 `continuation_source`。后续完成证据
按新的派发键查询。目标库 schema 1.9 增加了可空的来源字段。
见 [DEC-253](../decisions/DEC-253-continue-verified-recurring-occurrences.md)。

宿主确认旧执行者退出后，启用 `dispatch_recurring` 或 `recover_recurring_only`，并在 `recover_interrupted` 中配置
`start_occurrence_continuation`，即可由派发器重新交付任务流为空的续跑。回调收到新派发、
源检查点及新任务的 Runtime 世代。核验回执须仍对应源任务的最新事件。授权型目标库对
`RecurringPlan` 资源检查 `ReadOccurrenceRecovery`、`UpdateOccurrenceRecovery` 和
`RecordOccurrenceContinuation`。回调成功后计入 `continued`。
见 [DEC-254](../decisions/DEC-254-redeliver-unstarted-occurrence-continuations.md)。

对于已有持久任务事件的触发，在同一配置中添加 `verify_occurrence` 即可启用自动核验。
旧任务必须已从 Runtime 移除，目标必须为同一用户的新自主会话。派发器读取原任务历史，
有待核验动作或未决副作用时，将新的环境观察与恢复投影交给 `verify_occurrence`。
当前持久核验通过后，派发器切换绑定并调用 `start_occurrence_continuation`。核验返回 `false`
时保留原绑定，供后续轮询。仅配置首次启动或重新交付回调时，已有历史且缺少完成证据的
绑定也保留，宿主仍可显式评估。当前任务的验证完成证据可关闭扫描。开启自动核验时，
按持久历史重放到终态的任务也会退出扫描。目标库 schema 1.11 将旧版关闭的已派发触发
重新登记，只扫描当前活跃计划的版本。见
[DEC-255](../decisions/DEC-255-poll-started-recurring-occurrence-recovery.md)。

#### 从持久结果补写重复任务完成证据

启用 `dispatch_recurring` 或 `recover_recurring_only` 后，宿主可同时设置 `find_occurrence_completion_source` 和
`verify_occurrence_completion_source`。这条路径可独立于 `recover_interrupted` 启用。
原任务已从 Runtime 丢失时，派发器先核对持久准入，再将当前触发的派发键交给结果定位器。
校验器返回结果实际完成的时间。若缺少源事件，扫描可继续进入已启用的环境核验与续跑。
定位或校验失败会写入派发状态，后续扫描可重试。当前会话处于人工接管时仍可对账已发生的结果。

显式宿主也可调用 `record_occurrence_completion(key, events, source, verifier, context)`。
授权型目标库要求 `RecurringPlan` 上的 `RecordDispatchCompletion` 权限。协调扫描还使用
`ReadOccurrenceRecovery`、`ReadDispatch` 和 `UpdateOccurrenceRecovery`。该方法为当前计划版本
的原任务发布完成事件。扫描关闭恢复记录后递增 `status().completed_occurrences`。宿主可继续
通过 `read_occurrence_completion` 查询证据。见
[DEC-257](../decisions/DEC-257-reconcile-recurring-occurrence-completion.md)。

### 日历及时区

目标库 schema 1.3 支持按本地时分和星期运行的计划。`RecurringPlanDefinition` 指定
`calendar` 时，`interval` 为零。`first_at` 是 UTC 下界。`GoalCalendarRule` 使用本地
午夜后的分钟数，`weekdays` 的最低位代表周一。宿主提供时区标识、规则版本、初始偏移和
按 UTC 排序的偏移转换；至少覆盖首次触发下界之前的两天以及计划需要的未来范围。
单个快照最多 1830 天和 128 个转换。

```cpp
RecurringPlanDefinition definition;
definition.title = title;
definition.source_event = source_event;
definition.first_at = first_allowed_utc;
definition.calendar = authorized_time_zone_rules;
auto created = goals->create_plan(key, std::move(definition));
```

本地时刻不存在时跳过这一日期，重复时刻选较早的 UTC 时间。重开沿用持久规则和已登记
回执。规则覆盖耗尽后，`read_plan` 返回 Active 和空的 `next_at`，到期页省略该计划。
宿主可用新的来源事件和快照换版，恢复将来的触发。见 [DEC-132](../decisions/DEC-132-calendar-goal-plans.md)。

### 目标存储授权

宿主从认证主体构造 `GoalOwner`，并可用 `SqliteGoalStore::open_authorized` 接入当前策略。
目标归属、资源类型、操作与单条记录 ID 随 `GoalStoreAccess` 传给宿主。状态列表用
`List`，到期页用 `ReadDue`。两种集合操作的 ID 为空，按相应归属与资源类型授权。

```cpp
// check_current_goal_access 由宿主提供，签名为 bool(const GoalStoreAccess &)。
auto goals = SqliteGoalStore::open_authorized(executor, options, check_current_goal_access);
```

探针在 StoreChannel worker 开始访问数据库前运行，需要有界、线程安全且不得重入目标库。
宿主让探针捕获的策略存活至目标库关闭。拒绝和探针异常均返回 `PermissionDenied`。
下一页和幂等重试均复核当前权限。已获准的单次存储操作可以结束，后续动作派发与提醒
送达仍由宿主重新授权。普通 `open` 由调用方在外层执行当前授权。
见 [DEC-133](../decisions/DEC-133-goal-store-live-authorization.md)。

## 宿主身份

宿主必须保存稳定的内部 Principal/User/Session 身份，按当前授权构造 scope。不要在每次
启动时生成新的 user ID，也不要把 QQ 号码或群号直接当授权。真实平台的鉴权、路由和
账号映射由 Adapter/宿主处理，Core 不依赖 QQ SDK。

## 离线运行与独立进程恢复

[stateful_agent_consumer.cpp](../../examples/stateful_agent_consumer.cpp)使用公开接口，
不调用真实模型。固定 ID 仅是示例夹具，不能复制为生产用户身份。

```bash
cmake --preset debug
cmake --build build/debug --target mira_stateful_consumer -j 4
build/debug/mira_stateful_consumer seed /tmp/mira-durable-demo
build/debug/mira_stateful_consumer inspect /tmp/mira-durable-demo
ctest --test-dir build/debug -R '^mira_stateful_consumer(_restart)?_test$' --output-on-failure
```

`seed` 先向 FileEventStore 写入已核验事实，再读回真实 envelope 进行 consolidation，
最后由 ContextMemorySupervisor 调度任务 checkpoint。`inspect` 在另一进程中打开同一
目录，不提取、不重新写入事实、不调用模型，验证：

- SQLite FTS5 的 `locale` 查询命中 `locale=de-DE`，报告 `fts_leg_ran`。
- 不相关词和另一个 scope 返回空结果。
- SQLite checkpoint 保留 goal 与已核验事实，事件全量重建的 projection digest 一致。
- 数据库和 `events.log` 继续存在，重复 `seed` 不增加同 claim 的记忆。

`mira_stateful_consumer_restart_test`通过四个独立进程依次执行 seed/inspect/seed/inspect。
它证明正常关闭后的跨进程恢复与重复投影，不代表已验证强杀、断电或真实模型正确率。
无参数模式使用并清理独占临时目录；传入目录（包括单参数兼容模式）会保留数据，
由调用方管理。示例 inspect 不执行 projection repair，但数据库 open 仍可能创建文件或
执行显式 schema 迁移，不是取证用的只读工具。

## 服务接线与运行诊断

交互宿主可以把同一个 SQLite `IMemory` 和持久 EventStore 注入 `MemoryAgentService`，
再交给 Coordinator/Gateway 使用，见
[memory_agent_host_consumer.cpp](../../examples/memory_agent_host_consumer.cpp)。该例演示
任务 scope 与纠正失效；其进程内状态和临时目录并不构成部署恢复方案。

区分三种操作：

1. 原始聊天输入先写事件；机器人说过的话不是自动 Verified 的事实。
2. 记忆提取只产候选，走既有 consolidation/promotion；模型提案为 Unverified，
   兼容的宿主管理入口使用 Preference 持久提案与显式审批。默认对话写入按 DEC-266 由 Mira 选择。
3. 召回先做授权 scope 选择，再检索，作为 ContextItem 候选交 Layer 0。不要把全部
   event/record 文本拼到 system prompt，也不要让记忆服务自行决定最终准入。

启动诊断宜输出 backend 类型、schema/journal mode、是否只读、稳定配置标识和队列上限；
查询输出命中数、实际运行的检索腿、index lag、降级/deadline 和 token 估算。当前可读取
`diagnostics()`、`pending_requests()` 和 `MemoryQueryResult::quality`；不要输出正文、
账号、凭据或完整敏感路径。不提供 embedding 时，FTS/exact 可以独立工作。

## 后台维护、关闭和备份

embedding 是可重建投影；由宿主通过 Executor 驱动有界 repair，不接记忆写入热路径。
retention sweep 是有界 API，不等于已经有自动周期清扫宿主；自动清扫和跨层容量治理
由 M31 继续交付。没有命中时返回空结果，不以整库倒出作为兜底。

关闭顺序为停止交互/维护生产者，取消或收拢记忆服务任务，消费有限任务结果，关闭 SQLite
writer，最后由非 worker 的外部 owner 调用 `executor.shutdown(true)`。不能在 worker 中
析构整个生命周期，也不能只等入队成功就宣称记忆写入成功。

备份需要一致的事件、数据库和 artifact 引用边界。使用 SQLite 支持的备份能力或停止
写入并关闭 store 后复制；运行时不能只拷贝 `.db` 忽略 WAL。跨 store 没有分布式事务，
需要记录各层已处理水位并验证恢复。SQLite 的逻辑删除不等于磁盘字节已回收，隐私删除、
checkpoint/WAL、vacuum、备份保留和索引重建屏障必须分别结算。

持久会话片段索引的范围与证据见 [M30-12 验收](../plans/m30-memory-acceptance.md#history-conversation-index)。
其他上下文资产、事件后端选择和规模基准由[存储维护计划](../plans/maintenance-2026-11-memory-storage.md)追踪。
旧 JSON 导入仍待冻结。本示例的 checkpoint 持久化限于任务恢复。

## 从统一入口提供原生工具

宿主按[原生工具目录](model-agent-loop.md#原生工具目录)准备清单和处理函数，在 `open` 之前配置。
`trust` 来自部署许可，`modules` 为已配置的 `HostToolModule`，`authorize_tool` 由渠道适配器提供。

```cpp
auto catalog = mira::ToolCatalog::create(std::move(trust), std::move(modules));
if (!catalog)
    return catalog.error();
config.tools = mira::ManagedToolBinding{catalog.value(), authorize_tool};
return mira::ManagedConversation::open(std::move(config), std::move(channel));
```

`authorize_tool(route, module_id, member, args)` 对绑定路线检查工具可见性和具体调用授权。
授权函数必须线程安全、有界，权限撤销或异常应拒绝。参数指针仅在回调期间有效。`open` 拒绝不完整的绑定或与受管工具冲突的名称。
普通回合按当前环境重新投影。模型提出调用后再次核查授权，拒绝时不进入实现。撤权不能撤回已经发生的副作用。
未提供外部来源时默认内建能力不变。到期跟进仍使用独立的交付工具。完整示例见[受管工具测试](../../tests/m40/managed_tools_test.cpp)。

[已有 MCP 会话](model-agent-loop.md#接入已有-mcp-会话)作为 `ToolCatalog::create` 的第三个参数，与原生模块共享
`ManagedToolBinding` 和按路线授权的回调。停止连接时明确请求撤销，保持传输对象存活至 Executor 完成关闭。

需要隔离每次桌面观察或验证回执时，使用同一绑定的 `Factory`。下面的 `desktop_module` 由平台适配器提供，
其处理函数按值持有任务身份和本轮资源。`route`、`context` 的引用仅在工厂同步调用期间有效。

```cpp
mira::ManagedToolBinding::Factory make_catalog =
    [trust] (const mira::ConversationRoute &route, const mira::OperationContext &context) {
        auto module = desktop_module(route, context.task, context.session, context.task_epoch);
        return mira::ToolCatalog::create(trust, {std::move(module)});
    };
config.tools = mira::ManagedToolBinding{std::move(make_catalog), authorize_tool};
```

工厂在任务工作单元内执行，每个新普通回合调用一次，无需宿主分派线程。只执行有界装配，不在工厂中调用平台动作。
已处理消息的重投不创建目录。`open` 检查工厂非空，返回目录时校验保留名并再次检查任务有效性。空指针和异常均使该轮失败。
独立创建的目录各自持有模块配额。要同时共享 MCP 连接和隔离当轮桌面状态，可在上述工厂中捕获部署目录 `shared`，
将返回类型写为 `mira::Result<mira::ManagedToolBinding::Catalog>`，末尾使用以下代码。

```cpp
auto local = mira::ToolCatalog::create(trust, {std::move(module)});
if (!local)
    return local.error();
return shared->combine(*local.value());
```

两个目录都须来自同一部署且已通过准入。组合拒绝相同模块 ID 或工具名，保留原绑定、模块配额和连接的撤销状态。
环境协商、声明冲突和投影预算在全集上统一计算。每个视图独立授权和操作去重。不要为每个任务重复准入同一远端连接。
示例见[受管工具联验](../../tests/m40/managed_tools_test.cpp)。

# DEC-331：Mira 记忆整理生命周期与事件窗口编排

> 状态：Accepted
> 日期：2026-12-21
> 范围：Mira Core 内部记忆整理、角色工作上下文裁切、事件游标和恢复
> 相关计划：[M48：Mira 内部智能体架构正式接线](../plans/m48-agent-architecture.md)、[B05：记忆收敛与联合验收](../plans/b05-memory.md)
> 前置决策：[DEC-329：记忆智能体生命周期 owner](DEC-329-memory-agent-lifecycle-owner.md)、[DEC-330：记忆工作身份](DEC-330-memory-work-identity.md)

## 1. 需要解决的问题

Mira 同时具有对外交互、自主决策和任务执行能力。三类业务智能体都有“正在进行的事项”和“已经完成的事项”。决策提出时只有事件记录、角色近期历史和部分记忆服务。下列是目标流程；已接通的窗口整理、评分、裁切和重开补记见 [M48-05](../plans/m48-agent-architecture.md)，不代表 B05 全部验收：

```text
事件即时持久化
  -> 识别安全封闭的事项/事件前缀
  -> 批量形成 MemoryWorkBatch
  -> 记忆智能体整理、归并、评分、索引
  -> 统一记忆准入
  -> 安全裁切角色工作上下文
  -> 推进持久游标
```

本决策回答四个必须落地的问题：

1. 记忆智能体什么时候被唤起；
2. 每次被唤起时接收什么完整输入；
3. 它把输入处理成什么结果；
4. 成功、失败、取消和重启后，系统处于什么状态。

本决策不创建第四条业务消息入口，也不把记忆智能体加入对外、决策、任务的普通通信图。记忆智能体是 Mira 内部的维护型智能体，具有独立的模型上下文和工作身份，但由 MiraRuntime 的记忆整理协调器通过专用调度边界唤起，而不是被业务智能体当作消息接收者调用。

## 2. 产品语义：事件先保存，记忆后整理

### 2.1 事件与记忆不是同一层

所有可观察的外部输入、模型决策、工具请求、工具结果、观察、动作、验证、任务状态变化、角色消息、对外发布尝试及其结果，都必须先作为规范事件写入唯一事件存储。事件是事实证据和恢复材料，不等于已经形成长期记忆。

因此：

- **事件保存是即时路径**：事件不能等待记忆模型返回；
- **记忆整理是批处理路径**：不因每一条输入、输出或工具事件单独唤起记忆智能体；
- **角色工作上下文是运行态副本**：用于当前模型推理，不能替代事件存储或统一 `IMemory`；
- **长期记忆是压缩后的可检索结果**：必须保留来源事件引用、时间范围和版本关系。

记忆智能体不负责“把每条事件复制一遍”。它负责把一个完整、可审计的事件段理解为事项，决定哪些内容值得保留，形成比原始事件更小、更稳定、可归并的记忆记录或上下文检查点。

### 2.2 不按社会对象拆分连续对话

对外智能体维护所有外部消息的全局时间顺序。记忆整理中的“事项”是处理边界，不是新的会话、社会对象上下文或对话入口。外部消息不会因为来自不同对象而在 Core 中被装配成多套独立持久化对话。

一个事项可以是：

- 一次外部输入及其对外处理和发布结果；
- 一次工具调用往返；
- 一次任务或任务阶段；
- 一次决策阶段；
- 一段连续自主活动；
- 一个已经封闭的工作前缀。

事项边界由事件关系、任务/工具/验证终态和连续活动状态确定，而不是由宿主会话管理器任意切段。

## 3. 参与者与唯一所有权

```text
                    ┌──────────────────────────┐
事件生产者 ────────> │ 规范事件存储               │
对外/决策/任务       └────────────┬─────────────┘
                                  │ 事件通知或周期扫描
                                  v
                    ┌──────────────────────────┐
                    │ MiraMemoryCoordinator    │
                    │ 窗口、边界、批次、游标、重试 │
                    └────────────┬─────────────┘
                                  │ MemoryWorkBatch
                                  v
                    ┌──────────────────────────┐
                    │ MemoryAgentService       │
                    │ Record / Compress        │
                    │ 记忆智能体模型处理         │
                    └────────────┬─────────────┘
                                  │ proposal / checkpoint
                                  v
                    ┌──────────────────────────┐
                    │ MemoryConsolidator + IMemory│
                    │ 统一准入、归并、索引、游标   │
                    └──────────────────────────┘
```

### 3.1 `MiraRuntime` 是唯一 owner

`MiraRuntime` 的内部装配层拥有：

- 唯一的 `MemoryAgentService`；
- 唯一的 `MiraMemoryCoordinator`；
- 记忆工作身份、授权和恢复状态；
- 事件分区的记忆处理游标；
- 记忆工作和关闭顺序。

`AgentRoleRuntime` 只提供事件产生和窄的工作上下文协作接口，不拥有 `IMemory`、记忆存储或第二个记忆服务。记忆智能体不加入 `send_message` recipient 集合，不因记忆评分、整理、容量清扫或遗忘反向唤醒业务角色。

### 3.2 Executor 是唯一调度基础设施

窗口扫描、延迟重试和记忆工作均由 Kairo Executor 管理。不得为每个事件建立 timer，不得新增私有线程、线程池或独立的记忆调度器。周期扫描只负责发现可处理批次，不能把“每个周期必然调用模型”当作语义。

本设计不设置工具轮次、Agent 轮次、Token 或任务总时长预算。窗口是上下文安全和批量整理边界，不是限制 Mira 自主行动的 Harness 预算。

## 4. 事件从产生到进入记忆的生命周期

### 4.1 阶段 A：即时记录规范事件

事件生产者在发生行为时追加事件，并获得可审计的序号、时间戳和稳定引用。典型事件至少包括：

| 事件类别 | 例子 | 是否立即唤起记忆智能体 |
| --- | --- | --- |
| 外部输入 | 外部消息进入对外智能体 | 否 |
| 模型行为 | 决策、计划、选择工具、产生角色消息 | 否 |
| 工具往返 | 工具请求、结果、失败、取消 | 否 |
| 环境行为 | 观察、动作、验证 | 否 |
| 任务行为 | 任务创建、进展、终态 | 否 |
| 对外行为 | `publish_external` 请求、投递结果 | 否 |
| 记忆审计 | 批次领取、提案、提交、游标变化 | 由记忆协调器产生，不作为来源事件 |

规范事件追加失败必须对生产者和 Observer 可见。追加成功只证明事件已经进入证据链，不证明已经被压缩成长期记忆。

### 4.2 阶段 B：维护当前事项和可封闭边界

协调器根据事件序列和运行时状态维护“事项是否仍在进行”的判断。该判断不是让记忆智能体猜测，也不是仅依据某一个模型回复是否结束。

一个事项只有同时满足以下条件，才可以整体进入记忆整理候选：

1. 事项的开始、核心行为和结果事件均已写入事件存储；
2. 工具请求与工具结果已经成对，或已明确结算为失败/取消；
3. 需要验证的动作已经有验证结果，或已明确进入不可验证的终态；
4. 任务、决策阶段或对外发布动作已经有终态；
5. 没有正在执行的子事项仍引用该事项的未完成状态；
6. 事件顺序和来源分区可以形成稳定的 `[from_sequence, through_sequence]` 范围。

对于仍在进行的事项，允许把已经封闭的最老前缀提交为候选，但必须保留：

- 当前事项的身份和未完成状态；
- 后续模型推理仍需要的原始消息、工具结果和观察；
- 能够把前缀和后续事件重新关联的 provenance；
- 未完成事项不能被写成“已完成”或“已履行”的长期事实。

因此，窗口裁切的单位是“安全封闭事件段”，不是任意的单条历史消息。

角色结算点 `MiraAgentRoleLoopSettled` 之前的 `MiraAgentMessageScheduled` 必须有对应的 `MiraAgentMessageDelivered` 或 `MiraAgentMessageSkipped`，该结算点才能进入 Record；未结算消息会让候选保持未封闭，事件继续保留。该规则是显式状态证据，不是对工具、任务或验证状态的推测；跨任务/工具/验证的完整事项协调仍属于后续工作。

M48-05p 在不引入父任务或第二事件分区的前提下补上了已接线的角色→任务交接边界：共享角色
事件 session 中只把当前角色作为 sender 的 task handoff 纳入该角色的封闭判断；交接已
`Delivered` 后，必须在 canonical 事件存储中找到对应 `MiraTaskAgentSettled`，角色前缀才可
进入 Record。任务结算索引不可读时按未封闭处理。该判断同时用于回合即时 Record 和时间窗口
扫描，避免时间扫描绕过安全边界。它只证明已经接线的任务交接已经终态，不代表通用工具、
workflow 或验证事项都已建立统一跨分区协调；这些仍需后续真实来源范围和终态证据接线。

M48-05q 将时间窗口选段与即时判断合为同一次序扫描。角色消息的调度事件可能带发送方的
任务 ID，投递或跳过回执却不一定带该 ID，因此在共享 session 中按 `message_id` 配对，
而不是先按角色 task 过滤。对满足窗口条件的角色结算点，只有此前调度的相关消息和
已投递的任务交接均已结算，才把可整理位置推进到该点。后续未完成事项不撤销先前的
安全位置。时间窗口可先整理较早的完整回合，待任务结算证据出现后在后续周期补记；
当时的即时路径要求本轮结算点安全才开始整理（已由 §18 M48-05z 取代）。当时只扩大了
判断时的读取范围，任务分区何时并入角色 Record 见下文 M48-05s。

M48-05r 区分任务执行失败和任务结算失败。`MiraTaskAgentSettled` 在 Runtime 结算调用失败时
也会写入，此时携带 `settlement_error`，不能据此释放交接所在的角色前缀。执行结果为失败或
取消但已正常结算的任务则不阻塞整理。此处等待的是已投递给该任务的 `send_message` 交接；
按 [DEC-325](DEC-325-role-messages-and-continuity.md)，`create_task` 本身只返回启动回执，
不建立决策角色等待独立任务完成的关系。

M48-05s 将上述交接判断用到 Record 的实际输入。按 `message_id` 配对后，仅收集已投递给
目标任务的交接，截到最后一个安全角色结算点。每个目标只取同一 runtime 中该任务的精确
session/task 事件，截止首个不带 `settlement_error` 的任务结算（含）。跳过或尚未封闭的
交接、单独的创建回执都不贡献任务来源。任务先前的结算错误仍是原始执行记录，
行为摘要明确区分「结算失败」与「任务已结算、执行失败」，不将前者描述成已完成。
这只关联已有事件，不补造观察或验证，也不以任务结算代替独立动作或 workflow 的终态证明。

M48-05w 明确回执可以晚于发送回合的结算点。时间窗口扫描按调度位置归属消息，使用本次
扫描中可见的投递或跳过回执解除等待，不要求发送角色再次运行。回执只用于判断封闭，
不把角色整理范围延长到回执所在位置。投递到角色只表示入队，不要求接收角色完成；投递到
任务仍须有该任务的有效结算，且只有调度落在所选前缀内的交接才贡献任务来源。
即时整理仍只读到本轮结算点，尚未出现的回执留给后续扫描处理。

M48-05aa 区分「循环停止」和「动作效果已验证」。任务 AgentLoop 拿到非拒绝的动作回执后，
如果在产生有效验证结论前因取消、到期、无法观察或验证无效而停止，在现有 `LoopSettled`
的 `detail.unverified_action` 记录 `action_id` 与循环自身给出的原因 `reason`。行为经历将这两项
与循环终态一起交给 Record，不能把它解释为动作成功或已确认未生效。沿用既有动作日志和
`pending_actions`，不制造 `VerificationResult`，也不因失败任务无法再验证而卡住后续角色回合。
明确拒绝、没有取得回执和已有正常验证结论的路径不附带该字段。本项不推断缺失事件的结果，
不改变任务来源范围或恢复策略。

M48-05ab 补上没有消息交接的独立任务。决策角色成功调用 `create_task` 后，既有
`ToolExecuted.detail.created_task_id` 只记录启动回执中的任务身份，不复制参数或完整结果。
启动回执不阻塞决策回合，也不证明任务已结束。创建所在回合进入安全前缀后，窗口扫描用该身份
查找同一 Runtime 的成功结算证据；任务尚未结束时先整理决策回合，结束后即使没有新消息，也能
在下次时间扫描按原来源游标补记任务。已有角色发往该任务的交接沿用上面的发送方路径，跳过的
消息不算交接。只使用现有 Record，既不把任务流水塞回决策上下文，也不触发业务角色。

### 4.3 阶段 C：窗口触发记忆整理

记忆整理在以下任一条件满足且存在安全封闭事件段时触发：

#### C1. 上下文长度窗口

任一角色的近期历史或工作上下文接近/超过配置的长度或字节窗口时，协调器从最老处寻找安全封闭边界。超出窗口本身不会直接删除历史；它只产生一个“需要整理”的候选。

必须先保护：

- 当前正在执行的工具往返；
- 当前任务/决策/对外行为未结算的部分；
- 连续协议要求的完整工具轮次；
- 当前模型推理仍需保留的最小近期历史。

#### C2. 时间窗口

事件段达到“近期工作上下文”允许的时间跨度后，若事项已封闭，则进入整理候选。时间窗口不按每条记忆建立独立倒计时，也不等于记忆本身的自然遗忘期限；它只控制何时从工作上下文转入批量整理。

#### C3. 显式完成事件

对话活动、工具往返、任务阶段、验证阶段、对外发布尝试或自主承诺产生明确终态时，协调器可以在下一次批量检查中优先处理该事项。完成事件只使事项具备处理资格，不保证每次完成都立刻调用模型。

#### C4. 周期检查

由 Kairo Executor 管理固定周期或按现有事件通知触发的扫描，发现：

- 有未处理的安全封闭前缀；
- 之前失败且可重试的记忆工作；
- 长期积压导致工作上下文无法释放的批次；
- 需要恢复的持久游标。

扫描应尽量合并相邻安全事件段，避免每个事件产生一个记忆工作。没有可安全封闭段时，扫描只更新诊断状态，不唤起记忆智能体。

M48-05u：时间窗口和长度窗口共用 [DEC-333](DEC-333-memory-agent-multi-source-record-read.md)
的来源游标。扫描选中的结算点可能和上次相同，也可能早于长度窗口已整理的位置。若角色游标
已覆盖该点，且所有交接任务范围均已读完，则在分配作业前返回「已整理」，不启动 worker，
也不追加 `MiraAgentRoleMemoryTimeWindowRecorded`。仍有未读任务时继续补记；长度窗口遇到
已整理的安全前缀仍可按原规则释放历史。此判定只复用当前记忆工作已有的进度，不替代周期
扫描或提供跨重启去重。

## 5. `MemoryWorkBatch`：记忆智能体的实际输入

记忆智能体不接收零散的“记住这条消息”请求，而接收一个稳定身份的批次。批次至少包含：

```text
MemoryWorkBatch {
    MemoryWorkId work_id;                 // 记忆工作身份，不是业务 TaskId
    WorkEpoch work_epoch;
    source_ranges[];                      // 多个已授权规范事件范围
    // each range: runtime_id, session_id, optional task_id,
    // from_sequence, through_sequence, source_revision, event_time_range
    boundary_state;                       // complete / closed_prefix / protected_tail
    ordered_event_refs;                   // 完整顺序、摘要和稳定引用
    event_payloads_or_fetch_policy;       // 有限大小的模型输入材料
    behavior_experience_projection;       // 工具、观察、动作、验证、结算顺序
    current_mira_state_snapshot;          // 只提供整理所需的当前状态
    protected_current_context;            // 未完成事项的摘要/必要原文
    existing_memory_candidates;           // 供归并和旧事实覆盖
    memory_scope_allowlist;
    source_revision;
}
```

规则如下：

1. `MemoryWorkId` 是记忆工作身份；事件中的业务 `TaskId`、外部消息身份和角色身份只能作为 provenance，不能充当记忆工作的 owner。
2. 同一批次的事件必须保持时间和序号顺序；对话、工具、观察、动作、验证不能被重新拼接成互不相关的片段。
3. 事件载荷采用稳定引用、摘要和有界拉取，避免在多个事件和多个上下文中复制大体积截图等内容。
4. 当前未完成事项可以以受保护摘要提供给记忆智能体，用于避免把前缀错误解释为终态；未完成尾部不得被作为已完成事实写入记忆。
5. 批次可以跨越多个业务任务，由 `source_ranges[]` 明确列出各自的 runtime/session/task
   读取范围，并在协调器中证明顺序和归属；不得为了复用旧接口伪造一个父任务。来源列表契约
   与 identity 规则见 [DEC-332](DEC-332-memory-canonical-source-ranges.md)。
6. 同一事件范围和 `source_revision` 只允许一个有效批次版本；重试复用同一批次身份，不能产生不可去重的第二批次。

M48-05ad：仅有排序和序号不能区分相隔一秒与相隔一天的行为。内置 Record 将事件库追加时的
墙钟随对应事件提供给模型，使用可直接阅读的 UTC 日期时间，精确到毫秒。恢复事件沿用已存时间，
缺失时为 `null`，不以整理时间补齐。行为经历按 `event_index` 共享该时间，不复制时间线。
这不是事件正文所述事实的生效时间，也不改变 [DEC-270](DEC-270-context-time-annotations.md)
对话和任务上下文的近似时间标注。排序和引用仍使用原事件，不按展示精度重排。

## 6. 记忆智能体处理结果

记忆智能体对一个完整批次执行以下判断，而不是简单复制事件：

### 6.1 事项理解与分类

- 判断事件段描述的是事实、偏好、社会对象信息、Mira 自身人格/偏好、环境建模、技能、目标/承诺，还是一次行为经历；
- 判断是否值得形成长期记忆；
- 判断事件段中是否有多个可独立归并的记忆单元；
- 保留事件发生时间、有效时间和来源范围；
- 对未完成事项只输出“进行中”的候选或不输出长期事实。

### 6.2 压缩、归并和冲突处理

- 将完整事项压缩成可检索的陈述、摘要或结构化记录；
- 与现有记忆候选比较，合并重复内容；
- 对有时间属性且已更新的事实覆盖旧值，不能让旧值继续以同等有效性被召回；
- 对同一事项的多次观察保留必要的变化，而不是重复保存每次原文；
- 保留事件引用，允许从记忆结果回到原始证据。

### 6.3 重要性评分

由记忆智能体输出可解释的分量，至少包括已确认的：

- 独有值：越少见、越不可由其他记忆替代，分越高；
- Mira 相关度：越影响 Mira 自身状态、决策和长期行为，分越高；
- Mira 自身情绪状态：指 Mira 在该记忆状态时所处的情绪，不是外部说话者的情绪；
- 其他评分分量必须在产品决策和实现测试中明确，不能由模型私自增加并改变容量淘汰语义。

当前 Mira 自身情绪状态的生产来源尚未实现，因此不能用外部情绪、固定零值或模型猜测补造；缺失分量应按已存在分量重新归一化。

### 6.4 记忆智能体的输出

输出至少包含：

```text
MemoryAgentProposal {
    source_batch;
    memory_candidates[];       // 新建、更新、合并或拒绝
    supersedes[];              // 被新事实覆盖的旧记录
    citations[];               // 事件引用和时间范围
    importance_components;
    context_checkpoint;        // 可选，仅对应已安全封闭前缀
    protected_tail_disposition;
}
```

`context_checkpoint` 不是第二份长期记忆库。它是角色工作上下文的压缩替代物，必须能够引用已提交的记忆/事件范围，并且不能取代对未完成事项的原始上下文。

## 7. 统一提交顺序：Record、Compress、Recall

现有 `MemoryAgentService` 已有 `Recall`、`Record`、`Compress` 三类能力，但它们在统一生命周期中的职责不同：

### 7.1 `Recall`：上下文装配的读路径

`Recall` 在对外、决策或任务角色被唤醒并装配上下文时使用。它根据当前输入、角色身份和检索预算查询统一 `IMemory`，将相关记忆与仍保留的近期历史合并去重。

`Recall`：

- 不产生新的记忆工作批次；
- 不唤醒记忆智能体做整理；
- 不按社会对象创建独立对话历史；
- 不能把检索结果直接当作当前新事实写回；
- 在记忆被检索到时，按已确认的产品策略更新该记忆的遗忘时间，但不重置事件窗口游标。

### 7.2 `Record`：从完整事件段生成记忆候选

对 `MemoryWorkBatch` 先执行 `Record`：读取稳定事件范围，投影为行为经历，并由记忆模型输出候选、引用、分类和评分。`Record` 的结果必须经过现有来源去重、引用校验、范围授权和 `MemoryRecord.importance` 准入规则。

`Record` 成功只表示“候选已形成并通过基本验证”，不表示角色上下文已经可以删除。

### 7.3 归并/准入：统一 `MemoryConsolidator` 与 `IMemory`

通过 `Record` 验证的候选进入现有统一整理和记忆存储路径：

```text
Record proposal
  -> citation / scope / source deduplication
  -> MemoryConsolidator
  -> create / merge / supersede in IMemory
  -> durable memory audit
```

必须在统一记忆服务中完成，不允许角色运行时直接写 `IMemory`，不允许另建轻量记忆表。

M48-05ac：`Episode` 既可以记录运行时直接观察到的结算事实，也可以记录记忆智能体对经历的归纳。
后者必须有来源，沿用 Record 对当前事件页引用的校验，按 `Unverified` 保存，Recall 展示时标注
`[unverified]`。引用证明可追溯，不证明归纳正确；既不能把摘要提升为 `Observed`，也不能用
仅包含 “task completed” 的确定性记录代替摘要。统一类型策略允许有出处的未验证情节，保留原有
作用域和事实类规则，不另设开关或写入路径。确定性结算仍为 `Observed`。

### 7.4 `Compress`：工作上下文检查点

只有在长期记忆准入成功后，且存在安全封闭的历史前缀，才对该前缀执行 `Compress`。压缩输入必须保留受保护尾部，不能切断原生工具往返或正在进行事项。

`Compress` 输出的是工作上下文检查点，作用是让下一次模型上下文不必携带已处理的原始长历史；它不是长期记忆准入的替代品，也不能在 `Record` 失败时先行删除原始历史。

因此，推荐的同批次顺序是：

```text
Recall（角色被唤醒时，读已有记忆）
Record（完整封闭事件段 -> 记忆候选）
Consolidate（候选 -> IMemory）
Compress（已提交的安全历史前缀 -> 工作上下文检查点）
Context checkpoint commit
Advance source cursor
```

在首次实现中，如果 `Record` 已经包含了足够的完整事件压缩结果，仍不得把 `Compress` 和长期记忆记录混为一个状态；二者的输出、失败和恢复状态必须可区分。

## 8. 记忆提交后的系统状态

一个批次只有在以下顺序全部完成后，才可标记为 `Committed`：

1. `Record` 结果通过引用、范围、来源和重要性验证；
2. 新记忆、更新记忆和被覆盖旧事实已由统一 `IMemory` 持久化；
3. 记忆审计事件已经持久化；
4. 可选的工作上下文检查点已经成功写入角色上下文存储；
5. 批次的 `source_cursor` 已持久化推进。

随后：

- 角色上下文可以释放已被检查点替代的原始前缀；
- 当前正在进行事项的受保护尾部继续保留；
- 近期历史中仍有必要的信息继续保留，不能为了压缩强行清空；
- 后续角色唤醒通过统一 `Recall` 检索已提交记忆，并与仍保留的历史去重；
- 原始事件是否自然遗忘由统一事件/记忆保留策略处理，不因上下文释放而立刻物理删除。

上下文释放不是事件删除。只有统一遗忘策略在到期且满足删除条件时，才可以让原始历史随其索引一同清理。

## 9. 工作状态、失败、取消和恢复

### 9.1 批次状态机

```text
Eligible
  -> Claimed
  -> SnapshotCaptured
  -> Recording
  -> ProposalValidated
  -> MemoryCommitted
  -> ContextCheckpointed
  -> CursorAdvanced
  -> Released

Recording / Validation / Commit / Checkpoint failure
  -> PendingRetry or Blocked

Cancellation / shutdown before commit
  -> PendingRetry (source retained)

Irrecoverable source or authorization failure
  -> Rejected (source retained, diagnostic event emitted)
```

状态转换和批次身份必须持久化，且每个终态幂等。

### 9.2 失败时绝不丢候选

- 事件写入成功但记忆工作未提交：原始事件仍是待处理来源；
- 模型失败、processor 失败或 Executor 拒绝：批次保持 `PendingRetry`，错误和重试原因进入诊断事件；
- `Record` 成功但 `IMemory` 提交失败：不能推进源游标，不能释放上下文；
- `IMemory` 提交成功但游标推进重复：使用 `work_id + source range + source revision` 幂等确认，不能重复产生新的有效记忆；
- `Compress` 失败：保留已提交的长期记忆和原始上下文，稍后只重试上下文检查点，不重复要求业务角色处理事项；
- 未完成事项被取消：保留已发生事件，但只能以取消/未完成状态进入后续整理。

### 9.3 重启恢复

MiraRuntime 重启时按以下顺序恢复：

1. 恢复记忆工作身份、授权 epoch 和批次状态；
2. 恢复事件分区游标和未完成批次；
3. 校验事件范围仍属于同一 `source_revision`；
4. 对已提交但游标未推进的批次执行幂等确认；
5. 对处理到一半的批次从可重放阶段恢复，不假定模型副作用已经成功；
6. 对无法证明 owner、范围或授权仍有效的批次标记为 `Rejected`，保留来源并暴露诊断。

记忆恢复不得伪造业务 `TaskId`、外部 `SessionId` 或新的业务角色消息，也不得让旧记忆工作结果重新激活已完成/已取消的业务任务。

### 9.4 关闭

关闭顺序为：

1. 停止外部输入和业务角色产生新的记忆候选；
2. 停止协调器领取新的批次；
3. 协作式取消仍未提交的记忆工作；
4. 等待必要的有限提交完成并持久化状态；
5. 回收记忆服务和角色工作；
6. 由外部 owner 在非 worker 线程执行 Executor 最终 shutdown。

记忆 worker 不得等待自身 teardown。关闭期间无法提交的批次必须保持来源和 `PendingRetry` 状态。

## 10. 当前代码证据与未实现部分

| 结论 | 代码证据 | 当前事实 | 状态 |
| --- | --- | --- | --- |
| 角色已有规范历史截断 | `src/model/agent_role_runtime_context.cpp:43-60` | `bounded_history_json()` 按条目数/字节数删除头部，并尝试恢复完整协议 | 已实现，但不是记忆整理 |
| 角色已有记忆检索装配 | `src/model/agent_role_runtime_context.cpp:88-163` | `IContextRetriever::retrieve()` 结果加入角色 `context_items`，并与历史文本去重 | 已实现，属于读路径 |
| `offer_to_memory()` 不是完整记忆处理 | `src/model/agent_role_runtime.cpp:1080-1098` | 只校验摘要、追加 `MiraAgentRoleMemoryOffered` 事件和本地 `memory_context_` | 已实现证据记录，未接整理 |
| 记忆服务已有三种模式 | `src/internal/mira/memory_agent.hpp:206-251,392-435` | `Recall`、`Record`、`Compress` 和结果/句柄能力已存在 | 已实现接口，未形成 Mira 级编排 |
| Record 能读取事件并投影行为经历 | `src/context/memory_agent_jobs.cpp:443-532` | 现按 `session_id/task_id` 读取事件并调用 `project_behavior_experience()` | 已实现旧边界，需适配 `MemoryWorkId`/分区 |
| Compress 保护尾部且拒绝切断工具轮次 | `src/context/memory_agent_jobs.cpp:170-195` | 现有校验要求完整历史和 `protected_items` | 已实现局部约束 |
| 当前尚无窗口协调器 | `src/runtime/runtime.cpp:133-160`、`src/internal/mira/agent_role_runtime.hpp:54-70` | Runtime 装配业务角色，没有唯一记忆整理 owner/协调器 | 未实现 |
| 当前 owner 仍有历史注入路径 | `src/interaction/interaction_memory.cpp:1-100` | `InteractionCoordinator` 仍可注入 `MemoryAgentService` | 历史路径，不能作为新生产 owner |
| Mira 自身情绪生产来源 | 相关角色状态/计划代码尚未形成稳定来源 | 不能由外部情绪或模型猜测补造 | 未知/未实现 |
| 自主状态驱动的无事件思考 | 当前没有已接线的自维持状态触发器 | 不能在本决策中假定已实现 | 未实现 |

上述代码证据只证明局部能力存在，不证明端到端记忆闭环已经接线。

## 11. 明确不采用的路线

- 不在每次输入、输出、工具调用后直接唤起记忆智能体；
- 不把 `offer_to_memory()` 改名后当作完整接线；
- 不按社会对象创建独立对话上下文；
- 不让对外、决策或任务角色直接写长期 `IMemory`；
- 不把记忆智能体加入普通角色消息通信；
- 不为记忆整理建立第二个 AgentLoop、第二个事件库、第二个调度器或第二个记忆库；
- 不在 `Record`/`IMemory` 提交前释放原始历史；
- 不用历史条目数量截断替代事项边界判断；
- 不把上下文长度窗口当作 Mira 的行为预算；
- 不把“当前事项有已完成前缀”误判为整个事项已完成；
- 不在旧的 `TaskId` owner 契约未收敛前伪造记忆任务。

## 12. 实施前置与验收

本决策获得确认后，才进入实现切片。实现不得一次覆盖多个独立任务，第一切片应只完成稳定契约和最小端到端证据：

1. 定义并持久化 `MemoryWorkBatch`、批次状态、来源分区和游标；
2. 在 MiraRuntime 内装配唯一 `MiraMemoryCoordinator`，由 Kairo 管理扫描和记忆工作；
3. 将 `MemoryAgentService` 的 Record 输入从单一业务 `TaskId` 收敛到批次来源；
4. 验证一个完整工具往返或任务终态可以形成批次，未完成事项不会被裁切；
5. 验证 Record 失败、IMemory 提交失败、Compress 失败、Executor 拒绝、取消、关闭和重启恢复；
6. 在实现完成前保持 `ManagedConversation::open` 阻塞，不用临时入口掩盖缺口。

第一切片不包含 Mirage/Miracle 接线，不包含平台工具，不包含自主状态系统，也不宣称记忆遗忘、容量清扫和情绪来源已经完成。

## 13. 结论与置信度

- **高置信度事实**：事件即时记录、角色上下文截断、上下文检索、`MemoryAgentService` 的 Record/Compress/Recall 局部能力均已存在，但没有 Mira 级窗口协调和游标闭环。
- **高置信度设计结论**：记忆智能体必须处理完整的安全封闭事件段，而不是每条事件；事件保存和记忆整理必须解耦；上下文释放必须晚于记忆准入和游标持久化。
- **中置信度实现建议**：以 `MiraMemoryCoordinator + MemoryWorkBatch` 作为唯一编排边界，并复用现有 `Record`、`Compress`、`Recall` 和 `MemoryConsolidator`。最终批次分区字段和 processor 的生产装配仍需代码实现验证。
- **未知**：生产 `IMemory` 的最终装配来源、记忆模型 processor 的正式配置、事件分区的 canonical 持久化位置，以及 Mira 自身情绪状态的真实来源。

本决策已接受。当前允许进入最小生产接线，但不得把角色回合触发的 `Record` 误称为完整窗口协调器；
在窗口协调、持续事项边界、上下文裁切和恢复闭环完成前，不解锁对话服务的完整装配。

## 14. M48-05 角色回合接线验证（2026-12-21）

本决策的第一项真实功能切片已完成：`MiraRuntime` 是 `MemoryAgentService` 的唯一 owner，
`AgentRoleRuntime` 不拥有第二个记忆服务。对外和决策角色分别绑定一个 `MemoryWorkId`；角色回合
结算事件写入统一 `event_session_` 后，角色运行时通过 `MemoryAgentMode::Record` 提交完整事件页，
并消费 `more_pending` 后续页。Record 失败追加 `MiraAgentRoleMemoryRecordFailed`，不改变角色
自身结算。

代码证据：`src/model/agent_role_runtime.cpp` 的 `run_turn()`、`bind_memory_agent_service()`、
`record_role_memory()`；`src/runtime/runtime.cpp` 的 Runtime 自动接线；端到端测试
`tests/m48/m48_role_memory_recording_test.cpp`。测试验证角色结算事件到达 processor，并通过统一
`IMemory::query()` 找到确定性整理出的 `Episode`。

该切片仍未实现本决策定义的 `MemoryWorkBatch` 窗口协调、连续事项安全封闭判断、上下文裁切、
长期周期整理、稳定身份持久化恢复和 Mirage/Miracle 接入；这些保持为后续独立任务。
## 15. M48-05f 安全封闭前缀接线验证（2026-12-21）

本切片把“角色回合已结算”落实为一个可验证的事件边界，但不把它扩大解释为完整窗口协调器。
`AgentRoleRuntime::run_turn()` 通过 `append_event_receipt("MiraAgentRoleLoopSettled", ...)`
取得统一事件分区的 `session_sequence`，随后将该值作为 `MemoryAgentRequest::record_through`
提交给 Runtime 唯一持有的 `MemoryAgentService`。Record 的事件查询使用该上限，因此只处理结算时
已经存在的事件前缀；结算后追加的事件保持 pending，等待后续协调。

`record_through` 只能用于 `MemoryAgentMode::Record`，必须为正数；对已退休的工作，不能超过其已
登记的封闭上限。多页 Record 仍由既有 `more_pending` 继续消费，不改变事件分页、事件库、
AgentLoop 或 Executor owner。

代码证据：

- `src/model/agent_role_runtime.cpp`：结算事件通过 `append_event_receipt()` 获取水位；
- `src/model/agent_role_runtime_memory.cpp`：Record 请求携带 `record_through`；
- `src/context/memory_agent_jobs.cpp`：校验并将上限应用到 `EventSliceQuery::through_sequence`；
- `tests/m48/m48_role_memory_recording_test.cpp`：结算后追加尾部事件，验证当前 Record 只收到
  结算前缀。

本切片仍未实现窗口长度/时间扫描、持续事项边界识别、上下文裁切、长期周期整理、稳定身份
持久化恢复、记忆工作重启恢复或 Mirage/Miracle 接入。

## 16. M48-05g 统一安全封闭前缀协调入口（2026-12-21）

角色运行时不再自行构造和消费多页 `MemoryAgentRequest`。`MemoryAgentService` 新增
`record_closed_prefix()`，作为当前已证明安全封闭事件前缀的唯一 Record 协调入口：调用方只提供
`MemoryWorkId`、授权写入 scope 和结算事件的 `SessionSequence` 水位；服务内部统一构造 Record
请求、复用 `record_through`、消费 `more_pending`、检查取消/截止状态并回收 Executor 任务结果。

该入口只协调已知封闭前缀，不负责发现长度/时间窗口，不判断持续事项边界，不裁切角色上下文，
不推进新的长期游标，也不实现遗忘、容量治理或重启恢复。因此它是 M48-05f 安全水位接线的
最小收敛，不是完整 `MiraMemoryCoordinator` 的替代品。后续真正的窗口协调器可以复用该入口，
而无需让角色运行时重新维护一套 Record 调度逻辑。

## 17. M48-05h 长度窗口触发切片（2026-12-21，历史决策）

M48-05h 首次把角色历史窗口接入统一 `MemoryAgentService::record_closed_prefix()`。该切片曾以
256 条目/256 KiB 作为代理阈值；该代理不具备模型上下文语义，已由 M48-05i 替换。

## 18. M48-05i 实际上下文 admission 水位（2026-12-21）

角色历史长度不得由 `ModelInputItem` 数量或 JSON 字节数代表。每次真实模型请求都必须经过现有
`ModelContextAdmission`，由它统一估算完整组装请求及工具/供应商开销；`ConversationLoopResult` 保存
最后一次真实 admission 和请求前历史快照。角色运行时只依据 admission 的
`checkpoint_recommended` 触发 Record，明确不把上下文容量误称为 Harness 行为预算。

Record 成功后，角色运行时使用同一 admission 的逐项 token 估算释放最早的完整协议前缀，目标回到现有
trim 水位。它不再从角色运行时伪造一个缺少 system prompt、工具 schema、上下文候选和供应商开销的历史
专用请求，也不新增第二套 token counter。Record 失败不裁切原始历史；检查点持久化不再隐式套用条目数或
JSON 字节数上限。

M48-05x：工具协议完整不等于对话完整。长度窗口释放时只在较早回合的最终回答之后切分，
不能只删问题、留下孤立回答，也不能从一轮的工具调用中间开始保留。最近一轮的来信、
工具往返和回答一起保留；没有可释放的完整旧回合时，不为达到 trim 水位强行清空前文。
使用已有角色输出标记和请求历史，不另建回合索引，不改变 Record 的触发条件。

M48-05z：长度窗口触发时，未结消息只推迟它所在的回合及后续部分，不阻塞此前已结束的
回合。与时间窗口共用同一个选段结果：Record 截到 `closed`，释放历史最多到对应的
`history_end`，扣除之前已释放的项数后，再按本次请求的 token 估算选择完整旧回合。
即使仍高于目标水位也不越过这个位置。没有已结束的前缀时只记录延后；没有可定位的
历史位置时不释放。此规则不依赖时间扫描开启，不为等待回执另设调度器。

代码证据：`src/model/conversation_loop.cpp` 在真实 `ModelGateway::infer()` 返回后保存
`PreparedModelContext` 和请求前历史；`src/model/agent_role_runtime_context.cpp` 的
`role_memory_window_ready()` 读取真实 checkpoint 水位，`release_role_history_window()` 使用同一
admission 的 `item_audit` 释放完整协议前缀；`tests/m48/m48_role_memory_recording_test.cpp` 将模型上下文
和输出上限显式收小，验证 token 水位触发及成功释放。

本决策不实现时间窗口。时间窗口候选发现仍属于后续 M48-05j：使用 `EventEnvelope.timestamp`，由 Kairo
周期任务统一扫描，不为每条事件创建独立倒计时；自然遗忘、容量治理和宿主接线也不在本切片内。


## 19. M48-05j：时间窗口候选发现与周期触发（2026-12-21）

本切片把 C2/C4 的“发现候选”落到 `AgentRoleRuntime`，但不把它扩大成完整记忆协调器。

- `AgentRoleLoopConfig::memory_time_window` 是明确的墙上时钟跨度；`memory_time_scan_interval` 是扫描周期。两个值未配置或为零时，不启动扫描，不凭空选择产品默认时间策略。
- 扫描由现有 Kairo 管理的周期 timer 执行。它按角色任务的事件分区查询 `MiraAgentRoleLoopSettled`，以 `EventEnvelope.timestamp.wall < now - memory_time_window` 作为候选条件，并选择最新的已结算事件水位。
- 只有已经结算的事件才能成为 `record_through`；正在进行的角色回合、结算之后追加的事件和没有可靠时间戳的 legacy 事件不会被截断到该批次。
- 候选交给既有 `MemoryAgentService::record_closed_prefix()`，不新增第二个 Record 路线、第二个 AgentLoop、每事件独立 timer 或宿主侧记忆调用。索引读取不可用时只回退到同一 session 的顺序读取，不改变时间语义。
- 本切片只发现并触发 Record，不负责持续事项边界识别、上下文历史释放、自然遗忘、容量治理、重启恢复或宿主接线。

当前代码：`src/model/agent_role_runtime_memory.cpp` 的 `find_role_memory_prefix()` 根据结算时间和未结交接选段，`scan_memory_time_window()` 复用 `record_closed_prefix()`；`start_memory_time_window_scan()` 使用 Kairo 周期 timer；`src/model/agent_role_runtime.cpp` 在关闭时先停止并等待该 timer。

验证记录（2026-12-21）：`mira_m48_role_memory_time_window_test` 通过，覆盖结算事件在时间窗口后触发 Record、结算后尾部事件不进入批次以及关闭回收周期任务。

### M48-05y：时间窗口整理后的工作历史释放（2026-12-21）

时间扫描按**实际完成整理的结算点**释放旧回合，不能按扫描时最新的回合裁切。角色结算记录
`history_end`，表示本次角色运行期间已释放项数加上当前历史项数；它只用于定位历史，不作为
时间或 token 阈值。未结交接将可整理位置退到更早的结算点时，历史位置也随之退回。
两个窗口共享已释放项数，避免重复删除。角色重建后使用新的事件分区，不跨分区比较位置。

仅在角色空闲、Record 已成功或游标已覆盖所选位置时，才在完整回答之后释放前缀，至少保留
最近一轮。角色忙时不修改运行中的历史，下次扫描再尝试，不为此重跑已完成的记忆工作。
先写入裁切后的角色检查点，写入失败保留原历史。释放不删除原始事件，不引入新的计时器、
记忆作业或模型请求，也不代表已完成 §7.4 的模型压缩或跨重启游标恢复。

## 20. M48-05l：任务与角色结算事件的行为经历投影（2026-12-21）

已存在的角色运行时和任务运行时分别写入 `MiraAgentRoleLoopSettled` 与
`MiraTaskAgentSettled`。本切片将这两类终态事件与 AgentLoop 的 `LoopSettled` 一样纳入
`BehaviorExperience`，让记忆 Record 的模型输入能够看到“行动/工具/验证 -> 角色或任务终态”的完整
顺序。`MiraTaskAgentSettled` 还必须携带可解析且与事件 `task_id` 相同的 `task_id`，否则投影失败。

代码证据：`src/model/behavior_experience.cpp` 的 recognized/project 分支；
`tests/m36/m36_memory_agent_test.cpp` 覆盖三类结算事件的顺序和摘要。

本切片不改变 Record 的事件读取范围。当前 `MemoryAgentService` 仍按绑定工作对应的
`AgentLoopSpec.task_id` 读取事件，因此任务事件跨角色事件分区的协调、未完成动作/验证的封闭判断、
上下文裁切和持久游标仍未完成；不能把本切片解释为跨任务记忆整理已经接通。

## 21. M48-05m：统一事件分区与任务终态证据审计（2026-12-21）

本次只做代码证据复核，不新增生产抽象或临时接线。结论是：当前实现尚未形成可以安全读取“角色事件 + 多个任务事件”的 canonical 记忆来源，也没有足够证据把角色回合结算当作所有内部事项均已封闭。

### 21.1 已确认的分区事实

| 事实 | 代码证据 | 结论 |
| --- | --- | --- |
| 对外/决策角色的事件 session 是角色运行时自行生成的 | `src/model/agent_role_runtime.cpp:95-122`：构造时 `event_session_ = SessionId::generate()`，两个 `AgentLoopSpec` 共用该 session，各自拥有独立 task ID | 角色事件形成一个独立 session/task 分区，不能假设它就是宿主任务 session |
| 任务 session 来自绑定环境 | `src/runtime/runtime.cpp:322-330`：无显式 session 的 `submit_task(TaskSpec)` 转发到 `environment_session`；`src/runtime/runtime.cpp:421-424` 将该值写入 `TaskSnapshot.session_id` | `TaskSnapshot.session_id` 与 `AgentRoleRuntime::event_session_` 没有正式绑定关系 |
| 任务 AgentLoop 使用任务自己的 session/task | `src/model/task_agent_runtime.cpp` 的 `start()` 将 `TaskSnapshot` 的 session/task 写入 `AgentLoopSpec`；`settle_task()` 以同一 session/task 追加 `MiraTaskAgentSettled` | 任务事件不会自动进入角色 MemoryWork 的读取范围 |
| Record 仍是精确 task 读取 | `src/context/memory_agent_jobs.cpp:469-493` 设置 `EventSliceQuery.session_id` 与 `task_id`，并拒绝返回不同 task 的事件 | 现有 Record 不能跨 task 读取，不能把两个业务 task 拼成一个批次 |
| `MemoryWorkSpec` 在本切片前只表达单一 session 分区 | `src/internal/mira/memory_work.hpp:24-33` 的 `source_partition` 类型为单个 `SessionId` | 该契约还不能表达 canonical session 下的多个 task 子分区 |

### 21.2 任务终态证据的边界

`TaskAgentRuntime::run_task()` 先等待现有 `AgentLoop::run()` 返回，随后投影阶段状态，再由 `settle_task()` 调用 `complete_task()`，最后追加 `MiraTaskAgentSettled`。因此该事件可以作为“该任务 AgentLoop 已返回且任务结算路径已执行”的证据，但不能单独证明：

- 所有 `ActionPrepared` / `ActionDispatchStarted` 都有 `ActionReceipt` 或明确的不确定性终态；
- 每个需要验证的动作都已有 `VerificationResult`；
- 所有 `WorkflowRunStarted` 都已有对应 `WorkflowRunSettled`；
- 该任务之外、但仍被角色事项引用的子事项已经结束；
- `complete_task()` 失败时任务状态已经进入终态。

`WorkflowRuntime::emit_run_settled()` 虽然会为 workflow task 追加 `WorkflowRunSettled`，但当前没有协调器将 workflow、ActionJournal、VerificationResult 和角色/任务结算事件合并成一个可证明的安全前缀。

### 21.3 实施结论（M48-05m 审计时点）

本项保持未接线是有意的，而不是遗漏：

1. 不修改 `MemoryAgentService::Record` 让它静默放宽 task 过滤；
2. 不把角色 `event_session_` 强行替换为宿主 session；这会改变既有事件身份且不能解决多 task 读取；
3. 不伪造父 `TaskId`、第二 owner、第二事件库或第二 AgentLoop；
4. 后续真正的 canonical 来源协调必须先定义可持久化的多分区来源范围，再实现工具/动作/验证/workflow 的显式终态折叠，最后才能复用现有 `record_closed_prefix()`。

因此 M48-05 仍阻塞在“跨任务来源协调与完整事项安全封闭判断”，而不是继续添加另一条临时 Record 路径。

代码审查验证：上述文件与调用关系已复核；`python3 tools/check_docs.py .`、`python3 tools/check_architecture.py` 和 `git diff --check` 作为本切片完成验证。

后续状态（M48-05s）：§4.2 所述已投递任务交接已按 DEC-332/333 的精确来源接入 Record。
§21.2 中独立动作、验证与 workflow 终态仍未统一判断，不能据此宣称完整事项协调已完成。

## 22. M48-05ae：让记忆智能体知道任务的原始目标（2026-12-21）

创建任务的决策回合可能已经整理完毕，任务分区的 `task completed` 又没有说明完成的是哪件事。
在 `MiraTaskAgentSettled` 中将任务实际认领的 `goal` 与 `outcome` 放在同一条证据里，独立任务与
收到交接的任务均沿用 §4.2 的来源和 §5 的事件引用。目标仅表示原始意图，不代表后续调整或达成证明。
不复制工具参数包或约束，不在经历摘要中再拼一份目标；命中既有默认敏感标记时省略目标，保留结算。
不为此回查已裁切的决策上下文，不改变窗口、结算判断或长期记忆的验证等级。

## 23. M48 内部闭环（2026-12-21）

按维护者确认的里程碑范围，Record 产生的带来源摘要本身就是可召回的压缩结果。保留最新完整回合、
显式保留项和未完事项，不对同一窗口再做一次模型摘要。业务角色用同一 IMemory 的 Agent 范围检索，
只将候选送入已有上下文准入；检索本身不启动记忆模型、也不发送消息。任务在开工时按目标取回相关记忆。

任务整批工具回执或明确的动作验证是阶段结束，不等于任务完成；时间窗口可推进到该处，不越过后续未决动作。
任务终态仍由原结算决定。稳定 RuntimeId 下固定角色事件分区和角色来源，检查点同时保存历史绝对偏移。
持久 Record 复用原事件库按来源保存处理进度，增长的结束位置不改变来源身份。重开后的时间扫描继续补记，
不重放工具。不建立宿主补记队列、第二历史或第二套计时器。六类记忆策略和遗忘容量属于 B05。

## 24. B05-01b · 选记先于写入（2026-12-21）

窗口进度回答“接下来从哪里读”，不能证明某个事项已写入。持久 Record 在普通选记后、首次写入前，
将分项身份、内容、评分、引用的原事件坐标与本次各来源的结束位置固定在敏感工件中。沿用记忆控制分区登记引用，
不把正文写入进度日志。各项仍走原归并策略；固定的变更号用于认回 SQLite 同事务写入凭据，不将模型候选升级成不可变的交付事实。

重开先从未结登记核对分项，再处理新窗口，不以重新请求模型、重新分页或重投输入作为补记依据。
已写不重做；缺少任一引用时该项暂不写入，其他完整项可以写入。各项都有结果才结清来源进度、释放临时工件。
沿用原记忆服务与 Executor，不引入补记服务、独立调度或宿主入口。这里的依据是 Record 已接纳的来源事件，
不替代各领域对原始载荷及权限的核验。受管部署的清理顺序见 [B05-05q](../plans/b05-memory.md#b05-05q) 和 [DEC-298](DEC-298-memory-continuity.md)。准备凭据只用于回收未登记的临时工件，不能作为正式选记或推进水位的依据。来源身份吻合且注入正文已清空时，放弃该候选。其他来源缺失仍保持待补。

## 25. B05-01c · 任务结算后的补记触发（2026-12-31）

角色历史按时间整理可以关闭，已结算任务的 Record 重试仍由同一 Kairo 周期任务负责。配置了正扫描间隔时沿用该间隔，否则每秒检查一次待补绑定。只有时间窗口与间隔均为正时才扫描角色历史。周期任务沿用既有取消、关停和错误事件路径，不依赖来信或遗忘清扫。

任务先关闭业务投影，首次 Record 尝试结束且未释放绑定时才向维护扫描公布结算水位，避免首次提交与重试抢占同一工作。补记只处理原任务、原范围、原水位，成功后释放绑定。测试见[正式服务](../../tests/m48/m47_managed_tasks_test.cpp)与[绑定释放](../../tests/m48/m48_memory_multi_source_recording_test.cpp)。未进入持久选记阶段的失败绑定仅在本次运行中保留，跨进程恢复不在此项验证范围。

## 26. B05-06e · 已存记录的缺分续评（2026-12-31）

本轮暂缓接入 §6.3 的真实自身情绪。按 [DEC-298](DEC-298-memory-continuity.md) 的版本 1 处理独有性和 Mira 相关度。原页恢复按 §24 的选记凭据执行。已存记录即使缺分也能结清原页并释放工件，续评依据保留在记录中。

沿用 §25 的维护周期和记忆作业生命周期。在已结算任务补记之后检查缺分记录，模型工作交给现有 kairo worker。只补评分，不推进事件水位，不需要原任务绑定或另一份选记工件。关闭时停止生产，取消并回收在途作业。见[接口与退避](../api/memory-agent.md#长期缺分续评)和[验证记录](../plans/b05-memory.md#b05-06e)。

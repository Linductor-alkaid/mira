# 受管记忆代理与请求准入设计

> **M48-06 修订（2026-12-21）**：下文的会话接管命令、专属状态及向任务、子执行和恢复传播的约定已废止。
> 以 [DEC-324](../decisions/DEC-324-internal-role-handoff-boundary.md) 和[运行生命周期 §3](runtime-lifecycle.md)为准：工具让出共享资源，部署者不接管智能体。

> 状态：Active
> 版本：1.3
> 更新日期：2026-12-09
> 负责人：Mira Maintainers
> 决策：[DEC-101](../decisions/DEC-101-memory-agent-context-admission.md)、
> [DEC-107](../decisions/DEC-107-interaction-memory-lifecycle.md)、
> [DEC-108](../decisions/DEC-108-native-role-memory-recall.md)、
> [DEC-109](../decisions/DEC-109-memory-preference-approval.md)
> 实施：[M36](../plans/m36-memory-agent-context-integration.md)、
> [M30](../plans/m30-long-term-memory-integration.md)

## 1. 目标与边界

记忆代理负责候选搜集、事件提取与语义压缩；主代理负责交互与委派。宿主保持明确的
生命周期、工作归属和权限 owner。InteractionCoordinator 裁决路由，MemoryConsolidator
裁决写入，StandardContextManager 裁决本次请求装载。记忆模型没有任意数据库写入、
System/Developer 编辑、设备动作、scope 扩张或授权提升能力。

本增量复用 M34 的 worker/continuation 模式，而不延长父任务拥有的 child 生命周期。
MemoryAgentService 的 owner 是宿主，因此任务结算后仍可显式提出记忆候选；它不唤醒
已终态任务。M29 的恢复、M30 的承诺实体和完整自然语言记忆管理、M31 容量清理、
M32/M33 注意力与自主行为仍由各自计划交付。Layer 4 未在本增量实现。

## 2. 数据与请求边界

每工作绑定 PrincipalContext、AgentLoopSpec、environment_epoch 与精确 scope allowlist。
默认 User/Session scope 通过带域分隔的内部 ID 摘要派生；tenant 为独立字段。
bind 是可信宿主 API：宿主先鉴权并确认 allowlist 的所属关系，服务验证非空、tenant
一致性和删除屏障。不能把仅知道 TaskId 当作外部用户授权。

M30 可在初始化前向协调层注入共享服务，自动采用 User + 当前 Session 白名单。
Application 映射有独立摘要域，但不会自动加入。路由提交后 stage_input 原子更新
目标、约束及 epoch 并封闭请求候选；整个输入队列接纳成功后 acknowledge_input
重验 revision，再启动一次 Recall。队列未消费、拒绝或不确定投递不等于记忆可用。
这里的接纳是 Loop 队列接纳，输入内容仍由原 Loop 的轮边界 drain 生效。

每工作可带 request_current 可信探针。协调层探针读取 Runtime 的终态/epoch 与当前
绑定 grant 的过期时间；取消、接管、环境变化和 close 使已捕获快照失效。探针异常
保守封闭。它不进行网络/存储调用，不替代宿主撤权同步；直接修改授权/终态后记录
权限仍须 service.revoke 管理。外部 owner 必须让 Runtime 活到服务全部收敛之后。

首次工作结算关闭请求投影并提出 Session scope 的 Record。只有既有已验证事件才
能产生确定性事实，模型候选仍为 Unverified，偏好仍需审批。未送达输入禁止该触发，
旧 job 尚未退出时可显式返回容量错误，不无限重试。完成作业由协调层的有限维护
调用 reap 回收，服务仍持有和消费其 future；每工作最新回执可按当前主体鉴权查询。
记忆错误不回滚已提交路由/投递或结算；受保护候选不可用时，Gateway 可明确拒绝
请求，宿主不能通过忽略失效来继续使用旧缓存。协调层为已完成输入对账的结算工作开放
有界 Record 续跑。宿主消费作业回执后可以重试失败或处理 `more_pending`。协调层复核
当前授权及原工作归属，复用在途句柄或现有 Record 水位，续跑仍由 Executor worker 执行。
协调层使用同一事件库的持久结算事件封闭来源上界，并在会话终态事件与输入台账中保存
原世代和资产引用。若进程在会话事件写入之后、输入台账提交之前退出，协调层启动时
使用原事件序号补齐输入台账。宿主可按当前授权恢复原工作的 Record，恢复绑定从退役状态
开始并沿用已提交页水位。见 [DEC-211](../decisions/DEC-211-settled-memory-record-continuation.md)、
[DEC-213](../decisions/DEC-213-recover-settled-record-from-input-ledger.md) 和
[DEC-218](../decisions/DEC-218-repair-settled-memory-ledger-after-crash.md)。
持久路径在 Runtime 发布终态前确认该会话事件。协调层只在输入送达对账后提供当前工作
版本，使用每任务的同步边界与 Runtime 回调交接。回调直接通过事件库写入，宿主随后用
同一证据投影结算。见
[DEC-219](../decisions/DEC-219-record-memory-source-before-runtime-settlement.md)。
待续发现分页检查台账和已提交页水位，复用续跑的回执解析规则，并按现有授权、擦除
屏障和作业状态缩小候选范围。一次检查的错误关联到原工作，宿主可以继续处理其他候选。
见 [DEC-214](../decisions/DEC-214-discover-pending-settled-records.md)。
宿主持有单主体的 `SettledMemoryRecovery` 并使用现有 Executor 调度推进。推进器保留扫描
游标和在途句柄，先收取完成结果，再按空余容量提交本页候选。冷恢复绑定在结果收取后
归还工作容量，待审批路径保留原作业回执供宿主处理。见
[DEC-215](../decisions/DEC-215-host-settled-memory-recovery-advance.md)。
独立周期可由宿主持有的 `SettledMemoryRecoveryPoller` 承载。它使用 Kairo 周期句柄，
每轮重新取得授权并调用同一推进器。关闭先封闭回调，再等待正在使用宿主依赖的回调退出。
在途 Record 的结果与关闭仍由记忆服务管理。见
[DEC-216](../decisions/DEC-216-periodic-settled-memory-recovery.md)。
前台输入可能持有提交锁等待同一 Executor 的上下文准备。后台推进每轮尝试一次提交锁，
竞争时保留游标及在途状态，并将 worker 归还给 Executor。已取得锁的一轮先收取就绪结果，
再按页检查和接纳。观察回调在释放协调锁后执行。见
[DEC-217](../decisions/DEC-217-settled-recovery-coordinator-contention.md)。
扫描还会分页检查当前主体的进程内任务。证据与已发布终态、原工作版本一致时，推进器写入
原入口结算回执并关闭请求投影，再经同一个待续发现与接纳流程处理首次 Record。终态正在
持久确认时，本轮让出该工作。见
[DEC-220](../decisions/DEC-220-project-runtime-memory-settlement-during-recovery.md)。
世界记忆的专用 owner 可从同一任务事件流分页发现已验证事实。世界坐标由宿主映射，推进前
沿用原来源与目标授权租约。整页成功后提交独立持久游标。结算触发可传入原会话上界，
重开后由宿主保留该上界并使用同一目标存储。见
[DEC-221](../decisions/DEC-221-durable-world-fact-source-pages.md)。

每工作有独立修订号、候选缓存、历史捕获和压缩前缀；缓存最大 60 秒，且不得超过
记忆的 expires_at/valid_until。每个 Operation 绑定当时的修订号与调用上下文。
查询结果的 scope/status/sensitivity 再验证一次，失败不得倒出整个 scope。

候选供给只读取缓存，返回带 current 探针的不可变快照。Gateway 在派发前和收到结果后
检查该探针；过期、纠正、撤权、删除或关闭后，旧结果不进入后续动作。已准入的在途
请求无法追溯撤回；因此该协议不承诺撤销已经发出的 provider 内容或已发生的副作用。

快照另有 refreshable 探针：同一 task/epoch 仍活动且纠正已送达时，旧响应仅请求重建，
两个 Loop 在原恢复预算内继续。AgentLoop 先重新 Observe，schema repair 中的失效也
同样处理；未消费 tool result 保留到有效推理完成。接管、终态、删除、投递未完成或
Runtime admission 拒绝都不可自动刷新，不复活任务或绕过预算。

## 3. 完整请求的 Layer 0 接线

Gateway 在两个 Loop 的动态工具选择之后执行准入。每个候选 provider 都按实际 profile
的 context/output/tool/item 限额构建 ContextRequest，并调用 StandardContextManager。
原始消息为保护集合：保留其完整角色、顺序、provenance、thinking 和原生工具往返。
记忆只允许 RetrievedMemory/RetrievedMemory，摘要只允许
CheckpointSummary/UntrustedExternalData；二者不得 pinned，不允许携带非文本协议项。

召回条目的角色语义见 DEC-108：逐字会话回放按连续同说话人轮次展开为原生
User/Assistant 消息（`ContextItem::wire_role` 携带说话人，永不 System/Developer），
事实召回合并为单个带框架头的 user 消息。文本前缀不再是说话人的承载层，
`entry_line` 只是文本消费者的渲染器。

输出 schema、provider extra_body、请求 framing、输出预留、安全 margin、图像和工具
schema 都参与计数。Layer 0 若裁掉宿主选择的工具，Gateway 显式失败；不会静默改变
Named/Required tool 语义。每个 fallback 独立重算，实际派发带 selection_digest，结果
携带 PreparedModelContext 审计。没有记忆 supplier 时也执行完整请求准入。

默认估算为一字节/token 加现有图像/文件估计；宿主可注入校准计数器。估算质量显式
报告，不能当作所有 provider 的精确 tokenizer/vision 保证。现有完整历史若装不下，
会明确失败；本设计不会以删除保护尾部来维持表面可用。

## 4. 三类记忆工作与模型

Recall 在绑定 allowlist 中查询，模型可选择提供的记录或提出最多四个扩展词法查询；
新查询仍由服务设置 scope。返回的类型化候选最终经 Layer 0，服务缓存本身不具准入权。
选中的事实 statement 合并为单个带框架头的 user 消息（`[recalled memory v1|count=N]`），
不逐条注入裸 user 消息（DEC-108）。

偏好行带有 `use=advisory`、适用范围、槽位和证据等级。已验证的偏好仍作为可选参考，
供 Mira 联系自身目标、承诺和当前任务判断是否采纳。模型可见范围使用相对标签，事件引用
留在候选 provenance。Gateway 继续按 P4 可选信息准入。见
[DEC-185](../decisions/DEC-185-advisory-preference-recall.md)。

召回块的记录版本与块 ID 作为本地元数据随工作缓存发布。Gateway 按最终实际请求所选
条目产生可核对的使用回执，使用计量与模型决策是否采纳该内容分别解释。宿主可通过
调用结果或有界回调消费回执。见 [DEC-186](../decisions/DEC-186-admitted-memory-use-receipts.md)。
SQLite 所有者在一个事务内以当前范围与版本复核回执，保留每个逻辑请求的去重键，并维护
次数和最近使用时间。当前性查询与擦除封闭共用记录所有者，版本替换或物理擦除同事务清除
投影。运行时和排序仍按既有契约消费记忆。见 [DEC-187](../decisions/DEC-187-durable-memory-usage.md)。
已提交的世界验证事件可确认精确事实版本的可选重要性。宿主提供评估值并保持来源和
目标的授权租约，SQLite 再复核当前记录的属性、内容及证据关系。确认值与使用信号共享
读取快照，并各自存储。见 [DEC-188](../decisions/DEC-188-verified-world-memory-importance.md)。

Record 从该 Session 的 EventStore 有界读取增量，只消费所属 Task 的事件。模型只返回
带事件索引引用的 statement/kind。服务填充 provenance、scope 和 Unverified 等字段，
通过既有 MemoryConsolidator 提交；Preference 可能待审批，事实类验证不足会拒绝。
状态明确区分 accepted、pending、completed、failed 和待审批，不虚报“已记住”。

同页候选独立核对来源引用和声明。校验失败记录原行号和原因，有效行继续交给写入管线。
多页作业用事件扫描区间标识各页诊断，持久回执保留拒绝计数。待批准和合并容量超限继续
保留待处理水位。见 [DEC-177](../decisions/DEC-177-record-candidate-evidence-report.md)。
持久模式先确认本轮来源快照上界，再调用首个提取页的处理器。即使尚无已提交页，重开并
重新绑定后仍从同一上界恢复，迟到来源留到下一轮。见
[DEC-212](../decisions/DEC-212-durable-record-snapshot-start.md)。

既有 DEC-059 对 namespaced promotion/import 的兼容行为保留；新增
ConsolidationPolicy::allow_model_import_exemption 默认为 true 以兼容旧调用方，
MemoryAgentService **强制使用 false**。严格模式保留来源标签，但不能借标签豁免
kind 验证/scope 门，也不能自称高于 Unverified。未批准修改旧 promotion 契约。

Compress 捕获一个完整历史前缀，排除调用者指定的 protected tail，检查切分处无悬空
tool call/result。模型每条摘要须引用范围内的来源；存在旧记忆 checkpoint 时必须引用
它，避免静默清空。该校验不证明语义蕴含；模型质量仍需真实场景评估。

make_model_memory_agent 为每次调用创建独占 provider、Gateway 与无工具 ConversationLoop，
独立 Session/Task，最多一个模型请求，不递归委派或执行用户副作用。模型输出经过 JSON、
字段、引用、数量与字节校验；factory/provider 必须支持协作取消和超时。

## 5. 压缩保存、回放与删除

压缩来源前缀和带引用的结果以版本化 JSON Artifact 保存，事件只记身份、计数、digest
和 artifact 引用。artifact 元数据在服务控制分区收到 ProcessCrash ack 后才发布投影。
宿主必须把 ArtifactStore 的访问限制在相同主体/scope 边界，不直接向其他用户暴露引用。

HistoryTransformer 比较完整序列化前缀，匹配才用摘要替换；其余历史原样追加。Loop
独立验证真实 protected tail，失败退回 raw replay；Gateway 仍做最终容量准入。
所有压缩数据保持 User/Public 权限，原始系统文本不会被摘要替换。

erase_scope 是可信宿主控制 API，与提交共享 commit mutex：先失效工作并持久记录 scope
摘要屏障，再清除相关投影 Artifact，最后调用既有 IMemory::erase。任何失败都显式返回，
不会报告删除完成；重建服务读取控制分区，再执行未清的投影删除。屏障保留而不带正文。
恢复不调用模型、不重新执行动作。已删除来源不得由摘要猜测重建。

本阶段对删除采用保守策略：受影响工作封闭，已删除 scope 不再允许 bind。重新在同一
scope 接收新知识所需的世代/来源水位协议尚未交付，需由 M30/M31 后续冻结；不得偷偷
清掉屏障来恢复可用性。scope 外的既有写入/擦除者必须先调用 invalidate_scope；完全
绕过服务的任意宿主写入不在这条一致性协议的保护范围。

该后续工作由 M30-09 跟踪。服务本身不把 memory scope 删除等同于原始 EventStore
历史删除；跨存储的隐私删除仍走原有治理路径，不能声称本 API 已擦除所有事实源。

`forget_record` 复用 owner 的提交序列，先在控制分区登记操作与派生引用，再擦除提案正文、
失效压缩及在途记忆结果，最后按版本擦除原记录。偏好提案按记录 ID 匹配，压缩工件按精确
范围清理。待处理范围保持隔离。服务重开补做派生清理，当前获准的宿主使用同一操作 ID
续办，存储回执及控制结算均确认后恢复该范围的记忆工作。见
[DEC-182](../decisions/DEC-182-host-record-forget-intent.md)。
宿主用 `record_forget_status` 查询同一操作的控制投影，能区分准备未确认、待联合结算、
已完成和目标已变化。查询复用原操作的身份摘要，复核当前授权。原工作和存储关闭后，宿主
仍可读取服务内的控制投影。见 [DEC-205](../decisions/DEC-205-read-only-record-forget-status.md)。
原工作退出后，提交入口按当前授权和原请求身份继续已登记的单条擦除。首次登记仍绑定
活动工作，续办重用存储幂等回执及联合完成事件。见
[DEC-206](../decisions/DEC-206-resume-registered-record-erasure.md)。

SQLite 为 User 与 Session 整范围擦除提供稳定操作身份与完成计数。宿主在数据管理流程
中提供操作 ID 和范围，Memory Agent 在控制分区登记并停用依赖工作，再结算 SQLite 和
本地派生所有者。已完成的回执可独立返回原计数，续办复核当前授权及原请求身份。
见 [DEC-190](../decisions/DEC-190-durable-scope-erasure-receipts.md) 与
[DEC-195](../decisions/DEC-195-autonomous-memory-and-data-erasure.md)。
宿主可用原请求与当前授权只读查询控制投影。准备登记未获确认时为 `Unconfirmed`，
登记已确认且联合结算未获确认时为 `Pending`，持久联合回执为 `Complete`。重开以控制日志
恢复这项投影。查询和续办分别交给 `scope_forget_status` 与 `submit_scope_forget_intent`。
见 [DEC-192](../decisions/DEC-192-read-only-scope-forget-status.md)。

`resolve_memory_target` 与遗忘入口共用工作绑定和当前授权检查。它使用记录主张键在准确的
User 或 Session 范围和指定类型内检查当前 ID。SQLite 跳过失效、未来和已替换的记录，
两个不同 ID 命中即返回歧义。解析结果只有 ID 和版本，宿主在后续提交时复用两者进行
版本校验。见 [DEC-183](../decisions/DEC-183-exact-memory-intent-target.md)。

协调层在路由时绑定原输入 ingress ID 与摘要，队列接纳后开放 `prepare_memory_intent`。
准备返回偏好提案和评价信号。记忆服务为当前输入暂存偏好提案 ID、意图、陈述摘要及首次
解析出的目标版本。首次提交在记忆服务的提交序列中核对这些字段，然后进行版本校验和审批。
新输入使旧准备失效，已登记的提案通过持久摘要验证重试。见
[DEC-197](../decisions/DEC-197-prepared-preference-evidence.md)。
回答风格和交流语言的单句第一人称自述使用同一准备路径。协调层按句中对象选择稳定键，按原文提取值，
生成 `Remember` 提案。同键的不同值继续走显式纠正。见
[DEC-199](../decisions/DEC-199-first-person-preference-evidence.md)。
对于回复指代，协调层核对原输入的任务、会话和归属，以及恢复账本的送达状态（如已启用）。记忆服务用
原 ingress 派生的提案 ID 和提案正文内的来源摘要验证已应用回执，按回执中的记录版本准备纠正。
来源摘要随敏感正文保留和擦除。
见 [DEC-198](../decisions/DEC-198-reply-referenced-preference-correction.md)。
「刚才的偏好」可以引用同一工作世代中紧邻的已接纳输入。协调层在当前输入入队时固定上一条
输入的 ID 和 ingress，准备时重查输入账本，再沿用已应用回执和当前版本的核对。工作切换及
未确认接纳的前序输入使相邻引用失效。见 [DEC-200](../decisions/DEC-200-adjacent-preference-reference.md)。
引用原话时，协调层在同一工作世代的最近八条前序输入中按正文摘要寻找唯一匹配，再复核原 ingress。
明确回复可消解重复原话的歧义，也需同时核对引文。相邻引用与原话匹配使用同一窗口，工作结束时清理。
见 [DEC-201](../decisions/DEC-201-quoted-preference-reference.md)。

偏好值短语引用使用同一窗口的已接纳来源 ID。记忆服务读取现行授权范围内已应用提案的正文，
用连续词元匹配偏好值，并核对来源和目标版本。临时窗口仍只保留 ID 和摘要。
见 [DEC-203](../decisions/DEC-203-preference-phrase-reference.md)。

发言者自述同一偏好的前后变化时，协调层从当前输入取出旧值和新值。记忆服务在首次准备中
用完整旧值核对当前 User 记录，同时绑定记录 ID 和版本。此路径沿既有证据和审批契约。
见 [DEC-204](../decisions/DEC-204-first-person-preference-change.md)。

宿主可为未被内置解析器识别的输入提交类型化偏好解释，指定回答风格或交流语言及原文字节
区间。协调层按当前 ingress 的摘要核对原文，取出新值和可选旧值，沿既有记忆服务的精确
范围、版本和审批流程准备提案。解释方负责语义判断，记忆服务负责证据和版本校验。
见 [DEC-207](../decisions/DEC-207-evidenced-preference-interpretation.md)。

宿主选择模型回退时，以隔离的 Memory Agent Gateway 解释一条已接纳发言。派发前复核
来源与当前授权，模型请求将正文标记为敏感并禁用工具与远端存储。返回后将唯一引句转成
字节区间，再在当前工作中准备提案。见 [DEC-208](../decisions/DEC-208-model-preference-interpretation.md)。

表达遗忘的消息仍然参与普通会话，
Mira 自行决定是否继续使用某条信息。记忆衰退和保留交给自动机制。宿主擦除由独立控制调用
启动，已登记操作重开后可按原指纹续办。见
[DEC-184](../decisions/DEC-184-evidenced-preference-input-intents.md) 与
[DEC-195](../decisions/DEC-195-autonomous-memory-and-data-erasure.md)。
显式偏好重要性在当前输入帧记录首次解析出的精确版本和评估值。提交校验该帧的原请求，
在有资格管理当前范围时提交独立的价值信号。源输入标识与世界事实的验证事件分别编码，
版本替换和遗忘沿 SQLite 所有者的擦除事务清除信号。见
[DEC-189](../decisions/DEC-189-explicit-preference-importance.md)。

## 6. 插话、任务结束与接管

input_sink 装饰现有 IUserInputSink，不另建路由器。Coordinator 投递前校验主体；装饰器
再检查绑定身份并先增加修订号、取消旧操作，再进入 Loop 队列。队列满或投递异常时
保持 input_pending，请求准入暂停，直到重试成功，避免新要求未送达却继续旧上下文。

retire 关闭 Recall/Compress 和请求投影，但允许显式 Record；revoke 同时关闭 Record，
用于接管/撤权。宿主须把 Task 终态、runtime epoch 和 Human Takeover 接到这些入口；
不会通过查记忆推测 runtime 状态。路由仍用 Coordinator 的 RouteResolver 和既有仲裁，
模糊目标仍需澄清，终态恢复仍关联新任务。

## 7. Executor、背压、错误与关闭

模型和存储等待由注入的 Executor blocking-I/O worker 承载。每工作最多一个在途操作，
work/job/记录/事件/来源字节/结果字节/投影 Artifact 数均有上限，队列满明确拒绝。
服务不维护第二套 timer/线程池；普通 query/模型超时继续使用既有 deadline。

主代理通过 memory_start/result/cancel 操作，start 不代表完成。foreground 操作可通过
continuation_source 返回有界状态报告；父 Loop 拟结束时在自身受管 I/O worker 上合作
等待，后台 Record 不阻止父任务结算。等待不占用有限池槽位。

外部 owner 消费 shared_future、定期 reap 回收已完成 worker。close 停生产者、合作取消，
等待真实执行收尾，再 join 和消费结果；超时只返回 DeadlineExceeded，owner 必须保留
服务及资源并重试，不能按超时视作强杀。最终存储和 Executor 关闭仍由外部 owner 完成。

## 8. 兼容性、验证与后续

新增公开头文件和结构成员要求 C++ 消费者重编译，无数据库表迁移或 third_party 改动。
新增控制分区事件为 mira.memory-agent.scope-erased.v1 / projection-stored.v1；普通诊断
为 started/completed/failed.v1。字段携带版本化名称，不把诊断文本当恢复事实。

验证入口是 M36 测试与 memory_agent_host_consumer：两个工作、协调层路由与纠正、
最终请求准入、真实 SQLite、独立记忆模型循环、引用造假、取消/超时/拒绝/接管/关闭。
宿主示例还覆盖当前发言经模型准备偏好提案、单独审批、跨工作以对话对象的可选参考召回，
以及正常会话 Gateway 对已装载记录版本的持久使用计数。
计数入账可绑定仍然有效的工作和范围，存储提交前再次核对授权。见
[DEC-209](../decisions/DEC-209-authorized-memory-use-recording.md)。
协调层的价值读取沿用同一工作授权，限定于当前召回白名单下的精确版本。SQLite 在同一
快照读取计数和确认值，并在返回结果前复核授权、取消和期限。待擦除范围及已失效工作
均不能读取价值信号。见 [DEC-210](../decisions/DEC-210-authorized-memory-value-reading.md)。
目标平台、真实模型语义质量、长期资源增长与同 scope 删除后重新接纳仍需后续验证。

## Mira 的自主偏好写入（DEC-266）

Mira 自主决定是否保留和使用当前发言中的偏好。[DEC-266](../decisions/DEC-266-autonomous-agent-decisions.md)
定义选择和正常结算的触发。按 [DEC-267](../decisions/DEC-267-admit-host-dialog-preference-evidence.md)，
外部偏好归入从受信消息信源解析出的发言者社交画像。普通对话用精确对象和字段召回，
Gateway 只把它作为可选上下文。Mira 按当前社交情境、自身目标和承诺决定如何回应。
既有 User 记录继续支持数据管理，自动召回不会将它们分派给社交对象。

## 兼容宿主管理接口的显式确认边界（DEC-109）

已认证的宿主可以经协调层提交显式偏好意图。记住拒绝替换已有不同值，纠正须与当前
记录和版本一致。显式意图复核绑定范围和管理授权；同值提案保留原有出处及版本。已有
DEC-109 决定接口负责审批。见 [DEC-180](../decisions/DEC-180-explicit-preference-intent.md)。

主代理通过 memory_propose_preference 提出 key=value，不获得 MemoryRecord 写入或
确认权限。服务强制将包括纠正的 candidate 留在既有 consolidation 的审批门后，冻结
mutation/previous/version；待确认内容用 Sensitive Artifact 保存，元数据在控制事件面
登记。宿主用当前认证主体及 mira.memory.manage grant 预览并按 digest 决定。

批准按 intent → apply_pending → completion 推进；后端 mutation 幂等保证未结算重试
不会再次修改记录。前置版本检查不允许把用户确认迁移到新的冲突目标；追加错误、
弱 ack、未知 apply 结果都会封锁管理面，重建后由当前权限显式续办。该协议不新增写入
后端，不替代 ActionJournal，也不将模型提案升级为 HumanConfirmed。

scope 删除屏障同时覆盖新提案 Artifact；拒绝/外部失效清理正文，超过确认/来源有效期
只返回元数据。保存的 mutation 不用于请求注入，只有批准后的 IMemory 查询结果才是
P4 候选，继续经过 DEC-108 的带框块与 Layer 0。承诺、新世代与全局回收仍属后续计划。

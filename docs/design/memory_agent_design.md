# 受管记忆代理与请求准入设计

> **M48-06 修订（2026-12-21）**：下文的会话接管命令、专属状态及向任务、子执行和恢复传播的约定已废止。
> 以 [DEC-324](../decisions/DEC-324-internal-role-handoff-boundary.md) 和[运行生命周期 §3](runtime-lifecycle.md)为准：工具让出共享资源，部署者不接管智能体。

> **[B05-02a](../plans/b05-memory.md)**：部署者认证不再派生偏好，未增加宿主接口。旧协调层历史见 [DEC-335](../decisions/DEC-335-remove-interaction-memory-path.md)，当前接线见[记忆代理 API](../api/memory-agent.md)。

> 状态：Active
> 版本：1.9
> 更新日期：2026-12-31
> 负责人：Mira Maintainers
> 决策：[DEC-101](../decisions/DEC-101-memory-agent-context-admission.md)、
> [DEC-107](../decisions/DEC-107-interaction-memory-lifecycle.md)、
> [DEC-108](../decisions/DEC-108-native-role-memory-recall.md)、
> [DEC-304](../decisions/DEC-304-memory-convergence.md)
> 实施：[M36](../plans/m36-memory-agent-context-integration.md)、
> [M30](../plans/m30-long-term-memory-integration.md)

## 1. 目标与边界

记忆代理负责候选搜集、事件提取与语义压缩；主代理负责交互与委派。宿主保持明确的
生命周期、工作归属和权限 owner。InteractionCoordinator 裁决路由，MemoryConsolidator
裁决写入，StandardContextManager 裁决本次请求装载。记忆模型没有任意数据库写入、
System/Developer 编辑、设备动作、scope 扩张或授权提升能力。

[B05-06c](../plans/b05-memory.md#b05-06c) 在既有 Record 作业内补评。首次模型返回后，仅为缺分事项合并发起一次无工具请求，沿用同一取消条件和期限。原页补评不调用存储，存储回收也不反向发起推理。原始选记与补评结果一起进入既有选记工件和变更凭据。恢复只续写已选事项。详见[模型契约](../api/memory-agent.md)与[容量顺序](memory-continuity.md)。

[B05-06e](../plans/b05-memory.md#b05-06e) 复用角色记忆维护周期，在已结算任务补记之后、可选历史时间窗口之前检查持久化的缺分项。遇到正在提交的选记或遗忘时让出本轮。受管的续评作业与 Record 共用 kairo worker 准入、期限、取消、完成事件和回收路径，不绑定或唤醒原任务。模型调用期间不持有提交锁。范围封锁与单项遗忘取消同范围的在途页，未提交的其他行留待后续扫描。限额与退避见[续评契约](../api/memory-agent.md#长期缺分续评)。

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
能产生确定性事实，模型候选仍为 Unverified。未送达输入禁止该触发，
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
通过既有 MemoryConsolidator 提交；可按种类配置审批，默认不审批，事实类验证不足会拒绝。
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

[B05-05p](../plans/b05-memory.md#b05-05p) 区分已清空的来信注入与暂时缺失的来源。前者必须与选记登记的会话、序号和事件号一致，恢复时放弃引用它的候选。后者继续待补。独立候选仍按各自变更凭据处理，整页结算后清理选记工件。

[B05-05q](../plans/b05-memory.md#b05-05q) 在受管部署写入前登记 `mira.memory-agent.selection-prepared.v1`，正式选记仍由 `mira.memory-agent.selected.v1` 确认。恢复先扫描完整控制分区，只有准备凭据的临时工件和已结清的工件都要核对清理。确认后写 `mira.memory-agent.selection-cleaned.v1`，重开不再删除。各次尝试在工件内带独立编号，重试不复用已擦除的内容地址。

本阶段对删除采用保守策略：受影响工作封闭，已删除 scope 不再允许 bind。重新在同一
scope 接收新知识所需的世代/来源水位协议尚未交付，需由 M30/M31 后续冻结；不得偷偷
清掉屏障来恢复可用性。scope 外的既有写入/擦除者必须先调用 invalidate_scope；完全
绕过服务的任意宿主写入不在这条一致性协议的保护范围。

该后续工作由 M30-09 跟踪。服务本身不把 memory scope 删除等同于原始 EventStore
历史删除；跨存储的隐私删除仍走原有治理路径，不能声称本 API 已擦除所有事实源。

`forget_record` 复用 owner 的提交序列，先在控制分区登记操作与派生引用，再失效压缩及在途记忆结果，
最后按版本擦除原记录。压缩工件按精确范围清理。待处理范围保持隔离。服务重开补做派生清理，当前获准的宿主使用同一操作 ID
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

表达遗忘的消息仍然参与普通会话，
Mira 自行决定是否继续使用某条信息。记忆衰退和保留交给自动机制。宿主擦除由独立控制调用
启动，已登记操作重开后可按原指纹续办。见
[DEC-184](../decisions/DEC-184-evidenced-preference-input-intents.md) 与
[DEC-195](../decisions/DEC-195-autonomous-memory-and-data-erasure.md)。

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
计数入账可绑定仍然有效的工作和范围，存储提交前再次核对授权。见
[DEC-209](../decisions/DEC-209-authorized-memory-use-recording.md)。
协调层的价值读取沿用同一工作授权，限定于当前召回白名单下的精确版本。SQLite 在同一
快照读取计数和确认值，并在返回结果前复核授权、取消和期限。待擦除范围及已失效工作
均不能读取价值信号。见 [DEC-210](../decisions/DEC-210-authorized-memory-value-reading.md)。
目标平台、真实模型语义质量、长期资源增长与同 scope 删除后重新接纳仍需后续验证。

## 偏好归属（DEC-304）

部署者认证只说明谁在使用设备，不能替代当前发言者证据。外部偏好按可信来源、对象和原句归属，
由 Mira 自主决定是否保留和使用；既不维护单独的部署者画像，也不写成 Mira 自己的人格。
[B05-02b-4](../plans/b05-memory.md) 允许记忆角色直接选记社会断言。本人陈述、他人转述与推断按[记忆连续性 §2](memory-continuity.md)分别保留来源与不确定性。

## 跨窗口整理与原生经历（DEC-298）

[B05-02b-8、9](../plans/b05-memory.md) 沿用同一 Record 页和补记凭据。推理前按已认证发言人有界读取既有属性和相邻关系，用于理解变化。旧断言不占用本页引用序号。写入前按原关系核对缺席端、方向和谓词。查历史、恢复保留项及整理上下文均不触发续期。对外角色的 [`social_history`](../api/memory-agent.md) 只读保留的断言。

同页的决策、工具和行动经历由原工作事件生成，独立于模型是否选记。每条只记录相应阶段看到的结果，保留原事件号，不复制工具参数、内部消息正文和模型理由。任务结算与角色窗口沿用各自的整理时机，重开时按原选择补缺。

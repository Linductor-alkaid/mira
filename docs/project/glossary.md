# Mira 公共术语表

> 状态：Active
> 版本：1.49
> 更新日期：2026-12-21
> 适用范围：Mira 全部文档、代码命名、事件与日志、评审和协作沟通

## 1. 目的与效力

本文统一 Mira 的领域词汇：每个词条给出权威定义和应避免的混用词
（`_Avoid:_`）。文档、代码、事件 schema 与评审意见必须按本表用词；
设计文档中的术语与本表冲突时，以设计文档的冻结定义为准并回改本表。

新增公共概念时先在本表登记，再写设计与代码。词条不承载完整语义——
每条链接到权威设计文档或 API 手册。

## 2. 运行时与生命周期

权威来源：[核心公共契约与状态机设计](../design/core_contracts_and_state_machine.md)、[Runtime 设计](../design/mira_runtime_design.md)。

**任务会话（Task Conversation）**：按 [DEC-288](../decisions/DEC-288-task-execution-strategy.md)
管理一个任务的目标、版本化计划、步骤尝试与核验进度的逻辑上下文。可在安全边界切换执行方式。
_Avoid_: 单次模型请求、对外会话、特定 Loop 实例。

**投递不确定（Delivery Uncertain）**：输入汇抛异常时，无法证明该输入未入队；协调层
封闭该任务进一步补投并交给宿主核对，不等于输入已读或已执行。权威来源：
[DEC-102](../decisions/DEC-102-interaction-input-arbitration-and-delivery.md)。
_Avoid_: 自动重试成功、恰好执行一次。

**历史工作投影（Historical Work Projection）**：由输入账本及受控 Artifact 重建的主体/
会话/任务映射，标记 historical，只读。它不代表当前 Runtime 中有活动 Task；续办需
通过恢复许可创建关联的新 Task。权威来源：[交互恢复契约](../decisions/DEC-106-interaction-durable-recovery.md)。
_Avoid_: 复活 Task、自动重放、恢复旧授权。

**恢复许可（Recovery Permit）**：Observe/宿主 Verify 通过后生成的进程内有界许可，绑定
主体、源上下文摘要、账本修订和事件水位，短期有效且单次消费；它不是平台动作授权。
_Avoid_: 永久确认、模型授权、仅凭截图清除不确定性。

**记忆生命周期回执（Memory Lifecycle Receipt）**：协调层为当前工作提供的进程内状态，
区分输入尚未接纳、作业已提交、作业失败及请求投影已关闭；future 完成才有执行结果。
它不替代输入账本，也不能绕过 scope、删除屏障或 Layer 0。权威来源：
[DEC-107](../decisions/DEC-107-interaction-memory-lifecycle.md)。
_Avoid_: 输入已读、永久记忆成功、自动授权。

**偏好提案（Preference Proposal）**：为明确用户确认冻结的词法偏好、目标版本及
mutation；正文保存在受控 Artifact，确认意图和结果由事件重建。批准只授权保存，
不会自动提高 verification。权威来源：[DEC-109](../decisions/DEC-109-memory-preference-approval.md)。
_Avoid_: 已保存记忆、模型审批、未结算等于未写入。

**Runtime（运行时）**:
进程内 Agent 能力的顶层协调者，拥有 Session 的创建与串行提交语义。
命令遵循 submission → receipt → settlement 三阶段。这里指 `MiraRuntime`，不指
[M44-02](../plans/m44-public-contract-and-retirement.md) 已撤去的 M0 演示命令循环。
_Avoid_: "引擎"、"框架"、"daemon"

**Session（会话）**:
一次有界交互的容器，聚合 Task、事件流与上下文预算；拥有稳定
`SessionId` 与单调 `SessionSequence`。
_Avoid_: 对话（Conversation 是事件投影，不是会话本体）、连接

**Task（任务）**:
一个可取消、可观测、有终态幂等保证的目标执行单元，挂在 Session 下。
_Avoid_: 作业（job）、run（Workflow 专用）、线程同义词

**Step（步）**:
Task 内一次 Observe → Reason → Plan → Act → Verify 的有界推进单元。
_Avoid_: iteration、回合（Turn 不是 Mira 术语）

**Operation（操作）**:
可接纳、可取消的最小执行请求（命令的动作面），拥有 `OperationId`
与 admission 语义。
_Avoid_: action（模型决策语义）、command（命令是请求面，操作是执行面）

**终态幂等（Terminal Idempotency）**:
`Completed`/`Failed`/`Cancelled` 等终态一旦落定，迟到结果不得使实体
重新进入活动状态。
_Avoid_: "最终一致"（两者无关）

**Human Takeover（人类接管）**:
阻止新的自主动作进入环境、取消或安全收敛在途连续控制，并在恢复前
强制重新观察的运行时转换。
_Avoid_: 暂停（Pause 不含控制收敛语义）、人工审核

**EnvironmentEpoch（环境纪元）**:
环境侧维护的单调计数：拓扑、权限或宿主会话任何不连续都会递增并使
旧坐标与旧观察失效。
_Avoid_: 版本号、时间戳

## 3. Observation、模型与动作

权威来源：[Runtime 设计](../design/mira_runtime_design.md)、[实时控制设计](../design/realtime_control_design.md)、[模型层与 Agent Loop API](../api/model-agent-loop.md)。

**Observation（观察）**:
环境的可扩展快照：截图、UI/Accessibility Tree、前台应用、设备状态、
时间戳与历史动作；不假设所有平台有结构化 UI 信息。
_Avoid_: 截图（只是其一种载荷）、状态（状态是派生概念）

**Decision（决策）**:
模型输出经解析和验证后的结构化结果；原始模型文本不得直接驱动平台
输入。
_Avoid_: 回复（response）、意图（Intent 是其中一类）

**ActionIntent（动作意图）**:
高层动作语义（如 `JoystickIntent`），由 Native Controller 转换为有
时间边界的轨迹后才可交给 `IInputProvider`。
_Avoid_: 直接把意图当输入事件下发

**Verify（验证）**:
动作执行后的重新观察或低成本检测信号比对；输入 API 返回成功不构成
验证。
_Avoid_: 确认（Confirmation 是安全授权语义，见第 5 节）

**AgentLoop（智能体闭环）**:
Session 内托管"步推进 + 工具调用 + 用户介入注入"的离散闭环组件。
_Avoid_: run loop、主循环（暗示无界循环，违反有界步进）

**Action Dispatch Lease（动作派发租约）**:
宿主授予一次有界输入的资源预留，`IActionDispatchLease` 的所有权覆盖 durable start、
最终校验、真实调用和结果记录，析构释放。它不是 Runtime 的 OperationKey，也不是
模型完成结果的 admission；撤回需要配合取消与环境 interrupt。
权威来源：[DEC-075](../decisions/DEC-075-agent-loop-journaled-input-dispatch.md)。

## 4. Tool 模组体系（DEC-009 / DEC-039 / DEC-040）

权威来源：[Tool 模组设计](../design/tool_module_design.md)、[Tool 稳定引用与 Skill 设计](../design/tool_reference_and_skill_design.md)、[MCP 准入设计](../design/mcp_tool_admission_design.md)。

**ToolModule（工具模组）**:
带 manifest（`mira.tool_module.manifest.v1`）的工具打包与准入单元，
经 fail-closed 验证与确定性协商后进入 Registry。
_Avoid_: 插件（plugin 未在 Mira 语境定义）、动态库

**CapabilityCatalog（能力目录）**:
受治理能力词汇的集合；模组 manifest 引用的 capability 必须存在于
Catalog，未知 ID 即验证失败。
_Avoid_: 权限列表（权限是安全域语义）

**协商（Negotiation）**:
`EnvironmentCapabilities` 与 CapabilityCatalog 之间的确定性纯函数
匹配，产出协商 digest；同输入必同输出。
_Avoid_: 动态发现（运行期动态注册在 DEC-009 被否决）

**模组生命周期（Module Lifecycle）**:
`Discovered -> Verified -> Staged -> Active -> Deprecated -> Revoked`，
失败进入 `Quarantined`；运行期只降级、revoke 留 tombstone。
_Avoid_: 热插拔（非目标）

**ExposedToolSpec（暴露工具规格）**:
协商结果经投影得到的 per-request LLM 工具暴露面，绑定
`tool_snapshot_digest` 与跨模组唯一的 `wire_name`。
_Avoid_: 工具清单（无绑定语义）

**ToolReference（工具稳定引用）**:
Workflow 内对工具的版本化引用语法 v1：钉住 spec digest 或跟随最新
可用版本，受治理词表字符集约束。
_Avoid_: 版本号引用（钉的是 digest 而非版本号）

**兼容状态投影（Compatibility Projection）**:
引用的 `Runnable` / `Degraded` / `Invalid` 三态确定性重算；`Invalid`
阻断准入，`Degraded` 留审计投影。TR2 起 `create_run` 在派发策略下强制
消费该投影（挂载清单或 IR v1.1 引用表达触发）。
_Avoid_: 状态机（投影是可重建的派生视图，不是状态机）

**Tool Refs 挂载（Tool Refs Mount）**:
宿主显式锚定到库版本（workflow_id + content digest）的引用清单工件，
由 `WorkflowRuntime` 保存并在 Run 准入时消费；同版本重挂同 digest 幂等、
异 digest 拒绝，容量有界。
_Avoid_: 兼容状态存储事实（挂载的是清单工件，状态仍按需重算）、自动挂载

**Skill 调用（Skill Invocation）**:
Skill 经同一 `BuiltinToolRegistry` 与 DEC-015 门禁暴露为 Tool，其执行是
经库路径创建的子 Workflow run（runnable 门禁、兼容门与逐步校验无豁免，
嵌套深度有界）。
_Avoid_: 第二执行通道、已发布即豁免门禁

**Skill（技能）**:
以显式发布为界、钉住源 Workflow id + `ir_digest` 的可复用过程资产
（`mira.skill.descriptor.v1`），经 `SkillPublicationRegistry` 的
发布/升级/撤销生命周期管理。
_Avoid_: 宏、脚本、模板

**Procedure 索引（Procedure Index）**:
以显式发布为界、无时钟、可重建的 `mira.skill.procedure_index.v1`
投影。
_Avoid_: 搜索索引（不涉相关性排序）

**Embedder Identity（向量生产者身份）**:
记忆向量腿的 `EmbedderId`——由生产者 canonical descriptor
（协议族、endpoint host、model、维度）确定性派生的强类型 id；
余弦腿只在同一身份内比较，跨身份失配可见并降级（DEC-111）。
_Avoid_: 向量版本号（不是版本）、模型名（身份是派生 id，
可读描述在 profile）

**RRF 融合（Reciprocal Rank Fusion）**:
按排名投票 `1/(k+rank)`（k=60）融合 FTS 与余弦两腿的检索模式，
候选集内归一化后叠加先验项；两腿分数分布不可比时的确定性融合
（DEC-112）。
_Avoid_: 加权分数融合（分布不可比）、把 exact 当排名腿

**词法单元（Lexical Unit）**:
确定性、无词典的分词产出的带类型单元：`Word`（以空格分词的文字的字母数字连续段）、
`Character`（一个汉字或假名）、`Bigram`（相邻两个汉字或假名）。消费方按用途选
`IndexUnits`（索引侧：词 + 字）、`MatchUnits`（查询侧：加相邻两字）或 `CoarseUnits`
（集合重叠：词 + 相邻两字）。词法腿的索引与查询共用这一份实现。权威来源：[DEC-147](../decisions/DEC-147-lexical-segmentation-and-query-composition.md)、
[Context 与 Memory API](../api/context-memory.md#text_segmentationhpp确定性文本原语)。
_Avoid_: 分词（专指词典分词，本契约不依赖词典）、关键词（这里不做关键词提取）、
token（留给 LLM token 计数）。

**近重去重（Near-duplicate Suppression）**:
排序后有界区间内按查询身份嵌入余弦抑制过阈候选的召回面补充；
阈值按 embedder 实测标定，无向量候选豁免。去重主力在写入侧
（claim-key 冲突检索）。
_Avoid_: 语句全等去重（那是字面层）、MMR（未采纳）

**向量可比性守卫（Vector Comparability Guard）**:
禁止不同生产者几何混算的强制规则：查询向量必须携带身份，存储
按身份过滤与归属，失配计入向量错误。换模型即换身份，旧向量
如实计入 index lag。
_Avoid_: 维度检查（维度相同不代表几何可比）

**一呼式默认接线（One-call Default Wiring）**:
把既有能力按最优组合装配成一呼式组合辅助器的交付形态（DEC-113）：
校验完全前置于不可逆注入，每条腿可选，便捷路由只转发既有契约，
不新增协议/评分/并发路径。
_Avoid_: 默认值翻转当接线（那只改一个字段）、辅助器内藏触发策略

**纪元接续（Era Succession）**:
冲突取代的判据（DEC-115）：候选的 fact-validity 时间严格晚于在位纪元、
验证级别不低于在位者、来源为 VerifiedEvent/HumanCorrection/审批背书时
才走 Supersede；观察时间不驱动取代。
_Avoid_: 按观察时间判新旧（那会错写历史纪元）、模型候选取代权威

**并存主张（Preserved Alternative）**:
同 claim-key 不同值的候选经 `PreserveAlternative` 落库为链接在位者的
Active 记录（`alternative_of`），有界且超限显式报告；冲突裁决归消费方。
_Avoid_: 一律 Supersede（覆盖并存观点）、无界并存（挤占召回面）

**证据追加（AppendEvidence）**:
同 claim 同值的重复投递把新独立事件合并进在位者 provenance；CAS 核对
但不消费版本，事实身份与版本链不动。验证晋升只在严格更高级别且有证据
时原地 Update（HumanConfirmed 终态）。
_Avoid_: 重复即丢弃（丢证据）、证据合并提高版本（扰动事实链）

**抽取供给（Extraction Supply）**:
模型辅助候选提取的宿主装配面（DEC-114）：provider 适配器只做
形状与引用绑定，信任门单源在 consolidate 管道内；propose 失败
默认降级为确定性-only（模型是增强不是依赖）。
_Avoid_: 适配器重复信任门（双份必漂移）、静默降级当 fail-closed
（两种语义由 degrade_on_error 显式分开）

**部署窗（Deployment Window）**:
只允许在部署边界发生模组准入与 Skill 发布变更的阶段划分；运行期
只降级。
_Avoid_: 热更新窗口

## 5. 安全与确认（DEC-004 / DEC-018）

权威来源：[威胁模型与确认](../security/threat_model_and_confirmation.md)、[安全与权限 API](../api/security.md)。

**Principal（主体）**:
安全域中发起动作的已认证实体，是能力授权与风险分级的对象。
_Avoid_: 用户（UserId 只是 Principal 的一种）

**Human Confirmation（人类确认）**:
高风险动作的安全授权机制（challenge/response），与 Verify 的结果
校验语义无关。
_Avoid_: 与 Verify、Takeover 混用

**PolicyEngine（策略引擎）**:
对 `PolicyInput` 做确定性 `PolicyDecision` 评估的组件；模组准入不
构成授权。
_Avoid_: 权限管理器（授权语义更宽）

**脱敏（Redaction）**:
凭据、授权头、密码与输入法敏感内容不得进入日志与事件的强制规则；
`Error.safe_message` 已脱敏可直接入日志。
_Avoid_: 加密（加密不等于不出现在日志）

**操作准入（Operation Admission）**:
已接受的 busy/running 输入由串行 admission 语义裁决；迟到的用户
输入不得复活已取消操作。
_Avoid_: 消息队列（无 admission 语义）

## 6. 事件、存储与恢复（DEC-003 / DEC-038 / DEC-041）

权威来源：[事件与崩溃一致性设计](../design/event_artifact_crash_consistency.md)、[Context 与 Memory 设计](../design/context_and_memory_design.md)、[Context Curator 设计](../design/context_curator_design.md)。

**Event（事件）**:
带顺序号与时间戳的已记录事实，载荷可版本化、可序列化；大体积内容
用稳定引用与摘要。
_Avoid_: 日志行（日志是诊断，事件是事实源）

**EventStore（事件存储）**:
事件事实源的持久化组件；回放与投影均从它派生。
_Avoid_: 数据库泛称

**Replay（回放）**:
能区分已记录外部结果与真实副作用的确定性重演；默认不重新执行输入
动作或网络请求。
_Avoid_: 重跑（重执行副作用）

**Artifact（工件）**:
事件以引用方式挂载的大体积内容，持有 `ArtifactId` 与摘要。
_Avoid_: 附件（无版本与摘要语义）

**Working Context（工作上下文）**:
短期、任务导向、可频繁覆盖、可从 Trace Plane 重建的投影；不是第二
份 Memory。
_Avoid_: 会话记忆、缓存

**Memory Agent Service（记忆代理服务）**:
宿主拥有的有界记忆工作编排器，按工作与 scope 隔离，组织检索、事件提取与压缩候选；
语义处理不具有写库、路由或请求装载的最终裁决权。一次受管工作使用 OperationId，
不新造 Task 状态机。见[记忆代理设计](../design/memory_agent_design.md)。
_Avoid_: 永不结束的主会话、第二记忆库、全权路由器

**Memory Recall Group（记忆召回组）**：
宿主配置的一组互斥 MemoryKind，在当前工作的 scope 内使用独立记录与文本配额。
每组输出独立的请求候选，实际准入由 Gateway 决定。见[分类读写契约](../design/m30-memory-systems.md)。

**Agent Persona（Agent 人格）**：
宿主按租户及 Agent ID 管理的版本化角色约定。由已授权任务绑定加载生效配置，按具体
激活版本进入模型请求。见[DEC-120](../decisions/DEC-120-agent-persona-admission.md)。

**Event Slice（事件切片）**：
按精确会话和有界序号窗口查询事件证据，可按任务、类型和墙钟范围收窄。
读取回执携带快照上界与扫描水位，供继续分页。见[DEC-121](../decisions/DEC-121-indexed-event-slices.md)。

**Durable Conversation Index（持久会话片段索引）**：
按授权会话及匹配的 Session scope 召回 SQLite 会话片段。片段由固定事件水位重建，
保留来源事件和角色，且受会话擦除屏障约束。见[DEC-122](../decisions/DEC-122-durable-conversation-index.md)。

**Social Object Key（社交对象键）**：
由租户、稳定社交环境 ID 及环境内对象 ID 组成。宿主按环境授权访问，别名查询返回
候选及其版本。见[DEC-123](../decisions/DEC-123-social-identity-directory.md)。

**Social Account Key（社交来源账号键）**：
由认证消息来源命名空间和稳定不透明账号 ID 组成，在租户与社交环境内解析到稳定对象。
账号绑定保留已接纳的来源事件引用。见[DEC-140](../decisions/DEC-140-source-account-identity.md)。

**Social Message Evidence（社交消息证据）**：
已授权会话事件与该条发言的社交对象和来源账号之间的持久关联。查询返回事件位置与摘要，
对象和环境擦除会清除关联。见[DEC-142](../decisions/DEC-142-social-message-evidence.md)。

**Social Mention Reference（社交消息引用）**：
平台账号提及、同会话中被引用的更早消息，或正文中的别名。显式引用返回已保存证据，
别名返回带来源的候选。见[DEC-143](../decisions/DEC-143-social-message-references.md)。

**Social Inferred Mention（社交正文推断引用）**：
从已核验消息正文提取的原文片段，附精确别名候选或模型选中的前序发言证据。见
[DEC-144](../decisions/DEC-144-social-mention-extraction.md)。

**Social Attribute Assertion（社交画像字段断言）**：
宿主在一个已授权对象和字段内保存的单条来源主张，包含来源类型、事件、有效区间及
记录时间。同字段可有多条断言。见[DEC-124](../decisions/DEC-124-social-attribute-assertions.md)。

**Social Relationship Assertion（社交关系断言）**：
关于同一社交环境内有序对象对和谓词的来源主张。两端点分别经宿主确认，任一端点的
对象擦除包含这条关系。见[DEC-125](../decisions/DEC-125-social-relationship-assertions.md)。

**Social Environment Scope（社交环境擦除范围）**：
由租户及稳定社交环境 ID 组成的擦除目标，覆盖该环境内的画像字段及关系断言。
对象和关系读取继续使用各自的精确范围。见[DEC-126](../decisions/DEC-126-social-erasure-recovery.md)。

**World Fact（世界事实）**：
授权环境或应用内一个实体属性的有来源观察。查询区分当前有效、缺失、过期与歧义，
并保存有效时点和记录时点。见[DEC-127](../decisions/DEC-127-world-fact-address-and-freshness.md)。

**Goal Memory（目标记忆）**：
按租户与用户归属保存的任务、承诺和计划状态。到期读取使用独立索引，条目带来源与
稳定 ID。M30-24 提供一次性任务和承诺。见[DEC-129](../decisions/DEC-129-durable-goals-and-commitments.md)。

**Goal Occurrence（计划触发）**：
由计划归属、ID、版本和预定时间确定的一次到期。自动派发先为触发保留操作 ID，再将确认
的任务提交回执与计划的下一次时间一起保存。见
[DEC-130](../decisions/DEC-130-durable-recurring-goal-plans.md) 与
[DEC-148](../decisions/DEC-148-recurring-goal-dispatch.md)。

**Goal Reminder Receipt（目标提醒回执）**：
宿主登记的已送达提醒，包含目标版本、送达事件 ID 和时间。回执是目标提醒计数的来源。
见[DEC-131](../decisions/DEC-131-goal-corrections-and-reminder-receipts.md)。

**Goal Dispatch Receipt（目标派发回执）**：
一次性目标的稳定派发操作 ID、目标版本和准备时点，以及提交后保存的任务、会话与
提交时点。重试按原操作 ID 对账，目标兑现单独结算。见[DEC-145](../decisions/DEC-145-durable-goal-dispatch-receipts.md)。

**Task Admission Receipt（任务准入回执）**：
协调层根据 Runtime 已生效的提交命令保存的归属内回执，包含稳定操作 ID、原会话、任务
与接纳时间。见[DEC-153](../decisions/DEC-153-durable-task-admission-receipts.md)。

**Verified Task Completion（任务完成证据）**：
基于 Runtime 的无错误验证结果、与任务归属绑定的持久事件。一次性目标可按派发回执引用
此事件兑现。持久派发入口可在发布 Runtime 成功终态前确认该证据。
见 [DEC-149](../decisions/DEC-149-verified-goal-fulfillment.md) 和 [DEC-155](../decisions/DEC-155-durable-before-live-task-completion.md)。

**Goal Calendar Rule（目标日历规则）**：
计划的本地时分、星期选择及带版本的时区偏移快照，用于计算确定的 UTC 触发时间。
见[DEC-132](../decisions/DEC-132-calendar-goal-plans.md)。

**Goal Store Access（目标存储访问）**：
宿主当前策略核验的一次目标或重复计划操作，带租户和用户归属、资源、操作与可选记录 ID。
集合读取按归属及资源类别授权。见[DEC-133](../decisions/DEC-133-goal-store-live-authorization.md)。

**Skill Procedure（技能发布投影）**：
宿主将一个已发布技能的名称、版本、源 Workflow 和摘要写入学习 scope 的 `Procedure`
记录。当前召回以目录版本和宿主授权复核，SQLite 新写入按学习 scope 区分身份。见
[DEC-134](../decisions/DEC-134-current-skill-procedure-recall.md)、
[DEC-135](../decisions/DEC-135-scoped-skill-procedure-writes.md)。

**Recovery Lesson Key（恢复经验键）**：
按学习 scope 查询的一次版本化失败，由工作流 ID、IR 摘要、失败原因和可选步骤字段组成。
见[DEC-136](../decisions/DEC-136-exact-recovery-lesson-recall.md)。

**Skill Hint（技能提示）**：
由宿主记录、以成功技能调用的结算事件为证据的有界观察，按学习 scope 和发布摘要读取。
见[DEC-138](../decisions/DEC-138-evidenced-skill-hints.md)。

**Skill Environment（技能环境）**

宿主授权的技能记忆范围，由租户、工作或社交域及内部环境 ID 组成。按此范围读取技能提示、
发布投影和恢复经验。见[DEC-139](../decisions/DEC-139-environment-scoped-skill-memory.md)。

**Model Context Snapshot（模型上下文快照）**:
一次 infer 读取的不可变候选清单及版本探针；最终由 Gateway 的 Layer 0 准入决定
实际载荷，快照本身不等于已装载请求。见[API](../api/memory-agent.md)。
_Avoid_: 完整系统提示词、授权快照、供应商 continuation

**原生角色回放（Native Role Replay）**:
逐字会话记忆按原始说话人以原生 User/Assistant 消息角色回放（说话人由
`wire_role` 结构承载，DEC-108）。事实召回默认使用单个带框架头的 user 消息，
配置召回组时每个有内容的组各供给一条。
不可信召回永不获得 System/Developer 角色。
_Avoid_: 文本前缀标注说话人、把召回提升为系统消息

**Supply Seam（供给缝）**:
Agent Loop 的可选只读快照供给依赖（DEC-045/M25）：宿主注入回调，请求
装配时经 Layer 0 转换消费当前会话已提交快照；只读、零自动化，写侧
纪律归既有提交管线。
_Avoid_: 自动接线（Loop 内自动化须上位决策）、第二写路径

**Subagent（子代理）**:
父会话旁由宿主创建的子 Session 中运行的推理角色代理（Developer/Test/
Review 等，[DEC-044](../decisions/DEC-044-multi-agent-context-fork-boundary.md)）；
无专属执行面，环境动作（如需）在其自身会话按既有租约纪律执行。
_Avoid_: 子线程、插件、第二 Runtime

[DEC-099](../decisions/DEC-099-managed-subagent-delegation.md)允许由 Harness
`SubagentCoordinator` 管理单层推理子会话，保持上述身份和执行平面约束。

**Subagent Execution（子代理执行）**:
由准确的 SessionId/TaskId/execution_id 标识的一次受管运行；句柄的取消和关闭
只作用于该次执行。结果 claim 表示领取入父历史，不表示模型已消费或副作用恰好一次。
_Avoid_: 会话（Session 可承载多次执行）、线程（由 Executor 管理的实现资源）

**Snapshot Fork（快照分叉）**:
从父会话已提交快照确定性派生子会话只读基线的投影操作，副本携带 fork
溯源（父快照 id、父会话、fork 点水位）；不复用 epoch 的「作废」语义。
_Avoid_: 分支（Workflow 语义）、复制（无溯源与身份语义）

**Local Delta（局部增量）**:
子代理结束时回传父会话的带 provenance 提炼结果，按继承剔除、血统
supersede、addition 三分类；不是完整探索历史。
_Avoid_: diff（无语义分类）、摘要（无结构化状态语义）

**Merge Policy（合并策略）**:
父快照吸收子 delta 的机械确定性裁决：引用驱动、冲突不静默覆盖、产物
经既有提交管线；rejected 即不合并，子内容只存子会话投影与 Raw Trace。
_Avoid_: 模型自由合并（v1 无语义裁决）、自动同步

**Consolidation（固化）**:
把任务经验沉淀为长期记忆的学习过程（DEC-029/030）。
_Avoid_: 压缩（Context 压缩是预算语义）

**Claim Key（claim 键）**:
长期记忆 statement 归一化后的「主语」：形如 `subject=value` 的 statement 在第一个
`=` 处切分，不含 `=` 时 statement 自己就是主语；主语去首尾空白、折叠内部空白、折叠
大小写。两条记录讲同一件事，当且仅当主语相同且断言值相同（DEC-061）。
_Avoid_: 语义相似（claim key 是词法的，不做推理）、statement 相等（措辞不同可以
同 claim）、主键/primary key（存储标识，不是语义身份）

**行为轨迹（Behavior Trace）**:
DEC-038 定义的原始事件与可重建的语义行为、叙事投影。EventStore 保持事实源地位。
_Avoid_: 日志轨迹

**World State（会话世界状态）**:
DEC-041 会话级「Runtime 当前 believed 环境认知」的确定性投影
（前台应用、页面假设、存活实体、最近变化）：从 L0 事件纯函数重建，
`Believed`/`Stale`/`Unknown` 显式三态；只是数据，不构成动作授权。
_Avoid_: 世界模型（无跨设备承诺）、环境事实源（EventStore 才是事实源）、
当前状态（与 App Model 长期图知识语义混淆）

**实体词表（Entity Vocabulary）**:
DEC-046 冻结的跨投影共享引用词表 v1：ElementRef 证据引用、App Model
`state_id` 页面身份、`toolref:` 工具引用、L0 事件引用四组身份域的
单一冻结承载（[实体词表设计 §2.4](../design/entity_vocabulary_design.md) 现列 18 类 Workflow 事件，不含人工裁决）；Memory `subject_id` 和已退出的规则局部标识
`entity_key` 都不是跨投影身份。
_Avoid_: 各投影自定义引用形态（第二套词表）、永久实体 ID（ElementRef
是证据非身份）

## 7. Workflow 体系（M8–M14、M38）

权威来源：[Workflow Runtime 设计](../design/workflow_runtime_design.md)、[Workflow 契约 API](../api/workflow-contracts.md)。

**Workflow（工作流）**:
经编译器校验的确定性过程定义，持有 `ir_digest`；版本化资产。
_Avoid_: 流程图、脚本

**WorkflowRun（工作流运行）**:
Workflow 的一次有状态执行实例。预先编写流程不代表可以在运行中人工裁决；`WaitingAgent` 是内部智能体介入点。
_Avoid_: Task（Task 是 Runtime 语义，Run 是 Workflow 语义）

**Workflow 学习草稿（Workflow Draft）**：按 [DEC-289](../decisions/DEC-289-incremental-workflow-learning.md)
积累局部成功、失败、未决尝试和探索建议的版本化投影。可以跨任务修订，不具备执行资格。
_Avoid_: 成功轨迹、编译所得候选定义、已发布 Workflow。

**Task Induction（任务归纳）**:
从成功轨迹归纳参数化 Workflow 的学习机制（DEC-026）。
_Avoid_: 录制回放（无泛化语义）

## 8. 基础设施

权威来源：根 [AGENTS.md](../../AGENTS.md)（Executor 强制约束）、[kairo API 文档](../../third_party/kairo/docs/API.md)、[架构治理](architecture_governance.md)。

**Executor（执行器）**:
`third_party/kairo`（上游 Executor 已于 v0.6.0 更名 kairo）提供的强制并发与生命周期基础设施；所有异步、
延时、周期、阻塞 I/O 与实时任务必须经其公开能力管理。能力缺口按
`docs/executor_feedback/ledger.md` 登记。
_Avoid_: 线程池（实现细节）、自建调度器（禁止）

**Platform Adapter（平台适配器）**:
把 Android、Windows、Linux 等宿主能力接入 Core 接口的边界层；只做
最终映射，不承载规划或验证策略。
_Avoid_: 驱动、插件

**强类型 ID（Strongly-typed ID）**:
`MIRA_DEFINE_ID` 生成的不可互换 128-bit 标识；`TaskEpoch`、
`EnvironmentEpoch` 等单调计数器不是 ID。
_Avoid_: 整数句柄、字符串拼接 ID

## 9. Temporal Policy（DEC-037 / M26）

**仅用于阅读历史材料。** [DEC-307](../decisions/DEC-307-asset-convergence.md) 撤销独立时序规则引擎，不涉及安全授权或 Workflow 执行策略。

历史来源：[Temporal Policy 设计](../design/temporal_policy_design.md)、
[M26 里程碑](../plans/m26-temporal-policy-stage-t1.md) §4 冻结契约。

**Temporal Policy（时序条件策略）**:
把 Agent 低频探索中经重复验证的模式固化为本地确定性条件策略的机制
（DEC-037 Stage T1 由 M26 交付）；与 `PolicyEngine`（安全授权决策）、
`WorkflowPolicy`（Workflow 执行策略闭集）是不同层的三个概念，无继承、
替代或豁免关系。
_Avoid_: 策略引擎（授权语义）、实时性策略（实时性归 T6 门禁）

**ReactiveRule（反应式规则）**:
`mira.policy.rule.v1` 的闭集谓词规则资产：provenance 必备（RULE-07）、
经 Candidate → Testing → Runtime 证据晋升（RULE-10）、触发不是授权
（RULE-09 延伸）。
_Avoid_: 手写 if 分支（无 provenance 与生命周期的裸规则）

**PolicyRuntime（策略运行时）**:
`ReactivePolicyRuntime` 承载的确定性评估与宿主显式生命周期（归纳/采纳/
测试/晋升/降级/退役）；每 tick 有界同步、不读系统时钟、不建线程。
_Avoid_: 状态机引擎（HSM/BT 归 T5）、自治治理（晋升无自动面）

## 10. 统一交互与容量（DEC-068 / DEC-069）

权威来源：[DEC-068](../decisions/DEC-068-interaction-coordinator-and-principal-input-entry.md)、
[DEC-069](../decisions/DEC-069-bounded-capacity-and-forgetting-lifecycle.md)、
[M28 计划](../plans/m28-interaction-coordinator-first-stage.md)。

**Interaction Coordinator（交互协调层）**:
DEC-068 冻结的主体级协调组件，位于 Runtime 之上、宿主之下：持有主体身份、
接纳输入、裁决输入归属哪个内部 Session/Task、准备该工作的上下文、
归集结果并统一回复。它**不实现第二套状态机**，唯一地使用 Runtime 的既有命令面，
也不创建 Agent Loop。
_Avoid_: 会话路由器（协调层还负责上下文与结果关联）、第二 Runtime、
权限代理（授权语义归 PolicyEngine）

**Input Envelope（输入信封）**:
一次主体输入的接纳载荷：主体身份、宿主提供的稳定 `input_id`、内容与
回复/附件引用。`input_id` 是**幂等键**，不是内容哈希。
_Avoid_: 消息（Message 是 Loop 内的输入单元）、请求

**Input Ledger（输入台账）**:
持久化的输入幂等台账：记录 `input_id`、Mira 内部入口身份
（`ControlIngressId`）、接纳时间、归属与当前阶段，在声明窗口内阻止重复输入
产生重复副作用；窗口外的重复输入得到**明确过期拒绝**。
_Avoid_: Command 去重表（绑定 Task/Session 终态 retention）、缓存、
记忆台账（`memory_mutations` 是记忆变更的幂等台账）

**Routing Decision（路由裁决）**:
协调层对一次输入做出的**确定性**归属决定：延续/补充/新建/恢复/暂停/取消/
澄清/拒绝，并给出目标 Session/Task 与可审计理由。模型只能提出建议，
不得直接裁决。
_Avoid_: 意图（意图是模型的语义产物）、计划、模型路由

**Input Stage（输入阶段）**:
一次已接纳输入的**闭集**阶段：已接纳 / 已路由 / 已回答 / 任务已终态 / 已拒绝。
阶段区分「收到输入」与「任务完成」，且**永不回退**；迁移必须显式登记。
_Avoid_: 任务状态（TaskState 是 Runtime 的任务状态机）、
状态（泛称）、进度

**Route Intent（路由意图）**:
路由裁决的**闭集**语义目标：延续当前工作 / 补充纠正 / 新建 / 恢复 / 暂停 / 取消 /
澄清 / 拒绝。它是**协调层裁决的词汇**，不是模型的语义产物。
_Avoid_: 意图（泛称，模型语义）、GoalPriority、Task Priority

**User Input Sink（用户输入汇）**:
协调层把输入投递给某个**已在运行**的 Loop 的注册面（`task_id → IUserInputSink`）。
协调层**不创建也不运行** Loop；投递经各 Loop 自己的有界入队通道，
溢出以 `ResourceExhausted` 显式拒绝。
_Avoid_: 消息队列（Loop 侧的有界队列）、回调、监听器

**Principal Registry（主体注册表）**:
协调层持有的 `(TenantId, UserId) → Session/Task` 映射，是台账事件流的
**可重建投影**。宿主实例与 grant 是主体**属性**，不是身份维度；
注册表由协调层独占写入。
_Avoid_: 会话表（Runtime 独占的会话状态机）、用户表、
记忆 ACL 域（`MemoryScope.subject_id` 是记忆作用域）

**Interaction Event（交互事件）**:
`mira.interaction.*.v1` 事件族的成员：输入的接纳、路由、澄清、拒绝、回答与
任务终态。事件写在**主体级专用分区**，每个事件**自带版本标记**
（信封的 `schema_version` 是死字段，不得依赖）。
_Avoid_: 会话事件（Session 流的事件）、对话投影、指标

**Capacity Budget（容量预算）**:
DEC-069 冻结的**持久化与驻留资源**总量上限，分层为总量、按主体份额、
软水位、硬水位与回收预留。它与 Context 预算（单次请求的 token 预算）
**互不相干**，两者不可互证。
_Avoid_: Context 预算、请求上限、配额（单对象限额）、
模型预算（`BudgetLedger` 按 Task 的计价账本）

**Forgetting Layer（遗忘分层）**:
DEC-069 冻结的四层遗忘机制：召回降权、去重/抽象巩固、有限归档、物理删除。
召回降权**不释放空间**，不计入「已遗忘」。
_Avoid_: 遗忘（泛称）、TTL 到期（只是物理删除的一条触发）

**Protection Set（保护集合）**:
不得按普通情景淘汰的最小必要状态集合：活动/挂起任务的最低必要状态、
未决副作用、待批准/待澄清事项、当前安全与授权约束。它本身**占用预算且有上限**，
满时限制新工作而非扩大保护集合。
_Avoid_: 固定集、永久保留、豁免

**Archive（归档）**:
会话退出后的有限保留态：释放受管理/驻留会话名额，保留有限摘要、元数据与
必要工件，有自己的总额与保留期。归档**不是**「忘掉」——隐私删除的 hold
不因归档解除。
_Avoid_: 归档文件（文件系统语义）、备份、冷存储

## 11. 注意力与自主行为（DEC-071 / DEC-072）

权威来源：[DEC-071](../decisions/DEC-071-attention-focus-and-safe-switch.md)、
[DEC-072](../decisions/DEC-072-autonomy-and-interruption-budget.md)、
[M32](../plans/m32-attention-focus-and-safe-switch.md)、
[M33](../plans/m33-autonomy-and-interruption-budget.md)。

**Focus（认知焦点）**:
DEC-071 冻结的**任务/活动级**注意力对象，由协调层持有、跨会话、单一提交点。
与感知层的 ROI「焦点」和表现层的显示选择**不是同一契约**。
_Avoid_: 感知焦点、设备焦点、窗口焦点、Session（焦点跨会话）

**Task Origin（任务来源）**:
`TaskOrigin{UserInitiated, Autonomous}`——工作由用户发起还是自主发起。
与 `TaskPriority` **正交**：自主工作可以是高优先级，用户工作也可以是后台优先级。
_Avoid_: GoalPriority（把来源与紧迫度混在一个枚举里）、
用户类型（UserId 是主体，不是来源）

**Task Priority（任务优先级）**:
`TaskPriority{Background, Normal, High}`——同级竞争与抢占**候选资格**。
`High` **不等于**可抢占：实际抢占仍受可中断性判定与授权约束。
用户发起任务的优先级**始终不低于**自主任务。
_Avoid_: Executor 调度优先级（不同概念，禁止混用）、
抢占（抢占是动作，优先级是资格）

**Interruptibility（可中断性）**:
DEC-071 冻结的**纯函数只读**判定：`Interruptible` / `WaitForSettlement` /
`NotInterruptible`。安全点是「在途 operation 结算为 Applied 或明确 Failed」的时刻；
超时**不**构成强制终止。
_Avoid_: 可取消（取消是用户意图，可中断是当前状态）、暂停（暂停是动作）

**Safe Switch（安全切换）**:
`Prepare → Suspend → Release → Commit → Resume` 五阶段协议：
旧焦点先释放、新焦点后提交；失败回滚到原焦点；崩溃后可从持久化状态识别为
「中断的切换」。
_Avoid_: 抢占（抢占只是 Safe Switch 的一种触发）、注意力切换（泛称）

**Autonomous Intent（自主意图）**:
DEC-072 冻结的**第二输入源**：无用户主体、由宿主提出的工作意向
（`IntentSource`、类别、优先级、期限、关联承诺、价值与风险估计）。
它**不走**用户输入路径，但**共用**协调层的预算、租约、注意力、审计与恢复纪律。
_Avoid_: Input Envelope（授权主体、幂等键与接纳判据都不同）、
后台任务（后台任务可以由用户发起）

**Interruption Budget（打断预算）**:
DEC-072 冻结的**九道确定性闸门**：类别开关、全局开关、权限判定、静默期、冷却、
最小间隔、合并窗口、每类别频率上限、每日/每小时配额。
Core **强制执行**闸门；宿主只提供配置与「该不该说话」的策略。
_Avoid_: 焦点稳定性（`min_focus_duration` 等只管切换任务，不管主动发言）、
配额（单项限额，打断预算是多项闸门的合取）

**Autonomy Permission（自主权限三分类）**:
`Allowed`（只读无副作用）/ `NeedsConsent`（有副作用，需用户确认）/
`Forbidden`（高风险，无论用户是否在线）。Core 侧同源判定；
宿主的开关**只能收紧，不能放宽**。
_Avoid_: 风险分级（ActionRisk 是动作维度，这是发起维度）、能力授权

**Class Disable（按类别禁用）**:
用户否决（「不要再…」）后由 Core **强制**持有的持久禁用状态。
这是把宿主 UX 意图提升为 Core 不变量的一条规则。
_Avoid_: 降频（降频只影响频率，禁用是硬拒绝）、
模型判断（否决不是模型裁量）

### 子代理自主工具发现（Subagent Tool Discovery）

[DEC-100](../decisions/DEC-100-subagent-semantic-tools.md) 的 Discover 模式：父代理只委派
目标，子代理在自身上下文中发现目录、按任务语义选择并加载原生 schema，可执行目录
内的副作用工具。宿主提供资源能力边界与独立效果验证；不要求父/用户预知工具名。
语义选择由模型完成，不构成确定性的安全保证。见 [API](../api/subagents.md)。

## 12. 架构收敛与产品重构（M41、M42）

以下用语适用于[产品需求基线 1.0](../design/product-requirements.md)及后续设计，不改变旧版本的接口定义。

**部署使用者与社会对象**（`P-01`、`P-02`）：前者指部署、授权并使用 Mira 的人；后者指与 Mira
交往的对象。部署使用者参与对话时也是社会对象。避免把所有发言者称为有管理权的用户。

**对外上下文**（[DEC-316](../decisions/DEC-316-external-timeline.md)）：同一个 Mira 的对外智能体维护的连续交往上下文。外来信息按进入时间排列；
对象、环境和渠道标明消息来自哪里、涉及谁，不是分开维护会话的依据。不要与任务执行上下文或一次模型请求混用。

**桌面人工占用**（[DEC-300](../decisions/DEC-300-runtime-lifecycle.md)）：人正在使用桌面时，Mira 让出相关资源。
启动时恢复自主权限并判断当前占用；空闲后自动唤醒等待工作，核实旧控制停止、重新观察并核权再行动。
避免把临时占用当作持续撤权，或把启动、空闲当作执行旧动作的许可。

**智能体角色与状态所有者**（[DEC-295](../decisions/DEC-295-state-ownership.md)）：对外、决策、任务、记忆
四种角色共用 AgentLoop 实现，各有上下文。决策智能体指导行动，状态所有者核验并写入事实。
避免把角色数当作模块数、常驻循环数或每条消息的处理步数。

**记忆智能体**（`M-07`）：在消息处理主路径之外按需选记、评定重要性和整理记忆的角色。避免与提供
检索、上下文装配、历史变化查询和维护的记忆系统混用；评分不是必记经历的准入条件。

**独立事项**（[DEC-298](../decisions/DEC-298-memory-continuity.md)）：可以独立更正、到期、擦除或履行的内容。
按事项核对事实完整性。避免把整轮输入当作一件事，把评分未完成当作事实不完整。

**合格检索命中**（`M-04`）：向实际认知或行动请求返回符合当前条件的事项，按请求和事项版本确认一次。
对有期限的事项，此时续期。避免与索引候选、例行扫描或模型实际使用混用。

**对外行动**（[DEC-317](../decisions/DEC-317-role-context-and-action.md)）：由对外智能体在决策智能体给出的范围内明确发起，
例如调用工具发送消息。模型生成正文不是行动，来信地址也不决定行动对象。

**社会副作用**（`I-03`、`I-04`）：Mira 对外产生的实际影响，例如传出信息、发送消息或代为发布。
按效果判断，不按使用的工具名判断。避免把拟稿、发送尝试、确认送达混为一谈。

**完整服务**（[DEC-301](../decisions/DEC-301-conversation-cutover.md)）：`ManagedConversation` 是宿主唯一可打开的持久对话服务，
`receive` 是唯一消息入口。核对、观察、控制与提交人工流程定义不创建另一条对话路径。
避免把服务实例当作会话窗口或单轮 AgentLoop。定义不代表当前构建已具备运行能力。

**受理、提交与送达**（[DEC-296](../decisions/DEC-296-host-intake.md)）：受理指可恢复的输入与收件依据已耐久关联；
提交指动作已不可撤回地交给受信适配器；送达须有真实交付证据。避免将受理等同于承诺、动作前记录等同于
提交、渠道调用返回等同于送达。

**未决效果**（[DEC-299](../decisions/DEC-299-capability-effects.md)）：操作可能已被接手，但尚不能确定实际结果。
按原操作查证并阻止重复效果。避免把超时、断线、取消或没有查询接口等同于确定未发。

**本机交付**（`I-04`）：指定接收方已能在授权范围内持久读取该答复，并有与原操作对应的接收依据。
不要求人已阅读。避免把预览、草稿或通知本身当成送达，也不要求宿主复制对话历史。

**完整观察（文件）**（`T-02`）：同一工作权限范围内，对同一对象、同一版本从起点至已知末尾的实际读取
可证无缺口、未截断。可由多段组成。避免把搜索命中、局部编辑成功或新版摘要当成看过新版全文。

**任务负责人与父执行**（`G-04`）：前者指持续对逻辑任务的进度和完成判断负责的任务角色；后者是
一次可以派遣并回收子智能体的有界执行。避免把跨期责任等同于常驻线程或聊天窗口。

**子智能体与子结果**（[DEC-297](../decisions/DEC-297-task-handoff.md)）：子智能体是父执行派出的受限任务智能体，
只派遣一层。领取仅表示结果可供判断；采纳表示已按有效条件验收并用于本次判断，可由确定性规则完成。
避免把切换执行方式当成父执行结束，把流程嵌套当成子智能体派遣。

**环境图**（`W-01`、`W-02`）：描述可复用环境状态及有条件转移的有向图。避免与此刻观察、
本次搜索所得路径或可重复运行的 Workflow 混用。

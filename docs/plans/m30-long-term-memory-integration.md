# M30：长期记忆接入——提取、检索、纠正、删除与回忆反馈

> 状态：In Progress（当前状态见工作项，证据见 [M30 验收文档](m30-memory-acceptance.md)）
> 负责人：Mira Maintainers
> 所属计划：[Mira 实施总计划](mira-implementation-plan.md)（承载
> [DEC-068](../decisions/DEC-068-interaction-coordinator-and-principal-input-entry.md)
> 的记忆面与
> [DEC-069](../decisions/DEC-069-bounded-capacity-and-forgetting-lifecycle.md)
> 的价值层；来源需求为
> [Issue #111](https://github.com/Linductor-alkaid/mira/issues/111) §4）
> 前置：M28 关闭（**已满足**）；M29 关闭（**已满足**，PR #124 CI 24 项通过）；
> M23 Memory Promotion 关闭（已满足，[DEC-035](../decisions/DEC-035-context-curator-working-context.md)）；
> DEC-070 契约冻结（已满足，2026-10-28 随 M28 登记一并冻结）
> 建议发布点：非发布物；M31 价值驱动淘汰的输入侧前提
> 更新日期：2026-12-11

mira-bridge 集成反馈及各项验证状态见 [宿主反馈维护计划](maintenance-2026-11-26-mira-bridge-feedback.md)。

## 1. 目标

把长期记忆从「已有的存储与检索组件」接到「统一交互」的生命周期上：

1. **写入**：从交互与已验证结果提出长期偏好、事件经历、事实、经验等候选，
   经既有 consolidation / promotion 管线校验后写入。
2. **选择**：按当前任务选择**实际需要**的记忆进入上下文；全局偏好与任务局部要求
   的生效范围显式区分。
3. **纠正与数据擦除**：将对话里的记住和纠正请求作为记忆候选的证据，向宿主提供精确数据
   擦除及结算回执。冲突、来源、有效期与擦除状态均可解释。见
   [DEC-195](../decisions/DEC-195-autonomous-memory-and-data-erasure.md)。
4. **召回排序（可选增量）**：可验证回忆反馈、importance/使用信号与查询相关性分离的排序。
   **是否新增 API、分几步做由立项评审决定**——不得先冻结激活公式而遗漏完整交互闭环。
5. **分类读写**：按 [DEC-119](../decisions/DEC-119-six-memory-systems.md) 的六类契约接入
   人格、事件记忆、社交对象画像、世界模型记忆、目标记忆与技能记忆。

## 2. 范围与非目标

### 2.1 范围

- 协调层与 `IMemory` 之间的**记忆选择**接线：按当前工作召回、投影、装配。
- 记忆**候选**的提出与经既有 `MemoryConsolidator` 管线的写入路径。
- 记住与纠正的证据解析，以及独立宿主擦除入口的作用范围判定。
- 主体身份（`PrincipalContext.user_id`）与记忆 ACL 域（`MemoryScope.subject_id`）
  之间的**映射规则**落地（DEC-046 登记但未提供）。
- 可选的回忆反馈与使用信号增量。

### 2.2 非目标

- 向量召回复用 DEC-111/113 的供给与混合检索，ANN 与规模优化在专项验证后立项。
- **不做** 容量准入、归档与自动记忆衰退（归 M31）。
- **不做** 记忆中的授权描述替代当前有效授权：记忆里的 grant 描述**不能**当作授权来源。
- **不做** 跨 session/tenant 泄漏；跨会话召回继续服从**精确 scope/tenant ACL**。
- **不做** UI 的记忆管理界面（Mirage 负责）。
- **不新增**第二套记忆写入路径：写入**必须**走既有 consolidation / promotion 管线。

## 3. 设计与决策依据

- [DEC-123](../decisions/DEC-123-social-identity-directory.md)：社交对象身份与别名索引。
- [DEC-124](../decisions/DEC-124-social-attribute-assertions.md)：画像字段断言与时态检索。
- [DEC-125](../decisions/DEC-125-social-relationship-assertions.md)：关系断言与双端点清理。
- [DEC-126](../decisions/DEC-126-social-erasure-recovery.md)：目录与记忆库的擦除恢复。
- [DEC-127](../decisions/DEC-127-world-fact-address-and-freshness.md)：世界事实地址与新鲜度。
- [DEC-128](../decisions/DEC-128-navigation-world-fact-refresh.md)：导航重新观察和 AppModel 世代。
- [DEC-129](../decisions/DEC-129-durable-goals-and-commitments.md)：一次性目标与承诺持久状态。
- [DEC-130](../decisions/DEC-130-durable-recurring-goal-plans.md)：重复计划与持久触发标识。
- [DEC-131](../decisions/DEC-131-goal-corrections-and-reminder-receipts.md)：目标纠正与提醒回执。
- [DEC-132](../decisions/DEC-132-calendar-goal-plans.md)：带时区快照的日历计划。
- [DEC-133](../decisions/DEC-133-goal-store-live-authorization.md)：目标存储的当前授权。
- [DEC-134](../decisions/DEC-134-current-skill-procedure-recall.md)：按当前发布版本读取技能记忆。
- [DEC-135](../decisions/DEC-135-scoped-skill-procedure-writes.md)：按学习范围写入技能发布投影。
- [DEC-136](../decisions/DEC-136-exact-recovery-lesson-recall.md)：按工作流版本和失败签名读取恢复经验。
- [DEC-137](../decisions/DEC-137-exact-recovery-during-escalation.md)：自动失败升级优先读取精确恢复经验。
- [DEC-138](../decisions/DEC-138-evidenced-skill-hints.md)：以已结算技能调用为证据记录 SkillHint。
- [DEC-139](../decisions/DEC-139-environment-scoped-skill-memory.md)：技能记忆的环境范围。
- [DEC-140](../decisions/DEC-140-source-account-identity.md)：来源账号与当前交谈对象。
- [DEC-141](../decisions/DEC-141-automatic-record-pages.md)：交互结算后自动处理多页事件。
- [DEC-142](../decisions/DEC-142-social-message-evidence.md)：社交消息事件与发言者证据。
- [DEC-143](../decisions/DEC-143-social-message-references.md)：社交消息的发言者与引用对象。
- [DEC-144](../decisions/DEC-144-social-mention-extraction.md)：从已索引消息提取正文对象引用。
- [DEC-145](../decisions/DEC-145-durable-goal-dispatch-receipts.md)：一次性目标的持久派发身份与回执。
- [DEC-146](../decisions/DEC-146-goal-dispatch-polling.md)：一次性目标的周期到期派发。
- [DEC-148](../decisions/DEC-148-recurring-goal-dispatch.md)：重复目标触发的周期派发与提交回执。
- [DEC-149](../decisions/DEC-149-verified-goal-fulfillment.md)：用 Runtime 完成证据兑现一次性目标。
- [DEC-150](../decisions/DEC-150-goal-fulfillment-polling.md)：用持久回执周期发现待结算的一次性目标。
- [DEC-151](../decisions/DEC-151-live-goal-completion-publication.md)：核对时通过协调层自动发布 live 任务完成证据。
- [DEC-152](../decisions/DEC-152-goal-submission-reconciliation.md)：通过持久派发身份区分首次提交和只读对账。
- [DEC-153](../decisions/DEC-153-durable-task-admission-receipts.md)：以操作 ID 持久记录和回查 Runtime 准入结果。
- [DEC-154](../decisions/DEC-154-durable-before-live-task-admission.md)：在 Runtime 发布任务前持久化准入回执。
- [DEC-155](../decisions/DEC-155-durable-before-live-task-completion.md)：在 Runtime 发布成功终态前持久化验证事实。
- [DEC-156](../decisions/DEC-156-m30-implementation-freeze.md)：冻结 M30 剩余实施细则。
- [DEC-157](../decisions/DEC-157-scoped-durable-record-pages.md)：按写入范围保存 Record 页回执。
- [DEC-158](../decisions/DEC-158-loop-settlement-memory.md)：从设备和会话循环的结算事件提取事件记忆。
- [DEC-159](../decisions/DEC-159-evidenced-social-attribute-recording.md)：从已归因消息接纳社交画像候选。
- [DEC-160](../decisions/DEC-160-evidenced-social-relationship-recording.md)：从已归因消息提取有向社交关系。
- [DEC-161](../decisions/DEC-161-social-relationship-reference-evidence.md)：保留社交关系的前序发言证据。
- [DEC-162](../decisions/DEC-162-verified-world-fact-recording.md)：从已提交的验证事实记录结构化世界观察。
- [DEC-163](../decisions/DEC-163-skill-hint-candidate-report.md)：返回技能提示的候选处置报告。
- [DEC-164](../decisions/DEC-164-evidenced-conversation-commitments.md)：从已结算终答记录一次性承诺并返回创建回执。
- [DEC-165](../decisions/DEC-165-batched-conversation-commitments.md)：批量接纳同一终答中的一次性承诺。
- [DEC-166](../decisions/DEC-166-evidenced-recurring-plan-recording.md)：从已结算终答接纳固定间隔及日历重复计划。
- [DEC-167](../decisions/DEC-167-evidenced-agent-persona-suggestions.md)：从已记录用户消息提交待审人格建议。
- [DEC-177](../decisions/DEC-177-record-candidate-evidence-report.md)：通用 Record 的候选证据校验与分页处置。
- [DEC-178](../decisions/DEC-178-memory-recording-receipts.md)：宿主汇总六类写入处置。
- [DEC-179](../decisions/DEC-179-memory-recording-batches.md)：按类型批处理宿主候选并保留原始回执。
- [DEC-180](../decisions/DEC-180-explicit-preference-intent.md)：按当前工作和用户范围提交偏好记住与纠正。
- [DEC-181](../decisions/DEC-181-scoped-record-erasure.md)：逐记录擦除的精确版本和持久回执。
- [DEC-182](../decisions/DEC-182-host-record-forget-intent.md)：授权宿主遗忘、派生失效和跨重启续办。
- [DEC-183](../decisions/DEC-183-exact-memory-intent-target.md)：按范围、类型和主张键解析纠正与遗忘的当前目标。
- [DEC-184](../decisions/DEC-184-evidenced-preference-input-intents.md)：根据已接纳原文准备显式偏好意图并在提交时重新校验来源。
- [DEC-185](../decisions/DEC-185-advisory-preference-recall.md)：给模型提供带归属的可选偏好参考，保留任务与人格的准入边界。
- [DEC-186](../decisions/DEC-186-admitted-memory-use-receipts.md)：从实际获准的模型请求收集记忆版本使用回执。
- [DEC-187](../decisions/DEC-187-durable-memory-usage.md)：在 SQLite 记忆所有者内持久化版本使用计数。
- [DEC-188](../decisions/DEC-188-verified-world-memory-importance.md)：用已提交的验证事件确认世界事实的重要性。
- [DEC-189](../decisions/DEC-189-explicit-preference-importance.md)：按原输入和精确版本确认偏好重要性。
- [DEC-190](../decisions/DEC-190-durable-scope-erasure-receipts.md)：提供存储侧整范围擦除与持久回执。
- [DEC-191](../decisions/DEC-191-host-scope-forget-intent.md)：整范围擦除与派生清理回执，启动边界由 DEC-195 更新。
- [DEC-192](../decisions/DEC-192-read-only-scope-forget-status.md)：接通原请求的只读结算查询。
- [DEC-195](../decisions/DEC-195-autonomous-memory-and-data-erasure.md)：固定 Mira 自主决策、自动记忆衰退与宿主数据擦除的边界。
- [DEC-266](../decisions/DEC-266-autonomous-agent-decisions.md)：由 Mira 自主决定偏好写入、纠正和使用，明确默认对话与宿主数据管理的边界。
- [DEC-267](../decisions/DEC-267-admit-host-dialog-preference-evidence.md) 把 CLI 默认对话的外部偏好接到发言者社交画像，供同一对象跨会话互动时参考。
- [DEC-197](../decisions/DEC-197-prepared-preference-evidence.md)：将对话偏好首次提交绑定到已准备的正文和目标版本。
- [DEC-198](../decisions/DEC-198-reply-referenced-preference-correction.md)：用已确认投递的回复引用和原提案回执定位待纠正版本。
- [DEC-199](../decisions/DEC-199-first-person-preference-evidence.md)：从中英文第一人称自述准备回答风格和交流语言偏好。
- [DEC-200](../decisions/DEC-200-adjacent-preference-reference.md)：将「刚才」限定为同一工作内紧邻的来源提案。
- [DEC-201](../decisions/DEC-201-quoted-preference-reference.md)：按近期原话匹配来源提案并报告重复引文的歧义。
- [DEC-203](../decisions/DEC-203-preference-phrase-reference.md)：在已应用的偏好值中按连续词元定位纠正证据。
- [DEC-204](../decisions/DEC-204-first-person-preference-change.md)：从前后偏好自述准备纠正，并用完整旧值绑定同键记录版本。
- [DEC-205](../decisions/DEC-205-read-only-record-forget-status.md)：用原请求只读查询单条擦除的协调状态和目标版本冲突。
- [DEC-206](../decisions/DEC-206-resume-registered-record-erasure.md)：原工作退出后使用原请求和当前授权续办单条擦除。
- [DEC-207](../decisions/DEC-207-evidenced-preference-interpretation.md)：接通宿主自然表达解释的原文区间和版本校验。
- [DEC-208](../decisions/DEC-208-model-preference-interpretation.md)：通过隔离模型解释单条发言并复核原文引句。
- [DEC-209](../decisions/DEC-209-authorized-memory-use-recording.md)：按原工作授权转交 Gateway 使用回执。
- [DEC-210](../decisions/DEC-210-authorized-memory-value-reading.md)：仅在当前工作授权下读取精确版本的记忆价值信号。
- [DEC-211](../decisions/DEC-211-settled-memory-record-continuation.md)：由协调层续跑已对账结算工作的 Record。
- [DEC-212](../decisions/DEC-212-durable-record-snapshot-start.md)：在首个提取页执行前确认持久快照边界。
- [DEC-213](../decisions/DEC-213-recover-settled-record-from-input-ledger.md)：按持久输入结算回执恢复已知 Record 工作。
- [DEC-214](../decisions/DEC-214-discover-pending-settled-records.md)：按结算台账和页水位发现待续 Record。
- [DEC-215](../decisions/DEC-215-host-settled-memory-recovery-advance.md)：宿主受管推进待续恢复并收取作业结果。
- [DEC-216](../decisions/DEC-216-periodic-settled-memory-recovery.md)：用宿主持有的 Kairo 周期驱动推进和关闭。
- [DEC-217](../decisions/DEC-217-settled-recovery-coordinator-contention.md)：结算恢复在前台持锁时归还 Executor worker。
- [DEC-218](../decisions/DEC-218-repair-settled-memory-ledger-after-crash.md)：宿主启动时从原终态证据补齐结算回执。
- [DEC-219](../decisions/DEC-219-record-memory-source-before-runtime-settlement.md)：Runtime 发布终态前先确认最后已送达版本的记忆来源。
- [DEC-220](../decisions/DEC-220-project-runtime-memory-settlement-during-recovery.md)：周期推进进程内待登记的已持久结算与首次 Record。
- [DEC-221](../decisions/DEC-221-durable-world-fact-source-pages.md)：世界记忆从验证事实流分页写入并持久保存读取进度。
- [自动记忆与目标执行参考](../design/m30-memory-automation-references.md)：社交认知、到期执行与通用提取。
- [DEC-122](../decisions/DEC-122-durable-conversation-index.md)：持久片段和联合擦除。
- [DEC-121](../decisions/DEC-121-indexed-event-slices.md)：有界事件切片、索引重建与 Record 水位。
- [DEC-120](../decisions/DEC-120-agent-persona-admission.md)：人格目录、宿主任务绑定与 Gateway 版本准入。
- [DEC-119](../decisions/DEC-119-six-memory-systems.md) 与
  [六类记忆设计](../design/m30-memory-systems.md)：分类、事实源、写入、索引和读取契约。
- [记忆存储研究](../design/memory-storage-reference-study.md)与
  [维护计划](maintenance-2026-11-memory-storage.md)：SQLite 宿主接入、检索额度隔离和
  跨进程示例。持久会话片段索引已由 M30-12 交付，旧 JSON 导入仍待单独冻结。

- [DEC-109](../decisions/DEC-109-memory-preference-approval.md)：持久偏好提案、预览、
  显式确认/拒绝、冻结版本与删除失效；本轮不实现承诺与新世代。

- [DEC-107](../decisions/DEC-107-interaction-memory-lifecycle.md)：首批生命周期、
  确定性 scope 白名单与有界结果；不替代本计划其余实现细则的冻结。

- [DEC-069](../decisions/DEC-069-bounded-capacity-and-forgetting-lifecycle.md)
  §2（计入范围）、§3（分层遗忘）、§4（保护集合）——本阶段提供**价值信号**，
  M31 提供**淘汰裁决**。
- [DEC-068](../decisions/DEC-068-interaction-coordinator-and-principal-input-entry.md)
  §6（上下文组织）——本阶段提供「哪些记忆进入该工作的上下文」。
- [DEC-029](../decisions/DEC-029-memory-domains-and-learning-contracts.md)、
  [DEC-030](../decisions/DEC-030-learning-loop-runtime-semantics.md)（学习闭环）、
  [DEC-035](../decisions/DEC-035-context-curator-working-context.md)（Working Context 与晋升）、
  [DEC-057](../decisions/DEC-057-scoped-memory-read-and-apply-check-order.md)（scope 读取与 apply 顺序）、
  [DEC-058](../decisions/DEC-058-mutation-ledger-scope-binding.md)（台账 scope 绑定）、
  [DEC-059](../decisions/DEC-059-memory-kind-policy.md)（per-kind 策略）、
  [DEC-061](../decisions/DEC-061-memory-claim-key.md)（claim key 与冲突检测）、
  [DEC-064](../decisions/DEC-064-memory-event-surface.md)（记忆事件面）。
- [Context 与 Memory 设计](../design/context_and_memory_design.md)
  §5（记忆层级）、§6.1（MemoryScope）、§13（长期 Memory 写入）、§14（混合检索）。
- [Context Curator 设计](../design/context_curator_design.md) §13（Stage W4 晋升纪律）。
- [M36](m36-memory-agent-context-integration.md)交付可复用的受管记忆服务与请求准入；
  本里程碑的主体授权、持久承诺、完整纠正与删除交互及同范围新世代按各自工作项验收。
- [记忆代理与长期上下文参考研究](../design/memory-agent-reference-study.md)
  （2026-11-09，`MNT-202611-MA-01`；供 `M30-01/03/04/08` 评审：宿主记忆服务、
  有界记忆代理、既有写入管线、请求装配与删除失效；仅研究输入，未批准新 API 或实现范围）。

## 4. 冻结的契约语义（2026-10-28 由 DEC-070 冻结）

§4 的**行为契约**已由
[DEC-070](../decisions/DEC-070-long-term-memory-behavior-contract.md) 冻结：
写入（§1）、检索与选择（§2）、主体 → `MemoryScope` 映射（§3）、
承诺实体（§4）、纠正与删除（§5）、排序增量的延后（§6）。
门禁矩阵 `M30-G1`–`M30-G8` 同步定义于 DEC-070「验证方式」。

实施细则见 [DEC-156](../decisions/DEC-156-m30-implementation-freeze.md)。
当前验收判定以[验收矩阵](m30-memory-acceptance.md#1-当前验收矩阵)为准。

### 4.1 实施细则验收

| 工作项 | 所有者、契约与复用路径 | 验收依据 |
| --- | --- | --- |
| M30-02 / M30-15 / M30-37 | 当前主体及版本化 scope 摘要约束 `SqliteGoalStore` 的归属与版本，StoreChannel 和既有派发 Executor 分别负责存取及唤起 | M30-G3/G4 |
| M30-03 / M30-38 | 宿主汇集已归类候选，经合并或类型化 owner 写入。Memory Agent 在结算及输入对账后提取 Record。M30-38 接通各来源的生产触发和跨重启消费 | M30-G1/G2 |
| M30-05 | Interaction 提取偏好证据，独立宿主擦除入口核验归属、版本并提供回执，Recall 给 Mira 提供带归属的参考 | M30-G5/G6/G7 |
| M30-06 | Gateway 准入结果提供实际使用证据，记录所有者保存独立的值与使用投影 | M30-G2/G7 |
| M30-09 | Memory Agent 擦除 owner 保留屏障并约束同 scope 世代，执行句柄由原 owner 回收 | M30-G5/G6 |
| M30-07 / M30-08 | 验收文档管理证据和覆盖环境，本计划登记工作归属，新增契约同步设计及 API | M30-G8 |

| 决策点 | 选择 | 备选与理由 | 依据 |
| --- | --- | --- | --- |
| 状态所有者与命令路径 | 复用 Memory Agent、记忆管线、目标与擦除 owner | 影子记忆库会产生互相冲突的状态与删除回执 | DEC-070 / DEC-156 |
| 派生视图与时序 | 页回执、准入使用信号和世代屏障分别绑定其来源及精确范围 | 仅使用搜索命中或到达时间无法证明实际使用与新来源 | DEC-069 / DEC-156 |
| Executor 与依赖 | 复用现有 worker、StoreChannel 和宿主派发生命周期 | 私有队列无法与现有取消、背压和关闭语义统一 | DEC-107 / DEC-141 / DEC-146 |

## 5. 工作项

### 5.1 待完成实施项

2026-12-10 起优先交付社交关系认知。工作项保留原编号以便追溯，排期以下表为准。
已交付增量见第 5.2 节，调用点审查和逐项验收见
[宿主接线与端到端验收](m30-memory-acceptance.md#production-memory-lifecycle)。

| 顺序 | 工作项 | 本阶段交付 |
| --- | --- | --- |
| 1 | `M30-36` 社交关系网络 | 在普通对话中识别并保存第三方之间、外部个体与 Mira 之间的关系主张，验证更新和跨会话按需召回。CLI 已接通单对象召回、跨轮指代、共同导师推断、多来源反证和按日关系历史。Mirage 隔离 IPC 服务已接通普通消息归因、关系主张和精确对象对按需召回。 |
| 2 | `M30-38` 首条宿主闭环、`M30-04` 接线复验、`M30-07` 同步取证 | 选定一个实际宿主版本，普通对话和实际任务走现有协调层与 Gateway。结算自动记录，正常重启后在获准范围内召回，保存模型请求的来源和版本证据。先验证事件记忆与跨会话的发言者偏好。 |
| 3 | `M30-05`、`M30-09` | 接通实际对话的纠正与独立的宿主擦除入口。对同一范围验证旧记录退出召回、旧材料重投仍受阻断、新明确输入能重新落库。 |
| 4 | `M30-38` 剩余类别、`M30-36` | 接入人格配置、真实渠道的发言与画像、动作验证结果、已接纳承诺与技能运行结果。分别验证自动触发、类型化写入和对应消费方的行为。 |
| 5 | `M30-37`、`M30-06` | 用现有派发与记忆使用回执接口验证一次承诺按期执行及对账，并记录实际进入请求的记忆版本。其余恢复增强和排序增量转入缺陷驱动。 |
| 退出 | `M30-07`、`M30-08` | 用同一宿主构建和模型配置复跑全部核心场景，对齐契约、API 与代码。目标平台矩阵在首条真实宿主闭环后补跑，按实际结果更新完成状态。 |

核心能力范围以 DEC-070、DEC-119、DEC-156 为准。保留当前主体和 scope 隔离、来源与版本校验、
当前授权、Executor 生命周期、正常重启和基本去重。异常恢复、一致性增强、权限细化、性能与跨平台适配
暂缓到核心链路跑通之后。核心链路中实际发现的阻塞可随功能修复，记录复现和影响。新增 DEC 限于当前功能交付
需要的契约变更及已复现的阻塞。容量、归档和自动衰退继续由 M31 承接。

[DEC-196](../decisions/DEC-196-agent-owned-decisions-and-social-participation.md) 将对话对象的
偏好、Mira 的自我状态与已接委托按来源区分。兼容路径仍保存带来源的对话证据；实验入口由
[M37-02/03](m37-independent-agent-and-delegation.md#3-工作项与验收) 提供个体状态及接纳回执。
已交付目标和派发组件继续用于承诺恢复与核验，接纳由 Mira 的决定建立。

[DEC-202](../decisions/DEC-202-outward-and-task-conversations.md) 的对外会话使用 M30 六类检索
结果及其来源、当前版本、授权和实际使用信号。记忆与任务状态、近期交谈在模型请求中的
选择和退出由 [M37-10](m37-independent-agent-and-delegation.md#3-工作项与验收) 验收。

- [ ] `M30-05` 补齐记住和纠正请求的证据解析、精确范围与歧义处理，以及独立宿主数据擦除的可解释回执。已支持中英文偏好提案、目标解析和版本化纠正。User/Session 单条与整范围擦除均可只读查询（DEC-192/205），DEC-206 接通原工作退出后的单条续办。DEC-197 将首次提交绑定到原输入和首次解析的目标版本。DEC-198 支持明确回复引用，DEC-200 支持带「刚才」的相邻指代，DEC-201 支持逐字引用近期多轮输入，DEC-203 支持在多轮输入的已应用偏好值中找短语。DEC-199 支持从第一人称自述准备回答风格和交流语言提案，DEC-204 支持用完整旧值核对同一偏好的前后变化自述。DEC-207 交付原文区间准入，DEC-208 交付宿主可选的隔离模型解释。DEC-185 定义偏好召回的参考语义。DEC-195 将对话中的遗忘表达交给 Mira 自主判断。DEC-267 已在 Linux CLI 验证发言者社交画像的自主保存、纠正、召回和字段擦除，见[社交画像验收](m30-memory-acceptance.md#memory-chat-speaker-preferences)。整 Session 擦除仍覆盖会话记忆，见[整会话记忆擦除](m30-memory-acceptance.md#memory-chat-session-erasure)。Mirage 隔离服务已接入 Session Episode 删除并验证本地普通对话的社交画像。CLI 与 Mirage 隔离服务均已接通交流语言和回答风格的自然表达选择与原文校验。见 [CLI 自然表达验收](m30-memory-acceptance.md#memory-chat-natural-preferences)和 [Mirage 自然表达验收](m30-memory-acceptance.md#mirage-natural-preferences)。正式产品合并和多入口身份来源待验收。
- [ ] `M30-06` 从有证据的已确认重要性和 Gateway 实际准入产出价值信号，供 M31 消费。DEC-186/187 已交付实际请求回执、SQLite 持久幂等计数和擦除联动。DEC-188/189 已接通已验证世界事实和显式偏好意图的确认值，按精确版本联合读取。CLI 默认对话接通任务召回的 User/Session 版本入账和授权读回，覆盖跨进程累积、失败请求不计数及擦除清理，见[实际文件任务的使用反馈](m30-memory-acceptance.md#memory-chat-value-signals)。世界事实确认值的宿主接线待验收。
      [参考宿主闭环](m30-memory-acceptance.md#history-preference-host-loop)同时验证 M30-05 的模型提案、
      审批及偏好召回，以及 M30-06 的偏好版本使用回执入账。
      [DEC-209](../decisions/DEC-209-authorized-memory-use-recording.md) 接通活跃工作复核、提交前撤权回滚和原回执复投。
      [DEC-210](../decisions/DEC-210-authorized-memory-value-reading.md) 接通协调层的精确版本读取，
      复用活跃工作授权并在返回同一快照中的信号前再次核对。
- [x] `M30-53` 按 [DEC-270](../decisions/DEC-270-context-time-annotations.md) 接通模型请求的当前时钟、历史消息和记忆条目的紧凑时间标注。Linux Core 和 CLI 已验收五分钟分组、日历边界、旧索引与实际模型请求，见[上下文时间验收](m30-memory-acceptance.md#context-time-annotations)。
- [ ] `M30-09` 按 DEC-156 接通同 scope 删除后的新世代。旧来源、摘要、审批和在途结果继续受已有擦除屏障阻断，新明确输入可重新接纳。命令行宿主已验证旧范围阻断和另一会话继续运行，Mirage 主会话按 [DEC-265](../decisions/DEC-265-reset-external-dialog-memory-sessions.md) 保留产品会话 ID，并为新输入切换记忆 Session。通用同范围新世代仍待实现。与 M31 联验屏障保留与回收。
- [ ] `M30-36` 补齐社交域自动认知闭环。CLI 已接通普通消息发言者归因，跨会话沿用稳定对象，画像引用原对话事件，见[发言者证据验收](m30-memory-acceptance.md#memory-chat-speaker-attribution)。[DEC-273](../decisions/DEC-273-cli-social-relationship-memory.md) 接通 CLI 的具名第三方关系、发言者与 Mira 的关系及状态报告，见[普通对话关系验收](m30-memory-acceptance.md#memory-chat-social-relationships)。[DEC-274](../decisions/DEC-274-on-demand-social-memory-in-cli.md) 接通关系和偏好的按需查询，见[社交记忆按需召回验收](m30-memory-acceptance.md#memory-chat-on-demand-social-memory)。[DEC-275](../decisions/DEC-275-social-relationship-neighbor-recall.md) 接通单对象按谓词和方向召回，见[单对象关系查询验收](m30-memory-acceptance.md#memory-chat-social-neighbors)。[DEC-276](../decisions/DEC-276-cli-social-relationship-coreference.md) 接通跨轮指代，见[跨轮关系指代验收](m30-memory-acceptance.md#memory-chat-social-coreference)。[DEC-277](../decisions/DEC-277-cli-shared-mentor-evidence.md) 接通有双条关系报告支撑的共同导师推断，见[共同导师推断验收](m30-memory-acceptance.md#memory-chat-shared-mentors)。[DEC-278](../decisions/DEC-278-cli-social-relationship-reporters.md) 接通多来源报告和反证，见[多来源关系验收](m30-memory-acceptance.md#memory-chat-social-reporters)。[DEC-279](../decisions/DEC-279-cli-social-relationship-effective-dates.md) 接通关系报告的生效日期与精确对象对的按日召回，见[关系日期验收](m30-memory-acceptance.md#memory-chat-social-effective-dates)。[DEC-280](../decisions/DEC-280-external-dialog-speaker-evidence.md) 接通 Mirage 隔离 IPC 服务的普通消息归因和画像证据复用，见[外部普通对话归因验收](m30-memory-acceptance.md#mirage-dialog-speaker-evidence)。[DEC-281](../decisions/DEC-281-shared-dialog-relationship-memory.md) 提供共用工具与结算 API，Mirage 隔离 IPC 服务跑通普通对话关系写入和按需召回的回环及真实模型联验，见[关系记忆宿主验收](m30-memory-acceptance.md#mirage-dialog-relationship-memory)。正式产品合并、其他入口的账号绑定和跨平台账号同一性仍待验收。分别记录发言者、被指对象与行动者 Mira。宿主已有 M30-35/40～42 与 DEC-159～161 的账号、归因和候选接口，主动社会行为由 M37-05 验收。
- [ ] `M30-37` 把持久到期派发接到生产协调层。在常驻有效授权下，已承诺目标自动进入 Mira 的执行评估，无需逐次确认，并处理完成证据写入前进程丢失时的执行恢复。CLI `--serve-commitments` 已用真实模型验收一次性文本承诺的到期派发、交付前中断后重启评估及兑现。见 [CLI 到期验收](m30-memory-acceptance.md#memory-chat-due-commitment)和[中断恢复验收](m30-memory-acceptance.md#memory-chat-interrupted-commitment)。交付结果不明确的恢复按实际宿主的结果查询能力补验，Mirage 的产品接入由其集成工作跟踪。已有 M30-43～52 的扫描、持久派发与兑现，M37-03 接管实验入口的承诺接纳证据，M33 消费派发路径。
      [DEC-271](../decisions/DEC-271-cli-recurring-commitments.md) 接通 CLI 固定间隔文本任务，验证每次触发的独立交付回执和正常重启后的下一次派发。见 [固定间隔承诺验收](m30-memory-acceptance.md#memory-chat-recurring-commitment)。
      [DEC-247](../decisions/DEC-247-dispatch-due-commitments-from-memory-host.md) 在参考宿主中连通对话入库、派发执行及兑现，见[到期承诺联验](m30-memory-acceptance.md#history-durable-memory-host-dispatch)。
      [DEC-248](../decisions/DEC-248-bind-task-recorders-outside-input-serialization.md) 使准入和完成记录器绑定可与输入及 Record 扫描并行。见[并发派发验收](m30-memory-acceptance.md#history-concurrent-durable-goal-dispatch)。
      [DEC-229](../decisions/DEC-229-coordinated-goal-dispatch.md) 接通一次性目标的协调层准入和兑现，
      见[参考宿主验收](m30-memory-acceptance.md#history-coordinated-goal-dispatch)。
      [DEC-230](../decisions/DEC-230-coordinated-recurring-goal-dispatch.md) 接通重复计划的准入、
      对账和下一触发推进，见[参考宿主验收](m30-memory-acceptance.md#history-coordinated-recurring-dispatch)。
      [DEC-231](../decisions/DEC-231-recover-coordinated-goal-completion.md) 接通任务丢失后的
      持久结果兑现，见[进程终止验收](m30-memory-acceptance.md#history-coordinated-goal-completion-recovery)。
      [DEC-232](../decisions/DEC-232-evaluate-inflight-goal-recovery.md) 接通结果缺失时的恢复评估，
      见[在途任务评估验收](m30-memory-acceptance.md#history-inflight-goal-recovery-evaluation)。
      [DEC-233](../decisions/DEC-233-record-coordinated-goal-verification.md) 接通未决副作用持久核验，
      见[核验回执重放验收](m30-memory-acceptance.md#history-inflight-goal-recovery-verification)。
      [DEC-234](../decisions/DEC-234-continue-verified-coordinated-goals.md) 接通核验后的续跑准入
      和原承诺兑现，见[参考宿主续跑验收](m30-memory-acceptance.md#history-inflight-goal-continuation)。
      [DEC-235](../decisions/DEC-235-poll-interrupted-coordinated-goals.md) 接通周期扫描与宿主启动回调，
      见[自动续跑验收](m30-memory-acceptance.md#history-inflight-goal-automatic-recovery)。
      Linux 参考宿主用 `AgentLoop` 执行续跑并由后续扫描兑现原承诺，
      见[续跑执行验收](m30-memory-acceptance.md#history-inflight-goal-agent-loop)。
      [DEC-236](../decisions/DEC-236-redeliver-unstarted-goal-continuations.md) 接通派发切换后尚无
      执行事件的任务跨进程重新交付，见[跨进程验收](m30-memory-acceptance.md#history-goal-continuation-redelivery)。
      [DEC-237](../decisions/DEC-237-start-dispatched-goal-tasks.md) 接通一次性与重复派发的首次
      启动，见[到期执行验收](m30-memory-acceptance.md#history-dispatched-goal-execution)。
      [DEC-238](../decisions/DEC-238-redeliver-unstarted-goal-dispatches.md) 接通一次性派发已登记但
      尚未启动时的跨进程交付，见[双次退出验收](m30-memory-acceptance.md#history-initial-goal-redelivery)。
      [DEC-239](../decisions/DEC-239-redeliver-unstarted-recurring-occurrences.md) 接通已登记重复
      触发的跨进程启动恢复，见[重复触发恢复验收](m30-memory-acceptance.md#history-recurring-redelivery)。
      [DEC-250](../decisions/DEC-250-read-recurring-occurrence-history.md) 接通重复触发历史和验证完成证据查询，见[查询验收](m30-memory-acceptance.md#history-recurring-occurrence-query)。
      [DEC-251](../decisions/DEC-251-evaluate-interrupted-recurring-occurrences.md) 接通已开始的重复任务的重启评估，见[在途重复触发验收](m30-memory-acceptance.md#history-interrupted-recurring-occurrence)。
      [DEC-252](../decisions/DEC-252-record-recurring-occurrence-verification.md) 接通重复任务的持久核验及回执重放，见[核验验收](m30-memory-acceptance.md#history-recurring-occurrence-verification)。
      [DEC-253](../decisions/DEC-253-continue-verified-recurring-occurrences.md) 接通宿主显式续跑、派发切换和完成证据查询，见[续跑验收](m30-memory-acceptance.md#history-recurring-occurrence-continuation)。
      [DEC-254](../decisions/DEC-254-redeliver-unstarted-occurrence-continuations.md) 接通已切换但尚未启动的重复任务续跑自动交付，见[跨进程交付验收](m30-memory-acceptance.md#history-recurring-occurrence-continuation-redelivery)。
      [DEC-255](../decisions/DEC-255-poll-started-recurring-occurrence-recovery.md) 接通已有执行历史的重复任务自动核验与续跑，见[轮询恢复验收](m30-memory-acceptance.md#history-recurring-occurrence-automatic-recovery)。
      [DEC-256](../decisions/DEC-256-deliver-recurring-occurrence-receipts-to-host.md) 交付重复任务的持久启动回执，见[组合宿主验收](m30-memory-acceptance.md#history-durable-memory-host-occurrence-delivery)。
      [DEC-257](../decisions/DEC-257-reconcile-recurring-occurrence-completion.md) 接通重复任务从原任务持久结果补写完成证据，见[完成对账验收](m30-memory-acceptance.md#history-recurring-occurrence-result-reconciliation)。
      [DEC-258](../decisions/DEC-258-discover-recurring-recovery-owners.md) 接通启动时发现有待恢复重复触发的归属，见[归属发现验收](m30-memory-acceptance.md#history-recurring-recovery-owner-discovery)。
      [DEC-259](../decisions/DEC-259-run-recurring-recovery-without-due-dispatch.md) 接通仅扫描已有重复触发的恢复模式，见[独立恢复验收](m30-memory-acceptance.md#history-recurring-recovery-only)。
      [DEC-260](../decisions/DEC-260-discover-only-recurring-recovery-owners.md) 接通仅按重复触发恢复队列发现归属，见[恢复归属筛选验收](m30-memory-acceptance.md#history-recurring-recovery-only-owner-discovery)。
      待生产宿主与真实模型、设备联验。
- [ ] `M30-38` 把各类型化写入入口接入统一、默认的持久事件触发与跨重启消费。验收无显式记忆指令的普通交互、分类写入、重放去重和擦除后阻断。CLI 已验证同会话的近期续聊、按需历史召回，以及实际只读文件任务结算后的验证事实写入和跨重启召回。CLI 已用回环模型和真实模型验证普通自述经 Mira 自主选择写入，在新进程的新会话中实际准入。CLI 默认启动路径接通已配置人格版本的跨重启消费。CLI 文件检查接通当前版本技能、可选提示的实际结算写入和后续检查入模。见 [技能验收](m30-memory-acceptance.md#memory-chat-file-skill)。Mirage 隔离服务已联验 Session Episode、发言者社交画像和已配置人格。人格分别在普通对话和重启后的只读任务中实际准入。正式接线待合并。[Mirage 人格验收](m30-memory-acceptance.md#mirage-agent-persona) · [CLI 人格加载验收](m30-memory-acceptance.md#memory-chat-agent-persona) · [Mirage 自然表达验收](m30-memory-acceptance.md#mirage-natural-preferences) · [跨重启历史检索](m30-memory-acceptance.md#memory-chat-older-history-recall) · [实际任务验收](m30-memory-acceptance.md#memory-chat-verified-file-task)。
      [DEC-268](../decisions/DEC-268-record-cli-agent-selected-commitments.md) 接通 CLI 由 Mira 选择的一次性承诺、终答取证写入和跨进程新会话消费，见[承诺验收](m30-memory-acceptance.md#memory-chat-agent-commitment)。
      CLI 普通对话也能在终答成功结算后记录 Mira 自主接纳的固定间隔承诺，见 [DEC-271](../decisions/DEC-271-cli-recurring-commitments.md)。
      [DEC-272](../decisions/DEC-272-recall-active-recurring-plans.md) 接通 CLI 跨进程跨会话召回活跃计划及当前的下一次触发，见[重复计划召回验收](m30-memory-acceptance.md#memory-chat-recurring-plan-recall)。
      命令行宿主已用真实 HTTPS 模型验证普通终答自动写入 Session Episode。发言者社交画像在另一个进程的新会话中作为参考进入请求。
      命令行宿主默认按主体重开同一 Session，并以真实模型验证历史对话片段进入重启后的模型请求。
      [DEC-264](../decisions/DEC-264-admit-host-conversation-settlements.md) 接通宿主自有对话的持久终态。
      Mirage 普通对话和只读 Agent 对话经真实模型验证结算写入、重启后 Gateway 准入和不同会话隔离。
      继而接通 Mirage 的会话删除及主会话重置，见[擦除联验](m30-memory-acceptance.md#mirage-session-memory-reset)。产品合并、依赖锁更新及其余类型化来源继续按现场矩阵交付。见[Mirage Episode 联验](m30-memory-acceptance.md#mirage-session-episode)和[命令行会话重启联验](m30-memory-acceptance.md#2026-12-08-同一会话重启续聊)。
      [DEC-211](../decisions/DEC-211-settled-memory-record-continuation.md) 接通已绑定结算工作的
      批次续跑及失败恢复。
      [DEC-212](../decisions/DEC-212-durable-record-snapshot-start.md) 接通首个页失败之前的
      快照持久化及重新绑定后的恢复。
      [DEC-213](../decisions/DEC-213-recover-settled-record-from-input-ledger.md) 接通已知结算工作重开后的
      退役绑定和来源上界校验。
      [DEC-214](../decisions/DEC-214-discover-pending-settled-records.md) 接通带游标的待续发现及逐项诊断。
      [DEC-215](../decisions/DEC-215-host-settled-memory-recovery-advance.md) 接通宿主单次推进、
      在途管理、结果收取与冷恢复绑定回收。
      [DEC-216](../decisions/DEC-216-periodic-settled-memory-recovery.md) 接通常驻周期、授权刷新和关闭，
      见[周期恢复验收](m30-memory-acceptance.md#history-periodic-settled-memory-recovery)。
      Linux 离线宿主已验证[由外部强制终止进程后的恢复](m30-memory-acceptance.md#history-settled-memory-process-crash)，
      覆盖记录页回执前后的重放和擦除屏障。
      [DEC-217](../decisions/DEC-217-settled-recovery-coordinator-contention.md) 处理前台输入与恢复竞争，
      见[单 worker 验收](m30-memory-acceptance.md#history-settled-recovery-coordinator-contention)。
      [DEC-218](../decisions/DEC-218-repair-settled-memory-ledger-after-crash.md) 补齐终态事件已持久而输入台账
      尚未结算时的[重启恢复](m30-memory-acceptance.md#history-settled-memory-ledger-repair)。
      [DEC-219](../decisions/DEC-219-record-memory-source-before-runtime-settlement.md) 接通 Runtime 终态发布前的
      持久证据，见[宿主结算前的恢复验收](m30-memory-acceptance.md#history-record-before-runtime-settlement)。
      [DEC-220](../decisions/DEC-220-project-runtime-memory-settlement-during-recovery.md) 在运行中补齐原结算回执并
      自动接纳首次 Record，见[进程内周期验收](m30-memory-acceptance.md#history-live-settled-memory-projection)。
      [DEC-221](../decisions/DEC-221-durable-world-fact-source-pages.md) 接通世界记忆的任务事件消费与持久游标，
      见[世界记忆事件分页验收](m30-memory-acceptance.md#history-durable-world-fact-pages)和
      [独立进程恢复验收](m30-memory-acceptance.md#history-world-fact-process-crash)。
      [DEC-222](../decisions/DEC-222-durable-skill-hint-source.md) 持久化技能工具成功调用的来源，
      接通按原事件的技能提示续写，见[技能提示来源验收](m30-memory-acceptance.md#history-durable-skill-hint-source)。
      [DEC-223](../decisions/DEC-223-durable-skill-hint-source-pages.md) 接通会话内跨载体任务的
      技能来源分页与持久进度，见[技能来源分页验收](m30-memory-acceptance.md#history-durable-skill-hint-pages)。
      [DEC-224](../decisions/DEC-224-durable-skill-hint-session-discovery.md) 接通按学习范围发现
      跨会话的待续技能来源，见[技能会话发现验收](m30-memory-acceptance.md#history-skill-hint-session-discovery)。
      [DEC-225](../decisions/DEC-225-periodic-skill-hint-recovery.md) 接通技能提示的参考宿主
      周期恢复，见[技能周期恢复验收](m30-memory-acceptance.md#history-periodic-skill-hint-recovery)。
      [DEC-226](../decisions/DEC-226-session-world-fact-consumption.md) 接通世界记忆的会话级消费，
      见[跨任务消费验收](m30-memory-acceptance.md#history-world-fact-session-consumption)。
      [DEC-227](../decisions/DEC-227-periodic-world-fact-consumption.md) 接通世界事实的参考宿主
      周期消费，见[周期入库验收](m30-memory-acceptance.md#history-periodic-world-fact-consumption)。
      [DEC-228](../decisions/DEC-228-host-memory-recovery-composition.md) 接通结算 Record、技能提示和
      世界事实的共同宿主装配，见[参考宿主联验](m30-memory-acceptance.md#history-host-memory-recovery-composition)。
      [DEC-240](../decisions/DEC-240-discover-world-fact-source-sessions.md) 接通世界事实的持久会话发现，
      见[跨进程发现与消费验收](m30-memory-acceptance.md#history-world-fact-session-discovery)。
      [DEC-241](../decisions/DEC-241-consume-conversation-commitments-from-settlements.md)
      接通已授权会话的承诺分页和周期入库，见[承诺消费验收](m30-memory-acceptance.md#history-conversation-commitment-consumption)。
      [DEC-242](../decisions/DEC-242-discover-conversation-commitment-sources.md)
      接通承诺来源的跨会话发现与恢复，见[承诺跨进程验收](m30-memory-acceptance.md#history-conversation-commitment-discovery)。
      [DEC-243](../decisions/DEC-243-interpret-conversation-commitments-with-model.md)
      接通承诺模型分类和目标写入，见[模型分类验收](m30-memory-acceptance.md#history-model-conversation-commitments)。
      [DEC-244](../decisions/DEC-244-commit-conversation-goals-with-receipts.md)
      接通对话承诺、重复计划与终答回执的原子写入，见[游标提交前的恢复验收](m30-memory-acceptance.md#history-conversation-commitment-receipt)。
      [DEC-245](../decisions/DEC-245-interpret-local-calendar-commitments.md)
      在宿主提供时区快照时接通终答本地日历计划，见[日历承诺验收](m30-memory-acceptance.md#history-local-calendar-commitments)。
      [DEC-246](../decisions/DEC-246-compose-durable-memory-recovery-host.md)
      将对话承诺纳入持久记忆宿主装配，见[四条恢复路径联验](m30-memory-acceptance.md#history-durable-memory-host-four-paths)。
      参考宿主可启用 M30-37 的到期派发，见[入库、执行与兑现联验](m30-memory-acceptance.md#history-durable-memory-host-dispatch)。
      [DEC-249](../decisions/DEC-249-recover-multiple-world-fact-mappings.md) 接通同一宿主的多项世界事实映射，见[多事实联验](m30-memory-acceptance.md#history-multiple-world-fact-mappings)。
      同一条普通终答的到期承诺和重复计划均已通过参考宿主执行，见[重复触发回执验收](m30-memory-acceptance.md#history-durable-memory-host-occurrence-delivery)。
      生产宿主接线、周期派发背压及六类持久触发按验收矩阵推进。

### 5.2 已完成实施增量

以下为已验收的各次实施增量。对应环境和结果见[验收索引](m30-memory-acceptance.md#2-按交付能力查证)。

#### 基础范围、记忆类型与事件记忆

- [x] `M30-01` 立项与实施细则冻结。DEC-107/109 和 DEC-119 的已落地契约由 DEC-156 补齐，验收归属见 §4.1。
- [x] `M30-02` 主体 → MemoryScope 映射规则与租户隔离落地（User/Session/Application 内部摘要，自动 User + 当前 Session 白名单，当前授权及归属校验；Linux 离线验收）。
- [x] `M30-03` 在既有写入边界批量处理六类候选并汇总处置。通用 Record 提供证据拒因，批次保留原始类型回执。Linux 离线验证授权、错误隔离、取消及幂等；显式偏好沿既有审批入口。生产触发和重启消费由 M30-38 验收。
- [x] `M30-04` 按当前工作的记忆选择与上下文装配接线（目标/最新约束、队列接纳边界、Gateway P4 候选、Layer 0 准入与失效探针；Linux 离线验收）。
- [x] `M30-10` 冻结六类契约并交付宿主可配置的独立召回组，验证类别配额、ACL、
      追加查询、去重和 Gateway 候选失效（Linux 离线首增量）。
- [x] `M30-11` 提供按租户与 Agent ID 读取生效人格的宿主 API 及 Gateway 接线，
      验证重载、回滚、授权、角色边界、预算和在途失效（Linux 离线）。
- [x] `M30-12` 交付持久会话片段索引、召回和联合擦除。消费 M30-17 的有界事件切片，验收时间过滤、重建、重开与联合擦除（Linux 离线）。
- [x] `M30-17` 交付 Session/Task/type 的有界事件切片和 Record 取证水位供 M30-12 等入口消费。验收空页、重开、时间边界、错误传播及擦除屏障（Linux 离线）。
- [x] `M30-39` 接通结算后同一 Record 作业内的有界多页提取，验收固定快照、页上限、部分失败和续跑（Linux 离线）。

#### 社交与世界事实

- [x] `M30-18` 交付 M30-13 的社交身份目录，验收同名、跨域、版本覆盖与擦除后重开。
- [x] `M30-19` 交付 M30-13 的画像字段断言，验收来源、有效区间、记录时间、字段索引与跨域隔离。
- [x] `M30-20` 交付有向关系断言，验收有序端点、谓词与时态索引、重开和对象双端擦除。
- [x] `M30-21` 交付目录与记忆库的联合擦除恢复，验收重开、数据库绑定及环境范围隔离。
- [x] `M30-22` 交付结构化世界事实写入及双时态读取，验收隔离、过期、刷新与重开。
- [x] `M30-23` 交付导航重新观察及 AppModel 版本联动，验收过期、换版、取消和撤权。
- [x] `M30-35` 交付消息来源账号的持久身份解析与首次接纳，验收跨来源绑定、同名、重放、迁移和擦除（Linux 离线）。
- [x] `M30-40` 交付已持久消息的发言归因索引，验收同会话多来源、证据冲突、有界召回、重开和擦除后重放（Linux 离线）。
- [x] `M30-41` 接通已索引社交消息的参与者查询，验收发言者、账号提及、引用消息、同名候选和擦除隔离（Linux 离线）。
- [x] `M30-42` 交付已索引对话的模型正文引用提取，验收群聊中名称、前序发言指代、证据边界、取消和擦除（Linux 离线）。

#### 目标与承诺

- [x] `M30-24` 交付一次性任务与承诺的持久状态和到期索引，验收归属、结算、重开和擦除。
- [x] `M30-25` 交付固定 UTC 间隔重复计划，验收到期索引、版本化触发、重开去重和取消。
- [x] `M30-26` 交付一次性目标纠正与提醒回执，验收历史、计数、重试、重开和联合擦除。
- [x] `M30-27` 交付按本地时分与星期计算的日历计划，验收夏令时、规则耗尽、重开和换版。
- [x] `M30-28` 交付目标存储的当前授权入口，验收精确归属、操作隔离、撤权与重试（Linux 离线）。
- [x] `M30-43` 交付一次性目标的待派发查询、稳定准备身份与提交回执，验收重启去重、纠正、取消和擦除（Linux 离线）。
- [x] `M30-44` 通过 Executor 周期发现一次性到期目标，复用稳定 ID 调用宿主任务提交接口，验收分页、重开续派、取消和关闭（Linux 离线）。
- [x] `M30-45` 通过同一 Executor 派发器发现重复计划到期触发，在提交确认后原子推进计划，验收历史回执、积压补跑、重启对账、撤权和擦除（Linux 离线）。
- [x] `M30-46` 通过唯一的持久任务完成证据兑现原版本的一次性目标，验收 Runtime 终态和主体归属、重启重放、冲突及擦除（Linux 离线）。
- [x] `M30-47` 在 Executor 派发器内分页核对已派发的一次性目标并补结算，验收重开、授权、过期后的合法兑现及其他派发继续推进（Linux 离线）。
- [x] `M30-48` 在待结算扫描中自动从匹配的 live Runtime 终态发布完成证据并兑现，验收并存任务、授权恢复和跨重开补结算（Linux 离线）。
- [x] `M30-49` 在一次性目标和重复计划的派发器中区分首次提交与按原操作 ID 的只读对账，验收并发、重开与后续项继续推进（Linux 离线）。
- [x] `M30-50` 持久记录 Runtime 已确认的任务准入并按原操作 ID 对账，验收实际命令、归属、重启与回填（Linux 离线）。
- [x] `M30-51` 在任务发布到 Runtime 注册表前确认持久准入回执，验收可见性、失败拒绝、归属和重启对账（Linux 离线）。
- [x] `M30-52` 在 Runtime 发布成功终态前确认持久验证事实，验收可见性、失败重试、接管、取消和重启兑现（Linux 离线）。

#### 技能记忆

- [x] `M30-29` 交付按当前已授权发布版本读取 `Procedure`，验收版本切换、撤回、归属和重开（Linux 离线）。
- [x] `M30-30` 交付同一技能发布在多个学习 scope 的独立写入，验收旧回执、擦除与并发同步（Linux 离线）。
- [x] `M30-31` 交付宿主按当前学习 scope、工作流版本与失败签名读取恢复经验，验收旧库和范围隔离（Linux 离线）。
- [x] `M30-32` 接通自动失败升级的精确恢复经验检索，验收总预算、回补和迟到失效（Linux 离线）。
- [x] `M30-33` 交付带技能调用证据的 `SkillHint` 写入与当前版本读取，验收归属、撤权和擦除（Linux 离线）。
- [x] `M30-34` 交付按工作或社交环境隔离的技能记忆范围，验收换绑、事件与技能隔离及擦除。

### 5.3 能力验收汇总

保留原编号以便追溯。下列是对子项的验收汇总，后续工作由对应的实施项或发布门禁承接。

| 原编号 | 已验收的实现范围 | 后续依赖 |
| --- | --- | --- |
| `M30-13` 社交身份、画像及关系存储 | M30-18～21 已完成。稳定对象和关系、同名歧义、属性证据、环境内索引和联合擦除均有 Linux 验收 | 生产消息、跨来源同人判断与自动认知闭环见 M30-36 |
| `M30-14` 世界模型事实 | M30-22/23 已完成（Linux / Simulator）。环境与应用事实、双时态和过期重新观察均有证据 | 生产环境键与目标平台见验收文档 |
| `M30-15` 目标和承诺持久层 | M30-24～28 已完成。版本、授权、到期索引、取消、重复计划与重启去重均已验收，兑现证据补充见 M30-46 | 实际到期执行由 M30-37 负责，主动提醒与打断预算由 M33 负责 |
| `M30-16` 技能版本化记忆 | M30-29～34 已完成 Linux 离线验证。发布版本、撤回、版本迁移、遵循当前权限的读取及环境隔离均有证据 | 原定生产目录、真实授权和环境联动待验收，追踪在 M30-07 的[补跑项](m30-memory-acceptance.md#3-里程碑关闭与补跑) |

## 6. 测试与退出条件

真实宿主验收记录必须写明事件来源、触发条件、执行入口、数据去向、消费方和可观察结果。首条链路
使用真实模型、两个普通交互会话及一项实际环境任务。先核对自动写入和重启后模型请求中的记忆，再复验
纠正、擦除与明确新输入的生命周期。六类记忆各保留一份宿主证据，接口、脚本模型和离线测试证据继续用于回归。

- `M30-07`（In Progress）管理 [M30-G1～G8 验收矩阵](m30-memory-acceptance.md#1-当前验收矩阵)及
  [目标宿主、模型和全平台补跑](m30-memory-acceptance.md#3-里程碑关闭与补跑)。
- `M30-08`（In Progress）管理最终决策、设计、API、术语和总计划同步，在实施与平台验证齐备后复核。
- 实施项和上述验收工作通过后，才在总计划将 M30 标为 Completed。

## 7. 风险与阻塞

- **依赖 M28/M29**：本阶段依赖上下文归属与并发归属已冻结。
- **价值公式风险**：issue #111 §4 明确「不应先冻结激活公式而遗漏完整交互闭环」。
  本阶段**先交付闭环**，排序增量按可选项推进；**未经验证的模型评分不得**成为
  全部规则（DEC-069 §3/F1）。
- **范围界定风险**：`MemoryScope.subject_id`（记忆 ACL 域）与
  `PrincipalContext.user_id`（安全主体）是**两个不同语义**（DEC-046），
  映射规则必须显式，不得隐式复用同一字符串。

## 8. 验证记录

见 [M30 验收文档](m30-memory-acceptance.md)，包括当前矩阵、能力证据索引和完整历史记录。

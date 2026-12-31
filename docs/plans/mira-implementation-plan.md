# Mira 实施总计划

> 状态：In Progress
> 负责人：Mira Maintainers
> 更新日期：2026-12-31

## 架构收敛与产品重构：当前进度

**[M47 任务收敛](m47-task-convergence.md) 已完成，[B05 记忆](b05-memory.md) 已启动。** Mira 已从唯一服务验证[到期报表交付](../../tests/m48/m46_managed_service_test.cpp#L568)、[任务派遣子工作](../../tests/m48/m47_managed_tasks_test.cpp#L9)、[无新来信续办自主目标](../../tests/m48/m47_managed_tasks_test.cpp#L202)和[交付未明只查不重发](../../tests/m48/m47_managed_tasks_test.cpp#L337)。[B05-06](b05-memory.md#b05-06f) 已完成两项评分范围内的 S09 受控验证。B05-07 尚须用同一候选版本联合复验 S02、S04、S07、S08、S09。

M41–M48 **8 项里程碑完成**。[八个交付批次](../design/implementation-sequence.md)中 **4 批通过**。前者包含需求、设计和内部接线，不能换算为产品完成百分比。

| 批次 | 验收进展 | 已验证范围或尚缺证据 |
| --- | --- | --- |
| B01 · [M44](m44-public-contract-and-retirement.md) | 已通过 | 新宿主契约、旧资产裁撤、源码与安装消费；不发布中间 SDK |
| B02 · [M45](m45-runtime-coordination.md) | 已通过 | 内部收件、交接与关闭。后续已撤会话接管，资源让出在工具和平台侧处理 |
| B03 · [M46 §2.16](m46-conversation-capability.md) | 已通过 | 04a–t 完成 Mira 受控联验。`open + receive` 只将来信交给对外角色，正文不外发，显式工具才发布。原 §26 验收仍撤销，02/03 已取消 |
| B04 · [M47](m47-task-convergence.md) | 已通过 | S01、S05、S06 受控验收：按需分工、一次和周期约定、改撤、无输入续办、一层子工作与原操作查证。02a 已替代，不恢复旧路径 |
| B05 · [记忆](b05-memory.md) | 进行中，未验收 | 已接通交付经历、分项补记、目标、自我、社会属性与有向关系召回。B05-02b 已核对六类来源，验证任务观察、技能与内部经历重开入模，支持查询自我旧版、改约、计划期次及跨窗口属性和关系变化。已结算任务支持默认自动补记，未选记来信按遗忘凭据补清残留正文，周期清扫分批执行，关闭共用宿主期限。SQLite 文件预算覆盖回收和检查点。B05-03 已验证多消息独立检索、候选竞争与实际入模。[B05-05l 至 n](b05-memory.md#b05-05l) 已核对在线回看竞争、同源多次注入、迟到写入和未结交付补记。[B05-05](b05-memory.md#b05-05o) 已完成同源偏好、独立提醒、衍生内容失效与索引重建验证。[B05-06b 至 d](b05-memory.md#b05-06b) 已验证失效项优先、两项评分与缺分背压、正式入口回收及续写。[B05-06e、06f](b05-memory.md#b05-06e) 已验证长期续评、恢复淘汰、保护范围阻塞与回收结束时的四文件占用。真实自身情绪暂缓接入。B05-07 联合验收 0/5 |
| B06 · [流程](../design/workflow-convergence.md) | 未验收 | 环境图、嵌套、失败交还原任务及工具和资源联验待完成。当前 [define_workflow](../../src/host/host_service.cpp#L63) 仍不支持 |
| B07 · Mira 全服务 | 未验收 | 同一候选版本隔离复验全部场景，不能拼接各批历史通过数 |
| B08 · [Mirage](../design/conversation-cutover.md) | 未验收 | B07 后才替换宿主装配；本阶段不接 Miracle |

[M48](m48-agent-architecture.md) 13/13 是跨批次的内部接线，不是第九批。四角色独立选模，三个业务角色共用循环驱动；记忆角色在后台发起结构化推理。B03 不证明真实模型、渠道或设备效果。`MIRA-20261208-001` 仍待原部署复验，角色装配偶发失败根因未知，追踪条件见 [M46 §2.16](m46-conversation-capability.md)。

## 当前阶段的需求、设计和决策依据

2026-12-21 维护者审查通过[产品需求基线 1.0](../design/product-requirements.md)，
[M41](m41-product-baseline.md) 完成。现行基线 **1.6** 按 [DEC-325](../decisions/DEC-325-role-messages-and-continuity.md) 明确共享经历、按消息唤醒和当前对话连续性，按 [DEC-303](../decisions/DEC-303-task-convergence.md) 取消 Harness 工作预算，按 [DEC-317](../decisions/DEC-317-role-context-and-action.md) 明确各角色分别维护上下文，决策智能体指导行动，对外智能体主动执行，模型正文不自动发送。按 [DEC-316](../decisions/DEC-316-external-timeline.md) 明确对外智能体按时间维护全部对外消息，不按对象或环境分上下文；沿用 [DEC-309](../decisions/DEC-309-basic-tool-choice.md) 允许直接使用默认可用的 `exec`。[M42](m42-target-architecture.md) 六组目标设计已全部确认并冻结：
[目标架构与状态所有权](../design/target-architecture.md)、
[唯一宿主入口与收件顺序](../design/host-intake.md)、[角色、任务和执行交接](../design/task-handoff.md)、
[记忆、历史与未结工作](../design/memory-continuity.md)、[能力、权限与效果](../design/capability-effects.md)及
[生命周期、依赖与整体复核](../design/runtime-lifecycle.md)。启动即在既有授权内自主运行，桌面有人使用时让出，空闲后自动续办。
[M43](m43-convergence-plan.md) 八组规划已全部确认，存量差异、裁撤顺序与受限验证方案评议完成。
第一组[对话入口与 Mirage 装配](../design/conversation-cutover.md)已确认：[DEC-301](../decisions/DEC-301-conversation-cutover.md)
明确弃用旧版，不做兼容、迁移或版本回退；新版先受限验证，问题在新版修复。
第二组[收件与运行收敛](../design/runtime-convergence.md)及 [DEC-302](../decisions/DEC-302-runtime-convergence.md) 已确认：
合并受理判断，交付按操作留证；统一运行协调，先消除占池等待再移除私有执行器生命周期。
第三组[任务收敛](../design/task-convergence.md)及 [DEC-303](../decisions/DEC-303-task-convergence.md) 已确认：
按明确决定安排工作，撤历史分类自动建约、到期专用文本循环和 Mirage 独立任务编排。
第四组[记忆收敛](../design/memory-convergence.md)及 [DEC-304](../decisions/DEC-304-memory-convergence.md) 已确认：
彻底删除 User 专属偏好与 Mirage 单独偏好服务，撤宿主拼接历史和分类恢复编排；保留社会取证，统一推进未结事项。
第五组[能力收敛](../design/capability-convergence.md)及 [DEC-305](../decisions/DEC-305-capability-convergence.md) 已确认：
按原操作核权与防重后撤两套局部派发表，撤宿主会话裁决和模型隐式换源，逐笔核算消耗；分别验收思考别名及截断。
第六组[流程收敛](../design/workflow-convergence.md)及 [DEC-306](../decisions/DEC-306-workflow-convergence.md) 已确认：
有向图逐边核对现场，原任务内直接嵌套，撤流程转技能别名、旧策略选择与失败钩子。
第七组[安装契约与其余资产](../design/asset-convergence.md)及 [DEC-307](../decisions/DEC-307-asset-convergence.md) 已确认：
源码与安装包提供同一宿主契约，保留模拟器、视觉桥与跨平台验证，撤独立装配示例、基线运行时和独立时序规则引擎。
第八组[分批实施与受限验证](../design/implementation-sequence.md)及 [DEC-308](../decisions/DEC-308-implementation-sequence.md) 已确认：
按 [DEC-321](../decisions/DEC-321-real-service-dependencies.md) 修订顺序：B02 后先做真实角色、任务与记忆的内部能力，再装配唯一入口合验。Mira 完整复验后才接入 Mirage。

## 旧版计划与实施记录（历史）

以下 v1 边界、旧宿主装配和验收记录仅说明当时版本，不作为新版交付要求或当前进度。

2026-12-16，[M40 统一工具接入](m40-unified-tool-access.md) 完成。原生与 MCP 工具已在 Mirage 桌面和持久入口联验。默认历史的承诺在回复保存后确认，到期任务独立投递。跨库中断恢复由 [M37-08](m37-independent-agent-and-delegation.md) 跟踪。

2026-12-16，[M40-04o27](m40-unified-tool-access.md) Mirage 生产服务按 Mira 本轮工具清单生成提示，核算输出与历史压缩预算。

2026-12-16，[M40-04o22 至 o23](m40-unified-tool-access.md) 在 Mirage 隔离 Workflow 与工具经验，验证清除当前档案用户记忆和重启重投。
2026-12-16，[M40-04o24](m40-unified-tool-access.md) 在 Mirage 验证对话视图按轮固定获准工具名称，撤权即时生效，新授权在下一轮重新投影并核对模型别名。
2026-12-16，[M40-04o25](m40-unified-tool-access.md) 已验证受管单轮执行的 SocialDirectory 绑定，宿主只提供已认证主体与持久目录，画像写入仍由 Mira 决定。
2026-12-16，[M40-04o26](m40-unified-tool-access.md) 在 Mirage 生产持久轮次验证社交工具、跨档案隔离和成对擦除恢复。Linux Debug 两仓全量分别通过 250/250、149/149。

2026-12-16，[M40-04o20 至 o21](m40-unified-tool-access.md) 统一原生与 MCP 的保留名，在 Mirage 验证了跨发现页的模型别名冲突及独立 Workflow 授权。

2026-12-16，[M40-04o19](m40-unified-tool-access.md) 在 Mirage 生产工具对话保留输入来源，核对重启、来源冲突、诊断裁剪与删除。

2026-12-16，[M40-04o18](m40-unified-tool-access.md) 修复工具审计参数混入历史发言，在 Mirage 受管对话验证文件引文拒绝、发言者偏好召回与撤权重投。

2026-12-16，[M40-04o17](m40-unified-tool-access.md) 已在 Mirage 生产工具对话验证当前档案的已确认偏好召回、使用回执、撤权重启和档案隔离。

2026-12-16，[M40-04o16](m40-unified-tool-access.md) 已验证嵌入轮次可同时使用受管记忆与工具历史，并核对预算、撤权与分段阅读。

2026-12-16，[M40-04o15](m40-unified-tool-access.md) 在 Mirage 绑定本地档案主体，验证共用学习库时的工具经验隔离与重启恢复。

2026-12-16，[M40-04o14](m40-unified-tool-access.md) 修复 Mirage 共享执行会话下命令输出跨历史读取与配额混用。

2026-12-16，[M40-04o9 至 o13](m40-unified-tool-access.md) 在 Mirage 生产入口验证了长历史检索、结算来源保留、中断提示和撤权后的工具执行经验召回。受管入口验证了到期跟进的核销与重投。

2026-12-16，[M40-04o6 至 o8](m40-unified-tool-access.md) 已联验受管入口的文件读取、记忆、承诺及撤权后的到期跟进。Mirage 生产服务在终态保存期间拒绝迟到的取消请求，回执仍可查询。

2026-12-16，[M40-04o4/o5](m40-unified-tool-access.md) 已联验 Mirage 生产工具回执。Mira 统一核对消息重投和冲突，Mirage 在保存终态后发布回复，保存未确认时保留核对依据。

2026-12-16，[M40-04o3](m40-unified-tool-access.md) 已联验 Mirage 工具任务在执行前取消。关闭历史时释放根任务，服务退出时结算保留的回执。

2026-12-16，[M40-04o2](m40-unified-tool-access.md) 已在 Mirage 联验工具经验和接纳回执共用根任务 ID。重投保留已有轮次，旧记录的独立 ID 仍可查询。

2026-12-16，[M40-04o1](m40-unified-tool-access.md) 已在 Mirage 生产入口联验。Mira 在宿主保存消息并发布回执后放行工具。存储结果未知时保留记录供核对。生产历史、记忆和承诺迁移继续由 M40-04o 跟踪。

2026-12-16，[M40-04l/m/n/p](m40-unified-tool-access.md) 已验证默认入口工具崩溃恢复及消息正文冲突、工作流桌面工具准入和独立授权的 MCP 只读调用。M40-04o 继续核对生产持久收件。

2026-12-16，[M40-06](m40-unified-tool-access.md) 已在 Mirage 隔离验证 Linux stdio 工具部署、HTTP SSE 回复续传和独立清单通知。

2026-12-16，[M40-04e/f/g](m40-unified-tool-access.md) 已将受管单轮执行、工具目录合并和流式恢复接入 Mirage 生产会话。Mirage 已验证历史保留范围内的消息去重、超时回执查询和中断后防重放。M40-04 继续跟踪 Mirage 生产持久收发、记忆、承诺和关闭迁移。

2026-12-15：[M40](m40-unified-tool-access.md) 先交付统一入口的外部工具接入，供 M37 和 M38 使用。

2026-12-14：M30 受管会话与记忆增量已合入 `master`（`5a89480`），其余验收沿用
[M30 矩阵](m30-memory-acceptance.md)。[DEC-288](../decisions/DEC-288-task-execution-strategy.md)
由 [M37-11](m37-independent-agent-and-delegation.md) 落实按步骤选路。
[DEC-289](../decisions/DEC-289-incremental-workflow-learning.md) 由
[M38](m38-incremental-workflow-learning.md) 落实增量学习、指导、验证和复用。

2026-12-11：[Mira 重复实现复审与接线收束](maintenance-2026-12-mira-consolidation.md)
记录仓内重复实现、宿主入口迁移候选及回归证据。

2026-12-08：[M30](m30-long-term-memory-integration.md#51-待完成实施项) 按宿主的记忆生命周期推进。
先交付普通交互自动记录、重启召回、纠正和擦除，再完成六类来源的接线。到期派发使用现有路径完成下游联验。
核心路径跑通后按实际问题排期恢复、性能和平台增量。

2026-12-01：[DEC-196](../decisions/DEC-196-agent-owned-decisions-and-social-participation.md)
确立独立智能体实验的交付目标。[M37](m37-independent-agent-and-delegation.md) 按既有入口逐项
迁移并组织委托、主动社交、经济与跨重启实验。M28/M29 的历史机制验收保留，现行行为调整
按 M37 跟踪。M30/M31 提供记忆与自动维护，M32/M33 执行 Mira 的已提交决定。

2026-11-26：mira-bridge 的连续会话与 M30 宿主问题按原反馈编号进入
[宿主反馈维护计划](maintenance-2026-11-26-mira-bridge-feedback.md)。

2026-11-25：[M30 长期记忆接入](m30-long-term-memory-integration.md)处于 In Progress。
已交付增量、剩余工作和汇总范围以里程碑计划为准。平台矩阵、行为门禁与历史测试结果见
[M30 验收文档](m30-memory-acceptance.md)。

2026-11-19：将 Mirage 已使用的 Mira 分支增量整合入主线。
[DEC-116](../decisions/DEC-116-bounded-sqlite-memory-files.md) 将有界 SQLite 文件
准入与主线混合检索及 schema 迁移合流，[DEC-117](../decisions/DEC-117-recovery-output-mode.md)
提供显式 Workflow 恢复输出协议与生成预算；嵌入式架构扫描按 Mira 根目录计算排除路径。
主线验收见 [M31-13](m31-capacity-admission-and-archival-recovery.md) 与
[M14-08](m14-recovery-orchestration.md)。
2026-11-25：[DEC-147](../decisions/DEC-147-lexical-segmentation-and-query-composition.md)
修复词法检索——无词典的确定性分词契约（`text_segmentation.hpp`）供进程内词法腿与两个
耐久 FTS5 索引共用，查询以 OR 匹配并按 bm25 排序，`exact_terms` 在所有后端都是强制的；
同时修复按字节截断、词法腿倒序和 `exact_terms` 失效三处缺陷。基准数据集上交付 store 的
纯词法 R@10 从 0.100 到 0.95；DEC-112/113 的混合检索基准数字需要真实供应商凭据才能
重测，重测前不得继续引用。范围与验证见
[词法分词维护记录](maintenance-2026-11-lexical-segmentation.md)。

2026-11-18（三）：[DEC-115](../decisions/DEC-115-write-path-decoupling.md)
落地 Memory Core 写入面分层解耦——变异模型扩展（`AppendEvidence`/
`PreserveAlternative`）、冲突分类处置（纪元接续 Supersede vs 有界并存）、
重复投递证据追加与严格验证晋升、Preference kind 审批默认取消（DEC-109
API 不变）、陈旧保护改按事实纪元、截断显式报告；安全门与 kind floors 不变。
范围与验证见[写入面演进维护记录](maintenance-2026-11-write-evolution.md)。

2026-11-18（二）：[DEC-114](../decisions/DEC-114-extraction-model-supply.md)
落地记忆抽取的模型供给面——`ProviderConsolidationModel`（事件→候选，镜像
consolidator 适配器模板）＋ 一呼式装配 `wire_extraction_supply`（consolidate
直驱与 MemoryAgentService processor 两面一个装配）；propose 失败默认降级为
确定性-only，模型供给为宿主 opt-in，无默认行为翻转。范围与验证见
[抽取供给维护记录](maintenance-2026-11-extraction-supply.md)。

2026-11-18：[DEC-113](../decisions/DEC-113-hybrid-retrieval-default-wiring.md)
落地混合检索默认接线——store 默认融合翻转为 `ReciprocalRank`（执行 DEC-112
预授权路径，量化依据为 HR-11 质量基准；无向量查询行为零变化）＋ 一呼式组合
辅助器 `hybrid_retrieval_wiring.hpp`（校验前置的 `wire_hybrid_retrieval`、
便捷路由经 supervisor 既有路径）。范围与验证见
[默认接线维护记录](maintenance-2026-11-hybrid-default-wiring.md)。

2026-11-17（二）：[DEC-112](../decisions/DEC-112-hybrid-retrieval-fusion.md) 落地
混合检索——store 层 RRF 融合模式（当时默认 WeightedSum 零变化，后经 DEC-113
翻转）、schema 1.3 结构化元数据（labels/importance）、近重去重选项、
`OpenAiCompatibleReranker`（`/v1/rerank` 协议适配，真实供应商冒烟通过）。范围与
验证见[混合检索维护记录](maintenance-2026-11-hybrid-retrieval.md)。

2026-11-17：[DEC-111](../decisions/DEC-111-memory-embedding-producer-and-vector-identity.md)
落地记忆向量腿的 embedding 生产者与向量身份——Core 新增 OpenAI 兼容
`/v1/embeddings` 协议适配器（`IHttpTransport` 注入）、`EmbedderId` 确定性身份与
schema 1.2 迁移、记忆代理 recall 的 opt-in 查询向量（失败只降级）。范围与验证见
[embedding producer 维护记录](maintenance-2026-11-memory-embedding-producer.md)；
不改变 M30–M33 的范围与状态。

2026-11-10：偏好恢复和 SQLite 测试清理的 CI 修复由
[PR #126](https://github.com/Linductor-alkaid/mira/pull/126)交付。代码 head `8585e49`
的 push/PR 两组完整 CI **24/24 job 通过**，包括 Windows Debug/Release 各 180/180，
其余平台及验收边界见[存储维护记录](maintenance-2026-11-memory-storage.md)。最终文档
提交仍按同一 PR 的 Checks 验收后合并；M30/M31 剩余范围不因此关闭。

记忆存储维护已立项：核对已有 SQLite memory/checkpoint、会话资产内存索引和事件文件
边界，修复 FTS/vector 的全库截断干扰，并补齐跨进程持久化示例。外部项目研究与后续
持久索引、事件后端、迁移和基准工作见[存储报告](../design/memory-storage-reference-study.md)
与[维护计划](maintenance-2026-11-memory-storage.md)；不关闭 M30/M31 的剩余范围。

[M29](m29-interaction-coordinator-concurrency-and-recovery.md) 已补齐本地澄清/恢复接线：
[DEC-106](../decisions/DEC-106-interaction-durable-recovery.md) 冻结 Sensitive 正文/工作投影、
唯一澄清认领、历史映射、只读回补与 Observe/Verify 许可；reducer 前缀守卫防止旧验证
清除迟到的未决动作，checkpoint 仍作为 Layer 0 的 P3 候选。同步主干 #123 后，
Linux Debug 全量 172/172、ASAN+UBSAN 和 TSan 定向各 20/20 通过；恢复增量
13 单元及合流后的 ConversationLoop 严格 clang-tidy、相关质量门禁通过。
2026-11-10：PR #124 CI 24 项通过，合并为 `a2c33a2`，M29 按机制与 CI 范围关闭。
真实模型/设备等补跑条件仍见里程碑记录；M30–M33 不自动完成。

[M36：受管记忆代理与完整请求准入](m36-memory-agent-context-integration.md)（Completed，Linux 离线范围），
按 [DEC-101](../decisions/DEC-101-memory-agent-context-admission.md)承接研究后的开发：
Gateway 完整 Layer 0、独立记忆模型工作、既有写入管线、协调层纠正失效、带引用的
压缩 Artifact 和取消/删除屏障。Debug 160/160、ASAN+UBSAN 与 TSAN 定向各 5/5、严格静态门禁通过。
M29–M33 原计划范围与状态不因该增量自动完成；同 scope 删除后重新接纳归 M30-09。

记忆代理与长期上下文调研：`MNT-202611-MA-01`，比较 Letta/MemGPT、LangGraph/LangMem、
A-MEM、Zep 与压缩设计，核对 M34/M35 委派基础，提出宿主记忆服务、有界语义代理与
确定性提交边界；见[研究报告](../design/memory-agent-reference-study.md)和
[调研计划](maintenance-2026-11-memory-agent-study.md)。
本轮仅交付静态研究；M29–M33 状态不变，未验证真实模型质量、长期稳定性或性能。

桥接宿主真机反馈轮：`BUG-20261109-002` / `MNT-202611-BR-01..03`，依据
[DEC-103](../decisions/DEC-103-dialect-text-part-separator.md)、
[DEC-104](../decisions/DEC-104-assistant-speech-events.md) 与
[DEC-105](../decisions/DEC-105-profile-decoding-defaults.md)，修复 Chat 纯文本
part 分隔、新增 AssistantSpeech 事件与会话视图助手发言条目（含结算措辞区分）、
提供 profile 级解码参数默认；状态与验收见
[维护计划](maintenance-2026-11-bridge-host-feedback.md)。
2026-11-09：按 Linux 离线范围 Completed，Debug 全量 **156/156**（master 基座）与
格式/文档/架构/平台边界检查通过；
[PR #123](https://github.com/Linductor-alkaid/mira/pull/123) 已提交，远端 CI 验收
入口见同一维护计划；真实端点与桥接回放、Windows/Android 验证保持未执行。

[M35：子代理语义选工具与副作用执行](m35-subagent-semantic-tools.md)（Completed，Linux 本地范围），
依据 [DEC-100](../decisions/DEC-100-subagent-semantic-tools.md)：父只委派目标，child
自主发现、加载、执行并验证写工具；保留 M34 默认只读兼容模式。
Debug 155/155、ASAN+UBSAN 与 TSAN 各 7/7、严格 clang-tidy 和相关门禁通过。
[PR #122](https://github.com/Linductor-alkaid/mira/pull/122) 已提交，远端 CI 待维护者验收。

[M34：受管子代理委派](m34-managed-subagent-delegation.md)（Completed，Linux 离线首期），依据
[DEC-099](../decisions/DEC-099-managed-subagent-delegation.md)补齐模型委派、结果回流与
父循环继续、权限/预算/取消/关闭，复用 M24 与既有 Harness，不新增设备执行平面。
2026-11-09：Debug 全量 153/153，ASAN+UBSAN 与 TSAN 定向各 5/5，相关门禁通过；
目标平台与真实模型补跑条件见 M34，递归/持续消息/跨进程恢复不在首期交付范围。
PR #121 首次 quality 的返回值 const 诊断已本地复现并修复；五个编译单元严格
clang-tidy、定向 6/6 和 quality 后续门禁通过；PR #121 已通过 CI 并合并为 `8d7a4f9`。

宿主 system 模板维护：`BUG-20261109-001` / `MNT-202611-SP-01..03`，依据
[DEC-098](../decisions/DEC-098-conversation-host-system-prompt.md)，提供完整覆盖与
可审计 digest，复用 DEC-097 动态工具暴露；状态和证据见
[维护计划](maintenance-2026-11-conversation-host-system.md)。
2026-11-09：按 Linux 离线范围 Completed，Debug 全量 **148/148** 与格式/文档/
架构/平台边界检查通过；真实桥侧模型与 Windows/Android 验证保持未执行。

子代理执行与协作调研：`MNT-202611-SA-01`，静态比较 DeepSeek Harness/ZCode，
区分 M24/M25 的上下文基础与模型可调用的执行闭环；研究和状态见
[参考报告](../design/subagent-reference-study.md)与[调研计划](maintenance-2026-11-subagent-study.md)。
研究建议不构成新执行层的 Accepted 决策或实现承诺。
2026-11-09：静态调研 Completed，源码基线、缺口和建议验收矩阵已记录；未执行
外部仓库测试或真实模型实验，调研时尚未交付执行与协作；其后实现由上述 M34 跟踪。

每请求工具选择维护：`MNT-202611-TS-01`，依据
[DEC-097](../decisions/DEC-097-per-request-tool-selection.md)，状态与验收见
[维护计划](maintenance-2026-11-tool-selection.md)。
2026-11-08：按 Linux 离线范围 Completed；独立迁移至 master `d2533b9` 后，
Debug 全量 **146/146** 通过（原 M29 工作树 157/157 记录保留在维护计划）；
真实 NapCat/OneBot 与目标平台验证边界见维护计划。
PR #119 的 ASAN/M15 G4 首次出现 ID 规范化交错问题已修复：Debug 147/147、
ASAN 定向连续五轮通过；远端 CI 验收证据入口见同一维护计划。

会话终态投影维护：`BUG-20261107-002` / `MNT-202611-15`，按
[DEC-016 补充](../decisions/DEC-016-conversation-events-and-user-messages.md) 同时支持两类循环
终态，状态与验收见[维护计划](maintenance-2026-11-conversation-outcomes.md)。
2026-11-07：按 Linux 离线范围 Completed，Debug 全量 152/152 通过；
真实桥接宿主回放与 Windows/Android 当前变更验证保持未执行。

私网模型端点授权维护：`BUG-20261107-001` / `MNT-202611-14`，依据
[DEC-094](../decisions/DEC-094-profile-private-endpoint-consent.md) 修复宿主无法 opt-in 的缺口；
状态与验收见[维护计划](maintenance-2026-11-private-model-endpoints.md)。
2026-11-07：该项按 Linux fixture 范围 Completed，Debug 全量 151/151 通过；
真实服务与 Windows/Android 当前变更验证保持未执行，条件与负责人见维护计划。

提交前两项修复已单独移至最新主干 `4917397`，Linux Debug 全量 **145/145**
与全仓格式门禁通过；原 M29 工作分支保留。历史 151/152 项结果不用于替代新基线，
最终跨平台 CI 以关联 PR 的 Checks 为准，全部通过后才合并。

> 此前 2026-11-09（M36 记忆代理接线开发与 M34/M35 本地交付，见对应计划。）
> 此前 2026-11-07（HTTP 流式连接策略本地交付完成：Debug 41/41、ASAN+UBSAN 3/3、TSAN 1/1，
> 详见 [连接策略维护计划](maintenance-2026-11-http-stream-connection-policy.md)。）
> 此前 2026-11-06（2026-11 维护轮收口关闭：13 项工作项与 RW-G1–G6 完成，
> PR #114 合并为 `147403c`（tree 与 CI 最终 head 一致），最终 head CI 24/24
> 全绿——Linux 141/141、Windows 139/139 含 TerminateProcess 强杀矩阵、Android
> NDK 构建/链接、ASAN/UBSAN/TSAN；Android 真机动作收敛、断电/系统同步与
> 可写工具/Workflow/Controller 共用 journal 接线保留补跑条件，详见
> [维护计划第十六轮](maintenance-2026-11-runtime-wiring-and-reuse.md)。）
> 此前 2026-11-06（维护轮第十四、十五轮：实际耐久等级、Linux 外部 SIGKILL 与
> 定向 TSAN 取证；PR #114 修正 Clang 遮蔽与 Windows LF 写入后全绿合并，
> 当时累计 11/13，详见[维护计划](maintenance-2026-11-runtime-wiring-and-reuse.md)。）
> 此前 2026-10-29（M28 首阶段实现交付并合并关闭：主体级统一输入入口
> `include/mira/interaction_coordinator.hpp` + `src/interaction/`；耐久幂等台账、
> 确定性路由裁决、fail-closed 权限校验、Loop 输入缝与 `ConversationLoop` 对称入队
> 通道、上下文归属、`mira.interaction.*.v1` 事件族；本地 119/119、TSAN 118/118，
> PR #113 CI **24/24 全绿**，squash 合并为 `9595dfa`。冻结补充与细化见
> [M28 §4.10](m28-interaction-coordinator-first-stage.md)，详见 §4.1 第 24 条。）
> 此前 2026-10-28（kairo 未发布 master pin 升级：
> [DEC-073](../decisions/DEC-073-kairo-master-pin-subject-quota.md) 冻结
> pin `32027c2`（v0.7.0）→ `78c6f557`（`v0.7.2-14-g78c6f55`），消费上游
> 分主体在途份额（PR #223/#224）；暴露面核对零命中、公开 API 差异纯增量、
> 零代码迁移；未发布 master 的 pin 纪律与发版后复核见 §4.1 第 23 条。
> 此前 2026-10-28（Mirage 侧
> [持续性数字个体路线图](https://github.com/Linductor-alkaid/mirage)
> §4.3/§4.6 深挖后的第二波立项：冻结
> [DEC-070](../decisions/DEC-070-long-term-memory-behavior-contract.md)（长期记忆行为契约，
> 补 #111 §4 承接）、
> [DEC-071](../decisions/DEC-071-attention-focus-and-safe-switch.md)（注意力焦点与安全切换）、
> [DEC-072](../decisions/DEC-072-autonomy-and-interruption-budget.md)（主动行为、行为意图与
> 打断预算）；立项 [M32](m32-attention-focus-and-safe-switch.md)、
> [M33](m33-autonomy-and-interruption-budget.md) 并修订 DEC-069。详见 §4.1 第 22 条。）
> 此前 2026-10-28（Mirage 侧
> [Issue #111](https://github.com/Linductor-alkaid/mira/issues/111)（`MIRA-20261027-001`）
> 「持续 Mira 的统一交互」需求经评审受理：冻结
> [DEC-068](../decisions/DEC-068-interaction-coordinator-and-principal-input-entry.md)
> 「交互协调层与主体级输入入口」与
> [DEC-069](../decisions/DEC-069-bounded-capacity-and-forgetting-lifecycle.md)
> 「有限容量资源模型、分层遗忘与会话退出生命周期」两条决策；立项
> [M28](m28-interaction-coordinator-first-stage.md)（主体级输入接纳与最小路由闭环，
> 跑前冻结随立项完成）、[M29](m29-interaction-coordinator-concurrency-and-recovery.md)、
> [M30](m30-long-term-memory-integration.md)、
> [M31](m31-capacity-admission-and-archival-recovery.md) 四个里程碑；
> 确认并登记 Executor 缺口
> [`EXE-20261028-001`](../executor_feedback/ledger.md)（按主体分桶的份额准入）——
> **上游已交付**（kairo PR #223 合并入 master 并关闭 #222）并已随 `v0.7.3` 发布
> （2026-11-06 确认；当前 pin 快照已含该能力），Mira 未消费，台账状态 `Accepted`；
> M31 须改用原生分桶并迁移受分桶约束的提交形态。
> **真实模型语义质量与部署档位数值未验证**，本轮不宣称语义质量、容量达标或
> 跨平台保证。详见 §4.1 第 21 条。）
> 此前 2026-09-28（[DEC-041](../decisions/DEC-041-session-world-state-projection.md)
> 首阶段「会话 World State 投影」经 [M27](m27-world-state-projection-core.md)
> 立项并跑前冻结（`M27-01`）：实体词表对齐前置以
> [DEC-046](../decisions/DEC-046-entity-vocabulary-alignment.md) 冻结（v1 基线 =
> 四组既有契约实体集——ElementRef 族 / App Model `state_id` 族 / toolref 引用族 /
> L0 事件引用族；Memory `subject_id` 与 T1 `entity_key` 以映射规则登记），词表
> 唯一承载 [实体词表设计](../design/entity_vocabulary_design.md)、消费方专项设计
> [World State 投影设计](../design/world_state_projection_design.md) v0.1 同批
> 交付；M27 冻结面——`include/mira/world_state.hpp` 投影核（前台/页面/实体表/
> 变化环、`Believed`/`Stale`/`Unknown` 三态假设性）、五类输入记录 + 八个纯函数
> 更新算子 + `rebuild_world_state` 重放重建 + 确定性淘汰序、wire schema
> `mira.worldstate.v1`（DEC-002）、`mira.world_state` 八码错误域，零 Executor
> 注册面（纯 Core）；门禁 `WS-G1`–`G7`（`tests/m27/` 词表目录 + 投影契约/重建/
> 淘汰矩阵，label `integration;m27`）与阶段冻结协议必答八问 + 决策记录表随立项
> 冻结；范围注记交叉点——DEC-038 L1/L2 首阶段随后另行立项并引用同一词表、
> 投影非授权来源（RULE-09 延伸）、不声明更新延迟（RULE-10，容量缺省值为暂定
> 默认值）；真实模型轮与 Stage E 仍受 `MNT-202609-27` 外部证据阻塞、平台
> Adapter 宿主接入须先补专项决策，均不被本立项解锁。2026-09-28 同日交付关闭
> （**`Completed`**）：[PR #71](https://github.com/Linductor-alkaid/mira/pull/71)
> （`dd466aa` 立项冻结 + `58b5f6d` 投影核 + `baf344a` IVA 测试矩阵 + `a3c7fa9`
> flaky 排队取消测试确定性修复 + `081a1e5` `Timestamp::wall` 纳秒精度跨平台修复 +
> `6cc9692` CI 取证回填）CI 24/24 全部 SUCCESS——linux（gcc/clang ×
> Debug/Release）、windows（Debug/Release）、android（arm64/x86_64 NDK 交叉）、
> sanitizers（ASAN/TSAN/UBSAN）、quality；WS-G1–G7 全勾，验证记录见
> [M27 文件](m27-world-state-projection-core.md) §9 与 §4.1 第 20 条。）
> 此前 2026-09-24（Temporal Policy Stage T1 由 [M26](m26-temporal-policy-stage-t1.md)
> 立项、跑前冻结并同日交付关闭（**`Completed`**）：
> [PR #70](https://github.com/Linductor-alkaid/mira/pull/70)（head `251e6a8d`，
> 提交 `6c753d5` 立项冻结 + `M26-02` 契约与实现 + IVA 测试矩阵、`251e6a8`
> CI 修复）CI 24/24 全部 SUCCESS——linux（gcc/clang × Debug/Release）、windows
> （Debug/Release）、android（arm64/x86_64 NDK 交叉）、sanitizers
> （ASAN/UBSAN/TSAN）与 quality 管线全绿；`T1-G1`–`G6` 与 `M26-01`–`05` 全部
> 勾选。交付面：`include/mira/temporal_policy.hpp`/`src/temporal/
> temporal_policy.cpp` 条件策略确定性最小闭环（`TemporalHistory` 有界观测环、
> `ReactiveRule` schema v1、T1 子集九类版本化事件、`mira.temporal_policy`
> 错误域、宿主显式归纳/采纳/测试/晋升/降级/退役生命周期，冻结确定性数据集上
> 「重复事件 → 候选规则 → 证据晋升 → 无 Agent 介入正确执行」，无平台/感知/
> 模型依赖）、`tests/m26/` 门禁矩阵（IVA 所有）、契约四件套文档（API 新页、
> 术语表词条、设计实现注记、README 能力行）。遗留：真机感知（T2/T3）与连续
> 控制（T6）仍受 DEC-011 门禁（`MNT-202609-27` 证据）；详见 §4.1 第 19 条与
> [M26 文件](m26-temporal-policy-stage-t1.md)。）
> 此前 2026-09-24（DEC-037 Stage T1「条件策略契约与确定性 Runtime 最小闭环」
> 经 [M26](m26-temporal-policy-stage-t1.md) 立项并跑前冻结（`M26-01`）：正式契约
> ——`TemporalHistory` 有界观测环、`TrackedEntity`/`PolicyWorldView` 输入契约、
> `ReactiveRule` schema v1（闭集谓词 + provenance + `mira.policy.rule.v1`）、
> `IPolicyRuntime`/`ReactivePolicyRuntime` 评估与宿主显式归纳/测试/晋升生命周期、
> T1 子集九类 `mira.policy.*.v1` 版本化事件——随本文件 §4 冻结；门禁
> `T1-G1`–`G6`（`tests/m26/` 契约/生命周期矩阵 + 确定性闭环评估 harness，label
> `integration;m26`，数据集 digest 锚定 + 跨进程报告一致）与阶段冻结协议必答
> 八问 + 决策记录表随立项冻结；闭环证明口径 = 设计 §12「重复事件 → 候选规则 →
> 晋升后无需 Agent 介入正确执行」，指标全部为管线行为指标（RULE-10）；T1 零
> Executor 注册面（step/归纳/测试为有界同步函数，realtime/低延迟 lane 为 T2+/T6
> 集成形态）；范围注记交叉点——规则产出非授权来源（RULE-09 延伸）、策略激活的
> Workflow/工具化表达与 EventStore 桥接为显式非目标、Temporal Policy 与
> PolicyEngine/WorkflowPolicy 术语消歧随 glossary 词条落地；真机感知（T2/T3）与
> 连续控制（T6）仍受 DEC-011 门禁（`MNT-202609-27` 证据）；冻结与交付全过程
> 详见 §4.1 第 19 条与 [M26 文件](m26-temporal-policy-stage-t1.md)，
> 交付关闭见顶部条目。）
> 交付关闭（**`Completed`**）：[PR #69](https://github.com/Linductor-alkaid/mira/pull/69)
> （head `4abf8ee`）CI 24/24 全部 SUCCESS——linux（gcc/clang × Debug/Release）、
> windows（Debug/Release）、android（arm64/x86_64 NDK 交叉）、sanitizers
> （ASAN/UBSAN/TSAN）与 quality 管线全绿；`HI-G1`–`G6` 与 `M25-01`–`06` 全部
> 勾选。交付面：`M25-02` 供给缝契约与实现——`agent_loop.hpp` 的
> `WorkingContextSeamOptions`/`WorkingContextSupplier`/
> `set_working_context_supplier` 与 `build_request` 注入（每步恰一次供给、
> 身份对齐门槛三腿、环境纪元归宿主回调、固定顺序截断 + 标注、失败降级 +
> 异常隔离，未注入零漂移）；`M25-05` 参考宿主
> `examples/working_context_host_consumer.cpp`（label `consumer`、离线
> `TIMEOUT 60`，W3/W4/W5 宿主显式编排示范）；`M25-06` 文档同步（API 手册
> 供给缝条目、context-memory 交叉引用、README 能力表、DEC-035/DEC-044 关联
> 回填、Curator 设计实现注记、术语表供给缝词条）。首轮 CI 失败（clang
> `-Wunused-lambda-capture` 对 IVA 测试文件 constexpr 捕获的编译错）经升级
> 裁决授权单行语义中性修复后复跑全绿。遗留：Loop 内自动化、平台 Adapter
> 宿主接入、真实模型与 Stage E 语义指标（`MNT-202609-27` 通道，RULE-10）。）
> 此前 2026-09-23（宿主集成轮经 [M25](m25-host-integration-round.md)
> 立项并跑前冻结（`M25-01`）：接线形态冻结为
> [DEC-045](../decisions/DEC-045-agent-loop-working-context-seam.md)——
> Agent Loop 薄缝：可选快照供给依赖（沿 setter 注入先例，未注入零漂移），
> `build_request` 经既有 `context_items_from_working_context`（Layer 0 唯
> 一准入转换）注入已提交快照条目（身份对齐门槛 + 有界渲染 + 失败降级）；
> W3 信号/W4 晋升/W5 fork-merge 保持宿主显式编排、Loop 零自动化（M23/M24
> 冻结语义零触碰）；自动 fork/merge、自动晋升触发与模型介导语义合并均不并
> 入（须各自上位决策）；验收三层（`tests/m25/` 契约矩阵 + `tests/integration/`
> 单系统闭环 + `examples/` 参考宿主），无模型无语义声明（RULE-10，issue #48
> 对照指标归真实模型轮与 Stage E）；范围钉死 Core 参考宿主，平台 Adapter
> 另行立项；实现未开始，状态 `Planned`；详见 §4.1 第 18 条与
> [M25 文件](m25-host-integration-round.md)。）
> 此前 2026-09-23（DEC-035 Stage W5「Subagent Fork / Merge」交付关闭
> （同日跑前冻结）：快照 fork——子会话基线 + schema 1.2 加法溯源（fork 仅非
> nil 进入 digest canonical 对象，v1.0/v1.1 载荷读回保留原戳记且 digest 逐位
> 一致）、局部 delta——独立 schema v1 机械三分类投影（inherited 剔除 / 血统
> supersede / addition）、parent merge policy——引用驱动机械合并经既有 §5.2
> 提交管线（同水位冲突 fail-closed 不豁免；候选 `generated_by` 继承父值，零
> 效果合并 `IdempotentNoOp` 对 nil/curated 两类父快照普遍可达）；既有 m21
> 套件六处戳记随升版同步；IVA 独立 22 用例 `W5-G1`–`G6` 全绿 + 冻结链 eval
> harness 跨进程字节一致；本地 clang-tidy 零违例 + 五检查全绿；PR
> [#68](https://github.com/Linductor-alkaid/mira/pull/68) CI 24/24 全绿
> （linux/windows/android/sanitizers/quality）；**Stage W5 同日关闭
> （`Completed`）**；详见 §4.1 第 17 条与
> [M24 文件](m24-context-curator-stage-w5.md)。）
> 此前 2026-09-23（DEC-035 下一阶段 Stage W5「Subagent Fork / Merge」经
> [M24](m24-context-curator-stage-w5.md) 立项并跑前冻结（`M24-01`）：多 Agent
> 工作流场景边界冻结为
> [DEC-044](../decisions/DEC-044-multi-agent-context-fork-boundary.md)——
> subagent 为 Agent Harness 控制平面内父会话旁的子 Session（不设第三执行面，
> Workflow fork 保持 DEC-019 未承诺扩展位）、fork = 子会话基线 + 快照 schema
> 1.2 加法溯源（不复用 M20 epoch「作废」语义）、局部 delta 独立 schema v1、
> parent merge policy 为机械确定性合并并经既有 §5.2 提交管线（同水位冲突
> fail-closed 不豁免）；门禁 `W5-G1`–`G6`（`tests/m24/`，契约 + 冻结链确定性
> harness）与阶段冻结协议必答八问 + 决策记录表随立项冻结；宿主集成接线（归
> 宿主集成轮）与自动晋升触发（维持 M23 宿主显式现状）为显式非目标；实现未
> 开始，状态 `Planned`；详见 §4.1 第 17 条与
> [M24 文件](m24-context-curator-stage-w5.md)。）
> 此前 2026-09-22（DEC-035 Stage W4「Memory Promotion」交付关闭（同日
> 跑前冻结）：快照耐久语句（constraints / decisions / verified_facts /
> failed_attempts）经 `MemoryConsolidator` 既有纪律晋升长期记忆——共享管线
> 入口 `consolidate_candidates`（管线体只保留一份）、duplicate 判定收紧禁止
> 验证等级降级、晋升候选恒 `Unverified`+`model_assisted`+
> `source_namespace="working-context"`、确定性 record id（独立 seed 空间）、
> 宿主显式触发经泛型 Deferrable 路由；IVA 两轮取证 16 case W4-G1–G6 全绿
> （首轮抓到报告候选被管线搬空的缺陷，修复后复验），本地门禁 ctest 92/92 +
> 三 sanitizer 零报告 + 五检查 + clang-tidy 零违例 + NDK 两 ABI 预演；
> PR [#67](https://github.com/Linductor-alkaid/mira/pull/67) 双 pipeline CI
> 24/24 全绿；**Stage W4 同日关闭（`Completed`）**；详见 §4.1 第 16 条与
> [M23 文件](m23-memory-promotion-stage-w4.md)。）
> 此前 2026-09-22（DEC-035 下一阶段 Stage W4「Memory Promotion」经
> [M23](m23-memory-promotion-stage-w4.md) 立项并跑前冻结（`M23-01`）：快照
> 耐久语句经 `MemoryConsolidator` 既有纪律晋升长期记忆——共享管线入口
> `consolidate_candidates`（管线体只保留一份）、section→kind 冻结映射
> （constraints→Preference 审批门、decisions→ApplicationFact、
> verified_facts→EnvironmentFact、failed_attempts→RecoveryLesson；任务导向
> section 与 `important_refs` 不晋升）、晋升候选恒 `Unverified`+
> `model_assisted`+`source_namespace="working-context"`、duplicate 判定收紧
> 禁止验证等级降级、确定性 record id（TR2 同款 seed 派生）、宿主显式触发经
> 泛型 Deferrable 路由不新增 Supervisor 方法；门禁 W4-G1–G6 与阶段冻结协议
> 必答八问 + 决策记录表随立项冻结；详见 [M23 文件](m23-memory-promotion-stage-w4.md)。）
> 此前 2026-09-22（DEC-040 第三阶段 TR2「WorkflowRuntime 接线与执行」
> 交付关闭（2026-09-21 跑前冻结）：IR v1.1 引用表达加法演进、库挂载
> tool_refs 清单（宿主 attach + 发布门禁自动提取）、`create_run` 准入消费
> （Invalid 拒绝 / Degraded 放行 + 事件留痕）、Skill 经同一 Tool 通道的子
> Workflow 调用执行（DEC-015 同门禁、深度界 2）、Procedure 索引 IMemory
> 写入接线；实现期按上位 M4 契约修订 Procedure evidence 口径并留更正注记；
> IVA 三轮取证（缺陷抓取 → 修复复验 → 拆分保真）18 gate/290 MIRA_CHECK
> 全绿，本地门禁 ctest 91/91 + 三 sanitizer 零报告 + 五检查（含
> `architecture-check`）+ NDK 两 ABI；PR #66 三轮 CI 后 24/24 全绿，master
> 合并提交 run success；**M7 总里程碑同日关闭（`Completed`）**；详见 §4.1
> 第 15 条与 [M7 文件](m7-tools-evaluation-platform-v1.md)。）
> 此前 2026-09-21（维护轮 [DEC-043](../decisions/DEC-043-architecture-policy-and-baseline.md)
> 落地：机器可检查的架构策略 `tools/architecture-policy.json` 与 CI 门禁
> `architecture-check`、存量违规基线、[公共术语表](../project/glossary.md)、
> [阶段冻结与决策协议](../project/stage_freeze_protocol.md)、契约四件套标准；
> 详见[维护计划](maintenance-2026-09-architecture-governance.md)。）
> 此前 2026-09-21（DEC-040 第二阶段 TR1「Skill 发布生命周期与 Procedure
> 索引投影」交付关闭：Skill 描述符（钉住源 Workflow id + `ir_digest`）与暴露面
> 确定性派生、`SkillPublicationRegistry` 宿主显式发布/升级/撤销生命周期、
> Procedure 索引投影（以显式发布为界、可重建）；规范见
> [Tool 稳定引用与 Skill 设计](../design/tool_reference_and_skill_design.md)
> §17，IVA 两轮取证 23/23 gate 全绿，PR CI 24/24（PR #64，`2833bc4`），详见
> §4.1 第 14 条与 [M7 文件](m7-tools-evaluation-platform-v1.md)。）
> 此前 2026-09-21（DEC-040 首阶段 TR0「Tool 稳定引用与兼容投影」交付关闭：
> 引用语法 v1 冻结（钉住 spec digest / 跟随最新）、Workflow 引用清单提取、解析
> 矩阵与 `Runnable`/`Degraded`/`Invalid` 确定性兼容投影、`Invalid` 准入拒绝决策
> 与 `Degraded` 留痕产物；专项设计
> [Tool 稳定引用与 Skill 设计](../design/tool_reference_and_skill_design.md)
> 随立项交付，IVA 两轮取证 21/21 gate 全绿，PR CI 24/24（PR #63，`a180e88`），
> 详见 §4.1 第 13 条与 [M7 文件](m7-tools-evaluation-platform-v1.md)。）
> 此前 2026-09-20（M7 MCP 准入阶段（DEC-039 首个实现阶段）跑前冻结工作项
> `M7-MCP-01`–`04` 与门禁 `M7-MCP-G1`–`G6` 后交付：MCP `tools/list` 受控子集 →
> `out_of_process` 模组 manifest 的确定性转换（经真实 TM0 解析器）、会话生命周期
> 只降级映射、宿主 transport 执行适配与 DEC-015 同源门禁、在途调用取消/deadline/
> shutdown 闭合；专项设计 [MCP 准入设计](../design/mcp_tool_admission_design.md)
> 随立项交付，IVA 两轮取证 25/25 gate 全绿，PR CI 24/24（PR #62，`ae7410d`），
> 详见 §4.1 第 12 条与 [M7 文件](m7-tools-evaluation-platform-v1.md)。）
> 此前 2026-09-20（依赖维护 `MNT-202609-34`（Completed）：Executor pin
> `e2dc8ca` → `v0.5.0`（`2ae4fc8`）。上游把 Mira 所处开发线正式定稿发布，4 个功能
> 提交逐一收敛 `MNT-202609-33` 向上游登记的 TSAN/稳定性发现 executor#185–#188；
> 公开 `include/` 头文件零改动，Mira 编译面不变。本地门禁与 executor TSAN 4 项收敛
> 取证全绿，PR CI 24/24（PR #61，`ab88fc9`）后完成，详见 §4.1 第 5 条与
> [维护计划](maintenance-2026-09-post-stage-f.md)。）
> 此前 2026-09-19（M7 第二阶段 TM1「Registry 生命周期」跑前冻结工作项
> `M7-TM1-01`–`03` 与门禁 `M7-TM1-G1`–`G6` 后交付：状态机与不可变 snapshot、
> revoke tombstone、版本化生命周期事件、三 origin 来源信任（DEC-009
> HostProvided allowlist 暂定默认值升格 v1 冻结）、协商触发挂接与 Executor
> 路由部署验证，详见 §4.1 第 10 条与
> [M7 文件](m7-tools-evaluation-platform-v1.md)。）
> 此前 2026-09-16（`MNT-202609-30` 的 M7 重定义提案经
> [DEC-042](../decisions/DEC-042-m7-scope-redefinition.md) 批准：M7 收敛为
> [DEC-009](../decisions/DEC-009-tool-module-boundary.md) Tool 模组体系分阶段
> 落地（TM0 契约与协商 → TM1 Registry 生命周期 → TM2 LLM 暴露投影，后续衔接
> [DEC-039](../decisions/DEC-039-mcp-tool-module-admission.md) MCP 准入与
> [DEC-040](../decisions/DEC-040-tool-reference-and-skill-layer.md) 稳定引用/
> Skill），状态 `Blocked` -> `Planned`，原 `M7-01`–`M7-28` 按 DEC-042 迁移映射
> 处置，TM0 工作项与门禁跑前冻结并进入实施，同日 TM0 交付关闭，见 §4.1 第 9 条。）
> 此前 2026-09-15（[Issue #55](https://github.com/Linductor-alkaid/mira/issues/55)/
> [#56](https://github.com/Linductor-alkaid/mira/issues/56) 的架构缺口评审冻结为四份
> 方向决策：[DEC-038](../decisions/DEC-038-unified-behavior-trace.md)（统一 Behavior
> Trace）、[DEC-039](../decisions/DEC-039-mcp-tool-module-admission.md)（MCP 工具模组
> 准入，部分修订 DEC-009）、[DEC-040](../decisions/DEC-040-tool-reference-and-skill-layer.md)
> （Tool 稳定引用与 Skill 层级）、[DEC-041](../decisions/DEC-041-session-world-state-projection.md)
> （会话 World State 投影）；全部只冻结方向与边界，实现未开始，见 §4.1 方向登记。
> 此前 2026-09-14：DEC-035 Stage W1 由 [M20](m20-working-context-stage-w1.md)
> 承载并本地交付：`WorkingContextSnapshot` 确定性契约、checkpoint → snapshot
> 投影、五元组提交与 store、Layer 0 候选转换、supervisor Deferrable 路由；
> working-context 评估 W1-G1–G6 首轮全绿（投影保真、身份/水位绑定、提交纪律、
> epoch 链隔离、恢复重建、跨进程确定性），基准登记于
> [context-intelligence-working-context-v1](../benchmarks/context-intelligence-working-context-v1.md)；
> PR #49 两轮 CI（tidy 平凡拷贝移动一处修复后）head 双 pipeline 24/24 全绿，
> 里程碑已关闭。同日早前：Stage D 由 [M19](m19-context-intelligence-stage-d.md)
> 承载并交付关闭：Layer 3 `ISemanticConsolidator` 契约与 `IModelProvider` 供给
> 参考固化器、`ConversationCheckpoint` 五元组提交、固化管线评估 D1–D5 首轮
> 全绿（provenance 零违例、标记/跨会话零泄漏、提交纪律全通过），基准登记于
> [context-intelligence-consolidation-v1](../benchmarks/context-intelligence-consolidation-v1.md)，
> PR #47 三轮 CI（clang 捕获、chrono 平台转换、RNG 顺序两处修复后）
> head 双 pipeline 24/24 全绿。
> 同日早前（2026-09-13）：Stage C 由 [M18](m18-context-intelligence-stage-c.md)
> 承载并交付关闭：Layer 2 `IContextReranker` 契约与确定性参考重排器、B/C 列对照
> C1–C4 首轮全绿（混合轮 MRR uplift +0.0139），基准登记于
> [context-intelligence-rerank-v1](../benchmarks/context-intelligence-rerank-v1.md)，
> PR #46 三轮 CI head 双 pipeline 24/24 + master run 12/12。同日早前：Stage B 由
> [M17](m17-context-intelligence-stage-b.md)
> 承载并交付关闭：Layer 1 检索召回契约与参考索引、检索评估 R1–R4 首轮全绿，
> PR #45 三轮 CI（两轮 tidy 修复后）head 双 pipeline 24/24 + master run 12/12；
> Stage C 门槛以检索评估 v1 的 B 列基线为起点。同日早前：Stage A 由 [M16](m16-context-intelligence-stage-a.md)
> 交付关闭——long-session 基线首轮 G1–G6 全绿，PR #44 三轮 CI 36/36。此前：
> `MNT-202609-28` 冻结最小评估 Profile 与 DEC-034；`MNT-202609-33` 升级 Executor
> pin 至 `e2dc8ca`，PR CI 24/24 全绿后完成）
> 设计依据：[Mira Runtime 设计](../design/mira_runtime_design.md)、[Context 与 Memory 设计](../design/context_and_memory_design.md)、
> [LLM API 协议设计](../design/llm-api-protocol-design.md)、[Agent Harness 与 Workflow 架构设计](../design/agent_harness_and_workflow_architecture.md)

## 1. 计划目的

本文是 Mira 从空仓库走向可发布 Runtime 的交付入口，只维护范围、里程碑依赖、发布点和通用
门禁。每个里程碑的工作项、测试、风险和逐轮验证记录放在独立文件中。

项目目标是实验具备与自然人相似功能机理的独立智能体。它以自身状态与价值决定是否接受
委托，承担并履行已接受的工作，可以主动参与社交和经济活动。现有 Runtime 是执行载体；
研究交付以 M37 的状态、决定与行为对照为准。

勾选规则遵循[项目管理与文档规范](../project/project_management_and_documentation.md)：只有实现、
测试、必要文档和验收证据同时完成，工作项才可标记为 `[x]`。环境不足导致的未运行验证保持
未勾选，并记录环境、负责人和补跑条件。

## 2. v1 交付边界

### 2.1 v1 包含

- C++20 平台无关 Agent Core 和稳定的宿主集成边界，首期构建组合覆盖 Linux、Windows、Android。
- `Observe -> Reason -> Plan -> Act -> Verify` 可中断闭环。
- OpenAI-compatible 外部 LLM/VLM Provider。
- Screenshot 与结构化 UI 组成的 Observation Pipeline。
- 离散输入。
- Task、Session、事件、Checkpoint、Memory 与 Replay。
- Simulator 参考环境及至少一个真实平台 Adapter 的契约验证；首个真实目标为 Android Host/NDK。

2026-09-05 起（[DEC-011](../decisions/DEC-011-demo-first-external-validation.md)），依赖
M5/M6 的交付项（本地 OCR/检测/任务 ONNX 感知、连续轨迹与摇杆控制、Human Takeover 实现、
任务模型数据治理与蒸馏链）按原范围终止；这些能力是否以及以何种范围重新进入交付边界，
由独立 demo 仓库的需求验证证据重新定义。"真实平台 Adapter 契约验证"的里程碑载体随 M7
重定义确定。

### 2.2 v1 不包含

- Core 内本地运行通用 LLM/VLM。
- 具体产品 UI 或完整 Android 应用；能力验证 demo 由独立仓库承载（DEC-011），不进入本仓库。
- 未经目标设备实测的硬实时保证。
- 自动将 Runtime 事件、截图或 Memory 转为训练数据。
- 任意代码执行、任意 shell 或模型绕过 Policy 直接调用平台。
- 分布式 Runtime、跨设备一致性和云端控制面。

## 3. 不可破坏的项目约束

- [ ] `RULE-01` Core 不依赖 Android、Windows、Linux 等平台 SDK；平台能力只经 Adapter 注入。
- [ ] `RULE-02` 所有 Mira 发起的异步、阻塞、定时、串行控制和实时任务由 Executor 管理。
- [ ] `RULE-03` Task 状态只有串行控制面可以提交，迟到 completion 不能复活旧 epoch 或终态。
- [ ] `RULE-04` 模型输出只形成结构化 Decision；Action 在本地经过 capability、freshness、权限和
  SafetyPolicy 校验。
- [ ] `RULE-05` 外部副作用采用至多一次派发语义；不确定结果必须 Observe/Verify，禁止盲目重发。
- [ ] `RULE-06` 连续控制具有最大时长、watchdog 和可验证的 `Up/Cancel` 安全收敛。
- [ ] `RULE-07` EventStore 是已提交事实的权威记录；Checkpoint、Memory 和索引是可重建投影。
- [ ] `RULE-08` 队列、缓存、单次请求与并发 operation 按实际资源容量管理；不为 Harness 设置工作预算（[DEC-303](../decisions/DEC-303-task-convergence.md)）。
  单次操作与驻留资源按工程边界约束，已接受工作的连续执行以进展、真实资源和安全约束决定，
  累计工具次数不充当结束条件。
- [ ] `RULE-09` Observation、Memory、Tool 和模型响应中的外部内容均是不可信数据，不能提升为
  SystemPolicy 或授权。
- [ ] `RULE-10` 性能、实时性、兼容性和跨平台声明必须由目标环境证据支撑。
- [ ] `RULE-11` Executor 能力不足时登记 `docs/executor_feedback/ledger.md`，不得静默引入平行生命周期。
- [ ] `RULE-12` 训练数据导出默认关闭，必须经过授权、脱敏、来源追踪、删除传播和审计。

## 4. 里程碑与发布点

| 里程碑 | 目标 | 前置 | 建议发布点 | 状态 |
| --- | --- | --- | --- | --- |
| [M0](m0-engineering-baseline.md) | 仓库、跨平台构建组合、Executor 集成和质量基线 | 无 | 内部工程基线 | Completed |
| [M1](m1-core-contracts.md) | 公共契约、状态机、持久化和安全边界冻结 | M0 | Core contract alpha | Completed |
| [M2](m2-observation-simulator-android-host.md) | Observation、坐标、Simulator 与 Android Host ABI | M1 | Environment alpha | Completed |
| [M3](m3-model-provider-agent-loop.md) | OpenAI-compatible Provider 和视觉离散闭环 | M2 | Agent loop alpha | Completed |
| [M4](m4-context-memory-recovery.md) | Context/Memory、Replay 和恢复 | M3 | Stateful agent beta | Completed |
| [M5](m5-local-perception-task-models.md) | 本地视觉、任务模型注册与 ONNX 推理（原范围终止） | M3 | 无（见 DEC-011） | Cancelled |
| [M6](m6-realtime-control-takeover.md) | 连续控制、实时路径和 Human Takeover（原范围终止） | M2、M5 | 无（见 DEC-011） | Cancelled |
| [M7](m7-tools-evaluation-platform-v1.md) | Tool 模组体系分阶段落地（[DEC-009](../decisions/DEC-009-tool-module-boundary.md) 模组体系 TM0–TM2、[DEC-039](../decisions/DEC-039-mcp-tool-module-admission.md) MCP 准入与 [DEC-040](../decisions/DEC-040-tool-reference-and-skill-layer.md) TR0–TR2 全部交付关闭；总里程碑退出条件于 2026-09-22 复核通过；范围重定义见 [DEC-042](../decisions/DEC-042-m7-scope-redefinition.md)） | M4；DEC-042 | Tool module alpha（分阶段锚点，非发布物） | Completed |
| [M8](m8-workflow-contracts.md) | Workflow 双路径契约冻结（[DEC-014](../decisions/DEC-014-agent-harness-workflow-dual-plane.md) 阶段 A） | M4 | Workflow contract alpha | Completed |
| [M9](m9-workflow-runtime-minimal-loop.md) | Workflow Runtime 最小闭环（[DEC-014](../decisions/DEC-014-agent-harness-workflow-dual-plane.md) 阶段 B：Strict/DryRun 执行、暂停/取消、操作工具闭环） | M8 | Workflow runtime alpha | Completed |
| [M10](m10-workflow-intervention-and-policy-set.md) | Workflow 介入与执行策略全集（[DEC-014](../decisions/DEC-014-agent-harness-workflow-dual-plane.md) 阶段 C：策略全集、对话 patch 执行、决策点交互） | M9 | Workflow intervention alpha | Completed |
| [M11](m11-trajectory-compilation-and-task-induction.md) | 成功轨迹编译与任务归纳（[DEC-014](../decisions/DEC-014-agent-harness-workflow-dual-plane.md) 阶段 D：轨迹采集、编译、归纳、DryRun 入库门禁） | M9（阶段 B；M10 生效态为输入） | Workflow compilation alpha | Completed |
| [M12](m12-app-model-and-navigation.md) | App Model 与导航（[DEC-014](../decisions/DEC-014-agent-harness-workflow-dual-plane.md) 阶段 E：UI 状态图、Navigation Planner、GUI Mapping 数据面、置信度、`screen_state` 谓词） | M9（阶段 B；感知能力按 [DEC-011](../decisions/DEC-011-demo-first-external-validation.md)） | Workflow navigation alpha | Completed |
| [M13](m13-memory-and-learning-loop.md) | Memory 与学习闭环（[DEC-014](../decisions/DEC-014-agent-harness-workflow-dual-plane.md) 阶段 F：四类记忆组织、Episode/Lesson 学习契约、失败检索、恢复复用） | M11、M12（阶段 D/E） | Workflow learning alpha | Completed |
| [M14](m14-recovery-orchestration.md) | Workflow 恢复编排（[DEC-031](../decisions/DEC-031-agent-recovery-orchestration.md)：`WaitingAgent` 到 resume 的有界恢复闭环、恢复决策模型请求、`WorkflowRecoveryAttempted` 审计） | M13（`MNT-202609-24` 立项） | Workflow recovery alpha | Completed |
| [M15](m15-eval-harness-and-baseline.md) | 最小评估 Harness 与基线轮（[DEC-034](../decisions/DEC-034-minimal-eval-profile.md)：四臂对照、17 case、G1–G6 门禁、recorded 基线与 soak） | M14；`MNT-202609-28` 冻结 | Workflow learning alpha 验收的评估基线 | Completed |
| [M16](m16-context-intelligence-stage-a.md) | Context Intelligence Stage A——long-session 基线（[DEC-032](../decisions/DEC-032-context-intelligence-layered-context.md)：Layer 0 有界性与选择/丢弃审计基线，不引入模型） | M4；DEC-032 冻结；`MNT-202609-28` profile 纪律 | Stage B–F 对照基线（非发布物） | Completed |
| [M17](m17-context-intelligence-stage-b.md) | Context Intelligence Stage B——Layer 1 检索召回（[DEC-032](../decisions/DEC-032-context-intelligence-layered-context.md)：`IContextEmbedder`/`IContextRetriever`，覆盖 Conversation/Episode/Lesson；无模型、无 ANN、无持久化） | M16（Stage A 基线可重复）；DEC-032 §5.2 | Stage C reranker 对照的 B 列基线（非发布物） | Completed |
| [M18](m18-context-intelligence-stage-c.md) | Context Intelligence Stage C——Layer 2 重排对照（[DEC-032](../decisions/DEC-032-context-intelligence-layered-context.md)：`IContextReranker` 契约、确定性参考重排器、reranker 缺席/失败降级、B/C 列对照数据；无模型） | M17（检索评估 v1 B 列基线可重复）；DEC-032 §5.3 | Stage D 固化对照的方法学锚点（非发布物） | Completed |
| [M19](m19-context-intelligence-stage-d.md) | Context Intelligence Stage D——Layer 3 语义固化（[DEC-032](../decisions/DEC-032-context-intelligence-layered-context.md)：`ISemanticConsolidator` + `ConversationCheckpoint`、`IModelProvider` 供给参考固化器、provenance fail-closed、五元组提交与终态幂等、冲突优先级落地；无真实模型） | M16/M17/M18；DEC-032 §5.4/§6/§12 | Stage E 真机评估的方法学锚点（非发布物） | Completed |
| [M20](m20-working-context-stage-w1.md) | Context Curator Stage W1——`WorkingContextSnapshot` 确定性契约（[DEC-035](../decisions/DEC-035-context-curator-working-context.md)/[Issue #48](https://github.com/Linductor-alkaid/mira/issues/48)：checkpoint 确定性投影、水位/digest/epoch 生命周期、五元组提交与终态幂等、Layer 0 转换、恢复重建；无模型） | M19；[Context Curator 设计](../design/context_curator_design.md) §4/§5/§7/§8 冻结 | Stage W2–W5 提交管线与输入形态锚点（非发布物） | Completed |
| [M21](m21-context-curator-stage-w2.md) | Context Curator Stage W2——`IContextCurator` 契约与模型供给参考实现（[DEC-035](../decisions/DEC-035-context-curator-working-context.md)/[Issue #48](https://github.com/Linductor-alkaid/mira/issues/48)：快照 schema 1.1 加法扩展（五 Curator section + `generated_by`）、previous+checkpoint+recent events 增量 curation、provenance 绑定与退化防护、`ProviderContextCurator` 经 `IModelProvider` 供给（DEC-036 口径）、Supervisor Deferrable 路由） | M20；[Context Curator 设计](../design/context_curator_design.md) §4.2/§6/§13 与 M21 §4 冻结 | Stage W3 自动触发的输入形态锚点（非发布物） | Completed |
| [M22](m22-working-context-stage-w3.md) | Context Curator Stage W3——Supervisor 自动触发（[DEC-035](../decisions/DEC-035-context-curator-working-context.md)/[Issue #48](https://github.com/Linductor-alkaid/mira/issues/48)：`WorkingContextTriggerPolicy` 双轴触发策略（序列水位 + 执行事件增量）、`WorkingContextAutoCurator` 每会话链 coalescing、task boundary forced flush、失败回退；全部经既有 Deferrable 路由，无隐藏后台循环） | M21；快照链长会话基线可复现（[curation 评估 v1](../benchmarks/context-intelligence-working-context-curation-v1.md)）；[Context Curator 设计](../design/context_curator_design.md) §8/§13 与 M22 §4 冻结 | Stage W4 Memory promotion 与 Stage E 评估矩阵的输入形态锚点（非发布物） | Completed |
| [M23](m23-memory-promotion-stage-w4.md) | Context Curator Stage W4——Memory Promotion（[DEC-035](../decisions/DEC-035-context-curator-working-context.md)：快照耐久语句经 `MemoryConsolidator` 既有纪律晋升长期记忆——`consolidate_candidates` 共享管线入口、section→kind 冻结映射、`Unverified`+`model_assisted` 纪律、duplicate 判定收紧禁止验证等级降级；宿主显式触发、泛型 Deferrable 路由；无模型） | M21（Stage W2 关闭）；[Context Curator 设计](../design/context_curator_design.md) §13 与 M23 §4 冻结 | Stage W5 subagent fork/merge 与宿主集成轮的输入形态锚点（非发布物） | Completed |
| [M24](m24-context-curator-stage-w5.md) | Context Curator Stage W5——Subagent Fork / Merge（[DEC-035](../decisions/DEC-035-context-curator-working-context.md)/[DEC-044](../decisions/DEC-044-multi-agent-context-fork-boundary.md)：快照 fork——子会话基线 + schema 1.2 加法溯源、局部 delta——独立 schema v1 机械三分类投影、parent merge policy——机械确定性合并经既有 §5.2 提交管线（同水位冲突不豁免）；无模型） | M23（Stage W4 关闭，已满足）；多 Agent 工作流场景冻结（已满足，[DEC-044](../decisions/DEC-044-multi-agent-context-fork-boundary.md)）；[Context Curator 设计](../design/context_curator_design.md) §13 与 M24 §4 冻结 | 宿主集成轮与真实模型轮/Stage E 评估矩阵的输入形态锚点（非发布物） | Completed |
| [M25](m25-host-integration-round.md) | 宿主集成轮——Agent Loop 快照供给缝与宿主编排参考（[DEC-045](../decisions/DEC-045-agent-loop-working-context-seam.md)：可选快照供给依赖（未注入零漂移）、`build_request` 经 `context_items_from_working_context` 注入已提交快照条目（身份对齐 + 有界渲染 + 失败降级）；W3/W4/W5 宿主显式编排、Loop 零自动化；三层验收——`tests/m25/` 契约矩阵 + `tests/integration/` 单系统闭环 + `examples/` 参考宿主；无模型） | M23/M24 关闭（已满足）；接线验收形态冻结（已满足，[DEC-045](../decisions/DEC-045-agent-loop-working-context-seam.md)）；M25 §4 冻结 | 真实模型轮与 Stage E 评估矩阵的接线前提（非发布物） | Completed |
| [M26](m26-temporal-policy-stage-t1.md) | Temporal Policy Stage T1——条件策略契约与确定性 Runtime 最小闭环（[DEC-037](../decisions/DEC-037-temporal-policy.md)：`TemporalHistory`/`TrackedEntity`/T1 子集版本化事件族/`ReactiveRule` schema v1 契约 + `IPolicyRuntime`/`ReactivePolicyRuntime` 最小闭环——冻结确定性数据集上「重复事件 → 候选规则 → 晋升后无需 Agent 正确执行」；无平台、无感知、无模型依赖，指标全部为管线行为指标） | DEC-037 冻结（已满足）；T1 纯 Core 确定性阶段常规授权（总计划 §4.1 第 7 条与 DEC-037 决策第 7 条，已满足）；M26 §4 冻结 | Stage T2/T3 真机感知与 T6 连续控制的契约与方法学锚点（非发布物） | Completed |
| [M27](m27-world-state-projection-core.md) | 会话 World State 投影首阶段——实体词表对齐与确定性投影核心（[DEC-041](../decisions/DEC-041-session-world-state-projection.md)/[DEC-046](../decisions/DEC-046-entity-vocabulary-alignment.md)：四组契约实体集词表 v1 单一承载、`WorldState` 投影核（前台/页面 `Believed`/`Stale`/`Unknown` 三态假设、存活实体表、变化环）、五类输入记录 + 八个纯函数更新算子 + `rebuild_world_state` 重放重建 + 确定性淘汰序、`mira.worldstate.v1` wire schema 与 `mira.world_state` 错误域；无平台、无感知、无模型依赖，零 Executor 注册面） | DEC-041 冻结（已满足）；实体词表对齐与专项设计（已满足——DEC-046 + 词表/投影专项设计随立项同批交付）；M27 §4 冻结 | DEC-038 首阶段与 Temporal Policy T2+ 世界视图映射的契约锚点（非发布物）；已交付（[PR #71](https://github.com/Linductor-alkaid/mira/pull/71) CI 全绿） | Completed |
| [M28](m28-interaction-coordinator-first-stage.md) | 交互协调层首阶段——主体级输入接纳与最小路由闭环（[DEC-068](../decisions/DEC-068-interaction-coordinator-and-principal-input-entry.md)/[Issue #111](https://github.com/Linductor-alkaid/mira/issues/111)：主体级 `InputEnvelope` 入口与四阶段 `InputStage`、耐久幂等台账 `IInputLedger`（宿主 `input_id` 去重 + 窗口外明确过期）、确定性路由裁决八意图闭集（含「指代不清 → 自然语言澄清」）、结果关联与迟到结果处置、`IUserInputSink` 输入缝与 `ConversationLoop` 对称入队通道、按工作组织的上下文归属；无模型、无平台） | DEC-068 冻结（已满足）；M25 供给缝接线形态（已满足，[DEC-045](../decisions/DEC-045-agent-loop-working-context-seam.md)）；M28 §4 冻结 | M29/M30/M31 的接线前提（非发布物） | Completed |
| [M29](m29-interaction-coordinator-concurrency-and-recovery.md) | 交互协调层第二阶段——执行中插话、切换/恢复、并发归属、持久化与断线回补（[DEC-068](../decisions/DEC-068-interaction-coordinator-and-principal-input-entry.md) §5/§8；[Issue #111](https://github.com/Linductor-alkaid/mira/issues/111) §2、§5） | M28 关闭（**已满足**——2026-10-29 随 PR #113 合并） | M30 长期记忆接入的接线前提（非发布物） | Completed |
| [M30](m30-long-term-memory-integration.md) | 六类长期记忆接入，覆盖提取、检索、纠正、删除与可选回忆反馈（[DEC-070](../decisions/DEC-070-long-term-memory-behavior-contract.md) / [DEC-119](../decisions/DEC-119-six-memory-systems.md)；[Issue #111](https://github.com/Linductor-alkaid/mira/issues/111) §4） | M28、M29 关闭（**已满足**）；M23 Memory Promotion（已满足） | M31 价值驱动淘汰的输入侧前提（非发布物） | In Progress（[验收矩阵](m30-memory-acceptance.md#1-当前验收矩阵)） |
| [M31](m31-capacity-admission-and-archival-recovery.md) | 容量准入、自动归档与可恢复清理（[DEC-069](../decisions/DEC-069-bounded-capacity-and-forgetting-lifecycle.md)：分层容量预算与主体份额、四层遗忘与冻结淘汰序、保护集合、会话退出生命周期与归档资格、跨存储可证明回收、周期清扫宿主、部署档位数值冻结；[Issue #111](https://github.com/Linductor-alkaid/mira/issues/111) §6） | M28 关闭（**已满足**）；M30 关闭（**未满足**）；DEC-069 数值档位冻结；[`EXE-20261028-001`](../executor_feedback/ledger.md) 临时边界确定 | 部署档位与有限容量契约的冻结锚点（非发布物） | Planned |
| [M32](m32-attention-focus-and-safe-switch.md) | 注意力焦点与安全切换。按 Mira 当前状态统一排序已接委托和自主工作，来源保留用于审计。复用 DEC-071 的可中断性、五阶段切换、租约、检查点及失败回滚，排序与控制边界按 DEC-196 | M28/M29 机制已交付；M37-02/03 提供状态与决定回执供实验接线 | M33 主动接纳与安全切换前提 | Planned |
| [M33](m33-autonomy-and-interruption-budget.md) | Mira 主动决定接纳和独立输出、接触范围、常驻授权、资源和接触节流、跨重启恢复义务及自主目标 | DEC-072 机制范围按 DEC-196 修订；生产联验依赖 M30 派发、M32 和 M37-02/03 | 主动社会行动的机制前提 | Planned |
| [M37](m37-independent-agent-and-delegation.md) | 独立个体决策、委托及社交经济实验。[DEC-202](../decisions/DEC-202-outward-and-task-conversations.md) 冻结对外会话与任务会话，按 DEC-288 逐步选择执行方式 | M28/M29 基础可复用；状态与委托先于 M32/M33 实验接线；综合验收消费 M30～M33 | 隔离实验与参考宿主，后续按通道接入生产 | In Progress |
| [M38](m38-incremental-workflow-learning.md) | 从任务尝试增量更新学习草稿，跨重启接收指导、再探索、验证和发布 | M11～M14、M27；受管联验依赖 M37-08/09/11 | 离线参考宿主学习闭环 | Planned |
| [M39](m39-agent-perception.md) | 统一常驻感知、视觉工作记忆及跨路径证据 | M27、M37，供 M38 使用 | Mirage 联验 | In Progress |
| [M40](m40-unified-tool-access.md) | 统一工具接入、发现和授权 | M7、M35、M37 | 原生宿主与 MCP 分阶段联验 | Completed |
| [M41](m41-product-baseline.md) | 架构收敛与产品重构：产品需求重新固化 | 四阶段审计确认 | 需求基线 1.0，不发布二进制 | Completed |
| [M42](m42-target-architecture.md) | 架构收敛与产品重构：目标架构与职责所有权设计 | M41 | 目标架构设计冻结，不发布二进制 | Completed |
| [M43](m43-convergence-plan.md) | 架构收敛与产品重构：存量差异、裁撤与实施规划 | M42 | 八批实施顺序与受限验证方案已确认，不发布二进制 | Completed |
| [M44](m44-public-contract-and-retirement.md) | 架构收敛与产品重构：新版公共契约与旧资产裁撤（B01） | M43 | 源码和安装包的唯一宿主契约编译链接验收，不发布中间 SDK | In Progress |
| [M48](m48-agent-architecture.md) | Mira 内部智能体架构正式接线与任务闭环 | M47、DEC-322、DEC-325 | 消息唤醒、对话连续性、统一任务推进和真实目标验证，不发布中间 SDK | Done |

### 4.1 当前状态复核与后续入口（2026-09-09）

2026-11-19：[Mirage 上游契约补齐](maintenance-2026-11-mirage-upstream-gaps.md)
记录 M14 恢复、M36 记忆宿主接口、M31 工件和事件增量，以及依赖复用核对结果。

阶段 A–F（M8–M13）实现已合入，阶段 F 已具备记忆域、Episode/Lesson 与失败检索。
本轮发现 `BUG-20260909-001`：Android CI 未构建独立的 `mira_workflow` 目标，
六个里程碑的跨平台取证项与退出条件一度重新打开。同日 P0 `MNT-202609-22` 修复
合入（PR #35，`8a5bd53`）：Android CI 显式编译 `mira_workflow` 并新增安装包
consumer 交叉链接门禁，合并提交 CI 12/12 通过，两 ABI 均实际编译全部 Workflow
源文件并完成安装闭包链接；六个里程碑据此逐项复核后恢复 `Completed`，已交付功能和
历史验证记录保留。Android 设备运行证据仍缺，由 `MNT-202609-27` 跟踪。

[阶段 F 后续计划](maintenance-2026-09-post-stage-f.md) 为下一轮执行入口：

1. P0 `MNT-202609-22`（Completed）：Android 两 ABI Workflow 编译与安装消费链接
   证据已补齐并回填六个里程碑与平台矩阵。
2. P1 `MNT-202609-23`–`26`：冻结并实现 Agent 采纳 lesson 的恢复编排——23 已于
   2026-09-10 完成（[恢复编排设计](../design/workflow_recovery_orchestration_design.md)
   与 [DEC-031](../decisions/DEC-031-agent-recovery-orchestration.md)），24 已于
   2026-09-10 立项 [M14](m14-recovery-orchestration.md) 并交付关闭（PR #38，
   `bb77a0a`，CI 全绿）——编排器、增量字段、审计事件、17 场景矩阵与
   installed-consumer 均已取证；
   `MNT-202609-25` 已完成——真实 SQLite 学习后端跨 owner 重建取证通过，慢/失败
   store 下取消与 shutdown 闭合，DEC-030 §5 事件重建配方缺口登记
   `BUG-20260909-002`（修订提案待立项）；26 依证据推进 Library/Run/App Model
   跨进程持久化。
3. P1 `MNT-202609-27`–`30`：回收 miracle 真机/Provider 证据，建立任务评估基线，形成
   M7 重定义提案；外部证据缺失项保持未完成。28 已于 2026-09-12 完成——
   [最小评估 Profile](../design/discrete_workflow_eval_profile.md) 与
   [DEC-034](../decisions/DEC-034-minimal-eval-profile.md) 冻结四臂对照、17 case、
   指标口径与跑前阈值。29 已于 2026-09-12 立项 [M15](m15-eval-harness-and-baseline.md)
   承载并本地交付首轮：harness、四臂 17 case、G1–G6 门禁、recorded 基线（170 run
   全绿）与 soak（RSS +2.0%）登记于
   [discrete-workflow-eval-v1](../benchmarks/discrete-workflow-eval-v1.md)；live
   canary 与真实平台组仍分别等受控凭据与 27 证据。
4. P2 `MNT-202609-31`–`32`：Procedure 检索消费者、语义召回与 retention 按实际需求立项。
5. 依赖维护 `MNT-202609-33`（2026-09-12，Completed）：Executor pin `4fd8e60` →
   `e2dc8ca`，吸收上游停机/提交交错 UAF 修复（P-001/P-002，Mira 集成测试的 realtime
   register/start/stop 路径在修复范围）与线程池热路径/lock-free 池重建；Mira 使用面
   公开契约未变，本地门禁（debug 69/69、TSAN 68/68 零报告、ASAN 69/69、四检查目标、
   Android arm64 交叉编译）、executor 自身套件、新旧 pin TSAN 对照与 PR CI 24/24
   （PR #43，`5a18df7`）全部通过；证据见[维护计划验证记录](maintenance-2026-09-post-stage-f.md)。
   2026-09-20：`MNT-202609-34` 升级 pin `e2dc8ca` → `v0.5.0`（`2ae4fc8`）：上游将该线
   正式定稿发布，4 个功能提交逐一收敛上述登记的 executor#185–#188（`push_batch_exact`
   批次保留误杀、`~TaskMonitor` 析构竞争、mpsc 测试同步域、benchmark 序列化），公开
   `include/` 头文件零改动；本地门禁（debug 86/86、TSAN 85/85 零报告、ASAN 86/86、
   四检查目标、Android arm64 交叉编译）、executor 自身套件与 TSAN 原失败 4 项收敛取证、
   PR CI 24/24（PR #61，`ab88fc9`）全部通过；证据见[维护计划验证记录](maintenance-2026-09-post-stage-f.md)。
6. 方向登记（2026-09-12，实现未开始）：[Issue #39](https://github.com/Linductor-alkaid/mira/issues/39)
   （长会话上下文管理）与 [Issue #25](https://github.com/Linductor-alkaid/mira/issues/25)
   （Android 混合视觉 grounding）的架构改动方案已结合现状评审并冻结为
   [DEC-032](../decisions/DEC-032-context-intelligence-layered-context.md)（
   [Context Intelligence 设计](../design/context_intelligence_design.md)）与
   [DEC-033](../decisions/DEC-033-hybrid-visual-grounding.md)（
   [视觉 Grounding 设计](../design/visual_grounding_design.md)）。两者均只冻结方向与
   目标契约：#39 的 Stage A 基线依赖 `MNT-202609-28` profile，其检索层为
   `MNT-202609-31/32` 提供架构框架；#25 的实现以 `MNT-202609-27` 真机证据为
   `MNT-202609-30` M7 重定义的直接输入。里程碑文件在进入 `Planned` 前创建，不预分配
   编号。2026-09-13：DEC-032 Stage A 依本条入口立项
   [M16](m16-context-intelligence-stage-a.md) 并本地交付首轮基线（详见 §4.2 当日
   记录）；Stage B 的门槛「Stage A 基线可重复」已具备，进入实现前仍须创建里程碑
   文件。DEC-033 状态不变（等 27 证据）。
7. 方向登记（2026-09-14，实现未开始）：[Issue #50](https://github.com/Linductor-alkaid/mira/issues/50)
   （Temporal Policy——从连续感知中学习并固化高频条件策略）冻结为
   [DEC-037](../decisions/DEC-037-temporal-policy.md)（
   [Temporal Policy 设计](../design/temporal_policy_design.md)）。只冻结方向与目标
   契约：Stage T1（`TemporalHistory`/`ReactiveRule` 契约与条件策略 Runtime 确定性
   闭环，纯 Core 无平台依赖）可按常规授权立项，进入实现前新建里程碑文件；
   Stage T2/T3（真机感知）与 T6（连续控制注入）受 DEC-011 门禁
   （`MNT-202609-27` 证据）；Mirador 为外部视觉供给候选，Core 不引入源依赖。
   同日 DEC-036（[修订记录](../decisions/DEC-036-consolidation-model-supply.md)）
   将固化/Curator 模型供给改为可用源模型口径，解除 Stage W2/Stage D 真实模型轮的
   "小模型供应链复核"等待项。两轮文档分别经
   [PR #51](https://github.com/Linductor-alkaid/mira/pull/51)（head `890f5e6`，merge
   `52cf75c`）与 [PR #52](https://github.com/Linductor-alkaid/mira/pull/52)（head
   `f84eb60`，merge `a76c509`）合并：PR CI 双 pipeline 各 12 项全绿（#51：push run
   `34863847977` / pull_request run `34863881245`；#52：push run `34863847436` /
   pull_request run `34863920581`），master 合并提交 run `34867064691` 与
   `34867146055` 均 success。
8. 方向登记（2026-09-15，实现未开始）：[Issue #55](https://github.com/Linductor-alkaid/mira/issues/55)
   （多模块扩张暴露的中间语义层缺口）与 [Issue #56](https://github.com/Linductor-alkaid/mira/issues/56)
   （Tool/MCP 到 Workflow 的统一可编辑行为模型）经现状评审冻结为四份方向决策：
   [DEC-038](../decisions/DEC-038-unified-behavior-trace.md)（统一 Behavior Trace：
   L0 事件/L1 语义行为/L2 narrative 三层投影，承接 DEC-026 §4 的轨迹抽取非目标，
   服务 #56 轨迹编译、Context 压缩与失败分析）；[DEC-039](../decisions/DEC-039-mcp-tool-module-admission.md)
   （MCP 工具模组准入：MCP Tool 以 `ToolModule` 身份在部署/初始化时注册，部分修订
   DEC-009 备选方案第 5 条，运行中热插拔否决不变，实现前置 M7 重定义）；
   [DEC-040](../decisions/DEC-040-tool-reference-and-skill-layer.md)（Tool 稳定逻辑
   引用、Workflow 兼容状态投影 `Runnable/Degraded/Invalid`、Skill=暴露为 Tool 的
   Workflow）；[DEC-041](../decisions/DEC-041-session-world-state-projection.md)
   （会话 World State 投影：从事件确定性重建的当前环境认知，Context/Recovery/
   导航共享消费）。评审同时确认：Authority（DEC-004/DEC-021 §4）与 Capability
   协商（DEC-009）的既有设计已覆盖两 issue 的相应主张，不新建第二套机制；
   Execution Router 不作为独立控制平面（通道选择由双平面切换 + Tool 通道承担）。
   四份决策只冻结方向与边界：L1/L2 schema、引用语法、World State 更新算子等
   契约随首阶段里程碑冻结，里程碑文件在进入 `Planned` 前创建，不预分配编号；
   DEC-039/040 的实现前置是 M7 重定义（`MNT-202609-30`）。本轮文档经
   [PR #57](https://github.com/Linductor-alkaid/mira/pull/57)（head `0347c78`，
   merge `636097d`）合并：PR CI 双 pipeline 各 12 项全绿（push run
   `34976647137` / pull_request run `34976681350`），master 合并提交 run
   `34979069488` success；合并前独立核验 336 个仓库内链接 0 断链、
   `docs-check`（116 文件 / 1547 相对链接）/`format-check`/`platform-boundary-check`/
   `sbom-check` 四项目标全绿。

9. M7 重定义落地入口（2026-09-16）：`MNT-202609-30` 的 M7 重定义提案经专项决策
   [DEC-042](../decisions/DEC-042-m7-scope-redefinition.md) 批准：M7 收敛为
   [DEC-009](../decisions/DEC-009-tool-module-boundary.md) Tool 模组体系分阶段
   落地（TM0 契约与协商 → TM1 Registry 生命周期 → TM2 LLM 暴露投影，后续衔接
   [DEC-039](../decisions/DEC-039-mcp-tool-module-admission.md) MCP 准入与
   [DEC-040](../decisions/DEC-040-tool-reference-and-skill-layer.md) 稳定引用/
   Skill 的实现阶段），前置改为 M4 + DEC-042，建议发布点改为 Tool module alpha
   （分阶段锚点，非发布物）；原 `M7-01`–`M7-28` 按 DEC-042 §4 迁移映射处置——
   真实平台（原 M7-18–22）与 v1.0 发布门禁（原 M7-23–28）保持推迟，
   `MNT-202609-27` 证据门禁不变，[DEC-033](../decisions/DEC-033-hybrid-visual-grounding.md)
   不被本重定义解锁。M7 状态 `Blocked` -> `Planned`；TM0 工作项
   （`M7-TM0-01`–`05`）与门禁（`M7-TM0-G1`–`G6`）在
   [M7 文件](m7-tools-evaluation-platform-v1.md) 跑前冻结并进入实施。
   同日 TM0 交付关闭：`include/mira/tool_module.hpp` + `src/tool/tool_module.cpp`
   （CapabilityCatalog 13 条受治理词表、`env.*` 派生纯函数、
   `mira.tool_module.manifest.v1` fail-closed 校验、`negotiate_modules` 确定性
   协商）；`tests/m7/` 契约测试与 minimal-consumer 闭包由 Independent-
   Verification-Agent 独立验证（本地 84/84 + 三 sanitizer 零报告 + golden 跨
   进程字节一致 + NDK 两 ABI 预演；实现期修复 schema 拒绝 domain 归一与两处
   clang-tidy move 违例）。PR
   [#58](https://github.com/Linductor-alkaid/mira/pull/58)（head `8e2dd62`，
   merge `f2d2077`）双 pipeline 各 12 项首轮全绿（push run
   [`35125359147`](https://github.com/Linductor-alkaid/mira/actions/runs/35125359147)
   / pull_request run
   [`35125364698`](https://github.com/Linductor-alkaid/mira/actions/runs/35125364698)），
   master 合并提交 run
   [`35127320798`](https://github.com/Linductor-alkaid/mira/actions/runs/35127320798)
   success；`M7-TM0-01`–`05` 与 `M7-TM0-G1`–`G6` 关闭，下一阶段为 TM1。

10. M7 TM1 落地入口（2026-09-19）：TM0 关闭后依 §4.2 冻结 TM1 细项
   （`M7-TM1-01`–`03`）与门禁（`M7-TM1-G1`–`G6`）并交付 Registry 生命周期：
   三 origin 来源信任（DEC-009 HostProvided allowlist 暂定默认值升格 v1 冻结，
   注记见该决策）、七状态受控转换与不可变 snapshot、revoke tombstone、跨模组
   wire 名冲突激活 fail-closed、协商触发挂接（session/epoch/模组状态三类，
   closed registry 拒绝）、两类版本化事件与 Executor 路由部署验证
   （`submit_auto()` + consume 折叠拒绝面）。测试由 Independent-Verification-
   Agent 两轮独立取证（首轮抓到提交拒绝路径两处缺陷，修复后 20/20 门复验通过，
   报告跨进程字节一致 md5 `aba09395c81b616f4adc0cd3d75829ab`）。本地门禁：
   全量 ctest 85/85、三 sanitizer m7 目标零报告、四检查、clang-tidy 预检与
   NDK r26.3 两 ABI 预演通过。PR
   [#59](https://github.com/Linductor-alkaid/mira/pull/59)（head `01de324`，
   合并提交 `76eec95`）双 pipeline 各 12 项首轮全绿（push run
   [`35425708347`](https://github.com/Linductor-alkaid/mira/actions/runs/35425708347)
   / pull_request run
   [`35425754169`](https://github.com/Linductor-alkaid/mira/actions/runs/35425754169)），
   master 合并提交 run
   [`35427226722`](https://github.com/Linductor-alkaid/mira/actions/runs/35427226722)
   success；`M7-TM1-01`–`03` 与 `M7-TM1-G1`–`G6` 关闭，下一阶段为 TM2（LLM
   暴露投影，实施前冻结细项）；证据与限制见
   [M7 文件](m7-tools-evaluation-platform-v1.md) 验证记录。

11. M7 TM2 落地入口（2026-09-19）：TM1 关闭后依 §4.3 冻结 TM2 细项
   （`M7-TM2-01`–`03`）与门禁（`M7-TM2-G1`–`G6`）并交付 LLM 暴露投影：
   `project_tool_exposure` 投影纯函数（active 集与协商结论错配整组 fail-closed、
   空集空视图兼容 M3）、ToolId 确定性派生（TM2 身份分配）、两级排除理由
   （模组级 Unavailable/Conflict/Revoked/ReservedWireName，任务级
   TaskPolicy/TaskBudget）、合成 `snapshot_digest`（绑定 generation + module
   digest 集 + ToolSpec digest 集，DEC-002 加法演进）、`wire_name` 规则 v1 冻结
   （设计 §17 收口，DEC-009 注记）、Simulator 参考模组
   `builtin.simulator.env` 与 Replay `verify_recorded_module_digests` 绑定、
   `resolve_tool_calls` 组合语义。附带修复：TM0 manifest 解析器成员重名检测
   悬垂 `string_view` 缺陷（等长短名误判重复，IVA 首轮发现，主循环修复后回归
   门落地）；**format 门禁空转缺陷**——`format-check` 目标 `VERBATIM` 下
   `-DROOT_DIR="..."` 内嵌引号被字面保留导致 GLOB 匹配零文件、检查静默通过
   （自 M0 基线起，既往各轮"format 检查通过"证据对 C++ 文件为空转），本轮修复
   脚本与传参并整树按 CI 口径（clang-format 18.1.8）机械重排。测试由
   Independent-Verification-Agent 三轮独立取证（86/86 ctest、三 sanitizer
   9 项零报告、真实 format 门禁 214 文件、`--report` 跨四构建树字节一致）。
   PR
   [#60](https://github.com/Linductor-alkaid/mira/pull/60)（head `21e749d`，
   合并提交 `0655d65`）pull_request run
   [`35452396490`](https://github.com/Linductor-alkaid/mira/actions/runs/35452396490)
   12 项全部通过；push run
   [`35452378534`](https://github.com/Linductor-alkaid/mira/actions/runs/35452378534)
   首轮 11/12（TSAN 作业被基础设施取消，无测试失败输出，重跑后 success）；
   master 合并提交 run
   [`35455012483`](https://github.com/Linductor-alkaid/mira/actions/runs/35455012483)
   success（12/12）。`M7-TM2-01`–`03` 与 `M7-TM2-G1`–`G6` 关闭，M7 已立项
   阶段（TM0–TM2）全部关闭，后续阶段（DEC-039/DEC-040）立项时增补；证据与
   限制见 [M7 文件](m7-tools-evaluation-platform-v1.md) 验证记录。

12. M7 MCP 准入落地入口（2026-09-20）：TM2 关闭后依 M7 §4.4 冻结 MCP 阶段
   细项（`M7-MCP-01`–`04`）与门禁（`M7-MCP-G1`–`G6`）并交付（DEC-039 首个实现
   阶段，前置「DEC-009 模组体系落地」已满足）：专项设计
   [MCP 准入设计](../design/mcp_tool_admission_design.md) 随立项交付；
   `convert_mcp_listing_to_module` 转换纯函数（受控 listing 子集经**真实** TM0
   解析器产出 `out_of_process` 模组；hint→ActionRisk 确定性映射、宿主
   `risk_overrides` 只升不降、fail-closed 前置检查；空 listing 整组拒绝——IVA
   首轮发现冻结稿与 TM0 1..256 成员上界冲突，按上位契约优先修订设计并留更正
   注记）；脱敏投影 `mira.tool_module.mcp.admission.v1`；
   `plan_mcp_session_action`+`McpModuleAdmission` 会话生命周期只降级（部署窗
   准入、断开/能力列表变化 revoke、变更 digest 需新注册周期）；
   `IMcpToolTransport`/`McpToolDispatcher` 执行适配（DEC-015 同源门禁、
   OperationId 至多一次预约-回滚、聚合资源上限；`submit_auto()` 路由 + future
   必消费 + 协作取消/deadline/close 有界排空）。测试由 Independent-
   Verification-Agent 两轮独立取证（25 gate/456 断言、三 sanitizer 零报告、
   `--report` 跨进程/跨树 md5 `19b8f358f9615d2caa7415eee6b12714`、与
   `BuiltinToolRegistry` 的 11 行 DEC-015 对照逐条一致）。本地门禁：全量 ctest
   87/87、四检查（format 217 文件）、clang-tidy 零违例、NDK 两 ABI 编译且符号
   在库。PR
   [#62](https://github.com/Linductor-alkaid/mira/pull/62)（head `39884de`，合并
   提交 `ae7410d`）双 pipeline run
   [`35512461239`](https://github.com/Linductor-alkaid/mira/actions/runs/35512461239)/
   [`35512472810`](https://github.com/Linductor-alkaid/mira/actions/runs/35512472810)
   各 12 项首轮全绿，master 合并提交 run
   [`35513574793`](https://github.com/Linductor-alkaid/mira/actions/runs/35513574793)
   success；`M7-MCP-01`–`04` 与 `M7-MCP-G1`–`G6` 关闭，下一阶段为 DEC-040
   稳定引用与 Skill（实施前冻结细项）；证据与限制见
   [M7 文件](m7-tools-evaluation-platform-v1.md) 验证记录。

13. DEC-040 首阶段 TR0 立项与交付入口（2026-09-21）：MCP 准入关闭后依 M7 §4.5
    冻结 TR0 细项（`M7-TR0-01`–`04`）与门禁（`M7-TR0-G1`–`G6`）并交付（DEC-040
    首个实现阶段，前置「模组体系落地」已满足）：专项设计
    [Tool 稳定引用与 Skill 设计](../design/tool_reference_and_skill_design.md)
    随立项交付；引用语法 v1 冻结（`toolref:<wire-name>` 跟随 / `@<spec digest>`
    钉住，受治理词表字符集跨源同命名空间；版本约束钉住不进 v1）；引用清单工件
    `mira.workflow.tool_refs.v1`（发布期观察、绑定 `definition_digest`、IR v1
    零改动）；解析矩阵与兼容状态投影（`Runnable`/`Degraded`/`Invalid` 确定性
    重算，骨架可绑定判定复用 M3 严格 schema 校验器零漂移）；`Invalid` 准入拒绝
    决策与 `Degraded` 留痕投影 `mira.workflow.tool_compat.v1`（脱敏）；投影不进
    执行路径，DEC-015 语义不变。引用层为 Workflow 资产面契约，实现入
    `mira_workflow`（`src/workflow/tool_reference.cpp`），consumer 闭包链接
    workflow 库。测试由 Independent-Verification-Agent 两轮独立取证（21 gate/
    约 239 断言，四树全绿、三 sanitizer 零报告、`--report` 跨树 md5
    `4c4d8c72654e3211d6f9b6e3f7901666`；首轮抓到 `toolref:<name>@` 误判跟随的
    解析缺陷，修复后零测试改动复验）。本地门禁：全量 ctest 88/88、四检查
    （format 220 文件）、clang-tidy 零违例、NDK 两 ABI 编译且符号在库。PR
    [#63](https://github.com/Linductor-alkaid/mira/pull/63)（head `4313cc1`，
    格式修复 `522bfb3`，合并提交 `a180e88`）：首轮 push run quality 因测试
    文件 clang-format 违例失败（唯一违例文件，空白重排），修复后双 pipeline run
    [`35522450999`](https://github.com/Linductor-alkaid/mira/actions/runs/35522450999)/
    [`35522453203`](https://github.com/Linductor-alkaid/mira/actions/runs/35522453203)
    各 12 项全部通过，master 合并提交 run
    [`35523751427`](https://github.com/Linductor-alkaid/mira/actions/runs/35523751427)
    success；`M7-TR0-01`–`04` 与 `M7-TR0-G1`–`G6` 关闭，下一阶段为 DEC-040
    TR1（Skill 生命周期、Procedure 索引投影、Runtime 接线与 IR 引用表达加法
    演进，实施前冻结细项）；证据与限制见
    [M7 文件](m7-tools-evaluation-platform-v1.md) 验证记录。

14. DEC-040 第二阶段 TR1 立项与交付入口（2026-09-21）：TR0 关闭后依 M7 §4.6
    冻结 TR1 细项（`M7-TR1-01`–`04`）与门禁（`M7-TR1-G1`–`G6`）并交付：
    Skill 描述符 `mira.skill.descriptor.v1`（name wire 身份、显式版本、源
    Workflow id + `ir_digest` 钉住、暴露面确定性派生——description 取
    summary、参数 schema 从 `WorkflowParameterSpec` 映射过
    `gate_schema_subset`、副作用由 TR0 引用清单 × 视图推导）；
    `SkillPublicationRegistry` 宿主显式发布/升级/撤销（publish_validated
    runnable 门禁、只降级、seal/close 部署窗、幂等 NoOp、superseded 轨迹、
    版本化事件 `mira.skill.publication.v1` 脱敏）；Procedure 索引投影
    `mira.skill.procedure_index.v1`（以宿主显式发布为界——未发布库资产不
    自动索引，DEC-029 否决的自动写入面不复活；statement 固定 canonical
    JSON、无时钟、可重建、不写 `IMemory`）。TR1 无执行面（Skill 不进
    registry/exposure，子 Workflow 调用执行与 `create_run` 准入消费、
    `Degraded` 事件发射、IR 引用表达加法演进归 TR2，实施前冻结细项）。
    测试由 Independent-Verification-Agent 两轮独立取证（23 gate/430 断言，
    四树全绿、三 sanitizer 零报告、`--report` 跨树 md5
    `e8a91ca5e030df1584250dcb964fa1a3`；首轮发现升级后原样重发布当前
    descriptor 被误拒的幂等缺陷，裁决为实现缺陷并修复，经独立探针与新增
    断言复验）。本地门禁：全量 ctest 89/89、四检查（format 223 文件）、
    clang-tidy 零违例、NDK 两 ABI 编译且符号在库。PR
    [#64](https://github.com/Linductor-alkaid/mira/pull/64)（head `8159e24`，
    合并提交 `2833bc4`）双 pipeline run
    [`35528677082`](https://github.com/Linductor-alkaid/mira/actions/runs/35528677082)/
    [`35528693696`](https://github.com/Linductor-alkaid/mira/actions/runs/35528693696)
    各 12 项首轮全部通过，master 合并提交 run
    [`35530911707`](https://github.com/Linductor-alkaid/mira/actions/runs/35530911707)
    success；`M7-TR1-01`–`04` 与 `M7-TR1-G1`–`G6` 关闭，下一阶段为 DEC-040
    TR2（WorkflowRuntime 接线与执行，实施前冻结细项）；证据与限制见
    [M7 文件](m7-tools-evaluation-platform-v1.md) 验证记录。

15. DEC-040 第三阶段 TR2 立项与交付入口（2026-09-22）：TR1 关闭后依 M7
    §4.7 冻结 TR2 细项（`M7-TR2-01`–`05`）与门禁（`M7-TR2-G1`–`G6`，
    跑前冻结遵循[阶段冻结与决策协议](../project/stage_freeze_protocol.md)
    必答八问 + 决策记录表）并交付（DEC-040 消费者接线阶段，前置 TR1 已
    满足）：专项设计 §18 随冻结交付（文件升 v1.3）；IR reader 升 `{1,1}`
    （v1.1 引用表达加法演进：ToolCall `arguments["tool"]` 接受 `toolref:`
    引用，准入期重写为裸 wire 名，执行路径与 DEC-015 零感知）；refs 挂载表
    （`attach_workflow_tool_refs` fail-closed/幂等/容量 + `publish_validated`
    发布门禁自动提取挂载，提取失败 `tool-refs-unresolvable` 拒绝且库零变更）；
    `create_run` 准入消费 TR0 投影（dispatching 策略 × 挂载或 v1.1 定义，
    `Invalid` 拒绝 / `Degraded` 放行 + `mira.workflow.tool-compat-degraded.v1`
    事件每 run 恰一次 / DryRun 与无挂载 v1.0 零漂移）；Skill 经同一
    `BuiltinToolRegistry` 的子 Workflow 调用执行适配（DEC-040 §3.2，DEC-015
    同门禁无豁免、嵌套深度界 `max_skill_call_depth=2`、发布缺失/Revoked/
    descriptor 漂移 fail-closed）；Procedure 索引 IMemory 写入接线（确定性
    mutation id 幂等、confidence 0.3、Revoked 不写）。实现期裁决一处（IVA
    首轮发现）：M4 mutation 契约要求 Add 必带事件 evidence，冻结稿「无事件
    provenance」口径按上位契约优先修订——sync 发射
    `mira.workflow.procedures-synced.v1` 审计事件作为 evidence 锚，更正
    注记落 M7 §4.7 与设计 §18.4。测试由 Independent-Verification-Agent
    两轮独立取证（18 gate/290 MIRA_CHECK + 119 fixture 断言，debug+三
    sanitizer 树全绿，`--report` 跨进程 md5
    `58cf0e9cf97260d40b073c50e7d90b86`；首轮抓到上述 evidence 缺陷，修复后
    复验）。本地门禁：全量 ctest 90/90、三 sanitizer 零报告、四检查
    （format 225 文件）、clang-tidy 零违例、NDK 两 ABI 编译且符号在库。
    `M7-TR2-01`–`05` 与 `M7-TR2-G1`–`G6` 关闭；M7 已立项阶段（TM0–TM2、
    MCP 准入、TR0–TR2）全部交付，DEC-040 的三阶段计划全部落地；总里程碑
    关闭随 PR CI 回填与退出条件复核评审；证据与限制见
    [M7 文件](m7-tools-evaluation-platform-v1.md) 验证记录。
    同日：PR [#66](https://github.com/Linductor-alkaid/mira/pull/66) CI 共
    三轮——首轮 22/24（quality：新单文件测试矩阵超 `architecture-check`
    1200 行预算，拆分为 wiring/skill 两 TU + 共享 fixture，断言逐条保真）、
    二轮 23/24（windows-debug：MSVC C4702 拆分遗留不可达代码 + C4515 命名
    空间自引用，两处测试面机械修复）、三轮 head `ff654a8` 双 pipeline 各
    12/12 全绿（push
    [`35642649408`](https://github.com/Linductor-alkaid/mira/actions/runs/35642649408)
    / pull_request
    [`35642651479`](https://github.com/Linductor-alkaid/mira/actions/runs/35642651479)），
    master 合并提交 run
    [`35645301901`](https://github.com/Linductor-alkaid/mira/actions/runs/35645301901)
    success（12/12）。**M7 总里程碑退出条件同日复核通过并关闭（`Completed`）**：
    全部已立项阶段（TM0–TM2、MCP、TR0–TR2）按「冻结 → 实现 → IVA 取证 →
    本地门禁 → PR CI」节奏关闭；`M7-01`–`M7-06` 重定义映射项全部有验证记录
    （详见 [M7 文件](m7-tools-evaluation-platform-v1.md) §9 末条）；推迟项
    按 DEC-042 保持推迟。

16. DEC-035 Stage W4「Memory Promotion」立项与交付入口（2026-09-22）：M7
    总里程碑关闭后，依总计划前注与 [M22](m22-working-context-stage-w3.md)
    关闭记录点名的 DEC-035 下一阶段，经 [M23](m23-memory-promotion-stage-w4.md)
    立项（`M23-01`）并跑前冻结契约语义、门禁 `W4-G1`–`G6` 与阶段冻结协议
    必答八问 + 决策记录表：快照耐久语句（constraints / decisions /
    verified_facts / failed_attempts 四 section）经 `MemoryConsolidator`
    既有纪律晋升长期记忆——`MemoryConsolidator` 新增 `consolidate_candidates`
    共享管线入口（管线体只保留一份，`consolidate()` 重构为其调用方）、
    duplicate 判定收紧为"已存副本验证等级 ≥ 提案等级"以杜绝 `HumanConfirmed`
    被 `Unverified` 晋升副本降级、晋升候选恒 `Unverified`+`model_assisted`+
    `source_namespace="working-context"`、确定性 record id 从独立 seed 空间
    派生（TR2 同款模式）、任务导向 section 与 `important_refs` 不晋升、宿主
    显式触发经 `ContextMemorySupervisor::submit` 泛型 Deferrable 路由（不新增
    Supervisor 方法）、无模型无 benchmark（RULE-10，门禁全部为契约测试）。
    同日交付：测试由 Independent-Verification-Agent 两轮独立取证（16 case
    W4-G1–G6；首轮抓到 `promote_working_context_to_memory` 将投影候选随管线
    move 导致报告不可审计的缺陷——报告先接管投影、管线按拷贝消费，修复后
    复验全绿；另冻结 §4.1 实现注记：空 evidence 丢弃分支经公共 API 不可达，
    快照 `validate()` 先行整体拒绝）。本地门禁：debug 全量 ctest 92/92、
    三 sanitizer 零报告、五检查（format 229 文件）、clang-tidy 零违例、
    NDK 两 ABI 预演通过。同日：PR
    [#67](https://github.com/Linductor-alkaid/mira/pull/67)（head `1f63632`）
    双 pipeline 各 12/12 全绿（push
    [`35679225851`](https://github.com/Linductor-alkaid/mira/actions/runs/35679225851)
    / pull_request
    [`35679247197`](https://github.com/Linductor-alkaid/mira/actions/runs/35679247197)）。
    `M23-01`–`05` 与 `W4-G1`–`G6` 关闭，**Stage W4 交付完成（`Completed`）**；
    证据与限制见 [M23 文件](m23-memory-promotion-stage-w4.md) 验证记录；
    遗留：Stage W5（subagent fork/merge）、自动晋升触发与宿主集成接线、
    真实模型接入与语义质量声明（归真实模型轮与 Stage E 证据通道）。

17. DEC-035 Stage W5「Subagent Fork / Merge」立项与交付入口（2026-09-23）：W4 关
    闭后，依[Context Curator 设计](../design/context_curator_design.md) §13
    W5 行门禁先冻结缺失的前置——「多 Agent 工作流场景」原无任何文档承载
    （全语料仅 §13 W5 行一处占位；issue #48「Subagent 与上下文隔离」节是需
    求记录非决策），经专项决策
    [DEC-044](../decisions/DEC-044-multi-agent-context-fork-boundary.md)
    冻结：subagent 为 Agent Harness 控制平面内父会话旁的子 Session（不设
    `SubagentRuntime` 或第三执行面；Workflow 分支合并/并行/子 Workflow 保持
    [DEC-019](../decisions/DEC-019-workflow-ir-contract.md) §2 未承诺扩展
    位，issue #48 强制 flush 清单中的 `workflow fork` 归该扩展链）；fork =
    子会话基线 + 快照 schema 1.2 加法溯源（不复用 M20 task_epoch「作废」语
    义——live 单五元组、会话水位单调与 W-07 系统性阻断同会话并行分支）；
    curated result = 子侧既有 `IContextCurator` 管线产物 + 机械 delta 投影
    （独立 schema v1：inherited 剔除 / 同 section 血统交集 supersede / 其余
    addition 三分类）；parent merge policy = 机械确定性合并（引用驱动、
    stale supersede 重分类、固定顺序截断），产物经既有 §5.2 提交管线落库
    （同水位冲突 fail-closed 不豁免，无第二写路径）；子代理无动作路径，如
    需环境动作在其自身会话按既有 ActionLease 纪律执行。经
    [M24](m24-context-curator-stage-w5.md) 立项（`M24-01`）并跑前冻结契约
    语义、门禁 `W5-G1`–`G6`（`tests/m24/` 契约/集成 + 冻结 fork/merge 链
    确定性 harness，label `integration;m24`）与阶段冻结协议必答八问 + 决策
    记录表；无模型无语义质量声明（RULE-10，issue #48 对照指标归真实模型轮
    与 Stage E 证据通道）；宿主集成接线（归宿主集成轮另行立项）与自动晋升
    触发（维持 M23 冻结的宿主显式现状，如需自动化须上位决策）为显式非目
    标。实现与验证同日完成（提交 `4e10449`，PR
    [#68](https://github.com/Linductor-alkaid/mira/pull/68) CI 24/24 全绿）：
    schema 1.2 加法溯源与新契约 `context_working_context_fork.hpp/.cpp` 落
    地、既有 m21 套件六处戳记同步；IVA 独立 22 用例 `W5-G1`–`G6` 全绿 +
    冻结链 eval harness 跨进程字节一致；本地 clang-tidy 零违例、五检查全绿
    （测试套件按 max-file-lines 裁决拆分为契约 TU + 生命周期 TU + 共享助手
    头）。`M24-01`–`05` 与 `W5-G1`–`G6` 关闭，**Stage W5 交付完成
    （`Completed`）**；证据与限制见 [M24 文件](m24-context-curator-stage-w5.md)
    验证记录；遗留：宿主集成接线、自动 fork/merge 与自动晋升触发、模型介导
    语义合并、真实模型接入与语义质量声明（归真实模型轮与 Stage E 证据通
    道）。

18. 宿主集成轮立项入口（2026-09-23）：W5 关闭后，遗留四项中唯一无外部依赖
    的「宿主集成接线」依 M24 §2/§5 留痕（「接线验收形态无任何已冻结文档，
    八问不可答」）先补冻结面，经专项决策
    [DEC-045](../decisions/DEC-045-agent-loop-working-context-seam.md) 冻结
    接线形态：Agent Loop 薄缝——可选快照供给依赖（沿 `set_event_store`/
    `set_tool_registry` setter 注入先例，未注入时请求装配与现状逐字节一
    致），`build_request` 经既有 `context_items_from_working_context`
    （Layer 0 唯一准入转换）注入当前会话**已提交**快照条目（身份对齐门槛
    = 快照 `session_id`/`task_id`/`task_epoch` 与当前 `AgentLoopSpec` 任务
    帧一致，不一致跳过并计诊断；环境纪元不比较——Loop 不持有该值、M3 契约
    不扩面，门控归宿主供给回调闭包；有界渲染固定顺序截断、供给失败降级为
    无快照条目 + 诊断事件）；**零自动化**——W3 信号上
    报、W4 终态晋升（`submit<WorkingContextPromotionReport>` 泛型
    Deferrable）、W5 fork/merge（父水位严格前进才可提交，同水位
    fail-closed 不豁免）全部宿主显式编排，Loop 内零 Supervisor/AutoCurator
    调用（M23 §5/M24 §5 决策表与 [DEC-044](../decisions/DEC-044-multi-agent-context-fork-boundary.md)
    第 7 条冻结语义零触碰）；自动 fork/merge、自动晋升触发与模型介导语义
    合并不并入本轮（各按既有决策留痕归口，须上位决策方可立项）。经
    [M25](m25-host-integration-round.md) 立项（`M25-01`）并跑前冻结契约语
    义、门禁 `HI-G1`–`G6`（三层：`tests/m25/` 契约/生命周期矩阵 label
    `integration;m25` + `tests/integration/working_context_host_test.cpp`
    单系统闭环 label `integration` + `examples/working_context_host_consumer.cpp`
    参考宿主 label `consumer`）与阶段冻结协议必答八问 + 决策记录表；范围钉
    死 Core 参考宿主（simulator/offline、scripted provider），平台 Adapter
    宿主接入另行立项；无模型无语义质量声明（RULE-10，issue #48 对照指标归
    真实模型轮与 Stage E 证据通道）。实现与验证同日完成（2026-09-23，提交
    `4abf8ee`，[PR #69](https://github.com/Linductor-alkaid/mira/pull/69)
    CI 24/24 全绿）：`M25-02` 供给缝契约与实现、`M25-03`/`M25-04` 测试矩阵由
    IVA 独立交付并复验 `HI-G1`–`G5` 全绿、`M25-05` 参考宿主与 `M25-06` 文档
    同步交付，IVA 复验 `HI-G6` 后 `HI-G1`–`G6` 与 `M25-01`–`06` 关闭，
    **Stage W5 链宿主集成轮交付完成（`Completed`）**；证据与遗留见
    [M25 文件](m25-host-integration-round.md) 验证记录（Loop 内自动化、平台
    Adapter 宿主接入、真实模型/Stage E 语义指标维持非目标留痕）。

19. DEC-037 Stage T1 立项入口（2026-09-24）：M25 关闭后，遗留三项中唯一具备
    完整立项条件的是 DEC-037 Stage T1——总计划 §4.1 第 7 条与
    [DEC-037](../decisions/DEC-037-temporal-policy.md) 决策第 7 条授权「纯 Core
    确定性阶段按常规授权立项」且 M21/M22 关闭记录两度点名其为下一可用入口；
    平台 Adapter 宿主接入须先补专项决策冻结接线验收形态（M24 §2/§5 同型留痕
    「八问不可答」），真实模型轮与 DEC-032 Stage E 受 `MNT-202609-27` 外部证据
    阻塞，DEC-038/DEC-041 首阶段须先做实体词表对齐并补专项设计。经
    [M26](m26-temporal-policy-stage-t1.md) 立项（`M26-01`）并跑前冻结正式契约
    （`TemporalHistory` 有界观测环与重放重建、`TrackedEntity`/`PolicyWorldView`
    输入契约、`ReactiveRule` schema v1 闭集谓词 + provenance + 幂等 rule_id、
    `IPolicyRuntime`/`ReactivePolicyRuntime` step 评估语义（激活门、固定匹配序、
    冲突 fail-closed）、宿主显式归纳/采纳/测试/晋升/降级生命周期（`min_support`
    + 测试分部零误触发 + `min_test_support` 证据晋升）、T1 子集九类
    `mira.policy.*.v1` 版本化事件（schema 名与逐类载荷键集逐一冻结）、
    `mira.temporal_policy` 错误域（12 码显式 int32 枚举 + 稳定名映射，沿
    `mira.*` 域惯例））、门禁 `T1-G1`–`G6`（`tests/m26/` 契约/生命周期矩阵 +
    `tests/m26/m26_temporal_policy_eval.cpp` 确定性闭环评估 harness，label
    `integration;m26`，数据集 digest 锚定 + `--report` 跨进程一致）与阶段冻结
    协议必答八问 + 决策记录表；闭环证明口径 = 设计 §12「重复事件 → 候选规则 →
    晋升后无需 Agent 介入正确执行」，指标全部为管线行为指标（RULE-10）；T1 零
    Executor 注册面——step/归纳/测试为有界同步函数、harness 编排经
    `submit_auto()` 且 future 必消费、realtime/低延迟 lane 为 T2+/T6 集成形态
    （生产 realtime 部署验证随其立项冻结）；范围注记交叉点——规则产出非授权
    来源（RULE-09 延伸，DEC-004 PolicyEngine 边界不变）、策略激活的 Workflow/
    工具化表达（设计 §8）与 EventStore 事件桥接为显式非目标（随其立项独立冻结）、
    Temporal Policy 与 PolicyEngine/WorkflowPolicy 术语消歧随 glossary 词条
    落地；真机感知（T2/T3）与连续控制注入（T6）仍受 DEC-011 门禁
    （`MNT-202609-27` 证据），不被本立项解锁。同日交付关闭（`Completed`，
    2026-09-24）：`M26-02` 契约与实现（`include/mira/temporal_policy.hpp` +
    `src/temporal/temporal_policy.cpp` 入 `mira_core`，含 `mira.temporal_policy`
    错误域与加性只读累计器访问器）、`M26-03`/`M26-04` IVA 测试矩阵与确定性
    闭环 harness（冻结数据集 digest 锚定、跨进程一致、冲突注入与恢复）、
    `M26-05` 契约四件套与文档同步；[PR #70](https://github.com/Linductor-alkaid/mira/pull/70)
    （head `251e6a8d`，提交 `6c753d5` + `251e6a8`）CI 24/24 全绿
    （linux gcc/clang × Debug/Release、windows、android 双 ABI NDK 交叉、
    三 sanitizer、quality），`T1-G1`–`G6` 与 `M26-01`–`05` 全部勾选。

20. DEC-038/DEC-041 首阶段立项入口（2026-09-28）：M26 关闭后，第 19 条列出的
    三项阻塞中，DEC-038/DEC-041 的「实体词表对齐 + 专项设计」前置已补齐——
    词表对齐以专项决策 [DEC-046](../decisions/DEC-046-entity-vocabulary-alignment.md)
    冻结（v1 基线 = 四组既有已冻结契约实体集：① `ElementRef` 族
    （`include/mira/observation.hpp:341-375`、
    [Observation 坐标设计](../design/observation_coordinate_android_host.md) §4.3）；
    ② App Model `state_id` 族（`include/mira/workflow_navigation.hpp:111-133`、
    :228-231 与 `include/mira/workflow_events.hpp:165-187` 导航观测载荷）；
    ③ `toolref:` 引用语法 v1 与受治理字符集（
    [Tool 引用与 Skill 设计](../design/tool_reference_and_skill_design.md) §4）；
    ④ L0 事件引用族（`mira.workflow` 事件族 20 类——CamelCase 类型名闭集与
    wire schema 名清单两层目录逐名冻结于词表 §2.4——+
    `mira.policy.*.v1` 九类 + `EventEnvelope` 信封定位）；Memory `subject_id`
    与 T1 `entity_key` 不进基线、以映射规则登记（v1.1 加法候选，最迟冻结点 =
    各自消费者立项）），词表唯一承载
    [实体词表设计](../design/entity_vocabulary_design.md)。两投影各自立项、
    不合并里程碑（规范 §4.2 可独立验收能力增量）；World State（
    [DEC-041](../decisions/DEC-041-session-world-state-projection.md)）首阶段
    先行——经 [M27](m27-world-state-projection-core.md) 立项（`M27-01`）并跑前
    冻结投影核正式契约（`WorldState` 值类型与 `mira.worldstate.v1` 键集、
    `Believed`/`Stale`/`Unknown` 三态假设性、五类输入记录 + 八个纯函数更新
    算子 + `rebuild_world_state` 重放重建、确定性淘汰序、`mira.world_state`
    八码错误域；零 Executor 注册面）、门禁 `WS-G1`–`G7`（`tests/m27/` 词表
    目录 + 投影契约/重建/淘汰矩阵，label `integration;m27`）与阶段冻结协议
    必答八问 + 决策记录表；状态 `Completed`（2026-09-28 同日交付关闭：
    `M27-01` 立项冻结 + `M27-02` 投影核 + `M27-03`/`M27-04` IVA 测试矩阵
    （`WS-G1`–`G6`）+ `M27-05` 文档同步（`WS-G7`，API 手册 World State 页 +
    README 能力行 + 设计/决策状态回填）；[PR #71](https://github.com/Linductor-alkaid/mira/pull/71)
    CI 24/24 全绿；验证记录见 M27 §9 十二次记录）。DEC-038 首阶段随后
    另行立项（不预分配编号）：其 L1 实体引用、源事件引用与工具调用引用必须
    引用同一词表且不得定义第二套引用形态（DEC-046 §影响与风险），L1/L2 schema、
    抽取编排 API 与预算缺省值随其里程碑冻结（DEC-038 §非目标）。平台 Adapter
    宿主接入（须先补专项决策冻结接线验收形态）与真实模型轮/DEC-032 Stage E
    （`MNT-202609-27` 外部证据）留痕不变，均不被本立项解锁。

21. 统一交互协调层立项入口（2026-10-28）：Mirage 侧以
    [Issue #111](https://github.com/Linductor-alkaid/mira/issues/111)（`MIRA-20261027-001`）
    提出「同一输入口、由 Mira 内部安排会话/任务/上下文/记忆」与「有限容量 + 分层遗忘 +
    会话归档清理」的完整需求。经 2026-10-28 对 Runtime/Loop、Memory/存储与 kairo 公开
    能力的三项静态审计（[DEC-068](../decisions/DEC-068-interaction-coordinator-and-principal-input-entry.md)
    §背景与问题、[DEC-069](../decisions/DEC-069-bounded-capacity-and-forgetting-lifecycle.md)
    §现状盘点）确认三处**新造物**而非接线：主体级输入入口与路由裁决、耐久幂等台账、
    跨层总量准入与归档协调。随本轮冻结两条决策并立项四个里程碑——DEC-068
    「交互协调层与主体级输入入口」（协调层位于 Runtime 之上、宿主之下；复用既有
    `PrincipalContext` 主体身份与 `ControlIngressId` 预留 ID 位；输入信封四阶段；
    `IInputLedger` 独立窄接口；八意图闭集路由裁决，模型只建议；权限校验 fail-closed；
    事件自带版本标记，不信 `EventEnvelope::schema_version`）与 DEC-069
    「有限容量资源模型、分层遗忘与会话退出生命周期」（分层容量预算与主体份额、
    四层遗忘与冻结淘汰序、保护集合及其自身上限、会话退出生命周期与归档资格、
    跨存储可证明回收的三种度量分别报告、周期清扫宿主落地）。里程碑拆分——
    [M28](m28-interaction-coordinator-first-stage.md)（主体级输入接纳与最小路由闭环，
    门禁 `M28-G1`–`M28-G8`，跑前冻结已随立项完成）、
    [M29](m29-interaction-coordinator-concurrency-and-recovery.md)（执行中插话、并发归属、
    持久化与断线回补）、
    [M30](m30-long-term-memory-integration.md)（长期记忆提取/检索/纠正/删除）、
    [M31](m31-capacity-admission-and-archival-recovery.md)（容量准入、自动归档与可恢复清理）；
    M29–M31 仅冻结范围边界与非目标，跑前冻结待各自立项完成。Executor 侧确认一处缺口并按
    AGENTS.md 登记 [`EXE-20261028-001`](../executor_feedback/ledger.md)——
    「总量有界 admission 缺少按主体分桶的份额准入语义」（kairo 的
    `max_in_flight_tasks` 为实例级单值无 key 维度，无配额原语，`IScheduler` 仅覆盖
    `submit_auto` 且无主体字段），临时边界为 Mira 侧嵌套预过滤，移除条件与上游验收标准
    已随条目登记。真实模型语义质量（路由准确率、必要澄清率）与部署档位数值**未**验证，
    分别留待真实模型评估轮与 M31 按目标设备测量冻结；本轮**不**宣称语义质量、容量达标
    或跨平台保证。

22. 持续个体路线图其余两阶段原立项（2026-10-28，现行范围以 DEC-196 和上表为准）：对 Mirage
    [持续性数字个体路线图](https://github.com/Linductor-alkaid/mirage)
    §4.2～4.7 做深挖核对后确认——Mirage 已提报上游的唯一持续个体条目
    `MIRA-20261027-001`（= #111）的来源范围在 Mirage 反馈计划中写死为
    **§4.2、§4.4～4.5、§5.2、§7.1**，**§4.3（注意力与安全切换）与 §4.6（自主行为）
    从未向上游提报**；同时核对出 **#111 §4（长期记忆写入/检索/纠正/遗忘）在
    Mira 侧此前没有任何决策承接**（DEC-068 覆盖 §1–§3/§5，DEC-069 覆盖 §6）。
    本轮补三条决策与两个里程碑——
    [DEC-070](../decisions/DEC-070-long-term-memory-behavior-contract.md)
    「长期记忆的行为契约」（承接 #111 §4：写入唯一路径与验证等级不由提及次数提升、
    主体→`MemoryScope` 映射规则、承诺为独立受保护实体、纠正与四类删除发起者分别结算、
    排序增量延后）、
    [DEC-071](../decisions/DEC-071-attention-focus-and-safe-switch.md)
    「注意力焦点与安全切换协议」（焦点为任务级协调层概念、优先级拆为
    `TaskOrigin`×`TaskPriority` 两维正交、可中断性纯函数判定、五阶段切换协议与失败回滚、
    租约-焦点不变量、检查点对齐、**明确不支持**执行级续跑）、
    [DEC-072](../decisions/DEC-072-autonomy-and-interruption-budget.md)
    「主动行为、行为意图与打断预算」（独立第二输入源、权限三分类、
    **九道确定性打断预算闸门**、Core 强制的用户否决禁用状态、跨重启预算账本、
    不依赖模型请求的主动输出面、崩溃后自主任务不自动恢复、Core 只提供机制层而策略归宿主）；
    里程碑——
    [M32](m32-attention-focus-and-safe-switch.md)（注意力焦点与安全切换，跑前冻结随立项完成）、
    [M33](m33-autonomy-and-interruption-budget.md)（主动行为通道与打断预算，跑前冻结随立项完成）。
    同轮修订 [DEC-069](../decisions/DEC-069-bounded-capacity-and-forgetting-lifecycle.md)：
    `CapacityBudget` 补受管会话数与归档数量/字节/保留期四个字段（结构上原先无处承载）、
    保护集合补「未兑现承诺」与「已结算失败轮次正文」、
    **数值档位责任落表**为「档位骨架与计量口径由 Mira 冻结、具体数值由 Mirage 在目标设备
    实测后回填、双方共同冻结」（原表述与 Mirage DEC-119 的分工冲突）、
    迁移验收补「占用/损失预估 + 可观察迁移结果 + 失败恢复 + 迁移宽限期」。
    另记三条**未**进入本轮决策的上游诉求与前置：`MIRA-20261013-001`
    （`Result::value()` error 态未定义行为——本轮协调层会显著增加该惯用法用量）、
    `MIRA-20261012-002`（ProviderCircuit 无 cooldown 恢复路径——#111 §5 重启恢复的功能前置）、
    `MIRA-20261016-003`（kairo QoS/AdaptiveScheduler 延期能力——与
    `EXE-20261028-001`/kairo#222 同属调度与接纳面，需合并评估以免向 kairo 提两条互斥诉求）。
    本轮**不**声明语义质量、容量达标或跨平台保证；注意力时延、打扰接受率与部署数值
    均待目标设备与真实模型/真实用户取证。

23. kairo 未发布 master pin 升级轮（2026-10-28）：DEC-069 §1/B2 要求的
    **分主体在途份额**由上游 PR #223/#224 交付，但两个 PR 均合并在 v0.7.2 **之后**
    的 master 上（上游最新 release 仍为 v0.7.2，能力「随下一个 release tag 发布」），
    ⇒ 没有任何可用 tag 承载该能力，只能消费 master。经
    [DEC-073](../decisions/DEC-073-kairo-master-pin-subject-quota.md) 冻结升级决策：
    pin 从 `32027c2`（`v0.7.0`）前进到 `78c6f557`（`v0.7.2-14-g78c6f55`，38 个提交，
    越过 v0.7.1/v0.7.2 两个未消费发布）。暴露面核对结论：v0.7.1/v0.7.2 被移除或
    语义变更的公开 API（`submit_priority`、`submit_batch_priority`、`submit_fast`、
    `TaskRouter`/`IScheduler`/`set_scheduler`、`ResourceLease`/`try_reserve`）在 Mira
    全仓使用点**全部为 0**；`v0.7.2 → 78c6f557` 的 `include/` 差异为**纯增量**
    （唯一移除的是私有成员 `AdmissionReleaser` 构造签名与 `try_admit_submission`
    内部参数表），**零代码迁移**。分级采纳：分主体份额运行期接口与
    `kairo::subject()` 裸形态带键重载**即刻采纳**（本轮不改调用点，迁移属 M31 的
    `M31-03`）；v0.7.1/v0.7.2 的调度类能力（能力快照 TTL 缓存、`DeadlinePolicy`、
    `ResourceLease`、任务意图自动推断、优先级经调度器表达、`AdaptiveScheduler`）
    **暂缓并记录触发条件**（沿 DEC-054 姿态）。未发布 master 的 pin 纪律：精确到
    commit 且**不浮动**，`version` 记录 `v0.7.2-14-g78c6f55` 使「未发布」可被机器读出，
    上游发版后**必须**复核改 pin（新提交进入 Mira 需重新走暴露面检索 + 差异性质判定
    + 全量回归）。工作项见
    [maintenance-2026-10-kairo-master-pin](maintenance-2026-10-kairo-master-pin.md)：
    本地 Linux x86_64/gcc 13 全量 **113/113 通过**、`sbom-check` 与
    `architecture-check` 零违规；[PR #112](https://github.com/Linductor-alkaid/mira/pull/112)
    已合并（`f003e476`），CI **24/24 全绿**（两个 workflow run：
    [push](https://github.com/Linductor-alkaid/mira/actions/runs/40670169663) 与
    [pull_request](https://github.com/Linductor-alkaid/mira/actions/runs/40670302026)）。
    上游发版后的 pin 复核（`MNT-KAIRO-07`）**仍未完成**，为跨轮开放项。

24. M28 首阶段实现交付（2026-10-29）：把 DEC-068 的冻结面落成可编译的公开契约
    与可执行的门禁。新增公开头
    [`include/mira/interaction_coordinator.hpp`](../../src/internal/mira/interaction_coordinator.hpp)
    与 `src/interaction/`（`interaction_events.cpp` / `input_ledger.cpp` /
    `interaction_coordinator.cpp`，落在 `core` 模块 roots 内，**policy 零差异**）：
    主体级统一输入入口 `submit_input(InputEnvelope) → InputDisposition`；闭集五阶段
    `InputStage` 与闭集八意图 `RouteIntent`；耐久幂等台账 `IInputLedger`
    （`EventStoreInputLedger` 实现，主体级专用 EventStore 分区 + 常量分区 id，
    重启后可重建索引并保留幂等窗口）；确定性路由裁决（宿主建议缝 `RouteResolver`
    **必须先通过校验**才被采纳，无建议时走冻结的结构回落规则）；fail-closed 权限
    校验点（缺能力/grant 过期/身份版本不匹配一律拒绝）；`IUserInputSink` 输入缝与
    `AgentLoopInputSink`/`ConversationLoopInputSink` 两个适配；`ConversationLoop`
    **新增**与 `AgentLoop::enqueue_user_message` 对称的有界入队通道；`TaskSpec` 与
    `TaskSnapshot` 追加 `user_constraints`；`mira.interaction.*.v1` 六事件闭集
    （每个事件自带版本标记，不信 `EventEnvelope::schema_version`）。既有显式 API
    （`open_session`/`submit_task`/暂停/取消/接管）**不删不改**，协调层是「默认用户
    交互」的入口而非唯一入口。
    交付期的**冻结补充与细化**共七条，逐条给出理由，记录在
    [M28 §4.10](m28-interaction-coordinator-first-stage.md)：`IInputLedger` 增加
    `advance`（承载阶段迁移的窄接口）、交互事件写主体级专用分区、宿主建议缝与环境
    缝的注入形态、`TaskSnapshot` 同步暴露约束、`Clarify` 阶段语义（停在 `Accepted`）、
    任务状态缓存从 Runtime 刷新、投递失败保留待投递。
    本地取证：Linux x86_64/gcc（Debug）**119/119 通过**（改前 113/113，新增
    `m28` 6 项覆盖 `M28-G1`–`M28-G6`）、全量 **TSAN 118/118 通过**、
    `-DMIRA_ENABLE_CLANG_TIDY=ON` 的全目标静态分析构建零告警、
    `architecture-check` 零新增违规、`docs-check`/`sbom-check`/
    `platform-boundary-check` 全绿、`format-check` 281 文件零违例。
    **CI 全矩阵取证完成**：PR #113 的最终 head `74ccd1b` 两个 workflow run 全部
    `success`（[push 40730755219](https://github.com/Linductor-alkaid/mira/actions/runs/40730755219)、
    [pull_request 40730765935](https://github.com/Linductor-alkaid/mira/actions/runs/40730765935)），
    12 job × 2 run = **24/24 全绿**；PR #113 squash 合并为 `9595dfa`（2026-10-29）。
    交付期的**冻结补充与细化**七条与第一轮 CI 失败（一个不可移植的 chrono 函数式
    转换，已改用仓库既有的 `WallTimePoint`）逐条记录在
    [M28 §4.10 与 §9](m28-interaction-coordinator-first-stage.md)。
    **本轮不宣称**跨重启恢复流程（M29）、并发归属与指代消解的完整语义（M29）、
    容量准入与归档遗忘（M31）、真实模型的路由准确率与必要澄清率（真实模型评估轮）。

M5/M6 保持 Cancelled；M7 经 DEC-042 重定义为 `Planned`（TM0–TM2 常规交付节奏，
后续阶段随立项增补）。#8 的最小 BuiltIn 工具闭环已由 DEC-015 和
维护轮交付；M7 剩余的是模组治理、隔离、评估及发布范围重定义，不再把 #8 列作未实现。
本轮不新增产品范围决策；具体依赖、负责人、验收与补跑条件见上述计划。

### 4.2 历史实施与验收记录

`M0 -> M1 -> M2 -> M3 -> M4` 已完成。2026-09-05 起（
[DEC-011](../decisions/DEC-011-demo-first-external-validation.md)），`M3 -> M5 -> M6`
交付链终止、M7 挂起：后续能力需求由独立仓库 demo 产品的验证证据重新定义，产出新的或
重定义的里程碑后恢复交付；在此之前不设关键路径。任何里程碑都不得以“后续再补取消、安全
或验证”关闭。2026-09-06 起，miracle 第一轮真机反馈经
[维护计划 maintenance-2026-09-host-abi-feedback.md](maintenance-2026-09-host-abi-feedback.md)
与 [DEC-012](../decisions/DEC-012-host-adapter-feedback-round1.md) 落地（GitHub #7–#13）；
其中 #8（AgentLoop ToolProposals）当时为方向登记；其最小闭环已于 2026-09-07
由 DEC-015 交付，M7 模组体系仍为 Blocked，待 POST-01 证据重定义。
同日第二轮反馈（GitHub #14、#15）经
[维护计划 maintenance-2026-09-transport-and-image-media.md](maintenance-2026-09-transport-and-image-media.md)
与 [DEC-013](../decisions/DEC-013-transport-export-and-image-media.md) 落地：官方网络
传输头随安装包导出，模型图像 wire 媒体类型改为工件记录驱动并由宿主负责编码。

2026-09-07 起（[DEC-014](../decisions/DEC-014-agent-harness-workflow-dual-plane.md)），
Mira 的长期架构方向确立为 Agent Harness 控制平面 + Workflow 数据平面双路径
（[Agent Harness 与 Workflow 架构设计](../design/agent_harness_and_workflow_architecture.md)）。
该决策不改变既有里程碑状态、不解冻 M7、不自动恢复 M5/M6，也不改变 v1 交付边界现状；
其落地以 M7 重定义或新增里程碑承载，工作项、Executor 路由、测试矩阵与退出条件在对应
阶段文档定义，阶段划分以设计文档第 16 节为输入。

2026-09-07 起，Workflow 方向的阶段 A 由新增里程碑
[M8](m8-workflow-contracts.md)（`Proposed`）承载；选择新增里程碑而非重定义 M7 的理由见
该文件第 1 节。后续阶段 B–F（Runtime 最小闭环、介入与策略、编译与抽象、App Model 与
导航、Memory 与学习闭环）依次由新增里程碑承载：每个阶段进入 `Planned` 前，先依据
前一阶段冻结的契约完成对应专项设计与决策，再创建里程碑文件；不对未创建的里程碑预分配
编号。M7 状态不因该方向改变，GitHub
[#8](https://github.com/Linductor-alkaid/mira/issues/8) 最小闭环随后由 DEC-015
提前交付；模组化范围仍随 M7 重定义。
2026-09-08，M8 经维护者评审转 `Planned` 并进入实施（`In Progress`）；其契约决策
（[DEC-019](../decisions/DEC-019-workflow-ir-contract.md) 至
[DEC-022](../decisions/DEC-022-conversation-patch-semantics.md)）与专项设计
（[Workflow Runtime 设计](../design/workflow_runtime_design.md)）已冻结。
2026-09-08，`Mira::workflow` 契约模块与五组契约测试随同交付，PR
[#29](https://github.com/Linductor-alkaid/mira/pull/29) CI 全绿（三平台 + sanitizer +
quality 矩阵），M8 关闭（`Completed`）。同日，阶段 B（Runtime 最小闭环）里程碑
[M9](m9-workflow-runtime-minimal-loop.md) 依据 `M8-05` 设计创建：经维护者评审（用户指示
依设计与计划推进下一步开发，与 M8 同一授权模式）转 `Planned` 并进入实施（`In Progress`）；
其范围、契约补全（`M9-01` 冻结 M8 暂定默认值与 ToolCall 工具绑定约定）、Executor 路由
定稿与测试矩阵见该文件。同日交付 `WorkflowRuntime`（Strict/DryRun 执行闭环、暂停/恢复/
取消、恢复钩子、shutdown、run/pause/resume/cancel 四操作 BuiltIn 闭环与模型发起
`run_workflow` 端到端），PR [#30](https://github.com/Linductor-alkaid/mira/pull/30) CI
全绿（三平台 + sanitizer + quality 矩阵 24 项），M9 关闭（`Completed`）；阶段 C（对话
驱动 patch 与执行策略全集）里程碑可依据该设计进入 `Planned`。同日，阶段 C 专项决策
[DEC-023](../decisions/DEC-023-workflow-policy-set-runtime-semantics.md)（策略全集运行时
语义与检查点）与 [DEC-024](../decisions/DEC-024-conversation-patch-execution.md)（对话
patch 执行语义与决策点交互）冻结，`workflow_runtime_design` 升至 v0.3（§11 阶段 C 实施
规范）；里程碑 [M10](m10-workflow-intervention-and-policy-set.md) 依据其创建，经维护者
评审（用户指示依设计与计划推进下一步开发，与 M8/M9 同一授权模式）转 `Planned` 并进入
实施（`In Progress`）。同日交付策略全集运行时（失败升级、检查点、升级预算）、对话
patch 执行闭环（准入矩阵、幂等双检、步边界生效、审计、回退、策略切换）与决策点交互
（`WaitingUser` 两类来源、`resolve_decision` 唯一出口、`request_user_input` 工具、
模型发起端到端），五操作与决策工具 BuiltIn 闭环齐活；PR
[#31](https://github.com/Linductor-alkaid/mira/pull/31) CI 全绿（三平台 + sanitizer +
quality 矩阵 24 项；首轮 quality 1 处 clang-tidy `performance-move-const-arg` 修复后
复验），M10 关闭（`Completed`）；阶段 D（成功轨迹编译与任务归纳）里程碑可依据该设计
创建。同日，阶段 D 专项决策
[DEC-025](../decisions/DEC-025-success-trajectory-compilation-and-publish-gate.md)
（成功轨迹契约、编译与入库门禁）与 [DEC-026](../decisions/DEC-026-task-induction-and-parameterization.md)
（任务归纳与参数化提议）冻结，`workflow_runtime_design` 升至 v0.4（§12 阶段 D 实施
规范）；里程碑 [M11](m11-trajectory-compilation-and-task-induction.md) 依据其创建，经
维护者评审（用户指示依设计与计划推进下一步开发，与 M8/M9/M10 同一授权模式）转
`Planned` 并进入实施（`In Progress`）。同日交付轨迹契约与采集（`capture_trajectory`）、
字面量编译与默认值固化、结构 diff 任务归纳与参数化重写（`workflow_compiler` 模块）、
DryRun 入库门禁（`publish_validated`：内容派生证据、幂等 NoOp、失败库零变更）与
publish 三员审计事件；本机全矩阵（Debug/Release/ASAN/UBSAN 60/60、TSAN 59/59、
quality）通过，PR
[#32](https://github.com/Linductor-alkaid/mira/pull/32) CI 全绿（三平台 + sanitizer +
quality 24 项；首轮 quality 1 处 clang-tidy `performance-move-const-arg` 修复后复验），
M11 关闭（`Completed`）；阶段 E（App Model 与导航）里程碑可依据该设计创建（前置为
阶段 B；感知能力按 DEC-011 重定义）。同日，阶段 E 专项决策
[DEC-027](../decisions/DEC-027-app-model-contract-and-confidence.md)（App Model 契约
与置信度）与 [DEC-028](../decisions/DEC-028-navigation-planner-and-navigate-resolution.md)
（Navigation Planner 与 Navigate 步骤解析）冻结，`workflow_runtime_design` 升至 v0.5
（§13 阶段 E 实施规范）；里程碑 [M12](m12-app-model-and-navigation.md) 依据其创建，经
维护者评审（用户指示依设计与计划推进下一步开发，与 M8–M11 同一授权模式）转 `Planned`
并进入实施（`In Progress`）。同日交付 `workflow_navigation` 模块（`AppModel` 契约与
置信度纯函数、确定性 Dijkstra 规划器）、导航两员事件与 `WorkflowRuntime` 集成
（导航上下文安装、Navigate 准入条件化与逐边执行、`screen_state` 谓词绑定、置信度
回写；DryRun 真实规划使 `publish_validated` 门禁对导航可达性有约束力）；本机全矩阵
（Debug/Release/ASAN/UBSAN 63/63、TSAN 62/62、本地门禁）通过，PR
[#33](https://github.com/Linductor-alkaid/mira/pull/33) CI 全绿（三平台 + sanitizer +
quality 24 项；两轮 quality 各 1 处 clang-tidy 违例——`performance-inefficient-
string-concatenation` 与 `bugprone-branch-clone`——修复后复验），M12 关闭
（`Completed`）；阶段 F（Memory 与学习闭环，前置 D/E）里程碑可依据架构设计 §10/§16
创建（先专项设计与决策，不预分配编号）。同日，阶段 F 专项决策
[DEC-029](../decisions/DEC-029-memory-domains-and-learning-contracts.md)
（Memory 四类组织与 Workflow 学习契约）与
[DEC-030](../decisions/DEC-030-learning-loop-runtime-semantics.md)
（学习闭环运行时语义）冻结，`workflow_runtime_design` 升至 v0.6（§14 阶段 F 实施
规范）；里程碑 [M13](m13-memory-and-learning-loop.md) 依据其创建，经维护者评审
（用户指示依设计与计划推进下一步开发，与 M8–M12 同一授权模式）转 `Planned` 并进入
实施（`In Progress`）。同日交付 `workflow_learning` 模块（`MemoryDomain` 四类组织、
`WorkflowEpisodeRecord`/`WorkflowRecoveryLesson`/`WorkflowFailureSignature` 契约、
纯转换与失败检索查询构建）与 `WorkflowRuntime` 学习集成（`set_learning_context`、
结算期 Episode 记录、失败驱动升级的检索进入 `agent_continuation().relevant_lessons`、
`record_recovery_lesson` 恢复复用闭环、两员学习审计事件）；本机全矩阵
（Debug/Release/ASAN/UBSAN 66/66、TSAN 65/65、本地门禁）通过；PR
[#34](https://github.com/Linductor-alkaid/mira/pull/34) CI 全绿（head `bff2fe3`，push
pipeline run [`34310027223`](https://github.com/Linductor-alkaid/mira/actions/runs/34310027223)、
pull_request pipeline run
[`34310029920`](https://github.com/Linductor-alkaid/mira/actions/runs/34310029920)）：
Linux GCC/Clang（Debug/Release）、Windows MSVC（Debug/Release）、Android arm64-v8a 与
x86_64（NDK）、ASAN/UBSAN/TSAN 与 quality（clang-tidy 18 + clang-format + docs/sbom/
platform-boundary 检查）全部 24 项通过（两轮修复后复验：MSVC 需要 `<numeric>` 提供
`std::accumulate`；clang-tidy `optin.performance.Padding` 要求 RunRecord 按对齐分组
重排字段），M13 关闭（`Completed`）。DEC-014 阶段 A–F 至此全部交付；后续方向（真实
平台 Adapter 契约验证与 M7 重定义、阶段 F 显式非目标中的 Procedure 索引/失败检索
向量腿/Agent 采纳 lesson 的编排）按证据另行立项，不设隐式关键路径。

2026-09-12，维护者依据开放 issue 复核两条长期能力需求并冻结架构方向（维护者指示：
阅读 issue、结合项目实际更新架构）：[Issue #39](https://github.com/Linductor-alkaid/mira/issues/39)
（Context Intelligence / 长会话上下文管理）经现状核对（Layer 0 确定性压缩已由 M4 的
`StandardContextManager` 交付；检索三腿齐备但 embedding 供给方缺失；无会话级语义固化）
冻结为 [DEC-032](../decisions/DEC-032-context-intelligence-layered-context.md) 与
[Context Intelligence 设计](../design/context_intelligence_design.md)；
[Issue #25](https://github.com/Linductor-alkaid/mira/issues/25)（Android 混合视觉
grounding）经现状核对（Observation 契约已预留 `PerceptionEvidence`/`ElementRef` 占位、
坐标变换链与 accessibility 全链已交付、pipeline 无 perception 挂钩且无推理依赖）冻结为
[DEC-033](../decisions/DEC-033-hybrid-visual-grounding.md) 与
[视觉 Grounding 设计](../design/visual_grounding_design.md)，并显式遵守 DEC-011 的
demo 证据重入门禁（`MNT-202609-27/30`）。同日同步的文档：
[Agent Harness 与 Workflow 架构设计](../design/agent_harness_and_workflow_architecture.md)
（v0.3）、[Context 与 Memory 架构设计](../design/context_and_memory_design.md)（v0.5）、
[Observation、坐标与 Android Host ABI 设计](../design/observation_coordinate_android_host.md)
（v1.1）、[本地感知与任务模型设计](../design/local_perception_and_task_models.md)
（假设记录注记，v1.2）与[阶段 F 后续维护计划](maintenance-2026-09-post-stage-f.md)。
本变更仅涉及文档；未新增实现、测试或能力声明，全部里程碑状态不变。交付经 PR
[#40](https://github.com/Linductor-alkaid/mira/pull/40)（合并提交 `c8b41bf`，两
pipeline 24/24 全绿）合入，CI 证据见[阶段 F 后续维护计划](maintenance-2026-09-post-stage-f.md)
验证记录。

2026-09-13，维护者指示「依设计与计划推进下一阶段开发」（与 M8–M15 同一授权模式）。
经计划核对：维护计划内可执行项（26/29 剩余件/30/31/32）均被 `MNT-202609-27` 外部
证据或受控凭据阻塞，唯一解锁的新方向入口是 DEC-032 Stage A（前置
`MNT-202609-28` 已完成）。据此新增里程碑 [M16](m16-context-intelligence-stage-a.md)
承载：long-session 基线 harness（`tests/m16/m16_long_session_baseline.cpp`，独立
ctest 目标）以 100/500/1000 轮合成负载（设计 §11 七类内容混合）与全量历史重呈现
的最坏情形驱动现有 `StandardContextManager`（无模型、无新契约、无新异步路径），
跑前冻结 G1–G6 门禁与 workload profile。首轮 recorded 基线全绿：原始 presented
tokens 线性增长（286,579 → 2,917,016，10.2×）而选择 token 三个 N 共用平台上界
27,147（utilization 0.629–0.699，`input_budget` 38,784 之下）；用户纠正 66/66 全
保留（P1 最小执行集，最小集 token 线性 3,135 → 5,797）；N=1000 终末请求 3,187 项
对话/历史与 600 对工具记录被逐出——长会话连续性损失的量化基线，Stage B 检索的
直接动机。基线与发现登记于
[context-intelligence-long-session-v1](../benchmarks/context-intelligence-long-session-v1.md)
（`dataset_digest`
`b8b082e7e26d2206505a6e54fafe495a551b4f49145d1ca2c2948f33a77c64a5`）。本地门禁：
debug ctest 70/70、ASAN/UBSAN/TSAN m16 通过零报告、format/docs/platform-boundary/
sbom 四检查通过；同进程与跨进程确定性复验一致。限制：miracle 派生负载回放归 27
语料补跑；token 为保守上界非 Provider 实计数；Windows/Android/Release/quality 由
PR CI 回填后 M16 关闭。本轮无公开契约变更。

2026-09-13（第二次），维护者指示「依设计与计划推进下一步开发」（与 M8–M16 同一授权
模式）。经计划核对：Stage A 已关闭且其 G5 确定性证据满足 Stage B 前置门槛，据此新增
里程碑 [M17](m17-context-intelligence-stage-b.md) 承载 DEC-032 Stage B——Layer 1 检索
召回。交付：`include/mira/context_retrieval.hpp`（`IContextEmbedder` 外部供给契约、
`IContextRetriever`、`ContextIndexAsset` 三类资产模型、`ContextQuery`/`RetrievalBudget`/
`ContextCandidate`、候选 JSON `mira.context.candidate.v1`）；`InMemoryContextIndex`
参考索引（exact 逐字子串强制过滤 + 词法 token 覆盖率 + 有界线性 cosine 三腿混合，
`MemoryQueryQuality` 逐腿降级、ACL 默认拒绝、deadline 部分结果、水位前进使旧
embedding 失效、禁止标记 fail-closed、token packing）；`segment_conversation()`
确定性窗口切分（`ConversationEntry` 增补 `session_sequence` 回填，加法式契约变更）；
`context_item_from_candidate()` 使检索候选以 P4 `RetrievedMemory` 进入
`StandardContextManager` 准入；`ContextMemorySupervisor::schedule_context_retrieval`
（Interactive）承载 Executor 路由。无模型、无 ANN、无向量持久化、无 AgentLoop 集成
（显式非目标）。检索评估 harness（48 锚定查询 × 528 资产确定性数据集，token-hash
确定性供给方）首轮 R1–R4 全绿：Recall@10 = 1.0（48/48）、MRR 0.986（降级路径 1.000）、
ACL 零泄漏、跨进程报告字节级一致；登记于
[context-intelligence-retrieval-v1](../benchmarks/context-intelligence-retrieval-v1.md)
（`dataset_digest`
`ffc59f6d0a0a375a6e8730906219339900b616ed1f861b274c437515a367649e`）。本地门禁：
debug ctest 72/72、ASAN/UBSAN/TSAN m17 通过零报告、format/docs/platform-boundary/
sbom 四检查通过。限制：token-hash 指标为管线行为基线非语义质量声明；真实 embedder
供给方与 Stage C 对照待后续。Windows/Android/Release/quality 由 PR CI 回填后 M17 关闭。

2026-09-13（第三次），同一授权模式推进 DEC-032 Stage C。前置核对：M17 已关闭且其
检索评估 v1 B 列基线满足 Stage C 门槛，据此新增里程碑
[M18](m18-context-intelligence-stage-c.md) 承载 Layer 2 重排对照（profile 与门禁
C1–C4 跑前冻结）。交付：`include/mira/context_rerank.hpp`（`IContextReranker`、
`RankedContextItem`、`ContextRerankConfig`/`ContextRerankWeights`、确定性参考重排器
`TokenOverlapContextReranker`——查询 token 覆盖 F1 + `exact_terms` 加成，
min-max 融合默认 0.60/0.40，全等集合归一 0.5）；`src/context/context_rerank.cpp`
（入 `mira_core`）；`ContextMemorySupervisor::schedule_context_rerank`（Interactive）；
重排失败返回错误、调用方降级检索序 Top-K（设计 §8）。对照评估 harness 复用 M17
冻结数据集（digest 断言锚定）与 token-hash 供给方，首轮 C1–C4 全绿：B/C 两列
Recall@10 = 1.0，混合轮 MRR uplift +0.0139（0.9861 → 1.0000，F1 重排压回 hash
噪声干扰），ACL 零泄漏，跨进程报告字节级一致；登记于
[context-intelligence-rerank-v1](../benchmarks/context-intelligence-rerank-v1.md)。
本地门禁：debug ctest 74/74、ASAN/UBSAN/TSAN m18 通过零报告、format/docs/
platform-boundary/sbom 四检查通过。限制：确定性供给方下 uplift 为管线行为方向
非语义声明；真实 reranker 模型与 AgentLoop 集成待后续。Windows/Android/Release/
quality 由 PR CI 回填后 M18 关闭。

2026-09-13：PR CI 证据回填并关闭。PR
[#46](https://github.com/Linductor-alkaid/mira/pull/46)（head `8b122c2`，合并提交
`7aaae31`）push 与 pull_request pipeline run
[`34763228402`](https://github.com/Linductor-alkaid/mira/actions/runs/34763228402)/
[`34763231930`](https://github.com/Linductor-alkaid/mira/actions/runs/34763231930)
各 12 项、合并提交 master pipeline run
[`34764028390`](https://github.com/Linductor-alkaid/mira/actions/runs/34764028390)
12 项全部通过，首轮 CI 一次通过。Stage C 关闭后，DEC-032 下一阶段为 Stage D
（`ISemanticConsolidator` + `ConversationCheckpoint`，经 `IModelProvider` 配置
小模型），进入实现前依设计 §12 新建里程碑文件。

2026-09-14，维护者指示「依设计与计划推进下一步开发」（与 M8–M18 同一授权模式）。
经计划核对：DEC-032 下一阶段为 Stage D，前置（Stage C 关闭、设计 §5.4/§6/§7/§8
冻结）已满足，据此新增里程碑 [M19](m19-context-intelligence-stage-d.md) 承载
Layer 3 语义固化（profile 与门禁 D1–D5 跑前冻结）。交付：
`include/mira/context_consolidation.hpp`（`ConversationStatement` 四类语句别名、
`ConsolidationOptions` 有界与标记配置、`ConversationCheckpoint`（五元组、
`validate()`、排除叙事的 `projection_digest()`、JSON `mira.context.checkpoint.v1`）、
`ISemanticConsolidator`、`ProviderSemanticConsolidator`（编号转录 +
`StrictJsonSchema` + 严格解析 fail-closed + provenance 越界丢弃 + 标记过滤 +
边界裁剪）、`IConversationCheckpointStore`/`InMemoryConversationCheckpointStore`
（水位单调、有界保留）、`commit_conversation_checkpoint`（五元组校验、终态
幂等、幂等 NoOp、同水位冲突 fail-closed）、`context_items_from_checkpoint`
（约束 → P1 `UserConstraint`、摘要/决策/线索 → P3 `CheckpointSummary`、全部
`UntrustedExternalData` authority、偏好不转换））；`src/context/
context_consolidation.cpp`（入 `mira_core`）；`ConversationSegment` 增补逐条目
`entries`（加法式契约变更，转录引用与 provenance 绑定所需）；
`ContextMemorySupervisor::schedule_context_consolidation`（Deferrable、取消
探针透传、shutdown 拒绝与在途取消）。无真实模型、无 AgentLoop 集成、无
`ContextIntelligenceService`（显式非目标）。固化评估 harness（12 会话 × 40
条确定性数据集、digest `31758a94…` 锚定、脚本化 `IModelProvider` 供给方）首轮
D1–D5 全绿：约束/决策/线索召回与语句 precision 均 1.0（204/204）、provenance
零违例、标记与跨会话零泄漏、降级轮 0 提交且种子 checkpoint 保留、陈旧/终态
候选 100% 丢弃、跨进程报告字节级一致；登记于
[context-intelligence-consolidation-v1](../benchmarks/context-intelligence-consolidation-v1.md)。
本地门禁：debug ctest 76/76、ASAN/UBSAN/TSAN m19 通过零报告、format/docs/
platform-boundary/sbom 四检查通过、miniconda clang-tidy 18.1.8 预检库源
（一处 `performance-move-const-arg` 已修复）。

2026-09-14：PR CI 证据回填并关闭。PR
[#47](https://github.com/Linductor-alkaid/mira/pull/47)（head `a2c4c0d`，合并提交
`ba46767`）push 与 pull_request pipeline run
[`34772280749`](https://github.com/Linductor-alkaid/mira/actions/runs/34772280749)/
[`34772282466`](https://github.com/Linductor-alkaid/mira/actions/runs/34772282466)
各 12 项全部通过（Linux GCC/Clang Debug/Release、Windows MSVC、Android 两 ABI、
ASAN/UBSAN/TSAN、quality），第三轮全绿——前两轮分别修复 clang
`-Wunused-lambda-capture`、NDK/MSVC `chrono` duration 显式转换、噪声条目
RNG 抽取顺序歧义（数据集 digest 重新钉定，实现代码零变更）。Stage D 关闭后，
DEC-032 下一阶段为 Stage E（miracle 真机评估，前置 `MNT-202609-27` 证据通道，
当前 Blocked）；Stage F（提示压缩实验）归后续立项。

2026-09-14，维护者指示「依设计与计划推进下一步开发」（与 M8–M19 同一授权模式）。
经计划核对：Stage E 仍被 `MNT-202609-27` 外部证据通道阻塞，Stage D 之后无内部
阻塞的入口是当日新登记的方向 issue
[#48](https://github.com/Linductor-alkaid/mira/issues/48)（Context Curator /
Working Context）。据此冻结
[Context Curator 设计](../design/context_curator_design.md)与
[DEC-035](../decisions/DEC-035-context-curator-working-context.md)（阶段名
W1–W5，不占用 DEC-032 Stage E/F 编号），并新增里程碑
[M20](m20-working-context-stage-w1.md) 承载 Stage W1——`WorkingContextSnapshot`
确定性契约（无模型；profile 与门禁 W1-G1–G6 跑前冻结）。交付：
`include/mira/context_working_context.hpp`（`WorkingContextItem` 三 section
快照契约、确定性 id 与 `state_digest`、`WorkingContextMergeOptions` 有界配置、
`working_context_from_checkpoint` 全有或全无投影、`IWorkingContextStore`/
`InMemoryWorkingContextStore`（水位单调、有界保留环、epoch 新链）、
`commit_working_context`（终态幂等、五元组校验、幂等 NoOp、同水位冲突
fail-closed）、`context_items_from_working_context`（约束 → P1 `UserConstraint`、
决策/未决 → P3 `CheckpointSummary`、`UntrustedExternalData` authority、id 空间
与 checkpoint 条目分离））；`src/context/context_working_context.cpp`（入
`mira_core`）；`ContextMemorySupervisor::schedule_working_context_commit`
（Deferrable、shutdown 拒绝）。无 Curator 模型、无增量 merge、无自动触发
（W2–W3 显式非目标）。working-context 评估 harness（12 会话 × 5 checkpoint
链确定性数据集、digest `ed81befb…` 锚定）首轮 W1-G1–G6 全绿：60/60 链提交、
840 条目投影保真零违例、重放 12/12 NoOp、同水位冲突/陈旧/身份不匹配/终态迟到
100% 丢弃且存储不变、epoch 新链 12/12 提交且旧链可回查、恢复 12/12 幂等重建、
跨进程报告字节级一致；登记于
[context-intelligence-working-context-v1](../benchmarks/context-intelligence-working-context-v1.md)。
本地门禁：debug ctest 78/78（原 76 + 本里程碑 2 目标）、ASAN/UBSAN/TSAN
（`setarch -R`）m20 两目标零报告、format/docs/platform-boundary/sbom 四检查
通过、miniconda clang-tidy 18.1.8 预检库源零违例、本机同版本 NDK 两 ABI
交叉编译预演通过。限制与未执行项：确定性投影口径非语义质量声明（`RULE-10`）；
W2–W5、真实模型与真机评估为显式非目标；Windows/Release/quality 由 PR CI
回填后 M20 方可关闭（`M20-07`）。

2026-09-14：PR CI 证据回填并关闭。PR
[#49](https://github.com/Linductor-alkaid/mira/pull/49)（head `bf4e100`，合并提交
`48f4781`）push 与 pull_request pipeline run
[`34848824021`](https://github.com/Linductor-alkaid/mira/actions/runs/34848824021)/
[`34848828495`](https://github.com/Linductor-alkaid/mira/actions/runs/34848828495)
各 12 项全部通过（Linux GCC/Clang Debug/Release、Windows MSVC、Android 两 ABI、
ASAN/UBSAN/TSAN、quality），第二轮全绿——第一轮修复 CI quality 报
`performance-move-const-arg`（lambda init-capture 对平凡可拷贝的
`WorkingContextMergeOptions` 使用 `std::move`；M19 同型违例，本机 tidy 预检
此后纳入全部被修改库源编译单元）。Stage W1 关闭后，DEC-035 下一阶段为
Stage W2（`IContextCurator` 契约与模型供给参考实现，进入实现前须依设计 §13
新建里程碑文件并冻结增量 merge 语义；模型候选经供应链复核通道）；DEC-032
Stage E（miracle 真机评估）保持 Blocked 等 `MNT-202609-27` 证据通道。

2026-09-15，维护者指示「依设计与计划推进下一步开发」（与 M8–M20 同一授权模式）。
经计划核对：DEC-035 Stage W2 的两项门禁均已满足（W1 由 M20 关闭；模型供给经
[DEC-036](../decisions/DEC-036-consolidation-model-supply.md) 改为可用源模型
口径，"小模型供应链复核"等待项已解除），据此创建
[M21](m21-context-curator-stage-w2.md) 承载 Stage W2——`IContextCurator` 契约
与模型供给参考实现（增量 merge 语义与退化防护随该文件 §4 跑前冻结）。交付：
快照 schema 加法式升级 1.1（`active_tasks` / `verified_facts` /
`failed_attempts` / `important_refs` / `next_actions` 五 Curator section +
`generated_by`，v1.0 兼容读取，`working_context_from_checkpoint` 映射不变，
Layer 0 转换扩至八 section 且不引入新 kind）；新公开契约
`include/mira/context_curator.hpp`（`ContextCurationOptions`、输出 schema
`mira.working_context.curator.output.v1`、`IContextCurator` 与
`ProviderContextCurator`——三段编号转录 `prev:`/`ckpt:`/`event:`、provenance
并集绑定、逐条 fail-closed、`degenerate-merge` 退化防护、候选身份五元组 +
累积 `source_checkpoints` 链 + `generated_by` 记录实际模型 profile）；
`ContextMemorySupervisor::schedule_working_context_curate`（Deferrable，
Curator 失败不提交、调用方保留已存快照）。测试 `tests/m21/`（契约 10 组 +
curation eval harness，label `integration;m21`；测试的编写、运行与 sanitizer
取证由 Independent-Verification-Agent 独立完成，实现侧修复一处 transcript
块前缀偏差后复验）。curation 评估 harness（12 会话 × 5 轮链 + 脚本化确定性
Curator，digest `4e3221cb…b6b6` 锚定）首轮 W2-G1–G6 全绿：递进链 60/60 提交、
绑定/身份/merge/转换零违例、对抗输出 84/84 丢弃、同水位冲突/陈旧/身份四联/
终态迟到/退化输出 100% 拒绝且 store 不变、五类失败 60/60 正确降级、恢复
60/60 幂等、跨进程报告字节级一致；登记于
[curation 评估 v1](../benchmarks/context-intelligence-working-context-curation-v1.md)。
本地门禁：debug 全量 ctest **80/80**（原 78 + 本里程碑 2 目标）、
ASAN/UBSAN/TSAN（`setarch -R`）m21 两目标零报告、format/docs/
platform-boundary/sbom 四检查通过、clang-tidy 18.1.8 预检全部三个被改库源
零违例、本机 NDK r26.3 两 ABI 交叉编译与 arm64 installed-consumer 闭包预演
通过。限制与未执行项：脚本化确定性供给方口径，非语义质量声明（`RULE-10`）；
真实模型接入与对照指标归真实模型轮/Stage E；W3–W5 为显式非目标；
Windows/Release/quality 由 PR CI 回填后 M21 方可关闭（`M21-06`）。

2026-09-15：M21 PR CI 证据回填并关闭。PR
[#53](https://github.com/Linductor-alkaid/mira/pull/53)（head `0ad7218`，合并
提交 `6b7e377`）push 与 pull_request pipeline run
[`34884298162`](https://github.com/Linductor-alkaid/mira/actions/runs/34884298162)/
[`34884341364`](https://github.com/Linductor-alkaid/mira/actions/runs/34884341364)
各 12 项首轮全部通过（Linux GCC/Clang Debug/Release、Windows MSVC
Debug/Release、Android 两 ABI 编译级、ASAN/UBSAN/TSAN、quality），无需修复轮。
Stage W2 关闭后，DEC-035 下一阶段为 Stage W3（Supervisor 自动触发：
watermark / event count / task boundary、coalescing、forced flush，进入实现前
新建里程碑文件并冻结触发策略；门禁为 W2 关闭与快照链在长会话基线上可复现）；
DEC-032 Stage E（miracle 真机评估）保持 Blocked 等 `MNT-202609-27` 证据通道，
DEC-037 Stage T1 可按常规授权另行立项。

2026-09-15，同一授权模式下创建 [M22](m22-working-context-stage-w3.md) 承载
DEC-035 Stage W3——Supervisor 自动触发（两项进入门禁复核通过：W2 由 M21
关闭；快照链长会话基线可复现由 curation 评估 v1 恢复 60/60 字节一致取证）。
交付：`include/mira/context_working_context_auto.hpp` +
`src/context/context_working_context_auto.cpp`——`WorkingContextTriggerPolicy` /
`evaluate_working_context_trigger` 双轴纯策略（序列水位距离优先、宿主上报
执行事件增量其次；设计 §8 "token watermark" 细化为序列水位，体量预算留在
M21 options）、`WorkingContextAutoCurator`（每会话链 coalescing、unsettled
闸门杜绝同水位重 curate、task boundary forced flush 有界排干 +
`auto-refresh-current` 短路、失败回退燃点重臂无紧重试、previous 取 store
latest 且 epoch 新链隔离、共享 future 双副本、析构 2×deadline 有界 drain）；
全部 curation 经既有 `schedule_working_context_curate` Deferrable 路由，无
隐藏后台循环。测试 `tests/m22/`（契约 16 用例 + auto-trigger eval harness，
label `integration;m22`；测试的编写、运行与 sanitizer 取证由
Independent-Verification-Agent 独立完成并复验，期间发现并修复燃点
`shared_future` 二次 `share()` 空句柄缺陷）。auto-trigger 评估 harness
（8 会话 × 40 信号冻结数据集，digest `6f2ab2e5…1535` 锚定）首轮 W3-G1–G6
全绿：640 次信号判定、206 次燃点与纯函数预测零失配（watermark 72 /
event count 31）、coalescing 吸收 24/24 零重复调度、forced 16/16 提交、
五类失败 40/40 正确回退、重放 103/103 快照字节一致；登记于
[auto-trigger 评估 v1](../benchmarks/context-intelligence-working-context-auto-trigger-v1.md)。
本地门禁：debug 全量 ctest **82/82**（原 80 + 本里程碑 2 目标）、
ASAN/UBSAN/TSAN m22 两目标零报告、format/docs/platform-boundary/sbom 四
检查通过、clang-tidy 18.1.8 预检被改库源零违例、本机 NDK r26.3 两 ABI
交叉编译预演通过。PR [#54](https://github.com/Linductor-alkaid/mira/pull/54)
首轮 CI 中 android 四任务因 `android-actions/setup-android@v3` 在 runner
镜像上持续损坏（"Failed to find package 'tools'"）失败，`62b7a04` 移除该
action 改用 runner 预装 sdkmanager 后，两 pipeline 各 12 项全绿
（push [`34932243071`](https://github.com/Linductor-alkaid/mira/actions/runs/34932243071)
/ pull_request [`34932244666`](https://github.com/Linductor-alkaid/mira/actions/runs/34932244666)），
合入 `8630f19` 并关闭 M22。DEC-035 下一阶段为 Stage W4（Memory Promotion，
经 `MemoryConsolidator` 既有纪律，进入实现前新建里程碑文件并冻结边界
测试）；DEC-032 Stage E 保持 Blocked 等 `MNT-202609-27` 证据通道，
DEC-037 Stage T1 可按常规授权另行立项。

M4–M7 的范围、稳定工作项、Executor 路由、测试矩阵、风险、退出条件和验证记录已拆入各自阶段
文档。`Planned` 仅表示范围和验收方式已明确，不表示前置已满足或实现已开始。M3 已于 2026-09-02
完成跨平台 TLS、upload fixture 与 MiniMax-M3 Responses 分能力互操作验收；支持声明严格限于兼容性
矩阵中标记 `InteropVerified` 的字段，image=`Failed` 和其他 `Unknown` 能力不被外推。

## 5. 首批架构决策

| 决策 | 主题 | 状态 | 冻结点 |
| --- | --- | --- | --- |
| [DEC-001](../decisions/DEC-001-runtime-executor-ownership.md) | Runtime 的 Executor 所有权与串行控制面 | Accepted | M0 |
| [DEC-002](../decisions/DEC-002-public-contract-versioning.md) | 公共契约、结果和版本化边界 | Accepted | M1 |
| [DEC-003](../decisions/DEC-003-event-sourced-persistence.md) | EventStore 事实源与副作用日志协议 | Accepted | M1 |
| [DEC-004](../decisions/DEC-004-security-authority-confirmation.md) | 权限、能力授权和 Human Confirmation | Accepted | M1 |
| [DEC-005](../decisions/DEC-005-observation-coordinate-host-boundary.md) | Observation 坐标与 Android Host 边界 | Accepted | M2 |
| [DEC-006](../decisions/DEC-006-local-perception-task-models.md) | 本地感知和任务 ONNX 模型边界 | Accepted | M5 |
| [DEC-007](../decisions/DEC-007-llm-api-protocol-strategy.md) | LLM API 规范契约与协议方言策略 | Accepted | M3 |
| [DEC-008](../decisions/DEC-008-transport-dependency-strategy.md) | 历史 M3 传输基线 | Superseded by DEC-010 | M3 |
| [DEC-009](../decisions/DEC-009-tool-module-boundary.md) | 工具模组边界与能力协商 | Accepted | M7 |
| [DEC-010](../decisions/DEC-010-cross-platform-tls-proxy-upload.md) | 锁定 Mbed TLS、受管代理与远端文件生命周期 | Accepted | M3 |
| [DEC-011](../decisions/DEC-011-demo-first-external-validation.md) | Demo 优先验证、M5/M6 终止与外部消费边界 | Accepted | M4 后 |
| [DEC-012](../decisions/DEC-012-host-adapter-feedback-round1.md) | Host Adapter 第一轮反馈契约修订（artifact 注入、输入时长、UI 树线格式、lease 统计） | Accepted | M4 后维护轮 |
| [DEC-013](../decisions/DEC-013-transport-export-and-image-media.md) | 传输头文件导出与模型图像 wire 媒体类型（宿主负责编码） | Accepted | M4 后维护轮 |
| [DEC-014](../decisions/DEC-014-agent-harness-workflow-dual-plane.md) | Agent Harness 控制平面与 Workflow 数据平面双路径架构 | Accepted | M7 重定义（暂定） |
| [DEC-015](../decisions/DEC-015-builtin-tool-execution-boundary.md) | BuiltIn 工具执行边界与 AgentLoop 工具闭环（GitHub #8） | Accepted | M4 后维护轮 |
| [DEC-016](../decisions/DEC-016-conversation-events-and-user-messages.md) | 对话事件、会话投影与步边界用户消息 | Accepted | M4 后维护轮 |
| [DEC-017](../decisions/DEC-017-complete-task-command.md) | 任务终态完成命令 `complete_task` | Accepted | M4 后维护轮 |
| [DEC-018](../decisions/DEC-018-takeover-input-release-and-operation-admission.md) | Takeover 平台输入释放与暂停态操作准入 | Accepted | M4 后维护轮 |
| [DEC-019](../decisions/DEC-019-workflow-ir-contract.md) | Workflow IR 公共契约与版本化 | Accepted | M8 |
| [DEC-020](../decisions/DEC-020-workflow-run-lifecycle.md) | WorkflowRun 生命周期、Task 状态映射与执行策略 | Accepted | M8 |
| [DEC-021](../decisions/DEC-021-workflow-tool-channel.md) | Workflow 操作的 Tool 通道表达 | Accepted | M8 |
| [DEC-022](../decisions/DEC-022-conversation-patch-semantics.md) | 对话 patch 语义与 Conversation 工件 | Accepted | M8 |
| [DEC-023](../decisions/DEC-023-workflow-policy-set-runtime-semantics.md) | 执行策略全集运行时语义与检查点（阶段 C） | Accepted | M10 |
| [DEC-024](../decisions/DEC-024-conversation-patch-execution.md) | 对话 patch 执行语义与决策点交互（阶段 C） | Accepted | M10 |
| [DEC-025](../decisions/DEC-025-success-trajectory-compilation-and-publish-gate.md) | 成功轨迹契约、Workflow 编译与入库门禁（阶段 D） | Accepted | M11 |
| [DEC-026](../decisions/DEC-026-task-induction-and-parameterization.md) | 任务归纳与参数化提议（阶段 D） | Accepted | M11 |
| [DEC-027](../decisions/DEC-027-app-model-contract-and-confidence.md) | App Model 契约与置信度（阶段 E） | Accepted | M12 |
| [DEC-028](../decisions/DEC-028-navigation-planner-and-navigate-resolution.md) | Navigation Planner 与 Navigate 步骤解析（阶段 E） | Accepted | M12 |
| [DEC-029](../decisions/DEC-029-memory-domains-and-learning-contracts.md) | Memory 四类组织与 Workflow 学习契约（阶段 F） | Accepted | M13 |
| [DEC-030](../decisions/DEC-030-learning-loop-runtime-semantics.md) | 学习闭环运行时语义（阶段 F） | Accepted | M13 |
| [DEC-031](../decisions/DEC-031-agent-recovery-orchestration.md) | Agent Harness 恢复编排运行时语义（阶段 F 后续） | Accepted | M14 |
| [DEC-032](../decisions/DEC-032-context-intelligence-layered-context.md) | Context Intelligence 分层上下文管理（Issue #39；Reduce/Retrieve/Rerank/Consolidate/Compress，Hot/Warm/Cold） | Accepted（方向；Stage A 基线由 [M16](m16-context-intelligence-stage-a.md) 交付，Stage B Layer 1 由 [M17](m17-context-intelligence-stage-b.md) 交付，Stage C Layer 2 重排由 [M18](m18-context-intelligence-stage-c.md) 交付，Stage D Layer 3 固化由 [M19](m19-context-intelligence-stage-d.md) 承载，Layer 4 未开始） | M16（Stage A）；M17（Stage B）；M18（Stage C）；M19（Stage D）；Stage E–F 逐阶段另行立项 |
| [DEC-035](../decisions/DEC-035-context-curator-working-context.md) | Context Curator 与 Working Context（Issue #48；`WorkingContextSnapshot` 状态投影 + `IContextCurator` 方向，Stage W1–W5） | Accepted（方向；Stage W1 由 [M20](m20-working-context-stage-w1.md) 交付，W2–W5 逐阶段另行立项） | M20（Stage W1，已完成）；W2–W5 逐阶段另行立项 |
| [DEC-033](../decisions/DEC-033-hybrid-visual-grounding.md) | Android 混合视觉 Grounding 管线（Issue #25；统一区域契约、事件驱动调度、许可约束） | Accepted（方向；实现受 DEC-011 证据门禁约束） | 保持 `MNT-202609-27` 证据门禁（DEC-042 不解锁；随证据另行立项） |
| [DEC-034](../decisions/DEC-034-minimal-eval-profile.md) | 离散动作与 Workflow 最小评估 Profile v1（四臂对照、17 case、跑前冻结口径与阈值） | Accepted（规范冻结；harness 实现归 `MNT-202609-29`） | 阶段 F 后续（`MNT-202609-28` 产出） |
| [DEC-036](../decisions/DEC-036-consolidation-model-supply.md) | 语义固化与 Working Context 的模型供给口径（可用源模型，不要求专用小模型；部分修订 DEC-032/DEC-035） | Accepted | M17–M20（历史证据保留，不追溯改写） |
| [DEC-037](../decisions/DEC-037-temporal-policy.md) | Temporal Policy 独立时序规则引擎 | Superseded by [DEC-307](../decisions/DEC-307-asset-convergence.md) | M26 历史交付；M44-01 撤销 |
| [DEC-038](../decisions/DEC-038-unified-behavior-trace.md) | 统一 Behavior Trace——执行轨迹的三层语义投影（Issue #55/#56；L0 事件/L1 语义行为/L2 narrative，承接 DEC-026 §4 轨迹抽取非目标） | Accepted（方向；实现未开始） | M38 先消费学习所需的 L1 子集，完整 L1/L2 另行立项。词表沿用 [DEC-046](../decisions/DEC-046-entity-vocabulary-alignment.md) |
| [DEC-039](../decisions/DEC-039-mcp-tool-module-admission.md) | MCP 工具模组准入——部署时注册的外部 Tool 来源（Issue #56；部分修订 DEC-009 备选方案第 5 条） | Accepted | M7 已交付清单准入，[M40](m40-unified-tool-access.md) 接入 HTTP 和 Linux stdio 客户端 |
| [DEC-040](../decisions/DEC-040-tool-reference-and-skill-layer.md) | Tool 稳定引用、兼容状态与 Skill 层级（Issue #55/#56；引用钉住/跟随、`Runnable/Degraded/Invalid` 投影、Skill=暴露为 Tool 的 Workflow） | Accepted（方向；首阶段 TR0 稳定引用与兼容投影已由 [M7](m7-tools-evaluation-platform-v1.md) TR0 交付关闭（引用语法 v1 随该阶段冻结）；TR1 Skill 生命周期随后续阶段立项） | M7 模组体系落地后随其后阶段另行立项（[DEC-042](../decisions/DEC-042-m7-scope-redefinition.md)） |
| [DEC-041](../decisions/DEC-041-session-world-state-projection.md) | 会话 World State 投影——Runtime 当前环境认知的共享表示（Issue #55；纯函数更新、事件确定性重建、消费者只读） | Accepted（方向；首阶段已由 [M27](m27-world-state-projection-core.md) 立项并跑前冻结（词表前置 [DEC-046](../decisions/DEC-046-entity-vocabulary-alignment.md)）并已交付关闭（`Completed`，[PR #71](https://github.com/Linductor-alkaid/mira/pull/71)）） | M27（首阶段）；消费接线与 Runtime/Session 集成逐阶段另行立项 |
| [DEC-042](../decisions/DEC-042-m7-scope-redefinition.md) | M7 范围重定义——Tool 模组体系分阶段落地（`MNT-202609-30` 交付物；原 `M7-01`–`M7-28` 迁移映射，推迟项保持 DEC-011 证据门禁） | Accepted | M7（TM0 起） |
| [DEC-043](../decisions/DEC-043-architecture-policy-and-baseline.md) | 机器可检查的架构策略、基线与契约四件套交付标准（`MNT-202609-35`–`38`；policy 单一来源 + CI 门禁 + 基线渐进治理 + 术语表 + 阶段冻结协议） | Accepted | 维护轮（2026-09 第五轮起持续生效） |
| [DEC-044](../decisions/DEC-044-multi-agent-context-fork-boundary.md) | 多 Agent 工作流场景与 Subagent 上下文隔离边界（Issue #48；Stage W5：subagent = Agent Harness 控制平面内父会话旁的子 Session、fork = 子会话基线 + schema 1.2 溯源、机械确定性 merge policy、W3/W4 共存边界；Workflow fork 保持 DEC-019 扩展位） | Accepted（方向；实现由 [M24](m24-context-curator-stage-w5.md) 承载） | M24（Stage W5） |
| [DEC-045](../decisions/DEC-045-agent-loop-working-context-seam.md) | Agent Loop 的 Working Context 快照供给缝与宿主编排边界（宿主集成轮：可选供给依赖 + `build_request` 经 Layer 0 转换注入已提交快照（身份对齐/有界/降级）；Loop 零自动化，W3/W4/W5 宿主显式编排；自动 fork-merge/自动晋升/模型介导合并须各自上位决策） | Accepted（实现已由 [M25](m25-host-integration-round.md) 交付关闭，PR #69） | M25（宿主集成轮） |
| [DEC-046](../decisions/DEC-046-entity-vocabulary-alignment.md) | 跨投影实体词表对齐——ElementRef / App Model state_id / toolref / L0 事件引用的共享词表 v1（DEC-038/DEC-041 共同立项前置；四组既有契约实体集为基线，词表唯一承载 [实体词表设计](../design/entity_vocabulary_design.md)） | Accepted（独立规则事件部分由 DEC-307 替代） | M27、M44-01 |
| [DEC-047](../decisions/DEC-047-conversational-loop-and-canonical-tool-parts.md) | 无观察对话循环与规范工具回填契约（Issue #73 / MIRA-20261004-001；`ToolCallPart`/`ToolResultPart` + `make_tool_*_item` 进 `ModelRequest.input`、两 dialect 原生线格式、`parse_decision` Text 模式工具提案语义、公开 `ConversationLoop` 文本回答终态；AgentLoop 设备闭环语义不变） | Accepted | [维护轮 2026-10](maintenance-2026-10-mirage-feedback-round2.md) |
| [DEC-048](../decisions/DEC-048-kairo-0.6.0-migration.md) | 随附并发库升级 kairo v0.6.0（上游 Executor 更名 + 兼容层清理窗口；submodule `third_party/kairo`、全树 `kairo::`/`<kairo/...>` 迁移、6 处 API 适配；吸收 0.5.2/0.5.3 评审修复；Scheduling Runtime 暂不接入；EXE-20260922-001 不随升级关闭） | Accepted | [维护轮 2026-10（kairo 迁移）](maintenance-2026-10-kairo-migration.md) |
| [DEC-288](../decisions/DEC-288-task-execution-strategy.md) | 对外会话调度任务，任务会话按步骤选择执行方式 | Accepted | M37-08/09/11 |
| [DEC-289](../decisions/DEC-289-incremental-workflow-learning.md) | 从每次尝试增量学习 Workflow | Accepted | M38 |
| [DEC-290](../decisions/DEC-290-unified-agent-host.md) | 个体自主装配、统一对话与长期连续性 | Accepted | M37-02/04/08/10/11/12 |
| [DEC-291](../decisions/DEC-291-agent-perception.md) | Mira 管理视觉感知和工作记忆，Core 保持解耦 | Accepted | M39 |
| [DEC-292](../decisions/DEC-292-versioned-delegation.md) | 受管委托按个体状态版本结算 | Accepted | M37-02/03/04/08 |
| [DEC-293](../decisions/DEC-293-unified-tool-access.md) | 外部工具统一接纳与任务授权 | Accepted | M40 |
| [DEC-294](../decisions/DEC-294-product-baseline.md) | 以可观察行为作为架构收敛的产品基线 | Accepted | M41 |
| [DEC-295](../decisions/DEC-295-state-ownership.md) | 按事实归属划分写入权，角色共用执行机制 | Accepted | M42-01 |
| [DEC-296](../decisions/DEC-296-host-intake.md) | 唯一入口返回收件结果，相关动作与受理排定先后 | Accepted | M42-02 |
| [DEC-297](../decisions/DEC-297-task-handoff.md) | 任务角色持续负责，父执行有界，流程失败交回原任务 | Accepted | M42-03 |
| [DEC-298](../decisions/DEC-298-memory-continuity.md) | 按事项控制记忆可见性，按原事实续接未结工作 | Accepted | M42-04 |
| [DEC-299](../decisions/DEC-299-capability-effects.md) | 统一能力核权与效果核对，按真实操作交接 | Accepted | M42-05 |
| [DEC-300](../decisions/DEC-300-runtime-lifecycle.md) | 外部持有执行器，按资源接管，按实际回收结清服务 | Accepted | M42-06 |
| [DEC-301](../decisions/DEC-301-conversation-cutover.md) | 弃用旧版，仅验证新版，问题在新版修复 | Accepted | M43-01 |
| [DEC-302](../decisions/DEC-302-runtime-convergence.md) | 合并收件判断，保留交付证据和串行控制 | Accepted | M43-02 |
| [DEC-303](../decisions/DEC-303-task-convergence.md) | 显式安排工作，到期与当下任务共用推进和验证 | Accepted | M43-03 |
| [DEC-304](../decisions/DEC-304-memory-convergence.md) | 撤宿主历史与分类恢复编排，按事项核对来源和进度 | Accepted | M43-04 |
| [DEC-305](../decisions/DEC-305-capability-convergence.md) | 撤会话工具裁决与平行防重表，取消模型隐式换源 | Accepted | M43-05 |
| [DEC-306](../decisions/DEC-306-workflow-convergence.md) | 直接嵌套流程，逐边验真，失败只交回原任务 | Accepted | M43-06 |
| [DEC-307](../decisions/DEC-307-asset-convergence.md) | 收窄宿主契约，保留平台能力，撤独立装配与时序规则引擎 | Accepted | M43-07 |
| [DEC-308](../decisions/DEC-308-implementation-sequence.md) | 先验证受理与效果，再扩大新版验证范围 | Accepted | M43-08 |

“Accepted”表示架构方向已生效，不表示对应实现工作项已经完成。具体实现仍由里程碑复选框和
验证记录证明。DEC-006 与 DEC-009 的架构方向保留；其落地里程碑（M5、M7）分别被 DEC-011
终止与挂起，落地范围待 demo 证据重定义。

## 6. 通用质量门禁

- [ ] 所有公开头文件可由最小外部 consumer 独立包含和链接。
- [ ] 状态转换、取消、shutdown、背压、提交拒绝、异常和不确定副作用有自动化测试。
- [ ] 每个 Provider/Adapter 通过共同 contract test，capability 与实际行为一致。
- [ ] OfflineReplay 不执行网络、Tool 或输入副作用。
- [ ] ASAN/UBSAN 常规运行；TSAN 在支持环境运行，不能运行时保留未完成门禁和补跑条件。
- [ ] 敏感字段、截图、UI Tree、Memory、模型请求和训练导出通过脱敏与权限负向测试。
- [ ] Android 真机或受支持模拟环境覆盖旋转、前后台、权限撤销、宿主销毁和输入释放。
- [ ] benchmark 记录硬件、OS、构建、Executor/模型配置、样本量和百分位。
- [ ] 依赖锁定、许可证和 SBOM 可重复生成。
- [ ] 文档、决策、计划状态和验证记录与实现同步。
- [ ] 架构策略检查（`tools/check_architecture.py`）与平台边界检查通过；跨模块
  依赖差异已按 [DEC-043](../decisions/DEC-043-architecture-policy-and-baseline.md)
  登记或走决策记录。

## 7. 计划维护规则

- 总计划只更新里程碑状态、依赖、范围和通用门禁；实施细节写入阶段文件。
- 新增里程碑或改变关键路径时，更新受影响的决策、设计和阶段前置条件。
- 里程碑只能在全部工作项和退出条件完成、且验证记录可复现后改为 `Completed`。
- 若某项被拆到后续阶段，原项保持未完成，除非范围变更经决策记录批准并明确迁移编号。

2026-10-05：新增[会话流式维护](maintenance-2026-10-conversation-streaming.md)，Linux范围Completed；其他平台验收见该记录。

2026-10-06：DEC-050/M3-21新增显式Messages方言；Linux本地协议与MiniMax图片/工具验收完成，其他厂商/平台范围见[兼容性证据](../compatibility/anthropic-messages-20261006.md)。

2026-10-09：新增[会话图片供给维护](maintenance-2026-10-conversation-image-supply.md)（DEC-053，mira#85 / MIRA-20261009-001）：ConversationLoop 逐轮多模态输入供给缝；Linux fixture 级验证完成，真实识图模型端到端与下游复验见该记录。

2026-10-14：新增 [实时思考预览维护](maintenance-2026-10-thinking-preview.md)
（DEC-055 / Mirage MIRA-20261014-004），独立 opt-in 通道保持既有正文预览语义；
离线 fixture 与取消/预算/异常门禁由维护计划记录，供应商和其他平台另验。

2026-10-15：新增 [持续会话循环维护](maintenance-2026-10-continuous-conversation.md)
（DEC-056 / Mirage MIRA-20261015-002），显式持续模式、请求预算、提交式压缩与
有界结果窗口；实现与 PR 证据由维护计划记录，Mirage 消费另验。

2026-10-24：新增 [对话终态截断原因维护](maintenance-2026-10-conversation-terminal-truncation.md)
（DEC-065 / Mirage MIRA-20261022-001，mira#100）：`ConversationLoop` 终态截断原因成为
结构化事实——结果对象新增 `terminal_incomplete_reason`，`ConversationSettled` 载荷
新增 `output_continuations` 与（仅终态截断时存在的）`incomplete_reason`；其余终态
一律为空/缺省，不误报。实现与 PR 证据由维护计划记录，Mirage 消费另验。

2026-10-24：新增 [对话不完整输出维护](maintenance-2026-10-conversation-incomplete-answer.md)
（DEC-066，部分修订 DEC-065 的终态原因置位口径）：供应商声明「没有说完」的响应不再
作为终态答案结算——片段不进答案、不进历史，改走既有恢复路径并在预算耗尽后 fail
closed；恢复反馈只指认供应商报告过的原因；终态原因统一为「供应商为导致终态的不完整
输出报告的原因」，供应商未报告原因则留空。实现与 PR 证据由维护计划记录，Mirage 消费
另验。

2026-10-25：新增 [方言终态分类对齐维护](maintenance-2026-10-dialect-terminal-alignment.md)
（DEC-067，关闭 `MNT-202610-60`）：Responses 与 Messages 方言按设计 §7.2 把供应商的
过滤/拒绝信号翻译成 `ContentFiltered`/`Refused` 终态——此前被折叠成不完整输出或留成
「完成但没有文本」，导致循环重试被过滤/被拒绝的回复。实现与 PR 证据由维护计划记录，
Mirage 消费另验。

2026-11-05：新增[运行时接线、恢复证据与复用治理维护计划](maintenance-2026-11-runtime-wiring-and-reuse.md)
（Planned，`MNT-202611-01`–`12`）：依据架构分析报告与定向源码复核，优先补齐
DEC-003 动作副作用日志与恢复闭环，随后处理事实生产契约、尝试数、参考宿主、
价格/度量出口及定向复用。事实自动接入和容量/retention 分别沿用 M30/M31，
不因仓库无调用点删除公共契约。当前仅完成计划编制，所有实现与运行验收保持未完成。

2026-11-05（首轮实施）：上述维护轮进入 In Progress；
[DEC-074](../decisions/DEC-074-journal-ack-and-gateway-attempt-accounting.md) 冻结
`MNT-202611-05` 的跨候选 attempts 与新增 `MNT-202611-13` 的 journal 确认门槛。
动作派发完整接线 01–03 继续开放，实际测试与平台限制见维护计划 §9。

2026-11-05（第二轮实施）：
[DEC-075](../decisions/DEC-075-agent-loop-journaled-input-dispatch.md) 冻结宿主 lease 与
输入 Dispatcher 边界，01 设计冻结完成、02 的 Linux 离线输入实现落地（待 03 完整验收）。AgentLoop 输入
必须装配 JournaledActionDispatcher，未装配时派发前失败；start durable ack 后重验
准入，未知结果 Verify 未证实时保留 pin、不自动重发。补齐 Loop 事件 envelope 的
checkpoint 消费与离线耐久派发样板。03 的完整崩溃/通用 journal 矩阵、可写工具与
连续控制接线及真实平台验证仍开放，详见维护计划第二轮记录。

2026-11-05（第三轮实施）：
[DEC-076](../decisions/DEC-076-journal-identity-and-bounded-recovery.md) 冻结 journal
完整 intent 绑定、严格 pipe 解析与有界分页恢复；RecoveryPlanner 扫描预算同样计入
其他任务事件。补充独立进程在九个提交窗口突然退出、由第二进程恢复的矩阵与
ASAN+UBSAN 定向验证。02/03 的目标平台与完整退出条件仍保持开放，实际结果见维护计划。

2026-11-05（复用治理轮）：按维护计划 09/10/11 推进共享边界，
[DEC-077](../decisions/DEC-077-shared-embedding-similarity.md) 冻结向量有效性与余弦数值规则，
[DEC-078](../decisions/DEC-078-shared-sqlite-store-initialization.md) 冻结 SQLite 参考后端的
共享打开/schema/诊断编排与原子迁移。清理局部无行为残留，公共保留接口继续按兼容性
审计处理；本轮不改变 Executor 生命周期，验收与未执行平台项见维护计划复用治理记录。

2026-11-05（第五轮局部治理）：
[DEC-079](../decisions/DEC-079-workflow-validation-and-task-state-names.md) 固定 workflow
解码公共逻辑与各 schema 错误映射的边界，并提供 Core 单一 TaskState 名称表供
Interaction 与 Checkpoint 使用。合法持久化拼写不变；未知枚举明确诊断、未知文本
拒绝解析。Linux 全量 127/127、ASAN+UBSAN 定向 6/6，具体命令与首次验证修正见
[维护计划](maintenance-2026-11-runtime-wiring-and-reuse.md) 第五轮记录；11 其他治理
以及原平台门禁保持未完成。

2026-11-05（第六轮 Runtime 治理）：
[DEC-080](../decisions/DEC-080-runtime-lifecycle-transition-boundary.md) 将 Runtime 全部
状态写入收敛到公共转换表校验的 CAS，补齐 Failed 的资源清理出边；串行化初始化、
停止准入和命令 future 登记，关闭命令容量拒绝后由外部 finalizer 有界补交。
环境释放失败与回调自等待均显式报告，不以 Executor join 成功覆盖业务收敛失败。
Linux 全量 128/128、ASAN+UBSAN 定向 3/3，新生命周期契约连续 20 次通过；复现与
未执行平台项见[维护计划](maintenance-2026-11-runtime-wiring-and-reuse.md) 第六轮。
11 的其余局部治理和维护轮其他退出条件保持开放。

2026-11-05（第七轮 Context/Memory 治理）：
[DEC-081](../decisions/DEC-081-context-marker-and-error-reuse.md) 将四类配置的默认
禁止内容/注入词表及 ASCII 匹配收敛到共同来源，修复 Memory 自定义大写 marker 漏拦，
空 marker 在访问模型/存储前作为配置错误返回；审批、scope/ACL 与注入来源边界保持。
六处 Context 简单 Error 工厂只共享字段构造，保留各错误域与领域码映射。
Linux 全量 129/129、ASAN+UBSAN 定向 8/8；公共工厂的 API、示例、契约测试及
安装消费者同步，详见[维护计划](maintenance-2026-11-runtime-wiring-and-reuse.md)
第七轮。11 的事件封装、TLS 和公共孤儿契约审计等剩余工作继续开放。

2026-11-05（第八轮复用治理收尾）：
[DEC-082](../decisions/DEC-082-local-event-tls-reuse-and-public-retention.md) 共享 20 个
Workflow 事件封装尾部、TLS 工厂公共准入/构造与 module 错误工厂；重构前 wire
fixture 逐字节比较通过，TLS 后端必要差异保留。报告点名公开接口与枚举已逐项
[审计保留](../compatibility/2026-11-public-contract-audit.md)，补齐直接消费与兼容性
契约，不按调用数删除。Linux 全量 131/131、ASAN+UBSAN 定向 8/8；结合前轮证据，
MNT-202611-11 按 Linux 离线复用/审计范围验收。其他维护项和平台门禁保持开放，
首次预期修正与完整复现见[维护计划](maintenance-2026-11-runtime-wiring-and-reuse.md) 第八轮。

2026-11-06（第九轮显式事实生产）：
[DEC-083](../decisions/DEC-083-explicit-verified-fact-publication.md) 冻结宿主显式
VerifiedFactPublisher、可信语义 lease、证据/身份/有效期与幂等边界。离线宿主将
simulator 原生观察经 FileEventStore、checkpoint、既有 consolidation 写入 SQLite
并检索，重开重试、取消及接管拒绝均通过。Checkpoint 升为 2.0，读取器升级与 C++
重编译要求见[迁移说明](../compatibility/verified-fact-v1-and-checkpoint-v2.md)。
Linux 全量 133/133、ASAN+UBSAN 定向 8/8；MNT-202611-04 按显式 Linux fixture
范围完成，累计 7/13。发现的 BUG-20261106-001（文件恢复重建信封时间）仅对新
事实以持久化载荷时间规避，全局修复由 12 跟踪。M30 自动化、其余维护项和目标
平台门禁保持开放，失败历史与复现命令见[维护计划](maintenance-2026-11-runtime-wiring-and-reuse.md) 第九轮。

2026-11-06（第十轮价格与预算宿主）：
[DEC-084](../decisions/DEC-084-model-price-reference-host.md) 提供显式 fixture
PriceTable 注入、unknown 拒绝/允许、缺失/partial usage、取消/迟到与模糊完成的
十二场景 consumer；核算结果、预留余额和事件元数据均实际消费。修正文档中的
默认价格策略和迟到核算描述，库配置/算法不变。Linux 全量 134/134、ASAN+UBSAN
定向 3/3，MNT-202611-07 按单 profile/一次调用离线范围完成，累计 8/13。
累计账单硬限额、多候选重估和耐久审计由 12 登记专项立项，不扩大 M33 范围；
其余维护项、目标平台与真实计费门禁保持开放，详见
[维护计划](maintenance-2026-11-runtime-wiring-and-reuse.md) 第十轮和
[价格宿主指南](../api/model-price-host.md)。

2026-11-06（第十一轮调度诊断宿主）：
[DEC-085](../decisions/DEC-085-runtime-scheduling-diagnostic-host.md) 明确原始路由
累计值与 Runtime 串行命令结果的观测边界。新增独立 kairo 采样 consumer，同时
消费 13 项 scheduling_metrics、宿主局部拒绝数和当前未决 handle；证明容量拒绝、
停止准入与异常可在 routing 为零时仍从结果/关闭报告观察到。控制面外消费输出，
不改公开布局或 M31 容量算法。Linux 全量 135/135、ASAN+UBSAN 定向 2/2，样板
连续 20/20 通过；MNT-202611-08 按离线范围完成，累计 9/13。02/03、06、12
及平台门禁保持开放，首次状态机预期修正与命令见
[维护计划](maintenance-2026-11-runtime-wiring-and-reuse.md) 第十一轮，消费口径见
[调度宿主指南](../api/runtime-scheduling-host.md)。

2026-11-06（第十二轮三个组合宿主）：按用户要求先提交 08 为 `bbd3f1c`，再依据
[DEC-086](../decisions/DEC-086-offline-composition-hosts.md) 推进 MNT-202611-06。
Workflow create/start/wait 读取原生只读工具结果、验证并消费终态事件；Context
从 checkpoint/session ACL 检索经 Layer 0 生成有界请求并由 provider 实际检查；
Recovery 从重开的 FileEventStore/SQLite cache 规划到新的只读 Observe，保留
未决验证与副作用，不重发、不复活终态。三个样板还经安装后 SDK 编译运行。
Linux 全量 138/138、ASAN+UBSAN 定向 7/7；06 按离线组合范围完成，累计 10/13。
恢复样板只依赖 03 已有 Linux 契约证据，不关闭其真机/强杀/断电门禁，也不修复
已登记的信封时间问题。02/03、12 与原平台门禁继续开放，首次修正与复现见
[维护计划](maintenance-2026-11-runtime-wiring-and-reuse.md) 第十二轮；使用边界见
[组合宿主指南](../api/offline-composition-hosts.md)。

2026-11-06（第十三轮文件时间与报告收口）：先按用户要求提交 06 为 `4884605`，
再依据 [DEC-087](../decisions/DEC-087-file-event-wall-time-persistence.md) 修复
BUG-20261106-001 的新记录恢复时间。FileEventStore v2 精确保留 wall 纳秒，旧
时间明确缺失；新增来源字段要求全部 C++ 消费者重编译，见
[兼容说明](../compatibility/file-event-log-v2.md)。缺时旧事实自动固化拒绝，
原 payload 时间事实仍可消费；损坏/未知版本只读保留，真实旧 reader 探针不改文件。
[报告处置台账](../compatibility/2026-11-report-disposition.md)逐项归属原报告和
行动清单，12 按分类与文档范围完成，累计 **11/13**。Linux 全量 **139/139**、
ASAN+UBSAN 定向 **10/10**；失败历史及准确命令见
[维护计划](maintenance-2026-11-runtime-wiring-and-reuse.md)第十三轮。02/03、
RW-G1–G6 与目标平台/OS 强杀/断电门禁保持开放，不宣称旧时间可追回或费用/隐私
专项已交付；维护轮保持 In Progress。

2026-11-06（第十四轮实际耐久与外部强杀）：按
[DEC-088](../decisions/DEC-088-event-store-durability-and-external-kill.md) 校正
MemoryEventStore 仅 Buffered、FileEventStore 实际 ProcessCrash，明确拒绝尚未
实现的 PowerLoss；裸内存 journal 零输入，测试强确认改为显式模拟，Working
Context 宿主迁移文件日志。新增 marker 握手后外部 SIGKILL 九窗口，独立 verifier
重开两次、不重发且终态不复活。Linux 全量 **141/141**、ASAN+UBSAN 定向
**14/14**、TSAN 定向 **13/13**，命令与失败修正见
[维护计划](maintenance-2026-11-runtime-wiring-and-reuse.md)第十四轮。累计仍
**11/13**；Windows/Android 当前提交与真实平台、系统同步/断电未验证，02/03
及全局门禁不关闭，可写工具/连续控制仍属原后续范围。

2026-11-06（第十五轮 CI 修正）：PR [#114](https://github.com/Linductor-alkaid/mira/pull/114)
初始 CI 暴露 Clang 测试参数遮蔽与 Windows 文本流换行转换。参数重命名并固定
文件日志 binary/LF 写入，补 CRLF 历史前缀、截尾偏移与混合续写回归；本机 GCC
全量 **141/141**，Clang 18 严格语法检查通过。准确命令、原始失败与发布条件见
[维护计划](maintenance-2026-11-runtime-wiring-and-reuse.md)第十五轮。合并以当前
head 的全部 CI checks 通过为前置，目标设备/断电门禁仍开放，累计仍 **11/13**。

2026-11-06（第十六轮收口）：PR [#114](https://github.com/Linductor-alkaid/mira/pull/114)
合并为 `147403c`（tree 与 CI 验证的最终 head 一致），维护轮 02/03 按「Linux
`_Exit`/SIGKILL 九窗口、Windows CI TerminateProcess 九窗口、ASAN/UBSAN/TSAN、
CI Linux 141/141 与 Windows 139/139」的取证范围关闭，累计 **13/13**，
RW-G1–G6 关闭。Android 真机动作收敛、断电/系统同步与可写工具/Workflow/
Controller 共用 journal 接线保持未执行，负责人与补跑条件见维护计划 §7，
不以收口宣称断电耐久、真机行为或共用接线已交付。另确认 kairo 发布
`v0.7.3`（含分桶 admission 与裸形态带键入口；当前 pin 为其祖先），台账
`EXE-20261028-001` 版本条件已满足、状态维持 `Accepted`，M31 消费与迁移待立项。
证据与命令见[维护计划](maintenance-2026-11-runtime-wiring-and-reuse.md)第十六轮。

2026-11-06：新增 [Profile 厂商请求体扩展维护](maintenance-2026-11-profile-extra-body.md)，
`MNT-202611-EB-01`（Completed，Linux 本地交付：Debug 回归 55/55、ASAN+UBSAN 4/4），依据
[DEC-090](../decisions/DEC-090-profile-extra-body.md) 提供仅 Chat Completions 的配置级
`extra_body`；独立于 M29，验收与证据见维护计划。

2026-11-07：新增 [HTTP 流式连接策略维护](maintenance-2026-11-http-stream-connection-policy.md)，
`MNT-202611-SC-01`（Completed，Linux 本地离线范围），依据
[DEC-091](../decisions/DEC-091-http-stream-connection-policy.md) 增加请求级 keep-alive
策略并接线模型流式请求，保持单 Exchange socket 所有权。

2026-11-11：新增 [kairo 定版 pin 升级维护](maintenance-2026-11-kairo-pin-release.md)，
履行 DEC-073 决策 4 与 `MNT-KAIRO-07` 的发版复核义务：上游已发布
`v0.7.3`/`v0.7.4`（含 PR #223/#224），[DEC-110](../decisions/DEC-110-kairo-pin-v0.7.4-release.md)
冻结 pin `78c6f557`（`v0.7.2-14-g78c6f55`，未发布 master）→ `10e870bc`
（`v0.7.4`），消除未发布 master 漂移风险（D-1）。暴露面核对零命中
（`submit_v2`/`submit_task_result`/`TaskResult`/`CpuGpuTask` 均无使用），
零代码迁移；唯一行为变更为空 `cpu_affinity` 默认 OS 自由调度，已采纳
（big.LITTLE 正向收益，保留显式恢复路径）。依赖记录（lock/SBOM/直接依赖表）
已同步；本地独立验证 **182/182 全绿**、`sbom-check` 与 `architecture-check`
零违规；[PR #127](https://github.com/Linductor-alkaid/mira/pull/127) CI
**24/24 全绿**（push 与 pull_request 两个 run 各 12 job），本轮 Completed。

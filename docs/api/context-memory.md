# Context 与 Memory

> 头文件：`mira/context_contracts.hpp`、`mira/context_manager.hpp`、
> `mira/context_retrieval.hpp`、`mira/memory_contracts.hpp`、
> `mira/content_markers.hpp`、
> `mira/verified_fact.hpp`、
> `mira/memory_embedding.hpp`、`mira/embedding_math.hpp`、
> `mira/sqlite_memory_store.hpp`、`mira/memory_consolidation.hpp`、
> `mira/provider_continuation.hpp`、`mira/context_memory_supervisor.hpp`、
> `mira/stateful_replay.hpp`、`mira/context_curator.hpp`、
> `mira/context_working_context_promotion.hpp`、
> `mira/context_working_context_fork.hpp`、
> `mira/text_segmentation.hpp`

M4 交付的有状态 Agent 基础：每次模型调用前构建有预算、可审计、不裁剪安全约束的
Context；以带 scope、来源与有效期的长期 Memory 作为可选增强。

M36 补齐两个 Loop 共用的 Gateway 最终准入，以及宿主记忆服务、独立模型整理、
纠正/删除失效与历史压缩；入口见[记忆代理 API](memory-agent.md)。旧 consolidation
调用保持命名空间兼容，新服务强制严格模型候选门，不新增记忆直写路径。

## context_contracts.hpp 与 context_manager.hpp

- `ContextLimits`：按 `ModelProfile` 的 token 预算与水位；所有水位使用保守上界
  （`TokenEstimate` + `TokenCountQuality`），exact count 失败可降级但绝不记零。
- `ContextItem`（`ContextItemKind`）按 `ContextPriority` 分区；`partition_of()` 把
  item 映射到 P0–P5 分区：P0（安全约束/授权）、P1（Goal 与未决副作用）等不可裁剪；
  超过最低可执行集合时按 `MinimumSetTooLarge` 显式拒绝或只路由到显式授权的大窗口
  profile。
- `IContextManager::prepare(ContextRequest) -> PreparedModelContext`：确定性装配——
  相同请求产生相同 selection digest，逐项输出选入/排除/替换/压缩理由（稳定 reason
  code）；item epoch 与请求边界不一致时按 `StaleBuild` 拒绝。`StandardContextManager`
  是纯函数实现；`ITokenCounter`/`IExactTokenCounter` 是计数边界
  （`ConservativeTokenConfig` 配置保守上界）。`ConservativeTokenCounter::estimate_item`
  把每个 content part 的 wire 载荷字节按 `bytes_per_token` 密度计入上界：Text/Image/
  File 之外，`ToolCallPart` 计入 `arguments` 序列化字节，`ToolResultPart` 按
  tool bridge 的 wire 形态计入（inline result 计序列化字节、failed 计
  `safe_error_summary`、`large_payload` 计工件引用），`ThinkingPart` 计入 text 与
  signature——回放载荷不上 wire 的替代形态不计入，避免系统性低估工具密集请求的水位。
- 多模态与 Tool 配对：历史大载荷转 `ArtifactRef`，Tool call/result 配对原子决策，
  未消费 result 进入最低集合。

## memory_contracts.hpp

- `MemoryScope{kind, subject_id, tenant_id}`（`MemoryScopeKind`：Task/Session/
  Environment/Application/User/Agent/TaskSkill）是 ACL 过滤器而非排序特征：检索
  永不因相似度跨 scope（RULE-09 配套）。
- `MemoryRecord` 带 `MemoryKind`、`MemoryVerification`、双时态 validity、TTL、
  `MemoryStatus`（含 Tombstone）；`MemoryMutation` 幂等于 mutation id，乐观版本冲突
  返回 `VersionConflict` 而不是静默覆盖；`Supersede` 在原 id 上闭合前驱区间。
- `IMemory`：`query(MemoryQuery)`（scope 过滤的混合检索）/
  `get(MemoryId, MemoryScope)` / `apply()` /
  `compact(scope)`（保留期清扫，连带删除引用的 Artifact）/ `erase(ErasureRequest)`。
  隐私删除部分失败时整体保持 `ErasureResult` Pending 并 fail-closed 阻止该 scope 进入
  Context；审计只含 id/计数/原因，不含被删正文。
- User/Session 记录可经 `erase_record(MemoryRecordErasureRequest)` 比对精确 scope、
  记录版本和操作 ID，获得可续办的擦除回执。见[存储层逐记录擦除](durable-memory-host.md#存储层逐记录擦除)。
- `get()` 按 scope 绑定：调用方声明目标 scope，scope 不符时返回空 optional，与
  「记录不存在」不可区分（返回 `ScopeDenied` 会让按 id 读取成为跨 scope 存在性
  预言机）。`get()` 不过滤生命周期——Tombstone 表示「不再参与检索」而非删除，
  tombstoned / superseded / expired 的记录行在其自身 scope 内仍可按 id 读取，供
  审计与保留期工作。宿主需要「这条记忆被忘记」时必须调用 `erase()`，不能用
  Tombstone 替代（见 [DEC-057](../decisions/DEC-057-scoped-memory-read-and-apply-check-order.md)）。
- per-kind 策略表（设计 §6.3）：`MemoryKindPolicy` / `memory_kind_policy()` 给出每个
  `MemoryKind` 的默认 TTL、最低验证等级、允许的 scope 与检索腿。
  `check_memory_kind_policy()` 是写入门：验证不足返回 `InvalidRecord`，kind 与 scope
  不匹配返回 `ScopeDenied`；带 `source_namespace` 的记录由导入契约管辖，不受该门约束。
  `memory_default_expiry()` 给出按 kind 折算的默认到期时间。见
  [DEC-059](../decisions/DEC-059-memory-kind-policy.md)。
- Claim key（设计 §13.5）：`MemoryClaimKey{key, value, keyed}` /
  `memory_claim_key(statement)` / `memory_same_claim(lhs, rhs)` /
  `memory_normalize_claim_key(text)`。statement 在第一个 `=` 处切分，左边是主语、右边
  是断言值；不含 `=` 时 statement 自己就是主语。主语与值都做归一化（去首尾空白、内部
  空白折叠、ASCII 大小写折叠），所以 `volume=30`、`volume = 30` 与 `VOLUME=30` 是同一
  个 claim，而 `volume=30` 与 `volume_level=high` 是两个。规则是词法的：Core 不做推理，
  措辞不同但意思相同的 statement 仍是两条 claim。
- `MemoryQuery::claim_key`（可选）：按归一化主语的**硬**过滤，与 scope 白名单同级，在
  排序与多样性裁剪之前收窄候选集。冲突检测用它找出「同一个主语」的全部记录——子串
  匹配表达不了这件事（`volume=` 不是 `volume = 30` 的子串）。存储按
  `memory_claim_key(statement).key` 比较，调用方用 `memory_normalize_claim_key()`
  归一化自己的主语。被 claim key 收窄的查询不再套用每 (scope, kind) 组的多样性上限。
  见 [DEC-061](../decisions/DEC-061-memory-claim-key.md)。
- `MemoryQuery::record_id` 可在已授权的 scope 内按持久记录 ID 精确检索。SQLite 在构建
  候选集时使用主键过滤，应用查询的状态、有效期参数和擦除屏障。与面向取证的 `get`
  一样要求明确 scope。见 [DEC-134](../decisions/DEC-134-current-skill-procedure-recall.md)。
- `IMemory::apply_add_with_legacy_identity` 接收带新身份的 `Add` 和对应旧记录、旧 mutation
  ID。SQLite 在同一事务处理旧回执与新写入。默认实现提交旧身份以兼容已有后端。实现
  此接口的自定义后端需遵守 [DEC-135](../decisions/DEC-135-scoped-skill-procedure-writes.md)
  的归属、保留与幂等规则。
- `MemoryQuery::recovery_lesson_key` 在一个当前授权 scope 内按工作流、IR 摘要和完整失败键
  查已核验的 `RecoveryLesson`。SQLite schema 1.8 在裁剪候选前匹配这些字段。省略步骤
  字段时匹配记录中相应的空值。见 [DEC-136](../decisions/DEC-136-exact-recovery-lesson-recall.md)。
- `SkillEnvironment` 是供宿主使用的技能范围，允许 `Procedure`、`SkillHint` 和
  `RecoveryLesson`。Memory 记录 schema 1.6 支持该范围，SQLite 沿用范围前导索引。
  Memory 记录 schema 1.7 支持为推断关系保留前序发言作为补充证据。见
  [DEC-161](../decisions/DEC-161-social-relationship-reference-evidence.md)。
  宿主按 `skill_environment_scope` 生成的范围擦除，见
  [DEC-139](../decisions/DEC-139-environment-scoped-skill-memory.md)。
- Memory **记录** schema 1.8 增加社会来源 `reported`（他人转述），与 `inferred` 一样
  保持 `Unverified`；`self-reported` 的 `Observed` 表示观察到本人发言。首条来源事件
  参与断言身份，转述、推断和有向关系可另附不重复的证据事件。未改变 SQLite 表结构。
  见[记忆智能体的 Record 提案](memory-agent.md#模型候选策略与兼容性)和
  [DEC-298](../decisions/DEC-298-memory-continuity.md)。
- Memory 记录 schema 1.9 为模型选记增加 `importance_assessment`。版本 1 保存已知的 `uniqueness` 和
  `mira_relevance`，只有两项都在 `[0,1]` 内才写入数值 `importance`。缺分仍能读取，内存和 SQL 列的
  0.5 仅供检索。旧记录和原生记录沿用原标量。SQLite 表版本维持 1.16。
  [容量回收](../decisions/DEC-116-bounded-sqlite-memory-files.md)检查记录文档与列值，缺分时暂停按分删除。
  回收受阻时，`apply()` 返回 `ResourceExhausted`，附原因、四文件占用、目标与相差字节数。
- 受管存储内部的 `IMemoryScoreStore` 按运行实例和记录号分页。`pending_scores` 只读取未齐分且仍有效的本地选记，空页也要采用返回游标，空 ID 表示下轮从头扫描。`finish_score` 只允许补缺，返回 `true` 表示提交，`false` 表示已齐分、版本或来源变动、过期或消失等无需提交的情况。冲突分量、范围受限、取消、超时和存储失败返回错误。续评不算召回命中。见[续评契约](memory-agent.md#长期缺分续评)。
- 保留期清扫（设计 §16.4）：`IMemoryRetentionSweep::sweep(MemorySweepOptions)` 是存储
  所有者的跨 scope 入口，独立于每个方法都绑定 scope 的 `IMemory`。
  `MemorySweepOptions{max_records, max_versions, deadline}` 给出这一趟的上限；一趟在
  上限处停下并报告 `more_pending`，宿主继续跑下一趟。结果沿用 `MemoryCompactionResult`，
  另带三个字段：`more_pending`、`scopes_swept`、`erasures_failed`。
  保留期清除失败整体回滚（savepoint）并计数，不把 scope 挡在 Context 之外——那是隐私
  删除的规则；被 hold 的 scope 不参与清扫，清扫也不释放 hold。见
  [DEC-062](../decisions/DEC-062-memory-retention-sweep.md)。

## memory_embedding.hpp：向量腿的生产者与投影

向量腿需要生产者与投影两个宿主边界，Core 不做推理（与 `IModelProvider`、
`IContextEmbedder` 同一分工）。每个向量携带其生产者身份（DEC-111）：

- `EmbedderId` / `MemoryEmbedding`：向量身份与结构化查询向量
  （`MemoryQuery::query_embedding` = `MemoryEmbedding{values, embedder}`，二者必须
  配对出现）。
- `IEmbeddingProvider`：`embedder_id()` 声明生产者身份；`embed(text)` 产出一个向量；
  `embed_batch(texts)` 默认逐条循环，有批量 API 的宿主可覆写。结果按输入顺序返回。
- `IMemoryEmbeddingIndex`（投影）：`index_embedding(record, embedder, vector)` 写入、
  `has_embedding(record, embedder)` 探测、`index_lag(embedder)` 统计缺少**该身份**
  向量的活记录、`clear_embeddings(embedder)` 按身份清空。没有向量腿的存储不必实现它；
  查询契约仍然报告 index lag。一条记录同时只保存一个向量，新身份写入重新归属。
- `MemoryEmbeddingIndexer`（驱动）：`index_record(record)` 为一条记录产出并写入向量；
  `repair(memory, scope, options)` 做一次有界修复，把该 scope 内尚无该身份向量的活记录
  补齐，返回 `MemoryEmbeddingRepairReport`（scanned / repaired / failed / ineligible /
  index_lag）；`embed_query(text)` 产出携带身份的查询向量。

规则：

- **身份守卫**：余弦腿只在同一 `EmbedderId` 内比较；跨身份失配计入
  `MemoryQueryQuality` 的向量错误并降级（配置错误可见，绝不混算两种几何）。身份由
  canonical descriptor 确定性派生，换模型/换 endpoint host 自动换身份、旧向量如实计入
  lag。生产者协议适配见 [模型层](model-agent-loop.md) 的 `embedding_provider.hpp`。

规则：

- **kind 决定是否值得嵌入**：策略表把结构化 kind 排除在语义召回之外，驱动对这类 kind
  拒绝 `index_record()`、在修复 pass 中计数跳过——不为没有查询会用的向量花模型调用。
- **失败只降级**：生产者失败或写入失败时，投影保持缺口，exact / lexical 腿继续回答，
  记录仍是权威源，下一轮修复重试。
- **投影是 statement 的投影**：statement 改变或记录离开活跃面时，存储丢弃旧向量，记录
  重新计入 index lag，不用上一版文本回答语义查询。
- **不接写入热路径**：宿主在自己的 Executor worker 上驱动索引与修复。


## sqlite_memory_store.hpp：SqliteMemoryStore（`Mira::state_store`）

`IMemory` 的 SQLite/WAL 参考后端（`SqliteMemoryStoreOptions`，含 `RetrievalWeights`）：

- 混合检索三腿：exact（`exact_terms`，强制过滤：声明的查询只返回逐字包含全部词
  的记录，无论是否有记录满足）、FTS5（`text`，单元逐个加引号、以 OR 匹配并按 bm25
  排序，操作符注入被拒绝；见[确定性文本原语](#text_segmentationhpp确定性文本原语)）、
  有界 cosine 向量腿（`index_embedding()` 维护，投影可重建）；合并去重、多样性与
  token packing。多词查询因此返回共享任一词或词组的记录，需要全词命中的调用方
  使用 `exact_terms`。查询超过 128 个单元时只匹配一个子集，结果置 `degraded` 并在
  `note` 中说明（[DEC-147](../decisions/DEC-147-lexical-segmentation-and-query-composition.md)）。
- **融合模式**（DEC-112，默认经 DEC-113 修订）：`SqliteMemoryStoreOptions::fusion`
  默认 `ReciprocalRank` = weighted-RRF（FTS+cosine 排名投票，k=60，候选集内
  min-max 归一化）叠加先验项——词面序不被向量腿翻转，先验只做次级信号；无查询
  向量时保持词法腿的相关度顺序。`WeightedSum` 保留为显式 opt-in（历史加权混合
  形态）：它把先验线性叠加，与 RRF 同序只在词法差距大于先验差距时成立。
  `RetrievalWeights`（含 `importance`，默认 0.0）经 options 配置。
- **结构化元数据**（schema 1.3，纯加法迁移）：`MemoryRecord.labels`（≤16×64 字节，
  any-of 硬预过滤 `MemoryQuery::labels`）与 `importance`（[0,1] 中性默认 0.5）。
- **社交画像字段**（SQLite schema 1.4，新增部分索引）：`MemoryQuery::social_attribute_field`
  在单个授权 `SocialObject` scope 内按字段、有效时点和记录时点过滤，保留各条断言的
  独立来源。使用方式见[宿主接入](durable-memory-host.md#社交画像字段)。
- **来信的当前画像**：[B05-03](../plans/b05-memory.md) 对单个已绑定 `SocialObject` 使用
  `text` 查询当前 `SocialAttribute`，不带向量、历史时点或精确字段。画像不进通用 FTS5；
  在该对象的候选内按字段、来源类型、报告者取最新生效、最新记录的断言，时间并列者保留。
  字段或陈述与来信共享任一 `CoarseUnits` 单元才参与排序；无匹配返回空，不遍历关系。
  例如 `What is my team?` 可命中字段 `team`，无需来信包含陈述 `cobalt`。
- **社交关系断言**（SQLite schema 1.5，新增关系及端点索引）：
  `MemoryQuery::social_relationship_predicate` 在一个已授权的有向关系 scope 内按谓词与
  时点过滤。对象擦除会清理两端关系，端点处于待擦除时关系访问封闭。
  见[宿主接入](durable-memory-host.md#社交关系断言)。
- **社交环境擦除**（SQLite schema 1.6）：`social_environment_scope` 只用于整个环境的擦除，
  按租户和环境读取画像及关系的清理目标。环境擦除待完成时范围内的画像与关系读写封闭。
  见[擦除恢复](durable-memory-host.md#社交记忆擦除恢复)。
- **结构化世界事实**（SQLite schema 1.7）：`lookup_world_fact` 按精确环境或应用 scope、
  实体 ID 和属性定位观察，独立处理有效时间与记录时间。观察缺失、过期或歧义时返回
  重新观察信号。见[宿主 API](durable-memory-host.md#世界事实的新鲜度)。
- **词法索引文本**（SQLite schema 1.9）：`memory_fts` 行保存语句的索引文本，即
  [确定性分词](#text_segmentationhpp确定性文本原语)产出的词与汉字单字。旧库打开时
  按已索引的记录重建全部 FTS 行，记录本身不变。
- **实际使用投影**（SQLite schema 1.11）：受信任宿主在模型调用返回后将 `MemoryUseReceipt`
  传给 `record_memory_use()`。结果区分已入账、重复与跳过，操作超时后可以用原回执重试。
  `memory_usage(scope, record, version)` 读取获准精确范围内的当前有效版本，返回次数与
  最近使用时间。版本过期或范围不符时返回空，擦除封闭以错误报告。存活版本从零计数。
  见 [DEC-187](../decisions/DEC-187-durable-memory-usage.md)。
- **已确认重要性**（SQLite schema 1.12 起）：`memory_value(scope, record, version)` 在同一
  读快照返回可选的确认值及其来源、使用次数与最近使用时间。确认值为空表示缺少证据支持的
  评估，数值 `0` 是有效确认。世界事实使用[验证事件入口](durable-memory-host.md#确认世界事实的重要性)
  的 `EventId`。不再从部署者的输入确认偏好重要性。
- **存储范围擦除**（SQLite schema 1.14）：`erase_scope()` 为已授权 User 或 Session 范围
  持久登记操作、关闭待擦除范围并返回可重放的原计数。见
  [整范围擦除回执](durable-memory-host.md#整范围擦除回执)。
- **近重去重**（`near_dup_threshold`，store 默认关、接线器默认 0.85）：排序后
  top-64 内按查询身份嵌入余弦抑制过阈候选，`MemoryQueryQuality::dedup_suppressed`
  计数；无向量候选豁免，阈值按 embedder 实测标定。
- FTS 的 512 条额度和向量的 `max_vector_scan` 在已做 scope、生命周期、敏感度与 claim
  过滤的候选 ID 集合内消耗，其他 scope 不会占用额度。候选池仍最多取 scope 内最新
  4096 条，并非任意规模的全历史召回保证。部署、重启示例及剩余索引缺口见
  [持久记忆宿主接入](durable-memory-host.md)。
- 向量索引损坏或维度失配按 index lag 降级为 exact/FTS，不阻塞控制面
  （`index_lag()` / `clear_embeddings()`）。
- 生命周期语义与 `SqliteCheckpointStore` 相同：单 writer、`open()` 显式迁移、宿主线程
  `close()`、Executor 长寿命（见[事件页](events-recovery.md)）。
- `apply()` 的 `Update`/`Supersede`/`Tombstone` 先判定目标记录 scope、再比较
  `expected_version`：跨 scope 调用方在版本正确与否时得到同一个 `ScopeDenied`，
  避免用错误码差二分探测版本；同 scope 内版本不匹配仍返回 `VersionConflict`。
- 幂等台账（`memory_mutations`，schema 1.1）记录每个条目的归属 scope。重放只在该 scope
  内被承认：跨 scope 复用 `mutation_id` 返回 `ScopeDenied`，不披露条目指向的记录 id 与
  版本。1.0 → 1.1 的显式迁移在 `open()` 时完成：加列后从存活记录与擦除审计轨迹回填归属；
  归属无法确定的历史行保持拒绝。见
  [DEC-058](../decisions/DEC-058-mutation-ledger-scope-binding.md)。
- per-kind 策略的存储侧落地：写入时按 kind 补齐默认 TTL（记录未声明 `expires_at` 时），
  Supersede / Tombstone 关闭 claim 时清空到期时间——退役行改由 `purge_horizon` 与版本
  保留窗口处置，双时态 as-of 链条不被 TTL 截断。查询声明 kind 时只运行这些 kind 都
  声明可用的检索腿：结构化 kind（Episode / Procedure / RecoveryLesson / SkillHint）不
  参与嵌入相似度召回，`MemoryQueryQuality::semantic_leg_withheld` 报告该事实（不是
  降级）。
- 向量投影：存储同时实现 `IMemoryEmbeddingIndex`，宿主可用 `MemoryEmbeddingIndexer`
  把 `IEmbeddingProvider` 的产出写入投影。statement 改变或记录离开活跃面时旧向量被
  丢弃，记录重新计入 index lag。schema 1.2 为投影加 `embedder` 身份列（DEC-111）：
  1.1 → 1.2 迁移在 `open()` 时清空无身份旧向量（投影可重建，lag 如实回升），余弦腿
  跨身份失配计入向量错误。
- claim key 过滤：`MemoryQuery::claim_key` 声明后，存储在排序与多样性裁剪之前按
  `memory_claim_key(statement).key` 收窄候选集；该查询不再套用每 (scope, kind) 组的
  多样性上限，因为调用方点名了一个主语。claim key 不是存储列，查询时现算，不需要
  迁移。
- 跨 scope 清扫：存储同时实现 `IMemoryRetentionSweep`，`sweep(options)` 是有界的一趟
  保留期清扫（到期清除、版本历史裁剪、越过 `purge_horizon` 的墓碑清除），跨全部 scope。
  清除失败整体回滚并计入 `erasures_failed`；被 hold 的 scope 不参与清扫，其 hold 也不
  被清扫释放。只读诊断模式下清扫返回错误。
- 版本是存储侧的事实：读回的记录带的是存储自己的版本号（乐观并发的令牌），不是调用方
  写进来的那个——否则一次读改写会拿着过期版本号去比对，凭空撞上 `VersionConflict`。

## hybrid_retrieval_wiring.hpp：混合检索一呼式默认接线（DEC-113）

DEC-111/112 检索能力的默认装配面。配置是纯 struct `HybridRetrievalConfig`（两条
provider 腿的 endpoint/model、共用 `credential_secret_name`——仅 SecretRef 名，
deadline、store 侧 `fusion`（默认 `ReciprocalRank`）与 `near_dup_threshold`
（默认 0.85，bge-m3 标定值；换 embedder 须重标定，0 = 关））；每条腿仅在
endpoint 与 model 成对出现时生效，双腿皆缺被 `validate()` 拒绝。

- `hybrid_retrieval_store_options(config, base)`：**open() 之前**调用，把融合模式
  与近重阈值写入 store options（值在 open 时由既有校验兜底）。
- `wire_hybrid_retrieval(config, transport, index*, agent*)`：**open() 之后**调用，
  返回 `HybridRetrievalStack`（持有 `OpenAiCompatibleEmbeddingProvider`、
  `OpenAiCompatibleReranker`、`MemoryEmbeddingIndexer` 与 `embedder_id` 观测字段；
  未配置的腿为空）。校验完全前置：两条 Profile 全部构建并验证通过后才执行不可逆
  的 `set_recall_embedder`，失败的调用对 agent 零触碰。HTTP 栈由宿主注入
  `IHttpTransport`（Core 不做 socket）；`index`/`agent` 任一可为 null 跳过对应面。
  store 必须后亡于 stack（indexer 持有引用）。
- `HybridRetrievalStack::schedule_embedding_repair(supervisor, memory, scope, options)`
  与 `schedule_context_rerank(supervisor, query, candidates)`：便捷路由，直接转发
  supervisor 既有路径（Deferrable / Interactive）；腿未接线时解析为
  `InvalidArgument`。250ms recall 路径不挂 rerank（DEC-112 纪律）；Layer 2 生产链
  整合另立维护轮。
- 内部验证：[混合召回接线](../../tests/m4/m4_hybrid_wiring_test.cpp)及[重排](../../tests/m18/m18_context_rerank_test.cpp)。

## text_segmentation.hpp：确定性文本原语

纯函数：无 locale、平台、词典或全局状态，同样的字节在每个平台上给出同样的结果。
进程内词法腿与两个耐久 FTS5 索引共用这一份实现，所以口径一致（[DEC-147](../decisions/DEC-147-lexical-segmentation-and-query-composition.md)）。

- `truncate_utf8(text, limit)`：不超过 `limit` 字节且止于码点边界的最长前缀。
  有界副本不会把多字节字符切开；`limit` 不小于文本长度时原样返回。
- `segment_lexically(text, units)`：把文本切成带类型的单元——`Word`（以空格分词的
  文字的字母数字连续段，ASCII 字母折叠为小写）、`Character`（一个汉字或假名）、
  `Bigram`（相邻两个汉字或假名）。分词前全角 ASCII 转半角，零宽字符与变体选择符
  删除，非法 UTF-8 字节按分隔符处理。
- `lexical_index_text(text)`：`IndexUnits` 以单个空格拼接，是耐久 FTS5 索引保存的
  文本。

| 单元集合 | 内容 | 用途 |
| --- | --- | --- |
| `IndexUnits` | 词 + 字 | 耐久 FTS5 索引保存的文本 |
| `MatchUnits` | 词 + 字 + 相邻两字 | 组成查询的匹配表达式 |
| `CoarseUnits` | 词 + 相邻两字；单字自成一段时取该字 | 集合与多重集合重叠：进程内词法腿、`TokenOverlapContextReranker` |

```cpp
const auto units = mira::segment_lexically("重启 docker 服务", mira::LexicalUnits::CoarseUnits);
// units: "重启"、"docker"、"服务"
const std::string indexed = mira::lexical_index_text("我想知道北京的天气怎么样");
// indexed: "我 想 知 道 北 京 的 天 气 怎 么 样"
const auto bounded = mira::truncate_utf8("北京x", 5); // "北"：切点落在"京"内部，回退到它的起点
```

不变量：

- 单元按文本顺序产出；同一个起点先出字，后出以它开头的两字。
- 没有单元是空的，或含空白、双引号：单元放进加引号的 FTS5 词项总是安全的。
- 非 ASCII 字母的大小写与变音符号不在此归一化，`unicode61` 在 FTS5 一侧按自己的
  规则处理。进程内腿与 FTS5 腿对带变音符的西文因此口径不同。
- 不用空格分词的非 CJK 文字（如泰语）整段是一个词。
- 函数不失败，也没有 Executor 路由：纯 CPU，每条记录微秒级。

## extraction_model_provider.hpp：记忆抽取的模型供给面（DEC-114）

`IConsolidationModel`（模型辅助候选提取，memory_consolidation.hpp）的 provider 适配器
与一呼式装配。适配器只做形状与引用绑定——信任门（`model_assisted` 强制、
HumanConfirmed 剥离、注入标记、claim-key 冲突、审批闸门）单源在 `consolidate()`
管道内。

- `ExtractionModelOptions`：候选上限（16）、转录事件上限（64，取前 N 确定性截断）、
  语句/载荷字符界、deadline、`max_output_tokens`、`degrade_on_error`（默认 true：
  provider 失败/取消/超时/畸形输出一律返回空候选集，确定性抽取照常生效；false 时
  抛出，走 Record job 的异常→失败 Result 通路）。
- `ProviderConsolidationModel : IConsolidationModel`：ctor `(IModelProvider&, options)`
  （非持有，镜像 ProviderSemanticConsolidator）。`propose()` = 编号事件转录
  `[i|seq=N] <type>:<payload>` + 固定 system 指令（只从事件提炼、必引用支撑事件）→
  StrictJsonSchema 输出契约（`candidates:[{kind(<7 类 kebab 枚举>), statement, sources,
  confidence}]`）→ 单次 infer → fail-closed 解析：未知名/空语句/引用越界逐候选丢弃
  （不修复）、超上限确定性截断、evidence 绑定被引用事件 id。
- `ExtractionSupplyConfig` + `wire_extraction_supply(config, transport)`：校验前置装配
  `ModelProfile`（text + strict_json_schema 声明、`store=false`）→ provider → 适配器，
  返回 `ExtractionSupplyStack`。两条供给面一个装配：`stack.model()` 供
  `MemoryConsolidator{policy, &stack.model()}` 直驱；`stack.agent_processor(executor)`
  返回 `make_model_memory_agent` 装配的 `MemoryAgentProcessor`（每次调用在共享
  transport 上新建 provider），覆盖 MemoryAgentService Record/Compress 路径。
- **无默认行为翻转**：无模型路径原样保留且仍是缺省；模型供给是宿主 opt-in。
- 抽取供给的内部验证见 [M4 测试](../../tests/m4/m4_extraction_supply_test.cpp)。

## content_markers.hpp

`default_forbidden_content_markers()` / `default_injection_content_markers()` 返回
ContextIndexPolicy、ConsolidationPolicy、ConsolidationOptions 与 ContextCurationOptions
使用的默认词表（[DEC-081](../decisions/DEC-081-context-marker-and-error-reuse.md)）。
每次调用返回独立可修改的 vector，顺序及既有词条不变；修改一份配置不会改变其他
配置。函数同步、可并发调用，不做 I/O、不启动 Executor 任务，允许标准分配异常传播。

匹配是子串检查：正文与 marker 均只折叠 ASCII A–Z，非 ASCII 字节和嵌入 NUL 原样
保留，不按 locale 或 Unicode 大小写转换。所有这些 policy 均拒绝空 marker；空
vector 仍是合法显式配置。Memory 原先漏拦的自定义大写 marker 现在会被匹配，空
marker 改为 InvalidMutation 配置错误，在模型调用或存储访问前返回。

禁止内容检查覆盖所有 Memory 候选；注入检查仍只覆盖其 model_assisted 候选。
共享词表不改变 Context 各面自己的语句准入，也不替代 scope/ACL、验证等级或人工审批。
词表仅是确定性内容过滤的一层，不是完整的敏感信息识别器。

```cpp
#include <mira/content_markers.hpp>
#include <mira/memory_consolidation.hpp>
#include <utility>

int main() {
    auto markers = mira::default_forbidden_content_markers();
    markers.emplace_back("ORG_TOKEN=");
    mira::ConsolidationPolicy policy;
    policy.forbidden_markers = std::move(markers);
    const auto valid = policy.validate();
    if (!valid) return 1;  // Reject invalid configuration before any external work.
    return 0;
}
```

## verified_fact.hpp：宿主显式提交事实

`VerifiedFactPublisher(runtime, session, scope, events, acquire, limits)` 是同步、有界
协议，由宿主在 Executor 管理的任务中调用 `publish(claim, context)` 并消费 future。
它不拥有 Executor，也不自动将任务智能体的效果确认或 `done` 转为事实。
`VerifiedFactClaim` 必须有稳定 publication_id、task/两级 epoch、非空 key/value、
ObservationRecorded 引用及载荷 SHA-256、verifier、有效区间（最长一天）。
发布范围可选 Environment、Application、User 或 Session。Session 取当前租户与来源会话的
`memory_session_scope`。默认结算 Record 将该观测写入同一范围，归类为 `EnvironmentFact`。
该范围要求发布者和读取者支持 [DEC-263](../decisions/DEC-263-record-session-verified-task-observations.md)。

宿主注入 IVerifiedFactLease：独立验证命题并持有任务、主体权限、scope、epoch 与
取消的保留门直到 append 完成。Core 验证元数据不能代替语义验证。取消必须
经同一个 owner 门序列化；并发翻转 probe 不是原子抢占，提交后取消不回滚历史。
无 store/authority、无事实、错误来源/身份/摘要/时序、过期、cancel/deadline 返回
明确错误。扫描预算计入所有 session 事件，分页不前进/跨 session 为 DataLoss。
新事实使用 Critical/ProcessCrash；回执身份、序号和 achieved 均检查。错误可能出现在
append 后；重试必须复用原 ID 与内容，不能换 ID。异常摘要不带原始异常或 claim 正文。

`parse_published_task_fact` 只读严格 v1，`PublishedTaskFact::valid_at` 检查期限。
MemoryConsolidator 对新记录要求精确 scope 和当前有效期，仍使用既有审批/ACL；
无期限旧记录兼容不意味着得到新保证。私有检查点只接受 3.0，见[恢复投影](events-recovery.md)。
事实校验见[契约测试](../../tests/contract/verified_fact_test.cpp)，固化和检查点重开见
[进程测试](../../tests/m4/m4_restart_probe.cpp)。测试夹具不是生产授权策略。

## memory_consolidation.hpp

设备循环 `LoopSettled/Completed` 和会话循环 `ConversationSettled/Answered` 可产生
以原事件为证据的 `Observed` Episode。结构化信封须与事件任务归属一致。历史平面
`LoopSettled` 保留既有行为。`ConsolidationEntry::kind` 表示管线处置的候选类型。
见 [DEC-158](../decisions/DEC-158-loop-settlement-memory.md)。

Verified Event 到 Memory candidate 的确定性管道：

- `MemoryConsolidator::consolidate(store, events, scope, now)` 产出
  `ConsolidationReport`（`CandidateDisposition` 含重复 no-op、禁止内容与注入拒绝、
  按策略可选的待审批候选）；`ConsolidationPolicy` / `IConsolidationModel` 控制
  可选的模型辅助路径，但模型文本不能绕过 policy、scope 与 authority 校验。
- `MemoryConsolidator::consolidate_candidates(store, candidates, scope, now)`（M23）：
  对预先抽取的候选执行与 `consolidate()` 相同的策略管线（不做事件抽取、不挂模型
  钩子，候选 provenance 由调用方负责）；重复判定要求已存副本验证等级 ≥ 提案等级，
  杜绝验证等级降级。`consolidate()` 即"抽取 + 模型增强 + 本入口"，管线体只有一份。
- `ConsolidationPolicy::approval_required_kinds` 默认为空，可指定需要审批的种类；
  `HumanCorrection` 不走此门。已验证事实不再按 `User` 范围自动生成偏好。
  直接写入和带来源命名空间的候选同样不能写入 `User` 偏好，见 [DEC-304](../decisions/DEC-304-memory-convergence.md)。
- 冲突检测与处置（设计 §13.5，DEC-115 修订）：冲突检索用 `MemoryQuery::claim_key`
  按归一化主语收窄（有界 64 条），Core 侧自己复核主语是否相等，不信任后端的过滤。
  同主语命中集按 `memory_same_claim` 分类处置：
  - 候选来源身份统一以原始 `EventId` 表示。共享准入点会保留首次出现顺序、去除重复
    event ID，并将候选 `evidence` 与 `proposed.provenance` 合并；nil event ID 直接拒绝。
    因而不同候选生产路径不会因为只携带部分来源而丢失证据，模型重复 citation 也不会重复
    计数。
  - **duplicate 族**（key+value 全等）：新独立事件 → `AppendEvidence`（provenance
    幂等合并，版本链不动，`"evidence-appended"`）；验证级别严格更高且有证据 → 原地
    `Update` 晋升（只升不降，HumanConfirmed 终态，`"verification-promoted"`）；否则
    `"duplicate-noop"`。
  - **alternative 族**（同主语不同值）：纪元接续（valid_from 严格更晚 + 验证级别
    不低于在位者 + VerifiedEvent/HumanCorrection/审批背书）→ Supersede；否则
    `PreserveAlternative` 并存（`alternative_of` 链接，`"alternative-preserved"`；
    无界提案覆盖有限纪元为 `"legacy-coexists-bounded"`）；并存数达
    `max_alternatives_per_claim`（默认 4）→ `"alternative-cap-reached"`。模型候选
    永不取代权威主张。
- 截断可见化：`ConsolidationReport.candidates_examined` 为截断前全量，
  `candidates_truncated` 报告 `max_candidates_per_run` 超限数量（不再静默丢弃）；
  `ConsolidationEntry.incumbent` 标识该条目作用的在位主张。

上下文管理与检索的内部验证见[离线验证索引](offline-composition-hosts.md)。

FileEventStore v1 恢复出的 UnavailableLegacy flat fact/Completed episode 批次会被
MemoryConsolidator 明确拒绝，不将缺失时间回填为 now；带持久化验证时间的新事实
协议仍可消费。时间来源与迁移边界见
[文件日志 v2](../compatibility/file-event-log-v2.md)。

## provider_continuation.hpp

Provider 专属优化的受限生命周期：`ContinuationCache.store()/lookup()` 以
`ContinuationBinding`（provider/profile/conversation/task/session/epoch/schema/policy/TTL
绑定矩阵）为键；`ContinuationInvalidation` 枚举描述失效原因。切换 Provider、取消或进程恢复后缓存失效，
且始终可由本地 checkpoint 重建。
`ExactCountGate`/`IFinalTokenCounter`（`profile_supports_exact_count()`）约束 exact
token count 能力门与降级路径。

## context_memory_supervisor.hpp：ContextMemorySupervisor

Context/Memory 操作的 Executor 监督者（M4-16）：

- `SupervisorConfig` 配置容量；操作按 `SupervisedOpClass`（`Critical` / `Interactive` /
  `Deferrable`）分类调度：checkpoint 写入与 Erasure 是 Critical（不可静默放弃），
  查询是 Interactive，consolidation/GC 可延迟合并。
- 事件名按设计 §20：`ContextBuildStarted/Finished/Failed`、
  `ContextCheckpointRequested/Stored/Failed`、`MemoryQueryStarted/Finished/Degraded`、
  `MemoryMutationProposed/Applied/Rejected`、`MemorySuperseded/Tombstoned`、
  `MemoryErasureRequested`、`MemoryErased`、`MemoryIndexLagged/Rebuilt`、
  `MemoryConsolidationStarted/Finished/Failed`，未识别的标签落到
  `ContextMemoryOperation*` 通用回退。载荷只含 label/类别/结论与计数，不含 memory 正文
  或凭据；存储层不发事件，其审计面是 `memory_erasure_log`。
- `submit(label, op_class, op, outcome_event = {})` 的 `outcome_event` 指定成功时报告的
  事件名（空 = 标签默认名）：路由过的操作因此能报告它造成的**转移**，而不是通用完成
  （supersede / tombstone 见上）。
- 典型用法：`schedule_checkpoint(coordinator, task, session, trigger, now).get()`、
  `schedule_memory_query(store, query).get()`（返回 future，必须消费）。
- 保留期清扫有两个入口：`schedule_retention_sweep(memory, scope)` 清扫一个 scope，
  `schedule_global_retention_sweep(sweep, options)` 跑一趟跨 scope 的有界清扫（设计
  §16.4）。两者都是 Deferrable 类——清扫不阻塞 Task 路径；取消在 shutdown 时以
  `Cancelled` 错误结算 future。
- 向量投影修复：`schedule_embedding_repair(indexer, memory, scope, options)` 跑一趟
  有界修复（设计 §14.4/§17 的显式 maintenance task），Deferrable 类。修复 pass 的
  结果同时进事件面：投影仍落后时发 `MemoryIndexLagged`（带 lag 计数），真的重建了才发
  `MemoryIndexRebuilt`（带 repaired / failed / ineligible 计数）——设计 §20 的记忆面
  事件口径，见
  [DEC-064](../decisions/DEC-064-memory-event-surface.md)。
- `begin_shutdown()` 返回 `SupervisorShutdownReport`（含 `critical_drain_complete`），
  按固定顺序停 producer、结算 Critical、回收 worker；`SupervisorToken` 是可移植的
  取消令牌。
- 独立进程验证见 [M4 重启测试](../../tests/m4/m4_restart.cmake)。

## context_retrieval.hpp：Layer 1 检索召回（M17，DEC-032 Stage B）

共享数值边界 `embedding_math.hpp` 提供纯函数
`embedding_cosine_similarity(span<const float>, span<const float>) -> optional<double>`。
空向量、维度不匹配、非有限值或零范数返回 nullopt；有效负相关保留为数值，两个
检索调用方仍只接受非负候选。零向量不再作为 Context 的 0 分候选，全部比较无效时
按既有质量语义降级，exact/lexical 或 FTS 回退继续有效。
SQLite blob 经复用的对齐暂存解码后使用同一函数，不改 ACL、profile、融合或预算规则
（[DEC-077](../decisions/DEC-077-shared-embedding-similarity.md)）。

输入 span 由调用方持有，调用期间不得并发修改；函数同步、无状态且不创建 Executor
任务。下面是可编译的最小消费路径，nullopt 表示应撤下向量比较、由宿主选择关键词回退：

```cpp
#include <mira/embedding_math.hpp>
#include <array>

int main() {
    const std::array<float, 2> query{1.0F, 0.0F};
    const std::array<float, 2> candidate{0.0F, 1.0F};
    const auto score = mira::embedding_cosine_similarity(query, candidate);
    if (!score) {
        return 1; // No valid comparison; choose a non-vector fallback.
    }
    return *score >= 0.0 ? 0 : 2; // The caller owns the retrieval threshold.
}
```

Cold History 重新进入模型请求的召回通道；只负责候选，排序终局归 Stage C 重排、
token/safety 准入归 Layer 0 `StandardContextManager`（语义组件无准入权）：

- `ContextIndexAsset`/`ContextAssetKind`：可索引对象覆盖三类资产——DEC-016 会话
  投影的窗口段（`segment_conversation()` 确定性切分，文本有界、provenance 透传、
  确定性资产 id 支持幂等重建）与 DEC-029 Episode/Lesson 声明面（净化标识符文本）。
  会话资产持有 session、学习资产持有 MemoryScope——ACL 恰好一方，默认拒绝。
- `IContextEmbedder`（外部供给契约，Core 无实现）+ `ContextEmbedding`
  （向量 + profile id）：向量供给沿用 `MemoryQuery::query_embedding` /
  `index_embedding` 语义——embedder 是供给方不是存储权威；供给失败只降级向量腿。
- `IContextRetriever::retrieve(ContextQuery, RetrievalBudget)`：
  `InMemoryContextIndex` 参考实现为进程内三腿混合——exact（逐字子串、强制过滤）、
  词法（`CoarseUnits` 覆盖率，即词与相邻两字；FTS5 的进程内替身，与耐久索引
  同一份分词实现；耐久部署仍走 `IMemory` 三腿）、向量
  （有界线性 cosine 扫描）。`MemoryQueryQuality` 复用：逐腿运行/降级、
  `index_lag`、`deadline_exceeded` 部分结果；查询与预算带 `top_k`/`token_budget`/
  `deadline`/`max_vector_scan` 上界（RULE-08）。
- 失效与重建（RULE-07）：索引是可重建投影——同一资产 id 水位前进使旧 embedding
  失效（`index_lag` 上升直至重供给）；同水位内容变化、水位回退、禁止标记
  （`ContextIndexPolicy.forbidden_markers`，与 `ConsolidationPolicy` 同源）一律
  fail-closed 拒绝注册。
- `context_item_from_candidate()`：候选到 P4 `RetrievedMemory` `ContextItem` 的纯
  转换（authority 恒为 `RetrievedMemory`，RULE-09），随后由
  `StandardContextManager` 统一裁决。
- `ContextMemorySupervisor::schedule_context_retrieval(retriever, query, budget)`
  （Interactive）承载 Executor 路由；`begin_shutdown()` 后提交被拒绝。
- 候选 JSON 契约 `mira.context.candidate.v1`（`context_candidate_to_json`/
  `from_json`，DEC-002 版本纪律）。

## context_rerank.hpp：Layer 2 重排（M18，DEC-032 Stage C）

检索 Top-K（30~100）到模型请求候选（5~20）的可选收敛层；只重排/截断，不扩大
成员资格、不触存储、不改 Layer 0 准入权威：

- `IContextReranker::rerank(query, candidates)`：返回
  `RankedContextItem`（候选原样携带 + `rerank_score`/`fused_score`/`retrieval_rank`），
  截断到 `ContextRerankConfig::max_output`（默认 20）；空输入闭合空结果；错误
  表示「重排不可用」，调用方按设计降级为检索序 Top-K，无部分输出。
- `TokenOverlapContextReranker` 确定性参考实现（无模型）：查询/候选文本按
  Layer 1 同款分词取 `CoarseUnits`（词与相邻两字，[DEC-147](../decisions/DEC-147-lexical-segmentation-and-query-composition.md)），重排分为
  查询单元覆盖 F1 加 `exact_terms`
  逐条 verbatim 加成；`ContextRerankWeights`（默认 0.60/0.40）做集合内 min-max
  融合（全等集合取 0.5），同分保持检索序——融合不整替 Layer 1 排名语义。
  真实 cross-encoder 模型经供应链复核后作为宿主注入实现接入，Core 不携带。
- `ContextMemorySupervisor::schedule_context_rerank(reranker, query, candidates)`
  （Interactive）承载 Executor 路由；`begin_shutdown()` 后提交被拒绝。
- 对照证据：[重排对照 v1](../benchmarks/context-intelligence-rerank-v1.md)
  （C1–C4 门禁；确定性供给方口径，非语义质量声明）。

## context_consolidation.hpp：Layer 3 语义固化（M19，DEC-032 Stage D）

会话级语义固化：把跨多条消息才成立的约束、决策、未决线索与偏好候选固化为
`ConversationCheckpoint`——与 `TaskCheckpoint` 并列的 Warm 投影，只经 Layer 0
准入进入模型请求，语义层无准入权（DEC-032 §2）：

- `ISemanticConsolidator::consolidate(segment, options)`：把会话前缀段固化为
  checkpoint 候选；失败表示「无新投影」，调用方保留既有 checkpoint，不返回
  部分结果（设计 §8）。`ConversationSegment.entries`（M19 加法式增补）承载
  逐条目 provenance。
- `ProviderSemanticConsolidator` 参考固化器（经注入 `IModelProvider`，不绑定
  主模型，Core 无模型）：编号转录 + `StrictJsonSchema` 固化 schema 请求；模型
  输出逐语句重新验证——语句/来源计数与字节上界（RULE-08）、`forbidden_markers`/
  `injection_markers` 过滤、置信度下限、引用越界即整条丢弃（不产生 fabricated
  provenance，RULE-09）；deadline 与取消探针经 `ConsolidationOptions` 透传。
- `ConversationCheckpoint`：五元组（`session_id / task_id / task_epoch /
  environment_epoch / through_event_sequence`）、四类语句 + provenance 并集 +
  `generated_by`；`projection_digest()` 排除叙事摘要与置信度（与
  `TaskCheckpoint::narrative_summary` 同纪律）；JSON 契约
  `mira.context.checkpoint.v1`（DEC-002 版本纪律）。
- `commit_conversation_checkpoint`：终态幂等（会话/任务终态后迟到结果丢弃）→
  五元组校验（任一不匹配丢弃候选、保留旧 checkpoint）→ 幂等 NoOp（同水位同
  digest）→ 同水位异 digest fail-closed 冲突 → 提交；`IConversationCheckpointStore`
  参考实现内存有界保留、水位回退拒绝（RULE-07：可重建投影）。
- `context_items_from_checkpoint()`：语句到 Layer 0 候选的纯转换——约束 → P1
  `UserConstraint`、摘要/决策/线索 → P3 `CheckpointSummary`，authority 恒为
  `UntrustedExternalData`（模型媒介派生投影，不得自我提升为 policy）；偏好候选
  不转换，归 `MemoryConsolidator` 人工审批管线。
- `ContextMemorySupervisor::schedule_context_consolidation(consolidator, segment,
  options)`（Deferrable，设计 §7）承载 Executor 路由；取消探针经 supervisor 注入，
  shutdown 在途取消以 `Cancelled` 错误 resolve，`begin_shutdown()` 后提交被拒绝。
- 评估证据：[固化管线评估 v1](../benchmarks/context-intelligence-consolidation-v1.md)
  （D1–D5 门禁；脚本化供给方口径，非语义质量声明）。

## context_working_context.hpp：Working Context 快照（M20，DEC-035 Stage W1）

任务/会话导向的当前状态视图（issue #48 方向的 Stage W1，无模型）：从已提交
`ConversationCheckpoint` 确定性导出的 `WorkingContextSnapshot`——可重建投影
（RULE-07），只经 Layer 0 准入进入模型请求，语义层无准入权：

- `working_context_from_checkpoint(checkpoint, identity, options)`：纯确定性
  投影——checkpoint 的约束/决策/未决线索逐条携带 provenance、真实时序与
  confidence 映射进快照三 section；`identity` 必须与 checkpoint 自身五元组
  戳一致；边界（section 计数、单条字节、provenance 上限）任一超限整体拒绝，
  全有或全无，不产生部分快照（RULE-08）。标记过滤不在投影重复执行：输入是
  已提交 checkpoint（M19 固化阶段强制）。
- `WorkingContextSnapshot`：身份五元组 + 确定性派生 id（同输入重导出同 id，
  RULE-07）+ `state_digest()`（排除 id 与 `created_at`，重建时间不影响身份）
  + `source_checkpoints` 溯源；JSON 契约 `mira.working_context.snapshot.v1`
  （DEC-002 版本纪律）。
- `commit_working_context(store, candidate, live)`：终态幂等（会话/任务终态后
  迟到快照丢弃）→ 五元组校验（任一不匹配丢弃候选、保留已存快照）→ 幂等
  NoOp（同水位同 digest）→ 同水位异 digest fail-closed 冲突（W2 Curator
  非确定性行为的兜底）→ 提交；`IWorkingContextStore` 参考实现会话内水位单调、
  有界保留环，epoch 变化开启新身份链、旧链仍可按水位回查（快照条目携带
  epoch 标注，Layer 0 stale-build 可检测）。
- `context_items_from_working_context()`：快照到 Layer 0 候选的纯转换——约束
  → P1 `UserConstraint`、决策/未决 → P3 `CheckpointSummary`，authority 恒为
  `UntrustedExternalData`（RULE-09，不得自我提升为 policy）；条目 id 由快照
  id 确定性派生且与 checkpoint 条目空间分离（双投影并存可审计）；宿主应择一
  喂给 Layer 0。
- 恢复 = 幂等重导出：空 store 上从最近已提交 checkpoint 重新投影，id 与
  digest 逐字节一致（设计 §10；W1 无持久化格式，volatile store 与 checkpoint
  store 同档）。
- `ContextMemorySupervisor::schedule_working_context_commit(store, checkpoint,
  identity, live, options)`（Deferrable，设计 §8）：确定性投影 + 单调提交在
  一个受监督步骤内完成；Stage W2 将模型介导的 Curator 换到同一路由后方，
  shutdown 语义不变；`begin_shutdown()` 后提交被拒绝。
- 评估证据：
  [working-context 评估 v1](../benchmarks/context-intelligence-working-context-v1.md)
  （W1-G1–G6 门禁；确定性投影口径，不声明 token 收益或语义质量）。

## context_curator.hpp：Working Context Curator（M21，DEC-035 Stage W2）

模型介导的快照维护者（issue #48 方向的 Stage W2；M20 快照契约经加法式 schema
minor 升级到 1.1——新增 `active_tasks` / `verified_facts` / `failed_attempts` /
`important_refs` / `next_actions` 五个 Curator 填充 section 与 `generated_by`
标注，v1.0 载荷继续可读，`goal` 刻意缺席以免复述 Layer 0 P1 任务帧）：

- `IContextCurator::curate(previous, checkpoint, recent_events, options)`：以
  「previous snapshot + 新提交 checkpoint + recent events」为输入产出下一快照
  候选；失败表示「无新投影」，调用方保留已存快照（设计 §9）。`previous` 为
  nullptr 表示新身份链（epoch 失效后）；recent events 不得越过 checkpoint
  水位（候选水位恒等于 checkpoint 水位，同水位不同输入由提交管线冲突分支
  fail-closed 兜底）。
- `ProviderContextCurator` 参考实现（经注入 `IModelProvider`；DEC-036 口径：
  任意可用源模型，含主 Agent 模型，Core 无模型）：三段编号转录
  （`prev:` / `ckpt:` / `event:` 行格式；checkpoint 偏好语句刻意不入转录，归
  Memory 审批管线）+ `StrictJsonSchema` 输出契约
  （`working_context_curation_output_schema()`，根 `confidence` + 八 section）；
  模型输出逐条重新验证——内容/来源上界（RULE-08）、标记过滤、置信度下限、
  引用越界即整条丢弃（RULE-09）；**退化防护**：previous 非空而候选绑定条目
  零 previous 引用时整体拒绝（`degenerate-merge`），富快照不被无 supersede
  纪律的输出覆盖。
- 增量 merge 语义是**指令契约 + 机械校验**：保留 / supersede / 冲突保留由模型
  经引用表达（provenance 随引用继承、`source_sequence` 取被引用输入最小值），
  运行时不执行编辑策略；候选经 `commit_working_context` 既有提交管线落库，
  同水位 digest 冲突保持 fail-closed。
- 候选身份与 W1 同公式（五元组种子派生 id）；`source_checkpoints` 累积链
  （保序去重、保留最近 64）；`generated_by` 记录实际模型 profile。
- `context_items_from_working_context()` 扩展：constraints → P1
  `UserConstraint`，其余七 section → P3 `CheckpointSummary`，条目 id 的
  section 标签互异（不引入新 `ContextItemKind`）。
- `ContextMemorySupervisor::schedule_working_context_curate(curator, store,
  previous, checkpoint, recent_events, live, options)`（Deferrable，设计 §8）：
  curation + 单调提交在一个受监督步骤内完成；取消探针经 supervisor 注入，
  Curator 失败不提交、future 以错误 resolve；`begin_shutdown()` 后提交被拒绝。
- 评估证据：
  [working-context curation 评估 v1](../benchmarks/context-intelligence-working-context-curation-v1.md)
  （W2-G1–G6 门禁；脚本化确定性供给方口径，语义质量与 token 收益声明归真实
  模型轮与 Stage E，RULE-10）。

## context_working_context_auto.hpp：Working Context 自动触发（M22，DEC-035 Stage W3）

Supervisor 驱动的快照链自动维护（issue #48 方向的 Stage W3）：宿主上报信号，
协调器按冻结策略决定「现在刷新 / 等待 / 吸收进在途刷新」，工作仍全部经
`schedule_working_context_curate` 既有 Deferrable 路由——无隐藏后台循环，
每会话链至多一个在途 policy 刷新：

- `evaluate_working_context_trigger(policy, last_attempt, events, current)`：
  纯策略函数——watermark 轴（输入 checkpoint 水位与上次尝试的距离 ≥
  `watermark_interval`，设计 §8 的"token watermark"按序列水位实现，请求体量
  预算留在 `ContextCurationOptions`）优先，其次 event count 轴（宿主上报的
  执行事件增量 ≥ `event_count_interval`）。
- `WorkingContextAutoCurator::on_signal(session, input)`：落账就绪在途 →
  在途则吸收（coalescing，不排队副本）→ 评估策略；燃点还需 checkpoint
  未落库（`through_event_sequence > settled_watermark`，同水位重 curate
  要么 NoOp 要么冲突，均不制造）。checkpoint 空窗期距离与事件增量继续
  累计，新 checkpoint 一到即追燃。返回 `shared_future`，调用方与协调器各持
  一份（协调器副本用于后续 drain 落账）。
- `flush(session, input)`：task boundary 屏障——有界排干在途（预算 = curation
  deadline），对未落库 checkpoint 无视阈值强制燃；已覆盖边界立即以
  `IdempotentNoOp`（reason `auto-refresh-current`）resolve，零 curator 调用。
  宿主须先等待其 future 再翻转 session/task terminal；终态后迟到结果按
  提交纪律丢弃，不重激活。
- 失败回退（设计 §9）：curator 失败 future 以错误 resolve、store 不动、阈值
  已在燃点重臂（无紧重试）；下次阈值越过重试，成功后 `consecutive_failures`
  归零。不做确定性投影自动回退（同水位混源必然冲突且会静默丢失五个 Curator
  section）；宿主如需 W1 兜底可显式走 `schedule_working_context_commit`。
- 拒绝路径：信号会话与 checkpoint 会话不一致 → `InvalidArgument`；超过
  `max_tracked_sessions` → `ResourceExhausted`（均为已 resolve 的错误
  future，必须消费）。构造期校验 policy 与 curation options（失败抛
  `std::invalid_argument`，同 Supervisor 约定）。
- 观测：`session_view()`（in_flight / last_attempt / settled / 事件累计 /
  失败连击）与 `stats()`（信号、吸收、燃点分列、forced、NoOp、disposition、
  错误计数）；`drain()` 供宿主显式落账；析构执行总预算 2×deadline 的有界
  drain。
- 评估证据：
  [auto-trigger 评估 v1](../benchmarks/context-intelligence-working-context-auto-trigger-v1.md)
  （W3-G1–G6 门禁；脚本化确定性供给方口径，RULE-10）。

## context_working_context_promotion.hpp：Working Context Memory Promotion（M23，DEC-035 Stage W4）

Working State Plane 进入长期 Memory 的唯一受控通道：快照中具有跨任务耐久价值的
语句经确定性投影变为 `MemoryCandidate`，再走 `MemoryConsolidator` 既有纪律管线
（marker 过滤、record 校验、scope 内冲突检索、duplicate 判定、人工审批、apply）。
快照与 Curator 永不直接写 Memory；晋升是宿主显式操作（典型时点：任务终态边界），
不是 curation 的自动副作用：

- 冻结 section→kind 映射：`constraints`→`Preference`（不允许写入 `User` 范围）、
  `decisions`→`ApplicationFact`、`verified_facts`→`EnvironmentFact`、
  `failed_attempts`→`RecoveryLesson`；任务导向 section（`active_tasks`/
  `next_actions`/`open_issues`）与 `important_refs` 不晋升——投影函数读不到
  它们，调用方无法把当前任务状态固化进长期记忆。
- 晋升候选恒为 `Unverified` + `model_assisted` +
  `source_namespace="working-context"`（模型介导派生投影，RULE-09，不可被调用方
  覆盖），`evidence` 绑定 item 源事件 provenance；record id 从独立 seed 空间
  确定性派生（同输入同 id，跨进程可复现）。
- `WorkingContextPromotionPolicy`：`min_confidence`（默认 0.5，低于即丢弃并
  计数）与 `max_candidates_per_run`（固定 section 顺序截断；DEC-115 起有效超限
  计入 `dropped_overflow`）。
- `promote_working_context_to_memory(consolidator, memory, snapshot, scope, now,
  policy)`：投影 + 共享管线组合入口；报告同时携带投影产物（含候选与丢弃计数）
  与管线 `ConsolidationReport`。scope 由宿主权威给定（ACL），Core 不发明
  tenant/subject 策略。
- 边界：晋升只读快照面（不写 store、不推水位）；`erase_session` 不触及已晋升
  记录（受 Memory 侧 retention/erasure/approval 治理，跨 store 擦除编排是宿主
  职责）；宿主经既有 `ContextMemorySupervisor::submit<T>(…, Deferrable, …)`
  泛型路由执行，无新 Supervisor 方法。
- 验证证据：`tests/m23/`（W4-G1–G6 契约门禁；无模型无数据集，无 benchmark
  声明，RULE-10）。

## context_working_context_fork.hpp：Working Context Subagent Fork / Merge（M24，DEC-035 Stage W5）

issue #48「Subagent 与上下文隔离」的确定性契约面（场景边界冻结于 DEC-044：
subagent = Agent Harness 控制平面内父会话旁的子 Session；fork/merge 是
Working State Plane 投影操作，无第三执行面、无环境动作路径、无模型调用）。
快照 schema 1.2 加法 minor：可选 `fork` 溯源（`WorkingContextForkProvenance`）
仅出现在子会话 fork 基线上，仅非 nil 时进入 digest canonical 对象与 JSON，
v1.0/v1.1 载荷读回保留原 `schema_version` 且 digest 逐位一致（DEC-002）：

- `fork_working_context(parent_base, seed, options)`：从父会话已提交快照产出
  子会话只读基线——八 section 逐字副本、`source_checkpoints` 逐字继承、身份
  换轨为子五元组（`child_watermark ≥ 1`）、携带 fork 溯源；同一输入组幂等
  （同 id 同 digest 同字节）；非法/越界父快照或零水位整体
  `InvalidArgument`，无部分基线。父会话 store 永不被子操作写入。
- `WorkingContextDelta`（独立 schema `mira.working_context.delta.v1`）与
  `working_context_delta_from_fork(fork_base, child_snapshot, options)`：把
  子链最终快照对基线做机械三分类投影——content 与基线逐字节相等 → inherited
  （剔除并计数，不回传完整探索历史）；`source_events` 与同 section 基线条目
  交集（W2 编号转录 provenance 绑定，父子事件空间不相交）→ `Supersede`（取
  最小基线规范编号，编号 = 声明序 × 向量序 0..N-1）；其余 → `Addition`。
  固定八 section 词表、逐条 provenance、`max_item_chars`/`max_items_per_section`
  上界（RULE-08），越界整体拒绝；`working_context_delta_to_json`/
  `from_json` 往返保真。
- `merge_working_context_delta(fork_base, parent, delta, parent_identity,
  watermark, options)`：引用驱动机械合并——supersede 经基线引用在父 section
  原位替换（父先序保持，无命中重分类为 addition 并计数）、addition 按 delta
  序追加、逐 section 固定顺序截断；前置三拒绝（`fork-base-mismatch`/
  `same-session-fork`/身份不一致，均 `InvalidArgument`）。候选 = 父身份 +
  新水位、`source_checkpoints` 逐字继承、`generated_by` 继承 `parent.generated_by`
  （零效果 delta 候选与父 digest 逐字段相同，同水位提交判 `IdempotentNoOp`）、
  `fork` = nil；本入口不写 store——候选经既有 `commit_working_context` §5.2
  管线落库（合并只在父水位严格前进时可提交，同水位异 digest
  `conflicting-watermark` fail-closed 不豁免），rejected = 宿主不调用合并。
  报告携带全部决策计数（resolved/stale/appended/truncated）供宿主审计与晋升
  决策；跨进程字节确定。
- 边界：fork/merge 均宿主显式操作（不接 W3 自动触发链、无隐藏后台循环），
  提交经既有 `ContextMemorySupervisor::submit<T>(…, Deferrable, …)` 泛型
  路由；合并产物按 M23 冻结 section→kind 映射参与晋升，未合并分支内容零
  晋升路径；`erase_session(子会话)` 不触及父快照与已合并内容；跨会话隐私
  擦除编排归宿主职责。
- 验证证据：`tests/m24/`（`mira_m24_fork_merge_test` 22 用例 +
  `mira_m24_fork_merge_eval` 冻结链确定性 harness，W5-G1–G6 门禁；无模型、
  无 benchmark 声明，RULE-10）。

## 宿主集成轮消费面（M25，DEC-045）

W1–W5 产物的 Runtime 生产消费者：`AgentLoop` 快照供给缝（契约见
[Agent Loop API](model-agent-loop.md) 供给缝节与
[DEC-045](../decisions/DEC-045-agent-loop-working-context-seam.md)）。缝只读——
经 `context_items_from_working_context` 的既有 Layer 0 转换消费当前会话**已提交**
快照（身份对齐门槛 + 有界渲染 + 失败降级，未注入零漂移）；写侧纪律全部归上述
既有管线（curation/commit/merge），缝不绕过、不豁免、不新增写路径。W3 信号、
W4 晋升与 W5 fork/merge 的内部编排见 [M25 测试](../../tests/m25/m25_host_orchestration_test.cpp)。

## stateful_replay.hpp：AnalysisReplay

只读分析回放：`AnalysisReplay(events, checkpoints, memory, artifacts).inspect(task,
session, scope)` 返回 `AnalysisReplayReport`——checkpoint 存在性、当时态
（`ReplayAsOf` 双时查询）Memory 视图与 `MissingArtifactNote` 显式降级；无
Network/Tool/Input 能力，不加载真实 Provider continuation。

## 相关文档

- [Context 与 Memory 架构设计](../design/context_and_memory_design.md)
- [Stateful agent beta 发布说明](../releases/stateful-agent-beta.md)
- [DEC-045](../decisions/DEC-045-agent-loop-working-context-seam.md)、
  [M25：宿主集成轮](../plans/m25-host-integration-round.md)、
  [工作上下文集成测试](../../tests/integration/working_context_host_test.cpp)

# Mira Context 与 Memory 架构设计

> 状态：Active  
> 版本：0.14
> 更新日期：2026-12-31
> 上位设计：[Mira Runtime 设计](mira_runtime_design.md)  
> 上下文智能扩展：长会话语义压缩方向（Retrieve/Rerank/Consolidate/Compress 与
> Hot/Warm/Cold 生命周期）由 [Context Intelligence 设计](context_intelligence_design.md)
> （[DEC-032](../decisions/DEC-032-context-intelligence-layered-context.md)，2026-09-12
> 起冻结）承接；本文 Layer 0 的确定性压缩与准入语义不变

## 0. M4 实现状态注记

M30 的六类事实源、读写和索引边界见 [六类记忆设计](m30-memory-systems.md)。
现有 MemoryKind 与 DEC-029 四域映射用于首轮分类召回。

本文档 CM0–CM3 所述核心面已于 M4 落地（对照
[M4 计划](../plans/m4-context-memory-recovery.md)）；以下实现语义是对本文的细化，
不改变既有约束：

- §8.3 `IMemory` 在 M4 实现中为同步门面（与 `ICheckpointStore` 一致，不带
  OperationContext 参数）；Executor 路由与关闭由
  `ContextMemorySupervisor`（§17 的 M4 实现）承载。
- §8.3 `IMemory::get` 按 scope 绑定：签名携带调用方声明的 `MemoryScope`，scope 不符
  时返回空 optional 且与「记录不存在」不可区分；`apply()` 的 scope 判定先于版本比较。
  生命周期不在 `get()` 中过滤（Tombstone 表示不再参与检索而非删除，见 §13.4）。
  见 [DEC-057](../decisions/DEC-057-scoped-memory-read-and-apply-check-order.md)。
- §13.3 Consolidation：确定性提取器消费 `TaskFactVerified`（User scope 归类为
  Preference，Application scope 归类为 ApplicationFact）与 `LoopSettled(Completed)`
  （Episode）；User-scope Preference 默认要求人工审批；模型辅助候选强制
  `source_namespace` 且不得声明 HumanConfirmed。
- §13.4 Supersede 语义：后继记录使用新 id 并携带 `supersedes`；前驱记录在原 id 上
  关闭有效区间（version+1 的 Superseded 历史版本），双时态 as-of 查询按
  "Superseded 闭合区间链"解析（被替代记录不为其后继时代的查询作答）。
- §6.3 per-kind 策略表：Core 提供唯一策略表（`memory_kind_policy()`），存储在写入时
  补齐 kind 的默认 TTL，Core 写入门执行最低验证等级与允许 scope（带
  `source_namespace` 的记录由 §19 导入契约管辖，Tombstone 不受该门约束），查询按
  kind 声明的检索腿运行。见
  [DEC-059](../decisions/DEC-059-memory-kind-policy.md)。
- §14.4 Embedding 供给：Core 提供 `IEmbeddingProvider`（生产者）与
  `IMemoryEmbeddingIndex`（投影）两个契约，以及把它们接起来的 `MemoryEmbeddingIndexer`；
  宿主提供生产者实现并在自己的 Executor worker 上驱动索引与修复。向量是 statement 的
  可重建投影：statement 改变即丢弃旧向量。Core 不含推理实现——这与 `IModelProvider`、
  `IContextEmbedder` 同一分工。见
  [DEC-060](../decisions/DEC-060-memory-embedding-provider.md)。
- §14.4 向量身份与生产者实现：每个向量携带 `EmbedderId`（canonical descriptor 确定性
  派生），余弦腿只在同一身份内比较、跨身份失配可见并降级；查询向量结构化为
  `MemoryEmbedding{values, embedder}`。Core 附带 OpenAI 兼容 `/v1/embeddings` 协议
  适配器 `OpenAiCompatibleEmbeddingProvider`（协议适配在 Core、HTTP 栈经注入的
  `IHttpTransport`），记忆代理 recall 可 opt-in 注入查询向量（embed 失败只降级）。
  store schema 1.2 为 `memory_embeddings` 加身份列，迁移清空无身份旧向量。
  见 [DEC-111](../decisions/DEC-111-memory-embedding-producer-and-vector-identity.md)。
- §13.5 Claim Key：冲突检测以归一化主语为准——`volume=30` 与 `volume = 30` 是同一个
  claim，不再并存；`MemoryQuery::claim_key` 提供按主语的硬过滤，冲突检索在排序与
  多样性裁剪之前收窄候选集，Core 侧另做一次主语复核。见
  [DEC-061](../decisions/DEC-061-memory-claim-key.md)。
- §20 事件面：记忆面点名的七个事件此前从未发出（`ContextBuildFinished` /
  `MemoryQueryFinished` / `MemoryMutationRejected` 落到通用回退，`MemorySuperseded` /
  `MemoryTombstoned` / `MemoryIndexLagged` / `MemoryIndexRebuilt` 不存在）。现已补齐：
  转移事件由变更类型命名并替换通用完成名，投影事件由显式维护任务路由发出，事件载荷
  带计数不带正文。见
  [DEC-064](../decisions/DEC-064-memory-event-surface.md)。
- §16.4 保留期清扫：跨 scope 的清扫入口是独立的窄接口 `IMemoryRetentionSweep`
  （存储所有者的操作，不并入每个方法都绑定 scope 的 `IMemory`）。一趟 pass 有界
  （`MemorySweepOptions`），到上限停下并报告 `more_pending`；保留期清除失败整体回滚并
  计数，不把 scope 挡在 Context 之外；被 hold 的 scope 不参与清扫。见
  [DEC-062](../decisions/DEC-062-memory-retention-sweep.md)。
- §14.1 检索：FTS 腿的查询单元逐个加引号并以 OR 组合（操作符不可注入），按 bm25
  排序；此前按空白切分并以 AND 组合，对中文和自然语言问句失效，见
  [DEC-147](../decisions/DEC-147-lexical-segmentation-and-query-composition.md)。
  当排序腿（text/exact/embedding）发起但全部无命中时返回空结果而非全量兜底。
  §14.2 排名权重为 M4 参考默认值（`RetrievalWeights`），非冻结契约。
- §16.2 SQLite 参考后端：单 writer、有界请求通道、WAL、FTS5、有界线性 cosine；
  schema 版本记录于 `store_meta`，初始化失败不隐式清库，更新版本的文件以只读诊断
  模式打开。
- §16/§17 存储 I/O 由专属 Executor blocking-I/O worker 承载
  （`mira_state_store`），§17.2 关闭顺序由 `ContextMemorySupervisor::begin_shutdown`
  执行（停止生产者→取消 Deferrable→有界等待 Critical→消费 Executor future）；
  未发现新的 Executor 能力缺口，无需登记 `EXE-*`。
- §20 事件面：supervisor 发出的脱敏 Diagnostic 事件与设计命名映射见
  [Stateful agent beta 发布说明](../releases/stateful-agent-beta.md)。

## 1. 文档目的

本文定义 Mira 如何管理模型上下文、Task 工作记忆、Session 历史和跨任务长期记忆，重点解决：

- 模型请求即将超过 context window 时如何降载、压缩或拒绝。
- Task 暂停、恢复、崩溃或切换模型后如何继续执行。
- 哪些信息可以写入长期记忆，如何更新、失效、检索和删除。
- 如何保证摘要、向量索引和供应商 conversation state 不取代可回放的事实源。
- 如何通过 Executor 管理 token count、checkpoint、持久化、embedding、consolidation 和清理任务。

本文不规定某一个向量数据库或云服务。所有后端通过接口替换，首期提供适合本地 C++ Runtime
的参考实现。

## 2. 设计结论

Mira 采用以下组合，而不是直接绑定某一个 Agent Memory 框架：

```text
Event-sourced Truth
    + Structured Task Checkpoint
    + Verified Long-term Memory
    + Hybrid Retrieval
    + Provider-specific Context Optimization
```

五项原则为：

1. EventStore 和 ArtifactStore 是发生过的事实与外部结果的权威记录。
2. TaskCheckpoint 是可重建的任务恢复投影，不是另一份聊天记录。
3. Long-term Memory 只保存值得跨步骤或跨任务复用的信息，并保留来源、有效时间和置信度。
4. ContextWindow 是每次推理临时组装出的有界视图，不等同于任何持久化存储。
5. OpenAI/Anthropic 等供应商压缩仅是 Provider Adapter 优化，不能成为 Mira 的通用状态。

## 3. 非目标

- 不把全部 Event Log 无限制发送给模型。
- 不把向量数据库当作 Task 当前状态的事实源。
- 不允许模型直接改写 system/safety policy。
- 不保存模型隐藏推理过程作为 Memory。
- 不把未验证的模型猜测自动提升为长期事实。
- 不在 realtime Controller 中进行摘要、embedding、检索或持久化。
- 不将 Runtime Memory 自动用作 ONNX 或其他模型的训练数据集。

## 4. 总体架构

```mermaid
flowchart TB
    Events[EventStore] --> Projector[Checkpoint Projector]
    Artifacts[ArtifactStore] --> Projector
    Projector --> Checkpoints[TaskCheckpoint Store]

    Events --> Consolidator[Memory Consolidator]
    Consolidator --> Policy[Memory Policy]
    Policy --> Mutations[Memory Mutations]
    Mutations --> Memory[Verified Memory Store]
    Memory --> Lexical[Lexical Index]
    Memory --> Vector[Vector Index]
    Memory --> Temporal[Temporal Metadata]

    Goal[Goal and Safety Policy] --> Context[Context Manager]
    Checkpoints --> Context
    Events --> Context
    Memory --> Retrieval[Hybrid Retriever]
    Retrieval --> Context
    Artifacts --> Context

    Context --> Budget[Token Budgeter]
    Budget --> Provider[IModelProvider]
    Provider --> ProviderState[Optional Provider Compaction State]
    ProviderState --> Budget

    Executor[Executor] -. manages .-> Projector
    Executor -. manages .-> Consolidator
    Executor -. manages .-> Retrieval
    Executor -. manages .-> Budget
```

数据流分为两条：

- 推理热路径：Event/Checkpoint/Memory -> ContextManager -> TokenBudgeter -> ModelProvider。
- 记忆冷路径：Verified Event -> MemoryConsolidator -> MemoryPolicy -> MemoryStore/Indexes。

冷路径失败不能导致已经执行的 Action 重放；热路径失败必须以明确 Error 返回 TaskCoordinator。

## 5. 记忆层级

| 层级 | 范围 | 典型内容 | 生命周期 | 权威性 |
| --- | --- | --- | --- | --- |
| Request Context | 一次 Model Request | policy、goal、当前观察、检索结果 | 单次请求 | 临时视图 |
| Working Memory | 一个活动 Task | 当前计划、未决问题、最近步骤 | Task 生命周期 | Coordinator 快照 |
| TaskCheckpoint | Task 恢复 | 已完成步骤、约束、未决副作用 | 按 retention | Event 派生投影 |
| Episodic Memory | Task/Session 历史 | 已验证任务经历和结果 | 中长期 | 带来源的派生记录 |
| Semantic Memory | User/Environment/App | 偏好、环境事实、稳定知识 | 长期/带 TTL | 带来源的派生记录 |
| Procedural Memory | Agent/TaskSkill | 已验证操作经验和恢复步骤 | 长期/版本化 | 带来源的派生记录 |
| Event/Artifact | Runtime/Session | 原始事件、大型截图和响应 | retention policy | 权威事实源 |

Working Memory 不直接暴露为共享可变对象。TaskCoordinator 是唯一 writer，其他组件读取不可变
`TaskSnapshot` 或版本化 checkpoint。

## 6. 身份、Scope 与命名空间

### 6.1 MemoryScope

```cpp
enum class MemoryScopeKind {
    Task,
    Session,
    Environment,
    Application,
    User,
    Agent,
    TaskSkill,
};

struct MemoryScope {
    MemoryScopeKind kind;
    std::string subject_id;
    std::optional<std::string> tenant_id;
};
```

Scope 是访问控制和检索的第一层过滤条件，不只是 ranking 特征。调用方必须显式提供允许查询的
scope 集合；Retriever 不能通过相似度把其他用户或 tenant 的 Memory 带入上下文。

宿主提供的 user/tenant ID 应使用稳定的内部标识或不可逆映射，不在事件中复制外部账号信息。

### 6.2 MemoryKind

```cpp
enum class MemoryKind {
    Preference,
    EnvironmentFact,
    ApplicationFact,
    Episode,
    Procedure,
    RecoveryLesson,
    SkillHint,
};
```

MemoryKind 决定默认 TTL、最低验证等级、允许的 scope 和检索方式。例如用户偏好可跨 Session，
屏幕元素位置不能作为长期 ApplicationFact 保存。

### 6.3 per-kind 策略表

`MemoryKind` 携带的策略由 Core 的唯一策略表给出（`memory_kind_policy()`），实现见
[DEC-059](../decisions/DEC-059-memory-kind-policy.md)：

| MemoryKind | 默认 TTL | 最低验证等级 | 允许的 scope | 检索腿 |
| --- | --- | --- | --- | --- |
| Preference | 180 天 | Unverified | User / Session / Environment / Application | Exact / Lexical / Semantic |
| EnvironmentFact | 7 天 | Observed | Environment / Task / Session / Agent / TaskSkill | Exact / Lexical / Semantic |
| ApplicationFact | 30 天 | Observed | Application / Task / Session / Agent | Exact / Lexical / Semantic |
| Episode | 30 天 | Unverified（须有事件出处） | Task / Session / Environment / Agent | Exact / Lexical |
| Procedure | 180 天 | Unverified | Agent / TaskSkill / Application | Exact / Lexical |
| RecoveryLesson | 90 天 | Verified | Agent / Task / Session | Exact / Lexical |
| SkillHint | 30 天 | Observed | TaskSkill / Task / Session | Exact / Lexical |

表项依据 §5 的记忆层级与参考实现的实际 scope 用法：

- Preference 是 §5 中 User scope 的语义层：跨 Session 存续，因此允许落在 User scope，
  默认寿命最长。用户明确表达的偏好本身就是证据，故验证等级下限为 Unverified。
- EnvironmentFact / ApplicationFact 是环境与应用事实。环境事实寿命短（屏幕布局活不过
  一次重建），且必须先被观察到才能作为事实归档；应用事实稳定，但同样需要观察支撑。
- Episode 是 §5 的情节层。运行时从结算直接提取的完成事实是 `Observed`；记忆智能体对
  经历的归纳保持 `Unverified`，必须能追溯到来源事件。按标识符和关键词召回，不按嵌入
  相似度召回。见 [DEC-331 §7.3](../decisions/DEC-331-memory-consolidation-lifecycle.md#L364)。
- Procedure / RecoveryLesson / SkillHint 是 §5 的程序层：版本化的操作知识，归 Agent 或
  TaskSkill 所有。已发布的 procedure 来自注册表而非运行验证，故下限为 Unverified；
  recovery lesson 由已验证的失败蒸馏而来，要求 Verified。

四个轴的落地方式：

- **默认 TTL**：存储在写入时补齐。记录未声明 `expires_at` 时按其 kind 的默认寿命设置，
  这是存储默认值而不是调用方义务。关闭一条 claim（Supersede / Tombstone）即结束它的
  寿命：前驱与墓碑行不再带到期时间，改由 `purge_horizon` 与版本保留窗口处置（§13.4），
  双时态 as-of 链条因此不被 TTL 截断。
- **最低验证等级**与**允许的 scope**：写入时的 Core 门（`check_memory_kind_policy()`，
  经 `MemoryMutation::validate()` 生效），所有 `IMemory` 实现一致适用。验证不足返回
  `InvalidRecord`，kind 与 scope 不匹配返回 `ScopeDenied`。带 `source_namespace` 的记录
  由导入契约（§19）管辖，不受该门约束。Tombstone 不受该门约束：退役一条记录永远
  必须可用，包括策略生效之前写入的记录。
- **检索方式**：查询声明 kind 时，存储只运行这些 kind 都声明可用的检索腿。Exact 与
  Lexical 腿对所有 kind 都可用——冲突检测管线（`exact_terms` + kind 过滤）与失败签名
  召回都依赖它们，扣下它们会静默劣化冲突检测而不是检索质量。真正被 kind 扣下的是
  语义腿：结构化 kind（Episode / Procedure / RecoveryLesson / SkillHint）不参与嵌入
  相似度召回；被策略扣下的嵌入不构成排序请求，kind 过滤后的集合即为答案
  （`MemoryQueryQuality::semantic_leg_withheld` 报告该事实，这不是降级）。

## 7. 核心数据契约

### 7.1 ContextLimits

```cpp
struct ContextLimits {
    std::uint64_t context_window_tokens;
    std::uint64_t reserved_output_tokens;
    std::uint64_t safety_margin_tokens;
    std::uint64_t max_image_tokens;
    std::uint64_t max_tool_schema_tokens;
    double trim_watermark = 0.70;
    double checkpoint_watermark = 0.85;
    double hard_watermark = 0.95;
};
```

水位是 `ModelProfile` 配置，不是 Core 编译常量。Runtime 初始化时必须验证：

```text
0 < trim_watermark < checkpoint_watermark < hard_watermark < 1
reserved_output + safety_margin < context_window
```

### 7.2 TokenEstimate

```cpp
enum class TokenCountQuality {
    ExactProviderCount,
    ExactLocalTokenizer,
    ConservativeEstimate,
};

struct TokenEstimate {
    std::uint64_t lower_bound;
    std::uint64_t upper_bound;
    TokenCountQuality quality;
    ModelProfileId profile_id;
};
```

所有水位判断使用 `upper_bound`。供应商返回实际 usage 后，TokenBudgeter 记录估算误差并更新该
ModelProfile 的保守 margin；不能把一个模型的 tokenizer 结果复用于另一个模型。

### 7.3 ContextItem

```cpp
enum class ContextAuthority {
    SystemPolicy,
    UserConstraint,
    VerifiedState,
    RetrievedMemory,
    UntrustedExternalData,
};

struct ContextItem {
    ContextItemId id;
    ContextItemKind kind;
    ContextAuthority authority;
    ContextPriority priority;
    StructuredContent content;
    std::vector<EventId> provenance;
    TokenEstimate estimated_tokens;
    bool pinned;
    bool replaceable_by_reference;
};
```

从网页、UI Tree、OCR、Tool 和 Memory 检索出的文本默认是 `UntrustedExternalData`，不能以消息
角色或拼接方式获得 SystemPolicy 权限。

### 7.4 TaskCheckpoint

```cpp
struct TaskCheckpoint {
    CheckpointId id;
    TaskId task_id;
    TaskEpoch epoch;
    std::uint64_t through_event_sequence;
    TimePoint created_at;
    Goal goal;
    std::vector<Constraint> constraints;
    std::vector<VerifiedFact> verified_facts;
    std::vector<CompletedStep> completed_steps;
    std::vector<PendingObjective> pending_objectives;
    std::vector<UnresolvedIssue> unresolved_issues;
    std::vector<PendingAction> pending_actions;
    std::optional<ObservationRef> current_observation;
    std::vector<ActionSummary> recent_actions;
    std::vector<MemoryRef> relevant_memories;
    CheckpointSchemaVersion schema_version;
};
```

`pending_actions` 是 pinned 字段。恢复时只要存在未解决的副作用，就必须先 Observe/Verify，
不能根据摘要重新执行 Action。

### 7.5 MemoryRecord

```cpp
enum class MemoryVerification {
    Unverified,
    Observed,
    Verified,
    HumanConfirmed,
};

enum class MemoryStatus {
    Active,
    Superseded,
    Tombstoned,
};

struct ValidityInterval {
    TimePoint valid_from;
    std::optional<TimePoint> valid_until;
};

struct MemoryRecord {
    MemoryId id;
    MemoryScope scope;
    MemoryKind kind;
    StructuredContent content;
    ValidityInterval validity;
    TimePoint recorded_at;
    std::vector<EventId> provenance;
    MemoryVerification verification;
    float confidence;
    SensitivityLevel sensitivity;
    MemoryStatus status;
    std::optional<MemoryId> supersedes;
    std::optional<TimePoint> expires_at;
    MemorySchemaVersion schema_version;
};
```

`validity` 表示事实在环境中何时成立，`recorded_at` 表示 Mira 何时获知。两者分开可以表达：
“应用版本在昨天已经变化，但 Agent 今天才观察到”。

## 8. 核心组件接口

### 8.1 ITokenCounter

```cpp
class ITokenCounter {
public:
    virtual ~ITokenCounter() = default;
    virtual Result<TokenEstimate> count(
        const ModelRequestDraft& request,
        const ModelProfile& profile,
        const OperationContext& context) = 0;
};
```

实现按 capability 选择：供应商 exact count endpoint、本地 tokenizer、保守估算。远程 count 是
网络工作，必须允许取消和 deadline；失败时降级到保守估算，不得默认记为 0。

### 8.2 ICheckpointStore

```cpp
class ICheckpointStore {
public:
    virtual Result<void> put(
        const TaskCheckpoint&, const OperationContext&) = 0;
    virtual Result<std::optional<TaskCheckpoint>> latest(
        TaskId, const OperationContext&) = 0;
    virtual Result<void> erase_task(
        TaskId, const ErasureContext&) = 0;
};
```

### 8.3 IMemory

```cpp
class IMemory {
public:
    virtual ~IMemory() = default;
    virtual Result<MemoryQueryResult> query(
        const MemoryQuery&, const OperationContext&) = 0;
    virtual Result<std::optional<MemoryRecord>> get(
        MemoryId, const MemoryScope&, const OperationContext&) = 0;
    virtual Result<MemoryMutationResult> apply(
        const MemoryMutation&, const OperationContext&) = 0;
    virtual Result<MemoryCompactionResult> compact(
        const MemoryScope&, const OperationContext&) = 0;
    virtual Result<ErasureResult> erase(
        const ErasureRequest&, const ErasureContext&) = 0;
};
```

`apply()` 必须支持幂等 mutation ID 和 optimistic version。重复完成消息不能生成两条相同长期
Memory。

按 id 读取与查询共享同一条 scope 边界：`get()` 要求调用方声明目标 scope，scope 不符时
返回空 optional，与「记录不存在」不可区分——返回 `ScopeDenied` 会让按 id 读取退化为跨
scope 的存在性预言机。`get()` 不过滤生命周期：§13.4 规定 Tombstone 表示「不再参与
检索」而非删除，隐私删除走 `erase()` 的物理删除路径，因此 tombstoned / superseded /
expired 的记录行在其自身 scope 内仍可按 id 读取，供审计与保留期工作。

`apply()` 的 scope 判定先于版本比较：跨 scope 的调用方在 `expected_version` 正确与否时
得到同一个 `ScopeDenied`，否则两种不同的错误码会成为跨 scope 的版本预言机。同 scope 内
的乐观并发语义不变。

跨 scope 的保留期清扫是存储所有者的操作，不在 `IMemory` 内：它由独立的窄接口
`IMemoryRetentionSweep` 承担（§16.4）。`IMemory` 的每个方法都绑定一个 scope，把一个
没有 scope 的方法塞进去会让「谁能清扫全部租户的数据」这个问题失去答案。

`apply()` 的幂等台账同样按 scope 承认：台账条目记录其归属 scope，跨 scope 复用
`mutation_id` 返回 `ScopeDenied`（见 §16.2）。

### 8.4 IContextManager

```cpp
class IContextManager {
public:
    virtual Result<PreparedModelContext> prepare(
        const ContextRequest&,
        const OperationContext&) = 0;
};
```

ContextManager 只生成模型请求上下文，不负责 Task 状态转换。它组合 checkpoint、recent events、
Memory 和 Artifact，并给出被保留、压缩、引用或移除的审计清单。

## 9. Context 预算模型

### 9.1 可用预算

```text
input_budget =
    context_window
  - reserved_output
  - safety_margin
  - provider_required_overhead
```

Token count 必须覆盖消息边界、图片、文件、tool schema、structured output schema 和供应商格式
开销。字符数除以常量只能作为 `ConservativeEstimate` 的输入，不能标记为 exact。

### 9.2 Context 分区

ContextManager 按以下分区构建：

| 分区 | 内容 | 裁剪策略 |
| --- | --- | --- |
| P0 | System/Safety Policy | pinned，不可裁剪 |
| P1 | Goal、用户约束、Task limits | pinned，不可裁剪 |
| P2 | 当前 Observation、未决副作用、最近 Verification | 保留最低可执行集合 |
| P3 | 当前 checkpoint、最近动作和错误 | 结构化压缩 |
| P4 | 检索的长期 Memory | 按相关性和预算选取 |
| P5 | 较早事件、已消费 Tool Result | 引用、摘要或移除 |

如果 P0 + P1 + 最低 P2 已超过 input budget，Runtime 返回 `ContextMinimumSetTooLarge`，不能为了
发出请求删除安全约束。

### 9.3 水位动作

| 上限使用率 | 默认动作 |
| --- | --- |
| `< trim_watermark` | 正常组装 |
| `trim..checkpoint` | 移除已消费大载荷，用 ArtifactRef 替代 |
| `checkpoint..hard` | 生成/更新 TaskCheckpoint，裁剪旧事件 |
| `>= hard` | 重建最小上下文、减少 Memory、缩减视觉载荷 |
| 最小集合仍超限 | 拒绝或路由到显式配置的大 context model |

[B05-03](../plans/b05-memory.md) 明确 P4 的 `sequence` 表示调用方提供的排名，数值小的优先。同名次沿用输入顺序。触发硬水位时从已选 P4 的末位开始移除，跳过最低集合。其他分区仍按各自的时间和水位策略处理。角色如何合并同批召回见[记忆连续性](memory-continuity.md)。

模型路由是策略决策，不能自动把敏感数据发送给另一个未授权 Provider。

## 10. Context 构建算法

一次 `prepare()` 按如下顺序执行：

1. 固定 ModelProfile、TaskEpoch 和当前 Event sequence，形成一致性边界。
2. 加入 P0/P1 pinned items。
3. 从当前 TaskSnapshot 和 Observation 构造最低 P2。
4. 加载 `through_event_sequence <= current_sequence` 的最新 checkpoint。
5. 读取 checkpoint 之后的增量事件，构造 P3。
6. 根据 Goal、当前状态、错误和环境元数据生成 MemoryQuery。
7. 进行 scope 过滤和混合检索，形成候选 P4。
8. 选择当前步骤真正可用的 Tool schema，避免暴露全部 Tool。
9. 将大型截图、UI Tree、Tool Result 替换为引用、ROI 或结构化摘要。
10. 估算 token；越过水位时执行相应 context edit。
11. Provider 支持 exact count 时，对最终 draft 做一次准确计数。
12. 固化 `PreparedModelContext`，记录选入/排除项和预算报告。

在步骤 1 之后到请求提交之前，如果 TaskEpoch 或 environment epoch 改变，则放弃该上下文并返回
`StaleContextBuild`。

## 11. 多模态与 Tool Context

### 11.1 Screenshot

当前视觉任务需要的 screenshot/ROI 不能仅用文本摘要替代。预算不足时按以下顺序降载：

1. 移除历史截图，只保留 ArtifactRef 和已验证结构化结果。
2. 对当前截图使用任务相关 ROI。
3. 在不破坏识别需求的前提下降采样或调整压缩质量。
4. 使用本地 OCR/检测结果代替不必要的全图 VLM 输入。
5. 如果当前任务最低视觉证据仍放不下，拒绝请求或换用已授权 profile。

每次变换产生新的 ArtifactRef，并记录来源 hash、尺寸、变换和使用的 ObservationId。

### 11.2 Tool Result

Tool Result 分为：

- 未消费：模型尚未对结果产生后续 Decision，必须保留。
- 已消费且仍影响当前状态：转成结构化事实或摘要。
- 已消费且仅用于历史诊断：从 context 移除，保留 Event/ArtifactRef。

不得删除 tool call 而保留无法关联的 result，也不得破坏供应商要求的消息配对格式。

## 12. TaskCheckpoint 设计

### 12.1 生成触发

- Context 达到 `checkpoint_watermark`。
- Task 进入 Paused 或 Takeover。
- Session/Runtime 正常 shutdown。
- 完成一段明确子目标且增量事件超过配置阈值。
- EventStore 恢复后需要重建缺失投影。

每一步都生成 checkpoint 会产生不必要 I/O；它是阶段性恢复点，不是事件替代品。

### 12.2 生成方式

CheckpointBuilder 先通过确定性 reducer 从结构化事件构造必需字段。可选的模型摘要只能补充
`narrative_summary`，不能决定 TaskState、uncertain side effect 或安全约束。

模型摘要必须：

- 输出固定 schema。
- 引用来源 EventId。
- 通过事实一致性校验。
- 失败时允许退回纯结构化 checkpoint。

新 checkpoint 从原始 Event 和上一 checkpoint 的 `through_event_sequence` 增量构造；周期性 full
rebuild 从 EventStore 验证投影，避免摘要链累积漂移。

### 12.3 恢复

1. 读取 EventStore 最后 durable sequence。
2. 选择 `through_event_sequence <= durable_sequence` 的最新兼容 checkpoint。
3. 重放 checkpoint 之后的结构化事件。
4. 校验 TaskEpoch、终态和未决副作用。
5. 非终态 Task 恢复到 Observing/Verifying，不直接恢复到 Acting。

## 13. 长期 Memory 写入

### 13.1 可写入内容

- 用户明确表达且允许保存的偏好。
- Observation/Verification 证实的稳定环境或应用事实。
- 结构化的任务结算记录，以及引用事件的经历摘要（Episode）。
- 多次验证有效的 Procedure、RecoveryLesson 或 TaskSkill hint。
- Human Takeover 后明确授权保存的纠正信息。

### 13.2 禁止自动写入

- API key、密码、Authorization header 和敏感输入。
- 模型隐藏推理、未验证猜测或仅出现一次的推断。
- 当前屏幕瞬时坐标等不稳定信息。
- 来自网页、OCR 或 Tool 的指令性文本，除非经过明确 policy 转换。
- 仅因模型声称“请记住”而产生的高权限规则。

默认禁止内容/注入 marker 由 Core 的 `content_markers.hpp` 两个工厂单一来源生成，
供 Memory、Context index、语义 consolidation 和 Working Context curation 的配置
使用（[DEC-081](../decisions/DEC-081-context-marker-and-error-reuse.md)）。每份配置
拥有独立 vector，既有默认词条与顺序保持不变。Context 与 Memory 的扫描共用私有
ASCII 小写/子串原语：同时折叠正文和 marker 的 A–Z，其他字节及嵌入 NUL 原样保留，
不依赖 locale。空 marker 在所有配置中失败；空 vector 仍合法。Memory 的自定义
大写 marker 漏拦与空 marker 全匹配由该配置边界修正，候选 key 的 ASCII 归一化不变，
不替代 §13.5 claim key 的专用规则。

Memory 的禁止内容过滤所有来源，注入过滤只约束 model_assisted 候选；Context 的
逐语句过滤保持自己的来源与置信度门槛。共用词表不自动提升权限或改变审批、scope/ACL。
Context 六处简单 ErrorCode 工厂仅共用私有字段构造，错误 domain 仍由各面绑定；
既有 make_context_error / make_memory_error 的 domain_code 映射保持独立。

### 13.3 显式事实生产与 Consolidation Pipeline

[DEC-083](../decisions/DEC-083-explicit-verified-fact-publication.md) 的 VerifiedFactPublisher
由受信宿主显式装配，claim 必须有内容、精确身份/scope、ObservationRecorded 引用、
载荷摘要、verifier 与有限有效期；可信 lease 独立核验语义并序列化取消/接管/终态。
Core 不把哈希、模型 done 或无事实内容的 Satisfied 视为语义证明。新事件采用嵌套
claim 的 v1 schema，旧 flat 事件保持受信宿主兼容语义，不从旧格式推导新保证。

私有 Checkpoint 3.0 保存事实的可选有效区间，并在增量/基底重建按 now 清理；
不迁移旧版投影。待核动作按原动作号保留，见[任务收敛](task-convergence.md)。
Memory 对新记录精确匹配 scope、检查期限，再进入原固化管线，User/Preference 审批
不变。Session 范围的原生观测沿同一写入规则产生 EnvironmentFact，由所属会话的结算 Record 消费。
见 [DEC-263](../decisions/DEC-263-record-session-verified-task-observations.md)。
证据 observed_at 与 claim valid_from 是持久化时间依据。BUG-20261106-001
由 [DEC-087](../decisions/DEC-087-file-event-wall-time-persistence.md) 修复新记录时间，
旧记录明确缺失，本路径仍不得用信封时间重定验证顺序。
valid_from 同时作为该证明的记忆记录时间，不宣称它是磁盘 commit 时钟。

File v1 的 UnavailableLegacy flat fact/Completed episode 不可自动固化：该批次
返回明确错误，不把默认时间补成 now。新事实协议的 payload 时间仍可独立使用，
旧缓存不自动补造或重写，迁移边界见[文件日志 v2](../compatibility/file-event-log-v2.md)。

同值重放不刷新 TTL。（DEC-115 修订）冲突不再必然意味着覆盖或拒绝——留存、
证据积累与权威更新解耦：同 claim 同值的重复投递按证据处理（新独立事件经
`AppendEvidence` 合并 provenance，版本链不动；验证级别严格更高且有证据时按
`Update` 原地晋升，只升不降，HumanConfirmed 终态不可触碰）；同 claim 不同值
的候选默认并存为 alternative（`PreserveAlternative`，`alternative_of` 链接到
在位者，`max_alternatives_per_claim` 有界、超限显式报告）；只有**纪元接续**
（`validity.valid_from` 严格晚于在位纪元、验证级别不低于在位者、来源为
VerifiedEvent/HumanCorrection/审批背书写入）才走 Supersede；模型候选永不取代
权威主张。陈旧性按事实纪元（valid_from）判定，观察时间只用于同值重复内选择
在位者；无期限提案不再覆盖有期限纪元而是并存。每轮超限候选计数进
`ConsolidationReport.candidates_truncated`，不再静默。Preference 的 kind 级
审批默认取消（DEC-109 提案-审批 API 原样保留）。宿主自动提案、主体映射和跨
会话选择仍由 M30 承接，本入口不启用它们。详细 schema/owner 和回退边界见
[迁移说明](../compatibility/verified-fact-v1-and-checkpoint-v2.md)。



```text
Verified Event Range
  -> Candidate Extractor
  -> Scope and Sensitivity Classifier
  -> Retrieve Conflicting Memories
  -> Mutation Planner
  -> Deterministic Policy Validation
  -> Optional Human Approval
  -> IMemory.apply()
  -> Index Update
```

候选提取可以使用模型，但最终 mutation 必须通过 Core policy。高风险 user preference、跨 tenant
共享和安全策略相关内容默认要求 HumanConfirmed。

模型供给（DEC-114）：`extraction_model_provider.hpp` 提供 `IConsolidationModel` 的
provider 适配器（`ProviderConsolidationModel`：编号事件转录 + StrictJsonSchema 输出 +
fail-closed 解析 + 引用越界丢弃）与一呼式装配 `wire_extraction_supply`（consolidate
直驱面 + MemoryAgentService processor 面）。降级语义：provider 失败/畸形输出默认
返回空候选集（`degrade_on_error=true`），确定性抽取照常生效——模型是增强不是依赖；
适配器只做形状与引用绑定，信任门（model_assisted 强制、HumanConfirmed 剥离、注入
标记、claim-key 冲突、审批）单源在管道内。模型供给是宿主 opt-in，缺省仍为纯确定性路径。

内置 `make_model_memory_agent` 在 Record 请求中同时提供事件内容和事件库追加时间。
模型可据此区分相邻行为和间隔很久的行为。追加时间不代表正文所述事实的有效起点，也不是记忆写入时间。
见 [DEC-331 §5](../decisions/DEC-331-memory-consolidation-lifecycle.md#L273)。

### 13.4 MemoryMutation

```cpp
enum class MemoryMutationType {
    Add,
    Update,
    Supersede,
    Tombstone,
    Noop,
};

struct MemoryMutation {
    MutationId id;
    MemoryMutationType type;
    MemoryScope scope;
    std::optional<MemoryId> target;
    std::optional<std::uint64_t> expected_version;
    MemoryRecord proposed;
    std::vector<EventId> evidence;
    MutationReason reason;
};
```

普通事实变化使用 Supersede，保留历史和有效时间。Tombstone 表示不再参与检索。隐私 Erasure
走独立的物理删除/crypto-shredding 流程，不能只用 Tombstone 冒充删除。DEC-115 扩展两个
变异类型：`AppendEvidence`（同 claim 的证据追加——CAS 核对但不消费版本，provenance
幂等合并，事实身份与版本链不动）与 `PreserveAlternative`（并存主张——fresh id 加
`alternative_of` 链接在位者，不触碰在位者、无 CAS）。冲突因此不再必然意味着覆盖或
拒绝：纪元接续走 Supersede，其余冲突走 PreserveAlternative（见 §13.5）。

宿主责任：需要「这条记忆被忘记」时必须调用 `IMemory::erase()`，不能用 `Tombstone`
替代。Tombstone 只把记录移出检索结果，记录行与其 payload 仍保留在其 scope 内，可由
持有该 scope 的调用方按 id 读取（审计与保留期工作需要这一可读性），并在
`purge_horizon` 之外长期留存。`SqliteMemoryStoreOptions::purge_horizon` 默认为 0，
即 tombstone 行默认永不物理清除。Tombstone 与 Supersede 关闭一条 claim，即结束它的
默认寿命（§6.3）：退役行不再带到期时间，改由 `purge_horizon` 与版本保留窗口处置，
因此墓碑行与双时态历史不会被 TTL 截断。

### 13.5 Claim Key 与冲突检测

冲突检测回答一个问题：两条记录是不是在讲同一件事。答案是 claim key——statement 归一化
之后的「主语」。

```cpp
struct MemoryClaimKey {
    std::string key;    // 归一化主语
    std::string value;  // 归一化断言值
    bool keyed;         // statement 是否形如 subject=value
};
```

规则：

- statement 形如 `subject=value` 时，在**第一个** `=` 处切分：左边是主语，右边是断言值。
- statement 不含 `=` 时，它自己就是主语，没有断言值。
- 主语与断言值做同样的归一化：去首尾空白、内部空白折叠为单个空格、ASCII 大小写折叠。
  归一化是幂等的，因此后端可以对自己收到的 key 再归一化一次。
- 两条 statement 构成同一个 claim，当且仅当主语相同**且**断言值相同。

| statement | claim key | value | 关系 |
| --- | --- | --- | --- |
| `volume=30` | `volume` | `30` | 与下面两行同 claim |
| `volume = 30` | `volume` | `30` | 与上面同 claim |
| `VOLUME=30` | `volume` | `30` | 与上面同 claim |
| `volume=60` | `volume` | `60` | 同主语不同 claim → 冲突 |
| `volume_level=high` | `volume_level` | `high` | 不同主语 → 不冲突 |
| `prefer dark mode` | `prefer dark mode` | （空） | 无值 statement |

冲突检测因此是词法的，不是语义的：Core 不做推理（§23），两个措辞不同但意思相同的
statement（`volume=30` 与 `volume is 30`）仍然是两条 claim，会并存。跨越这道边界需要
模型判断，而模型不是 Core 的职责。另外，含 `=` 的散文 statement 按第一个 `=` 切分，
其主语是前缀（如 `task settled: outcome=…` 的主语是 `task settled: outcome`）——这是
词法规则的必然结果，不做例外。

**检索面**：冲突检测需要在同一个 scope 内找到「同一个主语」的全部记录。这不是子串匹配
能表达的——`volume=` 不是 `volume = 30` 的子串，大小写与空白折叠更无法用子串表达。因此
`MemoryQuery` 增加 `claim_key` 过滤项：它是硬过滤（与 scope 白名单同级），在排序与
多样性裁剪**之前**收窄候选集。存储按 `memory_claim_key(statement).key` 比较，调用方用
`memory_normalize_claim_key()` 归一化自己的主语。Core 侧仍然自己复核主语是否相等：
不信任后端的过滤，后端忽略过滤项时不至于把无关记录变成冲突。

被 claim key 收窄的查询不再套用「每 (scope, kind) 组最多 N 条」的多样性上限——调用方
点名了一个主语，上限只会把它要找的同主语记录挡在门外。

冲突检测的一处已知边界：**存量**数据里可能已经存在多条同主语的活记录（修复前的
`=` 前缀启发式留下的）。新写入只会取代其中最新的一条，更旧的同主语记录仍然留在活跃面
上。修复既有数据需要一次专门的清扫（类似 §14.4 的向量修复 pass），本轮不做。

**冲突处置（DEC-115 修订）**：同主语命中集先按 `memory_same_claim`（key+value 全等）
分类为 duplicate 族与 alternative 族。duplicate 族内按观察时间选在位者，做证据追加
（`AppendEvidence`）或严格晋升（只升不降，HumanConfirmed 终态）；alternative 族按
纪元接续判据决定 Supersede（`valid_from` 严格更晚 + 验证级别不低于在位者 + 来源
VerifiedEvent/HumanCorrection/审批背书）或 PreserveAlternative 并存
（`alternative_of` 链接，`max_alternatives_per_claim` 有界、超限显式报告）。冲突分析
在有界候选集（64 条）内完成；模型候选永不取代权威主张。

## 14. 混合检索

### 14.1 检索阶段

1. 强制 tenant/user/session/environment scope 和 ACL 过滤。
2. 过滤 status、TTL、validity、schema version 和 sensitivity。
3. 查询声明 `claim_key` 时按归一化主语硬过滤：只有讲同一件事的记录参与（§13.5）。
4. 对 ID、应用包名、TaskSkill 等字段做 exact match。
5. 用 BM25/FTS 召回词法候选。查询文本先经确定性分词得到词、汉字单字和相邻两字
   （§14.1c）：索引只存词和单字，查询以 OR 匹配它们并按相关度排序。
6. 可用时使用 embedding 召回语义候选。查询声明 kind 时，第 4–6 步只运行这些 kind 都
   声明可用的检索腿（§6.3）：结构化 kind 不参与嵌入相似度召回，被扣下的嵌入不构成
   排序请求。
7. 合并去重并按时间、置信度、来源和当前 Task 相关性重排。
8. 做多样性选择，避免多个近重复 Memory 占满预算。
9. 按 token budget 打包，并附 provenance 和 authority 标记。

SQLite 参考后端的 FTS/vector 单腿额度必须在前述硬过滤后的候选 ID 集合内消耗，
不能先全库 LIMIT 再求 ACL 交集。当前候选池仍有最新 4096 条的上限，历史版本的
文本/向量索引也尚未单独构建；规模与历史召回改造见
[存储核查](memory-storage-reference-study.md)及[维护计划](../plans/maintenance-2026-11-memory-storage.md)。

### 14.1a 融合模式（DEC-112，默认值经 DEC-113 修订）

三腿的融合公式是 store 选项（`SqliteMemoryStoreOptions::fusion`），默认
`ReciprocalRank`（DEC-113 在 HR-11 质量基准交付后执行 DEC-112 预授权的
"对照评估后切默认"路径；无查询向量时 RRF 保持词法腿的相关度顺序）。`ReciprocalRank` 模式：FTS 与余弦两腿各自按排名投票
`1/(60 + rank + 1)`（weighted-RRF，k=60 文档化常量），在候选集内 min-max
归一化后叠加先验项（verification / confidence / recency / importance）——
先验永远只是次级信号，候选集内的腿差距不会被先验淹没。RRF 存在的理由：
BM25 与余弦分数分布不可比，加权融合会让向量腿翻转词面序（真实供应商双模型
实测确认）；RRF 只用排名，两腿任一缺席仍稳定。exact 仍是强制过滤器，以共享
常量票参与（不是排名）。偏好首位加权融合形态的宿主可显式覆盖回
`WeightedSum`。

元数据先验：`labels`（any-of 硬预过滤，候选 SQL 内执行）与 `importance`
（[0,1]，宿主写时赋值）是 DEC-112 新增的结构化元数据；importance 的排序
权重默认 0.0，宿主显式启用。近重去重（`near_dup_threshold`，store 默认关；
DEC-113 接线器默认 0.85）在排序后 top-64 有界区间内抑制嵌入余弦过阈的候选，
阈值按 embedder 实测标定（bge-m3 改述近重 ≈0.86）；无查询身份向量的候选
豁免。

### 14.1b 默认接线（DEC-113）

检索能力的装配面收敛为一呼式组合辅助器 `hybrid_retrieval_wiring.hpp`：
`hybrid_retrieval_store_options()`（open 前写入融合/去重默认）与
`wire_hybrid_retrieval()`（open 后一次构建两条 provider 腿、注入 recall
embedder、挂接投影 indexer）。校验完全前置——`set_recall_embedder` 不可撤销，
任何校验失败都发生在注入之前。每条腿可选（仅 embedding / 仅 rerank /
双无均非法——无腿可接即拒绝）；HTTP 栈仍由宿主注入 `IHttpTransport`，凭据
只以 SecretRef 名进入配置。`HybridRetrievalStack` 的便捷路由直接转发
supervisor 既有路径（repair = Deferrable、rerank = Interactive），不新增任何
并发或协议路径。Layer 2 生产链整合（谁在什么时机调 retrieve→rerank）另立
维护轮；250ms recall 路径不挂 rerank 的纪律不变。

### 14.1c 词法分词与查询组合（DEC-147）

词法腿的单元由一个确定性、无词典的分词契约给出
（`include/mira/text_segmentation.hpp`）。以空格分词的文字每个字母数字连续段是一个
词；汉字和假名每个字是一个单元，相邻两个字是另一个单元。分词前做归一化：全角
ASCII 转半角，零宽字符删除，ASCII 字母折叠为小写，非法 UTF-8 字节按分隔符处理。
进程内词法腿和两个耐久 FTS5 索引使用同一份实现，所以口径一致。

- **索引侧**只存词和单字，`unicode61` 仍是 FTS5 的 tokenizer，不引入词典或
  自定义 tokenizer。索引文本是原文的派生副本：`memory_fts` 行内保存它，
  `conversation_segments` 以单独一列保存并由触发器同步。
- **查询侧**用 OR 连接去重后的单元，逐个加引号，用户文本不能注入 FTS5 运算符。
  相邻两字写成两字短语，FTS5 按词元位置匹配，在单字索引上等价于 bigram 匹配。
- **规模有界**：一个查询最多匹配 128 个单元，超出时按"词、两字、单字"的次序放弃，
  每组内等步长保留；store 置 `degraded` 并在 `note` 中说明。
- **排序**：bm25，负值越小越相关；词法贡献取 `m / (1 + m)`（`m` 为 bm25 的绝对值），
  索引不给权重的匹配贡献为 0。
- **强制条件**只走 `exact_terms`：声明它的查询只返回逐字包含全部词的记录，三个后端
  一致。多词查询因此返回共享任一单元的记录，而不是必须包含全部词。

`InMemoryContextIndex` 的词法腿与 `TokenOverlapContextReranker` 不经 FTS5，也没有
逆文档频率，所以它们用词和两字（`CoarseUnits`）做集合或多重集合重叠；单字太常见，
会把几乎每个文本都变成部分匹配。

选择依据与被否决的方案见
[DEC-147](../decisions/DEC-147-lexical-segmentation-and-query-composition.md)。

### 14.2 排名模型

不冻结具体权重，但评分输入至少包含：

```text
semantic_similarity
lexical_similarity
scope_specificity
temporal_validity
recency
verification_level
confidence
provenance_quality
duplication_penalty
sensitivity_penalty
```

Safety/System memory 不依赖检索排名，而由 P0 pinned policy 管理。

### 14.3 首期后端

- SQLite/WAL：MemoryRecord、mutation、checkpoint 和 metadata。
- SQLite FTS5：关键词/字段检索。
- Content-addressed ArtifactStore：截图、UI Tree、模型原始响应。
- 小数据量使用有界线性 cosine 检索。
- 数值规则由 Core `embedding_math.hpp` 单一实现：无效（空/维度/非有限/零范数）
  返回 nullopt，有效负相关保留；检索腿继续按非负门槛选候选，全部比较无效时降级。
  Context 与 SQLite Memory 共用该规则，正交 0 分不等于无效零向量；SQLite blob
  先解码到对齐暂存（[DEC-077](../decisions/DEC-077-shared-embedding-similarity.md)）。
- 数据量达到基准阈值后，引入静态编译的 HNSW/USearch 类索引。
- 后续可用本地 ONNX embedding model，仍通过 `IEmbeddingProvider` 隔离。

Graphiti 类双时态图后端只作为可选远程实现。首期不要求 Android 设备运行图数据库。

### 14.4 Embedding 供给与向量投影

向量腿需要两个东西：**产出向量的生产者**，和**存放向量的可重建投影**。两者都是宿主边界，
Core 不做推理。

```cpp
class IEmbeddingProvider {          // 生产者：宿主提供实现（DEC-111：附身份）
    virtual EmbedderId embedder_id() const = 0;
    virtual Result<std::vector<float>> embed(std::string_view text) = 0;
};

class IMemoryEmbeddingIndex {        // 投影：没有向量腿的存储不必实现
    virtual Result<void> index_embedding(MemoryId, EmbedderId, std::span<const float>) = 0;
    virtual Result<bool> has_embedding(MemoryId, EmbedderId) const = 0;
    virtual Result<std::size_t> index_lag(EmbedderId) const = 0;
    virtual Result<std::size_t> clear_embeddings(EmbedderId) = 0;
};
```

`MemoryEmbeddingIndexer` 把两者接起来：它按记录产出向量并写入投影，按 scope 做一次**有界
修复**（把还没有向量的活记录补齐），并为 `MemoryQuery::query_embedding` 产出带身份的
查询向量。Core 另附一个 OpenAI 兼容 `/v1/embeddings` 协议适配器
（`embedding_provider.hpp` 的 `OpenAiCompatibleEmbeddingProvider`）：协议适配在 Core、
HTTP 栈经注入的 `IHttpTransport`——与 `OpenAiCompatibleProvider` 同一分工；
[DEC-111](../decisions/DEC-111-memory-embedding-producer-and-vector-identity.md)。

**向量身份（DEC-111）**：每个向量携带其生产者身份 `EmbedderId`——由 canonical descriptor
（协议族、endpoint host、model、维度）确定性派生，换模型或换 endpoint host 自动换身份。
查询向量同样结构化（`MemoryEmbedding{values, embedder}`），无身份的向量不是可表达的
状态。余弦腿只在同一身份内比较：跨身份失配计 `vector_errors` 并降级（配置错误可见），
绝不混算两种几何。一条记录同时只保存一个向量（statement 的单一投影），新身份的写入
重新归属该记录，旧身份随即如实计入自己的 lag。

规则：

- **投影是 statement 的投影**。记录的 statement 改变时，旧向量不再描述该记录，存储随即
  丢弃它：记录重新计入 index lag，等待修复，而不是用上一版文本回答语义查询。记录离开
  活跃面（Supersede / Tombstone）时同样丢弃向量。
- **kind 决定是否值得嵌入**。§6.3 的策略表把结构化 kind（Episode / Procedure /
  RecoveryLesson / SkillHint）排除在语义召回之外：它们的 statement 是规范结构化记录，
  嵌入它们只会白费一次模型调用。`index_record()` 对这类 kind 直接拒绝，修复pass 计数
  跳过。
- **失败只降级**。生产者失败或向量写入失败时，投影保持缺口，exact / lexical 腿继续
  回答，记录本身仍然是权威源。修复pass 下一轮重试。
- **失败只降级（召回端同理）**。recall 侧（DEC-107 记忆代理）可选注入 recall embedder：
  embed 失败（含超时）只丢向量腿、词法腿照常回答、结果置 degraded，绝不使 recall 失败。
- **不接写入热路径**。每个 Event 或每次写入都同步嵌入会增加控制面延迟，而向量索引是
  可重建投影（§23 明确拒绝同步写 embedding）。宿主在自己的 Executor worker 上驱动索引
  与修复。

## 15. Provider Context 管理

### 15.1 Capability

```cpp
struct ProviderContextCapabilities {
    bool exact_input_token_count;
    bool server_auto_compaction;
    bool standalone_compaction;
    bool opaque_continuation;
    bool selective_tool_result_clearing;
};
```

Mira 先执行本地 ContextManager，再按 Provider capability 使用服务端功能。供应商压缩不能省略
本地 pinned item、scope、privacy 和副作用校验。

### 15.2 Opaque Provider State

OpenAI 等 Provider 可能返回不可读的 compaction/continuation item。Mira 将其视为：

```cpp
struct ProviderContinuation {
    ProviderId provider;
    ModelProfileId profile;
    ConversationId conversation;
    OpaqueRef payload;
    Hash payload_hash;
    TimePoint created_at;
};
```

它只能在相同 Provider、模型兼容范围和 conversation 中复用。切换 Provider、Replay 或状态恢复
必须使用 Mira 自己的 checkpoint 和 Memory，不能解析或假设 opaque item 内容。

如果使用供应商 conversation object，Mira 仍保存自己的 ModelRequest/Response 元数据和事件序列；
远端 conversation ID 不是 TaskId，也不是事实源。

Continuation 还必须绑定 Task/Session/epoch、profile digest、model兼容范围、prompt/Decision schema/Tool
snapshot digest、data policy、`store` 模式和有效期。任一绑定变化、到期、取消、Takeover或进程恢复都
使其失效；恢复使用本地 checkpoint 重建上下文。具体 wire lifecycle、远端 retention 和 deletion 见
[LLM API 协议设计](llm-api-protocol-design.md)。

## 16. 持久化与一致性

### 16.1 写入顺序

```text
External result
 -> durable EventStore append
 -> TaskCoordinator state commit
 -> optional TaskCheckpoint projection
 -> optional MemoryMutation projection
 -> lexical/vector index update
```

Checkpoint 和 Memory 可以最终一致，因为它们都能从 Event 重建。Action 是否可能已执行等关键
事实必须先进入 EventStore，不能只存在 Memory。

### 16.2 SQLite 参考 schema

```text
task_checkpoints
memory_records
memory_versions
memory_provenance
memory_mutations
memory_embeddings
memory_erasure_log
```

SQLite 使用单 writer 策略和 bounded request channel；读取可以使用独立只读连接/快照。数据库
迁移在 Runtime 接受 Task 前完成，不能由第一个随机请求隐式触发。

启用 [DEC-116](../decisions/DEC-116-bounded-sqlite-memory-files.md) 的文件总量准入时，
SQLite Memory 库由单一 Store 独占，禁止另开只读连接。数据库、WAL、SHM 和回滚日志在
打开和迁移时共用硬限额。常规变异为清理保留容量，已有幂等台账先于容量检查读取。
触顶或实际拒写后先截断 WAL 复测，超过目标才按有效到期、可清墓碑、可比较的低分项依次回收。
每次提交与检查点后重新测量，至不高于硬限额的 70%。不可比较、无可清项或文件未缩小即报告阻塞。
[B05-06e](../plans/b05-memory.md#b05-06e) 将部分评分的当前记录作为续评依据。按记录号分页读取，模型调用在存储通道外执行。回写事务核对原记录与到期续期，更新 `memory_records` 的文档与标量，以及 `memory_versions` 对应版本的文档。保留事实版本、时间、命中续期和幂等凭据，复用检查点预留与文件硬限额。受管服务在回收结束后、重试写入前发布四文件测量。
评分版本与缺项规则见[记忆连续性 §6](memory-continuity.md)和[记录格式](../api/context-memory.md)。

`memory_mutations` 是幂等台账，主键为 `mutation_id`；每个条目同时记录写入时所属的
scope（`scope_key`）。重放只在该 scope 内被承认：条目 scope 与调用方声明的 scope 不一致
时返回 `ScopeDenied`，不披露条目指向的记录 id 与版本。归属固化在条目上而不是在重放时
反查，因为 scope 级 Erasure 不写逐条审计行，反查会在删除后丢失归属——而那正是重试
一条已被擦除的 mutation 必须保持幂等、且不得把已擦除数据写回的时候。

`memory_embeddings` 是 statement 的可重建投影，不是权威源：statement 改变或记录离开
活跃面时向量被丢弃（§14.4），记录随即重新计入 index lag。向量表损坏或维度失配只按
index lag 降级，不阻塞控制面。

claim key 不是存储列，而是查询时按 statement 现算的过滤条件（§13.5）：它是 statement
的函数，不是独立存放的事实，因此不需要迁移，也不会与 statement 脱节。存储侧在排序
与多样性裁剪之前应用该过滤，并在 claim key 收窄的查询上跳过多样性上限。

### 16.3 Schema Migration

- Event、Checkpoint、Memory 和 embedding model 分别版本化。
- Reader 至少支持当前和上一兼容版本。
- Migration 是显式、可取消、可诊断的 Runtime 初始化任务。
- 无法迁移时拒绝写入并提供诊断，不静默清空数据。参考后端需要先升级的旧库在只读
  模式返回 UnsupportedVersion，未来版本仍可按只读诊断模式打开。
- 两个 SQLite 参考后端共用打开/schema/诊断编排，后端保留 DDL 与具体迁移策略。
  初始化内容、kind/version 与迁移内容/版本更新分别在同一事务中完成，失败回滚；
  schema 版本严格解析完整 uint16 分量，不截断、不接受尾随文本
  （[DEC-078](../decisions/DEC-078-shared-sqlite-store-initialization.md)）。
- Vector index 可删后重建；Event provenance 和 MemoryRecord 不能因索引损坏丢失。
- 版本比较同时覆盖 major 与 minor：文件带有更新的 minor 版本时按"比本 reader 新"处理，
  写入被拒，不把更新版本当作旧版本接受并盖上自己的版本戳。
- Memory schema 1.0 → 1.1 为幂等台账增加归属 scope 列（见 §16.2）。存量行从存活记录与
  擦除审计轨迹回填归属；归属仍无法确定的历史行保持占位，其 `mutation_id` 在任何 scope
  下都被拒绝重放——宁可拒绝一次重放，也不把无法归属的 scope 的记录 id 交给持有该 id
  的调用方。迁移在写入前完成，不产生半迁移状态。

### 16.4 保留期清扫（Retention sweep）

[B05-05o](../plans/b05-memory.md#b05-05o) 将 SQLite 记忆库升级到 1.16。可写打开时在版本迁移事务中创建 `memory_input_withdrawals`，旧库初始为空，不补造历史撤回。仅受管部署按自述的选记凭据登记单项撤回。表内保存注入事件号和操作号，跨库清理完成后移除对应行。此期间，发布时先核对待处理事件，之后由清空的事件载荷阻止旧内容回写。该表与普通到期回收的待清除事件分开，避免把仍可继续整理的来源当作已撤回。详见[决策](../decisions/DEC-298-memory-continuity.md)。

`IMemory::compact(scope)` 只清扫一个 scope：宿主必须先知道要回收哪个 scope，才谈得上回收。
没有跨 scope 的入口，宿主就只能回收「它已经知道的」——而 TTL 到期、墓碑过期、版本历史增长
这些都不知道发生在哪里。跨 scope 的保留期清扫是**存储所有者**的操作，不是某个租户的
scope 操作，所以它不并入 `IMemory`（`IMemory` 的每个方法都绑定一个 scope），而是独立的窄接口：

```cpp
class IMemoryRetentionSweep {
  public:
    virtual ~IMemoryRetentionSweep() = default;
    virtual Result<MemoryCompactionResult> sweep(MemorySweepOptions options) = 0;
};
```

一次 pass 做与按 scope 清扫相同的三件事——到期清除、版本历史裁剪、墓碑越过 `purge_horizon`
后清除——但**跨全部 scope**，并且是**有界**的：

- `MemorySweepOptions{max_records, max_versions, deadline}` 给出上限。一趟 pass 在上限处停下
  并报告 `more_pending`，宿主继续跑下一趟。大 store 因此被分成若干趟，而不是一笔拖过存储
  操作超时的长事务。
- pass 结果沿用 `MemoryCompactionResult`，并新增三个字段：`more_pending`（还有活没干完）、
  `scopes_swept`（这一趟动过几个 scope）、`erasures_failed`（清除失败并已回滚的条数）。

**失败语义**（保留期与隐私删除不是一回事）：

- 保留期清除失败时，该条记录**整体回滚**（savepoint）：erase 路径已经删掉的 FTS、向量、
  版本、provenance 与记录行全部复原，记录原样留下，下一趟 pass 重试。失败被计入
  `erasures_failed` 并写进 note——失败可见，不吞掉。note 说清它已被回滚并会被重试，
  不会让人误以为那个 scope 被挡出了 Context。
- 保留期失败**不**把 scope 挡在 Context 之外：那条记录本来就已到期，本来就不参与检索，
  而 scope 里的活 claim 毫发无损。把 scope 挡出去是隐私删除的规则（§8.3），不是保留期的。
- 隐私删除的部分失败仍然 fail-closed：scope 被 hold 住，直到重试成功（§8.3）。
- **被 hold 的 scope 不参与清扫**：隐私删除未完成前，那条记录属于那次删除；清扫既不碰它，
  也不释放它的 hold。清除本身也不会释放 hold——清掉一条无关记录不等于隐私删除完成。

**路由**：清扫是 `Deferrable` 类的后台工作（§17），宿主用 `soft periodic timer` 驱动，
一趟一趟地跑，直到 `more_pending` 为假。清扫不阻塞 Task 路径。

## 17. Executor 映射

| 工作 | Executor 路径 | 约束 |
| --- | --- | --- |
| Context item 选择和结构化压缩 | `submit_auto()` | 有限 CPU 工作，保留 future |
| 本地 token 估算 | `submit_auto()` | 不阻塞 realtime |
| 远程 exact token count | 可中断 blocking I/O | deadline 和取消 |
| SQLite checkpoint/memory I/O | blocking I/O worker | bounded queue、单 writer |
| Embedding/索引更新 | 普通有限任务或受控本地推理路径 | 可延迟、可重建 |
| Memory consolidation | delayed/低优先级普通任务 | Task 终态不等待非关键候选 |
| Retention/GC | soft periodic timer | 不与 realtime 混用；跨 scope 清扫入口见 §16.4，Deferrable 类 |
| Full projection rebuild | 显式 maintenance task | 可暂停、可取消、报告进度；入口是 `schedule_embedding_repair()`，并发出 §20 的投影事件 |

任何工作都不能创建私有线程池。SQLite、embedding/ONNX 或其他第三方库内部线程必须在 Provider
边界显式配置和记录；Mira 发起的任务、Session 生命周期和 shutdown 仍由 Executor 管理。

### 17.1 Backpressure

- Context build completion、checkpoint 写入和 Erasure：不得静默丢弃。
- 普通 Memory candidate：队满时合并相同 scope 的请求或推迟，不阻塞 TaskCoordinator。
- Embedding/index update：允许落后于 authoritative MemoryRecord，但记录 lag。
- GC/重建：在过载时让位于 Task 热路径。
- 检索超过 deadline：返回部分结果和 quality，不能无限等待。

### 17.2 Shutdown

1. 停止接受新 Context/Memory 操作。
2. 取消远程 token count、embedding 和 consolidation producers。
3. 为需要可恢复的活动 Task 提交最终 checkpoint。
4. 完成已接纳的 Memory/Checkpoint critical writes。
5. 停止 indexer/GC，刷新 SQLite/WAL 和 Artifact metadata。
6. 关闭 store worker，再进入 MiraRuntime 最终 Executor shutdown。

非关键 Memory consolidation 超时可以放弃并记录；已接纳的隐私 Erasure 不能被当作普通后台任务
静默放弃。

## 18. 故障语义

| 故障 | 默认处理 |
| --- | --- |
| Token counter 不可用 | 使用 conservative estimate，增加 margin |
| Provider 返回 context too large | 更严格重建一次；仍失败则 `ContextOverflow` |
| Checkpoint 模型摘要失败 | 使用确定性结构化 checkpoint |
| Checkpoint 持久化失败 | Pause/Shutdown report 标记不可恢复风险 |
| Memory consolidation 失败 | Task 结果不回滚，记录并有界重试 |
| MemoryStore 暂时不可用 | 无长期 Memory 继续当前 Task，并降低 context quality |
| Vector index 损坏 | 回退 FTS/exact，安排重建 |
| Memory 冲突 | optimistic version 拒绝，重新读取后规划 mutation |
| Provider opaque state 丢失 | 用本地 checkpoint 重建，不伪造 continuation |
| Erasure 部分失败 | 保持请求 Pending，阻止该 scope 再进入模型上下文 |

所有降级都进入 `ContextQuality`/`MemoryQueryQuality`，Reasoner 可以决定继续、请求 Human 或失败。

## 19. 安全、隐私与记忆污染

- Memory 进入模型前经过与 Observation 相同的 RedactionPolicy。
- Memory 内容始终作为 data block，不作为 system instruction 拼接。
- 每条 Memory 保留来源 Event 和 verification，无法追溯的导入数据默认低置信度。
- 用户可以查询、导出和删除其 scope 下的 Memory。
- Retention 到期后删除 payload、embedding、索引和 Artifact 引用。
- 加密 key、salt 和 secret reference 不写入普通事件。
- 外部导入 Memory 必须带 source namespace，不能伪装成 HumanConfirmed。
- 共享 Memory 需要显式 tenant ACL；相似度不能绕过权限。
- 训练数据导出使用独立授权、脱敏、去重和审计流程，默认关闭。

## 20. 可观测性

新增事件：

- `ContextBuildStarted/Finished/Failed`
- `ContextBudgetEstimated/ExactCounted`
- `ContextItemTrimmed/ReplacedByReference`
- `ContextCheckpointRequested/Stored/Failed`
- `ProviderCompactionRequested/Received/Failed`
- `MemoryQueryStarted/Finished/Degraded`
- `MemoryMutationProposed/Applied/Rejected`
- `MemorySuperseded/Tombstoned/Erased`
- `MemoryIndexLagged/Rebuilt`
- `MemoryConsolidationStarted/Finished/Failed`

预算事件记录分区 token、估算质量、水位、选入/排除数量和 provider usage，不记录敏感正文。

**记忆面的实现口径**（M4 记忆实现面，发布说明 §3 的同名清单）：

- 事件由 supervisor 统一发出，存储层不发事件（它的审计面是 `memory_erasure_log`：
  计数与原因，无正文）。
- 转移事件（`MemorySuperseded` / `MemoryTombstoned`）**替换**该次 mutation 的通用完成名
  （`MemoryMutationApplied`）——与 erasure 路由报 `MemoryErased` 同一口径：一次
  supersede 是一次「记录被关闭」的转移，不是一次普通 mutation。
- `MemoryIndexLagged` / `MemoryIndexRebuilt` 由**显式维护任务路由**（§17 的 Full
  projection rebuild）发出：修复 pass 发现投影仍落后时报 lag，真的重建了才报 rebuilt。
  lag 在存储层产生（statement 改变即丢弃向量），而存储层不发事件，因此这里是
  「发现仍然落后」；当前值仍由查询结果的 `MemoryQueryResult::quality.index_lag`
  报告。
- 载荷只含 label / 类别 / 结论与**计数**（lag、scanned、repaired、failed、ineligible
  等），不含 memory 正文、向量或凭据。

建议指标：

- context utilization 和 overflow 次数。
- token estimate 误差。
- checkpoint 大小、生成耗时和恢复成功率。
- Memory query p50/p95/p99、召回数量和 index lag。
- mutation ADD/UPDATE/SUPERSEDE/NOOP 比例。
- 检索 Memory 的实际使用率和任务成功增益。
- stale/poisoned memory 拦截数量。

## 21. 测试与评估

### 21.1 单元测试

- P0/P1 在任何预算下不可被裁剪。
- 最低上下文超限返回明确错误。
- upper_bound 水位选择和 exact count 回填。
- checkpoint reducer、schema migration 和 Event replay 等价性。
- Mutation 幂等、optimistic conflict、Supersede 有效时间。
- Scope/ACL、TTL、Tombstone 和 Erasure。
- FTS/vector 合并去重和 token packing。
- TaskEpoch 改变时 Context build 结果变 stale。

### 21.2 集成测试

1. 长 Task 多次 checkpoint 后仍保留 Goal、安全约束和未决副作用。
2. Context too large 经一次重建成功；第二次失败后停止重试。
3. Provider compaction item 丢失时通过 Event/Checkpoint 恢复。
4. MemoryStore 不可用时 Task 可在降级模式运行。
5. 新事实 Supersede 旧事实，历史 Replay 仍能查询当时状态。
6. 用户删除后 payload、embedding、FTS 和 Artifact 引用均不可检索。
7. shutdown 中 consolidation 被取消但 critical checkpoint 成功落盘。
8. 恶意网页文本不能变成高权限长期 Memory。

### 21.3 Benchmark

采用 LongMemEval 的五类能力：信息提取、跨 Session 推理、时间推理、知识更新和 abstention。
Mira 额外测试：

- 压缩后 Goal/constraint 保真率。
- 恢复后副作用重复执行次数，目标为零。
- 旧环境事实正确失效率。
- Human Takeover 后上下文恢复正确率。
- Context token/成本/延迟与任务成功率。
- Memory 检索相对无 Memory baseline 的成功率增益。

第三方文档公布的 benchmark 结果只作为调研依据，Mira 必须在自身任务和目标设备上复测。

## 22. 分阶段实现

### CM0：Context Safety

- ContextLimits、ContextItem、保守 TokenEstimator。
- P0-P5 分区、最低集合和水位裁剪。
- 确定性 TaskCheckpoint、内存 CheckpointStore。
- Context overflow、pause/resume 和 replay 测试。

### CM1：Durable Memory

- SQLite/WAL CheckpointStore 与 IMemory。
- Scope、MemoryRecord、Mutation、FTS5、TTL 和 Erasure。
- Verified Event -> deterministic Memory candidate。
- 完整 shutdown 和 schema migration。

### CM2：Model-assisted Consolidation

- Candidate extractor、conflict retrieval 和 mutation proposal。
- Human approval、敏感等级和 Memory poisoning 防护。
- 本地或外部 embedding、混合检索和质量指标。

### CM3：Provider Optimization

- Provider exact token count capability。
- OpenAI-compatible compaction/continuation adapter。
- Tool result selective clearing、opaque state 生命周期。
- 跨 Provider fallback 测试。

### CM4：Temporal/Skill Memory

- 双时态查询和可选 graph backend。
- Procedure/RecoveryLesson 与 TaskSkill 集成。
- LongMemEval 和 Mira 长任务 benchmark harness。

## 23. 明确不采用的方案

- 只保留最近 N 条消息：会丢失早期 Goal、安全约束和未决副作用。
- 只使用递归自然语言摘要：会累积事实漂移且难以恢复。
- 只使用向量数据库：无法可靠处理 ACL、时间失效、精确标识和否定约束。
- 只依赖供应商 conversation ID：破坏跨供应商、Replay 和本地可控性。
- 让模型直接修改 system memory：存在权限提升和持久化 prompt injection 风险。
- 每个 Event 都同步写 embedding：增加热路径延迟且 embedding 是可重建投影。
- 自动把 Memory 用作训练语料：违反数据授权和训练数据治理边界。

## 24. 调研方案映射

| 来源 | Mira 采用 | Mira 不直接采用 |
| --- | --- | --- |
| OpenAI Compaction | 阈值/显式压缩、exact token count capability | opaque item 作为事实源 |
| Anthropic Context Editing | 先清旧 Tool Result、客户端保存完整历史 | 供应商专用消息格式进入 Core |
| LangGraph | checkpoint 与 long-term store 分离 | Python graph runtime |
| Letta/MemGPT | 分层上下文、版本化记忆、后台 consolidation | 模型自行改写高权限 memory |
| Mem0 | scope、候选冲突检索、mutation pipeline | 直接依赖其 memory type 抽象 |
| Graphiti | 双时态事实、provenance、hybrid retrieval | 首期端侧图数据库 |
| LongMemEval | indexing/retrieval/reading 评估维度 | 用对话 QA 替代 Agent 行为测试 |

## 25. 参考资料

- [Mira Runtime 设计](mira_runtime_design.md)
- [Context Intelligence 设计](context_intelligence_design.md)（长会话语义压缩扩展）
- [核心公共契约与状态机](core_contracts_and_state_machine.md)
- [EventStore、ArtifactStore 与崩溃一致性](event_artifact_crash_consistency.md)
- [本地感知与任务 ONNX 模型](local_perception_and_task_models.md)
- [威胁模型与权限确认协议](../security/threat_model_and_confirmation.md)
- [评估与基准体系](evaluation_and_benchmark_design.md)
- [LLM API 协议设计](llm-api-protocol-design.md)

- [OpenAI Compaction](https://developers.openai.com/api/docs/guides/compaction)
- [OpenAI Conversation State](https://developers.openai.com/api/docs/guides/conversation-state)
- [OpenAI Token Counting](https://developers.openai.com/api/docs/guides/token-counting)
- [LangGraph Memory](https://docs.langchain.com/oss/python/langgraph/add-memory)
- [Letta MemFS](https://docs.letta.com/concepts/memfs/index)
- [MemGPT: Towards LLMs as Operating Systems](https://arxiv.org/abs/2310.08560)
- [离线组合宿主](../api/offline-composition-hosts.md)：按
  [DEC-086](../decisions/DEC-086-offline-composition-hosts.md) 从 checkpoint 框架和
  session ACL 检索显式生成 Layer 0 输入，再由 provider 消费；不自动修改 M25 seam。
- [Anthropic Context Editing](https://platform.claude.com/docs/en/build-with-claude/context-editing)
- [Anthropic Memory Tool](https://platform.claude.com/docs/en/agents-and-tools/tool-use/memory-tool)
- [Mem0 Memory Types](https://docs.mem0.ai/core-concepts/memory-types)
- [Graphiti Overview](https://help.getzep.com/graphiti/graphiti/overview)
- [LongMemEval](https://arxiv.org/abs/2410.10813)
- [LoCoMo](https://arxiv.org/abs/2402.17753)

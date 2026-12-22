# 交互协调层

> **历史资料（0.1，2026-12-21 由 M44-05 收窄宿主接口）**：以下装配、头文件和命令行不再是宿主接口。新开发契约见[唯一宿主服务](managed-conversation.md)，B01 不启动服务。

> 头文件：`mira/interaction_coordinator.hpp`
> 里程碑：M28 / M29 / M30（[DEC-068](../decisions/DEC-068-interaction-coordinator-and-principal-input-entry.md)、
> [DEC-102](../decisions/DEC-102-interaction-input-arbitration-and-delivery.md)、
> [DEC-106](../decisions/DEC-106-interaction-durable-recovery.md)、
> [DEC-107](../decisions/DEC-107-interaction-memory-lifecycle.md)）
> 状态：Superseded（M29 已验收；M30 生命周期增量的证据见里程碑）

设计依据见[交互输入归属与投递](../design/interaction-input-delivery.md)。

交互协调层是 Mira 的**主体级输入入口**。宿主把一次用户输入交给
`InteractionCoordinator::submit_input()`，协调层自己决定它属于哪个内部
Session/Task、准备该工作的上下文，并把结果关联回这条输入。调用方**不需要**
预先知道 `SessionId`，也**不需要**自己决定「新建还是延续」。

协调层位于 `MiraRuntime` **之上**、宿主**之下**（DEC-068 §1）。它**不实现第二套
Session/Task 状态机**：所有状态变化仍只经 `MiraRuntime` 的既有命令面发生；它也
**不创建也不运行** Agent Loop：宿主通过 `IUserInputSink` 注册面绑定已经在运行的
Loop。

```text
宿主（Mirage / 其他集成方）
  │  统一输入口：InputEnvelope
  ▼
InteractionCoordinator  ── 主体注册表、路由裁决、幂等台账、结果关联
  │              │
  │              └── IUserInputSink 注册面（task_id → 已在运行的 Loop）
  ▼
MiraRuntime（Session/Task/Action，唯一状态机 owner）
```

## 幂等台账（`IInputLedger`）

台账是**存储所有者级的窄接口**，不并入 `IMemory`，也不并入
`IMemoryRetentionSweep`（DEC-068 §4）：`IMemory` 的每个方法都绑定一个 scope，
而输入台账是主体级、跨会话、跨重启的。

- `admit(envelope)`：**原子**登记一次输入。窗口内的重复 `input_id` 返回既有条目
  并置 `duplicate=true`，**不产生第二次副作用**；窗口外的重复 `input_id` 返回
  **明确过期拒绝**（`InteractionDomainCode::InputExpired`），**不得**被当作新输入
  执行。
- `lookup(input_id)`：读取一条输入的当前记录。
- `advance(input_id, transition)`：登记一次生命周期迁移（阶段、归属、澄清、
  错误）。迁移是耐久的，阶段**永不回退**。

同一分区的 `input_id` 绑定接纳时的 `(tenant_id,user_id)`；其他主体复用时返回
`InputConflict`，不返回原回执。重复回执前重验能力；撤销授权后不能通过重试读到旧结果。
`advance()` 在 ProcessCrash ack 后才发布内存状态，追加失败不提前变更阶段或归属。
已绑定输入不能重新绑定其他任务；迟到澄清不能倒退阶段。追加失败可能已提交而丢失
回执，因此参考账本会封锁后续写入，`check_writable()` 返回 LedgerUnavailable；宿主需
停止生产者、关闭并重开协调层。读取仍是最后确认的投影，不能据此盲目重试。
EventStoreInputLedger::rebuild() 成功后解除封锁；恢复存储下的队列也应一并重建。旧 accepted 记录从
`principal_ref` 恢复绑定；缺失绑定时不可通过重复提交获取回执。

去重键是宿主提供的 `input_id`，**不是内容哈希**：内容相同但 `input_id` 不同的
输入**不**判为重试。

`EventStoreInputLedger` 是参考实现：它把 `mira.interaction.*.v1` 事件写入
EventStore 的一个**专用主体级分区**（`interaction_ledger_partition()`，Mira 拥有的
常量分区，使重启后的进程无需持久化 id 即可找到同一条耐久流）。`rebuild()` 从该
流重放重建索引；`reclaim_expired()` 回收窗口已过的记录。台账索引本身有界
（`InputLedgerOptions::max_entries`）；rebuild 超出该界显式失败，不发布半个索引。
字节预算归 DEC-069 / M31。持久化配置要求 EventStore 实际提供 ProcessCrash ack，
`MemoryEventStore` 的 Buffered ack 不满足条件；测试可使用明确标注的模拟回执，生产用
FileEventStore 等有相应保证的后端。账本窗口为默认 24 小时；过期回收后的长期键保留
及历史淘汰仍归 M31，不能据此承诺无限期去重。

## 输入信封与阶段

```cpp
struct InputEnvelope final {
    PrincipalContext principal;              // 主体身份（宿主提供，已认证）
    std::string input_id;                    // 宿主提供的稳定输入标识 = 幂等键
    std::string content;                     // 输入正文
    std::vector<std::string> attachment_refs; // 工件引用（不复制内容）
    std::optional<std::string> reply_to;     // 关联另一次输入（如追问链）
    std::optional<TaskId> target_task;        // 宿主明确的任务引用
    std::optional<RouteIntent> requested_intent; // 明确新建/纠正/取消等意图
    std::optional<std::string> clarification_for; // 选定冻结候选时引用原输入
};
```

`InputStage` 是**闭集**：`Accepted` / `Routed` / `Answered` / `TaskSettled` /
`Rejected`。**收到输入不等于任务完成**——阶段之间没有隐式跳转，迁移都由
`advance()` 显式登记。`InputDisposition` 是调用方看到的结果：它带
`ControlIngressId`（Mira 内部的入口身份，与宿主提供的 `input_id` 各司其职）、
当前阶段、`duplicate` 标记、归属与可选的错误/澄清。澄清还带 `candidates`（有序
TaskId 列表），重复提交返回相同候选。该列表不是授权，后续引用仍须重新校验。
`principal_state` / `input_record` / `cancel_work` / 结果登记是受信宿主 owner 面；尤其
`input_record(input_id)` 没有主体过滤，不能直接暴露为远端按 id 查询接口。

**语义拒绝**（过期、越权、路由拒绝、投递失败）返回**成功的** `Result`，其
disposition 的阶段是 `Rejected` 并带 `error`；**操作失败**（未初始化、协调器关闭中）
直接返回 `Result` 的错误。

## 路由裁决

`RouteIntent` 是**闭集**：`ContinueCurrent` / `SupplementTask` / `NewTask` /
`ResumeTask` / `PauseTask` / `CancelTask` / `Clarify` / `Reject`。裁决是
**确定性函数**，输入是 `(PrincipalContext, InputEnvelope, PrincipalState)`。

宿主可以接一条**建议缝** `set_route_resolver()`（模型只能产出建议，见 DEC-068 R1）：

```cpp
using RouteResolver =
    std::function<std::optional<RouteSuggestion>(const InputEnvelope &,
                                                  const PrincipalState &)>;
```

仲裁优先级由 DEC-102 冻结：

1. `target_task` / `requested_intent`：宿主已确认的引用；明确 `NewTask` 不调用模型。
   其他可执行 intent 需要 task 或 reply 引用；取消直接走 Runtime 控制面。
2. `reply_to`：绑定原输入所属工作。未知引用或同时提供的 task/reply 相冲突时拒绝，
   不转入其他工作。
3. 无显式引用时才调用 resolver。建议目标必须属于主体，session 必须一致。跳过
   `PauseTask` 或 `CancelTask` 建议并继续普通路由回落。resolver 抛异常形成固定脱敏错误。
4. 无有效建议时，唯一活动任务 → ContinueCurrent；无活动任务 → NewTask；多个活动
   任务 → Clarify，并按注册顺序返回候选。

暂停和取消使用可信宿主独立操作填入的 `requested_intent` 以及已授权任务引用。
对话正文和 resolver 结果不生成控制动作。上述普通路由仍是兼容入口，实验宿主迁移到
Mira 的接纳回执后再创建 Task。见 [DEC-196](../decisions/DEC-196-agent-owned-decisions-and-social-participation.md)
与 [M37](../plans/m37-independent-agent-and-delegation.md)。

终态任务不会复活；延续/补充终态工作会创建 `resumed_from` 关联的新 Task，保留有界
旧约束并追加本次新要求。取消终态任务交给 Runtime 返回 NoOp；暂停终态任务拒绝。
命令结果只有 Applied/NoOp 视为成功，不能把拿到 CommandOutcome 当作成功。

回调运行在提交串行化边界内，必须有界、无阻塞、不重入写接口。模型建议不能覆盖
用户显式归属。澄清答案提供 clarification_for 和候选中的 target_task，协调层保留
原输入并追加答案，以原 input_id 投递；resolved_by 唯一认领答案，答案本身不再次入队。
宿主/主代理可把自然语言答案解析为候选引用；Mira 重新验证主体、窗口、候选及当前状态，
不据此声明模型语义准确率。两条归属记录之间崩溃时，重试可从认领修复答案回执，
不会自动补投原输入。

宿主可在初始化前通过 `set_new_task_session_provider` 为 `NewTask` 选择当前 Runtime 中
已打开的会话。回调只接收已通过输入准入的主体，遵循路由回调的有界、非重入约束。协调层
按当前会话状态、租户、用户、宿主 ID 和身份版本校验选择。返回空值时沿用原会话创建路径。
失效或归属不符的会话产生拒绝回执。调用方每次收到新的 Task ID。见
[DEC-262](../decisions/DEC-262-reopen-owned-conversation-sessions.md)。

## 权限校验（fail-closed）

路由裁决**必须**经主体能力校验后才提交：缺少
`CoordinatorConfig::required_capability`、grant 过期、或 `identity_version` 与
`CoordinatorConfig::required_identity_version` 不匹配时一律拒绝，**不默认放行**
（R9）。首阶段的校验**严格限定**在协调层自己创建的会话与任务上；既有显式 API 路径
（`open_session` / `submit_task`）**不受影响**。`PolicyEngine` 本身的生产接线是
独立决策。

## Loop 输入汇（`IUserInputSink`）

```cpp
class IUserInputSink {
  public:
    virtual ~IUserInputSink() = default;
    virtual Result<void> deliver(const InputEnvelope &envelope, TaskId task_id) = 0;
};
```

- `AgentLoopInputSink` 复用 `AgentLoop::enqueue_user_message` 的有界队列与
  `ResourceExhausted` 溢出语义。
- `ConversationLoopInputSink` 复用 `ConversationLoop::enqueue_user_message`——M28 为
  `ConversationLoop` **新增**的、与 `AgentLoop` 对称的有界入队通道（continuous 模式
  是长时持续交互的主形态，只支持 `AgentLoop` 不算交付统一输入口）。
- 输入先提交 Routed 耐久记录，再进入汇。成功只表示接收进队列，不表示已读或执行。
- 返回失败必须保证未接收该输入；直接投递失败登记 Rejected，失败纠正不发布到有效约束。
  汇不得抛异常；抛异常视为不确定接收，返回 DeliveryUncertain，写入耐久诊断并封闭
  该任务后续自动投递。宿主需核对、取消/新建工作，不可盲目换汇重试。
- 协调层为每个工作项持有一个**待投递队列**：任务还没有绑定 Loop 时，输入等待
  绑定；`register_sink()` 时补投，只移除成功前缀。失败项及整个后缀原序保留；
  新输入不能通过已绑定汇越过它们，需宿主显式再次 register 补投。
- sink 只可绑定注册表内的活动任务；关闭、未知任务或终态任务的迟到注册拒绝。
  队列上限默认每任务 256，任务关联输入上限默认 4096，满时显式拒绝。控制输入的
  耐久关联可用于后续 reply_to，不因 Hot 输入 ID 列表达到上限而丢失引用。

## 持久化、回补与恢复

初始化前调用 `set_recovery_stores(artifacts, checkpoints)` 开启恢复。两个 store 都必须
提供，同时要有 EventStore。未配置时保留原显式运行模式，进程内澄清可回收，跨重启
正文恢复明确不可用；只绑定一个 store 不会静默降级。内部验证见
[交互恢复测试](../../tests/m29/m29_restart_replay_test.cpp)。

正文和工作快照为 Sensitive、版本化 JSON Artifact，账本只保存引用、摘要与关联。
默认单个 Artifact 128 KiB、输入 ID/回复引用 256 字节、附件引用至多 64 个；恢复扫描
还受 InputLedgerOptions::max_events_scanned 和 RecoveryPolicy 限制。快照保存有界
来源闭包，任一来源正文缺失/擦除时不从摘要补造。接纳结果不确定时保留正文供重建；
已确认未接纳的参数/配额拒绝才立即清理。长期孤立产物清理及跨主体容量归 M31。

`initialize()` 枚举账本重建主体映射和必要上下文，旧工作标记 historical。上下文可用性
为 Available / MissingOrErased / Expired / Incompatible；这是上下文可用性，不能作为
动作许可。旧 Task 不注册为新 Runtime 的活动 Task，也不自动绑定汇。旧记录没有正文/
快照引用时明确不可恢复。当前活动状态仍由 Runtime 掌握。

投递状态独立于 InputStage：

| InputDeliveryState | 含义及恢复行为 |
| --- | --- |
| NotDispatched | 尚未调用汇；当前 Runtime 内可显式 resume_input 补投 |
| Dispatching | 调用汇之前已耐久记录；崩溃后不能判断是否入队，不自动重投 |
| Delivered | 汇已接收，尚不证明已读/已执行；不重投 |
| Uncertain | 异常或回执不确定；封闭进一步投递，交给宿主核对 |
| NotRequired | 控制输入或澄清答案，无第二次数据投递 |

`replay_inputs(principal, after_sequence, limit)` 是有界只读当前投影，按稳定接纳序号
翻页，默认页上限 64；返回 next_sequence/has_more/window_start/expired_gap。每页
重新校验权限与主体，只返回该主体记录，不调用 resolver、模型、Runtime 或汇。
它不是跨页事务快照，也不承诺超过输入窗口的历史回补。

`resume_input(principal, input_id)` 只显式恢复有正文的 Accepted 输入，或当前 Runtime
中 NotDispatched 的已路由输入。等待澄清时返回原候选；已投递/派发中/不确定/已结算
输入不重投。历史工作需要下述恢复许可，随后由新的用户输入关联新 Task。

`recover_work(principal, task, environment, context, verifier)` 对历史或当前已结算工作
执行 RecoveryPlanner → 新 Observe → 可选宿主 Verify。context 必须有 deadline，
取消探针应覆盖宿主停止/接管；环境必须是该工作的真实资源映射。宿主先停止旧生产者、
安全收敛在途控制。verifier 返回 true 是宿主对全部未决副作用及不明投递的核验声明，
模型文本不能直接授予它。没有核验时 report.ready_for_new_task=false，pin 保留。

恢复观察与验证使用任务流中的 RecoveryObservationRecorded / RecoveryVerificationResult，
各有 v1 schema 和 expected_through_event_sequence。CheckpointBuilder 在推进水位前
机械校验源前缀；验证还需引用当前观察及所有未决 ActionId。过期提案不能清掉后来出现的
不确定动作。TaskCheckpoint.recovery_verification_sequence 是接受见证；默认 0 兼容旧
JSON/digest，旧 reducer 保守忽略新事件。观察本身不会清除 pin。

成功许可绑定主体、上下文摘要、账本修订及源事件水位，默认 60 秒并单次消费，进程重启
不恢复该许可。续办重新验证来源、打开对应的新 session/task，resumed_from 关联旧工作；
同进程终态续办也不能绕过恢复门。动作仍受后续新观察、Runtime epoch 和资源 lease 约束。

`recovered_context_items(principal, task)` 只读有界缓存，提供不 pinned 的 P3
CheckpointSummary / UntrustedExternalData 候选。宿主将其与 MemoryAgentService 的候选
融合后交给原 ModelContextSupplier/Layer 0，不能把 checkpoint 粘到受保护的主 User/System
项。候选保留至多 16 个近期步骤、事实和动作，记录总数；默认 64 KiB，超额明确要求进一步
压缩。原目标及有界用户约束留在执行集，历史 checkpoint 可由 Layer 0 丢弃。

```cpp
coordinator.set_event_store(events, runtime_id);
coordinator.set_recovery_stores(artifacts, checkpoints); // initialize 前
const auto started = coordinator.initialize();
const auto page = coordinator.replay_inputs(principal, 0, 32);
const auto recovered = coordinator.recover_work(principal, old_task, environment, context, verifier);
// ready 后，新的 InputEnvelope.target_task=old_task 将创建关联的新 Task。
// Gateway supplier 合并 recovered_context_items 与既有记忆候选，不自行准入。
```

## 执行中插话

纠正从投递进入 Loop 队列后生效；Accepted/Routed 不表示本轮已经采用。需要立即停止
自主执行时，宿主使用确定性 cancel_work/Runtime 控制并等待安全收敛。
两类 Loop 无需 MemoryAgentService 也会检测新输入：轮边界 drain；请求派发、模型完成、
schema repair 完成及下一次 action/tool/答案准入前检查队列。旧完成被丢弃，按既有恢复
预算重建；设备循环先重新 Observe，预算耗尽显式失败，不发布旧答案或旧动作。

已经准入的单个 action/tool 沿既有取消/deadline/journal 收敛，无法追溯撤销。工具批次
中途插话时保留已执行结果，未开始项产生 `superseded_by_user_input` 的失败结果，
`executed=false`，发 ToolSkipped；不算入执行计数。原生 call/result 配对完整保留。
设备动作完成后仍 Verify；若有插话，即便旧目标已满足也不能直接宣布新任务完成。

## 上下文归属

协调层为每个被路由到的工作项组织上下文：目标、**最新**用户约束、任务状态。
插话纠正只更新**目标任务**的后续上下文；不相关话题**不**污染其他任务的状态或
约束。`TaskSpec` 与 `TaskSnapshot` 追加了 `user_constraints` 字段（追加式，不改
`goal` 的既有语义）；协调层另有每任务的约束视图与 `context_block`。Layer 0 仍是
**请求装配期**的唯一准入转换，协调层只选择哪一份已提交快照，**不**新增第二套准入
路径。

## 事件面（`mira.interaction.*.v1`）

新增事件族是**闭集**，每个事件**自带版本标记**（`EventEnvelope::schema_version`
是死字段，不得依赖）：

| 事件类型 | schema 名 | 载荷要点 |
| --- | --- | --- |
| `InputAccepted` | `mira.interaction.input-accepted.v1` | `input_id`、`ingress_id`、`principal_ref`、接纳时间、窗口到期时间；可选 reply_to/target_task/requested_intent |
| `InputRouted` | `mira.interaction.input-routed.v1` | `input_id`、`ingress_id`、`intent`、`session_id`、`task_id`、`rationale`；可选 error_code/error（投递不确定诊断） |
| `InputClarified` | `mira.interaction.input-clarified.v1` | `input_id`、`ingress_id`、`clarification`、`candidates`、`rationale` |
| `InputRejected` | `mira.interaction.input-rejected.v1` | `input_id`、`ingress_id`、`reason_code`、`reason` |
| `InputAnswered` | `mira.interaction.input-answered.v1` | `input_id`、`ingress_id`、`session_id`、`task_id`、回复摘要 |
| `InputTaskSettled` | `mira.interaction.input-task-settled.v1` | `input_id`、`ingress_id`、`task_id`、终态及可选的 `settled_memory` 来源边界 |

`principal_ref` 只放**不可逆的内部标识**（`TenantId`/`UserId` 的 hex），**不得**
放外部账号信息或凭据。事件写在**主体级专用分区**，不混入 Session/Task 流，因此
会话对话投影与 checkpoint 投影不受影响。

### Runtime 任务完成证据

宿主调用 `record_verified_task_completion(principal, task_id)` 后，协调层在当前授权下读取
Runtime 快照，校验会话的租户与用户归属及无错误的 `Completed` 终态，再向任务会话写入
`mira.task.verified-completion.v1`。相同任务重复调用返回原事件序号，返回成功代表事件库
已确认进程崩溃后可恢复。`record_settlement` 仍报告输入台账阶段，二者各有调用入口。
见[目标兑现](durable-memory-host.md#按任务完成证据兑现一次性目标)。

周期派发器调用 `publish_verified_task_completion_if_ready` 时，协调层额外校验派发会话，
检查本轮取消与截止时间。任务没有合格的 live 完成终态时返回 `false`，持久写入确认后
返回 `true`。与输入准入竞争时，发布返回可重试的 `ResourceExhausted`。
见[周期核对](durable-memory-host.md#自动核对完成证据)。

### 持久任务准入回执

宿主按已授权任务路径提交 `TaskSpec` 时，可附带 `admission_operation`。Runtime 返回
已生效的 `SubmitTask` 命令后，协调层会核对命令、任务、会话与当前主体，再登记已受理的
原会话、任务和时间。相同的操作与任务可以重放。已有操作绑定其他任务时返回冲突。

```cpp
auto saved = coordinator.record_task_admission(principal, operation_id, task_submission, context);
// 重开协调层后可查同一个稳定操作 ID。
auto admitted = coordinator.lookup_task_admission(principal, operation_id, context);
```

每个归属与操作的记录存于独立事件分区，并要求 `ProcessCrash` 持久性。两个调用复核
当前主体授权及截止时间，协调层繁忙时返回可重试错误。记录入口读取已就绪的命令结果。
查询可在原 Runtime 丢失后继续使用，尚无证据时返回空值。见
[DEC-153](../decisions/DEC-153-durable-task-admission-receipts.md)。

#### 发布前持久化准入

宿主完成现有准入判定后，可为本次任务生成一个持久记录器，交给 Runtime 的三参数提交
入口。Runtime 在发布候选任务和返回生效结果前确认回执。记录器绑定当前主体、会话、
操作 ID 和绝对截止时间，执行时复核归属及授权时效。

```cpp
auto recorder = coordinator.make_task_admission_recorder(principal, session_id, operation_id, context);
if (!recorder)
    return recorder.error();
spec.admission_operation = operation_id;
return runtime.submit_task(session_id, std::move(spec), std::move(recorder).value());
```

记录器持有事件库引用，由 Runtime 命令生命周期回收，适用于有界本地持久存储。宿主在
生成和提交前复核取消，并消费命令结果。已经持久确认的任务在发布前丢失进程时仍可用
`lookup_task_admission` 对账。回执描述已接纳任务，执行与兑现仍由各自流程负责。
见 [DEC-154](../decisions/DEC-154-durable-before-live-task-admission.md)。

### 持久任务完成证据

对需要跨进程兑现的任务，宿主可同时绑定完成记录器，并随同原准入记录器提交。

```cpp
auto admission = coordinator.make_task_admission_recorder(principal, session_id, operation_id,
                                                          context);
if (!admission)
    return admission.error();
auto completion = coordinator.make_task_completion_recorder(principal, session_id, operation_id);
if (!completion)
    return completion.error();
spec.admission_operation = operation_id;
return runtime.submit_task(session_id, std::move(spec), std::move(admission).value(),
                           std::move(completion).value());
```

已有执行者通过 `complete_task(id, {TaskState::Completed, {}})` 提交已验证结果。Runtime
先等待本地事件库确认 `ProcessCrash`，再发布成功终态。遇到写入失败或回执不明，宿主
可重试同一任务的完成命令，Runtime 保留原验证时间和因果序号。该记录权限在绑定时检查，
执行时校验原主体、会话、操作和完成结果，派发扫描的截止时间只约束原准入。目标兑现仍
检查当时的结算权限。已确认的证据由派发器读取，即使原 Runtime 未发布终态就退出。
见 [DEC-155](../decisions/DEC-155-durable-before-live-task-completion.md)。

准入和完成记录器的绑定独立于输入串行锁。事件库及其 Runtime ID 在 `initialize()` 前配置。
输入路由或 Record 恢复正在推进时，派发仍可绑定持久记录器并检查当前授权和取消上下文。
见 [DEC-248](../decisions/DEC-248-bind-task-recorders-outside-input-serialization.md)。

## 错误域

`Error::domain == "mira.interaction"`，`domain_code` 是稳定枚举
`InteractionDomainCode`（`InputInvalid`、`InputExpired`、`LedgerUnavailable`、
`LedgerFull`、`PermissionDenied`、`NoSessionAvailable`、`RuntimeCommandFailed`、
`RuntimeCommandTimeout`、`RouteRejected`、`SinkUnavailable`、`ExecutorRejected`、
`NotInitialized`、`InputConflict`、`DeliveryUncertain`、`RecoveryUnavailable`、
`RecoveryRequired`、`RecoveryStale`；新增值依次追加至 17）。

## Executor 与生命周期

协调层**不新建 Executor**：它复用宿主注入的 `kairo::Executor&`（与
`WorkflowRuntime` 的注入做法一致），上下文准备经 `submit_auto()` 提交为普通有限
任务，只捕获待装配工作项的值。结果在有界等待内成功才提交；超时不会迟写注册表，
退役 future 默认最多 16 个，满时拒绝。外部 owner 调用 `close()` 消费所有有限任务并
检查迟到错误，再关闭 Executor。旧 `shutdown()` 与析构保留尽力清理；需要错误回执的
宿主使用 `close()`。接纳队列满、提交被拒、投递失败、超时与关闭中都有明确的结算路径。

```cpp
InteractionCoordinator coordinator(config, runtime, executor);
coordinator.set_event_store(events, runtime_id);
coordinator.set_environment_provider([] { return environment; });
coordinator.set_route_resolver(resolver);
const auto started = coordinator.initialize();      // 绑定并重建耐久台账
const auto disposition = coordinator.submit_input(envelope);
// 启动 Loop 后 register_sink(task, sink)，退出时先停止输入生产者与 Loop。
const auto closed = coordinator.close();            // 消费 finite futures，检查错误
```

## 验证边界

M29 的本地验收与剩余 CI/平台条件见[里程碑计划](../plans/m29-interaction-coordinator-concurrency-and-recovery.md)。
本接口不承诺跨崩溃 exactly-once 消费，也不重放外部动作。Artifact 长期保留/擦除、跨主体
容量与遗忘归 M31；长期记忆自动生命周期归 M30；真实模型语义质量和真实设备验证单独取证。

<a id="m30-memory-lifecycle"></a>

## M30：显式启用记忆生命周期

宿主先创建共享 MemoryAgentService，然后在 initialize 前调用
`set_memory_service(service)`；初始化会重建服务删除屏障。服务、存储和 Executor
的 owner 仍为宿主。既有宿主不调用此方法即可保持原行为。

```cpp
// 规范接口示例；memory/events/runtime/executor 均由宿主持有。
auto service = std::make_shared<MemoryAgentService>(executor, memory, events, runtime_id);
auto configured = coordinator.set_memory_service(service); // 检查 Result
// set_event_store / environment provider 后 initialize；检查 Result。
gateway.set_context_supplier(service->context_supplier());
// 使用原生 ConversationLoopInputSink 或 AgentLoopInputSink 注册。
// 自动接线启用时不要再叠加 service->input_sink，避免双重 revision 更新。
```

已有恢复 P3 或 Working Context 的宿主应在现有 supplier 中合并候选及各自失效探针，
不能直接覆盖原来的供给回调。自动生命周期接线不接管宿主的其他投影 owner。

每次成功路由仅自动白名单 User + 当前 Session；Application scope 仍由可信宿主
显式选择。全部待投递输入被 Loop 队列接纳后，协调层才 acknowledge 对应 revision
并提交 Recall；Loop 的内容生效点仍为轮边界 drain。候选在召回完成后通过 Gateway
的 supplier 进入 Layer 0，第一轮可在无候选时执行。排队/拒绝/不确定投递期间候选
入口封闭；重新入队和主代理记忆工具不会绕过这个门。

`memory_status(principal, task)` 验证当前 grant、tenant/user、identity_version，返回
`MemoryLifecycleStatus{suspended, terminal, job, error}`。job 为最新的
MemoryAgentHandle，必须消费 `job.result`；提交成功不代表召回或写入完成。后续输入
会替换进程内最新回执，已持有的 shared_future 仍可消费；既有记忆作业事件也保留。
重复输入不重新派发。未配置/未知/未授权工作统一拒绝，不透露另一主体是否有作业。
回执发布前通过 service.result 再验证修订与删除/撤销状态；被擦除或外部 reap 的旧
作业不会从本 API 重新发放 future，而是返回当前错误。已持有的 future 是调用方
自己的捕获值，不能作为新的上下文准入凭据。记忆面的错误沿用 mira.memory_agent
错误域，不把已成功的输入路由标为 RouteRejected。

首次 record_settlement 自动 retire，再提出一次 Session scope Record；不伪造
TaskFactVerified，也不把普通聊天提及当作事实。Preference 审批仍由已有管线处理，
重复结算不重复触发。若旧作业取消尚未收尾、容量/Executor 拒绝或服务异常，错误
保留在 status 或 future 中，已成功投递的输入及已结算记录继续生效。

宿主可以在当前工作的 Record 报告 `more_pending` 或遇到可恢复错误时续跑。提供原
Task、Session 和任务世代，以及当前身份、期限和可选的合作式取消探针。

```cpp
auto continued = coordinator.continue_settled_memory(principal, operation);
if (continued) {
    // 在宿主管理的作业中消费 continued.value().result。
}
```

在途批次返回同一作业句柄，沿用该批次的期限和取消探针。已有可用的完整结果时复用
原句柄。续跑沿原 Session scope 和已保存的 Record 水位与快照。输入仍未对账、归属
不符、工作撤销或擦除封闭时返回错误。
启用恢复存储和持久 Record 后，协调层和记忆服务共享事件库时，已对账且由 Runtime
确认完成或失败的原世代工作会在结算台账留下恢复依据。重开后的宿主在原输入台账期限内
可用同一入口恢复已知工作。入口复核主体、身份版本、Session、原任务世代、工作资产和
擦除屏障，建立仅用于 Record 的退役绑定。结算事件之后的来源留在本次快照之外。
见 [DEC-211](../decisions/DEC-211-settled-memory-record-continuation.md) 和
[DEC-213](../decisions/DEC-213-recover-settled-record-from-input-ledger.md)。

`record_settlement` 先将原输入入口、终态、任务世代与工作资产引用写入会话，再写入输入
台账。进程在两次写入之间退出时，下一次 `initialize()` 会根据原事件序号补齐仍有效的
结算回执。若同一任务关联多个输入，协调层补齐证据指定的原入口。后续 Record 的当前
授权与擦除检查见 [DEC-218](../decisions/DEC-218-repair-settled-memory-ledger-after-crash.md)。

启用持久 Record 的协调层创建任务时会绑定 Runtime 终态记录器。输入对账完成后，
`complete_task` 先确认证据持久，再发布 `Completed` 或 `Failed`。进程在宿主调用
`record_settlement` 前退出时，重开可按该证据续跑。进程内的宿主结算复用这条证据与
事件水位，并触发首次批次。宿主提前调用结算时收到可重试错误，待 Runtime 发布终态后
可提交同一请求。参见 [DEC-219](../decisions/DEC-219-record-memory-source-before-runtime-settlement.md)。

`SettledMemoryRecovery::advance()` 也会分页检查该主体在进程内的任务。Runtime 已发布终态且
证据持久后，推进器可在当前授权下补齐原入口回执，再由同一轮或后续轮接纳首次 Record。
宿主随后调用 `record_settlement` 时复用已存在的回执。见
[DEC-220](../decisions/DEC-220-project-runtime-memory-settlement-during-recovery.md)。

重开后的宿主可使用 `pending_settled_memory(principal, after, limit, operation)` 发现
仍需处理的持久结算。查询使用带期限的控制上下文。每轮从 `after = 0` 开始，使用
`next_sequence` 翻页，直到 `has_more` 为假。`limit` 限制本页检查的候选数，因此
遇到已完成、在途或受擦除屏障约束的工作时，空页仍可能有后页。

```cpp
auto page = coordinator.pending_settled_memory(principal, after, limit, scan_context);
if (page) {
    for (const auto& candidate : page.value().entries) {
        if (candidate.committed_through) {
            auto work = scan_context;
            work.operation = mira::OperationId::generate();
            work.task = candidate.task;
            work.session = candidate.session;
            work.task_epoch = candidate.task_epoch;
            auto resumed = coordinator.continue_settled_memory(principal, work);
            // 检查 resumed，并在宿主的作业所有者中消费句柄的 future。
        } else {
            // 处理 candidate.committed_through.error()。
        }
    }
}
```

本入口只读取结算与进度。提交时仍复核工作资产、当前授权和擦除屏障。见
[DEC-214](../decisions/DEC-214-discover-pending-settled-records.md)。

宿主可为每个主体及身份版本创建一个 `SettledMemoryRecovery`，在既有 Executor
调度中驱动发现和续跑。批量上限同时限制本推进器持有的在途作业数与一次发现的检查量。
每次调用传入当前授权以及带期限的扫描上下文。

```cpp
#include <mira/settled_memory_recovery.hpp>

mira::SettledMemoryRecovery recovery(coordinator, principal, batch_limit);
// 在宿主已有的调度周期中提交，并由外部 owner 消费本次 future。
auto tick = executor.submit_auto([&] { return recovery.advance(principal, scan_context); });
auto report = tick.get();
```

报告给出本次发放的 `submissions` 句柄、`in_flight`、已收取的 `outcomes` 及可选
`scan_error`。宿主也可通过发放时的句柄查阅待审批候选。推进只收取已就绪的作业结果。
扫描的取消和期限结束本次接纳，已接纳的作业继续使用记忆服务的期限与关闭路径。
停止推进后，再关闭协调层和记忆服务。见
[DEC-215](../decisions/DEC-215-host-settled-memory-recovery-advance.md)。

前台正在持有协调层提交锁时，`advance` 返回可重试的 `Unavailable`。本次扫描保留游标和
在途句柄，宿主继续使用下一周期推进。周期推进器在 `status()` 中记录该错误，观察回调仅
在协调锁释放后收到推进报告。见 [DEC-217](../decisions/DEC-217-settled-recovery-coordinator-contention.md)。

需要独立周期的宿主可在已启动的 Executor 上创建 `SettledMemoryRecoveryPoller`。
进程重启后先重开同一事件库、资产库和记忆库，并初始化记忆服务与协调层，再启动周期，
使首次扫描读到结算台账与擦除屏障。调用 `start` 时传入由宿主认证的稳定主体。
每次回调通过身份提供器取得当前授权。提供器返回空值时暂停本轮，授权恢复后继续。
可选的观察回调收到正常推进报告，包括发放作业的句柄。两种回调均须有界返回，并避免
等待同一 Executor 池中的其他任务。

```cpp
auto started = mira::SettledMemoryRecoveryPoller::start(
    executor, coordinator, principal, current_principal, observe_recovery);
if (!started)
    return started.error();
recovery_poller = std::move(started).value();  // 宿主成员，关闭时调用 close()
```

`status()` 提供调度状态、提交和已结束批次数、跳过的重叠回调、授权暂停和失败。
Executor 的派发失败单独计数。`close(timeout)` 停止新的周期回调并等待正在访问
宿主依赖的回调退出。超时后保持依赖存活，继续调用 `close`，再关闭协调层和
记忆服务。见 [DEC-216](../decisions/DEC-216-periodic-settled-memory-recovery.md) 与
[进程强制终止验证](../plans/m30-memory-acceptance.md#history-settled-memory-process-crash)。

cancel_work 先向 Runtime 提交取消，再撤销记忆绑定；close 封闭 owner 探针并撤销
本协调层绑定。直接 Runtime 接管也会通过任务 epoch 使请求候选失效，但宿主仍须
同步 revoke/revise 以关闭全部后台写入权限。关闭顺序：停止前台生产者 → coordinator
close → service close → Runtime shutdown → 关闭存储及外部 Executor。不要在自动
接线期间自行修改同一绑定的 revision；冲突会明确报告 stale acknowledgement。

## 单轮入口的归档策略

`CoordinatorConfig::archive_settled_turns` 默认关闭，保留显式恢复历史工作的能力。仅专用的单轮收件服务启用，示例见受管入口（`b94b27f:docs/api/managed-conversation.md#轮次归档`）。归档后 `principal_state` 不再返回该任务，旧任务 ID 不再用于显式路由。输入账本和交付回执仍各自遵循原有保留策略。

# 受管文本收发

> 状态：Active
> 更新日期：2026-12-21
> 依据：[DEC-282](../decisions/DEC-282-managed-text-message-delivery.md)、[DEC-283](../decisions/DEC-283-shared-conversation-egress.md)、[DEC-284](../decisions/DEC-284-managed-conversation-owns-commitment-dispatch.md)、[DEC-286](../decisions/DEC-286-managed-dialog-turn.md)、[DEC-287](../decisions/DEC-287-managed-conversation-open.md)、[DEC-290](../decisions/DEC-290-unified-agent-host.md)、[DEC-293](../decisions/DEC-293-unified-tool-access.md)

常驻文本宿主链接 `Mira::memory_host`，在非 worker 线程调用 `ManagedConversation::open(config, channel)`。
配置包含已初始化的 kairo Executor、现有私有目录、稳定 Agent ID、同租户认证路由 `routes`、环境和模型 Provider 工厂，可附带报告者、时区、人格和工具。每个主体登记一个可回送的地址。空集、重复主体、跨租户配置在启动前被拒绝。每个私有目录由一个 Agent 独占。

宿主向同一个 `receive(message, context)` 交付所有普通输入。消息只携带主体、稳定消息 ID、渠道、回复地址和正文。窗口和历史视图由宿主管理。Mira 按主体恢复内部连续性，为每轮创建 Task，独立管理承诺执行与恢复。宿主升级时将 `.route = route` 改为 `.routes = {route}` 并移除 `.session`。原终端目录中的 `session-<tenant>-<user>` 文件由 Mira 继续使用，标识损坏时报告错误。禁止手动替换该文件或将私有回送地址改绑给其他人。

所有路由共用一个入站 Gateway、Runtime、Coordinator、事件库、记忆、社交存储、索引和目标库。工厂创建一个入站 Provider 和每条路由一个独立到期 Provider，均须返回相同 Profile ID。退出时 `close()` 停止各路由调度，回收默认服务，随后由外部 owner 回收 Executor 和适配器。低层 `start(services, channel)` 供预装配测试与嵌入使用，只处理入站轮次。

每次调用传入已认证主体、稳定消息 ID、渠道、非敏感的绑定地址与文本。宿主实现 `authorize` 和
`send`。两个回调接收同一类 `ConversationRoute`，只包含主体、渠道和地址。`authorize` 是可跨
线程调用的有界实时权限检查。`send` 在 kairo worker 上运行，须在实际
派发前用当前授权与 `OperationContext` 核对目的地，并按渠道可证实的结果返回 `Delivered`、
`NotSent` 或 `Uncertain`。回复文本视图仅在调用期间有效。需要渠道幂等键时使用 `delivery_id`。

从非 worker 宿主线程调用 `receive`，同一 Agent 与事件库只运行一个受管入口。入口同一时间接纳一轮，
竞争调用得到 `ResourceExhausted`，可在外部重投同一消息。模型和渠道执行使用协作取消，并受调用者
期限和 Mira 的 90 秒轮次上限约束。关闭时先停止收件，再从非 worker 线程调用 `close()`。关闭等待在途收件及内部调度退出并返回诊断，
重复关闭读回相同结果。最后按 Runtime、Coordinator 与 Executor 的所有权契约清理资源。

| 结果 | 含义 |
| --- | --- |
| `Delivered` | 渠道确认派发且 Mira 保存了回执。实际含义由渠道定义 |
| `NotSent` | Mira 可确认未调用发送，或适配器确认了未派发 |
| `NotSent` 且 `needs_reconciliation` | 只有收件保留记录。用 `delivery_id` 核对 Input Ledger 的准入和结算 |
| `Uncertain` | 渠道无法确认结果，或已有发送栅栏但尚无耐久回执。按 `delivery_id` 对账 |
| `ExecutionUncertain` | 当前发送回执未落盘，错误携带发送 ID。可重投以读取持久状态 |

同一 Agent、主体与渠道内，消息 ID 必须稳定且唯一。已有保留记录的重投先核对当前授权和原地址，
再核对正文。新记录按原始字节比较，同一 ID 改动正文（包括空白）返回 `AlreadyExists`，请为新消息生成独立 ID。旧版 `receive-reserved.v1` 不含正文校验值，只能核对授权与地址。重投通过后返回 `duplicate`，只读回执且不会重新建任务、调用模型或派发。`receive` 返回错误时，带有
`operation_id` 的错误使用同一发送标识。重启后使用同一 Agent ID 和事件库。

## 轮次归档

`open` 使用专用协调器。单轮新任务交付给循环、Runtime 确认终态、输入账本完成结算且无待交付内容后，协调器释放该轮的路由名额。重启时同样跳过已归档的单输入任务。下一轮接纳时回收完成写回且没有剩余页或待审批项的记忆绑定。重投仍查原回执，历史与记忆仍按原作用域检索。账本、未结算工作和待审批项仍有资源上限。

## 入站轮次记忆

`open` 默认装配 MemoryAgentService。使用 `start` 的部署可在启动前将服务绑定到 Coordinator。受管入口等待本轮 Recall，按当前任务和记忆版本
供给模型，并在任务结算前登记模型实际使用的记录。受管入口占用
专用 Gateway 的上下文供给器和使用回执槽位。模型调用与记忆写入通过 kairo 推进。

结算提交的 Record 作业在发送后最多等待 10 秒，并受轮次剩余期限约束。当前发送结果由 `delivery`
报告。`memory_error` 单独报告写回失败、超时或剩余页。重复消息查询保存的发送状态，记忆补跑通过
既有结算恢复路径完成。未配置记忆服务时可运行纯文本轮次。

在 `ManagedConversationServices` 中绑定 `history_index` 后，Mira 从可信会话事件推进索引，保留近期
连续性并检索相关旧片段。`social` 绑定社交目录、记忆库、报告者和时区。Mira 根据当前会话主体装配
社交查询和选择工具，核对原始发言来源，在轮次有效且模型产出终答时提交所选偏好和关系。
`diagnostics` 提供本轮可安全展示的索引、社交和承诺诊断。重复投递只读取持久的投递状态。

## 上下文与连续性

`open` 根据已注册模型的 `max_context_tokens` 选择历史候选。Gateway 对每次请求核算当前输入、
工具、系统提示、输出预留和安全余量。路由按当次生成校验模型上限，账本按任务累计消耗。
对话和到期外发每次最多申请 1024 个输出 token，模型支持的上限更低时按该上限申请。

首轮单条纯文本优先整条发送。当本地上下文准入报告必需内容超窗时，受管入口按 UTF-8 边界
分段。每次阅读只处理前面的滚动笔记和下一段原文，沿用授权检查，不提供工具。Mira 记录
`ConversationInputRead` 事件，包含原文摘要、字节范围、请求 ID 和笔记摘要。所有分段成功后，
重新提交带笔记、可见历史候选和常规工具的对话请求。笔记是有损的模型输出，不能用作用户原话
或授权。引文核验仍回到 `UserMessageInjected` 原始事件。`ConversationLoop` 的有限和连续模式均自动处理首轮单条排队文本。

首次分段前，Mira 按原文长度和窗口一次计算阅读请求数与输出额度，长文可能产生多次计费。
有限模式按任务累计，连续模式保留逐请求额度和有限阅读页数。两者都受截止时间约束。重试不会刷新额度。取消、记账失败、分段输出不完整、预算用尽或最终请求仍然
超窗时返回失败诊断，不用部分笔记交付答复。远端拒绝请求不会触发本地分段。

索引只负责定位。选中带截断标记的历史用户消息时，Mira 按会话、序号、事件 ID 和角色回查来源，
在候选预算内恢复原文。换用小窗口时，过长原文保留带截断标记的首尾片段。原文不可用时保留已有标记。检索键、队列、事件单页、网络传输和
结构化字段各有资源边界。删除、撤权和不同主体的私聊隔离优先于连续性。

## 承诺记录与到期外发

`open` 按主体启动承诺服务，Mira 每次启动为到期派发创建新的执行会话，保证中断恢复能区分两代执行。普通轮次按当前主体召回待履行承诺，并装配单次和周期承诺工具。工具调用先选择候选，Mira 在任务完成且渠道确认发送后，用持久的终答凭据核验引文再写入目标库。收件和到期调度共用一个独占目标库。关闭先停止全部调度，再关闭目标库。移除宿主传入的 `ManagedCommitmentBinding`。

回复回执与承诺写入是两次持久操作。进程若在收到发送确认后、写入承诺前中断，重投可查发送回执。
承诺写入恢复仍有待接入。

Mira 核验目标任务、会话主体和任务世代，评估承诺，并通过同一个 `send` 回调输出。`ConversationReply.kind`
区分 `Reply` 和 `FollowUp`。`FollowUp` 依据当前 Goal 操作 ID、Agent ID 和主体去重，并绑定第一次
选定的渠道与地址。确认送达后记录 `CommitmentDelivered` 履约证据。发送结果不确定时使用发送 ID
对账。`receive` 仍同步返回轮次回执，到期工作独立推进。

## 运行 CLI 参考宿主

使用与[命令行记忆宿主](durable-memory-host.md#运行命令行记忆宿主)相同的模型环境变量。
普通聊天自动生成消息 ID。`--message-ids` 从每行读取消息 ID、制表符和正文。
两种格式都启动到期检查，单条输入失败后仍可继续收件，关闭时以非零状态报告失败。进程保持运行时，即使 stdin
没有新消息，也能把已接纳承诺的结果送到 stdout。普通回复使用纯文本行，到期承诺输出含
`operation`、`session`、`task` 和 `message` 的 JSON 行。除数据目录外只接受 `--message-ids`，无需专用派发模式。

```bash
printf 'msg-1\t你好\n' | build/debug/mira_memory_chat PRIVATE_DATA_DIRECTORY --message-ids
```

向同一数据目录和入口再次提交 `msg-1` 可查收件状态。对于已交付消息，CLI 不再写入 stdout。

## 嵌入式收件（M40-04o1、M40-04o4）

在同一串行入口中选择已授权历史，再调用 `resolve_turn`。回执查询传 `std::nullopt`，提交时传本次正文和规范化的请求选项。读取器借用历史中的原值，底层字符串在调用期间必须有效。查询到回执或完成接纳前保持历史选择和写入顺序稳定。

```cpp
using Conversation = mira::ManagedConversation;
const auto result = Conversation::resolve_turn(message.id, retry, history.size(),
    [&] (std::size_t i) {
        const auto &item = history[i];
        return Conversation::RetainedInput{item.id,
            {item.text, item.authorization, item.generation, item.replaces}};
    });
if (!result) return reject(result.error());
if (result.value()) return reply(history[*result.value()].receipt);
if (!retry) return missing_receipt();
// 只有新提交且历史中没有该 ID 时继续接纳。
```

无消息 ID 的旧记录不参与匹配。同 ID 改动任一请求字段返回 `AlreadyExists`。重复记录返回 `DataLoss`，读取异常返回 `Unavailable`，均须停止派发。去重范围限于当前授权历史保留的记录。

需要即时回执与异步预览的宿主，在串行入口核对授权和原消息回执后，仅对新消息调用 `admit_turn`。三个回调须有界。`stage` 将许可交给可取消的 kairo worker，保存句柄和 future 后返回，不能同步等待许可。以下示例中 `owner` 在关停时取消任务并消费 future，`owner.stage` 在提交被拒时返回 `false`。

```cpp
using Conversation = mira::ManagedConversation;
return Conversation::admit_turn(
    [&] (Conversation::TurnPermit permit) {
        return owner.stage([permit = std::move(permit), turn] (kairo::StopToken stop) {
            if (permit(turn->context(stop))) turn->execute();
        });
    },
    [&] { return store.save_input_and_receipt(message); }, // Conversation::TurnPersistence
    [&] { channel.publish_pending_and_ack(message); });
```

`Accepted` 表示存储满足部署承诺，关闭持久化时只保证进程内有效。仅在确认未写入时返回 `NotWritten`。写入结果未知时返回 `Uncertain`。写入异常、结果未知或回执发布异常均返回 `ExecutionUncertain`，保留消息供对账。上述失败均不会放行。仅提交失败或确认未写入时允许回滚新记录。

回执发布后才允许调用 `execute_turn`。接纳成功只表示已发布回执，客户端可能尚未收到，任务也可能取消。许可仅能领取一次，取消或过期后其副本同样失效。宿主负责结算取消、失败及成功的任务。重投查询原消息状态，禁止直接重新执行。

每个输入对应一个根任务时，回执可直接保留根任务 ID。重投仍按已授权范围与消息 ID 查询，保留已有回执的标识。kairo 返回 `RequestedBeforeStart` 时，任务函数不会运行。宿主须在串行入口取消已接纳的根任务，结算仍保留的回执并消费 future。已回滚的接纳不能再结算。已启动的任务通过停止令牌协作退出。服务关闭时先停止接纳并通知所有驱动退出，等待结算后再关闭工作流学习存储与工具连接。

启用持久化的渠道应在终态保存后才对外确认结果。保存时历史查询仍可读取在途记录。若工具已运行且结果保存失败或持久性未知，须保留原消息回执并告知用户核实实际影响。已接纳的消息不能因交付失败再次调度。此规则也适用于进程退出后的恢复。

## 已接纳的嵌入任务（M40-04f）

在宿主已经完成输入接纳、任务分配和渠道去重时，可在该任务的 kairo worker 上调用 `ManagedConversation::execute_turn`。执行不提交第二个会话任务，不开启新的持久服务。`receive` 仍是完整收发入口，两者共用单轮绑定校验与执行。任务、会话和 epoch 必须与 `OperationContext` 一致。事件会话可指向稳定的产品日志。每轮独立传入工具视图、观察供应、复用身份和历史转换。返回后由宿主核对平台回执并完成投递。

```cpp
// local 和 shared 至少提供一个已准入的目录。没有扩展时传入空的 BuiltinToolRegistry。
auto view = mira::ManagedConversation::project_tools(local, shared, capabilities, grant);
if (!view) return view.error();
mira::ManagedTurnExecution turn{spec, config, events, runtime, journal, std::move(view).value()};
turn.supply = observe;
turn.settled_history = authorized_turns; // std::span<const mira::SettledConversationTurn>
turn.memory = bound_memory; // const mira::MemoryAgentService *，已绑定当前任务并完成召回
turn.social.emplace(directory, paired_memory_store, "local");
turn.social_principal = verified_principal;
turn.record_memory_use = save_authorized_user_receipt;
turn.diagnostic_sink = record_private_diagnostic;
return mira::ManagedConversation::execute_turn(gateway, std::move(turn), message, context);
```

投影拒绝覆盖受管工具名、目录冲突和缺失授权。部署者在 `grant` 内按已认证的会话检查披露与实参。不得从模型输入构造授权或复用上一轮捕获的桌面状态。
共享执行会话可以服务多份产品历史。工具输出引用及其保留配额应绑定本轮已授权的历史。宿主从可信路由取得范围，模型提供的引用只在该范围内查找。


`settled_history` 只借用本次调用有效的已授权产品历史。宿主按日志序号升序提供已经结算的用户消息和可选回复，失败轮次的回复为 `std::nullopt`。Mira 在裁剪前按完整问答检查敏感标记，用内置词法检索选择相关轮次。对过长的历史提问和回复，分别检查重叠的 UTF-8 片段。覆盖更多查询词的片段优先，平分时保留原有首尾摘要。每轮只索引一组问答，不重放原始工具结果。无命中时仅考虑紧邻的合法轮次。模型窗口和 `ModelGateway::context_admission()` 限定候选，Gateway 按实际请求做最终准入。片段的裁剪不会更改用户本次输入或产品原文。

若选中的历史轮次失败或回复为空，Mira 会提示模型在重试前先核实外部动作的结果。提示计入上下文预算，不参与检索排序。新消息仍可能触发工具调用。原消息重投应由宿主返回既有回执。

`SettledConversationTurn` 的 `recorded_at` 是产品记录时间，`settlement_event` 引用整轮 `ConversationSettled`。两者独立可缺省，分别用零时间和空 ID 表示。Mira 按上下文时间策略在问答开头标注一次近似时间，用日志会话和结算 ID 派生稳定的召回条目标识。同一次调用中非空结算 ID 必须唯一，否则在调用模型前返回错误。

嵌入宿主可在 `MiraRuntime::initialize` 传入 `PrincipalContext`，从 `session_snapshot` 核对绑定。工具经验供应器需要显式绑定到获准的主体。`execute_turn` 不会从操作上下文推断用户。执行会话、产品历史和消息标识各有生命周期，都不能替代认证。

`ManagedTurnExecution::tool_experience` 可按已授权的结算 ID 返回 `ConversationToolExperience`。每轮只查排名最高且带来源的一条已选问答。相同索引文本保留最新来源。供应器应在当前 worker 同步有界地核对原任务和历史，证据不足时返回 `std::nullopt`。Mira 仅在次数为正且剩余预算充足时附加执行次数与 Loop 状态。该状态不证明外部效果或交付。

`memory` 借用到本轮返回，缺省为空。调用方在执行前绑定获准的主体与作用域，完成召回，在任务结束时按原有生命周期收回绑定。执行中仅读取快照，保留版本、撤权探针和 Gateway 上已配置的记忆使用回执接收器。分段阅读不附加记忆或问答。可选候选额度优先保留已召回记忆，再从已选历史末尾向前保留完整问答。

传入记忆服务或非空历史时，Mira 在独占的 Gateway 上使用空闲的上下文供应槽，已有供应器时返回 `InvalidState` 并保留原绑定。选择只供当前任务的内置对话请求使用，退出即清空。持久 `receive` 使用 Mira 自己的记忆与会话索引，不需要宿主传入快照。召回的历史只供参考，不恢复旧任务或授权。

`social` 与 `social_principal` 同时提供。Mira 按轮次创建工具视图，宿主注册表不会持有本轮的保留或召回回调。回答成功且选择保留时，必须能从 `events` 按 `event_session`、运行实例、任务和代次唯一核对当轮 `UserMessageInjected` 原文。历史只提供问答时不支持依据早轮代词保留关系。证据失败只报告诊断，不重发模型请求。

提供 `social` 或 `record_memory_use` 时必须配置非阻塞、无异常的 `diagnostic_sink`，并保持 Gateway 的使用回执槽空闲。Gateway 最多缓存 `config.max_turns` 份回执，超额报告诊断。模型返回后在当前 worker 上按获准记录引用拆分回执，社交记录写回配对存储，其余交由 `record_memory_use` 核对保存。未提供这两项时可沿用已有 Gateway 接收器。诊断只供受信的本地处理，不能向公共日志复制标识符。

本地独占档案可以在停止读写后调用 `binding.erase_local_profile(verified_principal)` 永久清除并禁用发言者和关系环境。仅适用于租户与宿主标识由该档案独占的情形。配对目录每次打开后先执行 `binding.recover_local_erasure(verified_principal)`。失败时阻止访问，返回 `true` 时不再绑定社交工具。此操作不清除产品日志或 User 偏好。

### 嵌入宿主的工具提示与预算

`execute_turn` 完成注册后同步调用 `ManagedTurnExecution::prepare_presentation`。例如，宿主可遍历 `view.tools` 估算已装配工具的开销，按模型窗口收紧 `view.max_output_tokens`，将剩余预算用于 `view.history`，并在 `view.goal` 中追加平台能力说明。视图仅在回调中有效。返回错误、提高输出上限或将其设为零都会拒绝启动模型。注册表按轮隔离，后续授权检查与按请求发现仍生效。提示只描述能力，具体调用必须以当次模型请求实际提供的工具为准。

### 嵌入式跟进

`open_follow_ups` 只启动到期调度，使用独立私有目录、稳定主体和渠道。调度路由的主体需要任务接纳权限（默认 `mira.interaction.input`）。这项权限限于该路由，不要求桌面或外部工具权限。每条路由创建一个独立模型实例。这个 owner 拒绝 `receive`，不打开普通会话、记忆库或社交目录。宿主先停止嵌入轮次，再关闭 owner，最后关闭共享 Executor。

```cpp
std::shared_ptr<const mira::PendingFollowUp> pending;
turn.follow_up.emplace(*owner, route, pending);
auto reply = mira::ManagedConversation::execute_turn(gateway, std::move(turn), text, op);
// 仅当任务成功且产品历史已保存完整问答后，在 worker 上确认。
if (pending && saved) {
    auto outcome = owner->confirm_follow_up(*pending, persisted_turn, op.task);
    // 失败需提示运营方核对，不能重新执行原轮次。
}
```

`persisted_turn` 来自已交付的产品轮次，包含正序号、输入、原回答、落盘时间和 `settlement_event`。`ConversationLoopResult` 的两个事件 ID 仅供关联，`settlement_receipt` 仍要求持久写入。待确认对象只保留本轮选择、标识和摘要。确认时复核当前路由、任务、事件和问答，按落盘时间计算到期时间。重复确认返回同一结果。未确认对象随进程消失，产品保存与目标入库之间中断需要对账。已入库承诺由既有调度器恢复。

# 唯一宿主服务：ManagedConversation

> 状态：Active · 版本：1.0.0 开发契约 · 更新日期：2026-12-21 · 负责人：Mira Maintainers
>
> 工作项：[M44-05](../plans/m44-public-contract-and-retirement.md)、[M46-04](../plans/m46-conversation-capability.md) · 依据：[DEC-301](../decisions/DEC-301-conversation-cutover.md)、[DEC-307](../decisions/DEC-307-asset-convergence.md)

**正式入口阻塞。** 按 [DEC-321](../decisions/DEC-321-real-service-dependencies.md)，保留 `open + receive`，撤销临时线路的验收认定。下文记录 `0cb17c0` 尚在构建的行为，不是后续接线要求。清除后、真实依赖就绪前 `open` 将返回 `UnsupportedCapability`，当前版本尚未实施该变更。

[公开实现](../../src/host/host_service.cpp)支持 `open`、`receive`、`inspect`、`progress` 和 `close`。
已受理的输入保留在私有目录中。`Infer` 允许提交模型处理。**模型写出“好”，不会有人收到。** 只有显式调用宿主提供的通信工具才会尝试发送，接收方由调用指定，不限于来信方。
普通正文只结束本件处理，不保存为待发草稿。普通对外轮次已共用一条跨端点的交往时间线。尚未接入完整角色协作、业务任务派发或六类记忆的整理和评分。

只使用隔离的新测试目录，不迁移旧数据，不回退到旧循环。其余[公开声明](../../include/mira/managed_conversation.hpp)是目标契约，不是可用能力。

## 宿主交给 Mira 什么

链接 `Mira::memory_host`。外部所有者初始化 Kairo 后，将 `ServiceConfig` 交给 `ManagedConversation::open`；成功结果类型为 `std::unique_ptr<ManagedConversation>`。不能自行构造、传入另一套运行时或另开到期派发器。

| 配置 | 职责与限制 |
| --- | --- |
| `executor`、`data_directory`、`agent_id` | 借用已初始化的执行器，指定独占私有目录与稳定的 Mira 身份。不是对话窗口或联系人身份 |
| `routes`、`channel` | `HostRoute` 绑定认证来源、渠道和目的地。适配器按当前权限核对 `HostAccess`，凭据不进消息。不能用显示名、消息内容或原件引用证明身份 |
| `environment`、`create_model` | 交付 `IEnvironment` 与返回 `IModelProvider` 的工厂。可用 `make_chat_provider` 绑定配置和传输，不向宿主开放路由器或可写存储 |
| `execute_command` | 受信平台能力。当前工作具备命令能力时，Mira 自动提供 `exec`；不经过外部工具声明 |
| `snapshot_file`、`commit_file` | 受信平台按路径提供一致文本快照，可选提供原子条件提交。仅配提交而未配快照时，开库前返回 `InvalidArgument` |
| `tools` | 可选。宿主定义当前环境的工具；本批只接通[文本交付](#答复交接与查证)。[只收件示例](../../examples/memory_chat.cpp)不配置工具或发送回调 |
| `memory_bytes`、`pending_inputs`、`changed` | 文件字节预算、待处理输入容量和可选变化通知。通知仅提醒重新查询，不表示受理或送达；不得阻塞回调 |

### 当前启动条件

- 指定已存在的私有目录、非空部署 ID、至少一条路由、渠道授权回调、环境、模型工厂和两个正数预算。授权回调可能由调用线程与后台 worker 并发调用，须快速返回；停止回调也必须有界。当前不发出 `changed` 通知。
- `open` 在开库和恢复前核对整批 `HostTool` 名称。占用 `exec/read/write/edit/grep`、内部控制名或供应商托管名，以及批内重名或[别名碰撞](model-agent-loop.md#原生工具目录)，均返回 `AlreadyExists`。仅声明名称和参数而没有受信 `prepare_delivery` 的工具返回 `UnsupportedCapability`。名称或说明为空、参数 schema 无效、配置工具但缺少 `channel.send` 或 `channel.lookup` 时返回 `InvalidArgument`。只核对旧交付可单独提供 `lookup`。
- 从空目录开始；仅重开本切片的 `11.0` 收件库，拒绝升级旧库。恢复未交接工作或核对未决尝试时，`open` 返回前就可能调用授权回调、模型工厂、平台操作和渠道回调。应先备好依赖，工厂须有界，模型和平台须响应取消及期限。
- `open` 在 Kairo 存储 worker 上独占打开 `intake.db`，核对部署，逐件校验保留的原件及其与已记答复经历的对应关系。同库并行启动、部署身份不符或原件绑定损坏均拒绝启动。库内含原文、显式发送的目标、正文及用量记录，宿主须保护整个目录。
- `memory_bytes` 限制当前收件库及其配套文件的字节占用，必须留出事务空间。`pending_inputs` 限制已受理但未结清的输入数，不限制事件或历史条数。达到待处理上限后拒绝新件；重投、查证仍可用，降低上限也不会删除已收原件。见[名额释放规则](#答复必记与收件名额)。

## 收件与核对

`receive(InboundMessage, HostWait)` 是唯一消息入口。`InputReference` 携带路由和来源内稳定的输入 ID；消息另含正文和可选原件引用。更正使用新 ID，可引用旧件。宿主不能指定会话、任务模式、历史或如何记忆。等待使用单调时钟期限和可选停止信号，停止等待不等于取消已受理工作。

来源、渠道、目的地、输入 ID 均为 1–256 字节的 UTF-8 字符串，不含 NUL；引用也遵守此限制。正文为 1–65536 字节的 UTF-8。路由必须已配置，收件和查证按 `Receive`、`Inspect` 分别核权，未授权不透露是否已有记录。

| `IntakeReceipt.state` | 宿主如何处理 |
| --- | --- |
| `Accepted` | 原件和受理事实已耐久关联。同一部署、来源、渠道与 ID 的相同重投复用受理依据 `acceptance`。不代表承诺、答复、送达或记忆完成 |
| `Rejected` | 此次确定未新增受理。检查 `reason`；同号改文、改地址或改引用不能覆盖原件。只有确定未收且原因解除才按原 ID 重试 |
| `WriteUncertain` | 可能已写。用 `inspect` 按原件核对，不能换号重发。查询失败也不证明未收 |

`Unknown` 是未指定值，不是第四种业务结论，不能当成功。详见[收件 §2–3](../design/host-intake.md)。

写入队列接单后若停止等待，原写入仍会结清；同一实例的 `inspect` 排在它之后。查证核对的是路由与 ID，不比较这次尝试的正文。若提交结果本身不明，服务暂停写入和查证；关闭并以原目录、原部署重开后再查。不要用新 ID 绕过核对。

## 授权、进度与重开

`HostAccess::Infer` 允许为当前来信启动推理，不能从 `Receive`、`Inspect` 或 `Send` 推导。**它不隔离历史**：某路由不能启动推理时，其已受理的来信仍可能出现在另一条路由启动的普通轮次中。授权回调应逐项放行，未知值拒绝。仅验证收件时务必拒绝 `Infer`、`CompareInputs`、`ExecuteCommand`、`ReadFile`、`CommitFile`、`ReconcileModel`、`Send` 和 `ReconcileDelivery`；不要用无条件返回真的回调。撤销许可不能撤回已交给模型的正文。

[内部工作](../../src/host/host_work.cpp)在启动和新件提交后按收件顺序推进。创建模型前及受信 Provider 取件时均核对当前路由和 `Infer`。除下述独立关系判断、更正裁决和工具反馈外只有一次推理，不续写、不切源。整件协作期限取 30 秒与配置 `deadlines.total` 的较小值，不是强制中断。阻塞期间仍可收件。

**普通轮次的交往上下文**。关系判断及按需裁决结束后，Mira 从收件库读取一次[跨端点快照](../decisions/DEC-320-external-order.md)，工具反馈轮复用，不要求宿主传历史。

- 当前 `Request` 只放一次，按原受理顺序排列，即使它是恢复处理的旧件。其他来信用 `Received` 标明来源，已确认送达的行动用 `Delivered` 标明实际目标和正文。未决、确定未发、普通模型正文和工具反馈不作为发言。
- 例如先收甲 A、再收乙 B，随后渠道取走 Mira 对 A 的发言，接着收甲 C。即使重开时才查证送达，查证后的次序也是 **A → B → 发言 → C**。查证前只见 A、B、C。重投或补记不增加位置。
- 时间线统一不代表每次传入全部历史。除当前件外，从最近的完整消息起取至多 64 条、合计 64 KiB（含标记和 JSON），遇到装不下的一条即停。原生请求和工具反馈优先占输入位置，再按模型配置及整笔请求的 token 预算取舍。保留的消息按时间正序排列，不拆开工具调用和结果。

`progress(route, acceptance, wait)` 要求 `Inspect`，且来源、渠道、目的地完全一致。当前每件对应一条 `WorkView`，工作号与受理号不同，代次为 1，`visible_result` 为空。`held_by_newer_input` 独立于阶段，表示同范围内仍有至少一件较新输入限制本件。查询和重复收件都不会驱动工作。若后台存储或工作读取失败，查询返回错误，须关闭并重开核对。原件已受理而首笔模型预留确定未写入时，Mira 重开后从原工作继续，无需再次 `receive`。

| 阶段 | 当前含义与重开行为 |
| --- | --- |
| `Idle` | 原件与工作已关联，尚未处理；重开继续 |
| `Paused` | 首笔未交给模型，例如更晚输入暂缓、缺少授权、工厂不可用或适配器拒收；重开先查暂缓，再按当前配置判断 |
| `Cancelled` | Mira 接受了撤回且旧工作从未交接。不再调度该工作；同号重投仍返回原受理号 |
| `Reasoning` | 实际操作号、尝试号、来源摘要和预留已写入，尚无持久结果；不证明模型已经收到 |
| `Observing` | 已准备只读快照，包括修改前的预检。中断后重开显示 `Failed`，不重读、不列为未决效果 |
| `Acting` | 命令、文件提交或答复的操作号和摘要已持久准备，不证明已经执行；答复的 `delivery` 为 `Unknown` |
| `Completed` | 本件处理结束。`delivery` 为空表示没有渠道交接；只有 `delivery=Delivered` 才表示已确认送达。是否已记见 `reply_memory`。两者都不是业务任务完成凭证 |
| `Failed` | `delivery=NotSent` 表示确定未发答复。无交付记录时可能是交接后证实未写出，或收到匹配响应但没有可用结果，例如只有思考、文本被截断、平台或反馈请求未获接手；不重试，不能据此推断命令或写入未执行 |
| `Recovering` | 交接结果不明，包括重开时仍在 `Reasoning` 或 `Acting` 的操作；保留原号，不自动重发；模型尝试和答复分别按独立许可只读核对，未决答复显示 `delivery=Uncertain` |

例如，Chat Completions 返回 `finish_reason: length`，即使工具参数恰好完整，Mira 也不执行该调用。可解码的截断响应结为 `Failed`；若参数残缺导致响应无法解码，已交给模型的尝试仍待核对（`Recovering`）。两者重开都不自动重发。

### 两条输入先后到达时

同一部署内，Mira 按认证来源和渠道确定候选范围。目的地改变、没有 `refers_to` 也可能是更正。引用不能让不同来源或不同渠道暂缓旧件；当前没有可信跨渠道关联。重投、同号冲突和收件名额已满导致的拒收均不算新件。

- **新件先到**：写入前先阻止旧请求交接。确定未写则解除这次限制，提交不明则停下核对。成功受理后，在限制解除前，旧件的模型请求、平台操作和渠道答复都不能再取件。重开不会清除限制。
- **适配器先取件**：不撤回已交出的正文或平台请求，新件阻止旧件的下一笔交接。原操作可继续结算或核对未决证据。即使原工作已结束，暂缓标志仍只描述尚未解除的限制。原路由的 `Inspect` 可见此标志，但不能据此取得另一目的地的受理号、路由或正文。

内置 `make_chat_provider` 已支持受管取件。自定义适配器须重编并[显式实现接手方法](model-agent-loop.md#受管模型交接)，只实现 `infer` 会拒收。权限回调须同步给出当前决定；不保证外部权限系统与 Mira 原子更新。

**一次交接与费用是两件事。** 仅首笔交接前撤权可进入 `Paused`。Provider 已接手的尝试即使确认未写出，也不再重发。
自定义 Provider 仅在传输已结束且能确认本次未写出时，才可在 `last_trace()` 返回本次 `request_id` 及
`confirmed_unwritten=true`。空记录、其他尝试的记录、与写入或响应证据冲突的记录和异常均不构成证明。
本次 `TransportTrace` 布局变化，适配器须重新编译。原件只在私有库记录本次预留、响应报告的用量和质量，
当前无报价，预估金额和实际金额均未知。`Completed` 或关闭时无未决操作不表示费用已结清。

### 输入关系判断

甲先说“导出报表”，又说“别做了”。识别为撤回只说明甲的意图。Mira 可以接受、拒绝或要求澄清。问“几点了”这样的无关消息不需要作业务决定，也不能解除其他消息留下的限制。

- **授权与范围**：在 `Infer` 之外另授 `HostAccess::CompareInputs`，才可将相同来源、渠道和目的地的旧原文交给配置的模型作关系判断和更正裁决。取件、采纳时复核两项许可。无比较许可或无候选时本件照常走普通推理，不解除限制。不同目的地虽能暂缓，但不互作比较候选。此限制不划分普通交往上下文。最近至多八件，旧正文合计最多 64 KiB，放不下即停，不截断，不放行窗口外的旧件。
- **关系判断**：有候选才比较，提供本件正文、按临时序号标记的旧文和引用提示。`unrelated` 解除本件对相应旧件的限制；`unclear` 保持暂缓并提示澄清。全部无关时直接走普通推理，不附分类结果，平台工具仍按原权限可用。
- **决策**：仅 `continue`（补充）、`change`（调整）、`withdraw`（撤回）进入同一笔额外决策请求。只给本件及这些位置的旧文、分类、能否在交接前停止的标志，不给工作号。逐项处理如下：

| Mira 的选择 | 对该旧件的影响 |
| --- | --- |
| `decline` | 仅解除本件施加的限制，不覆盖其他更正、撤权或接管 |
| `clarify` | 保持限制，是否发问由普通轮次决定 |
| `accept` 撤回 | 从未交接的原件转 `Cancelled`；其余保留原操作和限制，不回滚、不重做 |
| `accept` 补充或调整 | 保持旧方案暂缓，不在此创建替代任务或修改长期承诺 |

- **输出与费用**：比较和决策各要求完整响应中只有一条助手正文（允许另有思考），为至多 1024 字节的 JSON 对象，恰好覆盖该轮的全部临时序号。缺项、额外键、重复、混合拒答、超时或撤权不从普通答复猜测决定。比较和按需决策各一笔，均不调用工具。随后进入普通轮次，可照常使用工具，也可不发言。比较和裁决不附交往快照；普通轮次有相关项时另附相应处理结果，旧原文仍按统一时序和预算选入。各轮共享同一来源、截止时间与累计预算，逐笔预留，不重试。
- **恢复**：比较与决策的结果在准备普通推理时和旧件取消同事务提交；此前有新件挡住本件则不部分提交。此后即使普通推理取件失败或回执不明也不回滚裁决。已交接未决的操作保留原号。全部限制解除后，工作读取者重新核权并考虑此前仅因新件被挡且未交接的工作；普通拒权不反复尝试。终态与 `held_by_newer_input` 独立；取消后不会因重开或后来的输入复活。取消提交后释放该旧件的 `pending_inputs` 名额。

见 [DEC-312](../decisions/DEC-312-input-relations.md)、[DEC-313](../decisions/DEC-313-input-decisions.md)、[公开入口用例](../../tests/m46/m46_public_relations_test.cpp)和[强退核对](../../tests/m46/work_crash_test.py)。脚本响应只验证处理规则，不能证明实际模型判断正确。

### 答复交接与查证

按 [DEC-319](../decisions/DEC-319-environment-tools.md)，`Send` 表示渠道当前可用，不会生成工具、列出联系人或指示模型回复。宿主决定模型看到的名称、说明和参数。`HostTool` 已移除未接线的 `resource/generation/invoke`，宿主须重编。下面的名称和参数只属于这个示例，`desk` 是宿主已配置的 `HostRoute`：

```cpp
config.tools.push_back({
    "notify_desk", "Notify the desk. Call last.",
    JsonSchema{parse_json(R"({"type":"object","properties":{"note":{"type":"string"}},
                              "required":["note"],"additionalProperties":false})").value()},
    [desk] (const JsonValue &args) -> Result<OutboundMessage> {
        return OutboundMessage{desk, *args.find("note")->as_string()};
    }});
```

Mira 按 schema 校验模型参数后，调用宿主的 `prepare_delivery`。它只做有界、同步、无副作用的转换，不能自行发送。目标也可以根据工具参数解析，见[测试宿主](../../tests/m46/m46_public_delivery_test.cpp)。结果中的 `target` 必须是 `routes` 内可发送的实际端点，目标无效不回落到来信人；`text` 是唯一交付正文（UTF-8、无 NUL、1–65536 字节）。重开查证和补记不需要原工具。第三方工具的自主验证和 Mira 自建工具尚未接通。

助手附带的文字、思考、关系判断和工具结果均不会自动转发。当前每件只有一个末笔交付位置：发送须是工具批的最后一项，否则执行前拒绝整批。成功选定发送后本轮结束，不再请求模型起草答复。

1. **准备**：Mira 封存上一笔操作证据，持久保存实际目标、正文、工具提案操作号和绑定摘要，才调用 `send(route, offer, context)`。不把 `receive` 的回执当作答复，`progress` 不另给正文。`WorkView.delivery` 为空表示未准备渠道交接。
2. **接手**：适配器准备好承担该次发送时，在回调内同步调用一次 `offer.take()`。Mira 核对目标端点的 `Send` 可用性、期限、关闭和更新输入，不重查先前命令或文件权限。`take()` 与来信受理共用写者，先同步持久记录交接顺序，再交出正文。写入失败不给正文，返回空指针必须停止。成功时 `DeliveryRequest` 的 `text`、`binding` 只在回调内可用，渠道须将不透明摘要和 `context.operation` 一起留作查证依据。不得提前取件后排队等待再次决定。回调须响应协作取消与截止时间，不保留借用对象。
3. **回执**：未取件确定未发。取件后只有 `DeliveryReceipt{context.operation, request->binding, state}` 的原号和摘要都匹配，且 `state` 为 `Delivered` 或 `NotSent` 才能结算。接手后更正或关闭不抹去已知结果。无可靠证据时返回 `Uncertain`；仅写入本地缓冲区不能证明已送达。异常、错号、错摘要或丢失回执均不能授权重发。
4. **重开**：每次启动对每笔未决答复，只有独立的 `ReconcileDelivery` 许可才调用一次 `lookup(route, operation, wait)`，不提供正文或期望摘要。`route` 取自持久保存的发送目标，不从来信或当前列表位置推断。仅查已存证据，返回原回执，不能调用发送。查证前后核权，协作期限 30 秒。无证据、失权、超时、中断则仍未决。没有取件序号时，即使收到肯定回执也不认定已送达。进程在取件前中断仍可能长期未决；换输入 ID 不是查证方式。

以上只保证 Mira 对同一发送操作不重复交接，不证明真实渠道恰好送达一次，也不对不同输入号做业务去重。见 [DEC-318](../decisions/DEC-318-explicit-send.md)、[交接用例](../../tests/m46/m46_public_delivery_test.cpp)和[进程中断测试](../../tests/m46/work_crash_test.py)。

### 答复必记与收件名额

`WorkView` 已扩展，宿主须重编。`progress` 在原路由的 `Inspect` 许可下分别报告渠道结果 `delivery` 和本地经历 `reply_memory`，不返回正文。两者不能互相替代：

| `ReplyMemoryState` | 含义 |
| --- | --- |
| `None` | 没有已确认送达的答复。未发言、未决和确定未发均不记为已送达经历 |
| `Pending` | 已确认送达，经历尚未写成。`reply_memory_error` 为空时没有本次启动内已知的写入错误；明确回滚后为 `Unavailable` 或字节预算不足时的 `ResourceExhausted`。不要重发 |
| `Recorded` | 按原操作记成一条关联实际目标与发送正文的经历。不是已评分、可检索、已登记承诺或已完成业务任务的证明 |

同步回执和重开查证所得的匹配送达结果先独立提交。随后 Mira 在另一笔事务里同时写经历和完成标记。写入明确回滚后不循环重试；排除故障后以原目录重开，Mira 无需新输入就会续办一次。对这笔已确认答复只做本地补记，不再查单、推理、调用平台或发送。提交结果不明则停写，重开核对；已记凭据损坏时拒绝启动，不猜测应补写。

`pending_inputs` 只限制未结工作。未发言结案、答复记成、确定未发、失败或取消后释放名额；中断丢失的只读快照在重开时按失败结算。暂缓、未决交接和待记仍占名额。只有答复待记时，`close` 的 `pending_work` 仍计这件，`pending_effects` 不再列这笔渠道操作。释放名额不删除原件或防重依据，也不回收文件字节。

见 [DEC-315](../decisions/DEC-315-reply-experience.md)、[单名额用例](../../tests/m46/m46_public_delivery_test.cpp)和[中断补记测试](../../tests/m46/work_crash_test.py)。

### 平台命令交接

`ServiceConfig` 和 `HostAccess` 已变化，宿主须重编。提供 `execute_command`，当前路由有 `HostAccess::ExecuteCommand`，且模型支持函数工具并有槽位时，`exec` 即可使用。不要求文件工具或先读，不另设选择开关。未提供适配器时 Core 不自行启动进程。授权涵盖该路由的命令使用及将输出反馈给本次模型；不等于 `Infer`、渠道交付或桌面操作许可。

```cpp
config.execute_command = [&] (const mira::HostRoute &route, mira::CommandOffer &offer,
                             const mira::OperationContext &ctx) -> mira::Result<mira::CommandExit> {
    // platform 是宿主的受信适配器；准备就绪才接手。
    if (platform.ready(route, ctx)) {
        if (const auto *request = offer.take())
            return platform.execute(route, request->command, request->cwd, ctx);
    }
    mira::Error refused;
    refused.code = mira::ErrorCode::Cancelled;
    return refused;
};
```

- 只允许回调线程同步取件一次。空指针表示未交出，不得执行。回调返回后不得持有请求、视图或 `offer`。平台按实际资源核权、遵守取消和截止，进程管理与阻塞 I/O 受 Kairo 管理，不能脱离服务运行。当前受限验证要求隔离未接通的社会与桌面效果，不能把任意宿主 shell 当成已验证的适配器。
- 以 `CommandExit{ctx.operation, exit_code, output, truncated}` 报告退出。输出限 8192 字节 UTF-8，截断由平台标记。非零退出码也反馈给模型。**退出不等于任务完成。** 取件后回执丢失、异常、操作号不匹配或输出不合法，均保留原号未决；没有命令查单，不会改查模型或自动重做。
- 每件至多一次命令。工具与反馈预算见下文。平台取件时再核命令权限，反馈取件时再核命令和推理权限。每次交接前，上一笔结算与新操作准备在同一次提交中完成。操作证据只保存命令与目录的组合摘要、输出摘要、截断标志和退出码，不保存参数或输出正文。原件和显式发送的正文本身仍可能含敏感内容。
- 权限变化、同范围新件或关闭可以阻止下一次交接，不能撤回已交出的命令。准备后崩溃，即使平台实际未取件也可能长期未决。重投相同输入不会重做；换输入 ID 不是查证方式。见[公开工作测试](../../tests/m46/m46_public_work_test.cpp)和[进程重开测试](../../tests/m46/work_crash_test.py)。

### 文件快照与条件提交

宿主提供两个平台操作，Mira 负责工具目录、分页、观察范围、替换和反馈。无需在 `tools` 注册文件工具，`exec` 仍可直接改文件。以下 `platform` 代表受信适配器，不是 Core 的文件系统实现：

```cpp
config.snapshot_file = [&] (const mira::HostRoute &route, mira::SnapshotOffer &offer,
                            const mira::OperationContext &ctx) -> mira::Result<mira::SnapshotReceipt> {
    if (const auto *request = offer.take())
        return platform.snapshot(route, request->path, ctx);
    mira::Error refused;
    refused.code = mira::ErrorCode::Cancelled;
    return refused;
};
config.commit_file = [&] (const mira::HostRoute &route, mira::FileCommitOffer &offer,
                          const mira::OperationContext &ctx) -> mira::Result<mira::FileCommitReceipt> {
    if (const auto *request = offer.take())
        return platform.compare_and_commit(route, request->path, request->expected,
                                           request->content, ctx);
    mira::Error refused;
    refused.code = mira::ErrorCode::Cancelled;
    return refused;
};
```

- **权限和寿命**：与命令一样，回调只能同步取件一次，不能保留请求或视图，平台须按实际资源核权、响应取消和截止，阻塞操作由 Kairo 管理。快照需 `ReadFile`，提交同时需 `ReadFile` 和 `CommitFile`。每笔模型反馈取件重验 `Infer`、同一模型源以及本件已用过的所有平台许可。
- **快照**：`SnapshotReceipt{ctx.operation, file}` 的 `file` 为空仅表示已确认不存在。读失败返回错误，不能冒充可新建。`TextSnapshot` 为至多 1 MiB 的一致 UTF-8 文本，`FileRevision` 的对象和版本标识各 1–256 字节。不同内容不能复用同一对象版本，包括经命令或其他进程改动的情况。
- **观察**：`read` 按 UTF-8 字节边界取页，每页至多 8192 字节。只有在后续模型请求中确认的原生读取结果才算已读，同批 `read` 不能立即为 `write` 提供依据。`grep` 只做单文件字面检索，不计入已读。局部 `edit` 需要已读唯一匹配范围，`all=true` 或覆盖已有文件的 `write` 需要同一版本完整无缺口的读取。预检和编辑本身不扩大观察范围。模型工具参数另受 256 KiB 上限约束。
- **提交**：预检与提交单独取件。平台须原子比较对象和版本，`expected` 为空时仅限仍不存在才新建。`FileCommitReceipt{ctx.operation, revision}` 成功时返回新版本；空版本仅表示确认未写的冲突，可向模型反馈。取件后异常、错号或版本无效按未决处理，不重写。无法保证原子性就只提供快照。证据只记操作关联、状态和摘要，不存路径、对象名或正文；这不保护原件、工具反馈或发送正文中的敏感内容。
- **受限规模**：模型支持函数工具时，快照提供 `read/grep`，可提交则再提供 `edit/write`。至少三个槽位时支持发现与加载。不足三个槽位时保留可用的 `exec`；无命令且有两个槽位时可提供只读两项。剩余槽位按宿主配置顺序装入环境工具。每件工具调用预算为有文件工具时八次，否则有命令时一次、无命令时零次；提供通信工具时另加一次。没有文件工具且工具数超出可分页的模型槽位时，另留两次发现与加载。发现与加载计入总数，命令仍至多一次。普通推理上限为工具预算加一，关系判断与裁决另计。见[文件用例](../../tests/m46/m46_public_files_test.cpp)和[中断重开](../../tests/m46/work_crash_test.py)。

### 未决模型尝试怎么核对

`HostAccess::ReconcileModel` 仅允许查原尝试，不授予 `Infer`；反过来也一样。例如只允许收件、查看进度和补证的路由可写：

```cpp
config.channel.authorized = [route] (const mira::HostRoute &current, mira::HostAccess access) {
    using mira::HostAccess;
    return current == route && (access == HostAccess::Receive || access == HostAccess::Inspect ||
                                access == HostAccess::ReconcileModel);
};
```

- 每次重开，Mira 对每个未决尝试最多核对一次。创建 Provider 前及查询前分别核权。只向与原配置摘要一致的 Provider 传递原请求号和带原操作号的执行上下文，不再提交正文。重投、`progress`、新消息与关闭均不触发额外查询。
- [Provider](../../include/mira/provider.hpp) 须重编。可选 `lookup_attempt` 默认返回 `Unknown`；内置 Chat Provider 不发查单请求。无此能力、换配置（包括更换 profile ID）、未授权、超时、关闭中断、异常、查无结果或凭据矛盾时仍为 `Recovering`。关闭报告仍列出原操作号；不能靠查询渠道或重复推理取证。
- 仅当操作号、请求号、配置摘要全部匹配，才采纳确定未发 `Unsent` 或已获终局响应 `Responded`。原轮次已结束，两者均只更新该笔证据，工作为 `Failed`（原轮次已结束），不从查证结果生成行动，不再核对该笔。查询不返回答案、模型思考或可执行动作，不能用于查询费用。见[适配示例](model-agent-loop.md#模型尝试查证)。

## 同一服务的其他操作

`close` 先封口并请求协作取消，回收模型、平台和渠道工作后排空写者。有在途调用、回调内请求关闭或等待中断时可返回 `Draining`，由外部所有者保留依赖并再次调用 `close`，直到 `Closed` 或 `ClosedWithPendingEffects`。后者列出未决模型、命令、文件提交或答复操作号，不是再次调用的许可。两种关闭结果中的 `pending_work` 均表示已知受理但未结清的输入数，不代表写入不明的输入一定未收。不要在回调内销毁服务。

`control` 明确拒绝，`history`、`inspect_control` 和 `define_workflow` 返回 `UnsupportedCapability`。

**后续目标契约**：主动交付将与答复共用 `HostChannel.send`，本切片未接通主动交付。

| 操作 | 边界 |
| --- | --- |
| `inspect`、`progress`、`history` | 按原件核对受理、按受理依据看工作与可见结果、按游标只读查历史。受理依据不是工作 ID 或操作 ID。查询不派发、不续期记忆 |
| `control`、`inspect_control` | 以独立请求 ID 取消指定工作、接管或释放资源，按原请求核对。携带相应工作或资源和代次，不能以旧释放解除新接管。`Draining` 不表示已收回控制。自然语言请求仍走 `receive` |
| `define_workflow` | 仅提交带版本的人工流程定义，返回 `WorkflowId`。不在宿主启动流程、不选择执行器 |
| `close` | 关闭本实例，不撤销承诺。`Draining` 时保留依赖和回收责任，继续核对同一次关闭，不并行重开。`Closed` 表示本地已回收；`ClosedWithPendingEffects` 另列尚未查清的操作。两者都不等于全部业务成功 |

只有所有借用方退出后，外部非 worker 所有者才能执行 `shutdown(true)` 并核对结果。关闭出错或超时不能作为回收完成的依据。详见[生命周期 §3–4](../design/runtime-lifecycle.md)。

## 终端接线示例

启用 `MIRA_BUILD_EXAMPLES` 和 `MIRA_WITH_MBEDTLS` 构建 [`mira_memory_chat`](../../examples/memory_chat.cpp)。指定已存在的私有目录与稳定的非空 `MIRA_MEMORY_AGENT_ID`（32 位十六进制），使用 `mira_memory_chat PRIVATE_DATA_DIRECTORY [--message-ids]`。示例预算为 64 MiB、16 个待处理输入。`stderr` 打印 `accepted: <受理号>`，关闭后打印 `pending inputs: <数量>`；`stdout` 不输出答复。见[强杀重开测试](../../tests/contract/host_entry_test.py)。

示例展示两种输入格式而非两个入口：普通行生成 ID，`--message-ids` 使用 `ID<TAB>正文` 以便按原件核对。重投时应选带 ID 的格式，并保持 ID、正文不变；普通行无法跨进程复用生成的 ID。本示例只授权 `Receive` 与 `Inspect`，无需模型凭据，配置模型也不会触发推理。

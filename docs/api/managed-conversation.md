# 唯一宿主服务：ManagedConversation

> 状态：Active · 版本：1.0.0 开发契约 · 更新日期：2026-12-21 · 负责人：Mira Maintainers
>
> 工作项：[M44-05](../plans/m44-public-contract-and-retirement.md)、[M46-04](../plans/m46-conversation-capability.md) · 依据：[DEC-301](../decisions/DEC-301-conversation-cutover.md)、[DEC-307](../decisions/DEC-307-asset-convergence.md)

**M46-04 开放持久收件、受限推理和平台命令交接。** [公开实现](../../src/host/host_service.cpp)支持 `open`、`receive`、`inspect`、`progress` 和 `close`。
已受理的输入保留在私有目录中。只有明确授权模型处理的路由才可生成私有草稿；**不发送答复、不创建业务任务、不整理记忆**。
只使用隔离的新测试目录，不迁移旧数据，不回退到旧循环。其余[公开声明](../../include/mira/managed_conversation.hpp)是目标契约，不是可用能力。

## 宿主交给 Mira 什么

链接 `Mira::memory_host`。外部所有者初始化 Kairo 后，将 `ServiceConfig` 交给 `ManagedConversation::open`；成功结果类型为 `std::unique_ptr<ManagedConversation>`。不能自行构造、传入另一套运行时或另开到期派发器。

| 配置 | 职责与限制 |
| --- | --- |
| `executor`、`data_directory`、`agent_id` | 借用已初始化的执行器，指定独占私有目录与稳定的 Mira 身份。不是对话窗口或联系人身份 |
| `routes`、`channel` | `HostRoute` 绑定认证来源、渠道和目的地。适配器按当前权限核对 `HostAccess`，凭据不进消息。不能用显示名、消息内容或原件引用证明身份 |
| `environment`、`create_model` | 交付 `IEnvironment` 与返回 `IModelProvider` 的工厂。可用 `make_chat_provider` 绑定配置和传输，不向宿主开放路由器或可写存储 |
| `execute_command` | 受信平台能力。当前工作具备命令能力时，Mira 自动提供 `exec`；不经过外部工具声明 |
| `tools` | 受限版只接受 `.tools = {}`，见[示例](../../examples/memory_chat.cpp)。非空清单会拒绝启动，不会静默忽略 |
| `memory_bytes`、`pending_inputs`、`changed` | 文件字节预算、待处理输入容量和可选变化通知。通知仅提醒重新查询，不表示受理或送达；不得阻塞回调 |

### 当前启动条件

- 指定已存在的私有目录、非空部署 ID、至少一条路由、完整渠道回调、环境、模型工厂和两个正数预算。授权回调可能由调用线程与后台 worker 并发调用，须快速返回；停止回调也必须有界。当前不发出 `changed` 通知。
- `open` 在开库和恢复前核对整批 `HostTool` 名称。占用 `exec/read/write/edit/grep`、内部控制名或供应商托管名，以及批内重名或[别名碰撞](model-agent-loop.md#原生工具目录)，均返回 `AlreadyExists`。其他非空清单返回 `UnsupportedCapability`。五项名称为 Mira 保留，并不表示工具已开放。
- 从空目录开始；仅重开本切片的 `5.0` 收件库，拒绝升级旧库。恢复未交接工作或核对未决尝试时，`open` 返回前就可能调用授权回调、模型工厂和平台操作。应先备好依赖，工厂须有界，模型和平台须响应取消及期限。
- `open` 在 Kairo 存储 worker 上独占打开 `intake.db`，核对部署并逐件校验未结原件。同库并行启动、部署身份不符或原件绑定损坏均拒绝启动。库内含原文、私有草稿和用量记录，宿主须保护整个目录。
- `memory_bytes` 限制当前收件库及其配套文件的字节占用，必须留出事务空间。`pending_inputs` 限制未分类输入数，不限制事件或历史条数。达到待处理上限后拒绝新件；重投、查证仍可用，降低上限也不会删除已收原件。当前不会自动释放这些名额。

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

`HostAccess::Infer` 表示允许将这条路由的正文交给配置的模型，不能从 `Receive`、`Inspect` 或 `Send` 推导。授权回调应逐项放行，未知值拒绝。仅验证收件时务必拒绝 `Infer`、`ExecuteCommand` 和 `ReconcileModel`；不要用无条件返回真的回调。撤销许可不能撤回已交给模型的正文。

[内部工作](../../src/host/host_work.cpp)在启动和新件提交后按收件顺序推进。创建模型前及受信 Provider 取件时均核对当前路由和 `Infer`。每件从自身正文开始，不拼入引用原件或其他历史；未实现更正裁决。除下述命令反馈外只有一次推理，不续写、不切源。整件协作期限取 30 秒与配置 `deadlines.total` 的较小值，不是强制中断。阻塞期间仍可收件。

`progress(route, acceptance, wait)` 要求 `Inspect`，且来源、渠道、目的地完全一致。当前每件对应一条 `WorkView`，工作号与受理号不同，代次为 1，`visible_result` 为空。`held_by_newer_input` 独立于阶段，表示同范围内有更晚的未分类输入。查询和重复收件都不会驱动工作。若后台存储或工作读取失败，查询返回错误，须关闭并重开核对。

| 阶段 | 当前含义与重开行为 |
| --- | --- |
| `Idle` | 原件与工作已关联，尚未处理；重开继续 |
| `Paused` | 未交给模型，例如更晚输入暂缓、缺少授权、工厂不可用或适配器拒收；重开先查暂缓，再按当前配置判断 |
| `Reasoning` | 实际操作号、尝试号、来源摘要和预留已写入，尚无持久结果；不证明模型已经收到 |
| `Acting` | 命令操作号和参数摘要已持久准备，不证明已经执行；中断重开后只报未决 |
| `Verifying` | 收到匹配、完整且当时未过期的私有文本草稿；后来的更正不抹去它，也不表示允许交付 |
| `Failed` | 交接后证实未写出，或收到匹配响应但没有可用草稿，例如只有思考、文本被截断、命令或反馈请求未获接手；不重试，不能据此推断命令未执行 |
| `Recovering` | 交接结果不明，包括重开时仍在 `Reasoning` 或 `Acting` 的操作；保留原号，不自动重发；仅模型尝试可按下述规则只读核对 |

### 两条输入先后到达时

同一部署内，Mira 按认证来源和渠道确定候选范围。目的地改变、没有 `refers_to` 也可能是更正。引用不能让不同来源或不同渠道暂缓旧件；当前没有可信跨渠道关联。重投、同号冲突和收件名额已满导致的拒收均不算新件。

- **新件先到**：写入前先阻止旧请求交接。确定未写则解除这次限制，提交不明则停下核对。成功受理后旧件的模型请求和平台命令都不能再取件，重开仍按原件顺序检查。当前没有业务分类，连同一范围的无关消息也可能让旧件一直暂停。
- **适配器先取件**：不撤回已交出的正文或命令，新件阻止旧件的下一笔交接。原操作可继续结算、保存私有草稿或核对未决证据。即使原工作已结束，暂缓标志仍只描述新件的存在。原路由的 `Inspect` 可见此标志，但不能据此取得另一目的地的受理号、路由或正文。

内置 `make_chat_provider` 已支持受管取件。自定义适配器须重编并[显式实现接手方法](model-agent-loop.md#受管模型交接)，只实现 `infer` 会拒收。权限回调须同步给出当前决定；不保证外部权限系统与 Mira 原子更新。

**一次交接与费用是两件事。** 仅首笔交接前撤权可进入 `Paused`。Provider 已接手的尝试即使确认未写出，也不再重发。
自定义 Provider 仅在传输已结束且能确认本次未写出时，才可在 `last_trace()` 返回本次 `request_id` 及
`confirmed_unwritten=true`。空记录、其他尝试的记录、与写入或响应证据冲突的记录和异常均不构成证明。
本次 `TransportTrace` 布局变化，适配器须重新编译。原件只在私有库记录本次预留、响应报告的用量和质量，
当前无报价，预估金额和实际金额均未知。`Verifying` 或关闭时无未决操作不表示费用已结清。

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
- 当前上限为一件一次命令、一次同源反馈推理。平台取件时再核命令权限，反馈取件时再核命令和推理权限。每次交接前，上一笔结算与新操作准备在同一次提交中完成。操作证据只保存命令与目录的组合摘要、输出摘要、截断标志和退出码，不保存参数或输出正文。原件和模型草稿本身仍可能含敏感内容。
- 权限变化、同范围新件或关闭可以阻止下一次交接，不能撤回已交出的命令。准备后崩溃，即使平台实际未取件也可能长期未决。重投相同输入不会重做；换输入 ID 不是查证方式。见[公开工作测试](../../tests/m46/m46_public_work_test.cpp)和[进程重开测试](../../tests/m46/work_crash_test.py)。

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
- 仅当操作号、请求号、配置摘要全部匹配，才采纳确定未发 `Unsent` 或已获终局响应 `Responded`。原轮次已结束，两者均只更新该笔证据，工作为 `Failed`（没有可用答复），不恢复草稿，不再核对该笔。查询不返回答案、模型思考或可执行动作，不能用于查询费用。见[适配示例](model-agent-loop.md#模型尝试查证)。

## 同一服务的其他操作

`close` 先封口并请求协作取消，回收模型和平台工作后排空写者。有在途调用、回调内请求关闭或等待中断时可返回 `Draining`，由外部所有者保留依赖并再次调用 `close`，直到 `Closed` 或 `ClosedWithPendingEffects`。后者列出未决模型或命令操作号，不是再次调用的许可。两种关闭结果中的 `pending_work` 均表示已知未分类输入数，不代表写入不明的输入一定未收。不要在回调内销毁服务。

`control` 明确拒绝，`history`、`inspect_control` 和 `define_workflow` 返回 `UnsupportedCapability`。

**后续目标契约**：答复和主动交付共用 `HostChannel.send`。交接时重验权限，按 `OperationContext.operation` 区分效果；明确未发、已送达及结果不明分别为 `NotSent`、`Delivered`、`Uncertain`。`lookup` 只查原操作，不重发。宿主不能把 `receive` 返回值再作为答复发送。

| 操作 | 边界 |
| --- | --- |
| `inspect`、`progress`、`history` | 按原件核对受理、按受理依据看工作与可见结果、按游标只读查历史。受理依据不是工作 ID 或操作 ID。查询不派发、不续期记忆 |
| `control`、`inspect_control` | 以独立请求 ID 取消指定工作、接管或释放资源，按原请求核对。携带相应工作或资源和代次，不能以旧释放解除新接管。`Draining` 不表示已收回控制。自然语言请求仍走 `receive` |
| `define_workflow` | 仅提交带版本的人工流程定义，返回 `WorkflowId`。不在宿主启动流程、不选择执行器 |
| `close` | 关闭本实例，不撤销承诺。`Draining` 时保留依赖和回收责任，继续核对同一次关闭，不并行重开。`Closed` 表示本地已回收；`ClosedWithPendingEffects` 另列尚未查清的操作。两者都不等于全部业务成功 |

只有所有借用方退出后，外部非 worker 所有者才能执行 `shutdown(true)` 并核对结果。关闭出错或超时不能作为回收完成的依据。详见[生命周期 §3–4](../design/runtime-lifecycle.md)。

## 终端接线示例

启用 `MIRA_BUILD_EXAMPLES` 和 `MIRA_WITH_MBEDTLS` 构建 [`mira_memory_chat`](../../examples/memory_chat.cpp)。指定已存在的私有目录与稳定的非空 `MIRA_MEMORY_AGENT_ID`（32 位十六进制），使用 `mira_memory_chat PRIVATE_DATA_DIRECTORY [--message-ids]`。示例预算为 64 MiB、16 个待处理输入。`stderr` 打印 `accepted: <受理号>`，关闭后打印 `pending inputs: <数量>`；`stdout` 不输出答复。见[强杀重开测试](../../tests/contract/host_entry_test.py)。

示例展示两种输入格式而非两个入口：普通行生成 ID，`--message-ids` 使用 `ID<TAB>正文` 以便按原件核对。重投时应选带 ID 的格式，并保持 ID、正文不变；普通行无法跨进程复用生成的 ID。本示例未授权 `Infer`，无需模型凭据，配置模型也不会触发推理。

# DEC-328：唯一 `open + receive` 入口的装配依赖闸门

> 状态：Accepted · 日期：2026-12-25 · 负责人：Mira Maintainers · 工作项：M48
>
> 依据：[DEC-287](DEC-287-managed-conversation-open.md)、[DEC-321](DEC-321-real-service-dependencies.md)、
> [M48 智能体架构计划](../plans/m48-agent-architecture.md)。

**当前状态**：[M46 §2.16](../plans/m46-conversation-capability.md) 已通过[正式服务](../../src/host/host_service.cpp)的受控联验。下文至“原审计结论”记录 M48 审计时的源码及限制，行号和阻塞结论不适用于当前版本。现行装配见文末 M46-04o–t 和[宿主指南](../api/managed-conversation.md)。

## 背景

Mira 当前已经具备角色运行时、任务角色运行时、统一消息工具和显式对外发布工具的 Core
接线，但公开的 `ManagedConversation::open + receive` 仍然是唯一应保留的完整持久化入口。
在宿主尚未接线之前，不能为了让 `open` 返回成功而创建第二套事件库、临时会话管理器、旧
AgentLoop 或隐式回复线路。

审计时 `src/host/host_service.cpp:5-12` 明确返回 `UnsupportedCapability`。这不是一个可被表面
成功替代的实现缺口：当前 `ServiceConfig` 与 Mira 内部运行时之间仍有一组未闭合的真实依赖。

## 已核对的事实

### 1. `ServiceConfig` 没有携带全部运行依赖

`include/mira/managed_conversation.hpp:58-78` 目前只提供：

- 外部 `kairo::Executor`；
- 数据目录、agent identity、路由和 `HostChannel`；
- 环境、模型创建回调、工具声明；
- 内存字节/待处理输入提示和变更提示回调。

它没有提供已经打开的 `IEventStore`、`IArtifactStore`、`IMemory`、统一
`IContextRetriever`、`ICommitmentService`、任务 verifier/action-dispatcher 工厂或
`ExternalPublisher`。这些依赖不能从字段名或 `HostTool` 声明安全推断。

### 2. 角色运行时需要真实事件和模型服务

`src/internal/mira/runtime.hpp:112-134` 的 `configure_agent_role_runtime` 要求
`AgentRoleRuntimeConfig`；`src/runtime/runtime.cpp:133-160` 实际拒绝缺失事件存储、模型 profile、
provider 或 router 注册项。

`src/internal/mira/agent_role_runtime.hpp:54-76` 还把统一上下文检索和显式
`ExternalPublisher` 定义为可选真实依赖。没有 `ExternalPublisher` 时，
`publish_external` 不应暴露给模型；`receive` 也不能被解释为自动回复。

### 3. 任务角色不是可以在入口中临时拼出的旁路

审查时 `src/internal/mira/task_agent_runtime.hpp:31-55` 要求模型 gateway、profile、provider、
工具、事件、工件、`TaskVerifierFactory` 和 `TaskActionDispatcherFactory`。这意味着完整
入口必须先确定：

- 任务使用哪一个真实环境观察与动作边界；
- 目标 verifier 如何由 Mira 内部选择；
- action dispatcher 如何记录实际效果；
- 任务工件如何与同一数据目录绑定。

缺少这些依赖时，不能把对话入口直接接到任务角色，也不能在宿主侧重新实现一套循环。

### 4. 记忆服务目前尚未成为角色运行时的可装配 owner

`src/internal/mira/memory_agent.hpp:292-330` 的 `MemoryAgentService` 需要
`IMemory`、事件存储、runtime identity、processor 和 memory-agent 配置；其 `submit` 使用
`MemoryWorkBinding`（`src/internal/mira/memory_agent.hpp:140-156, 234-251`），绑定任务、会话、
范围和 epoch。

`AgentRoleRuntime` 当前只有 `offer_to_memory`（`src/internal/mira/agent_role_runtime.hpp:105-112`），
它记录角色交接证据，不等价于长期记忆准入、评分、整理或遗忘。把这个方法直接当成
`MemoryAgentService` 已完成接线会错误地宣称记忆系统已经统一。

### 5. 入口语义仍需明确的映射和持久证据

`InboundMessage` 使用 `InputReference`、路由和输入 ID，而角色入口使用
`ExternalAgentMessage{input_id, content}`（`include/mira/managed_conversation.hpp:24-35`、
`src/internal/mira/agent_role_runtime.hpp:72-78`）。还需要在正式装配中明确：

- 哪个不透明输入 ID 是可靠受理幂等键；
- `HostRoute` 如何映射到角色可用的外部来源事实；
- `IntakeReceipt.acceptance` 如何由事件存储证据产生；
- `refers_to` 如何进入统一外部时间线而不是创建第二会话；
- `inspect/progress/history/define_workflow` 的查询边界和真实数据来源。

### 6. 关闭顺序不能由 `ManagedConversation` 隐藏猜测

`MiraRuntime` 的关闭必须先停止输入生产、取消角色和任务、回收 Kairo worker、等待需要完成
的有限任务，最后由外部非 worker owner 执行 Executor shutdown。现有公开 `close` 只有
`HostWait`（`include/mira/managed_conversation.hpp:85-91`），尚未表达所有内部服务的
owner 与关闭报告。因此实现前必须确定哪些对象由入口持有、哪些由宿主持有，以及关闭时如何
报告未决外部副作用。

## 决定

1. 在上述依赖和语义没有闭合之前，继续让 `ManagedConversation::open` 返回
   `UnsupportedCapability`；这属于明确的阻塞状态，不是临时兼容实现。
2. 下一步只允许补齐 Mira 内部真实 owner/adapter 的单一装配链。不得引入旧入口、第二套
   AgentLoop、宿主侧历史管理、隐式对外回复或临时 `MemoryAgentService` 替身。
3. Mirage/Miracle 暂不接线。本阶段只在 Mira 中完成可被一次性装配的依赖边界，并为后续宿主
   提供事实型 adapter 接口；宿主不得获得任务、记忆或对话编排权。
4. 在 `open` 真正可用前，测试不得把 `UnsupportedCapability` 改成成功作为“接线完成”证据。
   只有能证明可靠受理、角色唤醒、持久事件、任务/记忆归属、显式外部发布和逆序关闭的测试，
   才能改变该状态。

## 原审计的未知项

M46-04b 至 04t 已明确下列部署存储、角色选模、任务判断、收件、发布与只读查询的装配。受控验证不替代平台身份认证与真实渠道查证。原问题如下：

- `ServiceConfig.data_directory` 下事件、工件、记忆、目标和上下文索引的唯一文件布局；
- `create_model()` 返回 provider 后如何选择并固定角色 profile；
- 部署者 Principal、Mira 自身 identity 与外部社会对象来源的映射；
- 任务效果与目标的判断依据（M46-04d 已确定输入派发器由任务运行时直接装配）；
- `HostChannel::send` 与显式 `ExternalPublisher` 的职责边界及原操作查证（[M46-04k、04l 已接内部发送和查询](DEC-327-external-publication-tool.md)，尚需真实渠道验证）；
- `history`、`progress` 和 `inspect` 如何只读同一持久状态而不重新执行副作用（`inspect` 见 04n）。

## 原审计结论

本审查完成的是 **Mira 内部唯一入口的装配依赖审计**，不是 `open + receive` 的实现。现有
角色架构可以继续在 Mira Core 内推进；公开入口保持阻塞，直到上述依赖可以由同一条真实
装配链提供。该结论避免在 Mirage 接线前再次产生一条需要清除的临时路线。

## M46-04b：存储装配决定（2026-12-21）

- 在 `Mira::memory_host` 内使用 `data_directory/<agent_id 的 32 位十六进制>/`，仅含 `events/`、`artifacts/`、`memory.db` 和 `goals.db` 及其伴随文件。每个部署独占，先打开既有独占目标库，再恢复同一事件日志。不同来源、渠道、社会对象不分库；不用固定文件名混写不同 Mira，不新建收件库、会话索引或锁服务。
- `agent_id` 复用为稳定 `RuntimeId`。现有记忆范围和约定所有者要求 `tenant_id`、`user_id`；单部署下两者均以这个不透明键作本地存储分区，不代表外部社会对象、已认证的自然人或权限授予。部署者认证仍未由此解决。
- `memory_bytes` 必须为正并满足现有 SQLite 容量校验，不以零默认为无限；记忆库（含伴随文件）和事件日志分别使用该值作局部字节上限，不等于整个目录的合计预算或已实现容量淘汰。事件不另设条数门槛，也不放开无字节上限的常驻日志。记忆检索沿用 M48 同一库的索引，不复制历史。
- 存储先于使用它的角色打开，晚于 Runtime 关闭，均借用外部执行器。不能打开的存储不以内存替换。本项不改变公开入口的阻塞决定。验证见 [M46 §2](../plans/m46-conversation-capability.md)。

## M46-04c：四个角色的模型来源（2026-12-21）

- 原实现（以下修订替代单模型约束）：`ServiceConfig.create_model` 首次创建只读取并固定本次部署的 profile，不发推理。对外、决策、任务使用工具，记忆使用严格结构化输出；不为角色另配模型线路。各角色保留自己的上下文、工具视图和执行时机。
- [现有 provider](../../src/model/model_provider.cpp)保存单次请求的追踪和流式状态。不同角色和任务可并发，不能把同一个可变实例共享给所有请求。工厂可共享传输，按 `ModelGateway::infer` 创建独立实例，同次调用的重试沿用该实例；发送前仍按既有 ID 和摘要核对模型，不换源。
- 在已初始化的 Runtime 上先接记忆和任务，再接会恢复约定的对外与决策角色。沿用 M46-04b 的部署存储，不补临时验证器或发布器，不改变公开入口的阻塞决定。验证见 [M46 §2](../plans/m46-conversation-capability.md)。

### M46-04c 修订：角色选模（2026-12-21，维护者确认）

- 统一网关而非固定全体角色的推理资源。宿主只提供一份具名模型目录和四份初始选择、自主开关及候选范围。目录键跨启动稳定，profile 快照只在本次部署内固定；不用注册顺序、价格或失败触发隐式换源（[DEC-305](DEC-305-capability-convergence.md)）。移除原单工厂字段，不保留第二条装配路径。
- 对外、决策、任务可用 `list_models` 和 `select_model`；记忆在原有整理提案中选择 `next_model`，不为选模再推理。只影响下一次请求，复用原上下文、历史和工具结果；不在已发请求或重试中换源。
- 决策可在 `create_task` 中指定任务候选里的初始模型。任务选择按任务 ID 独立，不改后续新任务的默认值。沿用部署事件日志保存显式选择；重开同一身份时恢复，已不在候选内则用宿主初始值。无独立模型调度器或第二份状态库。

### M46-04d：任务环境输入由 Mira 派发（2026-12-21）

- 取消仅由测试赋值的 `TaskActionDispatcherFactory`。任务运行时已有 Runtime 认领、任务所属环境和部署事件库，直接给现有循环绑定 `JournaledActionDispatcher`，不让宿主再选派发路线。
- 同一任务运行时一次只交接一组离散输入，不排队执行旧坐标。使用现有认领的存续信号撤销在途任务；在最终输入处由适配器对照观察纪元。把原 `ActionId` 交给适配器，实际执行与日志可以按号核对，而不是根据执行次数推断。人的资源占用仍由具体工具和适配器处理。
- 不替 [DEC-322](DEC-322-internal-agent-activation.md) 发明目标判据。`create_task` 的自然语言目标、模型 `done` 和输入回执都不足以自动证明目标。缺少实际任务验收器时仍不启动任务；本项只验收动作派发，不放通 `open`。

### M46-04e：撤销任务验收器装配（2026-12-21）

按 [DEC-322 修订](DEC-322-internal-agent-activation.md)，替代 04d 的待决判据：任务智能体用原模型在下一次正常决策中判断，不再从宿主、服务或测试注入 `TaskVerifierFactory`。不改变公开入口状态。

### M46-04f：受理原件直接进入对外角色（2026-12-21）

- 以带版本的 `[部署, 来源, 渠道, 输入号]` 派生稳定事件 ID，作为 `acceptance` 和角色交接号。目的地、正文、所指原件不参与寻址，但参与重投内容核对。先查当前路由权限，再查同一文件日志已有的事件 ID 索引；不用按联系人建会话或收件库。
- 原件就是对外角色收到的外部消息，包含来源、渠道、目的地、输入号、正文及可选 `refers_to`，按敏感 JSON 工件保存。角色共用日志中只为受理记工件引用。先提交原件，再写耐久受理事件，最后才向现有对外循环提交；不按引用读取旧件或派发行动。
- 同一部署串行核重、受理与交接，不等待模型回复。受理后交接失败仍报告已收及阻塞原因；重投只核对，不承担续办。未结恢复、待办容量与公开生命周期另验，不据本项放通 `open`。

### M46-04g：重开只补交尚未进入对外循环的原件（2026-12-21）

- `MiraAgentRoleMessageOffered` 只是交接尝试，角色历史又会随窗口缩短。用同一部署角色日志中受理后出现的对外 `RoleMessageInjected` 核对工件摘要。摘要覆盖完整编码（含来源、渠道和输入号），不是正文相似度。取件证据必须在推理前写成功。
- 装配时按受理顺序核对未取原件，原件缺失则报告错误。恢复角色上下文后复用正常交接，拒绝时停止并报告，不靠宿主重投，不另设收件库、后台重试或新模型循环。
- 取件不是结算。已取件但执行中断的情况须另行查证，不由收件恢复重放推理或行动。本项不开放公开入口。

## M46-04h（下文修订已替代）：待收容量只约束尚未取出的外部输入（2026-12-21）

- `pending_inputs` 是部署打开时指定的正数，所有来源共享。按[收件设计 §3](../design/host-intake.md)先核权和核重，再判新件容量。满时在写原件前拒绝新件；重投和同号冲突不受影响。
- 复用 04g 的受理与对外取件证据。交接失败或只排队仍占位；取出即释放，不等模型作答，否则容量为一时推理期间就收不到更正。释放不代表行动完成，也不清除核重、查证或补记依据。
- 重开缩容不撤回已有受理，照原顺序补交，等积压低于新上限再收新件。沿用同一日志和收件锁，仅缓存增量核对位置和未取原件引用，不增设持久队列或限制推理轮次。

## M46-04h 复核及后续：收下原件不等于要求阅读全文（2026-12-21，维护者确认）

- 撤销 `pending_inputs` 和按积压量扩大循环的做法。资源允许时，合法新件不因忙碌或积压条数被拒；受理沿用原件和事件。排队只需引用，分批读取，不要求宿主重投。实际存储失败照常报告。
- 04i：保持单一时间线。平时按受理顺序展示短文、长文长度和原文预览；超过可用上下文时按来源展示可继续查看的概览，不按来源拆会话。对外角色可选择优先阅读、响应、只看预览就忽略或忽略某来源当前这批，不影响后来的新件，不立即删除原件。框架不以取件、展示或未回复推断已读、忽略或完成。
- 04j：稍后处理是主动选择，不是忽略。沿用 [DEC-325](DEC-325-role-messages-and-continuity.md) 的 `send_message` 给 `self` 定时发消息，附稳定受理引用和可选回看说明，不复制原文。未到期的关联就是待处理依据，不另建待办库、工具、约定或定时器。到期优先于普通积压在下一次推理呈现原件或预览，不中断当前输出和工具批次，不重写原始时间或重新受理；这只是提醒，不自动行动。停机错过时重开续办，未成功带回不能当作已处理。实现进度见 [M46 §2](../plans/m46-conversation-capability.md)。

## M46-04i：工具选择原件，不新建收件系统（2026-12-21）

- 对外角色看见的 `input_reference` 是本部署的受理号，不是渠道内的 `input_id`。初次展示及按号读取都从受理事件打开同一份工件。`RoleMessageInjected` 分开记录原件摘要与展示文本摘要，重开用前者核对，不能拿预览摘要当原件摘要。
- 初次展示以正文 UTF-8 字节计，至多 4096 字节直入，更长的只给总长及至多 512 字节的原文开头。按当前模型、输出预留、工具和历史做上下文准入预检；整批放不下时，仅将这批外部输入按 `source` 分组，保留批内序号、受理号、正文长度和至多 48 字节的开头。不是模型摘要，不改变受理顺序。这些数值是展示参数，不是收件上限或精确 token 数。概览也放不下则报告失败，不提交这批取件证据。
- 沿用 `context_recall` 按号阅读、`context_remove` 按号忽略。后者只改变该批在工作上下文里的展示，记录本次忽略的引用，不删除原件或改写已有工具往返。没有独立的已读表、来源会话或新工具，也不从阅读推导对外行动。定时优先回看仍归 04j。

## M46-04j：定时自发消息关联原件（2026-12-21）

- 接入原件的对外角色用 `send_message` 指定 `self`、`send_at_unix_nanos` 和 `input_reference`，`content` 可选。原件仍由原受理号定位；已有定时消息记录持有引用和说明，不另存副本。没有引用的普通消息仍需正文。
- 到期后进入原收件队列的优先段，先取到期回看，再取普通积压，避免普通积压超窗挡住提醒。仍在下一次请求前读取并预检，工具批次和在途输出不被打断。用 `MiraAgentReminderInjected` 记录回看，避免在历史中重复计算外部来信。提醒可凭受理号重新读取原件，不阻止记忆窗口整理已结束的工作历史。
- 普通消息仍以收件方接单为送达。回看若仅按排队结算，关停会丢失尚未展示的提醒；因此到包含回看的推理返回并被循环接纳时才写原有送达事件。投递失败、未能读取或推理被取消均不证明展示，重开按原定时记录续办。送达只表示带回，不代表处理完成或产生外部效果。

## M46-04n：回执丢失后只读核对受理（2026-12-21）

- 沿用 04f 的受理事件键和原件。按当前绑定路由核 `HostAccess::Inspect`，查询只读原记录，不调用 `receive` 或渠道 `lookup`，不要求有收件权限。目的地不参与寻址，因而必须用原件中的完整 `input` 核对，不能只凭事件号返回受理依据。
- 匹配返回 `Accepted` 和原受理号，不重现当时的交接错误，也不核对调用者未提供的正文。没有匹配记录或目的地不同均为 `NotFound`，不表示曾经拒收或允许重投。记录或原件不可核实时返回 `WriteUncertain`，不提供受理号。无权、等待终止或服务已关闭是查询错误，不是受理结论。
- 不新增查询索引或持久状态。仅实现内部收件查询，不据此放通 `open` 或声称进度、历史已可用。

## M46-04o–t：同一部署开放正式入口（2026-12-21）

本节替代之前各子项“仅内部、不放通”的阶段限制，不恢复临时服务。由 `open` 独占部署并装配既有四角色，`receive` 只收件。进度只报告有取件证据的对外处理，不推断下游任务或交付；历史只展示授权路由事实。工具沿现有目录绑定，公开平台操作与可信本地工具执行回调；发布仍走显式工具，渠道在不可撤回接手时同步消费一次交接许可，先受理的同来源输入需先带回对外角色。关闭由外部所有者驱动，不接管 Kairo 生命周期。受控联验不代替真实端点或渠道验证。

`ServiceConfig` 透传 [DEC-331](DEC-331-memory-consolidation-lifecycle.md) 已确定的 `memory_time_window` 与 `memory_time_scan_interval`。只有两者均为正才启动既有 Kairo 扫描。零值不猜产品策略；这两个参数既不是遗忘周期，也不允许宿主调度一次整理。提供参数是为了让部署能启用现有时间路径，不是新建第二个记忆服务。

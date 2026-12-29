# 对话入口切换：宿主现在做了什么，哪些能力不能随接口一起删除

> 状态：Accepted · 版本：1.1 · 更新日期：2026-12-21 · 负责人：Mira Maintainers
>
> 工作项：[M43-01](../plans/m43-convergence-plan.md) · 决策：[DEC-301](../decisions/DEC-301-conversation-cutover.md)
>
> 已确认依据：[产品基线 P-01 至 P-04、I-01 至 I-05、G-02](product-requirements.md) · [入口 §2–5](host-intake.md) · [生命周期 §3–4](runtime-lifecycle.md)

**当前状态**：M44 收窄了[宿主声明](../api/host-api-surface.md)，[M46 §2.16](../plans/m46-conversation-capability.md) 已通过[唯一服务入口](../api/managed-conversation.md)的受控联验。Mirage 未切换。以下审计保留原版本快照。

**审计时，Mira 示例由完整服务受理消息，Mirage 则由宿主先建任务，再交给 Mira 执行单轮。** 把两边的调用名改成一样，既不能让忙时的更正及时进入，
也无法保证普通回复真的送到。优先收回的是受理、执行和结算的决定权；不是删掉所有带 `turn` 的函数。

## 1. 代码事实：两个版本，三条路径

Mira `99fea7e6`；以下 `R`、`L`、`D` 分别指 Mirage `b160389f` 的 `runtime/service/src/runtime_service.cpp`、
`integration/mira/src/model_layer.cpp`、`integration/mira/src/desktop_atom_toolset.cpp`。Mirage 通过
`dependencies.lock.json:10–12`、`CMakeLists.txt:70` 引用 Mira `4044302c`。核对两个 Mira 提交，差异仅在
旧计划和头文件测试构建文件，`src/`、`include/`、`examples/` 与根构建文件相同。以下是静态接线，不是部署流量统计。

| 路径 | 谁掌握事实 | 可达性与证据 |
| --- | --- | --- |
| Mira 完整服务 | `open` 接通记忆、社交、历史和承诺；`receive` 查交付日志、按 `NewTask` 提交、运行、发送并等待记忆工作 | 装配（`99fea7e6:src/host/managed_conversation_open.cpp:179`）、启动承诺（`99fea7e6:src/host/managed_conversation_open.cpp:441`）、收件（`99fea7e6:src/host/managed_conversation.cpp:165`）、发送与记忆（`99fea7e6:src/host/managed_conversation.cpp:319`）。memory_chat（`99fea7e6:examples/memory_chat.cpp:587`） 的普通输入（`99fea7e6:examples/memory_chat.cpp:486`）调用该路；仅等待模式（`99fea7e6:examples/memory_chat.cpp:620`）也用同一 `open`。构建有条件（`99fea7e6:CMakeLists.txt:608`）。不是 Mirage 的普通消息路径 |
| Mirage 普通对话 | IPC → 按宿主会话查留存轮次 → 宿主建任务并暂存 → 执行器先排任务，等持久化与确认 → `complete_turn` → Mira 的 `execute_turn` → 宿主写终态 | `R:1756–1760,2992–3037,3046–3050,3130–3172,3178–3265,425–436,250–273`；`L:1721–1744,1853–1879`。宿主提供历史、观察、预算和部分记忆绑定。普通消息并非直接调用完整服务，也不是宿主另写了模型循环 |
| Mirage 到期服务 | 有存储、环境、模型、身份和非空默认历史等条件才尝试单开。普通轮次仅默认历史绑定；终态保存成功等条件成立后由宿主确认。到期消息另写本机记录 | `R:728–791,3240–3245,427–428,261–272,666–714`。缺条件时 `start_follow_ups` 可返回 `true` 而没有实例。Mira 派发模式拒绝收件（`99fea7e6:src/host/managed_conversation.cpp:171`），它不是第二个聊天窗口 |

**不能把 `open` 当成只读探测。** 返回实例前（`99fea7e6:src/host/managed_conversation_open.cpp:446`）就会逐路由启动派发（`99fea7e6:src/host/managed_conversation_commitments.cpp:205`），
并保存轮询句柄（`99fea7e6:src/host/managed_conversation_commitments.cpp:252`）。因此即使不调 `receive`，也不能假定没有外部效果。
现有到期工具（`99fea7e6:src/host/managed_conversation_follow_up.cpp:54`）只能选择交付文本，不能据此认定一般任务均可到期完成（M43-03）。

**还有一条非对话的任务路径。** Mirage `apps/cli/main.cpp:801–832` 可指定目标及 `--read`、`--exec` 步骤。
`R:1612–1613,1927–2005` 直接提交任务并启动 `runtime/service/src/task_driver.cpp:511–564`，后者逐步检查取消与权限。
这不是 `receive` 的调用，也不等于绕过设备权限。只查 `ManagedConversation` 引用会漏掉这条宿主编排。
任务执行归 M43-03、工具授权归 M43-05；`R:1782–1814` 的宿主 Workflow 另归 M43-06。不能因聊天切换就宣布这些路径已退役。

## 2. 反例：只替换函数名会怎样

以下是静态推断，不是线上故障记录。前三项分别检验：只换装配、继续用旧单轮执行、改用完整收件但不换发送回调。

| 条件 | 代码证据与推断 | 必须保留或补上什么 |
| --- | --- | --- |
| 其他启动条件满足，仍用原模型工厂 | `L:817–826` 每次调用能创建新对象，但 `R:740,785–786` 只调用一次，闭包反复返回同一指针。完整装配（`99fea7e6:src/host/managed_conversation_open.cpp:378`）先登记入站实例，再为第一条路由要求不同实例，重复即 `InvalidArgument`；单独派发分支则复用首个实例 | 须按新服务的并发隔离要求提供模型。旧条件的负例（`99fea7e6:tests/m37/managed_conversation_test.cpp:291`）可复用；不把每路一个模型规定成永久需求 |
| 模型问题已解决，旧普通轮次仍借用新实例 | `R:425–434` 将默认历史的绑定传给 `L:1723–1724`。单轮执行（`99fea7e6:src/host/managed_conversation.cpp:739`）和事后确认（`99fea7e6:src/host/managed_conversation.cpp:655`）均要求 `dispatch_only_` 为真。完整 `open` 不满足，前者在推理前就会返回 `PermissionDenied` | 不要删掉模式检查强行混用。普通消息与承诺结算一并转入完整服务；沿用交付后登记的依据（`99fea7e6:src/host/managed_conversation.cpp:1072`），不把普通回复成功当成登记成功 |
| 改用 `receive`，发送回调不变 | 普通回复（`99fea7e6:include/mira/managed_conversation.hpp:69`）默认为 `Reply`，发送（`99fea7e6:src/host/managed_conversation.cpp:322`）未改类型。`R:772–778` 转给 `deliver_follow_up`，`R:672–674` 对非 `FollowUp` 返回 `NotSent` | 同一渠道须分别证明普通答复与主动通知对授权接收方持久可读；不能只看模型正文或 UI 事件 |
| 报表未发时收到“改附件” | `R:3048,3096–3101,3130–3144` 可先核对留存重投，但同会话在途时拒绝新件，替换仅限最后已结轮次。Mira 现入口（`99fea7e6:src/host/managed_conversation.cpp:167`）甚至在查重前就尝试取得整轮锁 | 单改调用者，两边都不能保证忙时收更正。运行协调先耐久受理，分类前暂缓相关交接；不要只删除互斥锁 |
| 默认历史更换或旧轮次移出留存列表 | `R:3001–3020,3150–3155` 按所选会话留存轮次查重，可替换或移出最早记录。`R:731–749,760` 还用默认历史参与派发目录和地址绑定 | 留存列表查无记录不证明未受理。新版按认证来源核对原件，不能以当前窗口、留存历史或默认目录作为路由依据 |
| 同一个可信主体同时绑定两个渠道 | 现行装配（`99fea7e6:src/host/managed_conversation_open.cpp:350`）按租户约束并拒绝重复 `user_id`；到期记录（`99fea7e6:src/host/managed_conversation_commitments.cpp:180`）又按租户和主体取所有者 | 在这份配置里不能直接重复同一 ID 加第二条路由。关系可延续，路由、输入身份及授权仍分开。只删唯一性检查不足以证明不会错投 |

## 3. 处置结论：退役公开调用方式，不等同删除实现

构建目标（`99fea7e6:CMakeLists.txt:320`）中的五个 `managed*.cpp` 共 2,163 行，加安装（`99fea7e6:CMakeLists.txt:857`）的
公开头（`99fea7e6:include/mira/managed_conversation.hpp:235`） 347 行，共 **2,510 物理行**（含注释、空行）。仅作本组直接审查范围，
不计共享头、其他模块、Mirage、示例及测试。下表按首尾均含的代码区间计数，存在交叉，不能相加估算减量。
置信度针对去向，风险针对移除或替换错误造成的损失。现行类有十个公开操作（不计析构）；新版中以下七个退出宿主编排面，
并非七个对话入口。`open`、`receive`、`close` 保留职责，不承诺旧签名；控制、查询和平台适配能力仍需提供。

| 对象与处置 | 证据、涉及规模 | 功能影响与替代条件 | 置信度／风险 |
| --- | --- | --- | --- |
| KEEP 完整 `open` 与 `close` 的责任 | open_owned 等（`99fea7e6:src/host/managed_conversation_open.cpp:328`） 328–457，130 行；关闭（`99fea7e6:src/host/managed_conversation_commitments.cpp:145`） 145–179，35 行 | 全删将失去统一装配及回收。保留完整服务，但关闭结果须区分未回收和外部未决；恢复时重新判断桌面占用 | 高／高 |
| SIMPLIFY `receive`，替换同步整轮结果 | 165–358（`99fea7e6:src/host/managed_conversation.cpp:165`），194 行；回执（`99fea7e6:include/mira/managed_conversation.hpp:75`） 75–88，14 行 | 宿主不能再从返回值取交付、承诺或记忆结果。改为收件三态，按原件查询，业务通过渠道交付。保留投递证据（`99fea7e6:src/host/managed_conversation.cpp:55`），不把只写入摘要当作已收原件 | 高／高 |
| REMOVE 公开 `start` 及外部预装配要求 | 服务集合（`99fea7e6:include/mira/managed_conversation.hpp:113`） 113–124，12 行；构造检查（`99fea7e6:src/host/managed_conversation_commitments.cpp:134`） 134–143，10 行 | 不再允许外部传入已拼好的 Runtime、协调器和 Gateway。完整装配本身也调它（`99fea7e6:src/host/managed_conversation_open.cpp:441`），必须先留内部构造与检查。按新版重写安装消费者（`99fea7e6:tests/consumer/main.cpp:150`） | 高／中，仓外用量未知 |
| REMOVE `resolve_turn`、`admit_turn` 的宿主回调协议 | 整个单元（`99fea7e6:src/host/managed_turn_admission.cpp:19`） 93 行；`R:3012,3178–3265` | 不再让宿主决定先排队再持久化。移除前用统一受理覆盖冲突、写入不明、取消和拒绝。一次性等待许可不是新协议必需设施 | 高／高 |
| MERGE `execute_turn` 与内部 `run_turn` 的绑定；撤公开单轮执行 | 686–874（`99fea7e6:src/host/managed_conversation.cpp:686`） 189 行、876–1061（`99fea7e6:src/host/managed_conversation.cpp:876`） 186 行，均调同一执行点（`99fea7e6:src/host/managed_conversation.cpp:595`） | 两处组装不等于两份循环实现。不得删掉平台图像供应、预览与工具反馈；历史、预算、记忆和任务身份不再由宿主拼装。共用推进方式由 M43-03 核验 | 高／高 |
| MERGE `open_follow_ups`、`confirm_follow_up` 至唯一服务内部 | 333–340（`99fea7e6:src/host/managed_conversation_open.cpp:333`） 8 行、655–683（`99fea7e6:src/host/managed_conversation.cpp:655`） 29 行；180–211（`99fea7e6:src/host/managed_conversation_commitments.cpp:180`） 32 行 | `open` 已启动到期服务。去掉独立 owner 与宿主确认，不删无输入履约、交付核对、期次去重 | 高／高 |
| MERGE `project_tools` 至统一工具管理，撤对话类公开投影 | 59–73（`99fea7e6:src/host/managed_conversation_open.cpp:59`） 15 行；内部复用（`99fea7e6:src/host/managed_conversation_open.cpp:106`）；`D:1568,1791` | 宿主只提交有权限依据的能力。不能失去目录合并、可见性和真实调用核权。平台能力按新契约提供 | 高／高 |
| KEEP `memory_chat` 的唯一入口验证用途 | 473–506（`99fea7e6:examples/memory_chat.cpp:473`） 34 行、572–621（`99fea7e6:examples/memory_chat.cpp:572`） 50 行 | 示例随收件语义改写，不是第二个现役宿主；不据此保留示例所有管理功能。终端输出不能替代 Mirage 的持久交付证据 | 高／低 |
| UNKNOWN 仓外消费者和存量状态 | 安装规则（`99fea7e6:CMakeLists.txt:857`） 1 行、`R:743–749` 7 行仅能证明有公开分发、目录按身份派生 | 实际使用量、有效承诺和未核对记录数未知。维护者明确旧版不在支持范围，不以调查、适配或接续为新版前置条件 | 低／高 |

## 4. 新版实施顺序与受限验证

维护者已否决保留旧组合及按首次写入划分回退窗口的原提案。**旧版完全弃用。** 以下只规定以后获准实施时如何验证新版，
不保留双入口，不要求旧数据迁移，不设版本回退分支。受限验证不是另一个服务模式。

| 顺序 | 必须看到的结果 | 不符合时怎么办 |
| --- | --- | --- |
| 1. 只建新版公开面 | 安装头和正向消费示例仅用完整入口；§3 七个操作不再公开。改写示例、测试及[手册](../api/managed-conversation.md)，M43-07 复核其他旁路 | 检查安装产物与实际调用，不为退役接口保留测试矩阵、包装或开关 |
| 2. 启动前限定环境 | 使用独立数据，限定身份、目标、工具、渠道和设备；未授权的外部效果不可达。Mira 单验和 Mirage 联验都在 `open` 前完成 | 无法确认边界就不启动；不能靠不调用 `receive` 隔离到期工作 |
| 3. Mira 单独验证 | 阻塞模型仍能收更正；原 ID 重投只认一件，改文冲突。受理前后中断、提交被拒、发送后丢回执，按原件和操作核对；普通与到期工作都有可查结果 | 停止相关效果，在新版修复并按相同中断位置复验，不重置未结记录掩盖失败 |
| 4. Mirage 按新版接入 | 空历史冷启动、普通回复、无输入履约、改约、关闭重开、接管后空闲自动恢复。换窗口不换记忆，平台观察可用。核对实际交接次数、可读交付记录与未决数 | 不能只看模型输出、IPC 或 UI 去重。修复后复验原场景及相关路径，未通过不扩大验证范围 |

**验证范围。** 目前仅有静态走读和版本对照。M43-02 至 M43-07 核清其余依赖，M43-08 汇总实施批次。
[DEC-301](../decisions/DEC-301-conversation-cutover.md) 不授权实施、删除旧数据、修改 Mirage 或上线。

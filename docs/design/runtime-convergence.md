# 运行收敛：只确认一次收件，分开核对执行与交付

> 状态：Accepted · 版本：1.0 · 更新日期：2026-12-21 · 负责人：Mira Maintainers
>
> 工作项：[M43-02](../plans/m43-convergence-plan.md) · 决策：[DEC-302](../decisions/DEC-302-runtime-convergence.md)
>
> 依据：[唯一入口 §3–4](host-intake.md)、[运行与关闭 §2–5](runtime-lifecycle.md)、[弃用范围](../decisions/DEC-301-conversation-cutover.md)

**只由运行协调判断“收过没有”，保留能力执行对“发过没有”的记录。** 运行协调以可恢复的原件和受理记录的耐久关联回答前者；
能力执行按每次操作回答后者。两者之间可以没有任务，也可以有多次行动。本组只审新版内部的中断与续办，不接续弃用版本。

## 1. 静态事实：从完整入口沿调用链核对

基准 Mira `99fea7e6`。下表前四行沿[完整服务](conversation-cutover.md)追踪，不代表 Mirage 已走这条路。
最后两行区分运行命令与独立组件，未用测试或引用数量推定生产使用。

| 路径 | 代码证据与接线范围 |
| --- | --- |
| ① 对话层 | 收件 165–174、189–201、227–237（`99fea7e6:src/host/managed_conversation.cpp:165`） 取得整轮锁后才查重。相同派生键用于交付日志、操作和下层输入 ID。先写 `kInputReserved`（目的地与正文摘要），再传正文并指定 `NewTask`。已有日志先走交付读取 55–84（`99fea7e6:src/host/managed_conversation.cpp:55`），仅预约时返回 `NotSent`、重复、待核对，不再进入下层收件。 |
| ② 原件与受理 | 装配 161–178、208–217（`99fea7e6:src/host/managed_conversation_open.cpp:161`） 接入事件、原件和检查点存储。[原件 31–64、67–124](../../src/interaction/interaction_artifacts.cpp#L67) 对有权限的新件检查大小、保存原件，再将引用交给 `admit_recoverable`，追加结果不明则保留原件。已有 ID 直接交账本；[账本 220–240、265–271、297–330](../../src/interaction/input_ledger.cpp#L220) 要求进程崩溃耐久性，写入不明后限制继续写；同 ID 检查租户、主体和有效期，不比较正文与目的地。 |
| ③ 执行与发送 | [协调器 130–160、239–269、553–578](../../src/interaction/interaction_coordinator.cpp#L130) 持提交锁受理，再等命令结果；受理出错可映射成 `Rejected`，建任务或等待失败也可走拒绝分支。[623–645、661–678](../../src/interaction/interaction_coordinator.cpp#L623) 写路由后更新注册表和待投队列。对话 319–334、406–447（`99fea7e6:src/host/managed_conversation.cpp:319`） 等有限工作结果；发送另持锁，写 `kSending` 后仍可能因核权不通过而不调 `send`。调用抛错或回执写失败可为不明。 |
| ④ 启动与恢复 | [初始化 87–116](../../src/interaction/interaction_coordinator.cpp#L87) 重建账本，修复记忆结算并恢复历史视图，不重建活动任务。[恢复 149–155、167–208](../../src/interaction/interaction_restore.cpp#L167) 排除过期输入、可能已投递及不能直接续办的历史工作，重新使用当前身份。`resume_input`、`reclaim_expired` 在本次检索范围仅见定义；不等于启动自动调用。另有[满时内联回收 331–345](../../src/interaction/input_ledger.cpp#L331)，不能据前述检索说回收不可达。 |
| ⑤ 运行与平台 | [Runtime 157–179、222–246、599–614、1088–1159](../../src/runtime/runtime.cpp#L157) 持有执行器、串行控制上下文和命令句柄，自行初始化及关闭执行器；完整服务 204–241（`99fea7e6:src/host/managed_conversation_open.cpp:204`） 同时借用外部 Kairo，可将同一环境绑定入站及到期两个内部会话。接管按[单会话 853–875](../../src/runtime/runtime.cpp#L853)推进，忽略 `interrupt` 结果后报 `Applied`。 |
| ⑥ 独立能力 | [观察 474–499](../../src/observation/observation_pipeline.cpp#L474) 直接调用已配置的观察者，捕获异常并计数，另有未完采集回收。[离线环境 51–84](../../src/replay/replay.cpp#L51) 从记录取观察和输入回执，耗尽时报错。仅凭这两个组件不能确认完整入口启用了观察通知或隔离了全部外部调用。 |

## 2. 静态推断：四个可以验证的反例

1. **同一回执，两种收件事实。** 在①写完摘要、②未存原件时中断；再对照②已完成、③尚未写发送标记时中断。
   若交付日志都仅有预约，重投均会在①返回同一类待核回执。前者没有可续原件，后者可能已经受理。反过来只删①，
   ②的重复分支又可能把同 ID 改文认成原件。因此要合并冲突检查，而不是仅删一次写入。
2. **运行时有空间，重开反而失败。** 将账本上限设为 1 便于演示。A 过期后不同 ID 的 B 挤掉 A，
   [满时回收与显式回收](../../src/interaction/input_ledger.cpp#L331)（331–345、493–505）只从内存按期限移除，不看是否未结。
   若[同一分区](../../src/interaction/input_ledger.cpp#L207)仍有两条受理事件，[重建 508–537、559–593](../../src/interaction/input_ledger.cpp#L508)
   依次加入 A、B 后可报 `LedgerFull`，阻断④。上限 1 是验证条件，不是[默认的 4096 条、24 小时](../../src/internal/mira/interaction_coordinator.hpp#L529)，也不是新版预算。
3. **直接换成共享执行器，可能把等待搬进同一个池。** 若③中持有最后可用 worker 的调用同步等后继命令，而后继也需同一池，
   命令可能在期限内无法推进。超时后命令仍可能生效。需要先消除这类依赖等待，而不是增大线程数。发送 319–325（`99fea7e6:src/host/managed_conversation.cpp:319`） 还按引用捕获局部状态并立即 `.get()`；改成异步推进时要保证状态存活到结果被消费，不能只删等待。这不是已观测到的死锁。
4. **停止命令生效与设备已释放不是同一事实。** ⑤中另一个会话可指向同一桌面；若中断失败，命令成功仍不能证明按键已松开。
   Mirage `b160389f` 的 `desktop/environment/src/action_coordinator.cpp:76–103`、`runtime/service/src/runtime_service.cpp:4445–4447,4482–4489`
   可用于核对本方占用及释放，不能据此证明使用者已经离开桌面。

以上不是线上事故或发生率统计。新版验证应能刻意制造这些顺序，而不依赖恰巧发生竞态。

## 3. 处置结论与涉及规模

直接核对 9 个生产单元 **4,192 物理行**，含空行和注释。下表每个文件只归一行，非预计删除量，也不表示整文件照搬或删除。
对话装配与发送引用 [M43-01 的 2,510 行](conversation-cutover.md)，不再计入。置信度指结论的证据强度，风险指错误裁撤的影响。

| 处置与证据 | 直接规模 | 代替办法与误删影响 | 置信度／风险 |
| --- | ---: | --- | --- |
| MERGE 收件裁决；REMOVE 外层预约的独立拒重资格。§1①②、[账本](../../src/interaction/input_ledger.cpp#L297)、[原件](../../src/interaction/interaction_artifacts.cpp#L67) | 728 + 283 | 收件处统一检查身份与绑定，保留原件、摘要校验和写入不明的保护。交付日志仅证明操作。直接删摘要检查会放过同号改文；删交付证据会失去防重发依据 | 高／高 |
| SIMPLIFY 协调器和待投队列。§1③、[投递收尾 300–320](../../src/interaction/interaction_delivery.cpp#L300) | 693 + 353 | 将首次受理与后续任务推进拆开，内存待投仅为可重建视图；保留结果消费。不能用提交失败抹掉受理，也不另建持久队列 | 高／高 |
| SIMPLIFY [恢复 167–208](../../src/interaction/interaction_restore.cpp#L167)，保留现行授权检查 | 210 | 按未结事项从内部续办，去重期限不决定续办资格。直接重播可能重复操作；仅靠现有显式恢复会漏掉过期未结事项 | 高／高 |
| KEEP 串行命令和代次；REMOVE 私有执行器生命周期。§1⑤、[停止 284–318](../../src/runtime/runtime.cpp#L284)、[恢复 902–920](../../src/runtime/runtime.cpp#L902) | 1,163 | 保留控制排序、结果、恢复先观察；本次执行停止不写成逻辑撤约。借用外部 Kairo，不把某个会话的暂停当作共享设备已释放 | 高／高 |
| KEEP [计时回调退出确认 73–96](../../src/support/periodic_recovery_timer.cpp#L73) | 161 | 取消后仍等在途回调，避免自等；复用这种收尾行为，不为每类事项再建调度器。删除退出确认可能让回调访问已释放存储 | 高／高 |
| SIMPLIFY [观察通知](../../src/observation/observation_pipeline.cpp#L474)；KEEP [隔离回放](../../src/replay/replay.cpp#L51) | 507 + 94 | 保留异常计数、回收和读取记录；隔离慢回调，不让观察者决定业务进度。回放缺证据就报告缺口，不接真实模型、工具、渠道或可写业务状态 | 中／高 |

**关闭的交叉证据。** 对话关闭 145–178（`99fea7e6:src/host/managed_conversation_commitments.cpp:145`） 与收件共用锁，缓存成功或错误；
内部关闭 262–287、316–325（`99fea7e6:src/host/managed_conversation_open.cpp:262`） 先标记关闭，返回错误也清掉持有关系。仅据错误不能断言泄漏，
但重复取同一错误不能证明仍在收尾。结论为 SIMPLIFY（高置信／高风险，已计 M43-01）：只在实际收回后固定终态，未完成时能继续等待同一次关闭。

## 4. 新版如何组合这些行为

以下是[已确认的规划](../decisions/DEC-302-runtime-convergence.md)，不是新增 API、五个独立服务或对现行类的一对一保留。
运行协调统一承担串行控制、代次、取消与结果消费，不要求保留 `MiraRuntime` 和 `InteractionCoordinator` 两个架构实体。

1. **先收件。** 核权后按 Mira、认证来源、渠道及来源内 ID 查重，另核目的地、内容和引用。不同正文不能通过改用正文摘要作键变成新件。
   同键只能有一个首次写入者。为新件限量，先暂缓可能受影响的旧动作，写受控原件并建立耐久关联。确定未写解除本件限制，
   不明维持暂缓并查原件，已写由未分类记录接替。`receive` 到此只答已受理、明确拒绝或写入不明；拒绝不泄露其他人的原件。
2. **再推进，最后交接重新核权。** 任务和操作各用自己的身份。分类、更正、提交遭拒和迟到结果都不能改写首次受理。
   运行协调使相关受理与适配器真正接手操作在同一范围有先后，不能释放检查锁后再任意延迟调用。交接在先则只核原操作，
   受理在先则旧步骤等待分类；不持全局锁等模型、存储或网络。子工作、到期、工具和流程都不能绕开这一步。
3. **按事实续办。** 重开从未结受理和操作证据重建，核当前授权、代次、撤权、暂缓和真实效果；不重放旧命令。
   回收和重建对同一事实集须得出相同结论。未结不按去重期删除；已结仅在能识别过期重投时回收防重依据，否则容量不足明确背压。
   不为防重永久保留正文；补记、遗忘和可还原副本由 M43-04 审查。诊断只记脱敏标识、顺序、时间、结果及阻塞原因。
4. **统一执行资源，不合并所有业务状态。** 先让后继按完成结果有界推进，再移除内部执行器所有权。按[运行设计 §2](runtime-lifecycle.md)
   用 `submit_auto` 并消费 future，阻塞 I/O 用可解除的 worker，唤醒用 timer，高频控制用实时或低延迟路径。运行协调跟踪句柄，
   给停止、释放和必要写入留余量。关闭先停生产、协作取消并解除等待，再收控制、回调和工作，最后结清存储；外部非 worker 所有者最后 `shutdown(true)`。
   等待超时不算停止，未收回不允许重叠重开；只有外部效果待核且已有耐久依据时可关闭，重开不得重发。
5. **桌面空闲自动恢复。** 启动在既有授权内自主运行，按当前占用让出相关资源，不冻结无关工作。先封住新动作，再取旧控制释放证据。
   空闲通知或有等待工作时的有界复核唤醒，重新观察、核权、查效果后再行动；再次占用优先。不要求人工交还，不以超时推定空闲。

### M46-04a 落地：执行器归属

[内部 Runtime](../../src/internal/mira/runtime.hpp) 只借用已启动的 `kairo::Executor&`，不再接收线程、队列等执行器配置。
控制命令、任务、对外、决策和记忆共用该实例；调度指标反映整个执行器，不是单个 Runtime 的计数。
[关闭](../../src/runtime/runtime.cpp)时先停收新输入、消费控制命令，收回角色与任务后再收记忆工作，最后关闭本实例的串行上下文。
角色、任务或记忆尚未退出而等待超时，`finish_shutdown()` 返回未完成，不缓存终态；外部所有者可继续等待同一次关闭。已结算的业务错误不当作等待超时。
外部所有者在所有借用者关闭后才能关闭执行器。重开创建新的 Runtime，复用耐久身份，不复用上次的角色 worker 回调。
Kairo 在执行器关闭前保留 worker 注册信息；[角色](../../src/model/agent_role_runtime.cpp)、[任务](../../src/model/task_agent_runtime.cpp)及[记忆](../../src/context/memory_agent_jobs.cpp)回调不通过注册项延长旧业务对象的寿命。
这项验证只覆盖内部运行与重开，不代表唯一服务已能持久收件或对外发布，见 [M46 §2](../plans/m46-conversation-capability.md)。

### M46-04b 落地：同一部署的存储与重开

[ServiceStorage](../../src/host/service_storage.cpp) 是服务内部的存储所有者，不是宿主入口。
`data_directory/<agent_id>/` 以稳定身份分区；切换渠道不改变目录、Runtime 身份或记忆范围。
先独占 `goals.db`，再恢复 `artifacts/`、打开 `memory.db`、检查 `events/` 日志可恢复且可追加。
任何一步失败均返回错误并释放已取得的资源，不换成临时库，不删除先前的数据目录。

- 对外和决策共用部署约定服务，任务使用文件工件，记忆库引用同一工件库。四个角色使用同一事件日志，记忆整理按页持久化。身份分区键不表示外来消息的作者，见 [DEC-328](../decisions/DEC-328-managed-conversation-assembly-gate.md)。
- 记忆库及其伴随文件、事件日志分别按 `memory_bytes` 限制字节，`FileEventStore` 使用 `max_events=0` 配合正字节上限，不另设条数阈值。这不是整个目录的合计预算；达到局部上限会拒绝写入，不会自动按重要性清理到 70%。
- 先关闭并释放借用存储的 Runtime，再刷新日志、关闭记忆和目标库并释放句柄。刷新失败保留存储并报告错误，可重试关闭。最后才由外部所有者关闭执行器。

本项只在[角色集成测试](../../tests/m48/m48_role_integration_test.cpp)中装配；公开 `open` 不创建目录或打开存储。

### M46-04c 落地：四个角色共用部署目录，分别选模

[ServiceAgents](../../src/host/service_storage.cpp) 按 [DEC-328 修订](../decisions/DEC-328-managed-conversation-assembly-gate.md) 从 `ServiceConfig.models` 读取每个工厂的 profile 快照。每个角色按初始配置和保留的选择组装下一次请求，任务实例互不覆盖。对外、决策和任务共用工具基表，按角色形成各自视图；记忆仍只接收待整理的证据并返回结构化提案，不获得业务工具。共用模型不意味着共用上下文，也不意味着每次输入都调用四个角色。

[ModelGateway](../../src/model/model_gateway.cpp) 在请求通过上下文准入、准备派发时获取独立 provider。一次推理的尝试和追踪使用同一实例；每次发送前比对固定的 profile ID 和摘要，拒绝静默换源。见 [DEC-328](../decisions/DEC-328-managed-conversation-assembly-gate.md) 和[工厂约定](../api/managed-conversation.md)。

已初始化的 Runtime 先接记忆，再接任务，最后接对外与决策，因为恢复约定可能立即唤醒决策。失败由调用方沿原关闭顺序收回 Runtime；不新开执行器。测试显式提供短记忆时间窗和任务验证器；本项不替生产部署选时间策略、验证器、环境动作派发器或发布渠道。

### M46-04d：任务环境动作

[任务运行时](../../src/model/task_agent_runtime.cpp)在领取任务后，把该任务的会话和部署事件库交给[既有派发器](../../src/model/action_dispatcher.cpp)。认领撤回时，模型和平台共用的取消探针立即可见，不在环境锁内回调 Runtime。仅派发期间独占本运行时的输入交接，冲突明确返回不可用，不锁住推理和观察。

`ActionPrepared`、`ActionDispatchStarted` 持久确认后，适配器收到原动作号与观察纪元。模拟器在写入输入的同一临界区拒绝过期坐标；明确拒绝后由循环重新观察。`ActionReceipt` 是输入处置，不替代新观察下的效果与目标判断。见 [DEC-328](../decisions/DEC-328-managed-conversation-assembly-gate.md)。

## 5. 受限环境的拟议验收

只用新版，按[入口 §4](conversation-cutover.md)在 `open` 前完成隔离。先由 Mira Maintainers 构造可控顺序，再与 Mirage 集成者验证实际平台边界。
以下文件仅为以后改写测试的起点，不表示场景已经覆盖或通过。

| 构造条件 | 判据与参考测试 |
| --- | --- |
| 原件保存前、关联前、关联后回执丢失分别中断；并发同号同文及改文 | 无关联不报已收；不明只核对，恢复后至多一件；改文冲突。[账本原子性](../../tests/m29/m29_ledger_atomicity_test.cpp) |
| 上限 1，A 未结过期，尝试 B；另测 A 已结且渠道可判过期，回收后重开 | 前者保护 A 并明确背压，后者运行中与重开后均能查到 B，不复活 A。[账本](../../tests/m28/m28_input_ledger_test.cpp)、[重启](../../tests/m29/m29_restart_replay_test.cpp) |
| 阻塞模型，分别令更正先受理、操作先交接；丢发送回执 | 前者阻止旧操作，后者核对原操作、不补发；检查实际调用次序与次数。完整入口（`99fea7e6:tests/m37/managed_conversation_test.cpp:90`） |
| 受理后拒绝提交、任务抛错、池饱和、取消和关闭超时；延后回调退出 | 不丢受理与异常；停止不依赖被阻塞的后继；超时不重开，收回后可重开，外部其他借用方仍可用。[生命周期](../../tests/contract/runtime_lifecycle_test.cpp)、[排序](../../tests/stress/runtime_ordering_stress_test.cpp) |
| 入站与到期共享桌面；中断失败，重启仍有人用，空闲后又被占用 | 无释放证据不报已停；无关工作继续；空闲后自动重观察，最后交接前再次占用则不输出。[运行设计 §3.1](runtime-lifecycle.md) |
| 慢或抛错的观察者、回放缺失记录 | 主路径可推进，异常与缺口可见；真实调用和业务写入均为零。[观察](../../tests/m2/m2_observation_pipeline_test.cpp)、[离线回放和记录缺失](../../tests/m3/m3_replay_test.cpp) |

**UNKNOWN。** 渠道有效期、真实交接点与事后可查性、平台输入来源和空闲判据、饱和时控制余量均无本组实测结论。
Mira Maintainers 与 Mirage 集成者在对应路径开放前以平台记录及受限联验证明；证据不足时按上述限制处理，不增设兼容层。
本组不选新存储、队列或调度器，不提出 Kairo 缺口。任务编排、记忆清理和效果核对细节分别交 M43-03、04、05。

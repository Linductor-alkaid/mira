# 记忆收敛：什么可以再想起，什么必须继续做

> 状态：Accepted · 版本：1.12 · 更新日期：2026-12-31 · 负责人：Mira Maintainers
>
> 工作项：[M43-04](../plans/m43-convergence-plan.md) · 决策：[DEC-304](../decisions/DEC-304-memory-convergence.md)
>
> 已确认依据：[基线 I-04、I-05、M-01 至 M-07、G-02](product-requirements.md)、[记忆设计 §2–7](memory-continuity.md)、[运行收敛](runtime-convergence.md)、[任务收敛](task-convergence.md)

**如果甲说“以后用中文，下周一提醒我订餐”，Mira 写出了“好”，渠道却没有送到，应该留下什么？**
甲说过什么有输入证据；是否选择记住偏好另算。写出了答复不等于甲收到。周一是否执行取决于原决定及其成立条件，
不靠搜索“好”。这三件事可以共享来源，不能共用一个“本轮完成”标志。确认撤掉的是重复的历史装配和恢复调度，
不是判断这三件事所需的证据。

[B05-02b-5 至 7](../plans/b05-memory.md) 将任务结算观察、带引用的方法、动作提示和结构修复教训接入既有 Record 与任务召回。决策角色可从自我版本和目标所有者查询变化。[B05-02b-8、9](../plans/b05-memory.md) 已验证跨窗口属性与关系变化，以及从决策、内部消息到平台回执和核验的经历。详见[来源与限制](memory-continuity.md)。[B05-03](../plans/b05-memory.md) 已核对多消息合并、候选竞争及模型实际收到的内容。[B05-05l 至 n](../plans/b05-memory.md#b05-05l) 已核对回看登记与清扫交错、多次注入的同源清理、迟到写入和未结交付补记。[B05-05o、p](../plans/b05-memory.md#b05-05o) 已核对同源自述偏好、选记摘要、持久候选、索引重建及独立提醒。需要已删条件的对照由受控决策保留待办，不发送。

**实施进度**：[M48-05](../plans/m48-agent-architecture.md) 已接通事件来源、已结束阶段的后台整理与评分、补记和跨角色召回；[M46 §2.16](../plans/m46-conversation-capability.md) 已验证正式服务重开召回。[时间扫描](../api/managed-conversation.md)默认关闭，窗口和扫描间隔均为正才启用，不影响已结算任务的自动补记。遗忘清扫默认每小时触发。[B05-02a](../plans/b05-memory.md) 已撤 Mira 的部署者专属偏好链，未迁移旧记录，未改 Mirage。[B05-02b-2](memory-continuity.md#2-一条消息可以留下几件事m-01m-02) 由决策智能体修订自我，普通交谈和到期决策共读当前版。[B05-02b-2a](../plans/b05-memory.md) 已删除宿主人格配置、送审及模型注入。[B05-05](../plans/b05-memory.md) 已验证未选记来信清扫中断后重开补删；[B05-06](../plans/b05-memory.md#b05-06b) 已核对 SQLite 回收过程的文件硬上限、峰值、失效顺序与缺分背压，并经正式入口验证容量回收与中断续写。[06e、06f](../plans/b05-memory.md#b05-06e) 补齐跨窗口续评、保护范围阻塞和恢复后的 S09 受控验证。暂缓接入真实自身情绪。下文 §1–3 是旧版审计和当时的裁撤规划，§4–5 的联合服务验收、全局配额和其余边界仍须按 B05-07 验证。

## 1. 静态事实：两个入口实际装了什么

版本同[入口差异 §1](conversation-cutover.md)：Mira `99fea7e6`、Mirage `b160389f`。完整入口指非 `dispatch_only`
的 `open + receive`，不等于现役 Mirage 的普通消息路径。以下为代码可达条件，未观测部署流量。

- **完整入口。** 打开 165–220（`99fea7e6:src/host/managed_conversation_open.cpp:165`）连接事件、检查点、附件、记忆、社会目录和历史索引。
  持久记录分页已开；自动召回组只有 `Episode` 与 `EnvironmentFact`，各 4 条、4096 字节。
  [工作绑定 93–104](../decisions/DEC-335-remove-interaction-memory-path.md)给出 User 和 Session；[分组查询 390–419](../../src/context/memory_agent_jobs.cpp#L390)仍受范围约束。
  入口 899–949（`99fea7e6:src/host/managed_conversation.cpp:899`）还单独取历史、装社会工具、有条件地读约定。两组不等于只有两类内容，也不证明世界图已接入。
- **Mirage。** `integration/mira/src/model_layer.cpp:1815–1879` 把宿主历史转成 `settled_history`，有 `learning` 时再召回偏好；
  `workflow_learning_store.cpp:388–458` 有本地身份才另建按 `memory_user_scope` 读取的服务，绑定使用回执。
  有记忆服务和产品会话标识时还绑定社会工具。调用的是 单轮路径 779–791（`99fea7e6:src/host/managed_conversation.cpp:779`），
  临时索引 261–354（`99fea7e6:src/host/dialog_history.hpp:261`）按传入历史重建。**可同时读取不证明同一偏好每次双写。**
- **历史有两种来源。** 完整入口推进持久索引 910–917（`99fea7e6:src/host/managed_conversation.cpp:910`），
  按会话取最近和相关候选 101–123（`99fea7e6:src/host/dialog_history.hpp:101`），再按事件号补取原话 142–184（`99fea7e6:src/host/dialog_history.hpp:142`）。
  [事件投影 35–79](../../src/model/conversation_log.cpp#L35)能从事件正文取出发言。这不是按社会对象统一检索的证明。

| 六类内容 | 当前能看到的读写与边界 | 新版保留的责任（已确认目标，不是现状） |
| --- | --- | --- |
| 人格与自我 | 可选绑定 290–311、414（`99fea7e6:src/host/managed_conversation_open.cpp:290`）给普通与到期网关同一提供者；旧目录（`99fea7e6:src/model/agent_persona.cpp:44–73`）核对当前修订 | 两处使用同一自我；当前配置不等于人格变化史，也不能由发言人偏好改写 |
| 经历 | [确定性整理 42–75、202–218](../../src/context/memory_consolidation.cpp#L42)用结算事件生成 `conversation answered` 或任务完成候选 | 普通事项由记忆角色选记，实际社会效果必记；用操作结果核对对象、目的和结果 |
| 社会对象 | 工具选择 520–530、533–560（`99fea7e6:src/host/managed_conversation.cpp:520`）把两种偏好选择都交给当前发言人的 `speaker.retain`；[目录 900–932](../../src/storage/sqlite_social_directory.cpp#L900)按账号找对象并复查绑定 | 部署者参与交谈时也是社会对象；保留认证、对象映射、关系与证据归属，不另建 User 画像 |
| 世界知识 | [事实写入约束 111–142](../../src/context/world_fact.cpp#L111)及[按实体属性查询 1384–1434](../../src/storage/sqlite_memory_store.cpp#L1384)已有时态检查；自动召回不等于调用这条精确查询 | 复用状态与条件证据；有向图及转移执行留 M43-06，不能从命中推定眼前状态 |
| 目标 | 约定快照 936–949（`99fea7e6:src/host/managed_conversation.cpp:936`）读目标记录并提供决定工具 | 意向与约定持有当前决定及期次，记忆提供检索、上下文和变化查询；不复制可编辑目标或恢复历史建约 |
| 技能 | [恢复教训 27–61、65–92](../../src/workflow/workflow_recovery_memory.cpp#L27)检查工作流范围、验证等级和访问资格；不是普通消息的默认召回组 | 保留方法、提示、教训及流程定义；执行权和本次断点另属能力执行、任务推进，详审留 M43-06 |

## 2. 静态反例与推断：哪些旧判断不能直接沿用

### A. 偏好有两条身份路径，但两个工具名不是分界

旧偏好意图（`99fea7e6:src/context/memory_preference.cpp:77,191–214,302–310`）从认证主体构造 User 范围，按键值、版本提出变更。
旧提议工具（`99fea7e6:src/context/memory_preference_tool.cpp:8–11`）是 `memory_propose_preference`，要求人工评审；提议存储（`99fea7e6:src/context/memory_preference_storage.cpp:42–84`）读取独立证据。
完整入口的 `retain_preference` 选择当前说话人的陈述 68–113（`99fea7e6:src/host/dialog_social.hpp:68`），
和 `retain_social_preference` 分别复用[解析与原句核对 289–330](../decisions/DEC-335-remove-interaction-memory-path.md)，此处限回复风格与语言。
写入 233–244（`99fea7e6:src/host/dialog_social.hpp:233`）分别记录本人陈述与推断，不是两个身份。**推断：** 按 `preference` 名字整组删除会丢掉已接线的发言人证据。

社会召回 159–163、247–254（`99fea7e6:src/host/dialog_social.hpp:159`）对返回的断言按 `recorded_at` 降序取首条；世界事实查询则先按生效时间排序，
同一生效和记录时间有歧义会报出，最新值有效区间已结束时返回 `Expired`。**推断：** 若两条同范围断言都入选且记录顺序与生效顺序相反，
前者不能保证选到当前值。不是已复现的事故，也不能把世界事实 SQL 直接套到不同报告人的矛盾陈述上。

### B. 记忆工作已经运行，不等于有专责评分或知道送达

1. 完整入口传空 `MemoryAgentProcessor`。[任务 541、631、670](../../src/context/memory_agent_jobs.cpp#L541)仍执行确定性整理；
   [另一模型路径 293–321](../../src/context/memory_agent_model.cpp#L293)另建任务、会话、路由和网关。存在工厂不证明完整入口调用了它，更不是已接入记忆角色评分。
2. 模型执行后 1013–1037（`99fea7e6:src/host/managed_conversation.cpp:1013`）按有无答复处理发言人信息，先于渠道发送 320–345（`99fea7e6:src/host/managed_conversation.cpp:320`）。
   `if (sent)` 判断返回是否有值；派发 419–446（`99fea7e6:src/host/managed_conversation.cpp:419`）能返回 `NotSent` 或 `Uncertain` 的正常回执。
   因此有服务时这些结果也能走到 `Record` 请求，不能据此认定已送达；约定登记 1072–1094（`99fea7e6:src/host/managed_conversation.cpp:1072`）另核对交付状态。
3. [记录取页 461–469](../../src/context/memory_agent_jobs.cpp#L461)按工作会话、任务和快照边界读取，交付则有独立日志键 189–195（`99fea7e6:src/host/managed_conversation.cpp:189`）。
   [整理 670–708](../../src/context/memory_agent_jobs.cpp#L670)先写目标、使快照失效，再保存页位置；[恢复 129–144](../../src/context/memory_agent_record.cpp#L129)读进度。
   **推断：** 中断后旧位置不能证明未写，结算候选不证明已送达。也不能因回复未送达就否定甲确实表达过偏好。

### C. 去重时限在两个文件中有七处判断，不只卡重启扫描

完整入口传同一事件库并打开持久分页，满足[补记能力判断 216–218](../../src/context/memory_agent.cpp#L216)。
[提交 565–572](../../src/interaction/interaction_coordinator.cpp#L565)有附件和该能力时装完成回调；[初始化 94–119](../../src/interaction/interaction_coordinator.cpp#L94)重建账本后尝试修复结算。
这段修复已接线，不是下面的可选组合轮询。

| 静态路径 | 已过 `window_expires_at` 时 |
| --- | --- |
| [首次完成 134–158](../decisions/DEC-335-remove-interaction-memory-path.md) | 尚无 `frame->settlement` 时可直接返回成功，不调用 `persist_memory_settlement` |
| [在线投影 251、重建 292、332](../decisions/DEC-335-remove-interaction-memory-path.md) | 分别跳过在线更新、过期候选及读取事件后已过期的原输入 |
| [发现 382、410](../decisions/DEC-335-remove-interaction-memory-path.md)和[续办 511–518](../decisions/DEC-335-remove-interaction-memory-path.md) | 扫描前后两次过滤，即使已知任务也会明确拒绝续办 |

[默认窗口 529](../../src/internal/mira/interaction_coordinator.hpp#L529)为 24 小时，普通收件 181（`99fea7e6:src/host/managed_conversation.cpp:181`）有 90 秒期限。
**推断：** 对普通轮次更直接的反例是送达后断电、隔天重开。跨窗才完成是通用完成回调的边界例，不声称普通轮次正常能跑一天。
只改最后一处既找不回被跳过的工作，也不能补建从未保存的依据。

[组合恢复 43–67](../plans/m47-task-convergence.md#M47-01)分别启动记录、技能提示、世界事实轮询，
[外层 12–28](../plans/m47-task-convergence.md#M47-01)再装承诺发现；[清扫接口 488–510](../../src/runtime/context_memory_supervisor.cpp#L488)由调用者调度。
所查两仓入口未见启动这些组合宿主或调用这两个清扫接口。完整入口确有到期恢复 243–251（`99fea7e6:src/host/managed_conversation_commitments.cpp:243`），
不能以此推定记忆清扫已启动，也不据此判定所有下层恢复函数不可达。

### D. 使用回执、删除回执和文件预算各自只覆盖了一部分

- **续期。** [网关 410–437](../../src/model/model_gateway.cpp#L410)按入选记录和响应状态生成回执，入口 998–1029（`99fea7e6:src/host/managed_conversation.cpp:998`）暂存后写回。
  [使用表 56–61、96–101](../../src/storage/sqlite_memory_usage.hpp#L56)更新次数和 `last_used`；[写入 1044–1054](../../src/storage/sqlite_memory_store.cpp#L1044)缺省按记录时间给期限，
  [查询 1487](../../src/storage/sqlite_memory_store.cpp#L1487)和[清扫 2925–2928](../../src/storage/sqlite_memory_store.cpp#L2925)看 `expires_at`。
  **推断：** 已返回但被裁掉的命中会漏计；只改生成回执的位置也不会自动改变上述到期判断。世界事实的业务有效期不能随遗忘续期一起延长。
- **遗忘。** [单项 459–496](../../src/context/memory_agent_forget.cpp#L459)及[范围 210–267](../../src/context/memory_agent_scope_forget.cpp#L210)有准备与完成记录，后者可清会话索引；
  [索引 1037–1072](../../src/storage/sqlite_conversation_index.cpp#L1037)按范围封锁、删除分段。[附件可擦 515](../../src/storage/artifact_store.cpp#L515)。
  `IEventStore::erase_payloads()` 现在清除最后一个 live memory provenance 不再引用的事件正文，同时保留事件身份、顺序、类型和路由元数据。SQLite 删除与文件重写不做伪原子化：先提交待处理行，再清理文件；失败可见并重试。
  **边界：** 事件元数据仍可用于定位和顺序恢复，但自然遗忘后不能从事件库恢复被清理的正文；仓外副本、备份和其他系统复制品仍不受 Mira 控制。
- **容量。** [事件默认 196](../../src/internal/mira/event_store.hpp#L196)为 100,000 条，[追加 629–652](../../src/storage/event_store.cpp#L629)可按条拒绝；
  [索引默认 19–26](../../src/internal/mira/sqlite_conversation_index.hpp#L19)为 128 会话、4096 分段，[写入 607–626](../../src/storage/sqlite_conversation_index.cpp#L607)检查累计数量。
  [工作和作业各 64](../../src/internal/mira/memory_agent.hpp#L275)则不同：[下一次准入 50–71](../decisions/DEC-335-remove-interaction-memory-path.md)会释放合格绑定，失败等情况保留。
  这是在用资源限制，不是只能记 64 件事；未结工作长期占槽仍有挤占风险。
- **字节。** §1 打开 `memory.db` 仅指定路径；[预算默认零 87](../../src/internal/mira/sqlite_memory_store.hpp#L87)，非零时创建
  [容量 VFS](../../src/storage/memory_capacity_vfs.cpp#L254)，并以主库、WAL、SHM、rollback journal 四类文件的实际长度求和。
  [B05-06b 至 d](../plans/b05-memory.md#b05-06b) 在 `apply()` 内先处理有效期限已过的记录与可清墓碑，随后按可比较的重要性升序回收。每项提交后复测至预算 70% 以内。模型选记缺分按页补评一次，仍缺分则保持可见并阻止按分淘汰。已存记录通过[记忆维护](../api/memory-agent.md#长期缺分续评)分批续评，补齐后在下一次准入时重新比较。新建受限库使用 `auto_vacuum=FULL`，旧非 FULL 库
  明确阻塞而不盲删。**边界：** 这仍不是 ArtifactStore、EventStore、目录或文件系统全局配额；完整服务联合验收和全局边界仍待 B05-07。

## 3. 裁撤规划与影响（M43 确认，实施进度见 B05）

按上文证据分组，选取 Mira 31 个实现单元共 **17,533 物理行**，含空行与注释。完整清单与复算见[计划验证脚本](../plans/m43-convergence-plan.md)。
这是受评议文件的规模，不是可删行数或全库覆盖率。前组已计入口、账本与目标等只引用；同组共用文件只计一次。
置信度指对取舍的把握，风险指直接修改的潜在损害，非生产事故概率。

| 证据与取舍 | 涉及行数 | 替代条件与可观察影响 | 置信度／风险 |
| --- | ---: | --- | --- |
| §1 MERGE 历史查询，REMOVE `recall_settled` 及宿主拼接 | 1,806；另见 Mirage `model_layer.cpp:1815–1879` 65 行 | 复用原话定位、最近和相关检索；索引只提候选。宿主不能再指定另一段上下文。撤前须用同一已核实对象跨渠道续谈，不能串人或泄露未送达草稿 | 高／高 |
| §2A KEEP 社会对象和原句依据，SIMPLIFY 两个选择工具 | 2,686 | 把直接解析和原句取证收成同一选择操作的两种取证方式；保留来源强弱、归属和冲突。不能仅按新记录时间覆盖 | 中／高 |
| §1、§2A REMOVE User 专属提议、审批和自动注入 | 967；另见 Mirage `workflow_learning_store.cpp:388–458` 71 行 | 失去旧键值审批和档案偏好注入。保留认证与授权核验、明确纠错的版本检查。共享解析函数不整文件删，旧偏好不迁移、不再注入 | 高／高 |
| §2B MERGE 记忆推理进共用 AgentLoop，KEEP 确定性核验 | 2,690 | 不保留专用模型装配或把每轮结算当作已选长期经历。去掉它们不能丢交付事实、来源核验、快照失效或补评资格 | 高／高 |
| §2C REMOVE 外层恢复装配与分类调度，MERGE 未结发现 | 1,430（其中两层装配 96 + 76） | 不再能由宿主分项启动。保留[按批取结果与错误 75–91](../decisions/DEC-335-remove-interaction-memory-path.md)、核验及进度；先证明无需活绑定和旧账本也能续办 | 高／高 |
| §1、§2D KEEP 擦除中断续办，SIMPLIFY 正文存放 | 2,270 | 含可遗忘原文的事件只持必要元数据和可失效的正文引用，不再另存不可单独清除的原文。忘后回放允许缺文，不能因清原话丢交付查证或独立约定 | 中／高 |
| §2D MERGE 到期与容量判断，KEEP 局部字节测量和请求限额 | 5,320 | [内容期限 370–427](../../src/context/memory_contracts.cpp#L370)按基线取舍；撤累计条数关卡须先有分批访问、写入背压和回收复测，不是把常驻容器改成无限大 | 高／高 |
| §1 KEEP 人格修订、世界事实和教训的专有核验 | 364 | 不把三者扁平化成无来源文本，否则会混淆自我、现场与方法。只复用核验，不因此冻结原存储和执行入口 | 高／中 |

**DEFER / UNKNOWN。** 暂不另建跨库事务服务、永久恢复日志或每类轮询器。§2B–D 给出了必须保留的证据，未证明需要独立基础设施。
是否能仅靠现有存储实现可失效正文、文件空间回收速度、仓外副本和实际积压量未知；不承诺安全物理覆写。
Mira Maintainers 在实施前列出所有可还原副本及计量文件，和 Mirage 集成者核定渠道可查证范围；按[基线 §8](product-requirements.md)再确认预算、周期、评分权重及缺项映射。

### B05-05 结论

本阶段只把已有记忆存储、整理和工件擦除路径接成同一自然遗忘闭环，不引入第二套定时器或恢复库。过期记录在召回时即时不可见，固定周期清理负责回收主记录、版本/索引、evidence artifact 及不再被任何 live memory record 引用的事件 payload；整理和 selection 恢复在写入前再次核对期限，阻止旧来源复活。压缩 projection 仅是历史工件登记，不是可绕过记忆有效期的第二份记忆记录。事件身份和必要诊断元数据保留，SQLite 与文件日志之间通过持久待清理队列表达非原子边界；仓外副本、备份和安全物理覆写仍是未覆盖项。

## 4. 替代顺序与失败边界

1. **先能找回事项。** 操作由能力执行确认，决定由意向与约定确认，记忆与知识持有选记、完整性和评分。
   以原来源、稳定分项及修订核对目标凭据；写入不明先查。已送达未登记只补原决定，已记未推进只补进度。
   未决交付允许记为“尝试，结果未明”，不能重发。保留最小未结依据，不依赖下一条输入、活绑定、游标或第二份全量历史。
2. **再统一读取。** 历史、目标和技能都走同一套对象、授权、来源、完整性和生效时间检查。被取代的值不回升，授权的变化查询另标历史。
   认知或行动检索按请求和事项版本确认一次命中后返回，确认失败不放行；候选、自动滑窗、诊断及回放不续期。
   记忆角色选记、整理、评分；仅欠评分仍可召回，缺必要来源不能发布。模型使用回执不再控制遗忘。
3. **在发布与清扫处核对同一来源。** 先让已失效内容不可读、旧工作不可写回，再逐处清原话、索引、摘要、向量、缓存、事件载荷、附件及恢复副本。
   不可分的共同载荷整段清，保留可独立成立的提醒；若必需条件被清则暂停，不擅自改约。未清完不能报完成。
   只留阻止旧来源复活所需的非正文依据。自然到期、授权擦除和持续禁令不共用永久封锁语义。
4. **最后用实测字节决定能否再写。** 固定周期结算，查询即时挡住已到期项。触顶先清已失效项，再按可淘汰事项分数从低到高分批回收、复测至不超过 70%。
   评分用稀有度、与 Mira 相关度和经历当时 Mira 自己的情绪，缺失不算零。不可比先有界补评；仍不可比、必要资料超目标或空间无进展则停按分删除、报告阻塞，仍做自然清理。
   必需证据也放不下时，在受理或不可逆操作前拒绝相应新工作。

按[记忆设计 §7](memory-continuity.md)由运行协调在启动、结果到达和 Kairo timer 唤醒时有界推进。有限任务用 `submit_auto` 并消费结果，长期阻塞用可解除等待的 worker。
拒绝、超时、取消、异常只报告已确认进度；迟到写重新核权。停生产、协作取消、回收 worker、结清有限任务，再由外部非 worker 所有者关闭。
诊断只留脱敏关联、阶段、缺口与字节数，回放不续期、不执行真实操作。不新增宿主维护命令，也不以此顺序要求双轨运行。

## 5. 受限验证方案（受控测试已通过，联合验收未完成）

Mira Maintainers 使用隔离数据和受控模型验证了角色在[消息批次开始时](memory-continuity.md)先切换上下文再召回的顺序。[B05-03](../plans/b05-memory.md) 用不含答案的来信验证了当前社会属性进入模型请求，未绑定来源和迟录的旧断言均未命中。后续已核对关系双端命中去重、两位发言人的独立查询、决策目标与普通记忆竞争。以请求号和选择摘要对照网关事件和受控模型收到的请求。五场景联合验收仍独立计数。真实渠道、物理掉电和仓外副本验证仍待执行。


| 反例与最小阅读集 | 必须看到的结果 |
| --- | --- |
| [历史索引](../../tests/m30/m30_conversation_index_test.cpp#L372)：甲换渠道、乙追问；普通答复与到期操作；先简答后改详答，再迟到旧证据 | 不选会话也能按授权续谈；乙不得见私聊，Mira 人格一致。当前值不倒退；未来值不抢先，新值失效不复活旧值 |
| [补记](../../tests/m48/m48_role_memory_recording_test.cpp)：分别未送达、未明、已送达；在完成前、送达后、目标写后游标前中断，跨窗无输入重开 | 对照渠道次数、原决定、期次和分项凭据。未明先查；无重复发送和重复登记；半项不召回，仅欠评分仍可见。另以短窗口验证首次完成跨窗 |
| [擦除恢复](../../tests/m30/m30_social_erasure_recovery_test.cpp#L280)：同源语言偏好与提醒，只清偏好；分别让补记先完成和后完成，重启并重建索引 | 各副本不能还原原话；换号旧来源被拒，新独立证据可学。独立提醒仍在，依赖被删条件时暂停；无持续禁令不封整段未来交谈 |
| [时态](../../tests/m30/m30_world_fact_test.cpp#L779)：同版重复返回、预算裁掉、候选、维护、回放、离线跨期限 | 只有合格返回续期且每请求每版本一次；事实有效区间不延长。到期即不可见，不等下一次清扫 |
| [容量](../../tests/m31/sqlite_memory_capacity_test.cpp#L118)与[生命周期](../../tests/m36/m36_memory_agent_lifecycle_test.cpp#L190)：跨旧数量阈值、低分新项与临期高分项并存，补评被拒、关闭重开、删行不缩文件 | 数量不单独封库；工作集有界。固定 Mira 状态只改对方语气不改情绪分量。核对实际字节和淘汰顺序，无法达标明确背压；必要事实保留，旧工作能续办 |

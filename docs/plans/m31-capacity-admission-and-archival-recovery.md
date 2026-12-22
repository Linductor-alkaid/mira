# M31：容量准入、自动归档与可恢复清理

> 状态：In Progress（已交付 M31-13 元数据；推进 MNT-MRG-08 工件与事件日志准入）
> 原范围 2026-10-28 随 [M28](m28-interaction-coordinator-first-stage.md)
> 一并登记；**跑前冻结待本里程碑立项时完成**，本文件当前只冻结范围边界与非目标）
> 负责人：Mira Maintainers
> 所属计划：[Mira 实施总计划](mira-implementation-plan.md)（承载
> [DEC-069](../decisions/DEC-069-bounded-capacity-and-forgetting-lifecycle.md)；
> 来源需求为
> [Issue #111](https://github.com/Linductor-alkaid/mira/issues/111) §6）
> 前置：M28 关闭（**已满足**，台账与注册表计入预算由 M31 验收）；
> [M30](m30-long-term-memory-integration.md) 关闭（**未满足**，M30-06 的价值信号是淘汰裁决的输入）；
> DEC-069 数值档位冻结（本立项完成）；
> [`EXE-20261028-001`](../executor_feedback/ledger.md) 的临时边界确定
> 建议发布点：非发布物；部署档位与有限容量契约的冻结锚点
> 更新日期：2026-12-01

## 1. 目标

2026-11-14：维护者明确授权 Mirage 需求的元数据首增量。
`M31-13`（Completed，Linux 元数据首增量）按 [DEC-116](../decisions/DEC-116-bounded-sqlite-memory-files.md)
冻结 SqliteMemoryStore 的独占文件总量接纳/预留/快照与重开语义；不提前关闭 M31-01～12
或宣称 Artifact/EventStore 与完整遗忘生命周期已交付。

验收（2026-11-14）：Mirage 下游工作树以相同公开头/实现构建并执行
mira_memory_capacity_contract_test（本仓库 tests/m31/sqlite_memory_capacity_test.cpp）。
Debug/ASAN/UBSAN/TSAN 均通过，TSAN 以 setarch x86_64 -R 执行；每配置 58 次检查，
独立 directory_iterator 文件长度测量与 snapshot 一致，满额拒绝、保留记录/幂等重放、
独占冲突、关闭/重开、擦除、无效预算与超限旧文件不截断通过。四配置完整下游矩阵
各 15/15（13 个业务测试和 2 个隔离 fixture），无 sanitizer 报告。Ubuntu 24.04.5
x86_64、GCC 13.3、CMake 3.28.3/Ninja。架构/平台边界/379 文件格式检查通过，移除
本次触及文件的陈旧 baseline 项，未新增例外。初版测试使用错误的宏返回类型、未设置
Episode 所需 Verified 等级，修正测试后重建；未把失败构建后的旧结果计入验收。
真实断电/磁盘故障、Windows、物理块峰值、跨 store 回收和 M31-01～12 尚未验收；
负责人 Mira/Mirage 维护者，待相应接口/目标设备就绪补跑。原始日志在下游本机
build/m15-persistent-<preset>-checked-build.log / -test.log。

同日分支 CI 首轮：Windows Debug 的容量测试在 open 返回 SQLITE_CANTOPEN，其余已完成
Linux/Android/sanitizer job 通过。文件白名单原用 std::filesystem::weakly_canonical
字符串，而 SQLite 使用原生 VFS 的 xFullPathname；改为复用原生 VFS 的文件名规范化，
同时保留原最终文件计量以拒绝符号链接。容量测试增加带 `.` 的原始路径写法；修正后的
本机 Debug 已重新构建容量/owner/Runtime Service 与服务程序，定向含隔离 fixture
5/5 通过，格式/架构/平台边界通过；其余本机矩阵与目标 CI 另行记录，首轮 Windows
失败不计为通过。下游日志 build/m15-native-vfs-debug-build.log / -test.log。

2026-11-19：[MNT-MRG-08](maintenance-2026-11-mirage-upstream-gaps.md) 为独占
FileArtifactStore 添加目录准入、按计划 descriptor 探测重开结算及校验后补写索引。
FileEventStore 在写入前检查事件条数和可选的日志字节预算。跨存储预留、引用保护、
分段回收和归档仍按 M31-01～12 跟踪。

把「持续交互」从「能一直聊」变成「**能一直聊且资源有界**」：

1. **总量有界**：所有持久化与驻留数据层纳入**一个**容量预算；按主体份额、
   软/硬水位、回收预留分层裁决。
2. **价值驱动的遗忘**：四层遗忘（召回降权 / 去重抽象巩固 / 有限归档 / 物理删除）
   各有触发与退出条件；淘汰序**冻结**且可重放。
3. **会话自动退出与归档**：完全结束的会话释放受管理名额并最终清理；
   仍有工具、未读结果、未结算更新或共享证据引用时**不能误删**。
4. **可证明回收**：分别报告逻辑删除、可重用空间与实际文件占用/峰值；
   回收失败与隐私删除**分别结算**。
5. **周期清扫宿主**：交付设计文档承诺但当前**不存在**的
   `Retention/GC | soft periodic timer` 宿主。

## 2. 范围与非目标

### 2.1 范围

- 跨层容量预算与准入裁决（总量 / 分主体份额 / 软水位 / 硬水位 / 回收预留）。
- **所有**无界 append-only 层的回收窗口：`memory_mutations`、`memory_erasure_log`、
  `memory_provenance`、`memory_scope_holds`、`FileEventStore.events.log`、
  `FileArtifactStore.manifest.log` 与 `tombstones/`、输入台账（DEC-068）、
  主体注册表投影、`ContinuationCache`、`ActionJournal` 驻留状态。
- 价值字段与**冻结淘汰序**（沿 WorldState 既有淘汰序形状，
  [`include/mira/world_state.hpp:331-340`](../../src/internal/mira/world_state.hpp#L331)）。
- SQLite 空间回收能力：`auto_vacuum=INCREMENTAL` + 定期 `incremental_vacuum`
  + WAL checkpoint 策略——**否则「回收」在磁盘上不可证明**。
- EventStore 磁盘日志分段与归档段回收；解除「内存索引满 → store 永久 `read_only` +
  `DataLoss`」的死锁（[`src/storage/event_store.cpp:392-397`](../../src/storage/event_store.cpp#L392-L397)）。
- ArtifactStore `manifest.log` 压实、tombstone 归档、启动时惰性/分批加载
  （当前启动**全量载入内存**，`:203-287`）。
- 会话退出生命周期（`Managed → Executable → Converging → Archivable → Archived → Purged`）
  与归档资格裁决。
- 保护集合与其**自身上限**。
- 周期清扫宿主（Executor timer + `submit_delayed` 重装链，保证不重叠与可取消）。
- 部署档位数值冻结（桌面常驻 / 移动端受限 / 受限嵌入式）。

### 2.2 非目标

- **不做** UI（Mirage 负责）。
- **不做** 无限记忆或永久保存全部原始经历的承诺。
- **不做** 用归档代替「忘掉」：归档**不**释放 Erasure Pending 的 hold，
  归档**不**被计为已遗忘（DEC-069 §7/X2）。
- **不做** 绕过 [AGENTS.md](../../AGENTS.md) 的 Executor 约束实现清扫调度。
- **不改** `third_party/kairo` 以掩盖集成问题。
- **不做** 模型介导的淘汰裁决：淘汰序必须**冻结且确定性**。

## 3. 设计与决策依据

- [记忆存储研究](../design/memory-storage-reference-study.md)与
  [维护计划](maintenance-2026-11-memory-storage.md)：核对全量事件驻留、4096 候选池、
  持久会话索引缺口，后续事件后端/迁移/基准须与 M31-02/05/06/09/10 协同；
  本轮召回修复和示例不构成容量治理或物理回收交付。

- [DEC-069](../decisions/DEC-069-bounded-capacity-and-forgetting-lifecycle.md)
  §1–§10（本里程碑的主决策）。
- [DEC-062](../decisions/DEC-062-memory-retention-sweep.md)——保留期清扫的窄接口、
  有界 pass、`more_pending` 收敛与 savepoint 回滚语义；**复用**而非重写。
- [DEC-058](../decisions/DEC-058-mutation-ledger-scope-binding.md)——台账 scope 绑定；
  本阶段补其**生命周期**。
- [事件与崩溃一致性设计](../design/event_artifact_crash_consistency.md)
  §5.3（引用与 GC）、§10（删除与 Replay 降级）、§11（背压、容量与故障）、
  §12（Executor 映射与关闭）、§14.2（副作用安全）。
- [Context 与 Memory 设计](../design/context_and_memory_design.md) §16.4、§17
  （保留期与 Executor 映射表——**本阶段首次让 §17 的 `soft periodic timer` 落地**）。
- [Core Curator 设计](../design/context_curator_design.md) §13（跨 store 擦除纪律）。
- Executor 反馈：[`EXE-20261028-001`](../executor_feedback/ledger.md)。
- [DeepSeek Super-agent 参考研究](../design/superagent_reference_study.md)
  （`M31-03`/`M31-05` 的机制输入：按 kind 的并发上限与退避、显式拒绝与延期语义、
  以及"无界 append-only 存储被上游自述为已知限制"的外部佐证；**执行机制不采纳**
  其自建队列与私有调度器，见该文第 7 节；采纳与否由各决策记录逐条冻结）

## 4. 冻结的契约语义（跑前冻结待立项）

本节**当前未冻结**。立项时必须回答并冻结：

1. 容量账本的**结构与计量单位**（按层的字节/条目口径）与**观测接口**。
2. 准入裁决的**错误语义**（新增 `CapacityExceeded` 之类的稳定错误码）与
   硬水位下的**有界背压**形态。
3. 价值字段与**冻结淘汰序**（含稳定 tiebreak）。
4. 保护集合的**成员判定**与**自身上限**（DEC-069 §4/P1–P5）。
5. 会话退出生命周期的**状态机**与**归档资格**的合取判定。
6. 跨 store 分步删除的**幂等键**、**墓碑语义**与**崩溃恢复**流程。
7. 三种度量的**分别报告**口径（逻辑删除 / 可重用空间 / 实际占用与峰值）。
8. 部署档位数值与**测量方法**（必须经目标设备验证，**未经测量不得**写入默认值）。
9. 周期清扫宿主的**调度形态**（`submit_delayed` 重装链）与**过载让步**策略。

## 5. 工作项（立项时细化）

- [ ] `M31-01` 立项与跑前冻结（含部署档位数值与测量方法）；
      分主体份额的**能力面已就位**——[DEC-073](../decisions/DEC-073-kairo-master-pin-subject-quota.md)
      已把 pin 升到 `78c6f557`（含 PR #223/#224 的上游未发布 master）；
      立项前仍须确认上游**正式 release** 已发布并完成复核改 pin
      （见 [维护计划](../plans/maintenance-2026-10-kairo-master-pin.md) `MNT-KAIRO-07`），
      以免长期停在未发布 commit 上。
- [ ] `M31-02` 容量账本、计量单位与跨层观测接口。
- [ ] `M31-03` 准入裁决、份额分配与硬水位有界背压；**分主体份额**经
      Executor 原生分桶实现（`set_subject_max_in_flight_tasks` +
      `kairo::subject(key)` 裸形态带键重载，上游 PR #224），并把受分桶约束的
      提交点**迁移到带键形态**（`submit_auto(kairo::subject(key), fn)`）；
      上游版本可用前按台账的嵌套预过滤过渡，版本可用后**移除**过渡层；
      分桶键使用**不可识别的派生标识**（上游 R-2 约定），不得用主体身份原文。
- [ ] `M31-04` 价值字段与冻结淘汰序。按 [DEC-195](../decisions/DEC-195-autonomous-memory-and-data-erasure.md)
      联合验证时间间隔、实际使用频次及最近使用时间、带证据的重要性、信息负载、冗余和保存成本。
      对话对象声明的重要性保留其来源，Mira 个体状态及已接承诺成为独立输入，按 DEC-196 交由 M37 提供。
      验收固定输入下排序可重放，并覆盖反复提及或仅命中索引、长期无使用、高重要低使用以及容量压力下的保护项。
- [ ] `M31-05` 无界 append-only 层的回收窗口与配额。
- [ ] `M31-06` SQLite 空间回收、EventStore 分段、ArtifactStore 压实与惰性加载。
- [ ] `M31-07` 会话退出生命周期、归档资格与自动归档。
- [ ] `M31-08` 保护集合与其上限。
- [ ] `M31-09` 周期自动维护与跨 store 分步删除（幂等、可取消、可恢复）。Mira 从状态与时间推进触发；
      受管宿主承载 Executor 调度，在没有对话时验证衰退、巩固和清理。管理擦除仍由独立授权入口结算。
      [M37-10](m37-independent-agent-and-delegation.md#3-工作项与验收) 消费 M31-04 的价值信号，
      负责 [DEC-202](../decisions/DEC-202-outward-and-task-conversations.md) 的逐轮上下文选择。
      退出模型请求与长期存储留存各自验收。
- [ ] `M31-10` 三种度量的分别报告与可证明回收验证。
- [ ] `M31-11` IVA 测试矩阵（`tests/m31/`）；分桶用例须在**真实提交路径**上断言
      「A 用满自身份额后 B 仍可接纳」，并区分「分桶拒绝」与「总量拒绝」
      （`subject_quota_exhausted_count` 与事件 `subject`）；
      另须逐主体断言 `admitted_total > 0`（上游 R-1 诊断面：
      份额已配置而该值为 0 即为键未流过接纳点），并检查事件与诊断输出中
      **不出现主体身份原文**（上游 R-2 脱敏约定）。
- [ ] `M31-12` 文档同步。
- [x] `M31-13` 独占 SQLite 文件总量准入和快照（Linux 下游限定增量，2026-11-14）。
      主线合流的旧库迁移与向量修复验证见 2026-11-19 记录及 PR #131。

## 6. 测试与退出条件

- [ ] 工作项与门禁全部勾选，验证记录落档。
- [ ] 覆盖 issue #111 的验收场景 8（容量长期收敛）与 9（安全归档/遗忘）。
- [ ] 小配额持续写入不同大小的事件/附件/记忆，越过软/硬水位，
      验证驻留/受管理会话数、归档总量、**实际文件占用与峰值**始终符合冻结预算。
- [ ] 保护集合满、磁盘满、回收失败**可见、有界**，
      **不以无限归档或删除计数代替资源测量**。
- [ ] 回收失败**不**解除 Erasure Pending 的 hold；归档**不**被计为已遗忘。
- [ ] 清理中崩溃/取消、原始证据过期、隐私删除后不复活、去重台账过期后旧请求
      不重复副作用——各有可复现用例。
- [ ] CI 全矩阵绿；受影响的决策/设计/API 手册/术语表/兼容性文档已同步。
- [ ] 未执行的平台测量保持未勾选并记录原因与补跑条件。

## 7. 风险与阻塞

- **依赖 M28/M30**：台账与注册表沿用 M28 实现，计量和预算充足性由 M31 验收。
  价值信号和显式擦除后的新世代分别依赖 M30-06 与 M30-09，见 [M30 验收](m30-memory-acceptance.md)。
- **Executor 缺口**：`EXE-20261028-001`（按主体份额准入）**上游已交付**——
  kairo PR [#223](https://github.com/Linductor-alkaid/kairo/pull/223) 合并入 master
  并关闭 [#222](https://github.com/Linductor-alkaid/kairo/issues/222)，
  且已随 `v0.7.3` 发布（2026-11-06 确认；当前 pin 快照已含该能力），
  Mira 未消费 → 台账状态 `Accepted`。
  期间按台账记录的嵌套预过滤临时边界过渡；迁移后**移除**该过渡层，
  改为直接使用原生分桶，**不得**与原生能力叠加。
  **不得**因此引入私有线程池或第二套调度器。
- **提交形态未迁移 = 配额不生效**：上游分桶键只在带键形态上被消费；Mira 现有
  11 处 `submit_auto` **全部是裸 lambda 形态**，不受分桶覆盖。只接入原生能力
  而不迁移提交形态，会得到一个**不约束任何实际提交**的配额。
  上游 PR #224 已提供裸形态带键重载 `submit_auto(kairo::subject(key), fn)`
  （`SubjectKey` 显式构造 ⇒ `submit_auto("key", fn)` 编译失败，
  杜绝键被静默错绑为 callable），迁移即每处前插一个实参。
  M31 另用 `admitted_total` 诊断面**逐主体**确认键确实流过了接纳点。
- **上游版本已发布**：含 PR #223/#224 的 `v0.7.3` 已发布（2026-11-06 确认，
  当前 pin 为其祖先，快照已含两项能力），Mira 未消费 → 台账
  `EXE-20261028-001` 状态维持 `Accepted`。版本面已就绪；M31 消费原生分桶
  并迁移提交形态前，分主体份额仍走台账的过渡边界。
- **迁移风险**：现网数据可能已超出新预算。必须提供迁移与清扫路径，
  **不得**在迁移中静默删除用户数据。
- **EventStore 只读死锁**：当前「内存索引满 → store 永久 `read_only` + `DataLoss`」
  是不可恢复状态，必须先解除，否则容量问题会变成停机问题。
- **磁盘可证明性**：SQLite 无空间回收 ⇒ 「回收」不可证明；
  该项**必须**与容量准入同批交付，否则不得宣称预算达标。

## 8. 验证记录

### 2026-11-16：CI 与嵌入式架构检查修正

232c9d1 的 Linux/Windows Debug/Release、Android 两 ABI 与 ASAN/UBSAN/TSAN job
全部通过；quality 的静态分析构建、格式、文档、SBOM、平台边界均通过，架构检查
拒绝 sqlite_memory_store.cpp 的文件规模。排查发现 check_architecture 用绝对路径
过滤 third_party/build，令 Mirage 嵌入式本地检查跳过所有源码，错误显示所有 baseline
已消失。此前“本地架构通过/移除陈旧项”的结果不能作为真实扫描证据。

改为相对 Mira 仓库根过滤，增加普通目录及 third_party/build 父目录的检查器回归：
自研源码必须被扫描、仓库内 vendor/generated 仍排除、真实规模违规必须检出。
人工恢复 be44e36 已存在的 sqlite_memory_store.cpp 规模基线，非新增豁免或提高预算；
该文件既有拆分债务仍保留。修正后直接运行检查器回归通过（3 种父路径），真实扫描
显示 16 项既有债务、0 stale、0 新违规。文档/SBOM/平台边界检查通过。CI 结果另记
Mirage M15-17；未把其他项目仍开放的设备/断电验收改为通过。


### 2026-11-19：M31-13 主线合流

以主线 `3c8b671` 为基线，移植旧 pin `2c42627` 的独占文件准入和嵌入式架构扫描。
合流保留主线的检索权重、向量生产者身份和 1.1 → 1.3 schema 迁移。新增回归从
旧格式数据库启用配额，检查迁移、重建向量、实际容量与重开后投影。SQLite 回滚结束后
恢复硬水位，让关闭时的 checkpoint 可以使用预留。

本地 Ubuntu 24.04.5 x86-64 / GCC 13.3 / CMake 3.28.3 的 Release 定向测试
6/6 通过。构建容量、SQLite、恢复及两个离线宿主示例后运行
`ctest --test-dir build/release --output-on-failure -R 'mira_(m14_recovery|m31_memory_capacity|m4_sqlite_memory|hybrid_retrieval_host_consumer|extraction_supply_host_consumer|architecture_paths)_test'`。
格式、文档、SBOM、平台边界、架构检查通过。主线矩阵见
[PR #131 Checks](https://github.com/Linductor-alkaid/mira/pull/131/checks)。
跨 store 回收、物理块占用和真实断电需由 Mira Maintainers 在相应接口与故障注入环境就绪后补验。

# M42：目标架构与职责所有权设计

> 状态：Completed · 更新日期：2026-12-21 · 负责人：Mira Maintainers
>
> 所属计划：[Mira 实施总计划](mira-implementation-plan.md) · 前置：[M41](m41-product-baseline.md) 已完成
>
> 建议发布点：经维护者逐组确认的目标设计，不发布二进制或宿主版本。

## 目标与范围

从[产品需求基线 1.0](../design/product-requirements.md)和 [DEC-294](../decisions/DEC-294-product-baseline.md)
出发，给出可以判断一项变更归谁、由谁推进、失败后还欠什么的设计。以[目标架构](../design/target-architecture.md)
为设计入口。六组设计已逐组通过维护者评议。对应决策
[DEC-295](../decisions/DEC-295-state-ownership.md)、[DEC-296](../decisions/DEC-296-host-intake.md)、
[DEC-297](../decisions/DEC-297-task-handoff.md)、[DEC-298](../decisions/DEC-298-memory-continuity.md)、
[DEC-299](../decisions/DEC-299-capability-effects.md)及[DEC-300](../decisions/DEC-300-runtime-lifecycle.md)
均已确认。本里程碑只关闭设计工作。

不在本里程碑提交实现、调整依赖策略、裁撤旧接口、迁移数据或切换 Mirage。设计确认后另行提出
存量差异、裁撤顺序、回退和实施验收方案。未定参数仍按基线第 8 节处理。

## 工作项与验收矩阵

每行是一组独立评议。复选框表示该组设计和反例已获确认，不代表产品已经运行通过。

| 工作项 | 交付与边界 | 文档验收：给出以下情形的明确答案 |
| --- | --- | --- |
| [x] `M42-01` | 目标架构第 1–5 节：职责、权威状态和读写关系 | 一次问候、周期报表、更正或中断后，能唯一指出谁可改变什么、谁不得重做什么 |
| [x] `M42-02` | [宿主入口](../design/host-intake.md)第 2–5 节：唯一契约与收件顺序（P、I-01、I-02） | 明确最小输入、受理结果、控制与观察；并列追踪忙时重投、写入不明、更正与提交竞态 |
| [x] `M42-03` | [角色、任务和执行交接](../design/task-handoff.md)第 2–5 节（I-03、G、W） | 追踪授权探索、改约、子结果未采纳、嵌套验证失败；区分决策、父执行和无推理推进 |
| [x] `M42-04` | [记忆、历史与未结工作](../design/memory-continuity.md)第 2–7 节（I-04、I-05、M、G-02） | 送达后断电、同源多事项、遗忘与补记相撞时，能说明每项的可见性和剩余依据 |
| [x] `M42-05` | [能力、权限与效果](../design/capability-effects.md)第 2–7 节（T、W、I-03、I-04） | 对比工具、模型和平台动作；追踪嵌套外发、撤权、局部编辑、流式截断与未决回执 |
| [x] `M42-06` | [生命周期、依赖与整体复核](../design/runtime-lifecycle.md)第 2–7 节（R 及全基线） | 说明 Kairo 路由、句柄、背压、接管、取消与关闭；逐项复核 35 条需求和 15 个场景 |

## 风险与退出条件

- 逻辑所有权不代表需要独立服务。每组标明复用依据、实际改变和不新增的设施，不用现有类名决定模块数。
- 不能把文档中的时序当作并发保证。跨存储中断、外部回执可核对性及旧数据归属若不明确，列明
  责任人与未解条件，不用“恢复时重试”代替协议。真实渠道能力由 Mira Maintainers 与 Mirage 集成者在接入前核实。
- 逐组记录结论，受影响的决策、术语与总计划同步；设计须经[阶段冻结协议](../project/stage_freeze_protocol.md)
  复核。全部组通过、无相互矛盾的状态写入权、未定事项有明确边界、文档验证通过，才可关闭 M42。

## 验证记录

### 2026-12-21 · M42-01 首组送审

- 环境：`refactor/architecture-convergence`，`99fea7e6` 上的文档工作树，Linux x86_64、Python 3.14.6。
  未改变生产代码、构建选项、依赖或配置。送审时尚未确认本组方案。
- 走读：问候不必登记目标；同一周期约定的两次唤醒不能创建两份本期工作；更正在提交前须能阻止旧动作，
  提交后须查证；答复已送达但登记中断与报表已送达但记忆中断，所需续接不同，均不得重发。
- 历史对照：丢失回执与撤权（`99fea7e6:tests/m37/managed_conversation_test.cpp:141`）、
  关闭、重开与重复输入（`99fea7e6:tests/m37/managed_conversation_test.cpp:305`）、
  分步受理（`99fea7e6:tests/m40/managed_turn_admission_test.cpp:61`）。仅用作故障场景来源，不据此保留旧接口。
- 在仓库根目录执行文档检查通过。验证链接、围栏、格式和需求编号引用，不验证运行行为。仅交付设计，
  未运行产品测试或设备联验；后续实施获准后由 Mira Maintainers 在唯一入口补做故障注入与 Mirage 联验。

### 2026-12-21 · M42-01 评议通过

- 维护者确认[目标架构 1.0](../design/target-architecture.md)及 DEC-295。四种角色同构、按需推进，
  五项逻辑职责按事实分配唯一写入权，不照搬原装配。补入记忆智能体的评分与整理职责；问候无需等待
  评分，已发生的社会行为仍必记。记忆工作中断不影响交付事实，也不增加常驻循环。
- 两项所有权确认：意向与约定是目标记忆唯一权威，记忆系统统一支持检索、上下文装配和历史变化查询；
  环境图及 Workflow 定义是长期知识，当前观察、本次路径和执行位置分开。首组仅验收设计，未改基线正文。

| 首组决策点 | 选择 | 被否备选 | 依据 |
| --- | --- | --- | --- |
| 状态所有者 | 按事实分五项写入权 | 各角色各持完整进度，改约时可能冲突 | 目标架构 §3 |
| 命令路径 | 角色按需决定，所有者核验；社会行为由对外角色发起 | 每条消息固定经过所有角色，增加无必要的推理 | 目标架构 §2、§3.2 |
| 派生视图 | 目标检索和历史引用同一组修订 | 另存一份可调度目标，可能重复派发 | 目标架构 §3.1 |
| 时序与幂等 | 分开核对期次、执行代次与操作 | 按对话重试，会重发已交付内容 | 目标架构 §4 |
| Kairo 路由 | 运行协调持有工作句柄，外部最终关闭 | 各角色自带调度和关闭路径，无法统一收回 | 目标架构 §5，细节留 M42-06 |
| 依赖登记 | 只确认逻辑所有权，未新增 include 或策略边 | 直接按五项职责建库，尚无依赖依据 | 目标架构 §2 |

### 2026-12-21 · M42-02 送审

- [宿主入口 0.1](../design/host-intake.md)及 DEC-296 送审时待确认。走读忙时重复、冲突与越权、写入丢回执、
  已收后拒绝执行、关停重开、更正先受理与旧动作先交接两种顺序。核对[输入账本](../../src/interaction/input_ledger.cpp#L297)
  与渠道交接（`99fea7e6:src/host/managed_conversation.cpp:406`），尚无真实渠道的迟到重投及交接证明。
- 与首组同一环境和工作树，仅改文档，无构建、依赖或架构策略差异。以下检查通过，不证明并发行为。
  未运行产品测试或设备联验：本组不含实现。获准实施后由 Mira Maintainers 按入口第 5 节做故障注入，
  再与 Mirage 集成者核对真实渠道。原测试仅为场景参照，未作为新接口的运行证据。

### 2026-12-21 · M42-02 评议通过

- 维护者确认[宿主入口 1.0](../design/host-intake.md)与 DEC-296。`receive` 只返回受理结果，不保留等待整轮
  回复的第二入口。接受分类前暂缓可能相关的旧动作，无关工作继续；已交接的按原操作查证。
- 维持第 5 节的后续联验要求。渠道的有效期、真实交接和未决效果查证能力未验证，设计通过不代表已切换 Mirage。

| 第二组决策点 | 选择 | 被否备选 | 依据 |
| --- | --- | --- | --- |
| 状态所有者 | 运行协调管理唯一受理事实 | 宿主另记受理，重启时判断分叉 | 宿主入口 §3 |
| 命令路径 | `open` 装配，`receive` 收件，渠道交付 | 同步等待整轮，无法及时递交更正 | 宿主入口 §2 |
| 派生视图 | 限权核对原件、进度和历史 | 通过查询重新执行或重发 | 宿主入口 §2–3 |
| 时序与幂等 | 先核原身份，相关范围内受理与不可撤回交接同序 | 等模型分类后才阻止，旧动作可能已提交 | 宿主入口 §3–4 |
| Kairo 路由 | 收件不等整轮；已收后调度受拒保留工作 | 提交失败让宿主重送，可能重复 | 宿主入口 §3、§5 |
| 依赖登记 | 只确认目标语义，无策略边变更 | 为兼容新增同步入口，重复装配 | 宿主入口 §5 |

### 2026-12-21 · M42-03 送审

- [任务执行 0.1](../design/task-handoff.md)与 DEC-297 送审时待确认。走读两次授权内探索、仅修改本期、领取结果后
  预算耗尽、内层观察／执行／验证失败及仅演练。分别追踪决定、实际派遣、判断依据和未决效果。
- 静态参照：[子结果唤醒父执行](../../tests/m34/m34_subagent_test.cpp#L8)、[父关闭超时](../../tests/m34/m34_subagent_lifecycle_test.cpp#L61)、
  [旧流程恢复请求](../../tests/m14/m14_recovery_test.cpp#L80)。不以旧测试推定新路径可达。
- `refactor/architecture-convergence`，`99fea7e6` 文档工作树，Linux x86_64、Python 3.14.6。M41、M42 复验及
  `git diff --check` 通过。仅文档无构建、依赖或策略变更；未运行生产测试、并发故障注入或设备联验。
  后续实现获准并接入唯一入口后，由 Mira Maintainers 与 Mirage 集成者依任务执行 §5 补验。

### 2026-12-21 · M42-03 评议通过

- 维护者确认[任务执行 1.0](../design/task-handoff.md)与 DEC-297。SubAgent 是受限的任务智能体，只派遣一层；
  允许确定性规则直接验收并采纳结果；允许同次父执行切换 AgentLoop 与 Workflow 时继续有效且资源不冲突的
  并行子工作。父执行真正结束仍须收齐全部子工作。
- 维持任务执行 §5 的后续联验要求。确认的是责任与交接条件，不是旧循环、派遣或 Workflow 已完成统一。

| 第三组决策点 | 选择 | 被否备选 | 依据 |
| --- | --- | --- | --- |
| 状态所有者 | 任务推进维护代次、必要结果与完成依据 | 让入口常驻负责，混淆跨期责任与单次执行 | 任务执行 §2–3 |
| 命令路径 | 任务按工作段选择方式，失败交回原任务一次 | 另设必经修复请求，重复探索判断 | 任务执行 §4 |
| 派生视图 | 分开观察委托、启动、领取与实际判断 | 用领取回执代替采纳，误报完成 | 任务执行 §3 |
| 时序与幂等 | 交接收回相关资源、核效果再观察；父结束收齐所有子工作 | 每次切换都取消无关工作，或重做未决动作 | 任务执行 §3–4 |
| Kairo 路由 | 运行协调管理句柄，有限推进用 `submit_auto`，阻塞用 worker | 子工作脱离父执行，无法确认收尾 | 任务执行 §5 |
| 依赖登记 | 只冻结交接语义，无新增依赖或策略边 | 按角色增设独立循环，重复生命周期管理 | 任务执行 §2、§5 |

### 2026-12-21 · M42-04 送审

- [记忆设计 0.1](../design/memory-continuity.md)与 DEC-298 送审时待确认。走读已送达未登记、未排入补记即中断、
  目标已写进度丢失、同源偏好擦除但提醒有效、已命中未入模及文件回收无进展。对照[补记窗口](../decisions/DEC-335-remove-interaction-memory-path.md)
  与[使用回执](../../src/model/model_gateway.cpp#L544)，区分代码事实与目标语义。
- 历史故障场景参照：[跨进程补记](../decisions/DEC-335-remove-interaction-memory-path.md)、
  [混合批次中断](../../tests/m30/m30_recording_batch_test.cpp#L219)、[单项擦除](../../tests/m30/m30_record_erasure_test.cpp#L195)、
  [更正与迟到召回](../decisions/DEC-335-remove-interaction-memory-path.md)。不作为新路径运行证据。
- `refactor/architecture-convergence`，`99fea7e6` 文档工作树，Linux x86_64、Python 3.14.6。M41、M42 文档复验和
  `git diff --check` 通过。仅文档，无生产、构建、依赖或策略变化；本阶段不含实现，未运行产品测试、故障注入或设备联验。
  后续实施获准并接入完整入口后，由 Mira Maintainers 与 Mirage 集成者依记忆设计 §7 补验。

### 2026-12-21 · M42-04 评议通过

- 维护者确认[记忆设计 1.0](../design/memory-continuity.md)与 DEC-298。事实完整而仅欠评分不阻止召回；
  不能安全拆分的共同载荷允许整段清理，独立有效事项保留，失去任务必要条件时不擅自降格。
  评分故障导致容量取舍不可比较时，允许有界补评，仍不可比则暂停按分淘汰并报告背压，自然过期照常清理。
- 评分参数、情绪状态来源与实际字节预算仍未定。维持记忆设计 §7 的故障注入与联验要求。

| 第四组决策点 | 选择 | 被否备选 | 依据 |
| --- | --- | --- | --- |
| 状态所有者 | 记忆与知识核对独立事项，目标只引用意向与约定的修订 | 可编辑的目标副本会产生第二条改约路径 | 记忆设计 §2 |
| 命令路径 | 按原操作、决定和选记依据推进未结工作 | 扫描未过期输入，越过去重期就漏记 | 记忆设计 §3 |
| 派生视图 | 合格检索返回即续期，半项和已忘来源不可见 | 依赖入模回执，遗漏预算裁剪前的命中 | 记忆设计 §4–5 |
| 时序与幂等 | 查写入凭据再续办，遗忘与发布排先后 | 按游标重做，可能复活已忘信息 | 记忆设计 §3、§5 |
| Kairo 路由 | 运行协调持句柄，有限分批、周期结算、阻塞工作分别受管 | 逐项计时或宿主独立轮询，重复调度 | 记忆设计 §6–7 |
| 依赖登记 | 仅冻结职责，未新增依赖或策略边 | 另建恢复服务，重复持有未结结论 | 记忆设计 §3、§7 |

### 2026-12-21 · M42-05 送审

- [能力设计 0.1](../design/capability-effects.md)与 DEC-299 送审时待确认。对照渠道契约（`99fea7e6:include/mira/managed_conversation.hpp:90`）、
  发送（`99fea7e6:src/host/managed_conversation.cpp:406`）与 Mirage `b160389f` 跟进交付、文件、模型及连续观察路径。
  尚不能证明现有适配器可在最后交接时与收件暂缓同序，列为相关副作用接入前的阻塞项。走读内层外发、
  确认中撤权、跨路线未决、分段缺口及双键截断。`MIRA-20261208-001` 仍为 `Open`。
- 既有场景参照：[原生工具](../../tests/m40/tool_catalog_test.cpp#L42)、[MCP](../../tests/m40/mcp_catalog_test.cpp#L20)、
  [流程换绑](../../tests/m40/workflow_catalog_test.cpp#L133)、[同步](../../tests/m3/m3_dialect_test.cpp#L498)和
  [流式思考](../../tests/m3/m3_sse_test.cpp#L363)。不以旧用例代替新契约验收。
- `refactor/architecture-convergence`，`99fea7e6` 文档工作树，Linux x86_64、Python 3.14.6。M41、M42 文档复验及
  `git diff --check` 通过。仅设计，无生产、构建、依赖或策略变化。未跑生产测试、并发故障注入、真实模型和
  设备联验；实施获准且接入唯一入口后由 Mira Maintainers 与 Mirage 集成者按能力设计 §7 补验。

### 2026-12-21 · M42-05 评议通过

- 维护者确认[能力设计 1.0](../design/capability-effects.md)与 DEC-299。能有界交接、正常取得可信效果依据但
  不能事后查询的渠道，允许首次执行，明确要求可恢复查证的任务除外。丢失依据后报告未决并阻止重复。
- Mirage 本机交付以指定接收方在授权内持久可读且有对应依据为准，不要求已读或另存历史。同一工作权限
  范围、同一对象、同一版本可证无缺口的完整分段读取等同全文观察，局部编辑不扩大或自动继承资格。
- 本次冻结不代表现有适配器已经满足交接条件，模型台账仍开放；验证条件同能力设计 §7。

| 第五组决策点 | 选择 | 被否备选 | 依据 |
| --- | --- | --- | --- |
| 状态所有者 | 能力执行核验资格、观察范围、消耗及操作回执 | 按工具或调用者各记效果，换路会重复 | 能力设计 §2–4 |
| 命令路径 | 对外角色发起社会行为，真实动作统一核权，适配器有界接手 | 展示时一次授权无法处理等待中撤权 | 能力设计 §2–3、§5 |
| 派生视图 | 按角色投影可用能力，交付凭真实依据，思考仅预览 | 用弹窗、模型正文或预览推断交付 | 能力设计 §2–3、§6 |
| 时序与幂等 | 交接与暂缓同序，未决按原操作查证，完整观察按对象版本核对 | 超时换渠道重发或按新版摘要继承全文资格 | 能力设计 §3–4 |
| Kairo 路由 | 运行协调持工作句柄，有限处理、阻塞等待和实时输入分路 | 在实时环等模型或用无主工作代发 | 能力设计 §5–7 |
| 依赖登记 | 复用工具管理与模型、平台专用协议，不新增依赖边 | 独立审批服务或强制所有路径包装为工具 | 能力设计 §2、§6–7 |

### 2026-12-21 · M42-06 送审

- [运行设计 0.1](../design/runtime-lifecycle.md)与 DEC-300 送审时待确认。§1 对照完整装配、Runtime 及 Mirage
  `b160389f` 的控制路径；§2–5 走读两个执行器生命周期、共享资源接管、关闭超时和保留未决效果的重开。
  §6–7 逐项核对 35 条需求和 15 个基线场景，未发现需要第二个状态写入方的情形。
- 既有用例参照：[关闭拒绝及自等](../../tests/contract/runtime_lifecycle_test.cpp#L141)、
  提交拒绝（`99fea7e6:tests/integration/executor_lifecycle_test.cpp:102`）、[子工作接管和关闭超时](../../tests/m34/m34_subagent_lifecycle_test.cpp#L8)、
  迟到命令结算（`99fea7e6:tests/replay/deterministic_replay_test.cpp:26`，不验证离线回放；离线行为见[回放测试](../../tests/m3/m3_replay_test.cpp)）。这些不是新入口的端到端证据。
- `refactor/architecture-convergence`，`99fea7e6` 文档工作树，Linux x86_64、Python 3.14.6。M41、M42
  文档复验及 `git diff --check` 通过；只读架构检查通过（11 个模块，16 条既有基线抑制，未刷新基线）。
  仅核对设计和静态依赖，没有生产、构建或配置变更。未运行产品测试、真实设备、并发故障注入或性能基准，
  由 Mira Maintainers 与 Mirage 集成者在实施获准并接入对应路径后按运行设计 §7 补验。

### 2026-12-21 · M42-06 评议通过与 M42 关闭

- 维护者否决跨重启保留桌面占用、必须手动交还的提案。按[运行设计 1.0 §3.1](../design/runtime-lifecycle.md)与
  [DEC-300](../decisions/DEC-300-runtime-lifecycle.md)，启动即在既有授权内自主运行，桌面按当前占用让出。
  同步修订[宿主入口 1.1 §2、§4](../design/host-intake.md)、[术语表](../project/glossary.md)与总计划。
- 确认关闭只结束本次运行，不取消已接任务、有效承诺、意向或未结记忆工作。允许本地工作已回收、
  外部效果仍未决但留有耐久依据时关闭。旧工作仍能输出或停止未获证实则收尾未完成，不能并行重开。
- S15 对照：运行中和重启后，人在操作都不抢桌面，人离开都不等新消息或手动恢复。恢复时再次占用、
  旧控制未释放或已撤权均不得操作。Mirage `../mirage/desktop/environment/src/action_coordinator.cpp:76–103`
  的 `busy`、`dirty` 只支持判断自身输入是否释放，不能证明用户已离开。输入来源、空闲判据与复核间隔
  由 Mira Maintainers 与 Mirage 集成者在桌面接入前按运行设计 §3.1、§7 联验。

| 第六组决策点 | 选择 | 被否备选 | 依据 |
| --- | --- | --- | --- |
| 状态所有者 | 运行协调跟踪共享资源限制与在途工作，平台提供占用和释放依据 | 按会话接管会漏掉使用同一设备的其他任务 | 运行设计 §2–3 |
| 命令路径 | 启动恢复自主权限，占用时让出，空闲自动唤醒，重新观察、核权后行动 | 必须人工恢复会搁置任务，启动即操作可能与人争用 | 运行设计 §3.1 |
| 派生视图 | 分开报告控制回执、输入释放、用户空闲和任务终态，回放只读 | 用一次成功回执代替实际停止或任务完成 | 运行设计 §3–5 |
| 时序与幂等 | 新占用阻断旧代次通知，未回收不算关闭，未决效果按原操作查证不重发 | 超时即重开或重放旧指令会造成重叠输出 | 运行设计 §3–4 |
| Kairo 路由 | 注入同一执行器，按工作类别保留句柄、按依赖回收，外部非 worker 最终关闭 | 各自启停或等待全局空闲会遗漏本地责任或阻塞无关工作 | 运行设计 §2、§4 |
| 依赖登记 | 复用 `memory_host` 装配与平台适配，不新增依赖边或策略例外 | 让 Core 检测具体平台输入会反向依赖宿主 | 运行设计 §5 |

六组均已通过。运行设计 §6–7 逐项追溯 35/35 条需求、15/15 个场景，未发现相冲突的状态写入权。
开放参数和补验责任见产品基线 §8 与运行设计 §7。M42 达到设计退出条件；未变更旧契约和生产实现，未启动裁撤或迁移。

`refactor/architecture-convergence`，`99fea7e6` 文档工作树，Linux x86_64、Python 3.14.6。M41、M42
复验及 `git diff --check` 通过，产品基线正文摘要不变。架构检查覆盖 11 个模块，16 条既有基线抑制，
无失效项或新违规。仅设计变更，未跑产品测试、并发故障注入、设备联验或性能基准；实施获准并接入相应路径后，
由 Mira Maintainers 与 Mirage 集成者按运行设计 §7 补验。

### 复验命令（仓库根目录）

```bash
set -e
python3 tools/check_docs.py .
python3 tools/check_architecture.py .
git diff --check
python3 - <<'PY'
from pathlib import Path
import re
base, design, plan, decision = [Path('docs', name + '.md').read_text() for name in (
    'design/product-requirements', 'design/target-architecture',
    'plans/m42-target-architecture', 'decisions/DEC-295-state-ownership')]
ids = set(re.findall(r'^\*\*([PIGMTWR]-\d\d)　', base, re.M))
assert len(ids) == 35 and set(re.findall(r'\b[PIGMTWR]-\d\d\b', design)) == ids
assert re.findall(r'^\| \[[ x]\] `M42-(\d\d)`', plan, re.M) == [f'{i:02}' for i in range(1,7)]
(intake, intake_decision, handoff, handoff_decision, memory, memory_decision,
 effects, effects_decision, lifecycle, lifecycle_decision) = [Path('docs', name + '.md').read_text() for name in (
    'design/host-intake', 'decisions/DEC-296-host-intake',
    'design/task-handoff', 'decisions/DEC-297-task-handoff',
    'design/memory-continuity', 'decisions/DEC-298-memory-continuity',
    'design/capability-effects', 'decisions/DEC-299-capability-effects',
    'design/runtime-lifecycle', 'decisions/DEC-300-runtime-lifecycle')]
assert re.findall(r'^\| \[x\] `M42-(\d\d)`', plan, re.M) == ['01','02','03','04','05','06']
accepted = (design, decision, intake, intake_decision, handoff, handoff_decision, memory, memory_decision,
            effects, effects_decision, lifecycle, lifecycle_decision)
assert all('状态：Accepted' in t for t in accepted)
assert '> 状态：Completed' in plan
master = Path('docs/plans/mira-implementation-plan.md').read_text()
assert re.search(r'^\| \[M42\]\(m42-target-architecture.md\).*\| Completed \|$', master, re.M)
assert re.findall(r'^\| \[DEC-(29[5-9]|300)\].*\| Accepted \| M42-(\d\d) \|$', master, re.M) == [
    (str(294+i), f'{i:02}') for i in range(1,7)]
assert {i for i in ids if i.startswith(('G-', 'W-')) or i == 'I-03'} <= set(re.findall(r'\b[PIGMTWR]-\d\d\b', handoff))
expected = {'I-04', 'I-05', 'G-02'} | {f'M-{i:02}' for i in range(1,8)}
assert expected <= ids and expected <= set(re.findall(r'\b[PIGMTWR]-\d\d\b', memory))
expected = {'I-03', 'I-04'} | {f'T-{i:02}' for i in range(1,6)} | {f'W-{i:02}' for i in range(1,7)}
assert expected <= ids and expected <= set(re.findall(r'\b[PIGMTWR]-\d\d\b', effects))
rows = re.findall(r'^\| ([PIGMTWR]-\d\d) \| [^|\n]+ \| [^|\n]+ \|$', lifecycle, re.M)
assert rows == re.findall(r'^\*\*([PIGMTWR]-\d\d)　', base, re.M)
cases = re.findall(r'^\| [^|\n]+ \| [^|\n]+ \| ([PIGMTWR]-\d\d[^|\n]*) \|$', base.split('## 8.')[1], re.M)
checks = re.findall(r'^\| S(\d\d) \| [^|\n]+ \| [^|\n]+ \| ([^|\n]+) \|$', lifecycle, re.M)
assert len(cases) == 15 and checks == [(f'{i:02}', c) for i,c in enumerate(cases, 1)]
assert set('、'.join(cases).split('、')) == ids
for text in (*accepted, plan):
    assert all(line == line.rstrip() for line in text.splitlines())
    assert len(re.findall(r'^# ', text, re.M)) == 1
PY
```

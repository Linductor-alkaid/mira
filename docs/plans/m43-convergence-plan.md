# M43：存量差异、裁撤与实施规划

> 状态：Completed · 更新日期：2026-12-21 · 负责人：Mira Maintainers
>
> 所属计划：[Mira 实施总计划](mira-implementation-plan.md) · 前置：[M41](m41-product-baseline.md)、[M42](m42-target-architecture.md) 已完成
>
> 建议发布点：维护者逐组确认的分批实施方案，不发布二进制或宿主版本。

## 目标与范围

把已确认的行为落实到现有调用点：哪些能力沿用、哪些职责合并或撤掉、如何在受限环境证明新版满足需求。
按 [DEC-301](../decisions/DEC-301-conversation-cutover.md) 完全弃用旧版，不做双入口、旧数据迁移或版本回退。
**本阶段只交付规划。** 不修改生产代码、测试、依赖、公开契约或数据，不切换 Mirage。
评议通过也不等于授权实施。未定产品参数按[基线第 8 节](../design/product-requirements.md)处理。

依据：[DEC-294](../decisions/DEC-294-product-baseline.md) 固定产品范围；[目标架构](../design/target-architecture.md)和
[DEC-295](../decisions/DEC-295-state-ownership.md)、[DEC-296](../decisions/DEC-296-host-intake.md)、
[DEC-297](../decisions/DEC-297-task-handoff.md)、[DEC-298](../decisions/DEC-298-memory-continuity.md)、
[DEC-299](../decisions/DEC-299-capability-effects.md)、[DEC-300](../decisions/DEC-300-runtime-lifecycle.md)
固定目标职责。出现矛盾先提交评议，不以现有实现反向修改基线。

## 工作项与文档验收

八组已全部确认（8/8）。**评议顺序不是实现顺序**，实施依赖以[分批实施 §2](../design/implementation-sequence.md)为准。
每组分别列出静态事实、推断和建议；标出版本、位置、可达条件、涉及规模、替代前提、功能损失、风险、置信度与未知项。
对跨组复用的实现只计一次，关联组引用原结论。无法确认真实使用量时不以引用数替代。

| 工作项 | 范围与依据 | 文档验收：必须能回答的反例或问题 |
| --- | --- | --- |
| [x] `M43-01` | [入口差异 §1–4](../design/conversation-cutover.md)及 [DEC-301](../decisions/DEC-301-conversation-cutover.md)：唯一入口与 Mirage 装配（P、I、G-02） | 直接换成 `open` 为什么仍可能打不开或送不出？七项旧公开调用各自保留什么行为，新版如何单独验证？ |
| [x] `M43-02` | [运行收敛 §1–5](../design/runtime-convergence.md)及 [DEC-302](../decisions/DEC-302-runtime-convergence.md)：受理依据、Kairo、并发、接管与回放（I-01、I-02、R） | 写入不明、排队拒绝、更正撞上交接、桌面占用后空闲、关闭后重开，谁能继续，谁必须停？ |
| [x] `M43-03` | [任务收敛 §1–5](../design/task-convergence.md)及 [DEC-303](../decisions/DEC-303-task-convergence.md)：四角色、统一循环、SubAgent、意向、承诺、到期及 Mirage `task.submit`（I-03、I-04、G） | 改约后旧期次或子结果迟到、到期需要实际工作而非发文本，哪条执行路径可用，谁还在重复决策？ |
| [x] `M43-04` | [记忆收敛 §1–5](../design/memory-convergence.md)及 [DEC-304](../decisions/DEC-304-memory-convergence.md)：六类记忆、上下文、历史、补记与恢复、遗忘和容量（M、I-04、I-05、G-02） | 送达后中断、原件去重期已过、事实被覆盖、旧副本可复现已忘内容时，哪些依据要留，哪些清除？ |
| [x] `M43-05` | [能力收敛 §1–5](../design/capability-convergence.md)及 [DEC-305](../decisions/DEC-305-capability-convergence.md)：工具与模型、五项基础工具、MCP、权限、`task.submit` 核权与交付（T、I-03、I-04） | 局部编辑后整写、撤权、发送不明如何处理？同步与流式怎样验收仍为 Open 的 `MIRA-20261208-001`？ |
| [x] `M43-06` | [流程收敛 §1–5](../design/workflow-convergence.md)及 [DEC-306](../decisions/DEC-306-workflow-convergence.md)：环境有向图、Workflow、技能、连续观察与旧 Mirage 入口（W） | 部分建模下怎样复用已知路径？嵌套时观察、执行或验证失败如何回到原任务而不新建循环？ |
| [x] `M43-07` | [安装契约与其余资产 §1–5](../design/asset-convergence.md)及 [DEC-307](../decisions/DEC-307-asset-convergence.md)：安装契约、遗漏调用路径与其余资产；平台桥、模拟器、示例、Miracle 旧装配（P-03、P-04） | 对照构建和安装清单补齐前六组未归属的实现；旧装配退役后仍须保留哪些平台能力，新版如何避免再开放旁路？ |
| [x] `M43-08` | [分批实施与受限验证 §1–5](../design/implementation-sequence.md)及 [DEC-308](../decisions/DEC-308-implementation-sequence.md)，对照[整体复核 §6–7](../design/runtime-lifecycle.md)：批次、依赖、受限验证与修复复验（全部 35 条需求、15 个场景） | 每批列前置、责任人、可执行验收、停止受影响操作及修复后扩大范围的条件。每条需求与场景均能找到验证位置或明确的阻塞项 |

## 风险与退出条件

- Mirage 是唯一现役宿主。先 Mira 后 Mirage，不为旧调用方保留适配、固定依赖或迁移验证。未授权清库。
  在 `open` 前限定测试对象、工具、设备、渠道与独立数据；有问题停相关操作、修新版、按原场景复验，不能直接上线。
- 旧版弃用不等于内部能力全部删除。按行为判定去留，不按名称、测试数或文件规模决定。不得把拟议验收写成已有运行保证。
- 全部组经维护者确认，跨组依赖、受限验证和失败处置可追溯，未知项有负责人及解除条件，文档检查通过，
  才可关闭 M43。后续实施仍须另行授权并按[阶段冻结协议](../project/stage_freeze_protocol.md)冻结门禁。

## M43-01 规划冻结（Accepted）

核对公开操作（`99fea7e6:include/mira/managed_conversation.hpp:235`）、[宿主入口 §2–5](../design/host-intake.md)及
[受限验证 §4](../design/conversation-cutover.md)。旧用法参照安装消费者（`99fea7e6:tests/consumer/main.cpp:150`）、
模型实例（`99fea7e6:tests/m37/managed_conversation_test.cpp:291`）、分步准入（`99fea7e6:tests/m40/managed_turn_admission_test.cpp:61`）、
到期确认（`99fea7e6:tests/m40/managed_tools_test.cpp:584`）与完整工具（`99fea7e6:tests/m40/managed_tools_test.cpp:744`）。
这些是以后改写测试的起点，不能证明新契约已可运行。

| 决策点 | 选择 | 不采用及原因 | 依据 |
| --- | --- | --- | --- |
| 状态所有者 | Mira 运行协调持有受理事实，渠道提供真实交付结果 | 宿主留存列表会移出旧轮次，不能作唯一受理依据 | 入口差异 §1–2 |
| 命令路径 | 仅 `open + receive`，Mirage 按新版重做 | 双入口延续宿主单轮编排 | DEC-301 |
| 派生视图 | 宿主按权限看进度和历史，工具由统一管理提供可用视图 | 窗口切换不能改变主体或决定可调用权限 | 入口差异 §2–3 |
| 时序与幂等 | 先可靠受理，再按原件与操作分别核对 | 整轮持锁拒绝更正；重放未决操作可能重复交付 | 宿主入口 §3–4、入口差异 §4 |
| Executor 路由 | 沿用外部所有者，Mira 负责内部句柄；具体路由由 M43-02 核对 | 不让 Mirage 先排模型工作再等持久化许可 | 生命周期 §2–4 |
| 依赖登记 | 本组仅文档，无策略差异；实施时复核新版安装面与契约版本 | 不能用新兼容库延续旧编排或让 Core 依赖 Mirage | DEC-301、M43-07 |

## M43-02 规划冻结（Accepted）

对照[收件 §3–4](../design/host-intake.md)、[运行 §2–5](../design/runtime-lifecycle.md)及[运行收敛 §1–5](../design/runtime-convergence.md)。
原件、命令与操作是不同事实。本组不定义任务策略、遗忘参数、平台授权协议或新公共类型。最小测试阅读集与反例见运行收敛 §5。

| 决策点 | 选择 | 不采用及原因 | 依据 |
| --- | --- | --- | --- |
| 状态所有者 | 运行协调持有原件受理，能力执行持有操作结果 | 交付预约不能证明收过原文，不能独立挡重投 | 运行收敛 §1–2 |
| 命令路径 | 收件在耐久关联后返回，后续由命令结果推进 | 同步等任务结果会混淆收件拒绝和已收后阻塞 | DEC-302 |
| 派生视图 | 待投队列和注册表从已存事实恢复 | 不再建持久队列；历史视图不等于活动任务 | 运行收敛 §1、3 |
| 时序与幂等 | 合并冲突校验；相关受理与实际交接排序，回收和重建一致 | 过期不等于已结，写了发送意图不等于已发送 | 收件 §3–4、运行收敛 §2 |
| Executor 路由 | 不要求保留两个旧类；保留串行控制，先消除占池等待后继，再统一借用外部 Kairo；运行协调跟踪句柄 | 直接换池可能耗尽推进资源；取消不等于已回收 | 运行 §2–4、运行收敛 §4 |
| 依赖登记 | 仅文档，无新增依赖或策略差异 | 不新增调度器或 Core 对平台的反向依赖 | DEC-300、DEC-302 |

## M43-03 规划冻结（Accepted）

对照[任务交接 §2–5](../design/task-handoff.md)、[任务收敛 §1–5](../design/task-convergence.md)。工作准入不等于外部收件，
子工作领取不等于采纳，答复和交付也不代替工作验证。最小测试阅读集与受限反例见任务收敛 §5。本组不增加宿主契约。

| 决策点 | 选择 | 不采用及原因 | 依据 |
| --- | --- | --- | --- |
| 状态所有者 | 意向与约定写决定与期次，任务推进写进度和子结果判断，能力执行写实际效果 | 不从答复事后反推安排，不让任务状态代表交付 | 任务收敛 §1–2 |
| 命令路径 | 唯一收件；内部到期和自主工作直接复核、进入任务推进 | 不伪造输入，不保留到期文本专用循环或宿主脚本入口 | DEC-303 |
| 派生视图 | 目标记忆、历史和进度按来源投影 | 领取、承诺回执都不能代表已完成工作 | 任务交接 §2–3 |
| 时序与幂等 | 修订关联原期次和未结操作，迟到结果仅补证，未完成的登记按原决定补齐 | 新版本号不自动产生新任务或重发资格 | 任务收敛 §2、4 |
| Executor 路由 | 运行协调持有句柄，timer 唤醒，有限推进用 submit_auto，长期阻塞走受管 worker | 不让父等待占用子工作所需资源，不以超时代替回收 | DEC-302、任务收敛 §4 |
| 依赖登记 | 仅文档，无策略差异；记忆、工具权限、流程分别交 04–06 复核 | 不增加服务、平台反向依赖或新的调度基础设施 | DEC-297、DEC-303 |

## M43-04 规划冻结（Accepted）

对照[记忆与历史 §2–7](../design/memory-continuity.md)、[记忆收敛 §1–5](../design/memory-convergence.md)。
本组不新增公共类型、错误或宿主维护命令，不冻结存储格式、具体文件清单、评分参数或周期。最小测试阅读集见记忆收敛 §5。

| 决策点 | 选择 | 不采用及原因 | 依据 |
| --- | --- | --- | --- |
| 状态所有者 | 记忆与知识核对事项、评分及失效；操作和目标分别引用能力执行、意向与约定的事实 | 不以结算答复证明送达或决定建约 | 记忆收敛 §1、2B |
| 命令路径 | 彻底删除 User 专属偏好路径和 Mirage 单独偏好服务，撤宿主历史拼接、组合恢复宿主和分类轮询；保留社会取证与分项续办 | 同名偏好不代表相同身份；分类轮询不能找回未保存的依据 | DEC-304、记忆收敛 §2A–C |
| 派生视图 | 历史索引仅提候选，事件正文用可失效引用，容量按纳入文件统一复测 | 擦除一个索引不能证明已清正文，单库计量不足 | 记忆收敛 §2D、3 |
| 时序与幂等 | 逐项按来源与修订查目标凭据；发布复核，先封旧来源再清副本 | 不把页进度、去重期限或入模回执当完成与续期标准 | 记忆收敛 §2–4 |
| Executor 路由 | 运行协调持有 timer、有限任务及可解除等待的 worker，消费结果并按序关闭 | 不依赖下一次收件释放进度，不为每项另设计时器 | 记忆收敛 §4、记忆与历史 §7 |
| 依赖登记 | 仅文档，无策略差异；实施前复核各所有者访问边界 | 不引入跨库恢复服务或反向依赖宿主 | DEC-298、DEC-304 |

## M43-05 规划冻结（Accepted）

对照[能力与效果 §2–7](../design/capability-effects.md)、[能力收敛 §1–5](../design/capability-convergence.md)。
本组只整理现有路径和替代前提，不新增公开类型、schema、错误或宿主命令。最小测试阅读集见能力收敛 §5。

| 决策点 | 选择 | 不采用及原因 | 依据 |
| --- | --- | --- | --- |
| 状态所有者 | 能力执行核对工具资格、观察范围、原操作及逐次消耗，平台约束实际资源 | 不以宿主会话或模型调用号定义工作身份 | 能力收敛 §1A、C、D |
| 命令路径 | 复用目录与协议，统一核权和原操作防重后撤两套局部派发表；按用途选模型，重试一处决定 | 不凭可见名单授权，不在放弃重试后按注册次序换源 | DEC-305、能力收敛 §2A |
| 派生视图 | 工具可见范围、交付状态、预算余量、独立预览分别取自授权、渠道凭据、逐笔记录和获选字段 | 拒绝返回不等于未执行，思考不等于答案 | 能力收敛 §1–2 |
| 时序与幂等 | 原操作单次交接，未决不重发，迟到仅补证；同一响应另查提案冲突 | 局部派发表不覆盖换路，累计预留不可整笔释放 | 能力收敛 §3–4 |
| Executor 路由 | 运行协调持有句柄；有限核验用 submit_auto，阻塞用受管 worker，连续控制用实时或低延迟路径 | 超时不证明未发，取消后仍需回收和结算 | DEC-302、能力收敛 §4 |
| 依赖登记 | 仅文档，无策略差异；平台经适配器提供操作，安装范围交 07 | 不引入第二套工具管理或宿主预算服务 | DEC-299、DEC-305 |

## M43-06 规划冻结（Accepted）

对照[任务交接 §4](../design/task-handoff.md)、[能力与效果 §5](../design/capability-effects.md)及[流程收敛 §1–5](../design/workflow-convergence.md)。
本组仅评议替代路径，未修改现有流程、公开命令和宿主。最小测试阅读集见流程收敛 §5。

| 决策点 | 选择 | 不采用及原因 | 依据 |
| --- | --- | --- | --- |
| 状态所有者 | 记忆与知识持有环境图、方法与定义版本，任务持有路线和嵌套位置，能力执行提供现场与效果 | 过去到达过不能证明当前仍在该处 | 流程收敛 §1B、4 |
| 命令路径 | 原任务内直接嵌套，确定性技能作为工具；撤技能别名、五策略选择和失败钩子 | 不让演练冒充实做，不在失败后逐层修复 | DEC-306、流程收敛 §1C–D |
| 派生视图 | 逐边核对条件，复用有效验证，按证据区分推导、真实转移和成功经历 | 起点读数不能判断全程，定义顺序不是实际轨迹 | 流程收敛 §1E、2 |
| 时序与幂等 | 先查原操作再续办；停止相关派发，三类失败仅交回一次 | 能重新观察不等于可以重做 | 任务交接 §4、流程收敛 §4 |
| Executor 路由 | 统一协调，有限计算、阻塞采集和低延迟动作分开管理 | 不让嵌套各层占池等子层，不以回包时间代替帧序 | 流程收敛 §1B–C、4 |
| 依赖登记 | 仅文档，无策略差异；Mirador 经平台适配器提供证据 | 不把具体识别实现引入核心，不增第二个流程运行入口 | DEC-299、DEC-306 |

## M43-07 规划冻结（Accepted）

对照[基线 P-03、P-04](../design/product-requirements.md)、[安装契约与其余资产 §1–5](../design/asset-convergence.md)。
本组不实际改包、导出、模块策略或宿主。验收阅读集及安装与源码两种消费方式见资产收敛 §5。

| 决策点 | 选择 | 不采用及原因 | 依据 |
| --- | --- | --- | --- |
| 状态所有者 | 平台持有真实资源，Mira 负责观察有效性与行动，长期环境图归记忆 | 旧规则历史不当作当前现场，适配器不建任务 | 资产收敛 §1C–D、§4 |
| 命令路径 | 宿主只用完整服务及必要的控制、查询和适配契约；撤独立装配示例 | 仅裁安装目录不约束源码接入 | DEC-307、资产收敛 §1A–B |
| 派生视图 | 保留场景投影、模拟器和离线摘要，撤独立时序规则引擎 | 规则命中不是实际动作，摘要不是准入 | 资产收敛 §1B–D |
| 时序与幂等 | 换源废止旧观察，恢复先重看；按新版原操作核对，不走旧身份 | 平台接收不能替代验证，旧发布不产生执行经历 | 资产收敛 §2、§4 |
| Executor 路由 | 外部所有者管理 Kairo，运行协调跟踪结果；撤 RuntimeBaseline | 不再为示例单独初始化和关闭执行器 | DEC-302、资产收敛 §1D、§4 |
| 依赖登记 | 本轮无差异；实施前核对导出、平台规则、头检查和链接依赖 | 不引入平台到 Core，不以隐藏必要链接依赖收窄契约 | 资产收敛 §4–5、DEC-307 |

## M43-08 规划冻结（Accepted）

[分批实施与受限验证 §2–4](../design/implementation-sequence.md)将前七组按依赖重排，给出最小阅读集、反例、责任和停止条件。
以[运行设计 §6–7](../design/runtime-lifecycle.md)核对需求和场景，按[基线 §8](../design/product-requirements.md)区分验证范围与待定参数。
本项只确认顺序和验收依据，不冻结未设计的接口，不开启实施。

| 决策点 | 选择 | 不采用及原因 | 依据 |
| --- | --- | --- | --- |
| 状态所有者 | 沿用五项职责，逐项核对受理、安排、执行、效果和记忆 | 不为跨批验收另建生产状态库 | DEC-295、分批实施 §1 |
| 命令路径 | 新版唯一契约，先验证 Mira 再接 Mirage | 不公开半套服务、旧装配或临时测试入口 | DEC-301、DEC-307 |
| 派生视图 | 对照平台接手和实际效果、服务记录、重开后的可见事项 | UI 去重或模型自报不能证明未重发 | 分批实施 §3 |
| 时序与幂等 | 能留证、拦截和回收后才试效果；不明先查原操作 | 清空未结再跑会掩盖重复派发 | DEC-302、DEC-304、DEC-305 |
| Executor 路由 | 有限、阻塞、周期与低延迟工作分类受管，外部所有者最后关闭 | 不用另一套调度器或超时冒充回收 | 运行设计 §2–4、分批实施 §2 |
| 依赖登记 | 仅规划，无策略变更；每批实施前冻结契约、策略差异和测试 | 不预设新增模块或刷新基线来消除违规 | DEC-308、分批实施 §5 |

## 验证记录

### 2026-12-21 · M43-01 首组送审

- 环境：`refactor/architecture-convergence`，Mira `99fea7e6` 上的文档工作树，Linux x86_64、Python 3.14.6。
- 在独立宿主仓只读核对 `git -C ../mirage ls-tree b160389f third_party/mira` 指向 `4044302c`；执行
  `git -C ../mirage grep -nE 'ManagedConversation|confirm_follow_up\(|Conversation::resolve_turn\(' b160389f -- apps runtime integration desktop platform`
  并沿调用点核对普通轮次、到期和工具投影。下方 Mira 检查不依赖兄弟仓。
- M41、M42、M43 各自的 Bash 检查通过。M41 基线正文摘要未变；M43 八项编号、首组提案状态、总计划索引、
  版本差异与 2,510 行统计核对通过。文档链接、围栏及 `git diff --check` 通过。架构检查 11 模块，
  16 项既有抑制，0 项失效，无新增违规，未刷新基线。以上均为静态检查，首组待维护者确认。
- 未改实现，未构建、未运行产品测试、故障注入、设备联验或性能基准。无新契约或新宿主组合可供实测。
  获准实施后由 Mira Maintainers 先验证隔离入口和安装消费者，再与 Mirage 集成者按入口差异 §4 补跑；
  性能要求如涉及具体预算，由对应批次在固定硬件及模型配置上另行验证。

### 2026-12-21 · M43-01 修订确认、M43-02 送审

- 维护者明确旧版完全弃用，拒绝保留旧组合及任何回退窗口。按此修订并确认 DEC-301 和入口 §3–4，
  同步 M43-07、08 的范围。DEC-302 和运行收敛 §1–5 仅送审，不进入 M43-03。
- 环境同上。只读走查完整服务、运行命令、账本和 Mirage `b160389f` 的桌面接管。下方脚本核对两组状态、
  决策索引、首组 2,510 行和第二组 9 个单元 4,192 行；两个恢复相关方法在指定路径仅见定义。
- M41、M42、M43 的 Bash 检查均通过，基线正文 SHA-256 仍为 `f8a9186f6db394189de6c3816118b29e6d1937f9f3a69ff4491f1d9626e52ae8`。
  链接、围栏、行尾和 `git diff --check` 通过；架构检查 11 模块，16 项既有抑制，0 项失效，无新增违规。
- 仅规划，未构建或运行产品测试、故障注入、平台联验和性能基准。新版尚未实施。获准实施且受限环境就绪后，
  由 Mira Maintainers 复验[运行收敛 §5](../design/runtime-convergence.md)的中断和饱和场景，与 Mirage 集成者
  核对实际交接、资源释放和空闲后自动续办。若声明性能预算，须在固定设备、模型配置下补测。

### 2026-12-21 · M43-02 确认、M43-03 送审

- 维护者确认合并收件裁决、保留按操作查证，以及不要求保留两个旧运行实体。冻结 DEC-302 和运行收敛 §3–4。
  任务收敛 §1–5 与 DEC-303 仅送审，未进入 M43-04。
- 环境同上。只读核对 `git grep -nE 'SubagentCoordinator|GoalCommitmentPoller::start|settle_follow_up_decision' 99fea7e6 -- src examples adapters`
  和 `git -C ../mirage grep -nE 'SubagentCoordinator|DurableMemoryRecovery|task\.submit' b160389f -- apps integration runtime desktop platform`，
  并核对完整装配、父子工作、建约、到期、期次恢复和宿主驱动。只说明所查路径，不推定部署使用量。
- M41、M42、M43 Bash 检查通过。正文摘要与上次相同；核对八项顺序、两组确认与第三组提案、三项决策索引、
  第三组 21 个实现单元共 10,023 行。链接、围栏、行尾与 `git diff --check` 通过；架构检查 11 模块，
  16 项既有抑制，0 项失效，无新增违规，未刷新基线。
- 未构建或运行产品测试、故障注入、宿主联验、性能基准：仅规划，尚无新版实现。获准实施且隔离环境可用后，
  Mira Maintainers 按[任务收敛 §5](../design/task-convergence.md)补验，和 Mirage 集成者联验当地规则、真实交付及旧入口不可达；
  如需性能结论，另在固定设备与模型配置下补测。

### 2026-12-21 · M43-03 确认、M43-04 送审

- 维护者确认仅按明确安排登记、保留按原决定补登记和日历能力，到期工作与当下任务共用推进，撤宿主独立任务编排。
  冻结任务收敛 §3–4 和 DEC-303；记忆收敛 §1–5 与 DEC-304 为提案，未进入 M43-05。
- 环境同上。执行 `git grep -nE 'schedule_(global_)?retention_sweep|MemoryRecoveryHost::start|window_expires_at' 99fea7e6 -- src/host src/interaction/interaction_memory* src/workflow/memory_recovery_host.cpp src/runtime/context_memory_supervisor.cpp`
  和 `git -C ../mirage grep -nE 'recall_preferences|record_preference_use|MemoryRecoveryHost|retention_sweep' b160389f -- apps integration runtime desktop platform`。
  沿调用点核对完成回调、启动修复、分页进度、偏好归属、事件载荷和清扫；不推定实际部署流量。
- M41、M42、M43 Bash 检查通过。基线正文摘要未变；第四组 31 个实现单元共 17,533 行，与前三组计量文件不重复。
  核对两个文件七处窗口判断、三组确认与第四组提案、四项决策索引。链接、围栏、行尾及 `git diff --check` 通过；
  架构检查 11 模块，16 项既有抑制，0 项失效，无新增违规，未刷新基线。工作树变更仅文档。
- 仅裁撤规划，无新版实现，未构建或运行产品测试、故障注入、设备联验或性能基准。获准实施且隔离条件具备后，
  Mira Maintainers 按[记忆收敛 §5](../design/memory-convergence.md)补跑，再与 Mirage 集成者核对渠道、跨身份隔离与副本清理；
  回收性能在文件清单和预算确定后用固定设备补测。

### 2026-12-21 · M43-04 确认、M43-05 送审

- 维护者确认彻底删除 User 专属偏好路径与 Mirage 单独偏好服务，撤销组合恢复宿主和分类轮询。冻结记忆收敛与
  DEC-304 的规划；能力收敛 §1–5 和 DEC-305 仅送审，未进入 M43-06。
- 环境同上。执行 `git grep -nE 'execute_loop_proposal|dispatched_|reasoning_content' 99fea7e6 -- src/model src/tool`
  和 `git -C ../mirage grep -nE 'remember_full|harness_view|mcp\.open|wait_for_resume' b160389f -- integration/mira/src runtime/service/src`。
  沿调用点核对工具目录、实际交接、局部改写、模型切换、预留释放和截断处理，不将静态反例视为线上事故。
- 依次执行 M41、M42 和本页 Bash 检查，均通过。基线正文摘要未变；核对前四组确认、第五组提案及五项决策索引，
  第五组 21 个实现单元 9,344 行与前四组计量文件不重复，核对同步和流式四处解析位置。链接、围栏、行尾与
  `git diff --check` 通过。架构检查 11 模块，16 项既有抑制，0 项失效，无新增违规，未刷新基线。
  `git diff HEAD --exit-code -- ':!docs'` 与 `git status -uall --porcelain -- ':!docs'` 无输出。
- 仅规划，无新版实现，未构建或运行产品测试、故障注入、设备联验或性能基准。获实施授权且隔离条件具备后，
  Mira Maintainers 按[能力收敛 §5](../design/capability-convergence.md)补跑，与 Mirage 集成者联验真实平台和渠道，
  性能另在固定设备和模型配置下补测。未访问反馈端点；`MIRA-20261208-001` 须由原报告宿主配合复验，仍为 Open。

### 2026-12-21 · M43-05 确认、M43-06 送审

- 维护者确认撤销两套局部工具派发防重集合，取消按注册顺序隐式换模型。按能力收敛 §3–4 和 DEC-305 冻结替代前提，
  保留响应内提案检查和明确的有限重试。流程收敛 §1–5 与 DEC-306 送审，未进入 M43-07。
- 环境同上。执行 `git grep -nE 'plan_navigation\(|set_navigation_context\(|set_navigation_world_facts\(|capture_conversation_trajectory\(' 99fea7e6 -- src examples`、
  `git -C ../mirage grep -nE 'set_navigation_context|set_navigation_world_facts|set_app_model\(|plan_navigation\(|capture_conversation_trajectory\(' b160389f -- apps integration runtime desktop platform`（宿主范围无匹配）及
  `git -C ../mirage grep -nE 'compile_agent_application_draft|AgentApplicationExperience' b160389f -- apps integration runtime desktop platform`。
  沿调用点核对装配、选路、连续采集、技能别名、失败接手与自动草稿；§2 是静态反例，不是实测事故。
- M41、M42、M43 的 Bash 检查均通过，基线正文摘要未变。核对五组确认、第六组提案、六项决策索引及
  第六组 17 个单元共 14,765 行；与前五组计量文件无交叉，合入第四组已计两文件后覆盖 `src/workflow/`。
  链接、围栏、行尾及 `git diff --check` 通过；架构检查 11 模块，16 项既有抑制，0 项失效，未刷新基线。
  `git diff HEAD --exit-code -- ':!docs'` 与 `git status -uall --porcelain -- ':!docs'` 无输出。
- 仅规划，无新版实现，未构建或运行产品测试、故障注入、设备联验或性能基准。获实施授权且隔离条件具备后，
  Mira Maintainers 按[流程收敛 §5](../design/workflow-convergence.md)补跑；再与 Mirage 集成者在固定桌面、识别及模型配置下验证帧序、动作间隔和实际推理成本。

### 2026-12-21 · M43-06 确认、M43-07 送审

- 维护者确认撤流程发布后经技能别名反调流程的路径，撤五策略选择、失败钩子及独立恢复编排。冻结流程收敛和 DEC-306；
  保留直接嵌套、确定性技能、正常分支及原任务一次接手。资产收敛 §1–5 和 DEC-307 送审，未进入 M43-08。
- Linux x86_64、Python 3.14.6，源码基准 `99fea7e6`。核对根构建、安装消费者、示例分支及平台调用；执行
  `git -C ../mirage grep -nE 'temporal_policy|ReactivePolicy|RuntimeBaseline|runtime_baseline' b160389f -- apps integration runtime desktop platform`（无匹配）、
  `git -C ../mirage grep -nE 'perception::VisualSession::create|vision.reset_source' b160389f -- integration/mirador/src` 和
  `git -C ../miracle grep -nE 'AndroidHostAdapter::create|make_shared<mira::AgentLoop>' 21e82a69 -- app/src/main/cpp`。
  后两项分别找到视觉源重置与创建、Android 旧桥与宿主装配。未将静态匹配当作运行证据。
- M41、M42、本页 Bash 检查通过，基线正文摘要未变。核对六组冻结、第七组提案和决策索引；四树 383 件 119,628 行全量去重，
  含另列的示例；193 个编译单元与根清单匹配，服务头传递引用含自身 43 个 Mira 头。链接、围栏、行尾和 `git diff --check` 通过。
  架构检查 11 模块、16 项既有抑制、0 项失效，未刷新基线。`git diff HEAD --exit-code -- ':!docs'` 与 `git status -uall --porcelain -- ':!docs'` 无输出。
- 仅规划，无新版实现，未构建、安装、运行正反向消费者、产品测试、设备联验或性能基准。授权实施且具备隔离环境后，
  Mira Maintainers 按[资产收敛 §5](../design/asset-convergence.md)补跑，再与 Mirage 集成者联验；Miracle 设备验证待重建后由平台维护者承担。

### 2026-12-21 · M43-07 确认、M43-08 送审

- 维护者确认撤宿主独立装配 SDK 与独立时序规则引擎，冻结资产收敛和 DEC-307。撤销范围含 17 个独立示例目标、
  RuntimeBaseline、`memory_chat --inspect-file` 旧装配及规则执行、历史与归纳晋升；保留平台观察、控制与必要链接依赖。
  仅确认规划。分批实施与受限验证及 DEC-308 送审，M43 仍在进行。
- Linux x86_64、Python 3.14.6，源码基准 `99fea7e6`。复看 `src/host/managed_conversation_open.cpp:441–448`
  和 `src/host/managed_conversation.cpp:165–178,319–339`，核对启动前隔离与交付、补记分项验证的依据。
- 执行 M41、M42 及下列 Bash 检查，核对七组冻结、一组提案与总计划索引，8 个批次前置均指向先前批次，
  15 个场景逐行对齐运行设计，需求并集为 35 项。基线正文 `tail -n +9 docs/design/product-requirements.md | sha256sum`
  仍为 `f8a9186f6db394189de6c3816118b29e6d1937f9f3a69ff4491f1d9626e52ae8`。文档、行尾和 `git diff --check` 通过；
  架构检查 11 模块、16 项既有抑制、0 项失效。`git diff HEAD --exit-code -- ':!docs'` 和 `git status -uall --porcelain -- ':!docs'` 无输出。
- 上述仅证实规划映射与静态检查。没有实施授权及新版，未构建、安装或运行消费者、产品用例、故障注入、设备或端点实测、性能基准。
  获准实施且隔离条件具备后由 Mira Maintainers 按[分批实施 §2–4](../design/implementation-sequence.md)补验；
  Mira 受限验证通过后与 Mirage 集成者联验，兼容台账另由原报告宿主在对应部署复验。

### 2026-12-21 · M43-08 评议通过与 M43 关闭

维护者确认八批实施顺序、依赖及失败处置原则，冻结[实施与验证方案 1.0](../design/implementation-sequence.md)与
[DEC-308](../decisions/DEC-308-implementation-sequence.md)。八组规划全部通过。方案 §2–4 列明各批前置、验收位置、
受限范围、失败复验和未知项责任。M43 达到规划退出条件；没有授权实施、清库、切换 Mirage 或上线。

`refactor/architecture-convergence`，源码基准 `99fea7e6`，Linux x86_64、Python 3.14.6。复跑 M41、M42 和下列
M43 检查：八组勾选、冻结标题、决策及总计划索引一致，八批依赖和 15 个场景逐行映射通过，覆盖 35 条需求。
基线正文摘要与送审记录一致。文档检查、`git diff --check` 通过；架构检查 11 模块、16 项既有抑制、0 项失效。
再次核对 `git diff HEAD --exit-code -- ':!docs'` 与 `git status -uall --porcelain -- ':!docs'` 均无输出。
仅规划验证，未运行新版构建、产品测试、故障注入、实机或端点复验和性能测量；实施获准且具备相应条件后，
由 Mira Maintainers 先验证 Mira，再与 Mirage 集成者联验，未定项及原报告宿主补验按方案 §4 执行。

### 复验命令（仓库根目录）

```bash
set -e
python3 tools/check_docs.py .
python3 tools/check_architecture.py .
git diff --check
git diff --exit-code 4044302c 99fea7e6 -- include src adapters examples CMakeLists.txt
python3 - <<'PY'
from pathlib import Path
from subprocess import check_output
import re
plan, report, decision, runtime, runtime_dec, task, task_dec, memory, memory_dec, capability, capability_dec, workflow, workflow_dec, assets, assets_dec, sequence, sequence_dec, master = [Path('docs', p).read_text() for p in (
    'plans/m43-convergence-plan.md', 'design/conversation-cutover.md',
    'decisions/DEC-301-conversation-cutover.md', 'design/runtime-convergence.md',
    'decisions/DEC-302-runtime-convergence.md', 'design/task-convergence.md',
    'decisions/DEC-303-task-convergence.md', 'design/memory-convergence.md',
    'decisions/DEC-304-memory-convergence.md', 'design/capability-convergence.md',
    'decisions/DEC-305-capability-convergence.md', 'design/workflow-convergence.md',
    'decisions/DEC-306-workflow-convergence.md', 'design/asset-convergence.md',
    'decisions/DEC-307-asset-convergence.md', 'design/implementation-sequence.md',
    'decisions/DEC-308-implementation-sequence.md', 'plans/mira-implementation-plan.md')]
assert re.findall(r'^\| \[[ x]\] `(M43-\d\d)`', plan, re.M) == [f'M43-{i:02}' for i in range(1,9)]
assert re.findall(r'^\| \[x\] `(M43-\d\d)`', plan, re.M) == [f'M43-{i:02}' for i in range(1,9)]
accepted = (report, decision, runtime, runtime_dec, task, task_dec, memory, memory_dec, capability, capability_dec, workflow, workflow_dec, assets, assets_dec, sequence, sequence_dec)
for text in (plan, *accepted):
    assert all(line == line.rstrip() for line in text.splitlines())
    assert len(re.findall(r'^# ', text, re.M)) == 1
assert all('状态：Accepted' in t for t in accepted)
assert '> 状态：Completed' in plan
assert re.search(r'^\| \[M43\]\(m43-convergence-plan.md\).*\| Completed \|$', master, re.M)
assert re.findall(r'^## M43-(\d\d) 规划冻结（Accepted）$', plan, re.M) == [f'{i:02}' for i in range(1,9)]
for i in range(1,9):
    rows = [r for r in master.splitlines() if r.startswith(f'| [DEC-{300+i}]')]
    assert len(rows) == 1 and rows[0].endswith(f'| Accepted | M43-{i:02} |')
files = check_output(['git','ls-tree','-r','--name-only','99fea7e6','src/host']).decode().splitlines()
paths = [p for p in files if re.fullmatch(r'src/host/managed.*\.cpp',p)]
def lines(p):
    return len(check_output(['git','show','99fea7e6:'+p]).splitlines())
assert len(paths) == 5 and sum(map(lines,paths)) == 2163
assert lines('include/mira/managed_conversation.hpp') == 347
units = ['interaction/'+p for p in ('input_ledger','interaction_artifacts','interaction_coordinator',
                                   'interaction_restore','interaction_delivery')]
units += ['runtime/runtime','support/periodic_recovery_timer','observation/observation_pipeline','replay/replay']
counts = [lines('src/'+p+'.cpp') for p in units]
assert counts == [728,283,693,210,353,1163,161,507,94] and sum(counts) == 4192
groups = [
    ('model','agent_loop conversation_loop conversation_continuation',2305),
    ('model','subagent subagent_child subagent_tool_session subagent_tools',1108),
    ('storage','goal_commitment_recording goal_commitment_model',1051),
    ('context','goal_calendar',92),
    ('storage','sqlite_goal_occurrence sqlite_goal_dispatch sqlite_goal_commitment '
               'sqlite_goal_calendar sqlite_goal_plan_query sqlite_goal_store',2958),
    ('storage','goal_dispatch_poller coordinated_goal_dispatch coordinated_goal_recovery',1966),
    ('interaction','task_completion task_admission',543)]
task_units = set()
for directory, names, expected in groups:
    batch = {f'{directory}/{name}' for name in names.split()}
    assert sum(lines('src/'+p+'.cpp') for p in batch) == expected
    task_units.update(batch)
assert len(task_units) == 21 and sum(g[2] for g in groups) == 10023
assert not task_units.intersection(units) and '10,023 物理行' in task
memory_groups = [
    (1806, 'host/dialog_history.hpp storage/sqlite_conversation_index.cpp model/conversation_log.cpp'),
    (2686, 'host/dialog_social.hpp storage/sqlite_social_directory.cpp storage/social_message_inference.cpp '
           'interaction/interaction_memory_intent.cpp'),
    (967, 'context/memory_preference.cpp context/memory_preference_storage.cpp context/memory_preference_tool.cpp'),
    (2690, 'context/memory_agent.cpp context/memory_agent_jobs.cpp context/memory_agent_model.cpp '
           'context/memory_consolidation.cpp context/memory_agent_record.cpp'),
    (1430, 'interaction/interaction_memory.cpp interaction/interaction_memory_settlement.cpp '
           'interaction/settled_memory_recovery.cpp workflow/memory_recovery_host.cpp host/durable_memory_recovery_host.cpp'),
    (2270, 'context/memory_agent_forget.cpp context/memory_agent_scope_forget.cpp '
           'storage/event_store.cpp storage/artifact_store.cpp'),
    (5320, 'context/memory_contracts.cpp storage/sqlite_memory_usage.hpp storage/sqlite_memory_store.cpp '
           'storage/memory_capacity_vfs.cpp'),
    (364, 'model/agent_persona.cpp context/world_fact.cpp workflow/workflow_recovery_memory.cpp')]
seen = set(paths) | {'include/mira/managed_conversation.hpp'} | {'src/'+u+'.cpp' for u in set(units)|task_units}
memory_units = set()
for expected, names in memory_groups:
    batch = ['src/'+p for p in names.split()]
    assert len(set(batch)) == len(batch) and not (seen | memory_units).intersection(batch)
    assert sum(map(lines, batch)) == expected and f'| {expected:,}' in memory
    memory_units.update(batch)
assert len(memory_units) == 31 and sum(n for n,_ in memory_groups) == 17533 and '17,533 物理行' in memory
for suffix, positions in [('',[382,410,514]),('_settlement',[136,251,292,332])]:
    source = check_output(['git','show',f'99fea7e6:src/interaction/interaction_memory{suffix}.cpp']).splitlines()
    assert [i for i,row in enumerate(source,1) if b'window_expires_at' in row] == positions
hits = check_output(['git','grep','-nE',r'resume_input\(|reclaim_expired\(',
                     '99fea7e6','--','src','examples','adapters']).decode().splitlines()
assert len(hits) == 2 and all('::' in h for h in hits)
capability_groups = [
    (2671, 'src/tool/tool_catalog.cpp src/tool/tool_module.cpp src/tool/tool_module_registry.cpp '
           'src/tool/tool_module_exposure.cpp src/model/tool_discovery.cpp'),
    (1595, 'src/tool/tool_module_mcp.cpp adapters/net/mcp_client_session.cpp '
           'adapters/net/mcp_http_session.cpp adapters/net/mcp_stdio_session.cpp'),
    (657, 'src/model/model_tool.cpp src/model/tool_executor.cpp src/model/action_dispatcher.cpp'),
    (1713, 'src/model/model_provider.cpp adapters/net/socket_transport.cpp'),
    (1110, 'src/model/model_gateway.cpp src/model/model_budget.cpp src/model/model_supervisor.cpp'),
    (1598, 'src/model/model_dialect.cpp src/model/model_chat_sse.cpp '
           'src/model/model_thinking_preview.hpp src/model/model_schema.cpp')]
capability_units = set()
for expected, names in capability_groups:
    batch = names.split()
    assert len(set(batch)) == len(batch) and not (seen | memory_units | capability_units).intersection(batch)
    assert sum(map(lines, batch)) == expected and f'| {expected:,}' in capability
    capability_units.update(batch)
assert len(capability_units) == 21 and sum(n for n,_ in capability_groups) == 9344 and '9,344 物理行' in capability
for unit, anchors in [('model_dialect', {764:'message->find("reasoning_content")', 825:'if (response.output.empty())'}),
                      ('model_chat_sse', {111:'delta->find("reasoning_content")', 181:'{"content", text_}'})]:
    source = check_output(['git','show',f'99fea7e6:src/model/{unit}.cpp']).decode().splitlines()
    assert all(token in source[i-1] for i,token in anchors.items())
workflow_groups = [
    (875, 'workflow_navigation.cpp'),
    (1608, 'workflow_ir.cpp workflow_decode.hpp workflow_run.cpp workflow_versioning.cpp'),
    (4349, 'workflow_runtime.cpp'),
    (2208, 'tool_reference.cpp tool_skill.cpp tool_runtime_wiring.cpp'),
    (1727, 'workflow_recovery.cpp workflow_tools.cpp'),
    (812, 'workflow_compiler.cpp workflow_trajectory_capture.cpp'),
    (3186, 'workflow_events.cpp workflow_learning.cpp workflow_skill_hint.cpp skill_hint_recovery_poller.cpp')]
workflow_units = set()
for expected, names in workflow_groups:
    batch = ['src/workflow/'+p for p in names.split()]
    assert len(set(batch)) == len(batch) and not (seen | memory_units | capability_units | workflow_units).intersection(batch)
    assert sum(map(lines, batch)) == expected and f'| {expected:,} |' in workflow
    workflow_units.update(batch)
all_workflow = set(check_output(['git','ls-tree','-r','--name-only','99fea7e6','src/workflow']).decode().splitlines())
assert all_workflow & memory_units == {'src/workflow/memory_recovery_host.cpp','src/workflow/workflow_recovery_memory.cpp'}
assert workflow_units == all_workflow - memory_units
assert len(workflow_units) == 17 and sum(n for n,_ in workflow_groups) == 14765 and '14,765 物理行' in workflow

#M43-07：剩余文件按 §3 表序互斥归组，已计文件不再分摊。
def source(p):
    return check_output(['git','show','99fea7e6:'+p]).decode()
tree = set(check_output(['git','ls-tree','-r','--name-only','99fea7e6','--',
                         'src','adapters','include','examples']).decode().splitlines())
for folder, count, total in [('src',212,85876),('adapters',15,5163),('include',132,22557),('examples',24,6032)]:
    part = {p for p in tree if p.startswith(folder+'/')}
    assert (len(part),sum(map(lines,part))) == (count,total)
used = seen | memory_units | capability_units | workflow_units
assert used <= tree and len(used) == 105 and sum(map(lines,used)) == 58367
left = tree - used
assert len(left) == 278 and sum(map(lines,left)) == 61261 and '278 件 61,261 行' in assets
asset_groups = [
    (11,1465,'src/(host|interaction)/'),
    (16,3819,'src/(replay/|runtime/(task_recovery|verified_fact)|storage/(action_|checkpoint_|event_log|sqlite_(checkpoint|store_open|support))|support/(task_state|verified_fact))'),
    (9,883,'src/(storage/(coordinated_|sqlite_goal)|model/(continuous_|conversation_|loop_|subagent_))'),
    (43,12958,'src/(context/|storage/(dialog_|memory_|social_|sqlite_(memory|social))|runtime/context_memory|model/agent_persona|support/(embedding|memory_|text_segmentation))'),
    (25,7273,'src/(model/|security/|tool/|support/(ascii_|content_|json))'),
    (6,2127,'src/(worldstate|observation)/'), (1,358,'src/runtime/runtime_baseline.cpp'),
    (1,1154,'src/temporal/'), (2,1455,'adapters/android/'), (1,878,'adapters/simulator/'),
    (2,73,'adapters/mirador/'), (6,576,'adapters/(net|image)/'), (131,22210,'include/'),
    (5,1198,'examples/(memory_chat|memory_use_handoff|mcp_digest)'), (19,4834,'examples/')]
for count, total, pattern in asset_groups:
    batch = {p for p in left if re.match(pattern,p)}
    assert (len(batch),sum(map(lines,batch))) == (count,total) and f'| {count}／{total:,} |' in assets
    left -= batch
assert not left and len(tree) == 383 and sum(map(lines,tree)) == 119628
cm = source('CMakeLists.txt')
cpp = set(re.findall(r'(?:src|adapters|examples)/[\w/]+\.cpp',cm))
for host in re.search(r'foreach\(host IN ITEMS ([^)]+)\)',cm)[1].split():
    assert 'examples/${host}_host_consumer.cpp' in cm
    cpp.add(f'examples/{host}_host_consumer.cpp')
assert len(cpp) == 193 and cpp == {p for p in tree if p.endswith('.cpp')}
headers, waiting = set(), {'include/mira/managed_conversation.hpp'}
while waiting:
    p = waiting.pop()
    headers.add(p)
    waiting.update({'include/'+q for q in re.findall(r'^#include (?:<|")(mira/[^>"]+)',source(p),re.M)} - headers)
assert len(headers) == 43 and 'include/mira/agent_loop.hpp' in headers
hits = check_output(['git','grep','-lE','temporal_policy|ReactivePolicy|RuntimeBaseline|runtime_baseline',
                     '99fea7e6','--','src','include','adapters','examples']).decode().splitlines()
assert {h.split(':',1)[1] for h in hits} == {'examples/minimal_consumer.cpp','include/mira/runtime_baseline.hpp',
    'include/mira/temporal_policy.hpp','src/runtime/runtime_baseline.cpp','src/temporal/temporal_policy.cpp'}
base = Path('docs/design/product-requirements.md').read_text()
lifecycle = Path('docs/design/runtime-lifecycle.md').read_text()
ids = set(re.findall(r'^\*\*([PIGMTWR]-\d\d)　', base, re.M))
assert len(ids) == 35
batches = re.findall(r'^\| (B\d\d) \| ([^|\n]+) \| [^|\n]+ \| [^|\n]+ \|$', sequence, re.M)
assert [b for b,_ in batches] == [f'B{i:02}' for i in range(1,9)]
prior = {}
for b, deps in batches:
    direct = set() if deps == '无' else set(deps.split('、'))
    assert direct <= prior.keys() and bool(direct) == (b != 'B01')
    prior[b] = direct.union(*(prior[d] for d in direct))
assert prior['B08'] == set(prior) - {'B08'} and 'B07' in prior['B08']
expected = re.findall(r'^\| (S\d\d) \| [^|\n]+ \| [^|\n]+ \| ([^|\n]+) \|$', lifecycle, re.M)
checks = re.findall(r'^\| (S\d\d) \| ([^|\n]+) \| [^|\n]+ \| ([^|\n]+) \|$', sequence, re.M)
assert [c for c,_ in expected] == [f'S{i:02}' for i in range(1,16)]
assert [(c, reqs) for c,_,reqs in checks] == expected
assert set('、'.join(reqs for _,_,reqs in checks).split('、')) == ids
assert all(set(refs.split('、')) <= prior['B07'] for _,refs,_ in checks)
print(f'M43: {len(batches)} batches, {len(checks)} scenarios, {len(ids)} requirements (plan only)')
PY
```

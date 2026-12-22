# Workflow 收敛：复用已知路径，逐步验证真实效果

> 状态：Accepted · 版本：1.0 · 更新日期：2026-12-21 · 负责人：Mira Maintainers
>
> 工作项：[M43-06](../plans/m43-convergence-plan.md) · 决策：[DEC-306](../decisions/DEC-306-workflow-convergence.md)
>
> 已确认依据：[基线 W-01 至 W-06、G-02](product-requirements.md)、[状态所有权](target-architecture.md)、[任务交接 §4](task-handoff.md)、[能力与效果 §5](capability-effects.md)

**假如 Mira 已经会打开报表页，却第一次见到新的导出菜单，应该从头推理、先生成一个临时流程，还是直接走到报表页？**
按基线应直接复用已知段，到未知处才探索。走到报表页是可以验证的进度，但既不证明文件已导出，也不证明值得把整次任务保存成流程。
当前代码已经有有向图搜索、桌面连续采集和流程嵌套的部分能力。缺口在于三者没有共用一条能逐步核对现场、传递真实结果的执行路径。

## 1. 静态事实：现有路径怎样运行

Mira `99fea7e6`，宿主 Mirage `b160389f`（宿主路径均相对该仓）。以下是编译关系、装配点和分支条件，不是实际用户使用频率。

### A. 可以创建流程，不等于普通来信会选用流程

- [独立库](../../CMakeLists.txt#L226)依赖 `Mira::core`。在 `src/host/managed*` 和 `src/model/{conversation_loop,agent_loop}.cpp` 未见直接调用 Workflow。不能由此排除外部注入工具。
  Mirage `runtime/service/src/runtime_service.cpp:4894–4964`、`runtime/mira_host/src/mira_host.cpp:530–588` 在服务启动中另装流程运行时、事件桥及桌面工具，学习存储按配置打开。
- [传定义与传 ID 两条路径](../../src/workflow/workflow_runtime.cpp#L920)不同。前者可直接校验、绑定运行；后者要求版本达到 `DryRunPassed` 或 `Validated`。
  Mirage `runtime/service/src/runtime_service.cpp:3906–3945` 要求已发布、版本已提交且有运行容量，`runtime/mira_host/src/mira_host.cpp:1001–1048` 走 ID 和摘要路径。
  [发布检查](../../src/workflow/workflow_runtime.cpp#L3949)用空参数演练，检查终态；[普通演练](../../src/workflow/workflow_runtime.cpp#L1803)可以把无法求值计数后继续。发布不能证明现场可执行。
- [真实导航](../../src/workflow/workflow_runtime.cpp#L1014)要求[同时有环境模型与读屏回调](../../src/workflow/workflow_runtime.cpp#L444)，[演练](../../src/workflow/workflow_runtime.cpp#L2422)允许缺上下文时只检查形状。
  在 Mirage 的 `apps integration runtime desktop platform` 未找到设置导航上下文、模型或世界事实的调用。**所查装配不能据现有桌面工具直接跑 `Navigate`**，不等于 `ToolCall` 不能操作桌面，也不代表其他消费者不能自行装配。

### B. 有向图和现场观察各有一部分

- [AppModel](../../src/internal/mira/workflow_navigation.hpp#L100)描述状态、带方向的转移、条件、动作、成本及置信记录。[规划](../../src/workflow/workflow_navigation.cpp#L749)按加权成本搜索，起终相同返回零条边，限制查边数和路径长度。
  [导航入口](../../src/workflow/workflow_runtime.cpp#L2519)禁止需 Agent 的边，目标必须已声明。没有到目标的完整路径时，[搜索返回错误](../../src/workflow/workflow_navigation.cpp#L849)，不会自动给探索者选择一个有用的已知中间点。
- [世界事实分支](../../src/workflow/workflow_runtime.cpp#L2460)可为起点提供依据，[到达读取](../../src/workflow/workflow_runtime.cpp#L2657)按分支重新观察或调用读屏回调，比较目标状态 ID。[结果回写](../../src/workflow/workflow_runtime.cpp#L2285)针对已有边更新置信并记录事件，不能据此认定探索能独立增加新边或持久保存整张图。
- [普通工具](../../src/workflow/workflow_runtime.cpp#L140)有副作用须声明验证条件。[执行后](../../src/workflow/workflow_runtime.cpp#L2187)把工具结果写进 `step_result`，另取[验证观察](../../src/workflow/workflow_runtime.cpp#L2718)却只检查返回是否成功；[条件上下文](../../src/workflow/workflow_runtime.cpp#L2230)来自原有值和可选读屏回调，不直接使用这次返回的观察内容。不能把“有观察、有条件”当成“条件核对了那次观察”。
- Mirage `runtime/service/src/runtime_service.cpp:1092–1098,4670–4677` 接连续桌面会话；`integration/mirador/src/continuous_desktop_session.cpp:271–324,392–438,746–777,830–857` 有捕获时间、代次、帧序、OCR 和检测结果、持续采集。`capture_presented` 可命中收到不足一秒、满足字节限制且序号超过指定值的帧。**已有缓存能力；未证明每个流程动作都给出了对应的帧序界限。**

### C. 嵌套经技能发布和工具调用再回到流程

[步骤种类](../../src/internal/mira/workflow_ir.hpp#L86)只有工具、导航、验证和控制。Mirage `runtime/mira_host/src/mira_host.cpp:674–788,806–854` 从工具名识别 `workflow.<id>`，检查环和依赖是否激活，发布流程、构造技能描述并注册工具，别名再指向最新发布目标。别名保守标记有副作用，内部处理成功后对外只返回 `true`。

[工具引用提取](../../src/workflow/tool_reference.cpp#L507)只枚举直接 `ToolCall`，[技能表面效果](../../src/workflow/tool_skill.cpp#L190)由引用表汇总，不能覆盖动态选中的导航边。[技能处理器](../../src/workflow/tool_runtime_wiring.cpp#L258)查发布身份、深度与取消，同步驱动子运行；成功只返回运行号、状态、摘要。子运行[未传策略覆盖](../../src/workflow/tool_runtime_wiring.cpp#L352)，采用[子定义默认策略](../../src/workflow/workflow_runtime.cpp#L963)。

[创建运行](../../src/workflow/workflow_runtime.cpp#L1089)向 Runtime 提交承载任务；[异步驱动](../../src/workflow/workflow_runtime.cpp#L1185)下的[工具派发](../../src/workflow/workflow_runtime.cpp#L2113)与[观察](../../src/workflow/workflow_runtime.cpp#L2732)还有提交后等结果的路径。子流程在工具处理线程内又可执行同样操作。嵌套可能占住执行资源等待下层，是否耗尽取决于执行器配置与调度，未证明必然死锁。

### D. 失败后谁在决定下一步

[五个策略值](../../src/internal/mira/workflow_ir.hpp#L20)同时表达运行方式与失败处置。[失败钩子](../../src/workflow/workflow_runtime.cpp#L1910)可重试、跳转或升级；之后按策略等待人工、等待 Agent 或终止。对有副作用的工具，重试分支要求再观察成功，但该分支未判断原操作是否已经生效。[暂停续办](../../src/workflow/workflow_runtime.cpp#L2995)另有判断，对部分中断工具重算验证条件，不能代替重试分支的核对。

[恢复请求](../../src/workflow/workflow_recovery.cpp#L964)专门组装 `ModelRequest`，禁止工具调用，交给模型网关，[修正时可再请求](../../src/workflow/workflow_recovery.cpp#L1126)。Mirage `runtime/service/src/runtime_service.cpp:1817`、`runtime/service/src/workflow_recovery_control.cpp:38–111` 单独管理恢复请求。**这是额外模型请求路径，不是另一套完整 AgentLoop，也不是每次失败必经。** [流程命令](../../src/workflow/workflow_tools.cpp#L325)另列运行、补丁、暂停、恢复和取消；[现有断点](../../src/workflow/workflow_runtime.cpp#L3816)有可复用信息。

### E. 已有三种不同的学习材料

1. [已完成流程的捕获](../../src/workflow/workflow_runtime.cpp#L3852)拒绝未完成和演练，按定义顺序排除跳过项、复制已解析参数及控制信息；这份程序结构本身不能证明每一次循环、跳转都实际发生。[编译器](../../src/workflow/workflow_compiler.cpp#L331)能归纳参数并[生成定义](../../src/workflow/workflow_compiler.cpp#L443)。Mirage `runtime/service/src/runtime_service.cpp:4020–4033`、`runtime/mira_host/src/mira_host.cpp:887–985` 有显式编译或归纳草稿路径。
2. [对话轨迹捕获](../../src/workflow/workflow_trajectory_capture.cpp#L24)另按操作、参数摘要、执行与验证事件配对。在 Mira `src examples` 仅检出定义，在所查 Mirage 路径未检出调用。已有校验可用，不是自动接线证据。
3. Mirage `runtime/service/src/runtime_service.cpp:448–463,3202–3207,3639–3693` 在桌面访问未拒绝、有学习库、会话存储及结算事件等条件下记录经历。已完成、未取消且有应用步骤时，`integration/mira/src/agent_task_experience.cpp:8–73` 可自动编译启动应用或链接交接的单步草稿，按应用和操作去重，有目录等条件才写入。未见这段检查重复价值。**并非每个任务都生成流程，也不是只会手工生成。**

[过程索引](../../src/workflow/tool_runtime_wiring.cpp#L360)、[失败教训查询](../../src/workflow/workflow_learning.cpp#L689)、[技能提示补录](../../src/workflow/workflow_skill_hint.cpp#L398)分别处理可用方法、失败经验与来源。提示能帮助判断，不是已执行凭据，也不授予工具权限。

## 2. 从代码推导的反例（未实跑）

| 给定条件 | 当前路径可能怎样走 | 新版必须能区分什么 |
| --- | --- | --- |
| 起点读数稳定为 A，唯一候选 A→B→C；第二边要求 `screen_state:current == B` | [一次构造上下文](../../src/workflow/workflow_runtime.cpp#L2535)，[所有边共用它](../../src/workflow/workflow_navigation.cpp#L825)。搜索时 A 不等于 B，整段被挡；拆开到 B 再搜则可走 | 搜索可推算候选起点；派发必须用当下真实 B。不能把尚未到达当作永远不能到达 |
| 仅把第二边改为要求 A | A 反而满足。到达 B 更新了快照，但[逐边派发](../../src/workflow/workflow_runtime.cpp#L2569)检查取消、限额、权限与有效期，没有按 B 重查边条件。其他条件满足时可能多做第二个动作 | 合步和分步都不得在 B 执行要求 A 的动作；证明 B 的观察仍有效就直接复用 |
| 最多两边，A→X→B 各成本 1，A→B 成本 3，B→C 成本 1，查边额度充足 | [按成本出队](../../src/workflow/workflow_navigation.cpp#L490)，[只按状态标记已处理，再查长度](../../src/workflow/workflow_navigation.cpp#L803)。便宜的 B 已耗尽两步，却挡住能抵达 C 的另一个 B | 同一现场还要比较剩余步数。只有成本不高且可用步数不少的候选才能排除另一个，否则保留；仍限制总搜索量 |
| 已绑定子定义默认 `DryRun`，外层实跑只检验别名结果为 `true`，其他检查通过 | §1C 的子演练可 `Completed`，别名抹掉实做与演练差别。虽有[子经历](../../src/workflow/workflow_runtime.cpp#L512)和[提示来源](../../src/workflow/workflow_runtime.cpp#L3109)保护，仍不能据布尔值判定父目标达成 | 内层只检查不能满足真实导出，父级也不得记一次真实成功。Mirage 新文档允许两种策略但[默认值](../../src/internal/mira/workflow_ir.hpp#L141)是 Strict，不能据此说所有流程都会误报 |
| 点击后回包丢失，观察成功但文件是否生成仍不明 | §1D 的 `Retry` 可再次尝试；§1B 的验证也可能只检查[结果存在](../../src/workflow/workflow_ir.cpp#L1139)。均不能证明文件内容 | 原操作已生效则沿用，未明只查证，确定未发且重新获准才可再做；不能靠换步骤或换执行者重发 |

## 3. 裁撤决定与影响

Mira `src/workflow/` 共 14,970 物理行。剔除[已计入 M43-04](memory-convergence.md)的 `memory_recovery_host.cpp` 96 行与 `workflow_recovery_memory.cpp` 109 行，本组 **17 个实现单元，14,765 物理行**，含注释和空行。[清单及校验](../plans/m43-convergence-plan.md)按文件去重；头文件、宿主和其他组仅引用。下表是需重审的责任范围，**不是可直接删除的行数**。

| 判断及依据 | 涉及行数 | 替代条件与可观察影响 | 置信度／误改风险 |
| --- | ---: | --- | --- |
| §1B、§2 KEEP 有向图、成本和有界搜索，SIMPLIFY 条件判断 | 875 | 保留零动作及可复用段，修正逐边条件和步数剪枝；误判可挡住可行路径或在错误页面动作 | 高／高 |
| §1A、C、D SIMPLIFY 定义、运行记录、版本与策略 | 1,608 | 保留结构、参数、引用版本、显式分支和有界循环。撤强制发布、预演和五策略选择；失去按旧策略定制错误处置的能力 | 中／高 |
| §1A–D MERGE 流程推进与原任务，KEEP 连续验证 | 4,349 | 保留进度、停止、断点、重观察；撤独立承载任务及宿主另启运行。动作后必须有可信证据，否则等待或交回，不把旧帧当成功 | 高／高 |
| §1C REMOVE 流程发布为技能再以工具别名反调流程的桥，KEEP 绑定及确定性工具 | 2,208 | 原任务内直接嵌套可用后撤，失去按名字自动指向最新发布版；保留内层版本、效果、授权、深度与取消，避免升级时静默换目标 | 中／高 |
| §1D REMOVE 专用恢复请求、失败钩子及独立控制面，MERGE 任务控制 | 1,727 | 先能一次交回原任务。失去自动跳过、重新派发、独立修补或等待人工的策略开关；仍可按任务需要澄清、修订、暂停和取消 | 中／高 |
| §1E MERGE 轨迹取证和编译，撤宿主自动草稿 | 812 | 保留参数提取和人工搭建；应用启动不再自动入目录。多次归纳只生成方法，不虚构一次完整经历 | 高／中 |
| §1E KEEP 事件与方法证据，MERGE 学习、提示与未结记忆工作 | 3,186 | 区分失败教训、已证实转移与真实完成；按 [DEC-304](../decisions/DEC-304-memory-convergence.md)撤分类轮询，不把提示删除等同于删除人工定义 | 高／高 |

**UNKNOWN / DEFER。** §1A、C、E 的旧流程资产、运行策略实际分布、其他调用方及 §1B 的帧延迟、真实覆盖率未知（低置信／高影响）。旧资产调查不作为新版前置，不保留兼容层，不清除旧数据。Mira Maintainers 与 Mirage 集成者只对新版受限样本验证覆盖率和延迟。暂不建通用流程发布和热切换设施；无硬件实测不承诺全双工性能。

## 4. 替代顺序与职责

1. **先分清三份信息。** 记忆与知识保存带环境、适用条件和证据的有向图、可复用方法与定义版本。页面和控件可分层描述，不另养一棵导航树。任务持有本次目标、选路、已证实进度与内外层位置。能力执行提供现场、工具绑定、原操作和真实效果；不从世界知识直接推定此刻界面。人工定义不是技能提示，也不增加第七类记忆。
2. **按下一段选路。** 目标已证实即可零动作结束。通用场景按流程图组织读、执行、验证和正常条件分支；桌面可用图搜索。若只知道怎样到报表页，由任务选它作中间目标，按有界成本搜索到达，未知菜单由同一任务 AgentLoop 探索。可反复复用已知段，不把任意最近节点当成有用进度。能确定性继续就不调用模型。每条已验证转移可单独提交，即使后续失败也不丢；暂时改道不改共享定义。人可先搭建，Agent 仅在成功且值得重复时提取，无临时流程。
3. **把验证接到下一步。** 候选路径不授权动作；派发前用有效观察重验出发状态、边条件、实参及权限。Mirador 可持续采集、缓存和局部识别，与动作重叠；依据来源、目标、代次、采集序号与动作先后或可信结果信号判断，不按识别回包时间排序。动作前采的帧即使晚到也不能证明动作效果。有效 B 可同时验证上一步并作为下一步观察。断档、冲突、换窗、接管后重观察；不能证明的效果不靠空列表或工具成功补足。
4. **直接引用，不转成工具再找回来。** 在同一任务内记录被调定义版本、参数、返回位置、证据与已用额度；内层按实际读写及社会效果核权，继承取消与总预算，限制深度、步骤和递归。确定性函数技能仍按读或执行走统一工具入口。只有对外角色可发起社会副作用，授权充分可确定性交接，实际行为必记。结构检查可单独给诊断，不能产生真实效果凭据。
5. **只交回一次。** 等待同一动作的新证据可有界进行，正常分支可按已知结果选路。无法观察、工具失败、无法验证或结果不符，分别报告观察、执行、验证失败。停止相关派发、回收资源，逐层传出失败点和未决效果，只交回原任务一次。沿用原操作和预算，先核对再续办，不先请求恢复模型。撤权、取消及接管直接限制动作，不触发错误重试；桌面空闲后重新观察、核权。详见[任务收敛 §4](task-convergence.md)与[能力收敛 §4](capability-convergence.md)。
6. **复用运行协调。** 有限搜索、判定走 Kairo `submit_auto`，保留并消费结果，不让嵌套各层占用 worker 等子层。长期阻塞采集用可唤醒的受管 worker，低延迟控制用对应实时或低延迟能力。提交拒绝、超时、异常和在途结果按阶段结算；停生产、协作取消、回收控制与 worker、结清有限任务，外部非 worker 所有者最后关闭。回放只读证据。先验证 Mira，再将 Mirage 改为经 `open + receive` 表达任务和人工定义，保留编辑、展示与平台桥，撤旧 IPC 编排、目录裁决、别名和恢复驱动。不新增宿主执行入口。

## 5. 受限验收方案（未运行）

实施获准后由 Mira Maintainers 先在 `open` 前隔离数据、对象、工具、设备与渠道，以可控场景记录真实接手次数、观察和结果顺序，再由 Mirage 集成者在受限桌面复验。下列旧测试仅供阅读，不能代替新行为验证。

| 起点与反例 | 必须观察到 |
| --- | --- |
| [导航](../../tests/m12/m12_navigation_test.cpp)、[世界事实](../../tests/m30/m30_navigation_world_test.cpp)：§2 前三例，分别合步、分步；再给已达目标、部分地图、未知菜单 | 同一现场与预算下动作一致；要求 B 时可行，要求 A 时第二动作零次；两边限额找到直达 B 再去 C 的路径。已达目标零动作，部分图先走已知段，未验证转移不入图 |
| §1B 连续观察：动作前帧迟到、OCR 乱序、换窗、断流、接管再空闲、同一有效 B | 对比采集和动作先后；无效帧不能验收，重观察前零派发；有效 B 不强制再抓一帧。额外等待与动作耗时分别计量 |
| [技能桥](../../tests/m7/m7_tool_runtime_skill_test.cpp)、[目录](../../tests/m40/workflow_catalog_test.cpp)：人工首跑、只检查的内层、内层发送、版本变化、递归超限 | 无发布和上架也能实跑；检查不产生父级真实成功。只准导出时零发送，获准发送仅对外角色接手并必记。不得换版本、扩权、重置预算或无限递归 |
| [恢复](../../tests/m14/m14_recovery_test.cpp)：内层分别观察失败、调用报错、结果不符或未知，叠加重启、撤权、取消、拒绝和关闭 | 每次实际失败只交回原任务一次，无专用恢复请求。已生效不重做，未明不重发；取消不复活，等待可解除，在途全部回收，回放零真实动作 |
| [学习](../../tests/m40/workflow_catalog_learning_test.cpp)、[来源](../../tests/m30/m30_skill_hint_source_test.cpp)：一次性工作、重复成功、多次归纳、循环跳转、后段失败 | 一次性任务不生成草稿；有重复价值才提取。已证实边可单独入图；可追到每次真实执行和验证，不把推导、演练或拼接当成功 |

固定任务、设备、模型及识别配置，对照首次探索、已知复用、局部未知和嵌套失败。正常确定性流程 Agent 推理次数须为零；另报每次成功的总 token（含失败和接手）、成功率、动作耗时、动作后等待、动作间隔及重复副作用。未达条件停相关操作、修新版再复验，不以省略验证换速度。

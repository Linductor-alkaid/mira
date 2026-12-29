# 安装契约与其余资产：宿主能接入什么，不能另装什么

> 状态：Accepted · 版本：1.1 · 更新日期：2026-12-21 · 负责人：Mira Maintainers
>
> 工作项：[M43-07](../plans/m43-convergence-plan.md) · 决策：[DEC-307](../decisions/DEC-307-asset-convergence.md)
>
> 依据：[P-03、P-04、R](product-requirements.md)、[入口裁撤](conversation-cutover.md)、[生命周期 §5](runtime-lifecycle.md)、[流程收敛](workflow-convergence.md)

**当前状态**：M44 收窄了[宿主声明](../api/host-api-surface.md)，[M46 §2.16](../plans/m46-conversation-capability.md) 已通过[唯一服务入口](../api/managed-conversation.md)的受控联验。Mirage 未切换。以下审计保留原版本快照。

**只删除七个旧对话操作，宿主还能自己组装 Agent 吗？能。** 审计时的安装包把循环和内部装配一并交付，Mirage 又直接用源码构建。
维护者确认两边都只支持完整服务和必要的接入契约。判断平台代码是否保留，要看它提供了什么观察、控制或回执，而不是看它是否随包安装。

## 1. 静态事实：从消费者反查构建与调用

Mira `99fea7e6`；下文 Mirage 路径相对 `b160389f`，Miracle 路径相对 `21e82a69`。仅核对固定版本源码，未运行目标、访问设备或测量使用频率。
已撤源码按 `git show 99fea7e6:路径` 回查；实施进度另见 [M44](../plans/m44-public-contract-and-retirement.md)。

### A. 安装与源码是两条暴露路径

- 安装清单（`99fea7e6:CMakeLists.txt:821`）导出 Core、状态库、Workflow、完整装配、模拟器、Android、网络七个主目标及 SQLite，按构建条件追加 PNG、OpenSSL、Mbed TLS。第 857 行（`99fea7e6:CMakeLists.txt:857`）无条件安装 `include/`；[包配置](../../cmake/MiraConfig.cmake.in#L3)查找 Kairo、Threads 和条件 PNG。**头存在不保证对应库存在。**
- 服务目标（`99fea7e6:CMakeLists.txt:329`）公开链接 Workflow 和状态库，两者再链接 Core（252（`99fea7e6:CMakeLists.txt:252`）、302（`99fea7e6:CMakeLists.txt:302`））。服务头（`99fea7e6:include/mira/managed_conversation.hpp:4`）直接包含 [ConversationLoop](../../src/internal/mira/conversation_loop.hpp#L3)，后者包含可[构造并运行的 AgentLoop](../../src/internal/mira/agent_loop.hpp#L144)。仅沿字面 `#include` 递归计入自身已有 **43 个 Mira 头**；这是依赖范围，不是 43 个入口。
- 安装消费者（`99fea7e6:tests/consumer/CMakeLists.txt:8`）主程序没有直接列 Workflow 或状态库，却能写出自开存储并传入服务（`99fea7e6:tests/consumer/main.cpp:120`）、直接创建流程和请求恢复（`99fea7e6:tests/consumer/main.cpp:892`）的调用。另有三种装配（`99fea7e6:tests/consumer/CMakeLists.txt:25`）要求独立消费内部库；安装验证脚本（`99fea7e6:tests/cmake/RunInstalledConsumer.cmake:59`）还会运行它们。这是旧契约的验证目标，不是生产调用证明。
- Mirage `CMakeLists.txt:66–70` 关闭测试、以 `add_subdirectory` 引入 Mira `4044302c`，本次核对的四棵源码树和根构建文件与 `99fea7e6` 一致。`integration/mira/CMakeLists.txt:63–97` 分别链接四个库；`runtime/mira_host/src/mira_host.cpp:565` 直接创建 WorkflowRuntime。构建路径（`99fea7e6:CMakeLists.txt:340`）公开整个 `include`。Mirage 还在 `runtime/update/CMakeLists.txt:48–53` 用 Core 与网络目标；收窄编排权限不意味着更新功能不再需要 JSON 或传输。

### B. 示例、安装测试和产品能力不是一回事

> 实施更新：[M44-03](../plans/m44-public-contract-and-retirement.md) 后，[示例目录](../../examples/)仅保留受管终端和离线摘要。安装消费者不再构建三种独立装配。以下为原基准，不是现行接线。

- 根构建 556–774（`99fea7e6:CMakeLists.txt:556`）有 19 个示例程序（含 `foreach` 展开的三个）。18 个定义不受测试开关约束，另一个 `memory_chat` 取决于 Mbed TLS 目标；没有一个列在上述安装目标内。定义目标不等于 Mirage 构建或运行它们。
- `memory_chat` 打开完整服务（`99fea7e6:examples/memory_chat.cpp:587`）并收件（`99fea7e6:examples/memory_chat.cpp:486`），但也引入私有装配头（`99fea7e6:examples/memory_chat.cpp:1`），由构建配置（`99fea7e6:CMakeLists.txt:612`）添加 `src/host`，还解析遗忘等命令（`99fea7e6:examples/memory_chat.cpp:707`）。不能直接拿它证明仅凭公开包可以使用完整服务。
- **同一示例内还有一条旧入口。** `--inspect-file` 使普通服务分支（`99fea7e6:examples/memory_chat.cpp:648`）不成立，转到文件检查（`99fea7e6:examples/memory_chat.cpp:694`）。它直接提交输入、自己构造 ConversationLoop（`99fea7e6:examples/memory_chat.cpp:340`），发布 Workflow 并注册技能（`99fea7e6:examples/memory_chat_skill.hpp:73`），随后自行运行循环（`99fea7e6:examples/memory_chat.cpp:390`）。这是条件可达的旧装配，恰好横跨 01 和 06 的两项撤销。保留普通接线用途，不保留该分支；文件读取仍可经统一工具完成。
- [`mcp_digest`](../../examples/mcp_digest.cpp#L44)读取本地清单、填写占位签名、转换并打印未签名摘要，没有连接服务器或批准工具。另一个示例（`99fea7e6:examples/workflow_runtime_host_consumer.cpp:20`）自行开会话，随后创建并启动流程（`99fea7e6:examples/workflow_runtime_host_consumer.cpp:79`）。这些用途不应共同定义宿主契约。

### C. 平台能力的三个反例

1. **没安装，确实有调用。** Mirador 桥（`99fea7e6:CMakeLists.txt:68`）只提供构建树头路径。[VisualSession](../../adapters/mirador/visual_session.cpp#L10)校验同源，重置时先重建计算会话，再通知连续观察失效。Mirage `integration/mirador/CMakeLists.txt:47` 链接它，`src/visual_session_host.cpp:318,428–437,1670`（同目录下）重置、读取来源代次并创建会话。它不是另一套对话会话。
2. **已安装，不能证明真实设备成功。** [模拟器观察](../../adapters/simulator/simulator_environment.cpp#L259)检查取消，可在采集中注入代次变化；[执行与中断](../../adapters/simulator/simulator_environment.cpp#L631)检查输入和显示器，记录序列并返回模拟回执。它适合验证适配行为，不能代替实机验证焦点、权限和结果。
3. **旧桥已接线，仍按 P-04 退出。** Android 观察和输入（`99fea7e6:adapters/android/android_host_adapter.cpp:658,807`）和分发、取消（`99fea7e6:adapters/android/host_dispatcher.cpp:429,487`）沿用 Host ABI（`99fea7e6:include/mira/adapters/android/host_abi.h`）。Miracle `app/src/main/cpp/CMakeLists.txt:30` 链接旧桥，`host_abi_impl.cpp:515–565` 提供符号，`loop_runtime.cpp:1262,1390` 创建适配器和自己的 AgentLoop。`app/src/main/java/dev/linductor/miracle/host/` 下 `ScreenCaptureProvider.kt:127` 取帧，`InputDispatcher.kt:305,350,389` 发手势、系统动作、读无障碍树。后者说明平台需求，不说明旧桥须保留，也未证明两个仓库当前能互编或已实现完整识别。

### D. 两个独立运行时与一个真实依赖

- `RuntimeBaseline`（`99fea7e6:src/runtime/runtime_baseline.cpp:137,304`）自行初始化 Kairo、提交基线命令并关闭。最小示例（`99fea7e6:examples/minimal_consumer.cpp:46`）先结束另一条任务路径再启用它；安装测试（`99fea7e6:tests/consumer/main.cpp:89`）也创建它。它不是 [M43-02](runtime-convergence.md) 中已接入完整服务的 `MiraRuntime`。
- `ReactivePolicyRuntime`（`src/temporal/temporal_policy.cpp:750`）要求外部输入递增 tick，积累实体历史、按激活状态匹配并返回动作列表；另有归纳、测试、晋升和退役（同文件 832 行起）。它不是计时器、承诺到期、记忆遗忘、Mirador 连续观察或 Workflow 逐步验证。在基准版本两套实现都编入 Core（`CMakeLists.txt:96,170`）。对两类名及头名的检索在 Mira 的 `src/include/adapters/examples` 除自身只见上述最小示例，在 Mirage 的 `apps integration runtime desktop platform` 未见使用；规则测试（`tests/m26/m26_temporal_policy_test.cpp:57`）能单独构造。未发现生产调用不等于所有外部消费者都不存在。
- 相反，[AgentLoop 451–477](../../src/model/agent_loop.cpp#L451)在无截图但有识别项时调用[场景投影](../../src/worldstate/scene_world.cpp#L8)，检查来源、代次、采集区间和坐标，并把标签作为不可信数据。[投影从空状态开始](../../src/worldstate/scene_world.cpp#L54)，不是一份持续学习的环境图。撤独立规则引擎不能连带撤掉这里的校验。

## 2. 推断：哪些改法会留下缺口

| 只做这一步 | 可由 §1 推导的后果（未实跑） |
| --- | --- |
| 删除安装目录里的循环头 | 服务头仍引用它，正向消费者可能先坏掉；若保留头只删导出别名，源码接入和传递链接仍可绕开服务 |
| 只保留能在源码树编过的示例 | 私有头可能掩盖安装包缺件；相反，直接拿旧安装测试验收新版，会把刻意撤掉的编排入口当回归 |
| 撤 Android 目录，不改构建和验证 | 基准 `99fea7e6` 的 `.github/workflows/ci.yml:101` 点名旧桥与 `mira_stateful_consumer`；`tests/headers/CMakeLists.txt:39` 和 `tests/CMakeLists.txt:357` 仍依赖旧桥。不能因此关闭整条 Android 验证 |
| 以“旧版不用”为由删除全部恢复与旧身份逻辑 | [工作恢复](../../src/interaction/interaction_recovery.cpp#L69)和目标续办（`a636079:src/storage/coordinated_goal_recovery.cpp:207`）都依赖 RecoveryPlanner；而[旧身份写入](../../src/workflow/tool_runtime_wiring.cpp#L411)的调用来自发布派生的技能记忆，两者并非同一问题 |

## 3. 计量与处置决定

按[计划复算脚本](../plans/m43-convergence-plan.md)计固定提交物理行（含注释、空行）。`src` 212 件 85,876 行，`adapters` 15 件 5,163 行，`include` 132 件 22,557 行，合计 **359 件 113,596 行**，含公开和私有头。示例 24 件 6,032 行另列；不计测试、第三方、工程工具、构建产物、配置与仓外代码。四树共 **383 件 119,628 行**。193 个 `.cpp` 均可在根构建清单找到（含条件和循环展开），不表示一次构建全部启用或都能从完整服务调用。

前六组已计 105 件 58,367 行，本次补齐 **278 件 61,261 行**。下表只计剩余文件，按主责归入前组或本组；`include/` 剩余头单列，引用不重复计。是审查范围，不是删除量，也不表示每个分支均已走查。置信度针对判断，风险针对误改。

| 主责及证据 | 文件／行 | 判断、替代前提与可见影响 | 置信度／风险 |
| --- | ---: | --- | --- |
| 01–03 [路由](../../src/interaction/interaction_routing.cpp#L83)、工作恢复与服务支持 | 11／1,465 | MERGE 保留来源、回复关联与冲突检查，宿主不能代选任务；误并会串入无关工作 | 高／高 |
| 02 [动作日志](../../src/storage/action_journal.cpp#L50)、[检查点回查](../../src/replay/stateful_replay.cpp#L12)、§2 续办与存储支持 | 16／3,819 | KEEP 操作证据和只读回放，MERGE 新版续办判断；误删会把未决效果当未执行 | 高／高 |
| 03 目标接续（`a636079:src/storage/coordinated_goal_admission.hpp:16`）、[子工作状态](../../src/model/subagent_support.hpp#L37)和循环辅助 | 9／883 | MERGE 任务推进，保留期次、子结果、取消和未决效果；不能再让宿主另起子循环 | 高／高 |
| 04 [检索](../../src/context/context_retrieval.cpp#L615)、[工作上下文合入](../../src/context/context_working_context_fork.cpp#L536)、[关系](../../src/storage/dialog_relationships.cpp#L725)、[清扫调度](../../src/runtime/context_memory_supervisor.cpp#L488)等 | 43／12,958 | MERGE 单一记忆处理，保留检索、委派隔离和内部维护；撤外部维护及[分类轮询](../../src/context/world_fact_recovery_poller.cpp#L130)。其中[旧身份兼容](../../src/context/memory_legacy_add.cpp#L14) 24 行随旧发布路径退出，联查[存储分支](../../src/storage/sqlite_memory_store.cpp#L3186)，仍按新版来源防重 | 高／高 |
| 05 [模型选路](../../src/model/model_profile.cpp#L614)、[授权与脱敏](../../src/security/security.cpp#L47)、协议与基础处理 | 25／7,273 | SIMPLIFY 共用验证与授权，保留协议差异和明确错误；不能因收窄 SDK 而失去传输或权限检查 | 中／高 |
| 05–06 [坐标](../../src/observation/coordinate_transform.cpp#L103)、观察和场景投影 §1D | 6／2,127 | KEEP 同源、坐标和代次校验；现场不等于长期图，误删可能错点 | 高／高 |
| 07 基线运行时 §1D | 1／358 | REMOVE 独立命令样例运行时，失去基线命令演示；把拒绝、取消和关闭验证放在真实协调路径 | 高／中 |
| 07 独立时序规则 §1D | 1／1,154 | REMOVE 当前规则引擎，DEFER 独立学习需求。会失去通用规则匹配及归纳晋升，不声称 Workflow 等价实现；未来有明确任务再评 | 中／中 |
| 07 旧 Android 桥 §1C | 2／1,455 | REMOVE 桥、ABI、导出及专属假宿主验证，旧 Miracle 无法按原方式链接。保留跨编译与通用取消、失权、输入验证 | 高／高 |
| 07 模拟器 §1C | 1／878 | KEEP 可操作平台适配器与受限验证，非纯测试桩 | 高／中 |
| 07 Mirador 桥 §1C | 2／73 | KEEP 源绑定和重置，不把平台识别类型引入 Core；错删会破坏 Mirage 连续观察接线 | 高／高 |
| 05、07 网络（`99fea7e6:CMakeLists.txt:478`）、[图像](../../adapters/image/png.cpp#L1)及协议支持 | 6／576 | KEEP 按配置提供编解码、校验及安全传输；缺能力如实报告，不能降级为不安全传输 | 高／高 |
| 07 安装头 §1A（服务头已计 01） | 131／22,210 | SIMPLIFY 逐项列出宿主允许使用的声明；含已定退出的基线头 100、规则头 390、已定退出的 Android 三头 605 行。不可一律删除其余头 | 高／高 |
| 07 两种接线示例与辅助头 §1B | 5／1,198 | SIMPLIFY 仅保留完整服务接线及离线摘要用途，撤私有装配和越权管理。共享的 `memory_use_handoff.hpp` 在此计一次，不要求保留文件 | 高／中 |
| 07 其余 17 个示例及两个辅助头 §1B | 19／4,834 | REMOVE 独立装配示范目标，保留仍有需求的行为验证，不再提供分步运行教学 | 中／中 |

**UNKNOWN**：§1A–D 所涉仓外调用量、旧资产规模和真实设备时延均未知（低置信／高影响）。按 [DEC-301](../decisions/DEC-301-conversation-cutover.md)，不为弃用版设置调查、迁移或回退前提，不授权清库。新版实际链接、行为和性能由 §5 验证。

## 4. 已确认的边界与替代顺序

1. **先明确允许的宿主调用。** 完整服务 `open + receive`，必要的观察、查询、控制、关闭，以及来源、模型、工具、环境、传输、渠道回执和外部 Kairo 所有者接入。适配器提供事实和最终操作，不获任务、效果或准入裁决权。人工 Workflow 定义仍能提交，不暴露另启运行的方法。对照[入口 §3](conversation-cutover.md)与[能力 §4](capability-convergence.md)。
2. **再分开公共声明与内部实现。** 将循环、任务派发、恢复、可写存储、流程运行器移出宿主可用的头及其传递引用，公开类型不携带可反向取得这些对象的句柄。源码目标与安装目标共用同一份受支持契约；不用示例私有路径补件。保留分库和静态链接必需的依赖，必要的实现目标不承诺为独立 SDK。不是防止能任意改源码的人访问内部文件。版本规则遵循 [DEC-002](../decisions/DEC-002-public-contract-versioning.md) 和 DEC-301，不靠同主版本匹配假装兼容。
3. **移走旧验证依赖，不移走行为要求。** 重写安装消费者和两种示例；把仍有价值的输入中断、原操作防重、上下文隔离和关停场景转到新版路径。例如基准版本的 `tests/m27/m27_entity_vocabulary_test.cpp:186,200` 既有九种规则事件断言，也有[观察证据校验](../../tests/m27/m27_entity_vocabulary_test.cpp#L166)，撤前者不应丢掉后者。撤其余示例目标、RuntimeBaseline 和独立时序引擎。同步清理 Android 桥专属导出、测试及 CI 目标，保留平台构建和行为验证。实施前按[治理规则](../project/architecture_governance.md)评审[模块登记](../../tools/architecture-policy.json)、头清单和依赖，更新 API 手册与示例；本次不改策略或刷新基线。
4. **保留真实资源边界。** 平台持有采集与最终输入，Mira 核验来源、当前授权、资源代次和真实结果；接管后停止相关动作，恢复必先重看。按[运行收敛 §4](runtime-convergence.md)由外部所有者管理 Kairo；有限步骤 `submit_auto` 并消费结果，阻塞采集用可唤醒 worker，周期工作用 timer，低延迟控制用对应实时或低延迟能力。停生产、协作取消、回收在途工作、结清有限任务，再由外部非 worker 关闭。先验证 Mira，再适配 Mirage；Miracle 等 Mirage 成熟后按新入口重建，不移植旧循环。

## 5. 受限验收方案（未运行）

由 Mira Maintainers 在获实施授权且新版就绪后执行。先隔离设备、对象、渠道、工具和独立数据再 `open`。失败即停受影响操作，修复新版并复验原场景，不上线、不回退。

| 验证与最小阅读集 | 通过条件 |
| --- | --- |
| 安装脚本（`99fea7e6:tests/cmake/RunInstalledConsumer.cmake:45`）、消费工程（`99fea7e6:tests/consumer/CMakeLists.txt:4`）、§1A | 干净前缀 `find_package` 与干净源码子项目都只用公开依赖，能开完整服务、收件、观察、取消、关闭并重开。逐配置核对可选能力、头自包含、链接依赖和运行库；关闭示例与测试仍可用 |
| 正向先通过，再逐个编译反例，参照旧消费者（`99fea7e6:tests/consumer/main.cpp:150`）和旧流程示例（`99fea7e6:examples/workflow_runtime_host_consumer.cpp:79`） | 两种接入都不能仅凭公开头直接构造循环、恢复器、流程运行器、可写状态库、基线运行时或调用七项旧操作；检查失败确因声明不可见而非缺依赖。另查 Mirage 没有私加内部头路径或直接链接装配实现 |
| [模拟器](../../tests/m2/m2_simulator_scenario_test.cpp)、[场景](../../tests/m27/m27_world_state_test.cpp)、旧规则（§1D 基准版本）、§1C–D | 无旧引擎仍能处理无图识别项、拒绝混源与过时代次；中断、接管、恢复重看、动作结果不明均可区分。离线摘要不联网、不赋权。旧专属测试只用于辨别差异，不作为新版通过条件 |
| [Android 链接](../../tests/cmake/RunAndroidConsumerLink.cmake#L42)、[CI](../../.github/workflows/ci.yml#L64)、§1C | 两个 Android 目标架构 均用新版消费者完成交叉构建和链接，无旧桥符号；另跑可用平台行为用例。交叉链接不是实机验证。Mirage 集成者再验证真实换源、占用释放、坐标和回执，在固定硬件上另测时延；未来 Miracle 重建时由平台维护者另验设备权限、图像、无障碍与输入 |

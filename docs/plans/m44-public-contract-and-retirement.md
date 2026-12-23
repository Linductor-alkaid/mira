# M44：新版公共契约与旧资产裁撤

> 状态：Completed · 更新日期：2026-12-21 · 负责人：Mira Maintainers
>
> 所属：[实施总计划](mira-implementation-plan.md) · 前置：[M43](m43-convergence-plan.md) 已完成 · 发布点：内部编译链接验收，不发布中间 SDK。

## 1. 目标与范围

维护者授权启动[实施顺序 §2、§5](../design/implementation-sequence.md) 的 B01。源码子项目与安装包应向宿主提供同一份完整服务契约，不能要求宿主组装 AgentLoop。依据 [DEC-301](../decisions/DEC-301-conversation-cutover.md)、[DEC-307](../decisions/DEC-307-asset-convergence.md) 和 [DEC-308](../decisions/DEC-308-implementation-sequence.md)。

不迁移、不清库、不做旧版兼容或回退。B01 不启动新版服务，不改 Mirage、Miracle 或第三方库。运行协调、单轮行为与完整复验分别由 B02、B03、B07 负责；每次启动前须隔离真实效果。保留分库、必要链接依赖、模拟器和视觉桥。

## 2. 工作项与退出条件

| 工作项 | 交付及最低门槛 | 依据 |
| --- | --- | --- |
| [x] `M44-01` | 撤独立时序规则引擎、公开头、规则学习及专测。保留现场投影、事件和模拟器验证，见 §3 | [资产 §1D、§4–5](../design/asset-convergence.md) |
| [x] `M44-02` | 移交最小示例及安装消费者中的必要行为断言，撤 RuntimeBaseline 及最小示例。保留直接验证 Kairo 拒绝、取消、唤醒与回收的用例，不误删服务运行时 | [资产 §1D、§4](../design/asset-convergence.md)、[生命周期测试](../../tests/integration/executor_lifecycle_test.cpp) |
| [x] `M44-03` | 逐项核对行为验证去向，再撤其余 16 个独立示例（与 02 共 17 个）。`memory_chat` 只保留完整接线，撤 `--inspect-file` 自组循环；`mcp_digest` 仅作离线摘要，不联网、不授予执行权 | [资产 §1B、§4–5](../design/asset-convergence.md) |
| [x] `M44-04` | 先保留中断、失权与输入验证，再撤旧 Android 桥、ABI 和专用构建测试。保留通用交叉构建，两个架构最终均须通过 06 | [资产 §1C、§5](../design/asset-convergence.md) |
| [x] `M44-05` | 冻结并收窄宿主声明及传递头：完整 `open + receive`、必要的控制查询及适配契约；同步两种示例、包版本与消费工程。不得暴露可独立装配的实现 | [入口 §3–4](../design/conversation-cutover.md)、[资产 §1A、§4](../design/asset-convergence.md) |
| [x] `M44-06` | 干净源码及安装消费先正向编译链接，再逐项验证七个旧操作、循环、恢复器、流程运行器、可写库及基线运行时因声明不可见失败。核对头自包含、运行库、可选配置、关闭示例与测试、Android 双架构链接 | [资产 §5](../design/asset-convergence.md)、[安装测试](../../tests/cmake/RunInstalledConsumer.cmake)、[交叉链接](../../tests/cmake/RunAndroidConsumerLink.cmake) |

全部工作项和对应门禁通过才关闭 B01。06 的契约清单、依赖、具体命令与反例见 §13，验收见 §14。若旧消费者依赖待删契约，须同时调整消费者，不以缺头、缺库或关闭测试冒充负例通过。尚无新版承接的必要验证不能随旧目标消失。

## 3. M44-01 冻结：撤独立时序规则引擎

状态：Completed。基准 `99fea7e6`：`include/mira/temporal_policy.hpp` 390 行、`src/temporal/temporal_policy.cpp` 1,154 行。仓内生产代码未发现该引擎的调用方；M26 为专测，M27 仅九种规则事件的名称比对依赖它。仓外调用未知，直接使用该头的消费者将无法编译。Workflow 不承诺等价替代。

**契约**（[DEC-002](../decisions/DEC-002-public-contract-versioning.md)）：删除整头及其规则、历史、运行时类型；退出 `mira.policy.*.v1` 规则和事件族，不复用标识或改写存续 schema；不提供旧错误返回、空实现或兼容调用；无存续调用者获得额外权限。仅删除独立引擎，不改安全策略、到期调度、记忆时态或 Mirador 观察。

| 决策点 | 选择 | 被否备选 | 依据 |
| --- | --- | --- | --- |
| 状态所有者 | 随引擎撤去其实体历史、规则集和晋升状态 | 迁入记忆或 Workflow 会引入无需求的新写入方 | 资产 §1D |
| 命令路径 | 删除显式 tick、规则执行与学习调用 | 保留仅推断入口仍需维护独立规则来源 | DEC-307 §决策 2 |
| 派生视图 | 原场景投影和 World State 继续校验观察证据 | 不能以引擎无调用为由删除实际投影 | 资产 §1D |
| 时序/幂等 | 撤独立 tick 序列，不变更观察代次、过期拒绝、取消及 deadline | 不把规则 tick 映射到业务时钟 | 资产 §4 |
| Executor 路由 | 撤同步调用，无新增任务、句柄或关停路径 | 不新增后台学习、定时器或替代执行器 | DEC-308、资产 §4 |
| 依赖登记 | 仅减 Core 源、公开头与测试依赖；[策略](../../tools/architecture-policy.json)无新增边或预算差异 | 不刷新历史基线 | [架构治理](../project/architecture_governance.md) |

| 门禁 | 最小阅读集与验收条件 |
| --- | --- |
| [x] G1 | [Core](../../CMakeLists.txt)、[测试注册](../../tests/CMakeLists.txt)：移除头、实现、专测与目标，Core 归档无旧对象，新安装前缀无旧头且有 World State 头；两处先编译保留头，再确认旧头因文件不存在失败 |
| [x] G2 | [实体词表](../../tests/m27/m27_entity_vocabulary_test.cpp)余下 6 例、[世界状态](../../tests/m27/m27_world_state_test.cpp)及[重建](../../tests/m27/m27_wire_rebuild.cpp)通过。保留 Workflow 20 个事件及输入拒绝验证 |
| [x] G3 | [坐标](../../tests/m2/m2_observation_coordinate_test.cpp)、[观察管线](../../tests/m2/m2_observation_pipeline_test.cpp)、[模拟器](../../tests/m2/m2_simulator_scenario_test.cpp)、[现场投影](../../tests/m39/resident_observation_test.cpp)和[视觉会话](../../tests/m39/visual_session_test.cpp)通过 |
| [x] G4 | 更新公开说明、术语及历史引用；文档、架构和差异检查通过 |

在仓库根目录运行（Linux Debug，安装到新建临时前缀）：

```bash
set -eo pipefail
b=build/debug
cmake -S . -B "$b" -DCMAKE_BUILD_TYPE=Debug -DMIRA_BUILD_TESTS=ON -DMIRA_WARNINGS_AS_ERRORS=ON \
  -DMIRA_WITH_PNG=OFF -DMIRA_WITH_OPENSSL=ON -DMIRA_WITH_MBEDTLS=ON
cmake --build "$b" -j 6 --target mira_m27_entity_vocabulary_test mira_m27_world_state_test \
  mira_m2_observation_test mira_m2_simulator_test mira_m2_pipeline_test \
  mira_resident_observation_test mira_visual_session_test
cmake --build "$b" -j 6 --target mira_state_store mira_memory_host mira_android_adapter \
  mira_net_transport mira_openssl_transport mira_mbedtls_transport
ctest --test-dir "$b" -R '^mira_(m27_.*|m2_(observation|simulator|pipeline)|resident_observation|visual_session)_test$' --no-tests=error --output-on-failure
"$b/tests/mira_m27_entity_vocabulary_test"
"$b/tests/mira_m27_world_state_test"
test ! -e include/mira/temporal_policy.hpp
test ! -e src/temporal/temporal_policy.cpp
if compgen -G "tests/m26/*"; then exit 1; fi
if git grep --untracked -nE 'temporal_policy|ReactivePolicyRuntime|mira\.policy\.|policy_event_schema_name|TemporalHistory' -- CMakeLists.txt include src adapters examples tests; then exit 1; else test "$?" = 1; fi
objects=$(ar t "$b/libmira_core.a")
if grep -q temporal_policy <<< "$objects"; then exit 1; fi
targets=$(cmake --build "$b" --target help)
if grep -q mira_m26_ <<< "$targets"; then exit 1; fi
prefix=$(mktemp -d)
trap 'rm -rf -- "$prefix"' EXIT
cmake --install "$b" --prefix "$prefix"
test -f "$prefix/include/mira/world_state.hpp"
test ! -e "$prefix/include/mira/temporal_policy.hpp"
for inc in include "$prefix/include"; do
  echo '#include <mira/world_state.hpp>' | c++ -std=c++20 -I"$inc" -x c++ -fsyntax-only -
  if echo '#include <mira/temporal_policy.hpp>' | LC_ALL=C c++ -std=c++20 -I"$inc" -x c++ -fsyntax-only - 2>"$prefix/missing.log"; then exit 1; fi
  grep -F 'mira/temporal_policy.hpp: No such file or directory' "$prefix/missing.log"
done
python3 tools/check_docs.py .
python3 tools/check_architecture.py .
git diff --check
```

## 4. 实施与验收记录

2026-12-21：冻结 B01 范围与 M44-01 门禁。其余项未实施，Mira Maintainers 按 §2 逐项推进。

### 2026-12-21 · M44-01 完成

- 基准 `99fea7e6` 上的未提交工作树。Linux x86_64、GCC 13.3.0、CMake 3.28.3、Kairo `10e870b`、Mirador `2a9f483`。复用 `build/debug` 增量构建，配置及命令见 §3；无真实模型、网络服务或设备输入。
- G1：删除 2 件生产文件（1,544 物理行，含注释及空行）及 6 件 M26 专测；撤两项测试目标。Core 归档、目标和引用检查通过。源码与新安装前缀各自编译 `world_state.hpp` 成功，旧头两处均按预期失败，诊断明确为 `mira/temporal_policy.hpp: No such file or directory`。
- G2、G3：CTest 7/7 通过，无跳过。M27 为词表 6 例、世界状态 28 例，较旧版仅撤九种旧事件名称对照这一例。模拟器、坐标、管线、现场投影和视觉会话各一个目标通过。
- G4：Markdown 链接与围栏、架构检查（11 模块、16 项既有抑制、0 过时）、`git diff --check` 通过。另执行下列历史复验，首次 M43 检查发现 DEC-307 总索引的冻结工作项误追加 M44；恢复 `M43-07` 单一归属，实施另在本页跟踪，原检查不变，复验 M41–M43 均通过。

```bash
set -eo pipefail
for f in docs/plans/m{41-product-baseline,42-target-architecture,43-convergence-plan}.md; do
  sed -n '/^```bash$/,/^```$/p' "$f" | sed '1d;$d' | bash -e
done
```

本次证据不覆盖完整安装消费、跨平台链接或服务运行。新版契约尚未收窄，Mira Maintainers 在 05 完成后按 06 另用干净构建验证；运行场景按 B03、B07 验证。下一项为 M44-02。

## 5. M44-02 冻结：撤基线运行时与最小示例

状态：Completed。依据[资产 §1B、§1D、§4–5](../design/asset-convergence.md)、[DEC-307 第 1 条](../decisions/DEC-307-asset-convergence.md)及[公开契约版本规则](../decisions/DEC-002-public-contract-versioning.md)。`99fea7e6` 的 `include/mira/runtime_baseline.hpp` 与 `src/runtime/runtime_baseline.cpp` 合计 458 物理行。整头撤去，包含命令、结果、提交、配置、状态和独立生命周期；原消费者编译不再成立，仓外使用未知。无持久化命令迁移，不变更存续错误码、事件版本或授权。撤旧计时样本，不声称性能等价。

| 决策点 | 选择 | 被否备选 | 依据 |
| --- | --- | --- | --- |
| 状态所有者 | 仅撤演示命令表与独立执行器；正式任务仍归 MiraRuntime | 不把演示状态迁入服务 | 资产 §1D |
| 命令路径 | 以正式任务和操作完成命令验证顺序 | 不保留转发旧命令的门面 | DEC-307 第 1 条 |
| 派生视图 | 消费正式 receipt、outcome、快照和关闭报告 | 不再计算演示状态计数 | [Runtime](../../src/internal/mira/runtime.hpp) |
| 时序/幂等 | 按提交顺序检查控制序号，迟到完成不得改写终态 | 不以等待成功或计时替代断言 | [结算实现](../../src/runtime/runtime.cpp) |
| Executor 路由 | 复用正式串行路径与 Kairo 集成测试，显式消费结果 | 不增调度器、后台任务或故障命令 | [集成测试](../../tests/integration/executor_lifecycle_test.cpp) |
| 依赖登记 | 减 Core 源、公开头和示例；压力测试用既有模拟器依赖 | 不改模块边、预算或历史基线 | [架构治理](../project/architecture_governance.md) |

| 门禁 | 最小阅读集与验收条件 |
| --- | --- |
| [x] G1 | [Kairo 集成](../../tests/integration/executor_lifecycle_test.cpp)、[正式生命周期](../../tests/contract/runtime_lifecycle_test.cpp)、[M1](../../tests/m1/m1_core_test.cpp)：容量拒绝及恢复、异常、停止、排队取消、唤醒、定时及实时回收 |
| [x] G2 | [顺序压力](../../tests/stress/runtime_ordering_stress_test.cpp)：模拟器绑定、提交结算、至少一万条命令先提交再验序、完成后首个迟到结果无效且停机无未决；[离线回放](../../tests/m3/m3_replay_test.cpp)独立验证，不以迟到测试充当回放 |
| [x] G3 | [模拟器](../../tests/m2/m2_simulator_scenario_test.cpp)观察与离散输入；[M7 八项](../../tests/m7/)覆盖目录、信任、暴露、MCP、工具引用、技能撤销与索引、工作流投影和降级事件。只保留内部行为，不保留独立装配承诺 |
| [x] G4 | [安装消费](../../tests/cmake/RunInstalledConsumer.cmake)在临时数据目录通过；源码与新安装前缀均先编译存续头，再确认旧头缺失。归档、注册目标与源码无旧依赖；文档、架构、差异检查与 §4 历史复验通过 |

仓库根目录，Linux Debug。安装测试清空并重建专用 `consumer-check`；它仍包含待 03、05 处理的旧消费，不能作为新版契约验收。

```bash
set -eo pipefail
b=build/debug
cmake -S . -B "$b" -DCMAKE_BUILD_TYPE=Debug -DMIRA_BUILD_TESTS=ON -DMIRA_WARNINGS_AS_ERRORS=ON \
  -DMIRA_WITH_PNG=OFF -DMIRA_WITH_OPENSSL=ON -DMIRA_WITH_MBEDTLS=ON
cmake --build "$b" -j 6 --target mira_executor_integration_test mira_runtime_lifecycle_test \
  mira_m1_core_test mira_stress_test mira_m3_replay_test mira_m2_simulator_test \
  mira_m7_tool_{module,module_registry,module_exposure,module_mcp,reference,skill,runtime_wiring,runtime_skill}_test \
  mira_state_store mira_memory_host mira_android_adapter mira_net_transport mira_openssl_transport mira_mbedtls_transport
TMPDIR=$(mktemp -d) ctest --test-dir "$b" -R '^mira_(executor_integration|runtime_lifecycle|m1_core|stress|m3_replay|m2_simulator|m7_tool_.*|installed_consumer)_test$' --no-tests=error --output-on-failure
old='RuntimeBaseline|runtime_baseline|minimal_consumer|BaselineCommand|mira_replay_test|mira_benchmark_smoke|control_plane_benchmark|deterministic_replay_test'
if git grep --untracked -nE "$old" -- CMakeLists.txt include src adapters examples tests; then exit 1; else test "$?" = 1; fi
objects=$(ar t "$b/libmira_core.a")
targets=$(cmake --build "$b" --target help)
if grep -Eq "$old" <<< "$objects $targets"; then exit 1; fi
for inc in include "$b/consumer-check/prefix/include"; do
  test -f "$inc/mira/runtime.hpp" && test ! -e "$inc/mira/runtime_baseline.hpp" || exit 1
  echo '#include <mira/runtime.hpp>' | c++ -std=c++20 -I"$inc" -x c++ -fsyntax-only -
  if echo '#include <mira/runtime_baseline.hpp>' | LC_ALL=C c++ -std=c++20 -I"$inc" -x c++ -fsyntax-only - 2>"$b/m44-02-missing.log"; then exit 1; fi
  grep -F 'mira/runtime_baseline.hpp: No such file or directory' "$b/m44-02-missing.log"
done
python3 tools/check_docs.py .
python3 tools/check_architecture.py .
git diff --check
```

## 6. 2026-12-21 · M44-02 实施与验收记录

在 `99fea7e6` 的工作树上接续 01，环境同 §4，按 §5 增量构建。仅计 02，生产源码、示例、测试与 CMake 合计增 110、删 994，净减 884 物理行（含注释及空行，不含文档）。其中删除基线运行时头和实现共 458 行。撤去最小示例、旧命令计时样本及名为回放的旧顺序用例，未改正式 `MiraRuntime` 的实现。

- G1：[执行器集成测试](../../tests/integration/executor_lifecycle_test.cpp)直接验证单槽拒绝、异常经 future 传回后重新准入、阻塞唤醒、实时和定时回收。用受控单 worker 分别验证排队取消、执行中收到停止请求和完成后再取消，不再靠重复提交碰时机。旧命令 ID 专属查询随类型撤去。
- G2：[顺序压力测试](../../tests/stress/runtime_ordering_stress_test.cpp)绑定正式运行时与模拟器，先提交 9,998 条正常操作完成、1 条任务完成和 1 条迟到操作完成，再逐条核对回执序号和结果。迟到操作此前从未结算，返回 `NoOp/StaleObservation`，任务仍为 `Completed` 且控制序号不变，停机未决数为零。`replay` 标签改由实际读取记录的 [M3 离线回放](../../tests/m3/m3_replay_test.cpp)承接。
- G3：[环境契约](../../tests/contract/environment_contract_test.cpp)、M1、M2 验证观察、输入和接管；M7 八项目标验证 §5 所列工具行为。补齐[注册表初态及无证据不信任](../../tests/m7/m7_tool_module_registry_test.cpp)和[空集合协商投影的摘要一致性](../../tests/m7/m7_tool_module_exposure_test.cpp)，不再要求宿主独立装配这些模块。
- G4：§5 定向测试 15/15 通过，含隔离临时目录下的新前缀安装消费。另验环境契约和公开头 2/2 通过，共 17 个不同目标；执行器与压力测试各连续通过 10 次。源码与新安装前缀均能编译 `runtime.hpp`，旧头均按预期报 `mira/runtime_baseline.hpp: No such file or directory`。Core 归档、目标和源码查无旧依赖。§4 历史复验、文档、架构及差异检查通过。

补充命令：

```bash
cmake --build build/debug -j 6 --target mira_contract_test
ctest --test-dir build/debug -R '^mira_(contract|public_headers)_test$' --no-tests=error --output-on-failure
ctest --test-dir build/debug -R '^mira_(executor_integration|stress)_test$' --repeat until-fail:10 --no-tests=error --output-on-failure
```

本次仅验收 02 的撤除和行为移交，未跑全量、跨平台、实机、TSAN 或性能验证，不据此推断性能或并发安全。Mira Maintainers 在 05 收窄声明后按 06 验证干净构建与安装矩阵；服务运行在隔离真实效果后按 B03、B07 验证。下一项为 M44-03。

## 7. M44-03 冻结：只保留完整服务接线与离线摘要

状态：Completed。基准 `1eab175`，依据[资产 §1B、§4–5](../design/asset-convergence.md)、[入口 §3–4](../design/conversation-cutover.md)和 [DEC-307](../decisions/DEC-307-asset-convergence.md)。只裁示例、构建消费及相关验证；不修改服务实现、存储 schema 或既有错误码。宿主 SDK 声明与包版本留 05。原示例目标直接消失，不做转发。终端只接收目录及可选 `--message-ids`；旧选项应在打开目录前退出 2。MCP 清单解析失败不输出摘要，不连接、注册或授权。

| 决策点 | 选择 | 被否备选 | 依据 |
| --- | --- | --- | --- |
| 状态所有者 | CLI 仅提供本机身份、配置、通道；记忆和任务归完整服务 | 不自开存储或代行擦除，不以人代替 Agent 身份 | 资产 §4、入口 §3 |
| 命令路径 | `ManagedConversation::open` → `receive` → `close`，零输入仍由同一服务推进 | 不另启检查文件的循环、派发模式或遗忘命令 | DEC-301、307 |
| 派生视图 | 输出回复、回执诊断；摘要只读本地 JSON | 不把摘要当准入结论或复制工作状态 | 资产 §1B |
| 时序/幂等 | 保留原消息 ID、迟到拒绝、超时及重启防重；缺失已绑定身份时拒绝而非换键 | 不在终端重试发件或模拟恢复 | 入口 §4 |
| Executor 路由 | 沿用外部 Kairo、受管关闭和传输回收；测试消费已有任务结果，最后主线程关闭 | 不增异步路径或宿主轮询器 | 资产 §4 |
| 依赖登记 | 撤 `src/host` 私有包含、旧目标及安装三例；复用 M3、M4 测试依赖 | 不引入新生产边，不改架构基线 | [治理](../project/architecture_governance.md) |

下表按 `1eab175:examples/` 源文件核对，省略 `_host_consumer.cpp` 后缀（另列全名者除外）。保留行为断言，不要求旧装配本身继续可运行。

| 原示例 | 需保留的行为与测试去向 |
| --- | --- |
| `stateful_agent_consumer.cpp` | 事件、检查点与记忆跨进程重复写读、隔离和关闭移入 [M4 重启测试](../../tests/m4/m4_restart.cmake)；[回放](../../tests/m4/m4_stateful_replay_test.cpp) |
| `workflow_runtime` | [M9 执行](../../tests/m9/m9_execution_test.cpp)及控制，不保留宿主启动 IR |
| `context_assembly` | [检索](../../tests/m17/m17_context_retrieval_test.cpp)、[上下文管理](../../tests/m4/m4_context_manager_test.cpp)与 M36 准入 |
| `recovery_planner` | [恢复规划](../../tests/m4/m4_recovery_test.cpp)、[动作日志](../../tests/m1/m1_action_journal_test.cpp)不重发 |
| `memory_agent` | [M36](../../tests/m36/m36_memory_agent_test.cpp)事实、作用域和生命周期 |
| `reranker` | [Provider](../../tests/m3/m3_reranker_provider_test.cpp)和 [M18](../../tests/m18/m18_context_rerank_test.cpp)排序、失败降级 |
| `hybrid_retrieval` | [M4 混合召回接线](../../tests/m4/m4_hybrid_wiring_test.cpp)及 M18 |
| `extraction_supply` | [M4 抽取供给](../../tests/m4/m4_extraction_supply_test.cpp)及合并策略 |
| `interaction_recovery` | [M29 重启](../../tests/m29/m29_restart_replay_test.cpp)、澄清和恢复验证 |
| `subagent` | [M34 委派](../../tests/m34/m34_subagent_test.cpp)及子任务回收 |
| `subagent_tool` | [M35 工具](../../tests/m35/m35_subagent_tools_test.cpp)选择、调用与结果 |
| `runtime_scheduling` | [正式生命周期](../../tests/contract/runtime_lifecycle_test.cpp)补满队列普通拒绝、等待超时与回收；不保留宿主统计副本 |
| `model_price` | [M3 预算](../../tests/m3/m3_supervisor_budget_test.cpp)之外保留[网关 12 场景](../../tests/m3/m3_gateway_settlement_test.cpp)，含迟到扣费、事件和未知预留 |
| `working_context` | [M25](../../tests/m25/m25_host_orchestration_test.cpp)与[集成测试](../../tests/integration/working_context_host_test.cpp)验证快照和编排 |
| `verified_fact` | [事实契约](../../tests/contract/verified_fact_test.cpp)及 M4 固化、检查点 |
| `journaled_action_consumer.cpp` | [M1](../../tests/m1/m1_action_journal_test.cpp)派发、复核和重复操作防护 |

| 门禁 | 最小阅读集与验收条件 |
| --- | --- |
| [x] G1 | 上表测试通过；源目标、CTest 和[安装消费](../../tests/consumer/CMakeLists.txt)均无旧示例，保留安装主程序及交叉链接 |
| [x] G2 | [终端](../../examples/memory_chat.cpp)无私有包含、独立运行或管理权限；M37（`72c85a6:tests/m37/managed_conversation_process_test.py`）验证旧命令无副作用拒绝、重启防重；M30（`72c85a6:tests/m30/memory_chat_process_test.py`）验证隔离、普通及零输入履约。仅临时目录、模拟器、回环假模型，不接真实服务 |
| [x] G3 | [离线摘要](../../tests/m40/mcp_digest_test.py)正反例、[技能提示](../../tests/m30/m30_skill_hint_source_test.cpp)、记录擦除和作用域测试通过；不承诺旧 CLI 端到端功能 |
| [x] G4 | 文档、架构、差异检查与 §4 历史复验通过；不代替 05–06 的公开声明及平台矩阵 |

复用 §5 Linux Debug 配置，在仓库根目录运行（历史命令对应 `f519223`；04 后不再构建旧桥）：

```bash
set -eo pipefail
b=build/debug
cmake -S . -B "$b" -DCMAKE_BUILD_TYPE=Debug -DMIRA_BUILD_TESTS=ON -DMIRA_WARNINGS_AS_ERRORS=ON \
  -DMIRA_WITH_PNG=OFF -DMIRA_WITH_OPENSSL=ON -DMIRA_WITH_MBEDTLS=ON
cases=(runtime_lifecycle verified_fact m1_action_journal m3_{gateway,gateway_settlement,supervisor_budget,reranker_provider} \
  m4_{stateful_replay,context_manager,recovery,hybrid_wiring,extraction_supply,consolidation} m9_{execution,control} \
  m17_context_retrieval m18_context_rerank m25_{host_orchestration,loop_seam} working_context_host \
  m29_{restart_replay,clarification_recovery,recovery_verification} m30_{record_erasure,scope_forget,skill_hint_source} \
  m34_{subagent,subagent_lifecycle} m35_subagent_tools m36_{memory_agent,memory_agent_lifecycle,context_admission} managed_conversation)
targets=(); for t in "${cases[@]}"; do targets+=("mira_${t}_test"); done
cmake --build "$b" -j 6 --target "${targets[@]}" mira_m4_restart_probe mira_memory_chat mira_mcp_digest \
  mira_android_adapter mira_openssl_transport
cases+=(m4_restart installed_consumer memory_chat_process managed_conversation_process mcp_digest)
pattern=$(IFS='|'; echo "${cases[*]}")
TMPDIR=$(mktemp -d) ctest --test-dir "$b" -R "^mira_($pattern)_test$" --no-tests=error --output-on-failure
cmake --build "$b" --target help > "$b/m44-03-targets.txt"
ctest --test-dir "$b" -N >> "$b/m44-03-targets.txt"
if grep -E 'mira_.*_host_consumer|mira_(stateful|journaled_action)_consumer' "$b/m44-03-targets.txt"; then exit 1; fi
test "$(ls examples)" = $'mcp_digest.cpp\nmemory_chat.cpp'
python3 tools/check_docs.py .
python3 tools/check_architecture.py .
git diff --check
```

## 8. 2026-12-21 · M44-03 实施与验收记录

基准 `1eab175`，实施提交 `f519223`。环境同 §4，按 §7 复用 Linux Debug 目录增量构建，开启 Werror、OpenSSL 和 Mbed TLS，关闭 PNG。定向 CTest **38/38** 通过，无跳过。此次未改 `src/`、`include/` 或第三方。示例、测试、CMake 与 CI 增 528、删 5,750，净减 5,222 物理行（含注释和空行；按下方命令统计），不是生产代码减量。

- G1：原 16 个独立示例与 5 个辅助头退出示例目录，旧目标、CTest 和安装三例均未再注册；安装主程序构建、运行通过。新 [M4 探针](../../tests/m4/m4_restart_probe.cpp)由 CMake 在独占目录启动四次，核对重复写读、隔离和回收。[网关结算](../../tests/m3/m3_gateway_settlement_test.cpp)核对 12 个场景；[生命周期](../../tests/contract/runtime_lifecycle_test.cpp#L176)核对容量拒绝、等待超时后仍可回收。以上三个目标另各连续通过 10 次。
- G2：打开（`b94b27f:examples/memory_chat.cpp:259`）、收件（`b94b27f:examples/memory_chat.cpp:158`）、关闭（`b94b27f:examples/memory_chat.cpp:292`）只有一条服务路径。M37 验证六种旧调用形式均返回 2、无标准输出、目录保持为空；单缺任一身份文件不补建、不请求模型，同一消息重投不再发送。M30 以回环假模型验证普通及带 ID 输入、零入站到期履约、隔离、中断续办与重复派发防护。
- G3：保留的 [MCP 摘要](../../examples/mcp_digest.cpp#L44)无需修改。M40 校验固定摘要、参数及清单变化、无效输入拒绝且无摘要输出。技能提示来源、记录擦除与作用域测试通过；撤掉的是独立 CLI 装配，不是底层行为。旧命令的端到端操作不再支持。
- G4：§4 的 M41–M43 历史复验、文档链接和围栏、架构（11 模块、16 既有抑制、0 过时）、平台边界、下列格式与差异检查均通过。未刷新架构基线。

补充命令：

```bash
set -eo pipefail
git diff --no-renames --numstat 1eab175 f519223 -- .github CMakeLists.txt examples tests | awk '{a+=$1;b+=$2}END{print a,b,b-a}'
ctest --test-dir build/debug -R '^mira_(runtime_lifecycle|m3_gateway_settlement|m4_restart)_test$' --repeat until-fail:10 --no-tests=error --output-on-failure
if git grep -nE '(_host_consumer|stateful_consumer|journaled_action_consumer|memory_chat_(file|skill)\.hpp|memory_use_handoff\.hpp|journaled_simulator_host\.hpp|subagent_host_support\.hpp)' -- .github CMakeLists.txt tests examples; then exit 1; fi
if grep -nE 'src/host|DurableServices|ConversationLoop|AgentLoop|mira\.memory\.manage|--(forget-|inspect-file|serve-commitments)' examples/memory_chat.cpp; then exit 1; fi
clang-format --dry-run --Werror examples/memory_chat.cpp tests/m3/m3_gateway_settlement_test.cpp tests/m4/m4_restart_probe.cpp
python3 tools/check_platform_boundary.py .
git diff --check 1eab175 f519223
```

仅验收 03，不代表公开 SDK 已封闭。未运行全量、实机、真实模型、跨平台或性能验证。Mira Maintainers 下一项按 04 先移交 Android 必要验证再撤旧桥；05 收窄声明后按 06 另验干净构建、安装和 Android 双架构链接，服务运行另按 B03、B07 隔离验证。

## 9. M44-04 冻结：撤旧 Android 桥，保留平台构建

状态：Completed。基准 `18312d5`。按[资产 §1C、§4–5](../design/asset-convergence.md)及 [DEC-307](../decisions/DEC-307-asset-convergence.md)移交通用行为验证，再删 `adapters/android/`、`include/mira/adapters/android/`、专测与假宿主。旧 Miracle 失去链接能力，其他仓外调用未知。不改平台应用、模拟器、Mirador、通用工具链或部署数据。

**契约**（[DEC-002](../decisions/DEC-002-public-contract-versioning.md)）：撤 `Mira::android_adapter`、`AndroidHostAdapter`、dispatcher 和 Host ABI v1（含 `mira.host.tree.v1`、回调、错误码和租约）；旧代码在配置、编译或链接时失败，不保留运行时错误桩、别名、迁移或回退。不改 `IEnvironment`、`InputEvent`、通用错误和事件格式，不发布 SDK；包版本及消费面归 05。

| 决策点 | 选择 | 被否备选 | 依据 |
| --- | --- | --- | --- |
| 状态所有者 | 随桥移除回调表、帧和树租约、桥内制品缓存 | 不移入 Core 或模拟器 | 资产 §1C |
| 命令路径 | 继续由通用动作派发检查资格，平台最终输入留给未来宿主 | 不提供兼容分发器 | 资产 §5 |
| 派生视图 | 移除桥统计，保留观察质量、代次与动作日志 | 不伪造旧宿主统计 | 资产 §4 |
| 时序/幂等 | 验证取消、重复中断、派发前撤权、不确定回执不自动重发 | 不将中断等同永久撤权 | 资产 §5 |
| Executor 路由 | 删除桥的等待、关停和回调路径；沿用 Kairo 观察管线测试 | 不新增任务或替代 worker | DEC-307 |
| 依赖登记 | 撤策略中的旧模块与 tests 到它的边，同步治理图 | 不改基线、预算或引入新依赖 | [治理 §2–4](../project/architecture_governance.md) |

| 门禁 | 最小阅读集与验收条件 |
| --- | --- |
| [x] G1 | 删前及删后运行[通用环境](../../tests/contract/environment_contract_test.cpp)、[模拟器](../../tests/m2/m2_simulator_scenario_test.cpp)、[管线](../../tests/m2/m2_observation_pipeline_test.cpp)、[动作派发](../../tests/m3/m3_action_dispatch_test.cpp)：覆盖取消、中断、结构失权、单独撤销派发资格、无效输入零派发、时长保留和不确定回执 |
| [x] G2 | [构建](../../CMakeLists.txt)、[头检查](../../tests/headers/CMakeLists.txt)、安装消费通过，目标、CTest、头及导出无旧桥 |
| [x] G3 | [CI](../../.github/workflows/ci.yml)保留两架构，按[交叉消费脚本](../../tests/cmake/RunAndroidConsumerLink.cmake)从空安装前缀链接当前消费者，无旧桥；不代表设备运行或 06 新版消费验证 |
| [x] G4 | 同步 API、平台矩阵及历史引用，复验 M41–43、文档、架构、平台边界和差异 |

在仓库根目录运行；先在 §7 配置上执行 G1 通用部分，删桥后重配并复跑全段。交叉脚本重建各 preset 专用的 `-install` 和 `-consumer` 目录。

```bash
set -eo pipefail
b=build/debug
cmake -S . -B "$b" -DCMAKE_BUILD_TYPE=Debug -DMIRA_BUILD_TESTS=ON -DMIRA_WARNINGS_AS_ERRORS=ON \
  -DMIRA_WITH_PNG=OFF -DMIRA_WITH_OPENSSL=ON -DMIRA_WITH_MBEDTLS=ON
cases=(contract runtime_lifecycle m1_core m1_action_journal m2_{observation,simulator,pipeline} m3_action_dispatch)
targets=(); for t in "${cases[@]}"; do targets+=("mira_${t}_test"); done
cmake --build "$b" -j 6 --target "${targets[@]}" mira_workflow mira_memory_host mira_simulator_adapter \
  mira_state_store mira_net_transport mira_mbedtls_transport mira_openssl_transport
cases+=(public_headers installed_consumer)
pattern=$(IFS='|'; echo "${cases[*]}")
ctest --test-dir "$b" -R "^mira_($pattern)_test$" --no-tests=error --output-on-failure
cmake --build "$b" --target help > "$b/m44-04-targets.txt"
ctest --test-dir "$b" -N >> "$b/m44-04-targets.txt"
if grep -E 'mira_(m2_android_host_test|android_adapter)' "$b/m44-04-targets.txt"; then exit 1; fi
test ! -e include/mira/adapters/android
test ! -e adapters/android
export ANDROID_NDK_HOME=${ANDROID_NDK_HOME:-$HOME/Android/Sdk/ndk/26.3.11579264}
for arch in arm64 x86_64; do
  p=android-$arch-release
  cmake --preset "$p"
  cmake --build --preset "$p" -j 6 --target mira_core mira_workflow mira_memory_host mira_simulator_adapter \
    mira_net_transport mira_mbedtls_transport mira_state_store
  cmake -DSOURCE_DIR="$PWD" -DPROJECT_BUILD_DIR="$PWD/build/$p" \
    -DTOOLCHAIN_FILE="$PWD/cmake/toolchains/android-$arch.cmake" -P tests/cmake/RunAndroidConsumerLink.cmake
done
for prefix in "$b/consumer-check/prefix" build/android-{arm64,x86_64}-release-install; do
  test -f "$prefix/include/mira/environment.hpp"
  test ! -e "$prefix/include/mira/adapters/android"
  test -z "$(find "$prefix" -name '*mira_android_adapter*')"
  grep -rFq 'Mira::simulator_adapter' "$prefix/lib/cmake/Mira"
  if grep -rE 'android_adapter|mira_android_' "$prefix/lib/cmake/Mira"; then exit 1; fi
done
for f in docs/plans/m{41-product-baseline,42-target-architecture,43-convergence-plan}.md; do
  sed -n '/^```bash$/,/^```$/p' "$f" | sed '1d;$d' | bash -e
done
python3 tools/check_docs.py .
python3 tools/check_architecture.py .
python3 tools/check_platform_boundary.py .
git diff --check
```

## 10. 2026-12-21 · M44-04 实施与验收记录

基准 `18312d5`，实施提交 `39790b7`。删前运行 §9 八项通用测试及旧桥专测 **9/9**；删后 Linux Debug 按 §9 **10/10**，另跑下方 M3 闭环 **1/1**，均无跳过。两次运行有重叠，不累计为独立场景。复用既有构建目录，安装及消费者目录由测试脚本清空重建。Linux 环境同 §4；Android 使用 NDK 26.3.11579264、API 24、Release、Ninja。

- **G1 通用行为。** [环境契约](../../tests/contract/environment_contract_test.cpp#L59)保留零和显式时长，错误坐标前即便有合法动作也整批拒绝；重复中断及取消后观察与输入均不新增记录。[管线](../../tests/m2/m2_observation_pipeline_test.cpp#L238)覆盖在途取消，[生命周期](../../tests/contract/runtime_lifecycle_test.cpp#L200)验证释放失败不报正常关闭。[模拟器](../../tests/m2/m2_simulator_scenario_test.cpp#L336)从可读结构切到注入失权：可选项缺失仍有画面并标明降级，必需项失败，不能复用旧树。该模拟器将组件失败归为缺失，未模拟系统权限回调。[派发](../../tests/m3/m3_action_dispatch_test.cpp#L227)增加仅撤权、不取消且代次不变的情形，执行次数和持有租约均为零；同文件第 260 行起验证不确定结果须复核、不重发。[闭环](../../tests/m3/m3_agent_loop_test.cpp#L142)保留问题 #23 的严格观察请求约束，不依赖旧桥。
- **G1 裁撤边界。** `18312d5:tests/m2/m2_android_host_abi_test.cpp` 的 ABI 生命周期、重复和未知回调、超大载荷、帧与树租约计数、桥内制品注入与容量、假宿主 60,000 ms 上限均随其实现退出。继续验证[代次、帧制品和显示目标](../../tests/m2/m2_simulator_scenario_test.cpp#L299)。未把旧协议、设备上限或租约模型移入 Core。
- **G2 安装面。** 旧构建和测试目标不再列出。源码及 Linux 安装头先正向编译模拟器，再逐个包含旧三头，六次均因指定头不存在而失败。三个安装前缀各有 127 个 Mira `.hpp`；Linux 导出 9 个、Android 各 8 个 `Mira::` 目标。均含模拟器、无旧桥目录、库、导出或符号。未用增量构建目录中的旧产物判断安装内容。
- **G3 交叉验证。** [交叉消费](../../tests/cmake/RunAndroidConsumerLink.cmake)两次通过；`file` 确认为 Android AArch64、x86-64 ELF。仅链接当前消费者，未启动设备或服务。旧 Miracle 不再可直接链接，未改任何外部仓库。
- **G4 复验。** M41–43 通过（M43：8 批、15 场景、35 项需求，仅规划），文档、平台边界、格式、Git 差异通过；架构 10 模块、16 个存量项、0 新增、0 失效，未刷新基线。旧桥两实现 1,455 行、三头 605 行，共撤 **2,060** 行；另撤专测和假宿主 1,334 行。含通用断言、注释、构建、CI 及策略等非文档差异共增 67、删 3,470，净减 3,403 物理行。

补充复现（§9 后，Linux Bash）：

```bash
set -eo pipefail
b=build/debug
cmake --build "$b" -j 6 --target mira_m3_agent_loop_test
ctest --test-dir "$b" -R '^mira_m3_agent_loop_test$' --no-tests=error --output-on-failure
clang-format --dry-run --Werror tests/contract/environment_contract_test.cpp tests/m2/m2_simulator_scenario_test.cpp \
  tests/m3/m3_{action_dispatch,agent_loop}_test.cpp include/mira/environment.hpp src/model/agent_loop.cpp
git diff --no-renames --numstat 18312d5 39790b7 -- .github CMakeLists.txt examples tests include src adapters tools |
  awk '{a+=$1;b+=$2}END{print a,b,b-a}'
for inc in include "$b/consumer-check/prefix/include"; do
  printf '#include <mira/adapters/simulator/simulator_environment.hpp>\n' | c++ -std=c++20 -I"$inc" -x c++ -fsyntax-only -
  for h in host_abi.h host_dispatcher.hpp android_host_adapter.hpp; do
    if printf '#include <mira/adapters/android/%s>\n' "$h" | LC_ALL=C c++ -std=c++20 -I"$inc" -x c++ -fsyntax-only - 2>"$b/m44-04-include.log"; then exit 1; fi
    grep -F "mira/adapters/android/$h: No such file or directory" "$b/m44-04-include.log"
  done
done
for prefix in "$b/consumer-check/prefix" build/android-{arm64,x86_64}-release-install; do
  echo "$prefix"
  grep -c '^add_library(Mira::' "$prefix/lib/cmake/Mira/MiraTargets.cmake"
  find "$prefix/include/mira" -name '*.hpp' | wc -l
  nm -C "$prefix"/lib/libmira_*.{a,so} > "$b/m44-04-symbols.txt"
  grep -Fq 'SimulatorEnvironment::observe' "$b/m44-04-symbols.txt"
  if grep -E 'mira_android_host_|AndroidHostAdapter|HostDispatcherBridge|mira::adapters::android::' "$b/m44-04-symbols.txt"; then exit 1; fi
done
file build/android-{arm64,x86_64}-release-consumer/mira_installed_consumer
```

本次未跑全量、Windows、消毒器、干净构建矩阵或设备运行。Mira Maintainers 在 05 冻结并交付新版声明后按 06 重新验证源码及安装消费、反例与双架构链接；全量回归按 B07 执行。设备权限、观察、输入及资源释放须由平台维护者在 Mirage 成熟、Miracle 重建并具备隔离设备后另验，不沿用旧桥证据。

## 11. M44-05 冻结：唯一宿主声明和适配面

状态：Completed。基准 `b94b27f`。按[资产 §4–5](../design/asset-convergence.md)、[入口 §3–4](../design/conversation-cutover.md)、[收件 §2–3](../design/host-intake.md)、[控制 §3–4](../design/runtime-lifecycle.md)和 [B01](../design/implementation-sequence.md) 收窄 127 个安装头及其传递引用。只验契约，禁止用旧循环兑现新版收件。

**契约**（DEC-002、301、307、308）：C++20 包 1.0.0，源码破坏性替换，精确版本匹配，不承诺 ABI。不改事件、持久化及 Workflow IR schema，不迁移、不回退。宿主向 `ManagedConversation::open` 提交部署范围、外部 Kairo、认证与渠道、环境、模型、工具和预算；`receive` 唯一收件，区分可靠受理、拒绝、写入不明。只读核对与观察、控制、提交人工流程定义和关闭不能带入新对话。B01 `open` 显式返回 `UnsupportedCapability`，不触碰数据或启动工作；B02–B07 分批验证运行语义，不发布中间 SDK。离线 MCP 只输出摘要。

| 决策点 | 选择 | 被否备选 | 依据 |
| --- | --- | --- | --- |
| 状态所有者 | Mira 负责收件、工作、授权、效果与记忆，宿主提供事实 | 公开可写库或调度器会留下第二写者 | 收件 §2 |
| 命令路径 | 仅 `open + receive`；控制与定义提交分别建模 | 不以旧同步整轮包装新回执 | 入口 §3 |
| 派生视图 | 原输入核对、工作进度、历史和通知分离 | 不用通知或预览冒充送达 | 收件 §2–3 |
| 时序/幂等 | 来源、渠道及稳定 ID 核对；操作 ID 与控制代次独立；等待超时不撤回 | 不换号重发或让旧释放解除接管 | 控制 §3 |
| Executor 路由 | 仅借用已初始化 Executor，宿主在回收后关闭；本项不派发 | 不增线程、定时器或内部 owner | DEC-308 |
| 依赖登记 | 私有共享声明归 `src/internal`，网络与宿主仍归各自模块，不新增边、外部头族或预算 | 不按安装路径过滤后继续向源码消费暴露实现 | DEC-307 |

| 门禁 | 最小阅读集与反例 | 通过条件 |
| --- | --- | --- |
| [x] G1 | `include/mira`、`tests/headers`、`tests/consumer` | 全部公开头独立编译，消费仅凭公开路径链接；无效版本不能匹配 |
| [x] G2 | `examples`、`tests/m40/mcp_digest_test.py` | 终端只接新入口；摘要不授权，保留拒绝用例 |
| [x] G3 | `tests/m37`、`tests/m40`、旧安装消费者 | 原进程和内部持久化、流程、模拟器、传输行为有测试承接，不对外分发测试装配 |
| [x] G4 | CMake、策略、决策、手册 | 安装头与源码一致、文档和静态门禁通过；干净双消费反例矩阵属 06 |

```bash
set -eo pipefail
b=build/debug
cmake -S . -B "$b" -DCMAKE_BUILD_TYPE=Debug -DMIRA_BUILD_TESTS=ON -DMIRA_WARNINGS_AS_ERRORS=ON \
  -DMIRA_WITH_PNG=OFF -DMIRA_WITH_OPENSSL=ON -DMIRA_WITH_MBEDTLS=ON
cases=(managed_conversation managed_tools managed_turn_admission internal_components m2_simulator m4_store_open m9_execution)
targets=(); for t in "${cases[@]}"; do targets+=("mira_${t}_test"); done
cmake --build "$b" -j 8 --target "${targets[@]}" mira_memory_chat mira_mcp_digest mira_chat_fixture mira_openssl_transport
cases+=(host_entry memory_chat_process managed_conversation_process mcp_digest public_headers installed_consumer)
pattern=$(IFS='|'; echo "${cases[*]}")
ctest --test-dir "$b" -R "^mira_($pattern)_test$" --no-tests=error --output-on-failure
diff -r include/mira "$b/consumer-check/prefix/include/mira"
for f in docs/plans/m{41-product-baseline,42-target-architecture,43-convergence-plan}.md; do
  sed -n '/^```bash$/,/^```$/p' "$f" | sed '1d;$d' | bash -e
done
python3 tools/check_docs.py .
python3 tools/check_architecture.py .
python3 tools/check_platform_boundary.py .
git diff --check
```

## 12. 2026-12-21 · M44-05 实施与验收记录

基准 `b94b27f`，实施提交 `6c2dde5`。Linux x86_64，GCC 13.3.0、CMake 3.28.3（Unix Makefiles）、Kairo `10e870b`、Mirador `2a9f483`、Mbed TLS `068ff08`。复用 Debug 构建，测试、示例、警告即错误、OpenSSL 和 Mbed TLS 开，PNG 及消毒器关。按 §11 **13/13**；另跑完整构建和 CTest **231/231**，无跳过。两组有重叠，不相加。旧行为仅用隔离夹具、模拟器与本地脚本端点，不连接真实模型或渠道。

- **G1 声明与消费。** [清单](../../tests/headers/CMakeLists.txt#L9)逐头独立编译；源码和重建的安装前缀均为 **20** 个 Mira 头，逐文件相同。原 127 个中 112 个转入私有目录，补 5 个公开头；减少的是外部可见面，不等于删除 107 个实现。[消费工程](../../tests/consumer/CMakeLists.txt)精确匹配 1.0.0、拒绝 0.1；[调用端](../../tests/consumer/main.cpp)编译实例操作，验证模拟器、传输和无效配置。安装导出不含私有路径和测试装配。
- **G2 唯一入口。** [声明](../../include/mira/managed_conversation.hpp#L127)只允许通过 `open` 建立服务、`receive` 收件。[实现](../../src/host/host_service.cpp)返回 `UnsupportedCapability`；消费者验证未调回调。[终端进程](../../tests/contract/host_entry_test.py)普通输入和带 ID 输入均明确拒绝启动，旧 `--inspect-file` 参数被拒，退出时无输出正文、临时目录仍为空。[离线摘要](../../adapters/net/mcp_digest.cpp)与[拒绝用例](../../tests/m40/mcp_digest_test.py)通过；不赋予执行权限。
- **G3 行为移交。** [内部组件](../../tests/contract/internal_components_test.cpp)承接旧消费者中存储、恢复和流程等行为。两项历史进程回归改用本地夹具（`72c85a6:tests/m37/chat_fixture.cpp`），不再充当新版消费者。`libmira_memory_host.a` 只有 `durable_memory_recovery_host.cpp.o`、`host_service.cpp.o`；五个旧整轮编译单元仅进[测试库](../../tests/CMakeLists.txt#L3)。首次全量 228/231：M25 编排和 M27 实体词表、世界状态扫描仍读旧头位置。只更新[循环](../../tests/m25/m25_host_orchestration_test.cpp#L79)和[世界状态](../../tests/m27/m27_support.hpp#L335)读取路径及注释，保留原断言，复跑通过。
- **G4 治理。** 修正单文件根未被遍历、非适配头一律判为 Core 的问题；纳入公开、内部和 Mirador 构建树头。[路径反例](../../tests/tools/architecture_paths_test.py) 2/2。架构 10 模块、16 个存量项、0 新增、0 失效，不刷新基线。M41–43 规划检查、文档、平台边界、依赖锁与 SBOM、变更 C++ 文件格式和 Git 差异检查通过。

补充复现（Linux Bash，§11 配置后，两个 CTest 命令组须串行，避免同时重建安装前缀）：

```bash
set -eo pipefail
b=build/debug
cmake --build "$b" -j 8
ctest --test-dir "$b" -j 4 --output-on-failure
p="$b/consumer-check/prefix"
test "$(find "$p/include/mira" -type f | wc -l)" -eq 20
diff -r include/mira "$p/include/mira"
ar t "$b/libmira_memory_host.a"
test -d "$p/lib/cmake/Mira"
if grep -RE 'src/internal|turn_fixture|chat_fixture' "$p/lib/cmake/Mira"; then exit 1; fi
python3 tests/tools/architecture_paths_test.py
python3 tools/check_sbom.py .
git diff --name-only --diff-filter=AMR b94b27f 6c2dde5 -- '*.hpp' '*.cpp' | xargs clang-format --dry-run --Werror
```

**未验与责任。** M44 仍在进行。Mira Maintainers 在 06 冻结后再跑干净源码和安装双消费、逐项旧操作及类型反例、可选配置、关闭示例和测试、Android 双架构链接；04 结果不替代本次变更后的复验。B01 禁止启动新版服务，不证明持久受理、交付、防重、恢复或关闭已运行。Mira Maintainers 从 B02 起在隔离环境验证运行语义（含关闭超时、出错、继续回收），B07 复验完整服务；真实宿主和设备不在本项范围，不发布 SDK。

## 13. M44-06 冻结：独立消费与声明边界

状态：Completed。基准 `e9f7339`。依据[资产 §4–5](../design/asset-convergence.md)、[对话切换 §3–4](../design/conversation-cutover.md)及[实施顺序 §2](../design/implementation-sequence.md)。本项只验 B01 的公开编译、链接及停用边界；不启动服务、不把编译通过当作运行证明。

**契约。** 版本仍为 1.0.0，类型仍为 §11 的 20 个头、`ManagedConversation` 与宿主适配契约；无新 schema；`open` 仍返回 `UnsupportedCapability`，旧声明必须不可见；源码和安装消费者只获相同的公开权限。按 DEC-307 保留实际导出目标的链接依赖，不要求消费者手动补库。

| 决策点 | 选择 | 被否备选 | 依据 |
| --- | --- | --- | --- |
| 状态所有者 | 各配置独占构建、安装和消费目录 | 不复用带历史文件的前缀 | 资产 §5 |
| 命令路径 | 同一 [main.cpp](../../tests/consumer/main.cpp) 分别走源码子项目与 EXACT 包 | 不另建宿主或直接链接内部实现 | 对话切换 §4 |
| 派生视图 | 从真实消费编译参数派生反例，按实建目标解析依赖 | 不能只查文件名或开关 | DEC-307 |
| 时序/幂等 | 每配置先正例后逐项负例，重跑用新目录；无业务事件、去重、取消或 deadline 变化 | 任意失败不算通过 | 资产 §5 |
| Executor 路由 | 沿用消费者外部持有 Kairo、先停传输后关闭；无新增异步任务 | 不新增运行设施 | §11 |
| 依赖登记 | 仅 tests 消费工程与既有 CMake 包，运行模块、头族、策略、基线不变 | 不扩大 include 路径或改第三方 | DEC-307 |

- [x] G1：Linux 干净源码、安装双消费，PNG/OpenSSL/Mbed TLS 全开与全关，关闭示例和测试；核对 [20 头](../../tests/headers/CMakeLists.txt)自包含、依赖、运行库、正例与拒绝启动。
- [x] G2：以上四种接入均用全体公开头单测 `start`、`resolve_turn`、`admit_turn`、`execute_turn`、`open_follow_ups`、`confirm_follow_up`、`project_tools`；单测 `AgentLoop`、`ConversationLoop`、`MiraRuntime`、`RecoveryPlanner`、`DurableMemoryRecoveryHost`、`WorkflowRecoveryOrchestrator`、`WorkflowRuntime`、`SqliteCheckpointStore`、`SqliteMemoryStore`、`RuntimeBaseline`、`TurnEngine`。只接受对应名字缺失诊断。
- [x] G3：[Android 安装消费](../../tests/cmake/RunAndroidConsumerLink.cmake)双架构交叉链接，检查 ELF、运行库依赖及无旧桥符号，不执行。
- [x] G4：相关 Debug 测试、规划、架构、文档、平台、SBOM、格式及差异检查。

复现（仓库根目录，Linux Bash，NDK r26d，构建目录必须是新的）：

```bash
set -eo pipefail
export ANDROID_NDK_HOME=${ANDROID_NDK_HOME:-$HOME/Android/Sdk/ndk/26.3.11579264}
mkdir -p build
root=$(mktemp -d "$PWD/build/m44-06.XXXXXX")
for arch in arm64 x86_64; do
  b="$root/android-$arch"
  cmake --preset android-$arch-release -B "$b" -DMIRA_BUILD_EXAMPLES=OFF -DMIRA_BUILD_TESTS=OFF
  cmake --build "$b" -j 10 --target mira_core mira_workflow mira_memory_host mira_simulator_adapter mira_net_transport mira_mbedtls_transport mira_state_store
  cmake -DSOURCE_DIR="$PWD" -DPROJECT_BUILD_DIR="$b" -DTOOLCHAIN_FILE="$PWD/cmake/toolchains/android-$arch.cmake" -P tests/cmake/RunAndroidConsumerLink.cmake
  p="$b-install"; exe="$b-consumer/mira_installed_consumer"
  file "$exe"; readelf -d "$exe" | grep NEEDED
  diff -r include/mira "$p/include/mira"
  if grep -rE 'src/internal|turn_fixture|chat_fixture|android_adapter|mira_android_|Mira::openssl_transport' "$p/lib/cmake/Mira"; then exit 1; fi
  nm -C "$p"/lib/libmira_*.{a,so} > "$b.nm"
  if grep -E 'mira_android_host_|AndroidHostAdapter|HostDispatcherBridge|mira::adapters::android::' "$b.nm"; then exit 1; fi
  nm -C "$exe" | grep -E 'exercise\(|ManagedConversation::open\('
done
python3 tests/consumer/check_contract.py "$root/linux" 10
```

## 14. 2026-12-21 · M44-06 实施与验收记录

基准 `e9f7339`，实施提交 `c5c26ff`。**M44 六项与 B01 退出条件全部通过，关闭本批。** 源码和安装接入提供相同的对话契约，所查旧声明均不可见；这不证明已能对话。`open` 仍明确拒绝启动，不发布 SDK，不切换宿主。

环境：Ubuntu 24.04 x86_64，GCC 13.3.0、CMake 3.28.3、Ninja 1.13.2，Kairo `10e870b`、Mirador `2a9f483`、Mbed TLS `068ff08`、SQLite 3.53.4。§13 的 Linux 独立工程为 Debug `-g0`，测试、示例关。只用本地模拟器、错误 CA 路径和单像素图，不发真实模型请求或平台动作。

| 门禁 | 结果与证据 |
| --- | --- |
| G1 正向 | [消费矩阵](../../tests/consumer/check_contract.py) **4/4**：PNG、OpenSSL、Mbed TLS 全开与全关各建一个干净源码子项目，再分别安装到新前缀并在新工程 `find_package`。各次均编译、链接并运行[消费者](../../tests/consumer/main.cpp)，覆盖模拟器、传输启动关闭、服务拒绝且未调用宿主回调。两前缀与源码的 20 头内容一致，四次逐头独立编译链接 **80/80**。安装消费者只用本前缀头，无内部路径。全开 `ldd` 解析到对应构建或安装目录的 Mbed TLS 适配器及系统 libssl、libpng，全关无三库，均无缺失库。 |
| G2 反向 | **72/72**：每次用 `main.cpp` 实际编译参数包含所有公开头，先编译 `ServiceConfig` 和 `receive`，再分开编译 §13 各个名字。28 次旧操作均报指定名字不是 `ManagedConversation` 成员，44 次类型均报指定名字不是 `mira` 类型。只接受单条对应错误；缺头、缺库、私有或重载歧义均不算。故意把 `receive`、`ServiceConfig` 当作反例，两次均被检查器拒绝。 |
| G3 Android | NDK 26.3.11579264，Clang 17.0.2，API 24、Release，测试和示例关。两份全新构建在包修复后均重新配置、构建和安装链接 **2/2**。`file` 为 AArch64、x86-64，解释器均为 `/system/bin/linker64`，ELF 均依赖 `libmira_mbedtls_transport.so`。`nm` 可见 `open` 和实例接口验证函数，安装库无 §13 所列旧桥符号，导出无旧桥、内部路径和 OpenSSL 目标。头与源码相同。 |
| G4 回归 | Linux Debug 复用 `build/debug`，测试、示例、警告即错误、两种 TLS 开，PNG 和消毒器关。全量 CTest **231/231**，无跳过，含宿主入口、安装消费者、头自包含与平台通用行为。M41–43 规划、文档、平台边界、锁与 SBOM、格式、Git 检查通过。架构路径测试 **2/2**；10 模块，16 项存量，0 新增、0 失效。 |

**发现和修复。** 基准安装包仅链接 `Mira::openssl_transport` 就会在生成消费工程时报告 `OpenSSL::SSL` 目标不存在。原消费者未链接该目标。静态库的私有依赖进入了导出的链接接口；[构建规则](../../CMakeLists.txt)现在根据实际静态目标生成[包依赖](../../cmake/MiraConfig.cmake.in)，同一探针已通过。全开验证 OpenSSL 3.0.13、libpng 1.6.43；全关额外禁止发现两依赖仍能构建运行。另在 Linux 请求 OpenSSL 但禁止发现时，仅验证配置不导出该适配器、包内查找条件为关。Android 同样不会因此引入宿主 OpenSSL。

补充复现（接 §13，`root` 沿用上述临时目录）：

```bash
set -eo pipefail
cmake -S tests/consumer -B "$root/blocked-deps" -G Ninja -DCMAKE_PREFIX_PATH="$root/linux/minimal/prefix" \
  -DCMAKE_DISABLE_FIND_PACKAGE_OpenSSL=TRUE -DCMAKE_DISABLE_FIND_PACKAGE_PNG=TRUE
cmake --build "$root/blocked-deps" -j 2
"$root/blocked-deps/mira_installed_consumer"
cmake -S tests/consumer -B "$root/skip-openssl" -G Ninja -DMIRA_SOURCE_DIR="$PWD" -DMIRA_BUILD_TESTS=OFF \
  -DMIRA_BUILD_EXAMPLES=OFF -DMIRA_WITH_PNG=OFF -DMIRA_WITH_OPENSSL=ON -DMIRA_WITH_MBEDTLS=OFF -DCMAKE_DISABLE_FIND_PACKAGE_OpenSSL=ON
tail -10 "$root/skip-openssl/mira/MiraConfig.cmake"
if grep -F 'MIRA_CONSUMER_HAS_OPENSSL' "$root/skip-openssl/build.ninja"; then exit 1; fi
b=build/debug
cmake -S . -B "$b" -DCMAKE_BUILD_TYPE=Debug -DMIRA_BUILD_TESTS=ON -DMIRA_BUILD_EXAMPLES=ON \
  -DMIRA_WARNINGS_AS_ERRORS=ON -DMIRA_WITH_PNG=OFF -DMIRA_WITH_OPENSSL=ON -DMIRA_WITH_MBEDTLS=ON
cmake --build "$b" -j 8
ctest --test-dir "$b" -j 4 --output-on-failure
for f in docs/plans/m{41-product-baseline,42-target-architecture,43-convergence-plan}.md; do
  sed -n '/^```bash$/,/^```$/p' "$f" | sed '1d;$d' | bash -e
done
python3 tools/check_docs.py .
python3 tools/check_architecture.py .
python3 tools/check_platform_boundary.py .
python3 tests/tools/architecture_paths_test.py
python3 tools/check_sbom.py .
clang-format --dry-run --Werror tests/consumer/main.cpp
git diff --check e9f7339
```

**未验与责任。** 本批不含 Windows 复跑（本机 Linux，新组合由 Mira Maintainers 在 Windows CI 验证）、Android 设备运行（未来 Miracle 重建后由平台维护者验证）或新版运行语义。Mira Maintainers 待 B02 获准后在隔离环境推进可靠受理、效果交接、恢复与关闭，B03 验单轮，B07 完整复验。只读核对 Mirage `b160389`：构建脚本未见 `src/internal`，但 `integration/mira/CMakeLists.txt:68–72` 仍直接链接流程和状态库，`integration/mira/src/model_layer.cpp:1878`、`desktop_atom_toolset.cpp:1568,1791` 仍调用已撤的 `execute_turn`、`project_tools`。不是新版可用性证据。B08 由 Mirage 集成者在 B07 通过后改接并复验，不为旧宿主重新开放装配。

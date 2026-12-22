# M44：新版公共契约与旧资产裁撤

> 状态：In Progress · 更新日期：2026-12-21 · 负责人：Mira Maintainers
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
| [ ] `M44-03` | 逐项核对行为验证去向，再撤其余 16 个独立示例（与 02 共 17 个）。`memory_chat` 只保留完整接线，撤 `--inspect-file` 自组循环；`mcp_digest` 仅作离线摘要，不联网、不授予执行权 | [资产 §1B、§4–5](../design/asset-convergence.md) |
| [ ] `M44-04` | 先保留中断、失权与输入验证，再撤旧 Android 桥、ABI 和专用构建测试。保留通用交叉构建，两个架构最终均须通过 06 | [资产 §1C、§5](../design/asset-convergence.md) |
| [ ] `M44-05` | 冻结并收窄宿主声明及传递头：完整 `open + receive`、必要的控制查询及适配契约；同步两种示例、包版本与消费工程。不得暴露可独立装配的实现 | [入口 §3–4](../design/conversation-cutover.md)、[资产 §1A、§4](../design/asset-convergence.md) |
| [ ] `M44-06` | 干净源码及安装消费先正向编译链接，再逐项验证七个旧操作、循环、恢复器、流程运行器、可写库及基线运行时因声明不可见失败。核对头自包含、运行库、可选配置、关闭示例与测试、Android 双架构链接 | [资产 §5](../design/asset-convergence.md)、[安装测试](../../tests/cmake/RunInstalledConsumer.cmake)、[交叉链接](../../tests/cmake/RunAndroidConsumerLink.cmake) |

全部工作项和对应门禁通过才关闭 B01。03–06 在动各自代码前另冻结契约清单、依赖、具体命令与反例。若旧消费者依赖待删契约，须同时调整消费者，不以缺头、缺库或关闭测试冒充负例通过。尚无新版承接的必要验证不能随旧目标消失。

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
| 派生视图 | 消费正式 receipt、outcome、快照和关闭报告 | 不再计算演示状态计数 | [Runtime](../../include/mira/runtime.hpp) |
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

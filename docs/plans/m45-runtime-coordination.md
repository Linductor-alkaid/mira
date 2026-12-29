# M45：运行协调与可靠收件的首个实施切片

> 状态：Completed · 更新日期：2026-12-21 · 负责人：Mira Maintainers
>
> 所属：[实施总计划](mira-implementation-plan.md) · 前置：[M44](m44-public-contract-and-retirement.md) 已完成 · 发布点：Mira 内部受限验证，不接 Mirage。

## 1. 目标与范围

**B02 已完成。** 以下记录按实施时的代码阅读。M48-06 已撤销会话接管，资源占用由相关工具与平台处理；[DEC-335](../decisions/DEC-335-remove-interaction-memory-path.md) 已撤旧交互记忆路径。正式服务见 [M46 §2.16](m46-conversation-capability.md)。

首个切片只处理收件路径中已确认的执行池占用等待：上下文块由有界输入值纯计算得到，不应在持有收件串行化范围时再提交同一 Executor 并同步等待。先解除该等待，再继续处理运行协调的任务交接、未结工作、关闭与恢复；本批不启动完整对话服务，不接真实模型、工具、平台效果或 Mirage/Miracle。

依据：[运行收敛 §2、§4–5](../design/runtime-convergence.md)、[运行生命周期 §2、§4–5](../design/runtime-lifecycle.md)、[DEC-302](../decisions/DEC-302-runtime-convergence.md)、[DEC-308](../decisions/DEC-308-implementation-sequence.md)。

## 2. 工作项与退出条件

| 工作项 | 交付及最低门槛 | 状态 |
| --- | --- | --- |
| `M45-01` | 移除 `prepare_context` 的同池同步等待；保留有界上下文内容、错误语义和收件串行化；小池所有 worker 被占用时，新收件不因上下文组装等待而超时或遗留未消费 future | Completed |
| `M45-02` | 在内部可控边界验证原件写入前后中断、交接前核权与最小必记依据 | Completed |
| `M45-03` | 验证取消、提交拒绝、异常、超时、关闭和当时的 Human Takeover 的收敛；确认未回收不能重开 | Completed |

本批关闭条件：M45-01、M45-02、M45-03 的生产路径审查、针对性测试、文档、架构和代码格式检查通过；不得以扩大线程数、静默重试、第二执行器或新持久队列替代。

## 3. M45-01 冻结

### 3.1 行为、所有权与契约

- 行为：在 `InteractionCoordinator::submit_impl` 中构造候选任务上下文时，直接执行 `assemble_context`；上下文是候选任务的派生字符串，不引入新的可变状态。
- 状态所有者：收件账本、注册表和 pending 队列仍由 `InteractionCoordinator::Impl` 所有；Runtime 任务状态仍由 `MiraRuntime` 所有；上下文块仅是注册表投影。
- 最小契约：不新增公共类型、schema、错误码或调用入口；保留现有输入拒绝、背压和 Runtime 命令错误语义。
- 生产路径：`InteractionCoordinator::submit_input` → `submit_impl` → `prepare_context` → `assemble_context`。
- 复用：复用已有纯函数 `assemble_context`，不新增上下文服务、缓存或执行器。

### 3.2 时序、取消与 Executor

- 同一 `submit_mutex` 下保持输入受理顺序；上下文组装不再排队，不再产生迟到 future，也不改变 ledger 首次受理事实。
- 该步骤无网络、存储、平台调用和阻塞等待；不需要取消句柄。后续 Runtime 命令仍按既有 `CommandHandle::outcome` deadline 处理，不能将超时解释为命令未生效。
- 本批不改变宿主 Kairo owner、关闭顺序或其它异步路径；不新增 Executor 能力缺口反馈。

### 3.3 验收与最小阅读集

- `tests/m29/m29_lifecycle_test.cpp`：用两个阻塞 worker 填满小池，验证一次新输入仍能完成收件/路由，且不产生上下文准备的退休积压。
- `src/interaction/interaction_coordinator_support.hpp`、`src/interaction/interaction_coordinator.cpp`、`tests/m29/m29_support.hpp`。
- 命令：针对性构建并运行 `mira_m29_lifecycle_test`，随后运行文档、架构、格式和差异检查；全量测试按后续批次执行。

### 3.4 决策记录

| 决策点 | 选择 | 被否备选 | 依据 |
| --- | --- | --- | --- |
| 状态所有者 | `InteractionCoordinator::Impl` 与 `MiraRuntime` 保持现有所有权 | 增加 ContextService 或第二缓存 | 运行收敛 §4 |
| 命令路径 | 收件调用纯组装，Runtime 命令仍走现有控制上下文 | 在收件锁内提交并等待普通池任务 | 运行收敛 §2、DEC-302 |
| 派生视图 | `context_block` 由候选任务值即时派生 | 保存独立上下文状态 | 阶段冻结协议 §2 |
| 时序/幂等 | 受理顺序不变；无 future 超时和迟到结果 | 扩大超时、静默重试、增加池容量 | M43-02 反例 3 |
| Executor 路由 | 本切片无异步路由；其它工作不变 | 自建线程、第二 Executor、fire-and-forget | 根 AGENTS.md |
| 依赖登记 | 无新增跨模块依赖 | 修改 architecture policy | 现有模块边界 |


## 5. M45-02 冻结：原件、交接与最小必记依据

### 5.1 行为与非目标

M45-02 只验证新版 Mira 内部已经存在的受理与记忆结算边界，不新增第二套恢复、队列、
存储或授权服务。验收必须把以下三种结果区分开：

1. **原件未写成**：原件写入或提交在已知失败点结束，不发布受理事实，不创建可继续执行的任务。
2. **原件已写但受理关联结果不明**：原件保留；账本写入失败或回执不明后冻结继续写，重建账本后只能
   依据耐久事实恢复或报告不明，不能按普通新件重复执行。
3. **交接前核权或必要依据不成立**：不得把记忆结算交给下游；任务可以以不带记忆结算凭据的终态结束，
   但不得伪造“已记全”或推进记忆工作游标。

本切片不实现真实平台交接、外部渠道核验、评分策略、容量清理或恢复轮询的新装配；不接 Mirage。

### 5.2 唯一路径与状态所有者

- 原件路径：`InteractionCoordinator::submit_input` → `Impl::admit_input` → `store_json` →
  `EventStoreInputLedger::admit_recoverable`。原件由注入的 `IArtifactStore` 所有，受理事实由
  `EventStoreInputLedger` 所有；不得在测试或宿主维护副本状态。
- 交接路径：Runtime 终态 → `make_memory_completion_recorder` / `accept_memory_completion` →
  `write_memory_completion_receipt` → `ledger->advance`。记忆工作由 `MemoryAgentService` 所有；
  协调器只持有绑定、凭据和推进句柄。
- 恢复路径：`repair_memory_settlements` 与 `continue_settled_memory` 复用已有耐久 settlement source；
  不新增“补记恢复器”或按类型常驻的宿主轮询器。

### 5.3 交接前不变量

- `receive` 的原件提交成功不等于账本已受理；只有 `admit_recoverable` 的进程崩溃耐久回执才发布受理。
- 账本写入不明时保留原件并冻结账本后续写入；重建前不得继续派发或把失败解释为确定未受理。
- 记忆结算必须同时具备：当前主体仍获准、任务/会话/环境代次匹配、终态快照匹配、上下文原件引用
  与 digest 一致、settlement source 已获得耐久 `through`。任一条件不成立都不能产生 `settled_memory`。
- 记忆评分未完成与事实完整性分离：本切片只验证必要原件和来源凭据的完整性，不把评分缺失当作事实
  缺失，也不把事实缺失伪装成“等待评分”。

### 5.4 测试冻结与最小阅读集

- `tests/m29/m29_ledger_atomicity_test.cpp`：既有账本写入前失败、写入后回执不明、重建与重复提交；
  M45-02 增补带原件的同源场景，验证原件与受理关联不分离。
- `tests/m30/m30_preference_lifecycle_test.cpp`：既有原件提交前后中断与取消不写入目标记录的故障注入，
  作为 ArtifactStore 边界语义的参考，不把偏好路径当作对话收件的替代实现。
- `tests/m30/m30_settled_memory_crash_probe.cpp`、`tests/m30/m30_recording_test.cpp`：既有 settlement
  source、receipt、恢复和未完成 Record 行为；M45-02 只补当前缺口，不复制其 crash matrix。

最低验证命令：

```text
cmake --build build/debug -j 8 --target mira_m45_reliability_test
ctest --test-dir build/debug -R 'mira_m45_reliability_test|mira_m29_ledger_atomicity_test' --output-on-failure
```

### 5.5 决策记录

| 决策点 | 选择 | 被否备选 | 依据 |
| --- | --- | --- | --- |
| 原件所有权 | `IArtifactStore` 只保存提交后的原件，账本保存唯一受理关联 | 宿主或测试夹具保存第二份正文 | 运行收敛 §4、记忆连续性 §3 |
| 不明处理 | 保留原件、冻结账本写入、重建后按耐久事实恢复 | 静默重试、删除原件或重新执行 | M29 账本原子性与 DEC-302 |
| 交接核权 | `MemoryCompletion` 在写 settlement source 前及接收时核对主体、代次、终态和环境 | 用任务完成回调或模型结果直接证明记忆已写 | 记忆连续性 §3、现有 `interaction_memory_settlement.cpp` |
| 最小必记依据 | 目标与写入凭据同成立；缺必要来源则不发布 `settled_memory` | 先推进游标，之后异步猜测缺项 | 记忆连续性 §2–3 |
| 执行资源 | 复用现有 Kairo 管理的 settlement / recovery 工作 | 新增恢复线程、队列或定时器 | 根 AGENTS.md、M45-01 |

## 5.6 M45-03 冻结：运行控制收敛与不可重开

M45-03 复用 Runtime 已有的控制命令、任务 epoch、Executor 提交回执和外部 finalizer，
不新增取消器、关闭协调器、接管状态所有者或第二执行器。验收将六类边界固定为可观察结果：

- **取消**：任务进入 `Cancelled` 后，既有 operation 的迟到完成只能成为 `NoOp/StaleObservation`，
  不能把任务重新打开或重新派发。
- **提交拒绝**：Executor 队列饱和时，提交立即返回 `ResourceExhausted`；不得把拒绝伪装成已排队，
  其余已登记命令仍由外部 finalizer 消费并结算。
- **异常**：环境释放抛出的异常转换为安全的 `Internal` 失败，不能泄露私有细节，也不能报告
  `ShutdownReport.clean=true`。
- **超时**：`CommandHandle::outcome` 的等待超时只表示调用方等待期限结束，不终止在途回调；释放
  依赖后仍由同一次外部收尾完成，不与旧工作重叠重开。
- **关闭**：进入 `Stopping` 后关闭新命令、session 和 operation 准入；已登记任务收敛为
  `Cancelled`，最终 `shutdown(true)` 仅由外部 owner 执行。
- **Human Takeover**：接管先令 session 停止发放 lease、任务进入 `SuspendedForTakeover` 并递增
  epoch，再调用 `IEnvironment::interrupt`；接管期间新的 operation 被拒绝，迟到结果失效。释放后
  session 进入 `Autonomous`、环境代次递增、任务回到 `Observing`，宿主必须重新观察后才能继续。

最低证据由 `tests/m45/m45_runtime_convergence_test.cpp` 提供，并与既有
`tests/contract/runtime_lifecycle_test.cpp` 的关闭竞态、失败释放、持久交接和最终化回归互相对照。
测试覆盖取消后迟到完成、接管/释放与重新观察、队列拒绝、命令等待超时、关闭期间的准入封锁、
释放异常和终态不可重新初始化；不以 timeout 作为停止或成功的替代证明。

## 6. 实施记录

- 2026-12-21：冻结 M45-02，确认原件写入、账本关联、交接前核权与最小必记依据复用既有路径；未新增恢复设施。
- 2026-12-21：完成 M45-02：新增 `mira_m45_reliability_test`，覆盖原件提交前失败、提交后回执不明、账本写入后回执不明、重建关联、重复受理和交接最小凭据拒绝；未新增生产恢复设施。
- 2026-12-21：验证 M45-02 通过：`cmake --build build/debug -j 8 --target mira_m45_reliability_test`、`ctest --test-dir build/debug -R '^mira_m45_reliability_test$' --output-on-failure`、`git diff --check`；涉及 `tests/m45/m45_reliability_test.cpp` 与 `tests/CMakeLists.txt`。
- 2026-12-21：完成 M45-03：新增 `mira_m45_runtime_convergence_test`，覆盖取消后迟到回执、Human Takeover 交接、提交拒绝、等待超时、关闭封锁、释放异常和不可重新初始化；复用既有 Runtime 控制路径，未新增并发或恢复设施。
- 2026-12-21：验证 M45-03 通过：`cmake --build build/debug -j 8 --target mira_m45_runtime_convergence_test`、`ctest --test-dir build/debug -R '^mira_m45_runtime_convergence_test$' --output-on-failure`。
- 2026-12-21：冻结 M45-01，确认生产路径和小池回归条件。
- 2026-12-21：完成 M45-01：`prepare_context` 改为直接调用有界纯函数 `assemble_context`，删除同池提交/同步等待、退休 future 和相关容量配置；同步更新 M28 旧拒绝断言为新契约，并保留 M29 小池饱和回归。
- 2026-12-21：验证通过：`cmake --build build/debug -j 8`、`mira_m28_lifecycle_test`、`mira_m29_lifecycle_test`、`ctest --test-dir build/debug -j 4 --output-on-failure`（231/231）、`python3 tools/check_docs.py .`、`python3 tools/check_architecture.py .`、涉及文件 `clang-format --dry-run --Werror`、`git diff --check`。

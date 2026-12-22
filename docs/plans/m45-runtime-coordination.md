# M45：运行协调与可靠收件的首个实施切片

> 状态：In Progress · 更新日期：2026-12-21 · 负责人：Mira Maintainers
>
> 所属：[实施总计划](mira-implementation-plan.md) · 前置：[M44](m44-public-contract-and-retirement.md) 已完成 · 发布点：Mira 内部受限验证，不接 Mirage。

## 1. 目标与范围

M45 启动 B02 的实施。首个切片只处理收件路径中已确认的执行池占用等待：上下文块由有界输入值纯计算得到，不应在持有收件串行化范围时再提交同一 Executor 并同步等待。先解除该等待，再继续处理运行协调的任务交接、未结工作、关闭与恢复；本批不启动完整对话服务，不接真实模型、工具、平台效果或 Mirage/Miracle。

依据：[运行收敛 §2、§4–5](../design/runtime-convergence.md)、[运行生命周期 §2、§4–5](../design/runtime-lifecycle.md)、[DEC-302](../decisions/DEC-302-runtime-convergence.md)、[DEC-308](../decisions/DEC-308-implementation-sequence.md)。

## 2. 工作项与退出条件

| 工作项 | 交付及最低门槛 | 状态 |
| --- | --- | --- |
| `M45-01` | 移除 `prepare_context` 的同池同步等待；保留有界上下文内容、错误语义和收件串行化；小池所有 worker 被占用时，新收件不因上下文组装等待而超时或遗留未消费 future | Done |
| `M45-02` | 在内部可控边界验证原件写入前后中断、交接前核权与最小必记依据 | Planned |
| `M45-03` | 验证取消、提交拒绝、异常、超时、关闭和 Human Takeover 的收敛；确认未回收不能重开 | Planned |

本批关闭条件：M45-01 的生产实现、针对性测试、文档和代码格式检查通过；不得以扩大线程数、静默重试、第二执行器或新持久队列替代。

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

## 4. 实施记录

- 2026-12-21：冻结 M45-01，确认生产路径和小池回归条件。
- 2026-12-21：完成 M45-01：`prepare_context` 改为直接调用有界纯函数 `assemble_context`，删除同池提交/同步等待、退休 future 和相关容量配置；同步更新 M28 旧拒绝断言为新契约，并保留 M29 小池饱和回归。
- 2026-12-21：验证通过：`cmake --build build/debug -j 8`、`mira_m28_lifecycle_test`、`mira_m29_lifecycle_test`、`ctest --test-dir build/debug -j 4 --output-on-failure`（231/231）、`python3 tools/check_docs.py .`、`python3 tools/check_architecture.py .`、涉及文件 `clang-format --dry-run --Werror`、`git diff --check`。

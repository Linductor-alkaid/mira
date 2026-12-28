# Journaled Input Dispatch 设计

> 状态：Active
> 版本：1.3
> 更新日期：2026-12-21
> 负责人：Mira Maintainers
> 依据：[DEC-075](../decisions/DEC-075-agent-loop-journaled-input-dispatch.md)

## 1. 目标与模块

将 AgentLoop 编译后输入接入 DEC-003 副作用日志。内部头
`src/internal/mira/action_dispatcher.hpp` 属 Core，依赖 environment/action_journal/event_store，
实现位于 `src/model/action_dispatcher.cpp`；不依赖 Adapter、Workflow 或 SQLite。
模型原文不能越过 compile/validate 边界。工具副作用和连续控制的完整覆盖仍属后续范围。

## 2. 接口与所有权

依 [DEC-328 M46-04d](../decisions/DEC-328-managed-conversation-assembly-gate.md)，宿主借出 Executor 和环境，Mira 打开部署事件库。[任务运行时](../../src/model/task_agent_runtime.cpp)将同一事件库和任务会话绑定到循环及派发器。每次同步派发只在栈上维护一项 ActionJournal。

Mira 的 `TaskInputLease` 从写 start 前到结果提交期间独占本运行时的离散输入，校验任务身份和代次。控制面释放认领时，`OperationContext` 通过弱引用感知取消，不在环境锁内获取 Runtime 锁。派发器把动作号和观察纪元随编译后的输入交到适配器；适配器在最终输入点核对纪元和取消，负责实际设备占用与释放。`ScriptedActionLease` 仅用于底层测试。

依 DEC-088，裸 MemoryEventStore 仅报告 Buffered，Dispatcher 在 prepare 的弱确认
处拒绝，输入次数为零；强确认测试通过显式 test-only 回执替身注入，不改变生产
准入。Working Context 宿主与 journal 样板使用 FileEventStore 的 ProcessCrash 确认。


## 3. 时序、恢复和事件

prepare → acquire → start(critical, ProcessCrash) → validate → execute →
receipt/uncertain → release → Observe/Verify。输入摘要包含 display、完整事件顺序与
duration，只持久化 digest。目标字段固定安全词汇，结果摘要固定，不记录 type 文本。

任何 gate 失败都返回 Result 错误。start 写入后不知道平台是否执行时恢复先 Verify；
execute 异常/错误同样 uncertain，不重试。receipt 写入失败仍保留 start 并尝试补 uncertain。
未知/仍在派发及执行异常/错误还会在释放 lease 前调用 interrupt 收敛输入，失败显式返回。
Unknown/Dispatched/side_effect flag 一律 uncertain；Loop Verify 未证实即结束本轮。
终态幂等仍由 Runtime/Checkpoint/RecoveryPlanner 保证，不在派发器重开任务。

按 [DEC-303](../decisions/DEC-303-task-convergence.md)，只由 journal 记录派发，撤旧 ActionDispatched 投影。
receipt 只写 completed 或 rejected，不保存平台说明。Dispatcher 返回日志动作号与归一后的结果。
按 [DEC-322 修订](../decisions/DEC-322-internal-agent-activation.md)，下一轮正常决策用一次新观察核对上一动作、决定下一步。工具调用或更正不释放待核动作。`VerificationResult` 使用循环 task_id/task_epoch/detail 信封，detail 带原动作号、原步骤号、`effect_confirmed:true` 和目标 `verdict`。目标未达成不妨碍结清已确认的动作，反之目标达成也不能替代效果确认。
验证缺失或无效时，待核动作仍保留。恢复不从 recent_actions 推断，见[任务收敛](task-convergence.md)。
保留/删除与 Journal 内存上限由 M31 承接；本设计不放宽未决动作保护。

## 4. 并发、取消与关闭

派发函数为同步协议，不产生任务、timer 或 worker。任务循环使用已有的 Kairo blocking worker。
取消与 deadline 在 prepare 前、lease 后、durable start 后、最终执行前检查；
执行中由适配器响应取消探针及 interrupt 解阻塞。deadline 不是强制终止。

关闭顺序沿用外部 owner：停止生产、取消/interrupt、回收控制与 I/O 路径、等待有限
任务，最后非 worker shutdown(true)。lease 和 Dispatcher 不隐藏 Executor 生命周期。

## 5. 验证与限制

验证以输入次数、事件顺序、租约释放和 RecoveryPlanner 结果为依据，覆盖 DEC-075 的
故障矩阵。文件 reopen 只证明耐久读回，强杀/断电、Windows/Android 与真实 Adapter
Takeover 要由目标环境补跑，不从 fixture 推导平台保证。

2026-11-05 第三轮：通用 journal 身份/pipe 校验与恢复分页由
[DEC-076](../decisions/DEC-076-journal-identity-and-bounded-recovery.md) 补齐：缓存完整
intent 绑定、journal/checkpoint 共用严格 pipe 解析器、按所有会话事件计量的有界扫描、
分页进展与身份校验、坏回执/存储异常显式失败。合法旧八字段保留，尾部含 `|` 不再截断。
RecoveryPlanner 也修正了只统计目标任务与末页越界的漏洞。

已知后续：工具派发共用日志边界、
Controller watchdog、目标平台与所有 crash 窗口、容量/保留。记录于
[维护计划](../plans/maintenance-2026-11-runtime-wiring-and-reuse.md)，本批不关闭其余范围。

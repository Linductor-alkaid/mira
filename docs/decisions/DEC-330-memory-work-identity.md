# DEC-330：记忆工作使用独立稳定身份，不借用业务任务身份

> 状态：Accepted
> 日期：2026-12-21
> 负责人：Mira Maintainers
> 冻结里程碑：M48
> 关联计划：[M48：Mira 内部智能体架构正式接线](../plans/m48-agent-architecture.md)
> 前置决策：[DEC-329](DEC-329-memory-agent-lifecycle-owner.md)

## 背景

Mira 已确认记忆智能体是正式的内部智能体角色，但它不加入普通
`send_message` 通信图，不应为了评分、整理、压缩、遗忘或容量治理唤醒对外、决策或任务
智能体。记忆工作由 `MiraRuntime` 内部唯一拥有的 `MemoryAgentService` 在主业务消息路径外
处理。

以下为首次切片的状态。此前的请求和 job 生命周期以业务任务身份定位；当时先撤除请求层的错误身份复用。后续 Runtime 持有服务、稳定身份与重开补记的验证见 [M48-05](../plans/m48-agent-architecture.md)：

- `src/internal/mira/memory_agent.hpp:140-156` 的 `MemoryWorkBinding` 仍保留业务
  `AgentLoopSpec work` 作为事件来源和上下文校验资料，但新增独立 `MemoryWorkId` 作为记忆工作
  owner；
- `src/internal/mira/memory_agent.hpp:234-251` 的 `MemoryAgentRequest` 已不再携带 `TaskId`，
  改用 `MemoryWorkId work_id` 定位工作；
- `src/context/memory_agent.cpp:232-240` 将工作表按 `TaskId` 建立；
- `src/context/memory_agent_support.hpp:20-23` 通过 `OperationContext.task`、session 和
  epoch 判断所有权；
- `src/context/memory_agent_jobs.cpp:463-529` 还按 `input.work.task_id` 读取事件和构造
  行为经历；
- `src/internal/mira/agent_loop.hpp:92-108` 的 `AgentLoopSpec` 是业务 AgentLoop 的
  任务描述，不是记忆治理工作描述。

如果直接复用业务 `TaskId`，就会把“记忆整理工作”伪装成一个业务任务，导致任务存续、取消、
恢复、审计和容量治理的边界混在一起。若直接复用一个外部会话 `SessionId`，又会把记忆服务
错误地绑定到某个对话入口。两种做法都不能表达“一个 Mira 运行时内持续存在、独立于业务任务、
可跨重启恢复的记忆治理工作”。

## 提案

### 1. 引入独立的 `MemoryWorkId`

在 Core 公共 ID 中增加稳定强类型 `MemoryWorkId`。它表示一个 Mira 运行时的逻辑记忆治理
工作，不表示用户、外部消息、对话、业务任务或一次模型调用。

约束如下：

1. 一个 `MiraRuntime` 只装配一个正式的长期记忆工作身份；
2. 该身份在进程重启后由持久化装配恢复，不因一次 `MemoryAgentRequest`、一次 Record
   page 或一次模型调用重新生成；
3. 重新创建运行时或切换记忆数据域时必须生成新的身份，并留下结构化迁移/替换证据；
4. `MemoryWorkId` 不能被普通 `send_message` 作为 recipient 使用，也不能用于创建
   `TaskAgentRuntime`、业务任务或对话 session；
5. `OperationId` 仍表示一次具体记忆操作，不能替代 `MemoryWorkId`。

### 2. 记忆工作不再使用 `AgentLoopSpec` 或业务 `TaskId`

在正式接线前，`MemoryAgentService` 应引入独立的 `MemoryWorkSpec`，至少包含：

- `MemoryWorkId work_id`：稳定工作身份；
- `std::vector<MemoryWorkSourceRange> source_ranges`：记忆服务扫描的 Mira 规范事件范围
  allowlist；每个范围包含 runtime/session、可选精确 task 过滤、序号边界和 source revision，
  不是对外会话、社会对象会话或用户可见对话入口；详见
  [DEC-332](DEC-332-memory-canonical-source-ranges.md)；
- `std::uint64_t work_epoch`：授权、数据域或工作配置变更时递增，用于拒绝迟到结果；
- 记忆工作的固定目标和约束快照；

`MemoryAgentRequest`、服务内部 `Work` 表、Record cursor、恢复记录和 `OperationContext`
的 owner 校验必须改用 `MemoryWorkId + work_epoch`。不得继续通过 `TaskId` 作为 map key、
请求字段或恢复边界。

`AgentLoopSpec` 保留给对外、决策和任务三类共享 AgentLoop；不为了兼容记忆服务而把记忆
工作伪装成一个空目标、隐藏任务或临时任务。

本决策的首个实现切片（M48-05c）已完成：`MemoryWorkBinding` 负责提供独立的
`MemoryWorkId`，绑定拒绝空值和重复值；取消、当前性和释放检查按该身份关联 job；Recorder、
InteractionCoordinator 以及 memory tool seam 在创建请求时传递 `work_id`。业务 `TaskId` 仍
保留在事件来源、provenance、业务上下文校验和 `work_id_for(TaskId)` 过渡查询中，但不会再
进入 `MemoryAgentRequest`。这不是完整 owner 接线：工作表仍以业务 task 为过渡主索引，
`OperationContext`、Runtime 唯一 owner、持久化恢复和关闭恢复边界尚未完成。

### 3. 事件来源与工作身份分离

记忆工作身份只决定“谁拥有这条记忆工作及其恢复状态”，不决定“哪些事件属于记忆输入”。
记忆输入由 `source_ranges`、事件页游标、事件引用和明确的 memory scopes 决定：

- 业务任务的 `TaskId` 仍可作为被处理事件的来源字段和 provenance；
- 记忆服务自己的 Record cursor 以 `MemoryWorkId + source_ranges + scope/config
  epoch` 持久化；
- 处理器只能引用同一事件页中存在的事件索引，不能因为工作身份改变而扩大事件读取范围；
- 现有 `MemoryAgentService` 的 scope allowlist、来源去重、事件引用和
  `MemoryRecord.importance` 准入规则继续复用。

这样既保留任务、消息、工具和验证行为的真实来源，又不把记忆治理生命周期从属于某一个业务
任务。

### 4. 操作上下文必须表达记忆 owner

当前 `OperationContext` 只有 `TaskId task`，不能在不伪造任务的前提下表达记忆工作所有权。
正式实现必须在操作上下文中增加明确的记忆 owner 表达方式，优先采用统一的 work-owner
判别（例如 `TaskId` 与 `MemoryWorkId` 的受类型保护的 variant），而不是继续把
`TaskId{}` 或不可见业务任务当作占位符。

在 owner 契约完成前：

- 不允许 `MemoryAgentService::bind()` 为记忆工作生成临时 `TaskId`；
- 不允许用宿主的 `SessionId` 充当记忆工作身份；
- 不允许让 `AgentRoleRuntime::offer_to_memory()` 直接调用现有 `submit()`；
- 不允许用 `AgentLoopSpec{role = Memory}` 掩盖缺少稳定工作身份的问题。

### 5. 权限与范围

`PrincipalContext` 仍是存储租户、部署主体和授权版本的来源，但它不再承担记忆工作身份
的职责。记忆工作绑定必须同时持有：

- `MemoryWorkId` 和 `work_epoch`；
- 由 MiraRuntime 认证的主体与授权版本；
- 由装配层明确给出的 memory scope allowlist；
- 环境/数据域 epoch 及可选的请求当前性探针。

记忆服务不得从模型输出、普通消息内容或业务 `TaskId` 推导 scope。内部可信记忆工具可由
MiraRuntime 在合法 scope 内注册，但外部工具的准入策略不在本提案中扩大。

### 6. 恢复与关闭

`MiraRuntime` 作为唯一 owner 持久化并恢复 `MemoryWorkId`、`source_ranges`、
`work_epoch`、Record cursor 和未完成操作的可恢复状态。恢复时：

1. 先恢复记忆工作身份和 scope/授权屏障；
2. 重新校验当前数据域与授权版本；
3. 仅恢复可证明属于同一 `MemoryWorkId + work_epoch` 的未完成工作；
4. 对无法证明归属的操作标记为拒绝/取消，不重放模型副作用；
5. 记忆服务的 processor 失败、Executor 拒绝、取消和关闭均通过结构化事件暴露，不能伪造
   业务角色已经收到或处理了记忆结果。

关闭顺序固定为：停止外部输入和业务角色生产新的记忆候选；停止记忆工作提交；取消并回收
任务/角色；由 `MiraRuntime` 关闭并回收 `MemoryAgentService` 的工作；最后由其外部 Executor
owner 执行 `shutdown(true)`。记忆 worker 不得等待自身最终 teardown。

## 明确不采用的方案

- 不复用某个业务 `TaskId` 作为记忆工作 ID；
- 不为记忆智能体创建第二个事件库、第二个 `IMemory`、第二个 AgentLoop 或宿主侧 owner；
- 不把记忆智能体加入普通 `send_message` recipient 集合；
- 不让 `InteractionCoordinator::set_memory_service()` 继续作为生产 owner；它必须在后续接线
  中降为历史迁移点并移除 owner 语义；
- 不为缺少稳定身份的部分先建立临时 `MemoryWorkBinding`，再通过兼容层长期保留两条路线。

## 实施前置与验收

本提案被接受后，才允许进入实现切片。实现切片至少需要：

1. `MemoryWorkId` 和 `MemoryWorkSpec` 的公共契约及序列化/恢复证据；
2. `MemoryAgentService` 的 bind、submit、cancel、result、reap 和恢复路径全部改用独立身份；
3. `OperationContext` 的 owner 表达不再依赖伪造 `TaskId`；
4. `MiraRuntime` 提供唯一记忆服务 owner，并从真实 `IMemory`、事件存储和 processor 装配；
5. 角色行为只通过窄提交 seam 进入记忆服务，记忆服务不反向唤醒普通业务角色；
6. 覆盖正常完成、processor 失败、Executor 拒绝、执行中取消、关闭、重启恢复和迟到结果；
7. 移除或降级 `InteractionCoordinator::set_memory_service()` 的生产 owner 语义；
8. 在这些条件完成前，`ManagedConversation::open` 继续保持阻塞。

## 证据与置信度

- 证据：`src/internal/mira/memory_agent.hpp:140-251,323-420`、
  `src/context/memory_agent.cpp:212-253`、`src/context/memory_agent_binding.cpp:1-82`、
  `src/context/memory_agent_support.hpp:20-23`、`src/context/memory_agent_jobs.cpp:463-529`、
  `include/mira/environment.hpp:116-136`、`src/interaction/interaction_memory.cpp:1-100`。
- 事实：当前服务以 `TaskId` 作为绑定、提交、工作表和 owner 校验边界；当前 Runtime 尚未
  成为唯一生产 owner。置信度：高。
- 推断：独立 `MemoryWorkId` 能在不伪造业务任务的前提下闭合记忆服务的授权、恢复和关闭
  边界。置信度：高；本切片已通过请求寻址、job 关联和绑定唯一性测试验证其局部实现，完整边界
  仍需后续 Runtime/恢复切片验证。
- 未知：生产 `IMemory` 的最终装配来源、processor 的生产模型配置以及 canonical
  `source_ranges` 的持久化格式、来源授权目录和跨范围读取位置，仍需在下一实现切片中以代码证据确认。


## M48-05c 验证记录（2026-12-21）

- 变更：`MemoryAgentRequest` 从 `TaskId task` 改为 `MemoryWorkId work_id`；绑定和 job
  生命周期的关联检查改用独立工作身份；业务任务身份仅保留为事件来源和过渡查询。
- 代码证据：`src/internal/mira/memory_agent.hpp`、`src/context/memory_agent.cpp`、
  `src/context/memory_agent_binding.cpp`、`src/context/memory_agent_jobs.cpp`、
  `src/context/memory_agent_record.cpp`、`src/context/memory_agent_seams.cpp`、
  `src/interaction/interaction_memory.cpp`、`src/internal/mira/memory_recording_batch.hpp`。
- 验证：受影响的 M4/M30/M36 测试目标共 12 个构建并通过；`git diff --check` 通过。
- 限制：未完成 `State::works` 主索引切换、`OperationContext` owner 改造、MiraRuntime 唯一
  owner 装配、稳定 identity 持久化恢复以及关闭路径接线；这些仍是后续独立工作，不在本切片
  的完成声明内。

## M48-05d 验证记录（2026-12-21）

- 变更：`MemoryAgentService::State::works` 由 `std::map<TaskId, Work>` 切换为
  `std::map<MemoryWorkId, Work>`。绑定、输入暂存和释放直接使用 `MemoryWorkId` 主索引；仍
  以业务 `TaskId` 暴露的生命周期、记录、偏好和 seam 查询统一调用 `find_work(TaskId)`，该
  helper 对唯一主表做线性查询，不建立第二个可变索引。
- 代码证据：`src/context/memory_agent_support.hpp`、`src/context/memory_agent.cpp`、
  `src/context/memory_agent_binding.cpp`、`src/context/memory_agent_record.cpp`、
  `src/context/memory_agent_forget.cpp`、`src/context/memory_agent_seams.cpp`、
  `src/context/memory_preference.cpp`。
- 验证：`cmake --build build/debug --target mira_core -j2` 通过；受影响的 M4/M30/M36 测试
  共 12 个，`ctest` 结果为 12/12 通过；`git diff --check`、`python3 tools/check_docs.py .`
  和 `python3 tools/check_architecture.py` 通过。
- 限制：本切片不改 `OperationContext` owner，不实现 MiraRuntime 唯一 owner 装配，不处理
  稳定 `MemoryWorkId` 的持久化恢复，也不接入真实 memory processor、协调器或关闭流程。


## M48-05 角色 Record 接线更新（2026-12-21）

角色运行时为对外和决策角色各自绑定独立的 `MemoryWorkId`，`MemoryAgentRequest` 只携带该身份，
不把业务 `TaskId` 放回请求对象。Record 使用绑定的 `Agent` scope，并通过 `work_id_for()` 解析
当前身份；绑定失败时回滚本次已完成的部分绑定。该切片验证了工作身份已用于真实角色 Record
提交，但不宣称稳定身份持久化恢复或窗口批次身份已经完成。

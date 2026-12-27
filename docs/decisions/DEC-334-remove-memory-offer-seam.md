# DEC-334：移除历史记忆 offer 入口，统一由 Record 进入记忆整理

> 状态：Accepted · 日期：2026-12-21 · 负责人：Mira Maintainers · 冻结里程碑：M48
>
> 前置决策：[DEC-329](DEC-329-memory-agent-lifecycle-owner.md)、
> [DEC-331](DEC-331-memory-consolidation-lifecycle.md)、
> [DEC-333](DEC-333-memory-agent-multi-source-record-read.md)

## 背景

`AgentRoleRuntime::offer_to_memory()` 与 `MiraRuntime::offer_memory_agent_record()` 只校验摘要，
追加 `MiraAgentRoleMemoryOffered` 事件并写入一个没有消费者的 `memory_context_`。它们不执行
记忆准入、重要性评分、Record、Compress、Recall、游标推进或失败重试；生产代码也没有调用方。
与此同时，角色回合已经通过 canonical 事件和 Runtime 唯一持有的 `MemoryAgentService::Record`
接入记忆整理。

保留这个入口会形成一条名字像“提交记忆”、实际却不产生记忆整理结果的第二路径，容易让宿主或后续
代码误把证据记录当作记忆处理完成。

## 决定

删除以下历史入口及其无消费者状态：

- `AgentRoleRuntime::offer_to_memory()`；
- `MiraRuntime::offer_memory_agent_record()`；
- `AgentRoleRuntime::memory_context_` 及其仅为该入口服务的 `Entry` 类型；
- `MiraAgentRoleMemoryOffered` 的生产代码。

角色行为仍然即时写入 canonical event store；记忆智能体只由 Runtime-owned
`MemoryAgentService::Record` 从已授权来源读取和整理。该决定不改变来源安全封闭、窗口协调、多来源
持久游标、上下文裁切或宿主入口接线的未完成状态。

## 证据与验收

- 删除前的生产代码：`src/model/agent_role_runtime.cpp:1101-1120`、
  `src/internal/mira/agent_role_runtime.hpp:123`、`src/internal/mira/runtime.hpp:149`、
  `src/runtime/runtime.cpp:261-267`；删除前全仓库搜索未发现生产调用方。
- 保留的记忆生产路径：`src/model/agent_role_runtime.cpp` 的角色结算接线、
  `src/context/memory_agent_record.cpp` 和 `src/context/memory_agent_jobs.cpp`。
- 验收要求：`mira_core` 构建通过；受影响的角色/记忆测试通过；文档与架构检查通过；
  `git grep` 不再找到入口或无消费者状态。

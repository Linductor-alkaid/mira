# DEC-335：移除 InteractionCoordinator 的历史记忆装配路径

> 状态：Accepted · 日期：2026-12-21 · 负责人：Mira Maintainers · 冻结里程碑：M48
>
> 前置决策：[DEC-329](DEC-329-memory-agent-lifecycle-owner.md)、
> [DEC-331](DEC-331-memory-consolidation-lifecycle.md)、
> [DEC-334](DEC-334-remove-memory-offer-seam.md)

## 背景

`InteractionCoordinator` 保留了一套早期的记忆 owner、任务绑定 MemoryWork、输入完成后
Recall/Record、settled-memory 恢复、偏好意图和忘记操作路径。它由
`set_memory_service()` 注入 `MemoryAgentService`，并在协调器自身的输入投递、取消、结算和
关闭流程中维护 `memory_works`。这条路径不是当前 Mira 内部角色接线的一部分：没有 Mirage 或
Core 新架构生产装配调用，当前唯一的正式 owner 是 `MiraRuntime`，角色经历由 Runtime-owned
`MemoryAgentService::Record` 从 canonical event store 处理。

保留该路径会继续提供一个与 Runtime 记忆生命周期并行的旧入口，并让
`InteractionCoordinator` 继续承担本应由 Mira 内部记忆协调器处理的职责。旧 M30 测试只证明
历史协调器契约，不构成当前产品入口或新架构必要性证据。

## 决定

1. 从 `InteractionCoordinator` 移除 `MemoryAgentService` 注入、MemoryWork 状态、settled-memory
   Record/恢复、偏好意图和忘记操作 API，以及其仅为该路径存在的实现文件。
2. 保留 `InteractionCoordinator` 的非记忆能力：输入台账、路由、任务投递、恢复、sink 注册、
   宿主控制和任务结算台账。它不再初始化、关闭、扫描或提交记忆工作。
3. 记忆服务继续只由 `MiraRuntime` 创建、初始化和关闭；角色行为只通过 canonical event store
   与 Runtime-owned `MemoryAgentService::Record` 进入记忆整理。不得把旧协调器 API 改写成新的
   代理入口，也不得通过 `runtime.memory_agent_owner()` 重新接回旧编排。
4. 依赖这些旧协调器 API 的 M30 settled-memory / preference / interaction-memory 测试不迁移到
   新 Runtime owner；它们随旧路径一同从构建中撤销。直接验证 `MemoryAgentService`、IMemory 和
   新 M48 Runtime/角色路径的测试继续保留。
5. `ManagedConversation::open()`、Mirage/Miracle 接线和新的唯一 `open + receive` 服务不在本切片
   解锁；它们仍按 DEC-328 的依赖门禁单独推进。

## 证据与验收

删除前的主要生产证据：

- `src/internal/mira/interaction_coordinator.hpp:646-701` 暴露旧 memory service、偏好、遗忘和
  settled-memory API；
- `src/interaction/interaction_memory.cpp`、`interaction_memory_intent.cpp`、
  `interaction_memory_settlement.cpp` 和 `settled_memory_recovery.cpp` 实现旧路径；
- `src/interaction/interaction_coordinator.cpp` 与 `interaction_delivery.cpp` 在输入投递和关闭
  中创建、激活、结算、恢复和撤销 `memory_works`；
- 除旧 M30 测试外，没有生产装配调用 `InteractionCoordinator::set_memory_service()`。

验收要求：

- `mira_core` 及保留的 M48/直接记忆测试构建通过；
- `InteractionCoordinator` 不再包含 MemoryAgentService owner、MemoryWork 或 settled-memory
  恢复实现；
- `git grep` 不再找到被删除的旧协调器记忆入口；
- `check_architecture.py`、`check_docs.py` 和 `git diff --check` 通过；
- 不新增第二 owner、第二事件库、第二 AgentLoop 或宿主过渡入口。

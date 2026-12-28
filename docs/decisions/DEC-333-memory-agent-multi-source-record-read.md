# DEC-333：MemoryAgentService 按 canonical 多来源范围读取并合并 Record 事件

> 状态：Accepted
> 日期：2026-12-21
> 负责人：Mira Maintainers
> 冻结里程碑：M48
> 相关计划：[M48：Mira 内部智能体架构正式接线](../plans/m48-agent-architecture.md)
> 前置决策：[DEC-332](DEC-332-memory-canonical-source-ranges.md)、[DEC-331](DEC-331-memory-consolidation-lifecycle.md)

## 背景

`DEC-332` 已将记忆工作的事件来源定义为显式的
`MemoryWorkSourceRange[]`，但 `MemoryAgentService::Record` 仍只读取绑定的单个
`session_id + task_id`。继续保持这个实现会使角色事件、多个任务分区和 session 级事件无法
进入同一次记忆整理，也会诱使协调器伪造父任务或另建事件库。

本决策初版只实现来源读取切片：由已绑定的 `source_ranges` 作为唯一 allowlist，分别读取每个范围，
再在服务内去重和合并成一次 Memory Agent 输入。来源发现、事项安全封闭判断和长期窗口协调仍由
后续唯一协调路径负责。M48-05s 对已投递任务交接的增量见 §3。

## 决定

### 1. 多来源 Record 只读取 owner 已授权的范围

当 `MemoryWorkBinding::source_ranges` 非空时，`MemoryAgentService::Record` 对每个范围独立
构造 `EventSliceQuery`，精确使用其 runtime、session、可选 task、`from_sequence` 和
`through_sequence`。不从角色、当前业务 task 或模型输出推断额外来源。

- `task_id` 有值时，只准入该 task 的事件；为空时，准入该 session 范围内所有 task 的事件。
- 每个范围都校验返回事件的 runtime/session/序号边界，并排除 `mira.memory-agent.*` 审计事件。
- 首次读取的 cursor 从 `from_sequence - 1` 开始，避免扫描并错误拒绝范围前的事件。
- 每个范围维护独立的内存 cursor；单次 Record 共享 `max_events` 和 `max_source_bytes`。

### 2. 合并顺序和重复语义

各范围读取出的事件按以下稳定键排序后交给 Memory Agent：

1. `timestamp.wall`；
2. `runtime_id`、`session_id`、`task_id`；
3. `session_sequence`；
4. `event_id`。

多个范围返回同一 `event_id` 时只保留一份。行为经历投影在多来源 Record 中不再套用 owner
业务 task 过滤，而是对已准入的全部事件投影；不会伪造父 `TaskId`。

### 3. 角色窗口的任务来源（M48-05s、M48-05ab）

`record_closed_prefix` 由角色运行时提供角色结算水位和明确封闭的任务范围。每次提交只在本次
作业快照上组合精确来源，不改写长期绑定，也不允许模型或普通 `submit` 指定附加来源。角色
水位仅用于角色分区，任务使用各自结算水位。角色在单来源和多来源之间切换时沿用原写入范围
游标，任务按完整来源键续读。已读完的任务不再参与合并。去重限定于同一记忆工作、写入范围和
服务生命周期，不承诺跨角色或重启去重。

没有交接消息的独立任务也复用同一来源读取方式。决策回合已经读完时，只补读任务来源；
创建回执和任务结算分别证明来源归属和读取终点，见 [DEC-331 §4.2](DEC-331-memory-consolidation-lifecycle.md)。

### 4. 当前明确不支持的组合

- 静态多来源绑定的 Record 不接受 `record_through`；全局单一 settlement 水位不能表达多个 session 的
  封闭边界，调用方必须提供已封闭的 `source_ranges`。
- 多来源 Record 暂不启用 `durable_record_pages`。内存中的每来源 cursor 会在同一服务生命周期
  内推进，但现有单 cursor durable receipt 格式尚未扩展为多来源恢复；服务会显式返回
  `UnsupportedCapability`，不静默降级或伪造恢复成功。
- 除 §3 所述任务来源外，不实现通用跨来源事项安全封闭、重启恢复、Mirage/Miracle 接线
  或对话入口。

## 代码证据

- `src/internal/mira/memory_agent.hpp`：绑定保存 owner 提供的 `source_ranges`。
- `src/context/memory_agent_binding.cpp`：校验范围、runtime 归属、稳定排序、重叠和绑定更新一致性。
- `src/context/memory_agent_jobs.cpp`：分别读取范围、校验水位、过滤审计事件、去重排序、维护
  per-source cursor，并拒绝当前尚未支持的 settlement/durable 组合。
- `src/context/memory_agent_support.hpp`：保存本次 Record 的 per-source cursor。
- `tests/m48/m48_memory_multi_source_recording_test.cpp`：验证跨 session 合并、精确 task 过滤、
  session 级范围、`from_sequence` 起点以及来源事件集合。
- `src/model/agent_role_runtime_memory.cpp`：按已投递交接收集任务范围，截到安全角色前缀。
- `src/context/memory_agent_record.cpp`：由同一 `record_closed_prefix` 提交和消费各页。

## 验收证据

```text
cmake --build build/debug --target mira_core mira_m48_memory_multi_source_recording_test -j2
ctest --test-dir build/debug -R '^mira_m48_memory_multi_source_recording_test$' --output-on-failure
```

上述构建和测试通过。该结果证明多来源 Record 的最小读取接线，不证明 durable multi-source
cursor、重启恢复或安全封闭协调已经完成。

M48-05s 的真实任务交接、同一任务多次交接和跨页续读证据见
[M48 计划](../plans/m48-agent-architecture.md) 的 M48-05s 记录。

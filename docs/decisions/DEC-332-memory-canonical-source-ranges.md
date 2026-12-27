# DEC-332：记忆工作的 canonical 多分区来源范围契约

> 状态：Accepted
> 日期：2026-12-21
> 负责人：Mira Maintainers
> 冻结里程碑：M48
> 相关计划：[M48：Mira 内部智能体架构正式接线](../plans/m48-agent-architecture.md)
> 前置决策：[DEC-330](DEC-330-memory-work-identity.md)、[DEC-331](DEC-331-memory-consolidation-lifecycle.md)

## 背景

M48-05m 的代码审计确认：角色事件和任务事件当前由不同的
`session_id + task_id` 分区保存，`MemoryAgentService::Record` 仍只能按一个精确任务读取。
因此，单个 `SessionId source_partition` 不能表达一个记忆工作需要授权读取的“角色事件 + 多个
任务事件 + workflow/action/verification 子范围”。

本决策只闭合**来源契约**，不声称跨分区 Record 已接线。它解决的是：在真正实现来源协调前，
记忆工作如何明确表示多个已授权、可持久化、可去重的事件范围；不通过伪造父任务、替换角色
session 或建立第二事件库来绕过现有缺口。

## 决定

### 1. 来源范围直接表达事件存储读取边界

`MemoryWorkSourceRange` 由以下字段组成：

- `RuntimeId runtime_id`：事件所属 Mira runtime；
- `SessionId session_id`：事件所属事件 session；
- `optional<TaskId> task_id`：精确任务过滤；为空表示该 session 的全部任务；
- `from_sequence` / `through_sequence`：包含两端的 session 序号范围；
- `source_revision`：同一序号坐标下来源重建或内容变化的版本；
- `first_event_at` / `last_event_at`：该范围的时间元数据，不参与 identity。

`task_id` 只是事件读取过滤器，不是记忆工作的 owner，也不要求创建父任务。不同 task 过滤器
可以在同一个 session 序号范围内并存，因为事件存储会按精确 `task_id` 过滤；同一
`runtime_id + session_id + task_id` 选择器的范围不得重叠，避免同一事件被一个工作批次重复准入。

### 2. `MemoryWorkSpec` 使用来源范围列表

`MemoryWorkSpec::source_ranges` 是非空的来源 allowlist，替代单个
`SessionId source_partition`。列表必须：

1. 每个范围先通过自身字段校验；
2. 按 `runtime_id, session_id, task_id, from_sequence, through_sequence, source_revision`
   的稳定顺序排列；
3. 同一选择器的范围不重叠；相邻范围允许以 `through_sequence + 1` 连接；
4. 不因来源顺序不同而产生另一份工作身份。

该校验只验证契约，不负责授权来源是否属于当前 Mira，也不负责从事件存储读取。来源授权、
范围发现、多个范围的时序合并和安全封闭判断继续由后续唯一协调路径完成。

### 3. 多范围 identity 是顺序无关的

`memory_work_id_from_sources()` 先按上述稳定顺序规范化来源列表，再将每个范围的
runtime/session/task/序号/revision 纳入 `mira.memory.work.v2` identity。时间元数据不参与 identity，
因为它是范围快照说明而不是事件范围的地址。空来源列表返回 nil identity；重复范围不会被静默
去重，必须先由 `MemoryWorkSpec::validate()` 拒绝。

`MemoryWorkId` 仍然只是记忆工作 owner 的幂等身份；`work_epoch` 仍负责持久配置/授权代次，
两者不能互相替代。

## 本切片明确不做的事

- 不修改 `MemoryAgentService::Record` 的单 task 读取逻辑；
- 不把 `AgentRoleRuntime::event_session_` 替换为宿主 task session；
- 不伪造父 `TaskId`，不新增事件库、Memory owner 或 AgentLoop；
- 不实现来源范围的持久化恢复、授权目录、跨范围合并、事项安全封闭或 workflow/action/验证
  终态协调；
- 不接入 Mirage、Miracle 或对话入口。

## 代码与验证证据

实现：

- `src/internal/mira/memory_work.hpp`：结构化来源范围、列表校验和多范围 identity；
- `tests/m48/m48_memory_work_contract_test.cpp`：运行时/session/task 选择器、顺序无关
  identity、同选择器重叠拒绝、不同 task 选择器共存和 owner spec 校验。

验证：

```text
cmake --build build/debug --target mira_m48_memory_work_contract_test -j2
ctest --test-dir build/debug -R '^mira_m48_memory_work_contract_test$' --output-on-failure
```

上述测试通过。该结果只证明来源契约，不证明跨分区记忆整理已经接线。

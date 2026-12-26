# DEC-329：记忆智能体的生命周期归属与主路径隔离

> 状态：Accepted · 日期：2026-12-21 · 负责人：Mira Maintainers · 冻结里程碑：M48
>
> 依据：[DEC-317](DEC-317-role-context-and-action.md)、
> [DEC-325](DEC-325-role-messages-and-continuity.md) 和
> [DEC-328](DEC-328-managed-conversation-assembly-gate.md)。

## 背景

Mira 已确认存在四类智能体角色：对外、决策、任务和记忆。记忆智能体不参与普通业务消息
通信，但负责对行为经历进行记忆准入、重要性评分、整理和后续遗忘治理。它与其他角色一样
属于 Mira 的内部能力，但不能因为“记忆智能体”这个名称而再建立一条消息入口、第二套
AgentLoop 或宿主侧记忆编排。

当前代码已经具备若干记忆能力，却还没有形成这条统一的生命周期链：

- `src/internal/mira/agent_role_runtime.hpp:54-70` 的 `AgentRoleRuntimeConfig` 只注入
  事件、约定服务和业务角色循环配置，没有 `IMemory`、`MemoryAgentService` 或记忆处理器；
- `src/model/agent_role_runtime.cpp:1080-1098` 的 `offer_to_memory()` 只写入
  `MiraAgentRoleMemoryOffered` 事件并追加本地 `memory_context_`，不执行记忆准入、评分、整理
  或遗忘；
- `src/internal/mira/memory_agent.hpp:140-156,234-251` 的现有
  `MemoryAgentService` 以 `MemoryWorkBinding` 和 `TaskId` 为工作所有权边界，
  `submit()` 依赖已注册的 work，而不是可直接接收任意角色消息；
- `src/runtime/runtime.cpp:133-160` 只装配 `TaskAgentRuntime` 和 `AgentRoleRuntime`，没有
  统一的记忆服务 owner；
- `src/interaction/interaction_memory.cpp:30` 仍存在由 `InteractionCoordinator` 注入
  `MemoryAgentService` 的旧装配路径。该路径不能直接视为新的 Mira 内部角色接线，否则会
  并存两套记忆服务 owner。

因此，当前“行为经历已投影到 `MemoryAgentService` 输入”只能证明输入投影已经存在，不能证明
记忆智能体已经接入 Mira 的统一生命周期。

## 决定

### 1. 生命周期 owner

`MiraRuntime` 的内部装配协调层是记忆服务的唯一生命周期 owner。它负责在同一 Executor、
同一运行时身份和同一持久事件存储下创建、初始化、关闭 `MemoryAgentService`，并与任务角色、
业务角色使用同一条关闭顺序。

`AgentRoleRuntime` 不拥有第二个 `MemoryAgentService`，也不直接拥有 `IMemory` 或记忆存储。
角色运行时只获得一个窄的、可记录失败的记忆工作提交 seam；该 seam 的语义是“提交记忆工作
请求”，不是“向记忆智能体发送普通业务消息”。

### 2. 记忆工作不进入普通通信图

记忆智能体不作为 `send_message` 的可选接收者，不建立普通角色收件箱，不因记忆评分、整理、
容量清理或遗忘唤醒对外、决策或任务角色。业务角色的行动、工具结果、观察、验证和消息
行为先形成统一事件/经历依据；记忆服务在主业务消息路径外消费这些依据。

记忆工作失败、降级或积压必须留下结构化事件和可查询状态，但不得伪造业务角色已收到结果，
也不得将失败转换成隐式对话回复。

### 3. 统一输入与准入

后续接线只能复用现有 `MemoryAgentService` 的 `Record`、`Recall` 和 `Compress` 语义，
不得新建第二个事件库、第二套记忆状态或另一个“轻量记忆 agent”。所有候选仍须经过既有
事件引用、范围授权、来源去重和 `MemoryRecord.importance` 规则。

Mira 自身情绪状态尚无真实生产来源时，记忆服务必须保持该评分维度缺失并按已有规则重归一化，
不得用外部说话人的情绪、固定零值或模型猜测补造。

### 4. 任务绑定缺口先解决，不临时伪造 TaskId

现有 `MemoryAgentService` 的 `MemoryWorkBinding` 以任务为授权和恢复边界。正式接线前必须
明确记忆工作使用的稳定工作身份、范围、epoch、恢复和关闭语义；不能为了调用 `submit()`
临时创建一个不可见任务、复用业务任务作为记忆角色身份，或把宿主的交互 session 偷换成
记忆工作 owner。

在该身份契约闭合前，`offer_to_memory()` 保持证据记录能力，但不得改名或宣称为完整记忆
智能体接线；`ManagedConversation::open` 继续保持阻塞。

### 5. 关闭顺序

外部 owner 先停止新的业务输入和记忆工作生产，再请求角色与任务取消，回收记忆服务的
Executor worker，等待需要完成的有限记忆工作，最后执行 Executor shutdown。记忆服务不得在
其 worker 内等待自身关闭，也不得由 `AgentRoleRuntime::close()` 隐藏或提前关闭。

## 下一步验收边界

下一项实现只能是同一装配链中的最小接线，且必须同时证明：

1. `MemoryAgentService` 由 Mira 内部唯一 owner 创建、初始化和关闭；
2. 角色行为能提交到该服务，提交失败对调用方和 Observer 可见；
3. 记忆工作在主业务角色消息路径外运行，不增加普通消息地址；
4. 同一事件页、来源身份和 `MemoryRecord` 准入规则被复用；
5. 正常完成、处理器失败、Executor 拒绝、取消、关闭和重启恢复均有测试；
6. 不引入宿主侧历史管理、第二 AgentLoop、临时 TaskId 或第二记忆 owner。

在 `IMemory` 的真实装配、记忆工作身份以及 `MemoryAgentProcessor` 的生产供给尚未闭合前，
本项保持阻塞，不做表面接线。

## M48-05e 实现记录（2026-12-21）

- 变更：`MiraRuntime` 新增 `MemoryAgentRuntimeConfig` 与
  `configure_memory_agent_service()`。Runtime 使用自己的 Kairo Executor 创建并初始化
  `MemoryAgentService`，在 `Impl` 中仅保留一个 owner；空的 memory/event store、非 Running
  状态和重复配置均被明确拒绝。`finish_shutdown()` 在关闭业务角色和任务角色前协作关闭该服务。
- 代码证据：`src/internal/mira/runtime.hpp`、`src/internal/mira/runtime_impl.hpp`、
  `src/runtime/runtime.cpp`、`tests/m48/m48_memory_agent_owner_test.cpp`。
- 验证：`mira_core` 构建通过；`mira_m48_memory_work_contract_test`、
  `mira_m48_memory_agent_owner_test`、`mira_m48_agent_architecture_test` 共 3/3 通过；
  `git diff --check`、`python3 tools/check_docs.py .` 与
  `python3 tools/check_architecture.py` 通过。
- 限制：本切片只闭合 Runtime owner 与基础生命周期，不代表真实宿主已经提供最终
  `IMemory`、processor、稳定 `MemoryWorkId` 恢复或角色提交接线；没有移除
  `InteractionCoordinator::set_memory_service()`，也没有解锁 `ManagedConversation::open`。

## M48-05f 实现记录（2026-12-21）

- 变更：新增 `MemoryWorkSubmitter` 作为角色到 Runtime 的窄回调；`AgentRoleRuntime`
  仅保存该回调并转发已经准备好的 `MemoryAgentRequest`。`MiraRuntime::submit_memory_work()`
  是唯一服务提交边界，检查 Runtime 仍处于 `Running` 且唯一 `MemoryAgentService` 已配置后，
  再调用现有 `MemoryAgentService::submit()`。Runtime 拒绝角色配置注入另一条 submitter，
  防止形成第二个 owner 或宿主旁路。
- 代码证据：`src/internal/mira/memory_agent.hpp`、
  `src/internal/mira/agent_role_runtime.hpp`、`src/model/agent_role_runtime.cpp`、
  `src/internal/mira/runtime.hpp`、`src/runtime/runtime.cpp`。
- 验证：`mira_core` 构建通过；`mira_m48_memory_submission_seam_test` 通过，覆盖未配置
  owner、非 Running Runtime、角色回调转发和角色关闭后的拒绝；`git diff --check`、
  `python3 tools/check_docs.py .` 与 `python3 tools/check_architecture.py` 通过。
- 限制：该 seam 不替代 `MemoryWorkBinding`、稳定 `MemoryWorkId` 恢复或窗口协调器；
  当前没有角色生产并提交完整 `MemoryAgentRequest`，`offer_to_memory()` 仍只是证据记录。
  因此本记录不宣称记忆智能体已完成生产接线。

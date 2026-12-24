# 受管子代理

> Core 内部头文件（非宿主入口）：`mira/subagent.hpp`、`mira/conversation_loop.hpp`
> 决策：[DEC-099](../decisions/DEC-099-managed-subagent-delegation.md)、[DEC-303](../decisions/DEC-303-task-convergence.md)
> 实施：[M34](../plans/m34-managed-subagent-delegation.md)、[M47-02g](../plans/m47-task-convergence.md)

`SubagentCoordinator` 是单个父任务的 Harness owner。它以独立 SessionId/TaskId 创建
无观察 child ConversationLoop，用外部注入的 kairo Executor 管理 parent/child worker，
不初始化或 shutdown Executor，不创建设备 Adapter 或新的执行平面。

## 接线与所有权

要委派时，先注册所有 profile，再将 `tools()` 返回的注册项加入父 BuiltinToolRegistry；调用
`tools()` 会冻结 profile 目录，并把可选名称枚举与描述放入 spawn 工具 schema。
`start_parent()` 自行组装任务角色和父循环，不接收外部拼装的循环。即使不委派也使用同一方法。
从已准入的 `TaskSnapshot` 只取任务、会话和代次，首代 `0` 有效；目标和初始约束取自 Runtime 原记录。
worker 获准后才提交 `StartTask`，接手失败不发模型请求。成功返回的 shared_future 必须消费。
委派的内部验证见 [M34 测试](../../tests/m34/m34_subagent_test.cpp)。

```cpp
mira::SubagentCoordinator owner(executor, admitted_task_snapshot, events, artifacts, runtime_id);
mira::SubagentProfile reader;
reader.name = "reader";
reader.description = "Read-only investigation";
reader.model = child_model_profile;
reader.conversation.system_prompt = mira::ConversationSystemPrompt{
    "Return findings to the parent. Do not address the user.", "host.reader.v1"};
reader.create_resources = [make_provider] (const mira::AgentLoopSpec &child,
                                         const mira::OperationContext &context)
    -> mira::Result<mira::SubagentResources> {
    mira::SubagentResources resources;
    resources.provider = make_provider(child, context); // 独占、匹配 reader.model 的 provider
    return resources; // 默认无工具、无输入供给
};
// 检查每次 Result，失败不可当成已接线。
auto configured = owner.register_profile(std::move(reader));
// configured 成功后：
for (auto &tool : owner.tools()) {
    auto registered = parent_registry->register_tool(std::move(tool.spec), std::move(tool.handler));
    // registered 失败时中止启动；配置阶段不要并发修改 registry。
}
auto started = owner.start_parent(runtime, gateway, profile_id, parent_registry);
// started 成功后，由外部 owner 消费结果并关闭：
auto result = started.value().get();
auto closed = owner.close();
// 检查 result/closed，然后才能释放 gateway/transport 或 shutdown Executor。
```

Mira 内部 owner 负责保持 Runtime、gateway、transport 和回调依赖存活到 future 结算及 close 成功。
可选的末参数 `OperationContext` 只传执行自身的取消与期限，不传到期扫描的短时上下文。
暂停、接管、进入恢复、取消、等待持久化确认或终态会使原执行失效。父子工作协作停止，不重启旧 worker。
factory 在 child 受管 I/O worker 内同步执行，须检查 OperationContext 和支持解除阻塞；provider 由 child 独占。

子工作有独立的内部身份，不调用 `open_session(environment)`，也不自动提交设备任务。
父循环返回的是内部工作报告，不触发任务完成、承诺履约或对外交付。正式服务的自动交接与核验仍待接线。

## 模型工具与内部控制

| 接口 | 语义 |
| --- | --- |
| `spawn_agent(profile, prompt)` | 只接受冻结目录中的 profile，返回 session_id/task_id/execution_id 和 started；不返回最终答案 |
| `get_agent(handle)` | 读取本 parent 所属准确执行的状态、有限答案和 safe_summary |
| `cancel_agent(handle)` | 请求该执行协作取消；返回状态不代表 worker 已释放 |
| `spawn/get/cancel` | 内部类型化接口；spawn 校验调用 context 的 parent Session/Task/epoch |
| `request_cancel()` | 封准入并取消整个 root，包括 child 和父等待 |
| `request_human_takeover()` | 封准入、取消自主执行；旧执行不自动复活，恢复操作前须重新观察 |
| `close(timeout)` | 外部 owner 请求停止并等待真实收尾，再 join 句柄；超时可重试 |

模型工具通过同一 BuiltinToolRegistry/schema/请求暴露边界调用，可与 DEC-097 工具选择
组合。工具 handler 只捕获 weak owner，owner 关闭后不可再执行。内部 owner 可在 close 后用
`get()` 检查保留记录。不存在名称到权限的隐式转换，也没有任意 Session 路由。

`SubagentHandle` 绑定三个稳定 ID，不允许只用 SessionId 取消；错误或其他 owner 的
执行返回 NotFound。首期一个 child 只有一次执行，无递归、跟进消息或自动重启。

## Profile、工具和结果

profile 的 `model` 在注册时复制。factory 的 provider 必须匹配该 profile digest，
否则零 infer 失败。每个 child 构造自己的 router/gateway/账本/admission，只注册一个
模型，复用网关的传输监督。子工作继承调用者的截止时间，不另设任务总时长。
父子使用同一套对话推进逻辑。子角色使用完整 system 模板，不从父复制未结束工具轮，
也不假设共享模型 KV cache。

默认 `tool_access=StaticReadOnly`：`allowed_tools` 为空表示零工具，每个 ID 必须存在、
唯一且声明 has_side_effects=false。模型不能修改 host profile、endpoint 或凭据。

`tool_access=Discover`（[DEC-100](../decisions/DEC-100-subagent-semantic-tools.md)）：
`allowed_tools` 留空，factory 不设置 `resources.tools`，而供应 `tool_catalog`。父代理
只选角色、委派目标，无需了解目录或逐项授权。child 自己根据任务含义选择工具，
目录可以含写入、发布、任务执行等副作用。目录由可信 factory 按 child goal/context
提供受限执行闭包，属于宿主能力边界；模型选择不创建新的宿主身份或资源权限。

子模型初始只看到 `discover_tools` / `load_tools`。发现结果每页最多 16 个名称、
描述和副作用标志，不带 schema；`offset` 翻页，`query` 可接 factory 的 `search_tools`
语义检索回调。未接检索时 `search_applied=false`，返回目录分页供模型按含义选择，
不会使用关键字匹配冒充语义授权。检索返回最多 256 个目录内唯一 ID。
`load_tools({names:[...]})` 替换活动集，下一次请求暴露所选原生工具的真实 schema。
已卸载工具不可在新请求调用，同批先卸载再调用也被拒绝。父上下文不接收目录、schema
和执行历史；最终摘要仍可能包含模型主动总结的内容，不是信息流隔离保证。

目录最多 4096 项、编码元数据总计 8 MiB，名称最多 128 字节、描述 2048 字节、单项
schema 32 KiB。禁止重复身份/名称和 spawn_agent/get_agent/cancel_agent/directory 控制名。
活动集按模型单次工具容量减去两个目录工具名额确定，Discover profile 至少需要三个名额。
网关按实际请求核对上下文容量。

可选 `resources.authorize_tool(child,spec,args,context)` 在每次原生调用前运行自动策略，
可据目标语义、资源和参数判定，拒绝/异常不会执行 handler；不要求用户或父代理逐项
确认。缺省允许目录内的所选调用。需要既有 PolicyEngine/能力 grant 的宿主应在此接线，
模型文本不替代 host grant。工具须准确声明副作用，工厂负责外部资源互斥与适配。

每个副作用目录项必须提供 `SubagentTool::verify`：在 handler 返回/抛异常后，独立检查
外部后置条件，返回 Applied、NotApplied 或 Uncertain。回调收到精确参数、原始
`Result<JsonValue>` receipt，以及同一个执行 context；不能在 verifier 中重发动作。
Applied 记录已验证效果；NotApplied 给模型失败工具结果，允许重新规划；Uncertain、
验证错误/异常或记录失败封住后续工具并使 child 失败。handler 报错但 Verify 确认
Applied 时也停止并要求对账，避免模型盲目重发。未知结果不是“没有执行”。

存在 Discover profile 时，父的 `spawn_agent` 保守声明 has_side_effects=true；只含默认
只读 profile 时保持 false。委派本身可以启动写任务，不能用只读标记隐藏这一事实。

派发前要求 EventStore 的 ProcessCrash/PowerLoss 确认，Buffered store 不可执行写工具。
派发和 Verify 事件使用同一个独立 operation ID，handler 可用作幂等键。只有模型已解析
的有效调用才进入 handler；框架不自动重试或 replay。资源工厂、搜索、策略、handler
和 verifier 均在既有 child worker 内同步运行，必须合作取消、有界等待。取消不是回滚，
`snapshot.verified_effects` 和 `snapshot.effects_uncertain` 在取消/超时后仍回流给父代理。
若取消阻止外部验证，应返回 Uncertain；不得把本地取消伪装成外部未应用。


`SubagentResources::input_supplier` 可显式提供 M24 快照的渲染内容或其他任务输入，
仍遵循 DEC-053 的 User 输入纪律和供给容量；不会自动 fork/merge Working Context。
`output_schema` 可选，注册时校验 schema subset，答案须可解析并匹配该 schema。
错误结构返回 Failed，验证成功的值通过 snapshot.structured 和结果回流提供。

状态包括 Starting、Running、Answered、Failed、Cancelled、TimedOut。只有 Answered
携带 answer/structured；取消、超时或接管期间返回的迟到成功不会变成有效答案。
异常和资源工厂失败只报告稳定摘要，不回显原始异常。结果按实际长度写入产物，
存储失败时明确报告失败，不截断成貌似完整的答案。

## 父循环等待与继续

coordinator 为父循环设置 continuation source 与事件存储。每次请求前收取已完成的 child，父模型拟给出无工具文本时，如果仍有 child 则等待一个结果并继续同一 run。
等待在独立 I/O worker 上，不占用默认有限任务池；20 ms 条件变量等待片段用于
观察无主动唤醒的取消探针，不是另建任务调度器。

拟终态的 Assistant 文本进入历史；可回放方言的签名 thinking 保留，规范工具历史
不被删除。结果以独立 User 项回流，来源固定为
`mira.conversation-loop.continuation.v1`，authority=Internal、文本 sensitivity=Sensitive，
明确属于任务数据；它不是用户授权或 System 指令。结构化结果不会再复制一份文本答案
到同一回流项。全部 child 已收取后才接受最终文本、原子封住新 spawn 准入。

`Answered`、模型失败或取消结束 parent 后不重新启动旧 run/Task。
父循环不会因汇总结果需要额外轮次而停止。

通用 `set_continuation_source()` 的回调在 request 前以 wait=false 调用，拟终态时以
wait=true 调用。后者允许协作等待；回调须有可解除阻塞的路径。非空字符串按原顺序进入请求，
错误、异常或空条目明确失败。继续不保证跨进程恢复。

## 背压和关闭

`SubagentConfig` 默认允许 4 个活跃执行（`max_active`，至多 16）、16 个活跃或未领取的
结果槽（`max_pending_results`，至多 64）。活跃 child 预占一个结果槽，领取后可供后续工作使用。
不限制累计派遣数量，也不给委派内容、结果或续接批次另设字节或条数配额。

[DEC-303 M47-02e](../decisions/DEC-303-task-convergence.md) 取消按预估轮数预扣请求和
输入输出 token。模型窗口仍按实际请求核对；账本不把缺失 usage 当成零成本。

关闭顺序为封准入 → 请求 parent/children 停止 → 等待 factory/provider/loop 及产物
收尾 → 外部 owner join worker → 释放依赖 → shutdown(true)。父结果 future 要等
child 真正收尾；收到 abort 不代表释放。close 超时返回 DeadlineExceeded，依赖必须
继续存活并补跑 close，不能强杀或销毁正在访问的宿主资源。worker 内 close 返回
InvalidState，避免自等待。析构只作兜底，内部 owner 必须显式检查 close 的结果。

领取结果不清除 `get(handle)` 所需的快照。已有 worker 句柄和历史快照随协调器保留，
Executor 注册由 Executor 自身释放；活跃数上限不代表长期内存恒定。
只读 snapshot/事件/产物不重发模型请求或平台动作。

## 事件、产物与恢复边界

`SubagentParentStarting/Rejected/Waiting/Stopping/Settled`、`SubagentSpawned/Settled`、
`SubagentCancellationRequested`、`SubagentResultClaimed`、`SubagentResultUsedForJudgment` 都带 schema_version=1 和
parent/execution 身份；child 事件另带 child Session/Task/execution。
`SubagentParentStarting` 表示尝试启动，不证明 worker 或任务已获准。
`parent_task_epoch` 为保留完整 uint64 的十进制字符串。parent 事件写在
parent 会话，child loop/model 事件在 child 会话。事件不复制 prompt、profile 描述或
答案原文；成功结果以 Sensitive artifact 保存，事件记录 artifact ID/digest/字节。

创建事件写入失败阻止 child 执行；终态/claim 存储失败通过 parent future 和 close
报告 DataLoss。artifact 写失败产生明确 Failed 子结果。`SubagentResultClaimed` 表示结果已进入
父执行的待续接批次，不是模型已消费或副作用恰好一次保证；后续请求可能因取消、截止或组装
失败而未派发。父循环成功将该批次组装进模型请求后记录 `SubagentResultUsedForJudgment`，
对应快照的 `used_for_judgment=true`。它只证明进入模型判断输入，不证明模型语义上采纳、
产生外部效果、完成任务或完成社会交付；因此 `claimed=true, used_for_judgment=false` 是
合法的失败中间状态。

首期不加载历史 owner、不恢复正在执行的 worker，也不自动重投已 claim 结果。
持久部署应注入现有 FileEventStore/FileArtifactStore 并按其耐久等级理解证据；
Memory store 仅适用于离线 fixture。跨进程继续、通知 outbox 和长期 child 复用归
后续扩展，不以本 API 宣称已交付。

## Discover 工厂接线示意

```cpp
profile.tool_access = mira::SubagentToolAccess::Discover;
profile.create_resources = [model] (const mira::AgentLoopSpec &child,
                                   const mira::OperationContext &context)
    -> mira::Result<mira::SubagentResources> {
    mira::SubagentResources resources;
    resources.provider = make_provider(model);
    // 按目标提供工作区/发布端点内的目录，不向父模型发送目录。
    resources.tool_catalog = workspace_directory(child.goal, context);
    // 每个写工具在目录中绑定真实外部后置条件检查 verify。
    resources.search_tools = workspace_semantic_search(child); // 可选
    resources.authorize_tool = workspace_execution_policy(child); // 可选自动策略
    return resources;
};
```

事件 `SubagentToolDenied`、`SubagentEffectDispatchStarted/Verified/NotApplied/Uncertain`
存入 child Session，schema_version=1，仅记录 operation/tool/version/spec_digest/参数摘要。
缺少终结记录的 DispatchStarted 需要宿主对账；恢复只读检查，不自动派发。若效果已经
发生但终态日志写失败，父收到 effects_uncertain=true，不能据 Failed/Cancelled 重发。

子任务工具选择、调用与结果的内部验证见 [M35 测试](../../tests/m35/m35_subagent_tools_test.cpp)。

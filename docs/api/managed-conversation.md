# 受管文本收发

> 状态：Active
> 更新日期：2026-12-14
> 依据：[DEC-282](../decisions/DEC-282-managed-text-message-delivery.md)、[DEC-283](../decisions/DEC-283-shared-conversation-egress.md)、[DEC-284](../decisions/DEC-284-managed-conversation-owns-commitment-dispatch.md)、[DEC-286](../decisions/DEC-286-managed-dialog-turn.md)

常驻宿主链接 `Mira::memory_host` 并包含 `mira/managed_conversation.hpp`。在非 worker 线程调用
`ManagedConversation::start(services, channel, commitment)`，传入初始化后的 Runtime、Interaction
Coordinator、专用 Model Gateway、kairo、支持 `ProcessCrash` 的事件库及稳定的 `agent_id`。省略
`commitment` 时只处理入站轮次。创建后用 `receive(message, context)` 交付已认证输入。
Coordinator 的会话与资源按现有准入规则装配。长期收件的消费者可在启动时绑定归属已验证的会话
提供器，以复用 Runtime 会话容量。

每次调用传入已认证主体、稳定消息 ID、渠道、非敏感的绑定地址与文本。宿主实现 `authorize` 和
`send`。两个回调接收同一类 `ConversationRoute`，只包含主体、渠道和地址。`authorize` 是可跨
线程调用的有界实时权限检查。`send` 在 kairo worker 上运行，须在实际
派发前用当前授权与 `OperationContext` 核对目的地，并按渠道可证实的结果返回 `Delivered`、
`NotSent` 或 `Uncertain`。回复文本视图仅在调用期间有效。需要渠道幂等键时使用 `delivery_id`。

从非 worker 宿主线程调用 `receive`，同一 Agent 与事件库只运行一个受管入口。入口同一时间接纳一轮，
竞争调用得到 `ResourceExhausted`，可在外部重投同一消息。模型和渠道执行使用协作取消，并受调用者
期限和 Mira 的 90 秒轮次上限约束。关闭时先停止收件，再从非 worker 线程调用 `close()`。关闭等待在途收件及内部调度退出并返回诊断，
重复关闭读回相同结果。最后按 Runtime、Coordinator 与 Executor 的所有权契约清理资源。

| 结果 | 含义 |
| --- | --- |
| `Delivered` | 渠道确认派发且 Mira 保存了回执。实际含义由渠道定义 |
| `NotSent` | Mira 可确认未调用发送，或适配器确认了未派发 |
| `NotSent` 且 `needs_reconciliation` | 只有收件保留记录。用 `delivery_id` 核对 Input Ledger 的准入和结算 |
| `Uncertain` | 渠道无法确认结果，或已有发送栅栏但尚无耐久回执。按 `delivery_id` 对账 |
| `ExecutionUncertain` | 当前发送回执未落盘，错误携带发送 ID。可重投以读取持久状态 |

同一 Agent、主体与渠道内，消息 ID 必须稳定且唯一。已有保留记录的重投先核对当前授权和原地址，
再返回 `duplicate`，只读回执且不会重新建任务、调用模型或派发。`receive` 返回错误时，带有
`operation_id` 的错误使用同一发送标识。重启后使用同一 Agent ID 和事件库。

## 入站轮次记忆

Coordinator 在启动前绑定 MemoryAgentService 时，受管入口等待本轮 Recall，按当前任务和记忆版本
供给模型，并在任务结算前登记模型实际使用的记录。宿主只需装配记忆服务。这个模式由受管入口占用
专用 Gateway 的上下文供给器和使用回执槽位。模型调用与记忆写入通过 kairo 推进。

结算提交的 Record 作业在发送后最多等待 10 秒，并受轮次剩余期限约束。当前发送结果由 `delivery`
报告。`memory_error` 单独报告写回失败、超时或剩余页。重复消息查询保存的发送状态，记忆补跑通过
既有结算恢复路径完成。未配置记忆服务时可运行纯文本轮次。

在 `ManagedConversationServices` 中绑定 `history_index` 后，Mira 从可信会话事件推进索引，保留近期
连续性并检索相关旧片段。`social` 绑定社交目录、记忆库、报告者和时区。Mira 根据当前会话主体装配
社交查询和选择工具，核对原始发言来源，在轮次有效且模型产出终答时提交所选偏好和关系。
`diagnostics` 提供本轮可安全展示的索引、社交和承诺诊断。重复投递只读取持久的投递状态。

## 承诺记录与到期外发

启用主动履约时，在启动参数 `ManagedCommitmentBinding` 中提供已获授权的接收地址、已打开的会话、
数据目录、恢复用 Checkpoint 和 Environment，以及独立于收件的模型 Gateway。同一个实例有一个
承诺绑定。Mira 在匹配绑定的轮次召回待履行承诺，并装配单次和周期承诺工具。工具调用先选择候选，
Mira 在任务完成且渠道确认发送后，用持久的终答凭据核验引文再写入目标库。`dispatch_due` 控制到期调度，
默认启用，关闭时可只收录承诺。两条路径共用一个独占目标库。关闭时先停止调度，再关闭承诺库。

回复回执与承诺写入是两次持久操作。进程若在收到发送确认后、写入承诺前中断，重投可查发送回执。
承诺写入恢复仍有待接入。

Mira 核验目标任务、会话主体和任务世代，评估承诺，并通过同一个 `send` 回调输出。`ConversationReply.kind`
区分 `Reply` 和 `FollowUp`。`FollowUp` 依据当前 Goal 操作 ID、Agent ID 和主体去重，并绑定第一次
选定的渠道与地址。确认送达后记录 `CommitmentDelivered` 履约证据。发送结果不确定时使用发送 ID
对账。`receive` 仍同步返回轮次回执，到期工作独立推进。

## 运行 CLI 参考宿主

使用与[命令行记忆宿主](durable-memory-host.md#运行命令行记忆宿主)相同的模型环境变量。
普通聊天与 `--managed-text` 共用入站轮次。使用 `--managed-text` 时，输入格式为消息 ID、制表符、消息正文，并同时启动到期检查。进程保持运行时，即使 stdin
没有新消息，也能把已接纳承诺的结果送到 stdout。普通回复使用原来的纯文本行，到期承诺按
`--serve-commitments` 的格式输出含 `operation`、`session`、`task` 和 `message` 的 JSON 行。

```bash
printf 'msg-1\t你好\n' | build/debug/mira_memory_chat PRIVATE_DATA_DIRECTORY --managed-text
```

向同一数据目录和入口再次提交 `msg-1` 可查收件状态。对于已交付消息，CLI 不再写入 stdout。

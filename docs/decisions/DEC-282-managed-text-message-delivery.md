# DEC-282 普通文本消息的受管收发

> 状态：Accepted
> 日期：2026-12-11
> 负责人：Mira Maintainers
> 冻结里程碑：M37
> 依据：[DEC-068](DEC-068-interaction-coordinator-and-principal-input-entry.md)、[DEC-202](DEC-202-outward-and-task-conversations.md)

`ManagedConversation` 为普通文本提供一次调用完成的收发入口。宿主认证消息、解析渠道地址、提供当前
渠道授权与实际发送。Mira 通过现有 Input Ledger 接纳和路由文本，用 `ConversationLoop` 生成结果，
记录 Runtime 终态及输入结算，再决定是否派发。模型与发送使用 kairo 的有限任务，消费各自 future。
取消、暂停、接管或会话切换失效通过任务世代和会话状态拦住迟到结果。渠道在派发点复核实时授权，
并通过操作上下文响应取消。

首轮使用独立的 `mira.conversation.*.v1` 事件流，以稳定 Agent ID、租户、用户、渠道和消息 ID
派生流标识与发送 ID。`receive-reserved` 绑定地址摘要，先于 Input Ledger 准入。`send-started`
达到 `ProcessCrash` 耐久性后才允许调用适配器。`delivered`、`not-sent` 和 `send-uncertain`
记录外发结论。新事件与任务结算分开写入，保留两种事实在重启时的区别。交付流只存 ID、地址摘要
和状态。正文继续由现有输入及对话事件策略管理。

重投已有 ID 时，Mira 只读取该流。仅有收件保留记录时返回 `NotSent` 与 `needs_reconciliation`，
因为可能曾开始准入或运行任务。发送栅栏存在但缺少确定回执时返回 `Uncertain`。Mira 保留发送 ID
供渠道对账，对账完成前禁止自动重发。协议依赖每个 Agent 的事件库由单一受管所有者排程。跨进程
同时运行、发件续办和外部渠道对账接口留在 [M37-08](../plans/m37-independent-agent-and-delegation.md)。

首个参考适配器是 `mira_memory_chat --managed-text`。迁移默认对话仍需接通历史、记忆使用回执、
关系工具和承诺，并复跑其现有验收。跨渠道任务查询及耐久唤醒沿 DEC-202 的完整设计推进。

## 2026-12-16 受管工具请求重投（M40-04m）

同一地址复用消息 ID 却更改正文时，直接返回原回执会让调用方误判另一项工具操作已完成。保留原交付 ID 算法，在普通输入的 `receive-reserved.v2` 记录中同时绑定地址摘要与正文校验值。数据为地址 SHA-256 和正文校验值的两个连续 64 位十六进制字符串。正文校验值是对交付 ID 字符串与原始正文 SHA-256 十六进制串的拼接再做 SHA-256。记录不保存原文，摘要仍按受保护数据管理。授权和原地址核对优先，正文冲突返回 `AlreadyExists`，不能触发任务、模型、工具或投递。把正文作为交付 ID 的一部分会使冲突请求创建新任务，因此不采用。

已有 v1 记录缺少正文证据，保留原地址检查和只读回执语义，禁止借重投写入或重建。到期跟进仍按原操作和地址去重，保持 v1 格式。

# DEC-327：对外智能体通过显式发布工具产生外部反馈

> 状态：Accepted · 日期：2026-12-21 · 负责人：Mira Maintainers · 冻结里程碑：M48
>
> 替代 [DEC-319](DEC-319-environment-tools.md) 中“Core 不预置通信工具”的限制；保留
> [DEC-317](DEC-317-role-context-and-action.md) 的“模型文本不自动发送”和显式行动原则。

## 决策

1. `ManagedConversation::receive` 只负责可靠接纳外部消息，并将消息交给对外智能体；它不等待
   回复，也不把回复目标、渠道或发送动作隐含在收件调用中。
2. 对外智能体的外部反馈必须通过显式的 `publish_external` 工具调用产生。普通模型文本、
   `receive` 的返回值和角色循环结算都不自动形成对外发送。
3. `publish_external` 的参数至少包含不透明的目标标识和正文。工具只对对外智能体装配；决策、
   任务和记忆角色不能通过该工具直接产生社会副作用。
4. Mira 提供统一的工具契约和工具执行边界，但具体执行器可以由 Mira Core、Mirage/其他宿主
   适配器，或已通过统一工具准入的外部/MCP 工具实现。执行器返回的结构化结果是实际交接事实；
   工具调用和结果进入事件/记忆证据链，失败或不确定不得伪装为已送达。
5. 对外智能体可以自主决定是否调用该工具、调用哪个目标以及发送什么内容。框架不把每条来信
   自动映射成回复，也不要求先经过任务智能体。
6. 本决策不引入第二个对话入口、宿主侧回复专线、隐式文本转发或额外的 AgentLoop。`receive`
   是输入边界，`publish_external` 是对外副作用的工具边界。

## 当前实现边界

`AgentRoleRuntime` 只在提供执行器时装配发布工具，普通文本不发送。执行器明确返回
`ExecutionUncertain` 时，工具回执仍是 `failed=true`（没有成功回执），但模型可从错误摘要
看到 `ExecutionUncertain`，`ToolExecuted` 另记 `execution_uncertain=true`，
`AssistantSpeech` 的调用状态和 Record 行为经历均标明结果不确定。只按错误码区分，不从
错误文字推断是否送达，不因该结果自动重发。事件不增加目标、正文或错误原文。
渠道路由、外部工具安全审查、交付查证和 Mirage 装配仍由后续工作完成。

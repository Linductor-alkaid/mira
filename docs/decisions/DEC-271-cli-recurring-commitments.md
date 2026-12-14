# DEC-271：从 CLI 对话接纳和执行固定间隔承诺

> 状态：Accepted
> 日期：2026-12-10
> 负责人：Mira Maintainers
> 所属工作项：M30-38、M30-37
> 依据：[DEC-166](DEC-166-evidenced-recurring-plan-recording.md)、[DEC-268](DEC-268-record-cli-agent-selected-commitments.md)

CLI 普通对话提供 `retain_recurring_commitment`。Mira 自主选择接纳固定间隔承诺时提供首次等待
时间、重复间隔和拟写入终答的原句。两类承诺使用独立的严格工具 schema，一次性承诺使用
`retain_commitment`。CLI 成功结算后，沿既有终答证据和主体授权调用
`record_conversation_recurring_plan`，保存计划及其下一次触发。

`--serve-commitments` 使用现有 Kairo 扫描、当前 tenant/user 和协调层准入，按计划版本与预定时刻
登记每次触发。文本任务用既有 `deliver_follow_up` 让 Mira 决定是否交付。成功交付后，派发器核对
该触发绑定的任务流和持久 `CommitmentDelivered` 回执，完成当次触发的对账。后续触发按原定
间隔推进。关闭时 `completed-occurrences` 报告已完成对账的次数。

本次 CLI 交付覆盖固定间隔文本计划及正常重启后的下一次触发。日历规则、普通对话中主动召回重复
计划以及已开始但缺少交付回执的重复任务恢复不在本次验收范围内。

# DEC-268：在 CLI 对话中记录 Mira 自主接纳的一次性承诺

> 状态：Accepted
> 日期：2026-12-09
> 负责人：Mira Maintainers
> 所属工作项：M30-38
> 依据：[DEC-164](DEC-164-evidenced-conversation-commitments.md)、[DEC-266](DEC-266-autonomous-agent-decisions.md)

常规 CLI 对话向 Mira 提供 `retain_commitment`。Mira 选择接下有明确时限的后续事项时，
可提交拟在终答中使用的完整原句和相对于结算的秒数。工具只在当前任务内暂存一个选择。
任务完成后，宿主用 `ConversationLoopResult` 提供的耐久 `ConversationSettled` 回执读取
完整终答。只有副本与实际终答原文匹配时，才沿既有承诺入口写入。模型无须逐次取得用户
批准，用户消息不直接进入承诺记录。CLI 报告写入结果。

承诺归当前私有目录的 tenant 和 user，由独立的目标库保存。普通对话按该归属读取待办，
以低优先级上下文提供给 Mira。一次性承诺写入和召回使用同一个目标归属。`retain_commitment`
可记录待办，派发由 M30-37 接线。多项承诺和重复计划仍可通过已有的结算消费者处理。

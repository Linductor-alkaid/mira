# DEC-241 从持久对话终答消费承诺

> 状态：Accepted
> 日期：2026-12-07
> 负责人：Mira Maintainers
> 所属工作项：M30-38
> 依据：[DEC-164](DEC-164-evidenced-conversation-commitments.md)、[DEC-165](DEC-165-batched-conversation-commitments.md)、[DEC-166](DEC-166-evidenced-recurring-plan-recording.md)

宿主可为一个已授权会话启动承诺消费者。消费者固定原 Runtime 和目标归属，从持久对话结算
分页读取完整终答，并把受授权的文本、时间和来源交给宿主分类器。分类结果为一次性目标、
重复计划或空结果。未成功、缺少终答引用或正文截断的结算可以推进水位。两种承诺沿既有
写入入口校验原文和期限，使用原终答派生的身份。

消费者在一页成功后持久记录进度。写入或分类失败时可重试同一页，与原定义一致且仍可重放的条目沿用原身份。擦除、纠正或结算引起的创建冲突保留原进度，
等待宿主处理。
每个来源绑定由一个消费者推进。宿主在重启后提供原会话及与原来源一致的分类策略，周期任务复用既有 Kairo 恢复计时器。

[DEC-244](DEC-244-commit-conversation-goals-with-receipts.md) 更新了目标写入与重试语义。
已有终答回执时，后续消费可跳过分类和目标创建。

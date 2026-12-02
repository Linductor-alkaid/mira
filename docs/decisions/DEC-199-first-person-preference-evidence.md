# DEC-199：从第一人称自述准备回答偏好

> 状态：Accepted
> 日期：2026-12-01
> 负责人：Mira Maintainers
> 所属工作项：M30-05
> 依据：[DEC-184](DEC-184-evidenced-preference-input-intents.md)、[DEC-185](DEC-185-advisory-preference-recall.md)、[DEC-195](DEC-195-autonomous-memory-and-data-erasure.md)、[DEC-197](DEC-197-prepared-preference-evidence.md)、[DEC-198](DEC-198-reply-referenced-preference-correction.md)

## 决策

`prepare_memory_intent` 从已接纳的原文识别单条中英文第一人称自述，并按句中的对象区分
回答风格 `answer.style` 和交流语言 `answer.language`。例如「我更喜欢简洁的回复」和
`I prefer to converse in English`。值逐字取自原文，保留大小写和语言。句末的句号属于
表达形式。引用、转述、疑问和无法落到单一值的复合输入继续参与普通对话。

自述产生 `Remember` 提案，采用 DEC-197 的原文摘要、当前授权、稳定提案 ID 和审批契约。
同键偏好已有不同值时，提交返回版本冲突，随后可通过明确键或回复引用准备纠正。已应用的
自述提案携带 DEC-198 的来源证据，可作为后续回复指代对象。

[DEC-204](DEC-204-first-person-preference-change.md) 支持含同一偏好旧值和新值的第一人称变化
自述。它通过完整旧值核对准备 `Correct` 提案。

先交付能完整定位原文的两类自述。开放语义、无回复标识的指代和其他记忆类别继续由 M30-05
跟踪。提案保存的是对话对象的偏好证据，Mira 自己决定如何使用。

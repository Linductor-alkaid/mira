# DEC-204：用第一人称的前后偏好自述准备纠正

> 状态：Accepted
> 日期：2026-12-02
> 负责人：Mira Maintainers
> 所属工作项：M30-05
> 依据：[DEC-197](DEC-197-prepared-preference-evidence.md)、[DEC-199](DEC-199-first-person-preference-evidence.md)、[DEC-195](DEC-195-autonomous-memory-and-data-erasure.md)

## 决策

「我以前更喜欢简洁的回复，现在我更喜欢详细的回复。」及
`I used to prefer concise replies, but now I prefer detailed replies.` 可以表达偏好变化。
协调层从当前已接纳的原文取出两个第一人称陈述，要求两者明确指向同一偏好键。首批支持
回答风格和交流语言。引用、疑问、跨类型组合和只有过去陈述的输入仍参与普通对话。

记忆服务在当前交谈对象获准的 User 范围内查找该键。自述中的旧值经现有主张规范化后，须
与当前记录的完整值相同。缺少记录返回 `NotFound`，旧值不一致返回 `VersionConflict`。
旧值核对与目标 ID、版本绑定在同一次准备内完成。新的偏好值保留原文，随后沿既有提案和审批。
重试与并发纠正继续使用 DEC-197 的证据和版本规则。

偏好变化是当前对话对象的自述证据，由 Mira 决定是否使用。更开放的释义和其他记忆类型继续
在 M30-05 推进。

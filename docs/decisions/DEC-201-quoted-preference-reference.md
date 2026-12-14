# DEC-201：用原话引用定位多轮偏好

> 状态：Accepted
> 日期：2026-12-01
> 负责人：Mira Maintainers
> 所属工作项：M30-05
> 依据：[DEC-195](DEC-195-autonomous-memory-and-data-erasure.md)、[DEC-197](DEC-197-prepared-preference-evidence.md)、[DEC-198](DEC-198-reply-referenced-preference-correction.md)、[DEC-200](DEC-200-adjacent-preference-reference.md)

## 决策

`纠正之前的偏好「我更喜欢简洁的回复。」：详细` 和
`correct the earlier preference "I prefer concise replies.": detailed` 用完整原话跨过中间对话。
协调层在同一主体、会话、工作及环境世代内保留最近八条已接纳的前序输入标识和正文摘要。未接纳的
前序输入或世代变化截断历史。工作结束时释放这些临时引用。

准备时以引文的原始字节摘要匹配窗口。无匹配返回 `NotFound`，多个匹配返回 `VersionConflict`。
有 `reply_to` 时用它缩小候选，引用 ID 和引文需要同时命中。选定的 ingress 继续核对输入账本、
当前授权、已应用的来源提案和原记录版本，沿既有审批流程准备纠正。

窗口仅保存摘要和标识，在当前进程内有效。逐字匹配可以区分同一偏好的不同发言版本，并使重复表达的
歧义可见。[DEC-203](DEC-203-preference-phrase-reference.md) 增加显式的偏好值短语定位。
通用释义、按主题定位及跨工作引用继续由 M30-05 跟踪。

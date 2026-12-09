# DEC-266 Mira 自主决定偏好和行为

> 状态：Accepted
> 日期：2026-12-09
> 负责人：Mira Maintainers
> 工作项：M30-05、M30-38
> 依据：[DEC-195](DEC-195-autonomous-memory-and-data-erasure.md)、[DEC-185](DEC-185-advisory-preference-recall.md)

Mira 自主决定自身人格与偏好、是否采纳请求、如何行动，以及记住、修正、使用或遗忘哪些信息。
外部表达提供决策证据。User scope 的偏好描述对话对象，作为跨会话参考交给 Mira。宿主负责
身份、能力范围和显式数据擦除的授权。普通运行中的每条偏好由 Mira 决定。

`mira_memory_chat` 从当前已接纳输入准备可核实的 User 偏好证据。在准备成功的当前轮次，
对话模型可以调用 `retain_preference` 选择该证据。请求、纠正和重复自述同样由模型选择。
工具只接受空参数。它将选择交给当前轮次，答复成功后宿主按原来源、范围和目标版本提交到
既有偏好事务。宿主执行既有事务的提交步骤，决策来源是模型工具调用。记录仍为
Unverified。首次写入、版本化纠正和同值不变沿用既有 consolidation。普通对话未选择写入时
不建立持久提案。跨会话回忆仍经 Recall 与 Gateway 准入，采用 DEC-185 的可选参考语义。

本决策更新 DEC-109 在默认对话路径的适用范围。显式宿主数据管理调用继续使用原控制契约。

[DEC-267](DEC-267-admit-host-dialog-preference-evidence.md) 更新了默认对话偏好的存储归属和召回。

# DEC-197：冻结对话偏好提案的输入证据和目标版本

> 状态：Accepted
> 日期：2026-12-01
> 负责人：Mira Maintainers
> 所属工作项：M30-05
> 依据：[DEC-184](DEC-184-evidenced-preference-input-intents.md)、[DEC-185](DEC-185-advisory-preference-recall.md)、[DEC-195](DEC-195-autonomous-memory-and-data-erasure.md)、[DEC-196](DEC-196-agent-owned-decisions-and-social-participation.md)

## 背景

对话明确表达的偏好可成为描述交流对象的证据。`prepare_memory_intent` 已核对原文，首次提交
却只核对 ingress ID，宿主可能在传递已准备请求时改写正文、提案 ID 或目标版本。若纠正的
目标发生变化，按同一输入重新查询还可能把旧证据自动绑定到新版本。

## 决策

记忆服务为每个当前已接纳输入保留至多一个偏好准备结果，包括提案 ID、意图种类、原始
偏好陈述摘要和可选的纠正目标 ID 与版本。首次准备要求有效的 User 范围 `mira.memory.manage`
授权。纠正使用该范围当前、唯一的同键偏好。重复准备返回首次解析的版本；需要纠正新版本时，
由新的已接纳输入提供证据。

带输入来源的首次提交在记忆服务校验完整准备结果，再按现有版本检查与审批流程处理。新的已接纳
输入使旧准备失效。已登记请求继续使用持久回执、完整请求摘要和当前授权重试。可信宿主也可以
通过既有结构化接口发起无对话来源的提案。两种提案均沿用 [DEC-109](DEC-109-memory-preference-approval.md)
的确认和落库规则。召回的偏好继续作为 Mira 自主考虑的参考。

准备只需当前工作的有界元数据，进程重启后通过当前输入重新准备。只核对 ingress ID 会丢失正文和
目标绑定；把未提交的准备也写入持久日志会延长临时状态的生命周期，并增加保留和擦除工作。

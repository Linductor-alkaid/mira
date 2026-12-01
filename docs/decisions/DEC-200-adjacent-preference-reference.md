# DEC-200：从相邻发言定位刚才的偏好

> 状态：Accepted
> 日期：2026-12-01
> 负责人：Mira Maintainers
> 所属工作项：M30-05
> 依据：[DEC-195](DEC-195-autonomous-memory-and-data-erasure.md)、[DEC-197](DEC-197-prepared-preference-evidence.md)、[DEC-198](DEC-198-reply-referenced-preference-correction.md)、[DEC-199](DEC-199-first-person-preference-evidence.md)

## 决策

`纠正刚才的偏好：详细` 与 `correct the preference I just stated: detailed` 在缺少 `reply_to` 时，
只引用同一工作紧邻的上一条已接纳输入。协调层为当前输入冻结上一条输入的 ID 和 ingress，并
要求租户、主体、身份版本、会话及工作和环境世代相同。准备时按输入 ID 重查账本，并核对原 ingress、
工作归属和适用的送达状态。随后按 DEC-198 核对已应用的来源提案和记录版本。

明确回复仍然使用宿主给出的引用。单独使用「这条偏好」时仍需明确回复标识。上一条输入缺少合格
提案或送达证据时返回 `NotFound`。已应用的原版本被替换时返回版本冲突。夹在其中的普通输入、
未确认接纳的在途输入和工作世代切换都会结束相邻引用的适用范围。

每个活动工作只保存相邻引用所需的有界标识。相邻关系留在当前进程，已登记提案继续使用原有持久回执
重试。往更早的对话中搜索可能把「刚才」套到别的偏好，跨工作查找也会丢失原来的归属证据。
此路径只准备供审批的纠正提案，偏好使用和对话中的遗忘仍由 Mira 自主判断。

[DEC-201](DEC-201-quoted-preference-reference.md) 扩展了进程内的引用窗口。「刚才」仍只取紧邻输入，
引文形式才在窗口中匹配原话。

# DEC-207：带原文证据的偏好解释入口

> 状态：Accepted
> 日期：2026-12-02
> 负责人：Mira Maintainers
> 所属工作项：M30-05
> 依据：[DEC-156](DEC-156-m30-implementation-freeze.md)、[DEC-185](DEC-185-advisory-preference-recall.md)、[DEC-197](DEC-197-prepared-preference-evidence.md)、[DEC-204](DEC-204-first-person-preference-change.md)

## 决策

宿主可把对当前输入的结构化偏好解释交给 `prepare_interpreted_preference`。这个入口处理内置
解析器返回空结果的输入。解释使用回答风格或交流语言两类字段，并给出新值和可选旧值的 UTF-8
字节区间。旧值区间表示纠正。两个区间必须独立，且各自包含一个可用的字面值。

协调层核对已接纳的完整原文、ingress、主体及当前工作，再从原文读取值。记忆服务验证现行
User 范围授权。纠正还核对当前记录的完整旧值并锁定目标版本。准备结果仍受 DEC-197 首次
提交和审批边界保护。首次准备冻结提案和旧值摘要，输入相同的重试沿用该结果。解释的证据
进入对话对象的偏好提案，供 Mira 自主参考。

区间校验说明解释引用了哪些字面值。解释方负责判断发言者、语境及是否确实表达偏好，
审查方按原输入和目标版本判断是否采纳。后续用真实宿主与模型验收释义质量、歧义和引用误判。

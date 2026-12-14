# DEC-203：按偏好值中的短语定位纠正证据

> 状态：Accepted
> 日期：2026-12-02
> 负责人：Mira Maintainers
> 所属工作项：M30-05
> 依据：[DEC-195](DEC-195-autonomous-memory-and-data-erasure.md)、[DEC-197](DEC-197-prepared-preference-evidence.md)、[DEC-201](DEC-201-quoted-preference-reference.md)、[DEC-147](DEC-147-lexical-segmentation-and-query-composition.md)

## 决策

显式表达 `纠正提到的偏好「简洁友好」：详细` 或
`correct the preference mentioning "short friendly": detailed` 按已应用偏好**值**中的连续
词元序列定位证据。匹配复用词法索引分词。英文以完整词为单位，汉字按字符顺序匹配。引文至少
包含一个词元。原话引用仍按 DEC-201 的完整输入字节匹配。

协调层复用同一工作和环境世代最近八条已接纳输入的窗口，提供核对过的来源 ID。记忆服务只
检查当前所有者的已应用偏好提案，并核对提案正文和来源摘要、有效期及现行授权。普通发言、
待审提案和已经失效的提案正文无法提供短语证据。零命中返回 `NotFound`，多来源命中返回
`VersionConflict`。宿主可附 `reply_to` 将匹配限于窗口中的一条来源。

唯一命中仍须绑定该来源的已应用记录版本，后续沿现有提案和审批流程。匹配扫描最多八条记录，
复用既有提案正文和临时来源窗口。窗口继续只保存 ID 和摘要。通用释义、跨工作引用及其他
记忆类别由 M30-05 后续验收跟踪。

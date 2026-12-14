# DEC-277 共同导师推断

> 状态：Accepted
> 日期：2026-12-11
> 负责人：Mira Maintainers
> 冻结里程碑：M30
> 依据：[DEC-273](DEC-273-cli-social-relationship-memory.md)、[DEC-275](DEC-275-social-relationship-neighbor-recall.md)

Mira 可通过 `recall_shared_mentors` 查询两名学员。CLI 从各自的导师关系中读取最近报告，按导师的稳定对象标识匹配。每个有向对象对以最新报告为准。共同导师需要两条仍被报告为持续的关系。未找到匹配时返回证据不足。

每位共同导师的两条报告作为一个候选进入 Gateway，模型收到原文与未经证实状态。使用回执引用两条报告的实际版本。推断结果只在当轮使用。查询与现有关系工具共享每轮一次的额度，每位学员最多读取 32 条最新报告，每轮最多提供两组证据。

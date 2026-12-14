# DEC-243 使用模型解释对话承诺

> 状态：Accepted
> 日期：2026-12-07
> 负责人：Mira Maintainers
> 所属工作项：M30-38
> 依据：[DEC-241](DEC-241-consume-conversation-commitments-from-settlements.md)、[DEC-242](DEC-242-discover-conversation-commitment-sources.md)

宿主可为承诺消费者配置专用模型和 Provider 工厂。会话及原任务授权通过后，一次独立模型请求
只提取完整终答里的承诺和时间。请求使用严格 JSON 输出契约，关闭工具与远端留存选项。目标库
继续负责原文证据、身份和创建权限。宿主授权须覆盖目标模型接收终答。

第一版支持一次性期限及固定间隔计划。模型提出逐字摘录，并使用带秒的 UTC 时间或相对原终答
的秒数。C++ 校验摘录和时间，在原终答时间上确定相对期限。缺少明确承诺或可解释时间时返回空
分类。拒绝结构或证据不成立的模型结果，保留待处理页供重试。带时区规则的日历计划沿现有宿主
分类器接口接入。

离线验收使用脚本 Provider 走正常 Gateway 和持久来源消费者，验证写入两类目标、原文定位及
失败重试。生产 Provider 的真实语料验收归 M30-38。

[DEC-245](DEC-245-interpret-local-calendar-commitments.md) 扩展了提供宿主时区快照时的分类契约。

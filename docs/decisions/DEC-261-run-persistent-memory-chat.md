# DEC-261 使用命令行宿主验证持久对话记忆

> 状态：Accepted
> 日期：2026-12-08
> 负责人：Mira Maintainers
> 所属工作项：M30-38、M30-04、M30-07
> 依据：[DEC-043](DEC-043-architecture-policy-and-baseline.md)、[DEC-185](DEC-185-advisory-preference-recall.md)

命令行宿主通过现有协调器、ConversationLoop、ModelGateway 和持久记忆存储运行对话。
为使普通请求能由真实模型处理，`examples` 可依赖 `net_transport` 的公共适配器头。
Socket 传输和 Mbed TLS 由宿主装配，Core 继续通过模型与传输接口调用。

回答语言和风格偏好常与任务用词无关。允许宿主在 Preference 专用组的首查中，按任务已获准
的当前 User scope 读取有界的活跃偏好。该组沿用 DEC-185 的归属标注和 Gateway 准入。其他组
以及未启用此配置的宿主沿用原召回路径。Episode 保留在来源 Session。

验收覆盖独立进程重启、真实模型请求和使用回执。见
[命令行宿主首验](../plans/m30-memory-acceptance.md#2026-12-08-命令行宿主与真实模型首验)。

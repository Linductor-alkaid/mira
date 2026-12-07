# DEC-242 从结算日志发现承诺来源会话

> 状态：Accepted
> 日期：2026-12-07
> 负责人：Mira Maintainers
> 所属工作项：M30-38
> 依据：[DEC-241](DEC-241-consume-conversation-commitments-from-settlements.md)、[DEC-240](DEC-240-discover-world-fact-source-sessions.md)

可信宿主可按事件类型分页读取来源 Runtime 和会话 ID。事件库从已载入的事件重建来源索引，旧的
`ConversationSettled` 也可发现。索引按事件类型及 Runtime、会话去重，只返回身份和分页位置。

承诺周期推进器可按目标归属和可选 Runtime 过滤轮询结算来源，再用现有会话和任务授权读取终答。
它为每个发现的来源推进至多一页，单个来源失败时仍尝试本批的其余来源。轮询到末尾后从头开始，
以发现新增来源和重试暂时失败的来源。每会话仍沿用 DEC-241 的持久游标和承诺身份。

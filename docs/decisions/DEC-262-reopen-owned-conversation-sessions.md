# DEC-262 重开已授权的对话会话

> 状态：Accepted
> 日期：2026-12-08
> 负责人：Mira Maintainers
> 所属工作项：M30-38、M30-04、M30-07
> 依据：[DEC-106](DEC-106-interaction-durable-recovery.md)、[DEC-122](DEC-122-durable-conversation-index.md)、[DEC-261](DEC-261-run-persistent-memory-chat.md)

宿主从自己的会话归属记录读取稳定 Session ID，并以当前环境和主体在新 Runtime 中打开会话。
宿主可为普通 `NewTask` 输入选择已打开的会话。协调层校验 Runtime 中的会话状态、租户、用户、
宿主身份及身份版本，再创建新 Task。历史 Task 继续以只读投影供查询。未选择会话的输入沿原有创建路径。

命令行宿主按租户和用户保存当前 Session ID，默认使用同一会话，`--new-session` 切换到新会话。
每次结算后推进持久会话索引。发起下一次模型请求前，从精确 Session scope 读取有界最近片段，
用原生用户与助手角色供给 Gateway。终态诊断仍留在来源索引。Gateway 与长期记忆候选一同执行
预算准入。宿主关闭时排空协调层、记忆服务和索引，再关闭 Executor。

验收见 [命令行会话重启联验](../plans/m30-memory-acceptance.md#2026-12-08-同一会话重启续聊)。

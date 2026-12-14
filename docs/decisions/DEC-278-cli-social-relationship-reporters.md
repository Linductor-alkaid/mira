# DEC-278 CLI 关系报告来源与分歧

> 状态：Accepted
> 日期：2026-12-11
> 负责人：Mira Maintainers
> 冻结里程碑：M30
> 依据：[DEC-273](DEC-273-cli-social-relationship-memory.md)、[DEC-275](DEC-275-social-relationship-neighbor-recall.md)、[DEC-277](DEC-277-cli-shared-mentor-evidence.md)

本地私有目录的操作者用 `MIRA_MEMORY_SPEAKER` 指定本次会话的发言来源。CLI 按来源绑定发言证据、
偏好对象和关系中的当前发言者。来源指定由本地操作者负责，适用于同一主体内的联验和本地交互。
默认来源 `local` 兼容以往的单发言者记录。来源标识与正文中的姓名别名各自沿用已有绑定机制。

CLI 将来源标识保存在关系记录的 `reported-by:` 标签中。当前关系查询可选择按有向对象对和来源
各取最新一条，让同一来源能更新自己的报告，并保留其他来源的观点。历史记录仍可核对原发言。
不同来源报告持续和结束时，CLI 把冲突报告作为同一上下文候选，并保留每条记录的版本使用回执。
候选保持未经证实。共同导师推断要求参与推断的两段关系都有持续报告，且没有相反的最新报告。

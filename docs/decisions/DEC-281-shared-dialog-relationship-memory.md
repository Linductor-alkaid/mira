# DEC-281 普通对话关系记忆的宿主接口

> 状态：Accepted
> 日期：2026-12-11
> 负责人：Mira Maintainers
> 冻结里程碑：M30
> 依据：[DEC-273](DEC-273-cli-social-relationship-memory.md)、[DEC-274](DEC-274-on-demand-social-memory-in-cli.md)、[DEC-279](DEC-279-cli-social-relationship-effective-dates.md)、[DEC-280](DEC-280-external-dialog-speaker-evidence.md)

CLI 和其他对话宿主通过 `Mira::state_store` 共用关系工具及结算逻辑。宿主绑定授权的图、入口发言者、
Mira 的对象账号、来源标签和时间偏移。写入工具暂存模型选中的报告。轮次成功后，宿主以当前记忆
Session 提交该选择和发言归因回执。接口核对目录归因、源事件摘要和引文，存储版本化的
`Inferred / Unverified` 关系报告。CLI 沿用已经持久化的图和消息归因环境。

召回工具收到模型选择的对象对、谓词和可选日期后才查图。返回的 `ModelContextSnapshot` 将低优先级
材料和对应记录版本交给 Gateway。模型决定是否查询和怎样使用报告。邻接和共同导师工具也供宿主
注册，CLI 继续使用这两个工具。

Mirage 隔离 Linux 服务在已接纳的同用户 IPC 普通聊天中试接写入和对象对召回。服务复用当前 Kairo
对话任务，最多执行一批关系工具和一次模型续答。宿主以 UTC 解释精确日期。正式产品合并和验收按
[M30-36](../plans/m30-long-term-memory-integration.md#51-待完成实施项) 跟踪。

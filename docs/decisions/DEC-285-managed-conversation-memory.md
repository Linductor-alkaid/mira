# DEC-285 受管轮次接入记忆生命周期

> 状态：Accepted
> 日期：2026-12-14
> 负责人：Mira Maintainers
> 工作项：M37-08、MNT-202612-CONS-05
> 依据：[DEC-284](DEC-284-managed-conversation-owns-commitment-dispatch.md)、[DEC-209](DEC-209-authorized-memory-use-recording.md)

受管入站轮次复用 Coordinator 已配置的 MemoryAgentService。Mira 在输入交付后接收 Recall 作业结果，
通过 Gateway 的有权上下文读取记忆，按工作身份登记实际使用，再由既有结算自动提交 Record 作业。
等待全部作业结果的路径位于非 worker 调用方，存储操作仍由 kairo 管理。写回失败通过轮次回执独立报告，
已确认发送的消息按原发送日志查询。待写回的证据仍由现有结算记忆恢复消费。

这一阶段复用既有记忆绑定和作用域。默认 CLI 的历史索引、社交工具、承诺记录和文件核验继续按
M37-08 分阶段接入。

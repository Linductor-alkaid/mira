# DEC-265 重置宿主对话的记忆会话

> 状态：Accepted
> 日期：2026-12-09
> 负责人：Mira Maintainers
> 工作项：M30-05、M30-09、M30-38
> 依据：[DEC-156](DEC-156-m30-implementation-freeze.md)、[DEC-264](DEC-264-admit-host-conversation-settlements.md)

Mirage 的 `session.delete` 关闭普通会话，也可清空仍需保留产品标识的主会话。使用现有 Memory
Agent 精确 Session 擦除与重放屏障。普通会话终止原记忆范围。主会话擦除完成后，将新记忆 Session
写入产品会话的持久事件分区，后续新轮次使用新 Session。原范围继续拒绝旧结算，重启后从事件恢复
映射。这次交付覆盖宿主 Session Episode 的世代切换。User 及其他范围的同范围再接纳仍由 M30-09 追踪。

独立对话宿主可直接调用 `MemoryAgentService::forget_scope`。首次擦除仍要求当前受信工作绑定、
主体和精确范围。已登记操作按原标识续办。删除完成回执只在产品历史持久更新及 Episode 擦除均完成后
返回。结算写入期间保留当前轮次占用，避免删除与被接纳的结算并行。原始事件日志按其保留策略管理。

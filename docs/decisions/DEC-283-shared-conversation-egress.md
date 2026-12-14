# DEC-283 对话回复与到期承诺共用外发

> 状态：Accepted
> 日期：2026-12-11
> 负责人：Mira Maintainers
> 冻结里程碑：M37
> 依据：[DEC-202](DEC-202-outward-and-task-conversations.md)、[DEC-282](DEC-282-managed-text-message-delivery.md)

对话收件与到期承诺各自触发执行，发送共用 `ManagedConversation` 的渠道授权、持久发送栅栏和回执。
到期承诺沿现有 kairo 轮询器唤醒，绑定已接纳的任务与稳定操作 ID，完成评估后才能外发。发送时按
当前授权复核目的地，同一操作绑定首次选定的渠道与地址，重投仅查询记录。保留承诺的 `CommitmentDelivered` 事件供原有履约投影消费。

终端参考宿主在受管模式启动后同时运行收件和到期检查。兼容入口 `receive` 仍等待本轮结果。
异步收件和可恢复的待办队列仍按 M37-08 跟踪，自主提出新工作按 M33 和 M37-05 跟踪。

# DEC-213：从持久结算回执重新绑定 Record

> 状态：Accepted
> 日期：2026-12-03
> 负责人：Mira Maintainers
> 所属工作项：M30-38
> 依据：[DEC-156](DEC-156-m30-implementation-freeze.md)、[DEC-211](DEC-211-settled-memory-record-continuation.md)、[DEC-212](DEC-212-durable-record-snapshot-start.md)

## 决策

宿主启用交互恢复存储和持久 Record，且协调层与记忆服务共享同一事件库时，可以恢复已知
结算工作的自动 Session Record。输入投递已经对账、Runtime 在原世代完成或失败后，
协调层把身份版本、原任务世代和会话事件上界与原主体、Task、Session 及工作资产引用
一并写入 `InputTaskSettled`。上界来自同一事件库中已确认持久的结算事件。台账确认后
才提交首批 Record，故提交前退出也能通过结算回执恢复。

重开后，宿主携带当前授权及原工作上下文调用同一个 `continue_settled_memory`。
协调层从有界台账查证身份、会话、任务世代及恢复期限，校验原有工作和来源资产，并通过
记忆服务已有擦除屏障建立仅用于 Record 的退役绑定。原 Runtime 工作保持终态。
绑定后的作业沿用 Executor 及既有页回执，并限定在结算回执的上界以内。
已处理到上界时返回空批次；成功回执不会导致重开时重新写入原记录。

已有结算记录可继续读取，具备上述持久证据的结算才可重开恢复。采用输入台账内的可选
字段，使结算与恢复证据共用一次确认。自动发现和调度待续工作、六类统一触发另行验收。

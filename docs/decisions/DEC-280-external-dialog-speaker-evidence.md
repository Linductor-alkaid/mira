# DEC-280 外部普通对话发言归因

> 状态：Accepted
> 日期：2026-12-11
> 负责人：Mira Maintainers
> 冻结里程碑：M30
> 依据：[DEC-159](DEC-159-evidenced-social-attribute-recording.md)、[DEC-161](DEC-161-social-relationship-reference-evidence.md)

受信宿主在已接纳的对话轮次中，用入口绑定的账号、消息标识和当前记忆会话登记发言证据。
SQLite Social Directory 提供 `index_received_message`，将原文先持久写入事件库，再用回执归因。
现有能提供 Mira 原生消息事件的宿主继续使用 `index_message`。普通消息归因由消息接纳触发，
聊天历史中的姓名只作为模型理解正文的材料。Mira 决定是否从已归因的消息提取和保留社交主张。

Mirage 的同用户 Unix socket 普通对话在现有 Kairo driver 内、请求模型前登记发言。归因回执随当前
轮次交给结算，画像写入使用同一来源事件。共享本地账号的多个会话使用同一发言者对象。独立账号
需要由各入口提供自己的受信绑定。宿主的产品历史与 Mira 的归因事件各自按现有保留策略管理。

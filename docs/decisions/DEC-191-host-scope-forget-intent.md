# DEC-191：整范围遗忘的交互意图与联合回执

> 状态：Accepted
> 日期：2026-11-30
> 负责人：Mira Maintainers
> 冻结里程碑：M30
> 依据：[DEC-156](DEC-156-m30-implementation-freeze.md)、[DEC-184](DEC-184-evidenced-preference-input-intents.md)、[DEC-190](DEC-190-durable-scope-erasure-receipts.md)

## 决策

启动边界已由 [DEC-195](DEC-195-autonomous-memory-and-data-erasure.md) 更新。下文保留原
输入路径的历史设计，整范围擦除的派生所有者、回执与旧操作续办继续适用。

整范围遗忘从当前已接纳的明确原文准备。命令选择本主体的 User 范围，或当前会话的
Session 范围。协调层冻结操作 ID、输入 ID 和范围类型，提交须匹配准备结果。首次提交
复核当前绑定、范围和 `mira.memory.manage` 后停用依赖该范围的工作，在控制分区持久登记
操作身份。登记得到持久确认后开始派生和存储擦除。

Memory Agent 清理已接入的摘要工件、偏好提案正文和 Session 会话索引，SQLite 沿
DEC-190 提交精确范围擦除。双方结算后，控制分区追加范围级完成回执及原 SQLite 计数。
尚未确认的步骤可用原请求续办，保留原范围屏障。重开后重建已登记的范围屏障和派生清理，
SQLite 续办须经宿主提交并复核同一主体的当前范围授权。Session 续办提供原 Session ID。
已完成的重试直接返回协调回执。

回执区分 SQLite 状态及本地派生参与者。控制分区保存请求指纹、范围摘要、状态及计数，
原始输入和会话事件的保留由事件所有者管理。被阻断范围的新世代由 M30-09 接入。

# DEC-189：由显式用户输入确认偏好记录的重要性

> 状态：Accepted
> 日期：2026-11-30
> 负责人：Mira Maintainers
> 冻结里程碑：M30
> 依据：[DEC-156](DEC-156-m30-implementation-freeze.md)、[DEC-184](DEC-184-evidenced-preference-input-intents.md)、[DEC-185](DEC-185-advisory-preference-recall.md)、[DEC-188](DEC-188-verified-world-memory-importance.md)

## 决策

沿用已送达原文的显式记忆意图入口。`标记偏好重要性 key=0.8` 和
`mark preference importance key=0.8` 要求给出单个偏好键及 `[0,1]` 内的 JSON 数值。
协调层按当前主体的 User 范围定位唯一存活偏好，并在当前输入帧冻结记录 ID、版本和数值。
重复准备返回同一目标，提交须与已准备的请求完全一致。换入新消息、任务关闭或主体失去
权限时原输入帧失效。

提交使用 `mira.memory.manage`，Memory Agent 持有既有生命周期与提交锁，并在事务
结算前重查当前授权、取消和截止时间。SQLite 复核精确范围、偏好类型、记录版本和擦除
屏障。同一来源和数值的持久投影可幂等重投，评估冲突沿 DEC-188 返回。

SQLite schema 1.13 为用户输入来源使用带标签的 `ControlIngressId` 编码，已有世界事实
的 `EventId` 保留原编码。`memory_value` 将两种来源作为不同的类型返回。与记录一并清除
的是投影及其来源引用，原输入依既有宿主生命周期管理。偏好召回仍呈现供 Mira 权衡的
参考数据，确认值供记忆价值策略消费。

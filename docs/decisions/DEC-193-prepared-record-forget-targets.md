# DEC-193：冻结单条遗忘的目标与版本

> 状态：Superseded，由 [DEC-195](DEC-195-autonomous-memory-and-data-erasure.md) 取代
> 日期：2026-12-01
> 负责人：Mira Maintainers
> 冻结里程碑：M30
> 依据：[DEC-156](DEC-156-m30-implementation-freeze.md)、[DEC-182](DEC-182-host-record-forget-intent.md)、[DEC-183](DEC-183-exact-memory-intent-target.md)、[DEC-184](DEC-184-evidenced-preference-input-intents.md)

## 决策

Memory Agent 在当前工作中保存已接纳输入首次成功准备的单条遗忘请求。请求冻结输入、
操作 ID、范围、记录 ID 和版本。重复准备先复核当前归属和授权，再返回该请求。新输入
替换准备状态。首次提交经协调层声明输入来源时，必须匹配冻结请求，存储继续核对版本。
已登记的操作沿原指纹续办。宿主直接提交的无输入来源请求、以及直接管理 Memory Agent
工作绑定的宿主接口，继续沿用结构化遗忘契约。

`忘掉当前会话事件` 和 `forget session episode` 接受一个精确主张键，选择当前 Session 的
`Episode` 记录。键采用现有主张规范化，支持中文和空格。多个当前记录命中时由宿主澄清。
该入口擦除单条记忆记录并清理关联派生工件。原始会话事件与发言索引沿各自来源契约保留。

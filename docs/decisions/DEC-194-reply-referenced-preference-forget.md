# DEC-194：通过回复引用遗忘已写入的偏好

> 状态：Superseded，由 [DEC-195](DEC-195-autonomous-memory-and-data-erasure.md) 取代
> 日期：2026-12-01
> 负责人：Mira Maintainers
> 冻结里程碑：M30
> 依据：[DEC-156](DEC-156-m30-implementation-freeze.md)、[DEC-184](DEC-184-evidenced-preference-input-intents.md)、[DEC-193](DEC-193-prepared-record-forget-targets.md)

## 决策

`忘掉这条偏好` 和 `forget this preference` 使用宿主 `InputEnvelope::reply_to` 提供的
显式引用。协调层接纳回复时从输入账本固定被引用输入的 ingress ID，并核验同租户、
同主体及已确认投递。只读准备继续核验当前回复的 ingress ID、已接纳文本和工作归属。

偏好提案登记可携带其明确输入的来源摘要。Memory Agent 按被引用 ingress 派生的提案
ID、来源摘要和当前 User 授权查找已应用回执。只使用回执中原来的记录 ID 和版本，提交
沿 DEC-193 再核验请求和存储版本。待批准、拒绝、无变动、已擦除及缺少来源摘要的提案
均不能产生引用目标。缺少可解析引用时由宿主澄清，旧提案仍可使用现有主张键路径。

旧登记事件允许省略来源摘要。新登记在既有事件上保存可选摘要，重放校验字段格式及
重复事件的一致性。引用解析仅消费已应用回执的元数据，原消息与提案正文由各自的保留
契约管理。自由文本指代与其他类别由 M30-05 继续跟踪。

# DEC-222：持久化技能提示的来源证据

> 状态：Accepted
> 日期：2026-12-04
> 负责人：Mira Maintainers
> 所属工作项：M30-38
> 依据：[DEC-138](DEC-138-evidenced-skill-hints.md)、[DEC-163](DEC-163-skill-hint-candidate-report.md)

## 决策

宿主可启用 `WorkflowRuntimeConfig::durable_skill_hint_sources`。已安装适用技能提示学习绑定的
WorkflowRuntime 在技能工具处理器完成成功子 run 的结果构造时，提交进程崩溃级
`mira.memory-agent.skill-hint-source.v1`。事件绑定载体任务、原 `WorkflowRunSettled`、技能发布
摘要和学习范围摘要。事件仅含标识与摘要，来源限于完成实际执行的成功技能调用。
事件提交失败记入既有诊断，已完成的技能操作保留自己的执行结果。未启用的宿主沿用进程内
证据。

工作流发布等会话级事件使用空任务字段。FileEventStore 拒绝显式空的 Task ID，原写法会使
会话级发布事件在持久宿主中丢失。

宿主可从经授权的原任务事件流取得证据位置，通过 `record_settled_skill_hint_candidate`
提交提示。宿主显式传入原事件库，新进程可保留自己的活跃事件库。续写核对精确来源及先前的
成功结算，复核当前技能发布与目标绑定，
沿用原提示的记录 ID、变更 ID 和结算溯源。生产宿主在同一授权边界维护来源可见性、撤权及
擦除，并重开原目标存储。提示仍经相同的内容和证据准入。宿主不用重放技能调用即可恢复写入。

本增量以原来源事件位置为输入。默认发现、分页调度、候选文本生产以及六类事件分派由
M30-38 后续接通。

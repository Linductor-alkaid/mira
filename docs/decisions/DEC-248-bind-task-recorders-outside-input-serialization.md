# DEC-248 将任务记录器绑定移出输入串行区

> 状态：Accepted
> 日期：2026-12-08
> 负责人：Mira Maintainers
> 所属工作项：M30-37
> 依据：[DEC-154](DEC-154-durable-before-live-task-admission.md)、[DEC-155](DEC-155-durable-before-live-task-completion.md)、[DEC-247](DEC-247-dispatch-due-commitments-from-memory-host.md)

Record 恢复与用户输入都使用协调器的输入串行锁。到期派发取得身份后还需绑定准入和完成
记录器，开始执行前也需复核当前授权。记录器绑定只读取生命周期、配置和持久事件库引用。
将绑定移到独立的短临界区，与事件库和 Runtime ID 的配置使用同一把锁。绑定沿用当前凭据、
截止时间和生命周期检查。Runtime 持有记录器并负责持久写入和命令结算。

派发可在 Record 恢复和用户输入持有串行锁时完成绑定。既有的已准备派发仍通过只读准入回执
对账。缺少回执的历史派发继续保留待对账状态，以免再次提交可能已经执行的任务。

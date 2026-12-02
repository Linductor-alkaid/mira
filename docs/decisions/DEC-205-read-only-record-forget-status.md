# DEC-205：单条擦除的只读结算查询

> 状态：Accepted
> 日期：2026-12-02
> 负责人：Mira Maintainers
> 所属工作项：M30-05
> 依据：[DEC-182](DEC-182-host-record-forget-intent.md)、[DEC-192](DEC-192-read-only-scope-forget-status.md)、[DEC-195](DEC-195-autonomous-memory-and-data-erasure.md)

## 决策

宿主用原 `MemoryForgetRequest` 和当前授权查询单条擦除。查询沿用提交时的操作 ID、主体
身份版本、精确范围、记录 ID、期望版本和原来源摘要。Session 查询使用原 Session ID。
未知操作和请求身份不匹配得到相同的权限错误。原工作退出后仍可查询。

状态由既有控制日志投影给出。进程内已登记但准备确认未到达为 `Unconfirmed`，已确认
准备但联合结算未确认时为 `Pending`，已确认联合擦除为 `Complete`。控制日志确认目标在
擦除前已发生变化时为 `TargetChanged`，变更后的记录保留。

查询只读取控制投影，遇到生命周期、协调或结算锁占用即返回可重试的 `Unavailable`。
重开使用原有日志和摘要恢复控制状态。原提交入口负责 SQLite 和工件的续办及擦除计数。
单条控制日志的现有格式仅保存联合状态和冲突标志。

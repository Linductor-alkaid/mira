# DEC-209：在当前工作授权下转交记忆使用回执

> 状态：Accepted
> 日期：2026-12-02
> 负责人：Mira Maintainers
> 所属工作项：M30-06
> 依据：[DEC-156](DEC-156-m30-implementation-freeze.md)、[DEC-186](DEC-186-admitted-memory-use-receipts.md)、[DEC-187](DEC-187-durable-memory-usage.md)

## 决策

Gateway 发出的使用回执带原 Session 和任务世代。交互宿主在模型调用返回后，把原回执、
当前认证主体和同一工作上下文交给 `record_admitted_memory_use`。协调层核对工作归属、
当时的 Session 和任务世代，以及当前交互授权。记忆服务复核每个引用的精确范围和擦除屏障，
范围有冲突时拒绝整张回执。

SQLite 在原有版本复核、事务和去重规则上增加授权探针。开始写入前和提交事务前检查授权、
取消与期限。途中失效时事务回滚。恢复有效授权后，可用同一已接纳工作和原回执复投。
任务接管、换世代或退出后，此入口拒绝原工作的回执。原始存储入口继续由可信存储所有者使用。

工作受既有 Executor 和存储 worker 管理。Gateway 的有界回调负责交接，宿主在回调外调用
写入入口。此次新增工作校验和事务边界，沿用原计数、去重数据和擦除路径。

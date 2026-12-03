# DEC-217：结算记忆恢复遇到前台协调时让出 Executor

> 状态：Accepted
> 日期：2026-12-03
> 负责人：Mira Maintainers
> 所属工作项：M30-38
> 依据：[DEC-215](DEC-215-host-settled-memory-recovery-advance.md)、[DEC-216](DEC-216-periodic-settled-memory-recovery.md)

## 决策

前台输入在持有协调层提交锁时可以等待 Executor 完成上下文准备。结算记忆恢复每轮只尝试
取得一次该锁。竞争时返回可重试的 `Unavailable`，保留本轮开始时的游标、在途作业和待收取
结果，让宿主在下一周期推进。同一个 Executor 只有一个 worker 时，恢复也会释放 worker 供
前台使用。

一轮内的授权检查、已就绪结果收取、退役绑定回收、限量发现和提交复用同一把锁。作业自身
由记忆服务执行，已就绪的结果才可收取。宿主观察回调在协调锁释放后执行。现有独立发现和
单任务续跑入口继续遵循各自的锁和授权契约。

单 worker 回归由独立 Executor 代表前台调用方，在路由回调持锁时并发运行恢复任务，
验证恢复返回、前台上下文准备和之后的扫描都能完成。

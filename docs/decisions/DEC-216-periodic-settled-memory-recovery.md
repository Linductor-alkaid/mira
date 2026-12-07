# DEC-216：宿主周期推进结算记忆恢复

> 状态：Accepted
> 日期：2026-12-03
> 负责人：Mira Maintainers
> 所属工作项：M30-38
> 依据：[DEC-215](DEC-215-host-settled-memory-recovery-advance.md)

## 决策

宿主可在已有 Executor 上启动一个按稳定主体绑定的 `SettledMemoryRecoveryPoller`。
Kairo 周期回调每次取得宿主当前认证的主体，再调用既有 `advance`。授权暂不可用时
留到后续周期，同一推进器的重叠回调跳过并计数。一次回调分页推进，记录本轮提交、已结束
批次和失败，宿主可订阅经授权取得的原报告。Kairo 定时派发的失败计数单独可查。
进程内待登记结算的分页见 [DEC-220](DEC-220-project-runtime-memory-settlement-during-recovery.md)。

当前授权的提供器与报告回调由宿主实现，需在有界时间内返回并遵循合作式取消。关闭时
先封闭新的回调并取消周期句柄，再等待已进入业务路径的回调退出。超时后宿主保留依赖
并重试关闭。已接纳的 Record 由原记忆服务按既有期限、取消和关闭顺序管理。
周期状态保留已提交和已收取的结果。因正常关闭而中断的扫描或接纳属于生命周期事件，
已接纳 Record 的失败仍有各自的诊断。

需要与现有事件循环共用周期的宿主可直接调用 DEC-215 的单次入口。独立周期选用 Kairo
的周期能力，复用同一推进状态与持久回执。

[DEC-225](DEC-225-periodic-skill-hint-recovery.md) 将计时、排空和派发诊断收口为技能提示与
结算 Record 共用的生命周期。各推进器继续持有自己的授权、分页状态和结果。

Linux 离线宿主的[进程强制终止验证](../plans/m30-memory-acceptance.md#history-settled-memory-process-crash)
覆盖页回执前后及擦除后的重启。实际产品宿主和六类统一事件触发仍由 M30-38 验收。

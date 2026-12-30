# B05：记忆收敛与联合验收

> 状态：In Progress · 负责人：Mira Maintainers · 更新日期：2026-12-21
>
> 所属：[实施总计划](mira-implementation-plan.md) · 前置：B03、B04、[M48](m48-agent-architecture.md) · 不单独发布

## 范围与依据

在 Mira 的 `open + receive` 上完成[记忆连续性](../design/memory-continuity.md)和[记忆收敛](../design/memory-convergence.md)。沿用 [DEC-331](../decisions/DEC-331-memory-consolidation-lifecycle.md) 的窗口、[DEC-335](../decisions/DEC-335-remove-interaction-memory-path.md) 的单一运行所有者以及 [DEC-327](../decisions/DEC-327-external-publication-tool.md) 的交付证据。不新增宿主入口、后台调度器、旧数据兼容路线或独立记忆库。环境图执行属 B06，真实渠道及 Mirage 属 B08。

## 工作项和验证矩阵

| 编号 | 状态 | 结果与验收 |
| --- | --- | --- |
| B05-01a | Completed | 正常和迟到的确定交付共用一个必记事项；核对实际路由、正文依据、未明、明确未发、写成未记进度后重开，不重发、不重记（S02/S04 部分） |
| B05-01b | Planned | 普通选记分项固定，已写一项或缺证时重开只续未完成事项，独立于输入去重和页进度（S04） |
| B05-02 | Planned | 六类记忆按各自来源写入；部署者不另存 User 偏好，目标不复制可变状态（S02/S07） |
| B05-03 | Planned | 一次实际入模保留多条来信的相关召回，统一目标、人格、社会对象与前文（S02/S07） |
| B05-04 | Planned | 时态事实不回退；合格检索按请求与版本续期，到期未扫不可读（S07） |
| B05-05 | Planned | 周期遗忘与同源副本清理，独立提醒保留，重开不复活（S07/S08） |
| B05-06 | Planned | 完整性不依赖评分，按文件字节触顶、低分优先清至 70% 并复测（S09） |
| B05-07 | Planned | 正式服务重跑五个场景，对照所有来源和残余路径，补齐证据 |

**退出条件**：[S02、S04、S07、S08、S09](../design/implementation-sequence.md) 全部从唯一入口通过受控联合验收。组件测试不折算场景完成数。记忆智能体直接写社会断言的条件、整理与业务等待的解耦方式、统一字节预算的具体文件范围待维护者确认，不由首项代决。

## 实施与验证记录

2026-12-21：启动 B05-01a。主要风险是将未决误作未发、将补记失败误作发送失败，以及让交付证据随最后来信改变。使用受控渠道和隔离目录注入中断，不触达真实渠道。

### B05-01a · 交付经历

- [正式入口](../../tests/m48/m47_managed_tasks_test.cpp#L474)：Alice 来信，工具明确发给 Bob。关闭前已见记忆完成标记，两条路线分别只见自己的内容。保留 SQLite 写入、将日志截断至 `ToolExecuted` 后重开，确认发送共 1 次、查证 0 次、推理共 2 次，记忆仍是版本 1，引用的原件含 Bob 的完整路由及正文。
- [逐笔核对](../../tests/m48/m46_outward_inbox_test.cpp#L145)：直接送达、直接未发、同正文两次即时查明、未明和交接后中断共 6 笔。先有 4 项，后两项分别查明才补齐。核对每项的准备事件、结果事件、记忆时间、原件和状态；正常轮没有请求记忆模型。另验[约定交付迟到](../../tests/m48/m47_managed_tasks_test.cpp#L237)只查原操作。
- [写入中断](../../tests/m48/m46_outward_inbox_test.cpp#L327)：查明时关闭记忆库，未写成功不结清；恢复写入后再次模拟完成标记丢失，重开只补标记。召回摘要未带正文；已结清经历标记遗忘后不复活。
- 首次回归暴露原断言只统计迟到回执，改为逐笔对照。另核实角色检查点仍包含工具参数，不能由交付事件脱敏推出整个日志无正文。B05-05 要覆盖这份副本。
- 截取已关闭日志的前缀不等于物理断电试验。未覆盖真实渠道、跨输入去重期补记、普通选记及同源清理。本项只补 S02/S04 的部分证据，五场景联合验收仍为 **0/5**。

复验环境：2026-12-21，基线 `996fb3b` 加本项变更，Linux x86_64、GCC 13.3、CMake 3.28.3、Debug，使用模拟环境与受控模型、渠道，真实文件事件库和 SQLite。命令：

```sh
pattern='consolidat|skill_hint|m46|m47|m48|conversation_loop'
cmake --build build/debug -j 8 --target $(ctest --test-dir build/debug -N | grep -E "$pattern" | awk '{print $NF}')
ctest --test-dir build/debug -j 4 -R "$pattern" --output-on-failure
python3 tools/check_architecture.py
python3 tools/check_docs.py .
git diff --check
```

结果：目标全部重建通过，相关回归 **17/17** 通过（19.48 秒）；架构检查无新增违规，文档链接、代码围栏和差异空白检查通过。未跑全量测试。

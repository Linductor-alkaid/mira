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
| B05-01b | Completed | 普通选记按分项固定，重开及同来源再整理时按写入凭据补缺，不依赖输入重投或页进度（S04 部分） |
| B05-02a | Completed | 按 [DEC-304](../decisions/DEC-304-memory-convergence.md) 撤 Mira 的 User 专属偏好写入、审批和注入，保留认证与社会证据（S07 部分） |
| B05-02b | Planned | 核对并接通六类记忆各自的来源，目标不复制可变状态（S02/S07） |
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

### B05-01b · 普通选记中断后按分项续写

2026-12-21，基线 `6a86d56` 加本项变更，Linux x86_64、GCC 13.3、CMake 3.28.3、Debug。受控模型、隔离目录、真实文件事件库、工件库和 SQLite。

- [持久 Record](../../src/context/memory_agent_jobs.cpp#L865) 按 [DEC-331 §24](../decisions/DEC-331-memory-consolidation-lifecycle.md) 在首次写入前固定分项。[续写](../../src/context/memory_agent_selection.cpp#L140)通过原 SQLite 变更凭据跳过已写项，不用页进度推断是否写成。无变更的重复项不另造写入凭据，同批未结时可再次按原策略判重。
- [正式入口](../../tests/m48/m47_managed_tasks_test.cpp#L543)：模型一次选出两项，SQLite 触发器拒绝第二项。确认第一项及凭据已写、跨范围查询被拒，登记日志不含选记正文。去掉触发器、关闭时间扫描且不投新输入，连续两次重开。两项均为版本 1，首项身份和时间未变，第二项保留原评分和来源，模型调用未增加。
- [多来源整理](../../tests/m48/m48_memory_multi_source_recording_test.cpp#L126)：首项写成后截断，重建日志时暂缺任务来源。双来源项不可见，独立的第三项照常写入。分别验证角色游标已前进后重开、运行中再次整理；恢复任务来源后补齐双引用，不重新选记。禁存标记未进工件，正常结清后工件不可读。

```sh
pattern='consolidat|skill_hint|m46|m47|m48|conversation_loop|memory_agent|recording_batch|write_evolution|sqlite_memory|record_erasure'
cmake --build build/debug -j 8 --target $(ctest --test-dir build/debug -N | grep -E "$pattern" | awk '{print $NF}')
ctest --test-dir build/debug -j 4 -R "$pattern" --output-on-failure
ctest --test-dir build/debug -R 'm47_managed_tasks|m48_memory_multi_source_recording' --output-on-failure --repeat until-fail:3
python3 tools/check_architecture.py
python3 tools/check_docs.py .
git diff --check
```

结果：目标全部重建通过，相关回归 **24/24** 通过（19.43 秒），两项重点测试各连续通过 3 次（共 18.66 秒）。架构检查无新增违规，文档链接、围栏与差异空白检查通过。

本项仅提供 S04 部分证据，联合验收仍为 **0/5**。以下由 Mira Maintainers 补验：

- [ ] 本轮未推进输入去重时钟。B05-07 将交付、安排、普通分项合并，跨去重期限无输入重开验证。
- [ ] 正常结清不覆盖工件写成未登记、结清已登记未删除两个中断点。B05-05 在同源遗忘时核验残余副本；本次沿用已有评分，缺评分仍可记全待 B05-06 验证。
- [ ] 本轮只对相关目标注入逻辑故障，未跑全量、真实部署或物理断电。B07 候选版本跑全量，真实环境与断电验证需隔离部署及可控断电设备，不以本轮重开测试代替。

### B05-02a · 撤销部署者专属偏好链

2026-12-21，基线 `70417f6` 加本项变更，Linux x86_64、GCC 13.3、CMake 3.28.3、Debug，测试开启、警告视为错误，未启用 sanitizer。使用受控模型、模拟环境、隔离目录、文件工件库和 SQLite。

- [正式角色绑定](../../src/model/agent_role_runtime_memory.cpp#L85)与[直接召回](../../src/context/memory_agent_jobs.cpp#L116)使用租户内的 `Agent/mira`。旧部署者路径存在于内部组件，不等于正式消息曾双写。删除独立偏好解读、提议、审批、重要性确认、提案工件与恢复，以及按认证主体无条件注入的选项。无旧库兼容或数据改属。
- [装配工件库的回归](../../tests/m30/m30_recall_groups_test.cpp#L125)：内部服务仅列启动、查询和取消工具；直接写 `User + Preference` 即使标作人工确认也返回 `ScopeDenied`。普通偏好不匹配查询时不注入，匹配时区分当前会话和其他获准范围。
- [普通事实](../../tests/m4/m4_consolidation_test.cpp#L243)和[版本化事实](../../tests/contract/verified_fact_test.cpp#L422)不再按认证身份变成偏好。[工作上下文提升](../../tests/m23/m23_promotion_test.cpp#L290)带命名空间时也只拒绝该组合，同批普通决定仍可写入。通用擦除、社会对象目录、原句取证及世界事实重要性信号保留。
- [Workflow 的 `UserModel`](../../src/workflow/workflow_learning.cpp#L56) 仍是旧的种类分类名，映射本身不构造部署者档案，不把它算作六类接线完成。

```sh
pattern='m4_(consolidation|contracts|sqlite_memory|extraction|write_evolution)|verified_fact|m23_promotion|m30_(scope_binding|recall_groups|record_erasure|social_|world_fact)|m36_memory_agent|m48_memory_|m48_role_memory|m4_memory_|m31_memory_capacity|m4_retention_sweep|m47_managed_tasks|m46_managed_service|mcp_catalog'
targets=$(ctest --test-dir build/debug -N | grep -E "$pattern" | awk '{print "tests/CMakeFiles/"$NF".dir/all"}')
make -C build/debug -j 10 -f CMakeFiles/Makefile2 $targets
ctest --test-dir build/debug -j 4 -R "$pattern" --output-on-failure
python3 tools/check_architecture.py
python3 tools/check_docs.py .
git diff --check
```

结果：相关目标全部重建，**33/33** 通过（19.84 秒）。架构检查无新增违规，文档链接、围栏和差异空白检查通过。

本项只提供 S07 部分证据，五场景联合验收仍为 **0/5**。Mira Maintainers 在 B05-02b 核对六类来源及目标状态所有者，记忆角色能否直接写社会断言待维护者确认。B05-07 在正式服务验证身份与召回。此次只重建相关目标，未跑全量或真实部署；B07 对候选版跑全量，B08 在隔离的 Mirage 环境验证真实来源。旧库不在验证范围。

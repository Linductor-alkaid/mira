# B05：记忆收敛与联合验收

> 状态：In Progress · 负责人：Mira Maintainers · 更新日期：2026-12-31
>
> 所属：[实施总计划](mira-implementation-plan.md) · 前置：B03、B04、[M48](m48-agent-architecture.md) · 不单独发布

## 范围与依据

在 Mira 的 `open + receive` 上完成[记忆连续性](../design/memory-continuity.md)和[记忆收敛](../design/memory-convergence.md)。沿用 [DEC-331](../decisions/DEC-331-memory-consolidation-lifecycle.md) 的窗口、[DEC-335](../decisions/DEC-335-remove-interaction-memory-path.md) 的单一运行所有者以及 [DEC-327](../decisions/DEC-327-external-publication-tool.md) 的交付证据。不新增宿主入口、后台调度器、旧数据兼容路线或独立记忆库。环境图执行属 B06，真实渠道及 Mirage 属 B08。

## 工作项和验证矩阵

| 编号 | 状态 | 结果与验收 |
| --- | --- | --- |
| B05-01a | Completed | 正常和迟到的确定交付共用一个必记事项；核对实际路由、正文依据、未明、明确未发、写成未记进度后重开，不重发、不重记（S02/S04 部分） |
| B05-01b | Completed | 普通选记按分项固定，重开及同来源再整理时按写入凭据补缺，不依赖输入重投或页进度（S04 部分） |
| B05-01c | Completed | 默认关闭历史时间扫描时，已结算任务补记失败后无需新输入即可重试并释放绑定 |
| B05-02a | Completed | 按 [DEC-304](../decisions/DEC-304-memory-convergence.md) 撤 Mira 的 User 专属偏好写入、审批和注入，保留认证与社会证据（S07 部分） |
| B05-02b | Completed | 核对六类来源，目标沿用 B04 所有者。已覆盖跨窗口属性和关系变化、内部决策与行动经历，提供 S02/S07 部分证据 |
| B05-02b-1 | Completed | 决策角色按关联或主动检索 B04 当前目标，改变和重开后从同一来源读取，不从召回建约或派发 |
| B05-02b-2 | Completed | 决策智能体修订 Mira 自我，普通交谈、重开后的到期决策读取同一版本，外来偏好不自动改写人格（S07 部分） |
| B05-02b-2a | Completed | 删除宿主人格配置、送审、批处理中的人格候选和网关注入，保留决策修订与通用模型生命周期 |
| B05-02b-3 | Completed | 在关闭的记忆窗口按已受理外来消息解析发言对象；验证同源重开、异源隔离、引用与伪造正文、长文预览，写入见 02b-4 |
| B05-02b-4 | Completed | 记忆智能体在关闭窗口自主选记社会属性、偏好和有向关系，区分本人陈述、转述和行为推断，沿用同一页的持久化选记与补记（S07 部分） |
| B05-02b-5 | Completed | 从正式任务结算写入屏幕、应用及可比的输入前后观察，重开后在后续任务请求核对来源与重新观察提示 |
| B05-02b-6 | Completed | 同一 Record 页归并带引用的方法、观察级动作提示和已核验的结构修复教训，核对拒收、自动补记和入模边界 |
| B05-02b-7 | Completed | 决策角色只读自我连续旧版、目标更正和周期计划期次，核对分页、所有者隔离和检查点精简 |
| B05-02b-8 | Completed | 跨窗口更新社会属性与有向关系，对外角色按已认证来信只读变化，重开和保留项不恢复旧值 |
| B05-02b-9 | Completed | 按原事件记内部消息、决策、工具结果及行动经历，分开核对平台回执、效果确认与任务结果 |
| B05-03 | Completed | 统一召回和连续前文（S02/S07 部分证据）。已核对多消息逐条授权、同批去重、目标与记忆竞争、容量裁剪及实际入模 |
| B05-04 | Completed | 时态事实不回退；合格检索按请求与版本续期，到期未扫不可读（S07） |
| B05-05 | Completed | 周期清扫、回看交错、同源注入、未结补记、偏好和独立提醒、索引重建及选记副本的中断恢复已验证（S07/S08 分项证据） |
| B05-05a | Completed | 已结清的交付经历经清扫后，原件擦除、历史不再展示，重开不重发、不重新补记 |
| B05-05b | Completed | 已结清来信的普通选记遗忘后，清理原件和注入正文，重开与同件重投不重办 |
| B05-05c | Completed | 定时回看仍向模型展示来信，回看注入事件只留可核对的凭据，不另存展示正文 |
| B05-05d | Completed | 对外角色检查点只引用来信；重开保留有效前文，不恢复已忘的普通或回看展示 |
| B05-05e | Completed | 对外角色检查点不另存按受理号读取的工具分页；重开按原边界恢复，已忘的页只保留无正文占位 |
| B05-05f | Completed | 对外角色检查点不另存 `publish_external` 正文；重开按操作号恢复有效原件，不改变交付结算 |
| B05-05g | Completed | 角色检查点不另存召回正文；主动保留项按原范围核对当前记录，恢复不续期，已忘不再入模 |
| B05-05h | Completed | 不重启时，已结算的主动检索回执不再携带旧正文；不影响本轮工具续推、有效保留项与对话前文 |
| B05-05i | Completed | 对外角色不重启，原件擦除后的下一次运行不再使用旧来信展示、已读分页和外发正文；保留有效前文及交付结果 |
| B05-05j | Completed | 未选记来信擦除中断后按凭据恢复，重复清扫幂等，其他删除原因不得授权清除正文 |
| [B05-05k](#b05-05k) | Completed | 周期清扫分批推进、协作取消，关闭沿用宿主剩余等待时间，未完成时可继续关闭 |
| [B05-05l](#b05-05l) | Completed | 回看登记与原件清理互斥。日志扫描中发生登记则推迟，清理完成后不再接受回看 |
| [B05-05m](#b05-05m) | Completed | 两条清扫路径核对全部同源注入与活动引用。清理整组正文，拦截旧来源换号写回 |
| [B05-05n](#b05-05n) | Completed | 未结交付补记保留原件，重开按原操作号补齐凭据后再清理，不重发 |
| [B05-05o](#b05-05o) | Completed | 擦除已选记的单项自述，清理来信和同源摘要。独立提醒按原号履行，条件缺失时受控角色保留待办 |
| [B05-05p](#b05-05p) | Completed | 交换擦除、选记补写和索引重建顺序，验证重开、旧引用失效和新证据重新学习 |
| [B05-05q](#b05-05q) | Completed | 写成未登记和结清未删除的选记工件重开补清，重复恢复不再执行 |
| B05-06 | Completed | 按本轮两项评分范围完成容量治理、长期续评及 S09 受控验证。真实自身情绪暂缓接入，保留后续验证条件 |
| B05-06a | Completed | SQLite 启动和清理也遵守硬限额，峰值覆盖检查点，容量拒写后可重开 |
| [B05-06b](#b05-06b) | Completed | 有效到期和可清墓碑优先，保护未结交付，按文件进展和目标停止 |
| [B05-06c](#b05-06c) | Completed | 记录评分分量和版本，整页有界补评，仍缺分可召回并阻止按分淘汰 |
| [B05-06d](#b05-06d) | Completed | 正式入口触发容量回收、无进展后的续写和重开后的召回对照 |
| [B05-06e](#b05-06e) | Completed | 已存缺分记录跨窗口及重开后有界续评，验证擦除、取消、过期、版本冲突和事务回滚 |
| [B05-06f](#b05-06f) | Completed | S09 联验四文件复测、受保护数据阻塞、原页续写和补齐后淘汰，再核对实际入模 |
| B05-07 | In Progress | 正式服务重跑五个场景，对照所有来源和残余路径，补齐证据 |
| B05-07a | Completed | 非空消息批次先切换上下文再检索，同批消息共同进入模型请求，不改变空批次工具续轮 |

**退出条件**：[S02、S04、S07、S08、S09](../design/implementation-sequence.md) 全部从唯一入口通过受控联合验收。组件测试不折算场景完成数。整理与业务等待的解耦方式、统一字节预算的具体文件范围待维护者确认，不由首项代决。

## 实施与验证记录

2026-12-21：启动 B05-01a。主要风险是将未决误作未发、将补记失败误作发送失败，以及让交付证据随最后来信改变。使用受控渠道和隔离目录注入中断，不触达真实渠道。

### B05-01a · 交付经历

- [正式入口](../../tests/m48/m47_managed_tasks_test.cpp#L614)：Alice 来信，工具明确发给 Bob。关闭前已见记忆完成标记，两条路线分别只见自己的内容。保留 SQLite 写入、将日志截断至 `ToolExecuted` 后重开，确认发送共 1 次、查证 0 次、推理共 2 次，记忆仍是版本 1，引用的原件含 Bob 的完整路由及正文。
- [逐笔核对](../../tests/m48/m46_outward_inbox_test.cpp#L145)：直接送达、直接未发、同正文两次即时查明、未明和交接后中断共 6 笔。先有 4 项，后两项分别查明才补齐。核对每项的准备事件、结果事件、记忆时间、原件和状态；正常轮没有请求记忆模型。另验[约定交付迟到](../../tests/m48/m47_managed_tasks_test.cpp#L337)只查原操作。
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

- [持久 Record](../../src/context/memory_agent_jobs.cpp#L1043) 按 [DEC-331 §24](../decisions/DEC-331-memory-consolidation-lifecycle.md) 在首次写入前固定分项。[续写](../../src/context/memory_agent_selection.cpp#L212)通过原 SQLite 变更凭据跳过已写项，不用页进度推断是否写成。无变更的重复项不另造写入凭据，同批未结时可再次按原策略判重。
- [正式入口](../../tests/m48/m47_managed_tasks_test.cpp#L843)：模型一次选出两项，SQLite 触发器拒绝第二项。确认第一项及凭据已写、跨范围查询被拒，登记日志不含选记正文。去掉触发器、关闭时间扫描且不投新输入，连续两次重开。两项均为版本 1，首项身份和时间未变，第二项保留原评分和来源，模型调用未增加。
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
- [x] 工件写成未登记、结清已登记未删除两个中断点见 [B05-05q](#b05-05q)。缺评分时的完整性仍由 B05-06 验证。
- [ ] 本轮只对相关目标注入逻辑故障，未跑全量、真实部署或物理断电。B07 候选版本跑全量，真实环境与断电验证需隔离部署及可控断电设备，不以本轮重开测试代替。

### B05-02a · 撤销部署者专属偏好链

2026-12-21，基线 `70417f6` 加本项变更，Linux x86_64、GCC 13.3、CMake 3.28.3、Debug，测试开启、警告视为错误，未启用 sanitizer。使用受控模型、模拟环境、隔离目录、文件工件库和 SQLite。

- [正式角色绑定](../../src/model/agent_role_runtime_memory.cpp#L85)与[直接召回](../../src/context/memory_agent_jobs.cpp#L265)使用租户内的 `Agent/mira`。旧部署者路径存在于内部组件，不等于正式消息曾双写。删除独立偏好解读、提议、审批、重要性确认、提案工件与恢复，以及按认证主体无条件注入的选项。无旧库兼容或数据改属。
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

本项只提供 S07 部分证据，五场景联合验收仍为 **0/5**。Mira Maintainers 在 B05-02b 核对六类来源及目标状态所有者，记忆角色直接写社会断言已由 02b-4 确认。B05-07 在正式服务验证身份与召回。此次只重建相关目标，未跑全量或真实部署；B07 对候选版跑全量，B08 在隔离的 Mirage 环境验证真实来源。旧库不在验证范围。

### B05-02b · 正式服务的六类来源核对（2026-12-21 启动，2026-12-31 更新）

从[部署存储](../../src/host/service_storage.cpp#L29)和[角色装配](../../src/model/agent_role_runtime.cpp#L81)核对。普通选记使用 `Agent/mira`，默认召回也查这个范围。[模型可提议的种类](../../src/context/memory_agent_model.cpp#L519)不是已写成的记忆：[普通模型候选](../../src/context/memory_agent_jobs.cpp#L1015)标为未验证，[归并](../../src/context/memory_consolidation.cpp#L423)还要检查[种类、来源和验证要求](../../src/context/memory_contracts.cpp#L347)。下表区分正式路径和现存组件，不按枚举数计算完成率。

| M-01 类别 | 可核实的来源和接线 | 待验或缺口 |
| --- | --- | --- |
| 人格与自我 | 02b-2 从决策角色的明确修订写入部署记忆，交谈和到期决策共读；02b-2a 删除旧宿主目录、送审和网关注入 | 02b-7 已核对连续旧版、检查点参数占位和重开；保留窗口外的版本不重建 |
| 经历 | 01a 核对交付结果，01b 核对普通选记续写，02b-9 按原事件记录内部消息、决定和行动结果 | 已验证效果确认、未确认、平台拒绝及执行未明，未接入真实平台。普通召回受预算和排序限制 |
| 社会对象 | [对象目录](../../src/storage/sqlite_social_directory.cpp#L900)按环境和账号解析对象，02b-3 将发言对象按事件交给记忆智能体 | 02b-4 接入选记，03 和 02b-8 验证当前属性、关系与跨窗口变化。不同渠道不自动合并身份 |
| 世界知识 | 环境、应用事实至少需要观察依据；[事实验证组件](../../src/runtime/verified_fact.cpp)不等于普通选记已经获得任务验证证据 | 02b-5 已验证任务观察与输入前后顺序，未证明因果或可通行；图上导航归 B06 |
| 目标 | [正式装配](../../src/host/service_intake.cpp#L246)提供 B04 同一目标服务，02b-1 从中检索自主意向与约定 | 02b-7 已验证更正前的定义和期次查询；同源遗忘后独立提醒的受控履行见 [05o](#b05-05o) |
| 技能 | `Procedure` 允许未验证的 Agent 方法；`RecoveryLesson` 需验证，`SkillHint` 至少需观察且不接受 Agent 范围 | 02b-6 已核对任务方法、输入提示和结构修复教训；[Workflow 提示](../../src/workflow/workflow_skill_hint.cpp)不是可执行工具 |

### B05-02b-1 · 从目标所有者召回当前状态

2026-12-21，基线 `6dda450` 加本项变更，Linux x86_64、GCC 13.3、CMake 3.28.3、Debug、警告视为错误。受控模型、隔离部署目录、文件事件库和 SQLite。

- [决策角色检索](../../src/model/agent_role_runtime_context.cpp#L121)复用[同一部署的目标列表](../../src/storage/sqlite_commitment_service.cpp#L118)，[按标题词或 ID 匹配](../../src/context/memory_agent_jobs.cpp#L190)。未加第二份目标表、工具或调度器。检索只表示读取时的状态，执行资格仍由 B04 核对。
- [正式服务测试](../../tests/m48/m47_managed_tasks_test.cpp#L1016)：分别登记一次性约定和自主意向。前者由来信经对外角色转给决策，后者在重开时无输入复核。核对对外角色查询无目标、决策关联命中、已有复核快照不重复拼接；主动查询与 `commitment_list` 一致，沿用 `context_retain` 保留引用。
- 关闭后用原目标服务改名，确认修订升至 2、普通记忆查询为空。重开后旧词不命中；普通约定未被新消息提及也能按保留引用更新。决策撤销后旧投影退出，中文标题检索返回撤销状态。测试未启动目标任务或调用记忆模型。历史工具回执仍可含当时的值，不将其当作变化查询或清理已完成的证据。
- 首轮回归中，[周约重开测试](../../tests/m48/m46_managed_service_test.cpp#L1033)误将模型请求最后一项当成工具回执，单跑复现。召回项可排在工具结果之后，改用[已有的回执读取方式](../../tests/m48/managed_fixture.hpp#L23)。保留到期时间、通知次数和计划状态核对，新增断言：消息中是已到期的一期，同一请求中的当前计划与工具查到的暂停状态一致。

```sh
pattern='m48_|m47_|m46_|memory_agent|consolidat|conversation_loop|m30_goal|m30_recurring'
targets=$(ctest --test-dir build/debug -N | grep -E "$pattern" | sed 's/goal_evidence_kill_matrix/goal_evidence_crash_probe/' | awk '{print "tests/CMakeFiles/"$NF".dir/all"}')
make -C build/debug -j 9 -f CMakeFiles/Makefile2 $targets
ctest --test-dir build/debug -j 4 -R "$pattern" --output-on-failure
python3 tools/check_architecture.py
python3 tools/check_docs.py .
git diff --check
```

结果：相关目标重建，回归 **24/24** 通过（19.66 秒），含目标证据中断矩阵。架构检查无新增违规，文档链接、围栏和差异空白检查通过。只补 S07 的目标来源证据，联合验收仍为 **0/5**。

- [ ] 其余来源和历史变化已由 02b-2 至 9 核对。多消息入模见 B05-03。Mira Maintainers 在 B05-05/07 验证同源清理与独立提醒。不用本次重开推断旧工具回执已经清理。
- [ ] 当前按部署列出目标后做词匹配，未测大量目标时的时延和入模开销。Mira Maintainers 在 B07 隔离候选版补大规模样本和全量回归；B08 接入 Mirage 后验证真实来源。本轮不含设备验证或物理断电。

### B05-02b-2 · 交谈与到期决策共用 Mira 当前的自我描述

2026-12-21，基线 `3dc1297` 加本项变更，Linux x86_64、GCC 13.3、CMake 3.28.3、Debug、警告视为错误。受控模型、隔离部署目录、文件事件库和 SQLite。依据 [DEC-298](../decisions/DEC-298-memory-continuity.md)。

- [决策智能体的工具](../../src/model/agent_role_runtime.cpp#L330)明确提交完整描述和预期版本。[记录修订请求](../../src/model/agent_role_runtime_context.cpp#L372)只留摘要、版本，不能单凭这条事件认定已写成。[写入](../../src/context/memory_agent_jobs.cpp#L234)复用现有记忆库，成功才更新共享快照。普通提取和外部导入不能凭一个相同的 ID 成为自我，见[写入规则测试](../../tests/m4/m4_contracts_test.cpp#L436)。
- [正式入口测试](../../tests/m48/m47_managed_tasks_test.cpp#L914)从“我喜欢辣”开始，首次决策没有默认人格。决策智能体先写薄荷再改为茉莉，基于第一版的重复修改失败。核对两个角色的实际模型请求，第二版作为记忆而非系统指令出现；关键词和主动查询不重复追加。对外角色移出、恢复、再次移出后，新输入仍见第二版。
- 正常关闭后核对当前记录、来源事件、未附默认期限、按有效时间能读到旧版。通过原目标服务预置已到期约定，重开无来信，只有决策角色因到期被唤醒，[从打开时读出的当前版](../../src/model/agent_role_runtime_memory.cpp#L85)取得相同描述。本例没有额外调用记忆模型。

```sh
pattern='m48_|m47_|m46_|memory_agent|consolidat|conversation_loop|persona|m4_(contracts|sqlite_memory|write_evolution)|m30_recall_groups|mcp_catalog|tool_catalog'
targets=$(ctest --test-dir build/debug -N | grep -E "$pattern" | awk '{print "tests/CMakeFiles/"$NF".dir/all"}')
make -C build/debug -j 9 -f CMakeFiles/Makefile2 $targets
ctest --test-dir build/debug -j 4 -R "$pattern" --output-on-failure
python3 tools/check_architecture.py
python3 tools/check_docs.py .
git diff --check
```

结果：相关目标重建，**26/26** 通过（19.59 秒）。架构检查无新增违规，文档链接、围栏和差异空白检查通过。本项只补 S07 的自我来源证据，联合验收仍为 **0/5**。

- [ ] 受控模型明确给出修订，不证明真实模型能正确区分自身和他人的偏好。社会对象来源、其余种类和变化查询见 02b-3 至 9。多消息及候选容量竞争下的实际入模见 B05-03。Mira Maintainers 在 B05-05 核对旧工具参数等同源副本清理。
- [ ] 本轮未做全量、真实渠道或物理断电验证。Mira Maintainers 在 B07 候选版跑全量和持久化故障回归，在 B08 具备隔离的 Mirage 与真实模型后验证行为。

### B05-02b-2a · 删除旧宿主人格路径

2026-12-21，基线 `22a6f84` 加本项变更，Linux x86_64、GCC 13.3、CMake 3.28.3、Debug、警告视为错误。受控模型和隔离目录。依据 [DEC-298](../decisions/DEC-298-memory-continuity.md)。

- 删除 `22a6f84:src/model/agent_persona.cpp` 和 `agent_persona_suggestion.cpp`、对应内部头、构建注册和专用测试。旧配置、版本目录和发言摘录送审不保留兼容入口，不导入自我记忆。
- [网关](../../src/model/model_gateway.cpp#L119)不再改写请求或发布人格选择事件。[预览](../../src/model/model_gateway.cpp#L312)直接沿用调用选项，[响应](../../src/model/model_gateway.cpp#L393)仍检查取消、期限、上下文和任务世代。[正式服务回归](../../tests/m48/m47_managed_tasks_test.cpp#L914)核对 `revise_self` 的版本冲突、交谈与重开到期决策共读，描述作为记忆而非 System 指令出现。
- [批处理](../../src/internal/mira/memory_recording_batch.hpp#L59)和[报告](../../src/internal/mira/memory_recording_report.hpp#L14)不再接收人格候选与回执。其余五类仍可批处理；产品仍有六类记忆。[中断测试](../../tests/m30/m30_recording_batch_test.cpp#L192)改用已有社会授权回调触发取消，核对已处理前缀、未调用后续项及到期不启动。

```sh
cmake -S . -B build/debug
pattern='m48_|m47_|m46_|memory_agent|conversation_loop|m3_(gateway|supervisor|agent_loop|thinking_preview|conversation_system_prompt|continuous_conversation|tool_loop)|m30_(recording_batch|world_fact|recall_groups)|m7_tool_runtime_skill|context_admission|recording_report'
targets=$(ctest --test-dir build/debug -N | grep -E "$pattern" | awk '{print "tests/CMakeFiles/"$NF".dir/all"}')
make -C build/debug -j 10 -f CMakeFiles/Makefile2 $targets
ctest --test-dir build/debug -j 4 -R "$pattern" --output-on-failure
! rg 'agent_persona|AgentPersona|PersonaRecording|ModelPersonaSelected|set_persona_supplier|bind_persona|stage_persona|with_persona|persona_valid|agent-persona|m30_persona' src include tests CMakeLists.txt
! ctest --test-dir build/debug -N | grep m30_persona
! ar t build/debug/libmira_core.a | grep agent_persona
python3 tools/check_architecture.py
python3 tools/check_docs.py .
git diff HEAD --check
```

结果：相关目标重建，**29/29** 通过（19.31 秒）。旧符号、测试注册和核心库旧对象均未检出。架构无新增违规，文档链接、围栏和差异空白检查通过。此项清理不增加联合验收场景，仍为 **0/5**。

- [x] 其余来源及变化查询已由 02b-3 至 9 验证。社会对象归属、直接写社会断言分别见 02b-3、02b-4。
- [ ] 本轮未跑全量或真实宿主。Mira Maintainers 在 B07 候选版执行全量回归，B08 具备隔离的 Mirage 与真实模型后验证实际行为。

### B05-02b-3 · 记忆窗口内逐条确定发言对象

2026-12-21，基线 `cbf6dcc` 加本项变更。Linux x86_64、GCC 13.3、CMake 3.28.3、Debug、警告视为错误。隔离部署目录、受控模型、正式 `open + receive`、文件事件库与 SQLite。

- [部署存储](../../src/host/service_storage.cpp#L52)将现有账号目录 `social.db` 与同一 `memory.db` 配对，复用 Kairo 管理，先关目录再关记忆库。不把发言另存一份，不启动旧社会推理链。
- [窗口整理](../../src/context/memory_agent_jobs.cpp#L873)只在原 Record 页处理取件事件。[核对来源](../../src/host/service_intake.cpp#L193)按认证来源、渠道与输入号定位受理事件，核对原件摘要，按账号解析稳定对象。[入模数据](../../src/context/memory_agent_model.cpp#L390)按被引用事件给出 `speaker`、内容、来信信息和预览标记；内部消息不带这项归属。没有为每条消息调用模型。
- [正式入口测试](../../tests/m48/m46_managed_service_test.cpp#L110)核对四条来信：Bob 引用 Alice 且正文伪装为 Alice，仍归 Bob；同名不同渠道未合并；重开后重投不新增发言，同渠道更换目的地仍属 Alice。5000 字节长文保留 512 字节预览，内部传话不算外部发言。再打开目录确认对象存在，重放原取件复用对象；在测试副本里换成已有另一条受理记录的来源，摘要不符返回 `DataLoss`。

```sh
cmake -S . -B build/debug
pattern='m48_|m47_|m46_|memory_agent|conversation_loop|m30_(social|recording_batch|recall_groups)|recording_report'
targets=$(ctest --test-dir build/debug -N | grep -E "$pattern" | awk '{print "tests/CMakeFiles/"$NF".dir/all"}')
make -C build/debug -j 10 -f CMakeFiles/Makefile2 $targets
ctest --test-dir build/debug -j 4 -R "$pattern" --output-on-failure
python3 tools/check_architecture.py
python3 tools/check_docs.py .
git diff HEAD --check
```

首次编译发现目录配对要求共享所有权，改为与服务共用同一记忆库实例。最终相关回归 **23/23** 通过（20.62 秒），架构无新增违规，文档和差异检查通过。仅补充 S07 证据，联合验收仍为 **0/5**。

- [ ] 此处只证明发言归属。社会属性与关系的选记、跨窗口更新和召回见 02b-4、02b-8 和 B05-03。跨渠道同人归属仍待 B08 验证。
- [ ] 目录仍用[现有容量限制](../../src/internal/mira/sqlite_social_directory.hpp#L162)，目录失败会阻止该页完成。Mira Maintainers 在 B05-05/06 核对遗忘后的绑定、来源清理和文件字节预算，不把目录当作已纳入统一计量。
- [ ] 未跑全量与真实宿主。Mira Maintainers 在 B07 对候选版跑全量，B08 在隔离的 Mirage 与真实渠道上核实认证来源能否代表具体发言账号。

### B05-02b-4 · 记忆智能体直接选记社会属性、偏好与关系

2026-12-21，基线 `d20a573` 加本项变更。Linux x86_64、GCC 13.3、CMake 3.28.3、Debug、警告视为错误。受控模型、隔离部署目录、正式 `open + receive`、文件事件库、工件库与 SQLite。

- 按 [DEC-298](../decisions/DEC-298-memory-continuity.md)，在[原有 Record 请求](../../src/context/memory_agent_model.cpp#L504)中选择社会记忆。[归属与证据](../../src/context/memory_agent_jobs.cpp#L105)来自引用中的发言绑定，本人原话只证明说过，转述保留报告者，转述与推断均未核实。[记录格式](../../src/context/social_profile.cpp#L172)支持多条不同证据。没有单条来信推理、额外审批或新宿主入口。
- [普通与社会分项](../../src/context/memory_agent_jobs.cpp#L1036)在固定一页前分别绑定到 Mira、具体对象或有向关系。[首次写入](../../src/context/memory_consolidation.cpp#L310)和[补记](../../src/context/memory_agent_selection.cpp#L266)共用同一归并逻辑，补记先查凭据，未写项核对原始引用。
- [正式入口回归](../../tests/m48/m47_managed_tasks_test.cpp#L705)：甲、乙、甲三条来信关窗前未触发整理。关窗后一次提议同时包含普通经历、甲自述饮食偏好、乙转述甲喜欢猫、从甲两条消息推断摄影兴趣、从三条消息推断乙到甲的合作关系。核对归属、来源顺序、重要性、验证状态，错引、伪造对象或原话、冒充人工确认的分项未写入。首次只拒绝关系插入；重开前改为只准插入关系，关闭时间扫描且不投新输入。补齐并结清，首项和关系均为版本 1，模型调用仍为一次。

```sh
cmake -S . -B build/debug
pattern='m48_|m47_|m46_|memory_agent|conversation_loop|m30_(social|recording_batch|recall_groups)|recording_report|m4_(consolidation|sqlite_memory|memory_retrieval|contracts)'
targets=$(ctest --test-dir build/debug -N | grep -E "$pattern" | awk '{print "tests/CMakeFiles/"$NF".dir/all"}')
make -C build/debug -j 10 -f CMakeFiles/Makefile2 $targets
ctest --test-dir build/debug -j 4 -R "$pattern" --output-on-failure
python3 tools/check_architecture.py
python3 tools/check_docs.py .
git diff HEAD --check
```

首次编译发现局部名称遮蔽 `MemoryRecord::id`，已更名。最终相关目标重建，**27/27** 通过（20.57 秒）。架构无新增违规，文档和差异检查通过。仅补充 S07 证据，联合验收仍为 **0/5**。

- [ ] 本次只核对同一整理页内的多次交互，未证明推断正确。B05-03 已验证现存属性入模，02b-8 已核对跨窗口证据和时态更新。遗忘及字节预算见 B05-05/06。
- [ ] 未跑全量和真实模型。Mira Maintainers 在 B07 候选版执行全量回归，B08 具备隔离的 Mirage、真实渠道和模型后验证实际归属与整理质量。

### B05-02b-5 至 7 · 任务观察、技能记忆与历史变化查询（2026-12-31）

依据 [DEC-298](../decisions/DEC-298-memory-continuity.md)、[记忆连续性 §2](../design/memory-continuity.md) 和 [受管服务契约](../api/managed-conversation.md)。负责人 Mira Maintainers。原有[预置记忆测试](../../tests/m48/m48_memory_recall_acceptance_test.cpp)覆盖检索端；本次[新增回归](../../tests/m48/m48_task_knowledge_test.cpp)从受理、任务模型、真实结算和 Record 一直查到下一任务的模型请求。使用隔离目录、受控推理和模拟器。

| 项目 | 核对结果 |
| --- | --- |
| 02b-5 | [输入核验](../../src/model/agent_loop.cpp)后，从[已应用的任务结算](../../src/model/task_agent_runtime.cpp)取得合格观察。原子采集和默认非原子采集均可保存独立事实，后者不将页面状态拼进动作前后顺序。检查事件时间、默认期限、来源及重开入模，结算证据不带模型理由或应用明文 |
| 02b-6 | [同页归并](../../src/context/memory_agent_task.cpp)产生五项不同种类的记忆，各一版。方法保持未验证，输入提示仅为观察，结构修复只验证解析成功。伪造的四种高验证级别提案均不能入库。效果未确认时五项均未写入。首次整理失败后自动补记，无须重新执行任务 |
| 02b-7 | [决策角色](../../src/model/agent_role_runtime_context.cpp)查询自我以前的描述与生效区间，当前描述仍独立入模。[B04 服务](../../src/storage/sqlite_commitment_service.cpp)只读旧目标定义和周期计划期次，每类九项按 8+1 读取。核对异租户、取消、非法游标、目标和计划擦除后拒读、对外角色无 `context_history` 工具、结算和重开不恢复历史正文 |

验证基线为 `ce8dd2b` 上的当前工作树，Linux x86_64，GCC 13.3.0，CMake 3.28.3，Debug。复验命令如下。

```bash
cmake --preset debug
cmake --build build/debug -j 10
ctest --test-dir build/debug -R '^mira_m48_task_knowledge_test$' --repeat until-fail:3 --output-on-failure
ctest --test-dir build/debug -j 4 --output-on-failure
python3 tools/check_architecture.py
python3 tools/check_platform_boundary.py
python3 tools/check_docs.py .
git diff HEAD --check
```

调试时发现默认模拟器不承诺组件同步，现分别采信屏幕和前台观察。重开回归等待检查点写入后再关闭服务，避免把模型开始推理误判为结算。

首轮全量 **220/222**。统一改用 JSON 行改变了分组召回的原文格式并挤占了小字节预算，导致 `mira_m36_memory_agent_test` 和 `mira_m30_recall_groups_test` 失败。已将新增字段限定在受管角色的单条候选，保留原分组实现和测试断言。

最终 Debug 构建成功，全量 CTest **222/222** 通过（55.76 秒），新增目标另行连续 **3/3** 通过（8.95 秒）。架构检查无新增违规，保留 14 条既有豁免及 1 条可移除旧基线。平台边界、文档和差异空白检查通过。

- [x] 跨窗口社会属性、关系变更和内部经历已在后续 02b-8、9 验证。当前只证明合格终态屏幕、最后一个可比离散输入和结构修复，不推断任意平台语义或可执行路径。B06 验证图上导航和 Workflow，B08 在具备隔离环境及真实模型后补跑。B05-07 的五个联合场景仍为 **0/5**。

### B05-02b-8、9 · 跨窗口社会变化与内部经历（2026-12-31）

依据 [DEC-298](../decisions/DEC-298-memory-continuity.md)、[DEC-331](../decisions/DEC-331-memory-consolidation-lifecycle.md) 和[记忆设计](../design/memory-continuity.md)。[新增回归](../../tests/m48/m48_memory_changes_test.cpp)使用隔离目录、受控模型和模拟器，通过 `open + receive`、关闭窗口、重开服务和后续发给受控模型的请求核对；时态边界另以正式 SQLite 存储构造可控时间。

| 范围 | 可复验证据 |
| --- | --- |
| 02b-8 · 跨窗口 | 甲、乙先建立师徒和同事关系。下一窗口只有甲发言，改组别并说明师徒关系已结束。新关系只引本页发言并另存原关系号，拒绝凭空更换谓词、对象和冒用旧原话。重开后甲只见新值及并存的同事关系，乙见入向关系，另一渠道没有该对象的召回。旧保留项不重现 |
| 02b-8 · 历史与时态 | [对外角色](../../src/model/agent_role_runtime_context.cpp)用 `social_history` 查字段和当前关系，各见新旧两项及出处。拒绝旧关系号、未知来信及与该关系无关的已认证来信。下一轮两条成功回执均已精简，不携带历史正文。[存储](../../src/storage/sqlite_memory_store.cpp)另验迟录、未来值、方向、最新已结束不回退和小预算降级。核对带期限关系的续期表，整理与历史读取不续期，普通召回可续期 |
| 02b-9 · 决定与行动 | 对外转内部消息，决策角色创建任务，任务点击后平台均返回完成。分别让模型确认和不确认效果，核对同一动作号的准备、开始派发、回执与核验，任务分别完成和失败。另模拟点击被拒后改用返回动作，第二次执行未明，核对两次动作号不同且均无完成回执。按事件逐条核对 [Episode](../../src/context/memory_agent_episodes.cpp) 的版本、来源、时间、默认期限和观察等级，未带消息正文或模型理由。重新打开后从模型请求核对决策轮与平台回执的召回 |

角色整理验证显式启用 1 ms 窗口、50 ms 扫描，默认配置不变。任务结算仍自动整理。普通检索有同类数量限制，逐项取证按来源事件查记录，另核对实际入模的子集。[既有召回回归](../../tests/m48/m46_social_memory_recall_test.cpp)同时检查关系的方向、谓词和记录号。

复验基线为 `ce8dd2b` 上含已有改动的工作树。Linux x86_64，GCC 13.3.0、CMake 3.28.3、Debug、kairo 0.7.4。

```bash
cmake --preset debug
cmake --build build/debug -j 11
ctest --test-dir build/debug -j 4 --output-on-failure
ctest --test-dir build/debug -R '^mira_m48_memory_changes_test$' --repeat until-fail:3 --output-on-failure
python3 tools/check_architecture.py
python3 tools/check_platform_boundary.py
python3 tools/check_docs.py .
git diff HEAD --check
```

首轮全量 **223/223** 通过（60.89 秒）。复查发现此前读取相邻关系仍可能续期，已拆分普通召回、整理上下文和历史查询，新增续期表对照。

最终构建在链接新增测试时中断（退出码 143）。删除该零字节构建产物后按上列命令重建成功。全量 CTest **223/223** 通过（60.26 秒），新增 `mira_m48_memory_changes_test` 另行连续 **3/3** 通过（9.90 秒）。架构检查无新增违规，保留 14 条既有豁免及 1 条可移除的旧基线。平台边界、文档链接与代码块、差异空白检查通过。

- [ ] 候选竞争见 B05-03。Mira Maintainers 在 B05-05/06 验证在线清扫和容量边界，B05-07 联合场景仍为 **0/5**。本轮使用受控输出，未验证真实模型对关系变化的理解或真实设备效果。由 Mira Maintainers 在 B08 具备隔离渠道、设备及真实模型后补跑。

### B05-03 · 对外实际入模的统一记忆召回

2026-12-21，基线 `7301084` 加本项变更。Linux x86_64、GCC 13.3、CMake 3.28.3、Debug，使用受控模型、隔离部署目录、正式 `open + receive`、文件事件库、工件库与 SQLite。

- [对外角色上下文刷新](../../src/model/agent_role_runtime_context.cpp#L113)只在外部输入已经进入对外角色收件流程后，使用受理事件 ID 请求宿主解析社会对象 scope；解析依据是受理原件中的 `source/channel/input_id` 与已绑定账号，不从正文、显示名或模型输出猜测身份。无法解析时记录降级事件，不伪造社会记忆范围。
- [统一召回](../../src/context/memory_agent_recall.cpp#L100)仍由 `MemoryAgentService::recall_agent_context` 完成：默认召回 Mira 的 `Agent/mira` scope，并在本次外部消息有已认证对象时追加其 `SocialObject` scope。社会对象 scope 现在同时触发 `Either` 方向的关系邻居查询，关系事实保存在 `SocialRelationship` 范围，保留引用绑定原来信对象和记录号。关系查询可省略谓词，并按有向对象对、谓词与报告者取最新记录。[记忆工作召回](../../src/context/memory_agent_jobs.cpp#L569)复用同一关系查询契约，沿用已有 group、label、敏感度、容量与截止时间限制。Mira 自我仍由[角色上下文装配](../../src/model/agent_role_runtime_context.cpp#L414)直接使用当前版本；决策角色的目标仍由同一刷新路径查询权威约定服务。
- [连续对话前文](../../src/model/agent_role_runtime_context.cpp#L79)保持在对外角色自己的 history 中，并与本次召回的记忆去重后共同进入模型请求；不按社会对象拆分会话，不新增宿主历史库或第二条对话入口。正在运行的角色 loop 不会因新消息召回而清空当前上下文世代，消息仍按既有队列进入同一 loop。
- [正式服务回归](../../tests/m48/m46_social_memory_recall_test.cpp#L50)在测试库预置当前对象的 `cobalt` 属性、无关对象的 `quartz` 属性和 `Alice mentors Bob` 关系，再从唯一 `open + receive` 入口发送已绑定账号的外部消息；请求包含当前对象属性和关系，不包含无关对象属性。属性块与关系块仍按独立记录保留，关系记录不伪装成社会对象 scope。

验证：`mira_m46_social_memory_recall_test`、`mira_m46_managed_service_test`、`mira_m48_role_integration_test`、`mira_m48_role_memory_recording_test`、`mira_m30_scope_binding_test`、`mira_m30_social_profile_test` 共 6 个目标通过；`check_docs.py` 和 `git diff --check` 通过。架构检查在拆出新增回归文件后通过；新增文件不突破现有测试文件行数预算。

跨窗口变化查询见后续 02b-8。遗忘和容量清理由 B05-05 至 B05-07 联验，真实渠道归 B08，不凭同名合并身份。

#### B05-03 复验：已知社会对象的有向关系自动召回

2026-12-21，针对 B05-03 的局部接线复验。关系记录独立存放在 `SocialRelationship` scope，普通按 `SocialObject` scope 的查询不会自动看见它；此前对无谓词的邻居查询还会在通用社会查询校验中被错误拒绝。

- [查询契约](../../src/context/social_profile.cpp#L305)在完成方向、scope、kind、时间和过滤条件校验后，允许合法的无谓词 `Outgoing`、`Incoming` 或 `Either` 邻居查询直接通过；[SQLite 查询](../../src/storage/sqlite_memory_store.cpp#L1613)在该路径固定限制为 `social-relationship`。
- [对外上下文](../../src/context/memory_agent_recall.cpp#L153)和[记忆工作](../../src/context/memory_agent_jobs.cpp#L569)均自动召回绑定社会对象的入向与出向关系，过滤非活动、秘密、自我记录及不具备目标端点的关系；记忆工作还复用既有 reporter 最新记录去重和查询预算。
- [回归测试](../../tests/m48/m46_social_memory_recall_test.cpp#L60)验证当前属性与 `Alice mentors Bob` 均进入模型请求，而 `quartz`、`amber` 和无关关系不进入；属性和关系各自保留单条召回块，关系使用独立记录引用。专项与 B05 相关回归共 **11/11** 通过，架构策略检查通过；`check_docs.py` 仍报告工作区既有的已删除 `m10_policy_test.cpp` 链接，未将其误记为本项通过。

- [ ] 跨窗口关系变化查询已由 02b-8 验证。候选竞争见下文，B05-07 联合验收仍待完成。

#### B05-03 复验：绑定对象的当前属性

2026-12-21，基线 `e83c72e`，Linux x86_64、GCC 13.3、CMake Debug、隔离部署与受控模型。只把问题换成不含答案的 `What is my team?` 并要求出现召回块，原实现即失败（0/1）。原因是社会断言不进入 `memory_fts`，但原文本查询只从该索引取词法命中。

- [单对象词法筛选](../../src/storage/sqlite_memory_store.cpp#L497)在已有候选范围内先按生效、记录时间解析各来源，再匹配字段或陈述，复用现有排序、装包、续期和未命中行为，不增索引。[召回块](../../src/context/memory_agent_jobs.cpp#L53)保留证据类型和对应来信引用。决策见 [DEC-298](../decisions/DEC-298-memory-continuity.md)。
- [正式入口](../../tests/m48/m46_social_memory_recall_test.cpp#L50)预置三条自述，关闭再重开。未绑定账号自称 Alice 未取回画像；绑定账号提问后仍保留两条来信，独立记忆块恰好一条，字段 `team`、值 `cobalt`、来源 `self-reported`、引用等于受理 ID。没有迟录的旧值 `amber` 或其他对象的 `quartz`。
- [存储对照](../../tests/m30/m30_social_profile_test.cpp#L81)覆盖同值不同来源、同一时刻并列证据、敏感度和未来断言；[更正对照](../../tests/m30/m30_social_profile_test.cpp#L142)覆盖中文匹配、不同报告者、旧值独有词不复活和最新有效区间结束不回退。

```sh
cmake --build build/debug -j 10
ctest --test-dir build/debug -R '^mira_m(30_social_profile|46_social_memory_recall)_test$' --repeat until-fail:5 --output-on-failure
ctest --test-dir build/debug -j 4 -R 'm46|m47|m48|social|scope_binding|conversation_loop' --output-on-failure
ctest --test-dir build/debug -j 4 --output-on-failure
python3 tools/check_architecture.py
python3 tools/check_docs.py .
git diff --check
```

Debug 全量构建通过；两个专项测试各连续 **5/5** 通过，相关回归 **21/21**（22.40 秒），全量回归 **221/221**（56.66 秒）。架构检查（16 项既有抑制、0 新增）、文档检查和 `git diff --check` 通过。B05-07 联合验收仍为 **0/5**。

- [ ] 跨窗口选记和关系变化见 02b-8，端点、谓词和候选竞争见本节。尚未证明任意同义改写均可命中。Mira Maintainers 在 B05-07 联验真实整理结果，真实渠道和模型在 B08 隔离部署具备后验证。

#### B05-03 复验 · 多消息、候选竞争与实际入模（2026-12-31）

依据 [DEC-298](../decisions/DEC-298-memory-continuity.md)、[DEC-325](../decisions/DEC-325-role-messages-and-continuity.md)、[P4 准入规则](../design/context_and_memory_design.md)和[同批召回设计](../design/memory-continuity.md)。在 `ce8dd2b` 上含已有改动的工作树，Linux x86_64、GCC 13.3.0、CMake 3.28.3、Debug、kairo 0.7.4。使用隔离部署、受控模型、模拟器、文件事件库和 SQLite。

- [对外多消息](../../tests/m48/m48_memory_recall_acceptance_test.cpp#L171)从 `open + receive` 显式保留一项经历，关闭并重开。阻塞上一轮推理，依次排入甲问组别、乙问城市、甲重复提问。模型收到一条连续前文和按原顺序排列的三条来信。旧临时项退出，当前自我、保留经历、共享世界事实、甲的组别、共享方法、乙的城市和双方关系各出现一次。另一人的检索词没有带出无关属性。关系保留首次命中来信及出向标记。下一次无关来信只带自我和保留经历。
- [决策角色](../../tests/m48/m48_memory_recall_acceptance_test.cpp#L314)在同一批收到两个内部请求。第一条匹配 13 个未到期目标，第二条匹配 1 个。模型最多接收 13 个输入项，两条消息各自的首个目标和共享记忆均实际入模。对外角色没有目标快照，未启动任务。
- [硬水位](../../tests/m4/m4_context_manager_test.cpp#L200)用等成本、不同排名的 24 条记忆复验。原实现先移除了最高排名，新增断言失败。现按选择顺序逆向移除 P4，确认存留项为排名靠前的非空前缀，保留必要输入和未决副作用。

[角色快照](../../src/model/agent_role_runtime_context.cpp#L556)按来源内排名和批内首次命中顺序组装。[完整请求准入](../../src/model/model_context_admission.cpp)再按 token 预算选择。四组对外回归分别将受控 provider 收到的请求号、选择摘要与 `ModelContextAdmitted` 对照。`dropped_items` 仅统计后一步的裁剪。

| 竞争条件 | 模型请求及准入事件断言 |
| --- | --- |
| 快照条数 | 69 项竞争 64 个候选位置，实际 64 项。两位发言人的同名次结果按输入顺序交错，边界只容纳前一项 |
| 快照字节 | 37 个候选含需 JSON 转义的长陈述，合计超过 64 KiB。实际文本不越界，放不下的大项被跳过，后续短项可入模 |
| token | 模型窗口 40,000，43 项参与完整请求准入。模型收到的项数加网关裁剪数恰为 43，估算不超过输入预算。保留与首位命中可见 |
| 模型输入位置 | 上限 17 项，原始消息与工具前文占用的位置先扣除。请求恰好 17 项，受限的召回没有使整轮失败 |

```bash
cmake --build build/debug -j 11
ctest --test-dir build/debug -j 4 --output-on-failure
ctest --test-dir build/debug -R '^mira_m(4_context_manager|48_memory_recall_acceptance)_test$' --repeat until-fail:3 --output-on-failure
python3 tools/check_architecture.py
python3 tools/check_platform_boundary.py
python3 tools/check_docs.py .
git diff HEAD --check
```

最终 Debug 构建成功，全量 CTest **223/223** 通过（62.01 秒）。`mira_m4_context_manager_test` 与 `mira_m48_memory_recall_acceptance_test` 各连续 **3/3** 通过（合计 11.99 秒）。架构检查无新增违规，保留 14 条既有豁免及 1 条可移除的旧基线。平台边界、文档链接与代码块、差异空白检查通过。

- [ ] 本项使用预置记录验证检索、竞争与入模。Mira Maintainers 在 B05-07 串联自然整理、清扫和重开，五个联合场景仍为 **0/5**。B08 在具备隔离渠道和真实模型后补验模型理解及供应商实际计费，当前 token 数为保守估计。

### B05-04 · 时态事实不回退与合格检索续期

2026-12-21，基线 `27ef993` 加本项变更。Linux x86_64、GCC 13.3、CMake 3.28.3、Debug，使用隔离目录与 SQLite；本项只实现存储层语义，不进入 B05-05 的周期遗忘与同源副本清理。

- [记录版本绑定的续期表](../../src/storage/sqlite_memory_store.cpp#L76)以 `(record_id, version)` 保存最后一次合格检索时间。版本更新、状态改变、记录删除或历史版本删除时由 SQLite 触发器清除对应续期，避免新版本继承旧版本的命中时间。
- [有效期限计算](../../src/storage/sqlite_memory_store.cpp#L94)使用“原始记录寿命”从 `recorded_at` 平移到最后一次合格检索时间；没有续期时仍按原始 `recorded_at` 过期。普通查询只对最终返回的记录续期，未因 `max_results`、token budget 或其他筛选返回的候选不续期；只读诊断模式不写续期。
- `find_current_claim`、`lookup_world_fact`、普通查询、双时态查询的存活判断以及 `sweep()` 共用有效期限逻辑。普通当前召回仍只返回活动的当前版本，Superseded 旧事实只在有权限的历史查询中出现，不能回退为当前事实。
- [新增回归测试](../../tests/m48/m48_memory_recall_renewal_test.cpp#L1)覆盖：召回后续期、未召回自然过期、结果上限不续期未返回候选、`sweep()` 不误删已续期记录。

验证命令：

```sh
cmake --build build/debug -j 10
ctest --test-dir build/debug -R 'mira_(m4_|m48_)' --output-on-failure
python3 tools/check_architecture.py
python3 tools/check_docs.py .
git diff HEAD --check
```

以上验证在本项收尾时执行；B05-06、B05-07 未在本项中推进。


### B05-05 · 周期遗忘与同源副本清理（早期组件记录，正式周期见 B05-05k）

> 下列 a 至 i 保留各次验证时的限制。周期清扫已接通，进展见 [B05-05k](#b05-05k)，在线竞争、同源清理和现存缺口见 [B05-05l 至 n](#b05-05l)。

2026-12-21，基线 `16b9012` 加本项变更。Linux x86_64、GCC 13.3、CMake 3.28.3、Debug，使用隔离目录与 SQLite/FileArtifactStore。

- [自然遗忘清理](../../src/storage/sqlite_memory_store.cpp#L3699)在调用 `sweep()` 时扫描有效期已到的 `memory_records`，通过既有 `erase_locked` 路径删除主记录、版本、索引和同源 evidence artifact；清理失败由 savepoint 回滚并计数，下一轮可重试。
- [自然遗忘写入屏障](../../src/context/memory_consolidation.cpp#L359)在冲突检查和 mutation 生成前核对显式 `expires_at` 或该记忆类型的默认期限。迟到事件、持久 selection 和重开恢复中的过期候选返回 `natural-expiry`，不能重新创建已遗忘记录；Mira 自我记忆按其独立生命周期处理。
- [selection 恢复](../../src/context/memory_agent_selection.cpp#L298)复用同一 `consolidate_bound` 路径，因此过期项会被拒绝而有效项仍可继续；selection 只有在所有可处理项完成后才结清，证据缺失仍保持 pending，不把失败伪装成已清理。
- [projection 恢复](../../src/context/memory_agent_artifacts.cpp#L90)只恢复压缩历史 artifact 的登记，不将其作为 memory record 重新写回或绕过 memory store 的有效期判断；当前没有证据表明该 projection artifact 会被普通 memory recall 直接重新注入。
- 独立目标、承诺和提醒由 goal/commitment store 持有，不属于 `IMemory::sweep()` 的候选；自然遗忘不会删除它们。
- [事件库接线](../../src/host/service_storage.cpp#L52)先恢复 `FileEventStore`，再把使用该实例清理来源正文的操作交给 `SqliteMemoryStore`。记录删除与事件文件重写不是跨存储单事务：SQLite 事务提交前只写入 `memory_pending_event_payload_erasures`，提交后才清理事件正文；失败返回可见错误并保留待处理行，下一次 `compact()`/`sweep()` 重试。这样不会在 SQLite 回滚后误删事件正文，也不会静默报告已清理。
- [事件 payload 清理](../../src/storage/event_store.cpp#L750)只清除不再被任何 live memory record 引用的 `payload.data`；事件 ID、运行/会话 ID、序号、类型、分类和时间等元数据保留，事件仍可定位和恢复，但正文不再可读。FileEventStore 重启后仍恢复为已清理状态；同一事件被多个 memory record 引用时，最后一个记录清除后才进入清理队列。

本项已覆盖事件正文的受控自然清理。仓外复制品、备份和已经被其他系统复制的内容仍不在 Mira 可控清理范围内；本项不承诺安全物理覆写。过期 memory record 在查询路径即时不可见，artifact、主记录和事件 payload 的物理回收需要显式执行 `sweep()`，未由正式服务周期触发。

验证：`mira_m4_consolidation_test`、`mira_m4_retention_sweep_test` 直接通过；新增测试核对事件元数据保留、FileEventStore 重启恢复、同源多记录延迟清理、失败重试语义以及 SQLite memory/event-store 接线。Debug 全量构建已通过；`check_architecture.py`、`check_docs.py` 和 `git diff --check` 均已通过。B05-06、B05-07 未在本项中推进。联合宿主验收仍留给 B05-07。


#### B05-05a · 已结清交付经历遗忘后重开

2026-12-21，基线 `715b4e2` 加本项变更。Linux x86_64、GCC 13.3、CMake 3.28.3、Debug；隔离目录、受控模型和渠道，使用正式 `open + receive`、文件日志、工件库和 SQLite。

- [复现](../../tests/m48/m47_managed_tasks_test.cpp#L299)：完成真实工具调用并关闭服务，只将该交付经历的 SQLite 有效期缩至 1 纳秒，再手动调用正式存储的 `sweep()`。改前原件已擦除，但重开报 `invalid publication preparation`：清扫清空了重建交付状态所需的准备和结果事件。
- [清理](../../src/host/service_retention.cpp#L334)：复用[原清理队列](../../src/storage/sqlite_memory_store.cpp#L3075)，由服务识别不含正文的交付凭据；不改变通用事件库的擦除语义。[外发原件](../../src/host/service_storage.cpp#L218)纳入操作号，避免两个相同内容的操作共用一份工件和擦除标记。旧实验目录不兼容。
- [直接送达](../../tests/m48/m47_managed_tasks_test.cpp#L614)：手动清扫一条经历，核对原件擦除标记。重开后 Bob 的已发历史为空，Alice 原来信仍在；发送仍为 1 次、查证 0 次、推理 2 次，无未结交付或补记。新动作可以再次发布相同正文，历史只见新操作。另验[原件意外缺失](../../tests/m48/m47_managed_tasks_test.cpp#L576)时历史报 `DataLoss`，不假装遗忘。
- [迟到查证](../../tests/m48/m47_managed_tasks_test.cpp#L337)：原约定的已交付状态与操作号仍可恢复；清扫重开后发送仍为 1 次、查证仍为 3 次、决策请求仍为 6 次。

```sh
cmake --build build/debug -j 10
ctest --test-dir build/debug -j 4 --output-on-failure
python3 tools/check_architecture.py
python3 tools/check_docs.py .
git diff --check
```

结果：Debug 全量构建通过，CTest **221/221** 通过（56.67 秒），包括 `mira_m47_managed_tasks_test`、`mira_m46_outward_inbox_test` 和 `mira_m4_retention_sweep_test`。架构检查无新增违规，文档和差异空白检查通过。

- **当时的限制** Mira Maintainers 在启用周期清扫前，继续核对来信、角色注入记录与检查点的同源副本和重开，以及清扫触发容量回收的条件。本项未验证无输入自动清理、未结交付与清扫竞争或真实渠道；真实渠道在 B08 隔离部署具备后验证。B05-07 联合验收仍为 **0/5**。

#### B05-05b · 已结清来信遗忘后不重办

2026-12-21，基线 `37b805c` 加本项变更。Linux x86_64、GCC 13.3、CMake 3.28.3、Debug，隔离目录、模拟环境、受控模型，真实文件日志、工件和 SQLite。

- [复现与对照](../../tests/m48/m47_retention_test.cpp#L150)：`open + receive` 分别接收 Alice 和 Bob 的同号长文，前 5000 字节相同。重开让时间窗口关闭，记忆智能体只选第一件。关闭服务后把该记忆期限缩至 1 纳秒，手动调用正式存储的 `sweep()`。改前清空了注入事件却留下原件，重建待办报 `invalid role input record`。
- [来源核对](../../src/host/service_intake.cpp#L193)复用选记时的受理号及原件摘要，不靠预览匹配。[清扫](../../src/host/service_retention.cpp#L334)先擦原件，再清注入正文。保留不含正文的受理凭据；[重建待办](../../src/host/service_intake.cpp#L337)只把指定原因的擦除视为正常遗忘。首轮回归发现其他原因擦除误改了待办丢件的错误码；修正为[原有的 NotFound](../../tests/m48/m48_role_integration_test.cpp#L456)。另测意外移走文件，历史报 `DataLoss`。
- [重投](../../src/host/service_intake.cpp#L483)：核对原件文件已删除、首次注入已清空、待交接为空；重开后 Alice 的历史为空，受理及进度查询报 `NotFound`，Bob 的全文和进度仍可查。原消息重投复用受理号，不恢复历史、不增加推理；改正文尾部、目的地或引用分别报 `AlreadyExists`。
- [定时回看](../../src/host/service_retention.cpp#L110)：由既有 `send_message` 安排回看。第一次清扫删除记忆记录，但保留待回看的原件。[原队列](../../src/storage/sqlite_memory_store.cpp#L3075)只移除清理已完成的项。重开待提醒送达，第二次清扫无需再删记忆记录即可清掉原件和首次注入。未新增提醒台账、定时器或宿主清扫入口。

```sh
cmake --build build/debug -j 10
ctest --test-dir build/debug -j 4 --output-on-failure
python3 tools/check_architecture.py
python3 tools/check_docs.py .
git diff --check
```

结果：Debug 全量构建通过，CTest **221/221** 通过（58.04 秒），包括 `mira_m47_managed_tasks_test`、`mira_m48_role_integration_test` 和 `mira_m4_retention_sweep_test`。架构检查无新增违规，文档和差异空白检查通过。

- **当时的限制** 本项仅验证已选记来信与已登记回看，未启用周期清扫。Mira Maintainers 在启用前继续核对未选记来信的保留依据、检查点、工具与回看展示副本、未结补记和在线登记回看与清扫的竞争，以及容量触发条件。真实 Mirage 和模型留到 B08 隔离部署；本项不模拟物理掉电。B05-07 联合验收仍为 **0/5**。

#### B05-05c · 回看注入事件不另存来信正文

2026-12-21，基线 `465b029` 加本项变更。Linux x86_64、GCC 13.3、CMake 3.28.3、Debug，隔离目录、受控模型、真实日志与 SQLite。

- [清扫后检查](../../tests/m48/m47_retention_test.cpp#L252)：沿用 05b 的 `open + receive` 场景。改前回看已送达，第二次清扫已擦原件，但 `MiraAgentReminderInjected.detail.text` 仍含预览，新增断言失败。改后核对回看事件只有一条、无 `text`，受理号和原件摘要与首次受理一致；不安排回看的对照组没有该事件。
- [收件箱](../../src/model/loop_support.hpp#L340)只改写回看事件的记录内容，不改变模型输入、首次来信选记或定时器。[回看测试](../../tests/m48/m46_outward_inbox_test.cpp#L678)覆盖长文预览、备注、按号读全文，以及推理时关闭后再次展示短文、只结清一次。

```sh
cmake --build build/debug -j 10
ctest --test-dir build/debug -j 4 --output-on-failure
python3 tools/check_architecture.py
python3 tools/check_docs.py .
git diff --check
```

结果：Debug 全量构建通过，CTest **221/221** 通过（55.64 秒），包括 `mira_m47_managed_tasks_test` 与 `mira_m46_outward_inbox_test`。架构检查无新增违规，文档和差异空白检查通过。

- **当时的限制** 本项不迁移旧实验日志，也不证明所有可恢复副本已清除。Mira Maintainers 在启用周期清扫前须核对[角色检查点](../../src/model/agent_role_runtime_context.cpp#L512)与工具记录、未选记来信、未结补记及在线登记回看的竞争。真实渠道与模型待 B08 隔离部署验证；B05-07 联合验收仍为 **0/5**。

#### B05-05d · 对外角色检查点不再保存来信展示正文

2026-12-21，基线 `00d9381` 加本项变更。Linux x86_64、GCC 13.3、CMake 3.28.3、Debug，隔离目录、受控模型、真实日志、原件库及 SQLite。

- [正式入口回归](../../tests/m48/m47_retention_test.cpp#L150)：改前先送达定时回看，再清扫原件并重开，收到新来信后模型请求仍含已忘预览的标记，新增断言失败。改后检查历次检查点不保存展示正文；同件重投不增加推理；再收新来信时，模型能看到新内容和另一封有效来信的 512 字节预览，不再看到已忘标记。
- [保存](../../src/model/agent_role_runtime_context.cpp#L497)只改历史快照；[恢复](../../src/model/agent_role_runtime_context.cpp#L595)只读最新检查点引用的原件。[收件箱](../../src/model/outward_inbox.cpp#L108)按原有展示形式填回内容，不重新入队，不增加清扫索引。
- [普通批次和分组](../../tests/m48/m46_outward_inbox_test.cpp#L431)：分别排入 3 封和 12 封来信，忽略单条或同源条目，原件仍在。检查点不留短文或分组概览；重开再收件，对比前后实际模型请求，保留的消息展示逐条一致、顺序不变，已忽略的受理号不重新出现。

```sh
cmake --build build/debug -j 10
ctest --test-dir build/debug -j 4 --output-on-failure
python3 tools/check_architecture.py
python3 tools/check_docs.py .
git diff --check
```

结果：Debug 全量构建通过，CTest **221/221** 通过（56.32 秒）。架构检查无新增违规（历史基线 16 项），文档与差异空白检查通过。

- **当时的限制** 本项仅处理对外角色历史的来信展示，不迁移旧实验日志。Mira Maintainers 在启用周期清扫前须核对工具参数及结果、召回候选、在线前文、未选记来信、未结补记和回看登记与清扫的竞争。未做启动性能基准，待有代表性历史负载时测量重开读取成本。真实渠道和模型由 Mira Maintainers 在 B08 隔离部署验证。B05-07 联合验收仍为 **0/5**。

#### B05-05e · 按受理号读过的来信分页不另存正文

2026-12-21，基线 `ded11a7` 加本项变更。Linux x86_64、GCC 13.3、CMake 3.28.3、Debug，隔离目录、受控模型、真实日志、原件库及 SQLite。

- [普通和分组来信](../../tests/m48/m46_outward_inbox_test.cpp#L431)：改前按号读全文后，检查点中仍可找到预览没有的 `end-marker`。[定时回看](../../tests/m48/m47_retention_test.cpp#L150)从偏移 5000 读尾页，清扫原件后，检查点中也仍有 `old-tail`。两项新增断言均在改前失败。
- [对外角色检查点](../../src/model/outward_inbox.cpp#L109)按工具调用号识别按受理号读取的成功结果，不改调用参数和摘要。[两页恢复](../../tests/m48/m46_outward_inbox_test.cpp#L567)在中文字符前分页，读完将模型上下文上限加倍再重开，对比实际模型请求中的两页结果与调用号；检查历次检查点无两页正文。
- [正式入口](../../tests/m48/m47_retention_test.cpp#L227)等待回看轮写完检查点再关闭，核对当轮确实读到尾页。手动清扫后重开，同件重投不增加推理；新输入唤起对外角色时，上一轮读取仍为成功，结果只含 `forgotten` 标记，另一封有效来信仍可见。写回占位后再次重开。

```sh
cmake --build build/debug -j 10
ctest --test-dir build/debug -j 4 --output-on-failure
python3 tools/check_architecture.py
python3 tools/check_docs.py .
git diff --check
```

结果：Debug 全量构建通过，CTest **221/221** 通过（56.23 秒），包括占位再次重开。架构检查无新增违规（历史基线 16 项），文档和差异空白检查通过。

- **当时的限制** 本项不迁移旧实验日志，不启用周期清扫。外发正文见 B05-05f；其余副本与清扫竞争仍待核对。受控模型不代替真实渠道与模型，由 Mira Maintainers 在 B08 隔离部署复验。B05-07 联合验收仍为 **0/5**。

#### B05-05f · 对外角色检查点不另存外发正文

2026-12-21，基线 `78e35c3` 加本项变更。Linux x86_64、GCC 13.3、CMake 3.28.3、Debug，隔离目录、受控模型和渠道、真实日志、原件库及 SQLite。

- 改前两项回归均失败：[对外检查点](../../tests/m48/m46_outward_inbox_test.cpp#L113)仍含 `private-body`，[正式服务日志](../../tests/m48/m47_managed_tasks_test.cpp#L646)仍含 `private-reply`。
- [检查点写入与恢复](../../src/model/outward_inbox.cpp#L147)仅替换 `publish_external` 调用的正文并重算历史摘要。用[本次尝试的操作号](../../src/model/conversation_loop.cpp#L862)定位[准备记录和原件](../../src/host/service_intake.cpp#L267)，不解析错误文字、不调用发布工具。
- [九次调用](../../tests/m48/m46_outward_inbox_test.cpp#L12)覆盖路由歧义、路由缺失、许可拒绝与异常、送达、明确未发及交付未明。重投原件再用新输入唤起，逐笔比较重开前后的调用号、参数与摘要：未准备的两次正文为空，有原件的七次保持原样。发送仍为五次，未明仍为失败回执。
- [正式服务](../../tests/m48/m47_managed_tasks_test.cpp#L614)保留断点补记与同文独立再发的验证，第二次不截断检查点。[手动清扫](../../tests/m48/m47_managed_tasks_test.cpp#L299)后重开并用新消息唤起，实际模型请求不再含旧正文，仍有第二次成功回执及操作号，累计发送两次、渠道查证零次。

```sh
cmake --build build/debug -j 10
ctest --test-dir build/debug -j 4 --output-on-failure
python3 tools/check_architecture.py
python3 tools/check_docs.py .
git diff --check
```

结果：Debug 全量构建通过，CTest **221/221** 通过（55.71 秒）。架构检查无新增违规（历史基线 16 项），文档和差异空白检查通过。

- **当时的限制** 本项不迁移旧实验日志，不启用周期清扫。启用前由 Mira Maintainers 核对其他工具、召回候选、在线前文、未选记来信、未结补记和回看与清扫的竞争。真实模型与渠道由 Mira Maintainers 在 B08 隔离部署复验。B05-07 联合验收仍为 **0/5**。

#### B05-05g · 记忆候选与主动检索回执不在角色检查点另存正文

2026-12-21，基线 `41d7a5f` 加本项变更。Linux x86_64、GCC 13.3、CMake 3.28.3、Debug，隔离目录、受控模型、正式 `open + receive`、文件事件库与 SQLite。受控脚本按[稳定记录标识](../../tests/m48/m46_social_memory_recall_test.cpp#L44)构造 `context_retain` 调用，验证保留与恢复行为，不代表真实模型已能自主发现自动召回项的标识。

- 改前复现：[主动查询并保留](../../tests/m48/m46_social_memory_recall_test.cpp#L195)后关闭，手动清扫确认删除一条，重开用无关消息唤起，完整模型请求仍含仅记忆记录中出现的 `violet713`。旧工作集和主动查询回执各有一份正文。
- [检查点](../../src/model/agent_role_runtime_context.cpp#L553)跳过来自记忆库的候选，主动保留项只持有原范围、记录号和必要的来信引用；[主动查询回执](../../src/model/agent_role_runtime_context.cpp#L42)保留工具配对和命中标识。每个[新消息批次](../../src/model/agent_role_runtime_context.cpp#L83)复用记忆检索核对保留项，不使用可读过期行的审计 `get()`，也不重放原查询。
- [普通记录](../../tests/m48/m46_social_memory_recall_test.cpp#L213)核对当轮可读，重开后未再次匹配仍有有效保留项，续期时间未改变。分别模拟到期未扫、到期已扫；再次重开的完整请求没有旧正文，仍有命中标识，逐笔检查角色检查点均无该正文。
- [社会属性](../../tests/m48/m46_social_memory_recall_test.cpp#L131)核对保留的 `cobalt` 在其他来源的无关输入下仍可用。写入同对象同字段的新断言后，旧记录不再作为当前值恢复；无关消息也不自动召回新值。沿用[先选当前断言、再核对记录号](../../src/storage/sqlite_memory_store.cpp#L1921)的顺序。

```sh
cmake --build build/debug -j 10
ctest --test-dir build/debug -j 4 --output-on-failure
python3 tools/check_architecture.py
python3 tools/check_docs.py .
git diff --check
```

结果：Debug 全量构建通过；`mira_m46_social_memory_recall_test` 单独复验通过，完整 CTest **221/221** 通过（55.89 秒）。架构检查无新增违规（存量基线 16 项），文档及差异检查通过。

- **当时的限制** 不迁移旧实验日志，未启用周期清扫。自动清扫前由 Mira Maintainers 核对在线前文（包括当轮工具回执）、其他工具及模型另行复述、未选记来信、未结补记和回看与清扫的竞争。尚无代表性大工作集，逐条核对成本待具备负载后测量；真实模型和渠道由 Mira Maintainers 在 B08 隔离部署复验。B05-07 联合验收仍为 **0/5**。

#### B05-05h · 连续运行时不从已结算的检索回执读回过期正文

2026-12-21，基线 `55f59f1` 加本项变更。Linux x86_64、GCC 13.3、CMake 3.28.3、Debug，受控模型、隔离目录、文件事件库、SQLite 与正式 `open + receive`。

- 改前复现：只打开一次服务，[连续三次来信](../../tests/m48/m46_social_memory_recall_test.cpp#L195)。第一轮查询并保留，第二轮无关输入仍能使用有效记忆。等待续期后的完整 3 秒寿命过去，第三轮完整请求仍含仅记忆中出现的 `violet713`。服务独占 SQLite，在线场景等自然到期，不在运行时改库或手动清扫。
- 原因：05g 在检查点副本上去掉回执正文，但[下一次运行](../../src/model/agent_role_runtime.cpp#L932)仍直接使用角色的在线历史。[结算时](../../src/model/agent_role_runtime_context.cpp#L546)对在线历史复用同一处理，再复制检查点；结算前只处理副本，不新增检索或定时器。
- [逐次核对五份模型请求](../../tests/m48/m46_social_memory_recall_test.cpp#L257)：首次输入无正文；检索后和保留后两次工具续推均能读取正文。随后两次来信的旧回执只含同一命中标识。有效保留项仍入模，过期后完整请求不再含该正文，首条来信 `opening753` 仍在。保留重开未扫与重开已扫两组对照。

```sh
cmake --build build/debug -j 10
ctest --test-dir build/debug -j 4 --output-on-failure
python3 tools/check_architecture.py
python3 tools/check_docs.py .
git diff --check
```

结果：Debug 全量构建通过，CTest **221/221** 通过（58.21 秒），其中 `mira_m46_social_memory_recall_test` 通过（4.82 秒）。架构检查无新增违规（历史基线 16 项），文档和差异检查通过。

- **当时的限制** 仅验证受控对外角色跨运行的主动检索回执，不代表运行中途即时撤回已交给模型的内容。Mira Maintainers 在启用周期清扫前仍须核对在线来信、已读分页、外发参数、其他工具及模型复述、未选记来信、未结补记和回看与清扫竞争。真实模型和渠道待 B08 隔离部署复验。B05-07 联合验收仍为 **0/5**。

#### B05-05i · 连续运行时按已擦除的原件更新对外前文

2026-12-21，基线 `eb9523d` 加本项变更。Linux x86_64、GCC 13.3、CMake 3.28.3、Debug。隔离目录、受控模型与渠道，使用同一 `ServiceStorage`、`ServiceAgents` 和 `MiraRuntime`，不重启。测试直接触发已有清理操作，不代表服务已定期清扫。

- 改前[复现](../../tests/m48/m46_outward_inbox_test.cpp#L867)：第一封长来信只展示开头，模型从偏移 5000 读尾页，再发布一次。调用 `erase_memory_payloads` 擦除来信后，第二次运行的完整请求仍含 `preview713` 和 `page942`；按操作号擦除交付记忆及其证据后，第三次运行仍含 `outbound381`。检查点虽然不写这些正文，在线运行却直接复用内存中的历史。
- [服务装配](../../src/host/service_intake.cpp#L259)只比较已恢复工件库中擦除标记的数量。发现变化后，[对外角色](../../src/model/agent_role_runtime.cpp#L1000)在取新消息前复用 05d–05f 的核对逻辑，不新增清扫任务、历史索引或宿主调用。原件缺失不能仅凭计数判断为遗忘。
- [改后对照](../../tests/m48/m46_outward_inbox_test.cpp#L930)：同一实例三次收件、五次推理。第一轮工具续推可见三个标记；第二轮预览和尾页消失，页结果显示 `forgotten`，外发正文仍在；第三轮三个标记均消失，保留另一条有效来信、前次回答和交付操作号。渠道只发送一次。
- [异常对照](../../tests/m48/m46_outward_inbox_test.cpp#L910)：来信擦除原因与预期不符时，角色报告 `DataLoss`，不再发起推理。已受理的新来信仍是唯一待处理项。

```sh
cmake --build build/debug -j 10
ctest --test-dir build/debug -j 4 --output-on-failure
python3 tools/check_architecture.py
python3 tools/check_docs.py .
git diff --check
```

结果：Debug 全量构建通过，CTest **221/221** 通过（56.82 秒），其中 `mira_m46_outward_inbox_test` 通过（6.08 秒）。架构检查无新增违规（历史基线 16 项），文档和差异检查通过。

- **当时的限制** 本项不处理正在进行的工具交换中的即时撤回，也不迁移旧实验日志。Mira Maintainers 在启用周期清扫前仍须核对未选记来信、未结补记、回看登记与清扫竞争及其他工具和模型复述的处理范围。有代表性长历史后再测核对成本；真实模型和渠道待 B08 隔离部署复验。B05-07 联合验收仍为 **0/5**。

### B05-06 · 容量管理与低重要性记忆清理（组件记录，联合验收待办）

2026-12-21，基线 `ff16d9b` 加本项变更。Linux x86_64、GCC 13.3、CMake 3.28.3、Debug，使用隔离目录、SQLite 和受控记忆数据；本项只完成 SQLite memory store 的容量治理，不推进 B05-07 的正式服务联合重跑。

- [容量快照](../../src/storage/memory_capacity_vfs.cpp#L254)以 SQLite 主库、WAL、SHM 和 rollback journal 四类文件的实际字节总和作为预算依据，不以事件数、记录数或索引条数替代。ArtifactStore、EventStore、目录项和文件系统块/目录开销不在这个预算内。
- `SqliteMemoryStore::apply()` 在接纳新 mutation 前自动尝试回收，不增加宿主清理入口。触发后按已持久化的重要性升序、记录时间升序和 ID 升序选择候选，当时缺失或非法重要性按中性值处理（已由 [B05-06b](#b05-06b) 替代）；目标为预算的 70%，并在清理事务及 WAL checkpoint 后重新测量。
- 容量回收复用 `purge_record()`，同时清理主记录、版本、FTS、embedding、artifact 引用以及不再被任何 live memory provenance 引用的事件 payload。保护中的 `memory_scope_holds`、`memory_pending_guarded_erasures` 和必要补记资料不会直接成为候选。
- 新建容量受限数据库设置 `auto_vacuum=FULL`，避免回收依赖额外的整库临时 `VACUUM` 文件。已存在的非 `FULL` auto-vacuum 数据库不盲删：容量回收明确报告 `blocked`，写入返回 `ResourceExhausted`，原有记忆保持不变，等待迁移或明确处理。
- `MemoryCompactionResult` 暴露是否触发、是否阻塞、回收条数、回收前后字节数和目标字节数。删除失败、无法达到目标或没有安全候选均保持可见并允许后续重试。

新增/更新回归覆盖：低重要性优先、高重要性保留、四类文件字节求和、清理后回落至预算 70%、重启后读取、独占 owner、过小预算拒绝、已超预算旧库不截断、scope hold 全保护时的明确阻塞，以及非 `FULL auto_vacuum` 旧库的明确阻塞。`mira_m31_memory_capacity_test` 当前 **322/322** 通过。

验证命令与结果：`cmake --build build/debug -j 10` 通过；`ctest --test-dir build/debug -R 'mira_m31_memory_capacity_test' --output-on-failure` 通过；`python3 tools/check_architecture.py`、`python3 tools/check_docs.py .` 和 `git diff HEAD --check` 通过。补跑 `mira_(m4_|m30_|m31_|m48_)` 共 55 项时 54 项通过，`mira_m48_agent_architecture_test` 在 `tests/m48/m48_agent_architecture_test.cpp:821`、`:1022` 失败；该测试和失败位置不涉及本项修改文件，未将其作为 B05-06 的容量验收证据，也未在本项中扩展为新的修复任务。

B05-06 的容量测试是 S09 的组件证据，不等同于 B05-07 的正式服务联合验收；ArtifactStore/EventStore 的全局配额、真实 Mirage 部署、物理掉电和仓外副本清理仍未在本项中验证。

#### P0-1 · 自我记忆不得被普通容量回收淘汰

2026-12-21，按已复现问题重新打开 B05-06。改前证据来自容量回收候选查询：
[`reclaim_capacity()`](../../src/storage/sqlite_memory_store.cpp#L3357)只按 `importance`、`recorded_at` 和 ID 排序，未排除 Mira 的当前自我记忆；因此一个重要性较低的 `Agent/mira` `Preference` 记录会和普通 episode 一样成为候选。

- 修复不新增存储设施，也不改变容量预算或清理目标；候选查询排除 `kind = 'preference'`、`scope_kind = 'agent'`、`subject_id = 'mira'` 的当前自我记录，使自我状态继续由现有记忆记录承载。
- [容量回归](../../tests/m31/sqlite_memory_capacity_test.cpp#L130)在跨 scope 的低重要性数据填充后写入重要性为 `0.0` 的合法 Mira 自我记忆，再触发容量回收，验证记录仍可读取、仍满足 `is_self_memory()`，重启后仍可读取；普通低重要性记录仍被优先清理，高重要性记录仍保留。
- 改后验证：`mira_m31_memory_capacity_test` **352/352** 通过；本次只完成 P0-1，容量提前淘汰/回收停止条件（P0-2）仍待处理。

本项尚未关闭 B05-06。


### B05-07 · 受控联合复验（In Progress）

2026-12-21，基线 `3bfd9be`，Linux x86_64、GCC 13.3、CMake Debug、隔离测试数据。首轮只做受控验证，不接入 Mirage，不把组件测试冒充唯一 `open + receive` 的完整服务验收。

执行命令：

```sh
cmake --build build/debug -j 10
ctest --test-dir build/debug --output-on-failure -R \
  'mira_(m46_social_memory_recall_test|m30_conversation_index_test|m47_managed_tasks_test|m48_role_memory_recording_test|m30_social_erasure_recovery_test|m48_role_memory_time_window_test|m30_world_fact_test|m31_memory_capacity_test)$'
```

首轮结果如下：

| 场景 | 入口/证据 | 结果 | 限制或阻塞 |
| --- | --- | --- | --- |
| 历史与统一召回 | `mira_m46_social_memory_recall_test`、`mira_m30_conversation_index_test` | 通过（2/2） | 首轮社会召回来源无法区分；已换用不含答案的来信复验，见 B05-03 |
| 补记与重开 | `mira_m48_role_memory_recording_test`、`mira_m47_managed_tasks_test` | 通过（2/2，修复后重跑） | 首轮失败根因是运行中的角色 loop 阻止上下文代际更新，排队消息继续使用旧代际；初修后两个断言恢复通过，后续顺序修正见 B05-07a |
| 擦除恢复 | `mira_m30_social_erasure_recovery_test` | 通过（1/1） | 这是存储/恢复路径测试，尚非完整 `open + receive` 服务联合证据 |
| 时态事实与时间窗口 | `mira_m48_role_memory_time_window_test`、`mira_m30_world_fact_test` | 通过（2/2） | 尚未在正式服务中覆盖停机跨窗、迟到更正和全部来源对照 |
| 容量回收 | `mira_m31_memory_capacity_test` | 通过（1/1） | 仅证明 SQLite memory store；ArtifactStore、EventStore、目录和全局文件系统配额仍未纳入联合验收 |

首轮修复 `6894b35` 延迟了代际切换，但没有一起延迟检索。自我记忆由装配时单独读取，因而该测试通过不能证明普通召回的候选仍然存在。后续全量回归暴露的三项失败见 B05-07a。

修复后上述受控测试 **8/8** 通过，B05-07 联合验收仍为 **0/5**：擦除、时态和容量仍含组件级而非完整服务证据。真实 Mirage、真实渠道、真实模型、物理掉电和仓外副本清理仍未执行，不能把本轮结果写成五场景完成。

### B05-07a · 修正排队消息的记忆召回顺序

2026-12-21，基线 `6894b35`，Linux x86_64、GCC 13.3、CMake Debug，隔离数据、受控模型。基线全量 218/221；重开后查明的交付经历、任务记忆和连续对话的环境事实均在模型请求中缺失。

- 原因：内联消息在入队前检索，持久原件在读取预览时检索，随后才切换代际，把刚召回的候选一起删掉。
- [收件箱](../../src/model/loop_support.hpp#L307)将原件 ID 与实际消息一起交给[本轮请求](../../src/model/conversation_loop.cpp#L554)。[角色](../../src/model/agent_role_runtime.cpp#L927)在非空批次上切换一次，再逐条检索；删除待切换标志和重复清理分支。不改原件确认、提醒优先级和连续历史归属。
- [排队回归](../../tests/m48/m48_agent_architecture_test.cpp#L909)阻塞第一轮模型输出，再排入两条消息。释放前只有首次检索；下一轮不带上批临时候选，两条新消息各自召回的不同事实均只出现一次。保留原有历史、显式移除与后续重召回断言。

复验命令：

```sh
cmake --build build/debug -j 10
ctest --test-dir build/debug -R '^mira_m48_agent_architecture_test$' --repeat until-fail:5 --output-on-failure
ctest --test-dir build/debug -j 4 -R 'm46|m47|m48|conversation_loop' --output-on-failure
ctest --test-dir build/debug -j 4 --output-on-failure
python3 tools/check_architecture.py
python3 tools/check_docs.py .
git diff --check
```

验证结果：Debug 构建通过，角色架构测试连续 **5/5**，相关目标 **15/15**，全量 **221/221**（56.10 秒）。原三个失败目标 `mira_m46_outward_inbox_test`、`mira_m46_managed_service_test`、`mira_m48_agent_architecture_test` 和上轮自我记忆 `mira_m47_managed_tasks_test` 均通过。架构、文档、差异检查通过。

- [ ] B05-07 联合验收仍为 **0/5**。本项只修正批次顺序，不证明各类检索器都能命中。B05-03 后续已用不同于输入的社会属性值、多消息和容量竞争对照实际模型请求。真实模型和渠道留待 B08 隔离部署具备后验证。

### 2026-12-31 · B05-01c、05j、06a 三项 P1 回归

基线 `ce8dd2b` 加本地工作树，包含未提交的服务周期清扫、任务 Record、SQLite 回收与回归文件。Linux x86_64、GCC 13.3、CMake 3.28.3、Kairo 0.7.4、Debug，使用隔离目录、受控模型、模拟环境、真实 SQLite 和文件事件库。

| 工作项 | 修复前复现 | 修复与验收 |
| --- | --- | --- |
| B05-01c · [DEC-331 §25](../decisions/DEC-331-memory-consolidation-lifecycle.md) | 默认角色时间扫描关闭，模型返回无效选记后出现延期事件，5 秒内没有 Record 完成事件 | [唯一入口](../../tests/m48/m47_managed_tasks_test.cpp#L9)在无新输入下经同一 Kairo 维护定时器重试。任务只结算一次，任务模型调用数不变，恢复的指定经历仅一项、版本 1。独立确定性经历仍可共存。另验[成功后释放绑定](../../tests/m48/m48_memory_multi_source_recording_test.cpp#L119) |
| B05-05j · [DEC-298](../decisions/DEC-298-memory-continuity.md) | 构造原件已擦除、事件还未清理的中断状态，重开后清扫跳过，仓外复现的注入事件仍含来信正文，载荷 574 字节 | [多次注入](../../tests/m48/m47_retention_test.cpp#L317)检查每次 Record 均完成后才可删除。匹配的遗忘标记可补删，两条注入载荷均清空，再扫计数 0。其他原因返回 DataLoss 并保留证据。仓外同场景复测清理 1 件，残留 0 字节 |
| B05-06a · [DEC-116](../decisions/DEC-116-bounded-sqlite-memory-files.md) | 2,097,152 字节预算、262,144 字节预留，在回收提交后实测超限。仓外 VFS 采样达到 2,653,088 字节。增加零预留拒写用例后还发现旧库无法重开 | [回收回调](../../tests/m31/sqlite_memory_capacity_test.cpp#L159)独立统计四文件长度，检查不超过预算且被报告峰值覆盖。仓外同场景复测最大样本和当时峰值均为 2,064,024 字节。[零预留](../../tests/m31/sqlite_memory_capacity_test.cpp#L133)超大写入返回 ResourceExhausted，旧记录可读，重开后原操作仍幂等。容量测试单独连续 10 次通过，每次 457 项检查 |

仓外采样只在 `MemoryCapacityVfs::Impl::scan` 记录四文件总长度和当前峰值，单跑低重要性回收场景，排除刻意扩大旧库的负向用例。峰值取自这次运行，验收按实际配置上限判断。常规回归无需插桩。

复验命令如下，测试在同一份 Debug 构建上执行。

```sh
cmake --preset debug
cmake --build build/debug -j 8
ctest --test-dir build/debug -j 4 --output-on-failure
for n in $(seq 1 10); do build/debug/tests/mira_m31_memory_capacity_test || exit 1; done
for n in 1 2 3; do
    for name in mira_m47_managed_tasks_test mira_m47_retention_test mira_m48_memory_multi_source_recording_test; do
        "build/debug/tests/$name" || exit 1
    done
done
python3 tools/check_architecture.py
python3 tools/check_platform_boundary.py
python3 tools/check_docs.py .
git diff HEAD --check
```

结果：Debug 构建通过。全量 CTest **220/220** 通过（58.02 秒），三个任务、遗忘和多来源回归目标各连续通过 3 次。架构检查无新增违规，仍有 14 条存量豁免和 1 条可移除的旧基线。平台边界、文档链接、围栏、标题层级和差异空白检查通过。B05-01c、05j、06a 在上述范围关闭。

- [ ] B05-07 的 S02、S04、S07、S08、S09 正式服务联合验收仍为 **0/5**。Mira Maintainers 待容量评分与完整 S09 的联验条件齐备后，在同一候选版本从唯一入口复验。周期清扫取消与宿主期限见 B05-05k。
- [ ] 本轮用可重建的中断状态和受控模型验证，不覆盖物理掉电、尚未持久选记的失败绑定跨进程恢复、Windows、Android、真实模型或渠道。Mira Maintainers 在可控断电和进程故障注入环境补跑恢复矩阵，B07 具备目标工具链和设备后补跑平台门禁，B08 与 Mirage 集成者在隔离部署具备后复验真实模型及渠道。

## B05-05k

2026-12-31 · Mira Maintainers · [DEC-298](../decisions/DEC-298-memory-continuity.md) · [运行边界](../design/memory-continuity.md#7-运行边界与后续验收)

原清扫在收件锁内遍历整段受理历史，嵌套查询未检查停止请求，关闭监督器还可能独立等待 10 秒。改为在已提交记录上逐页核对，周期任务独占游标，未完成记录不推进。停止后保留在途操作的依赖，下次关闭继续收敛。

| 回归 | 核对内容 |
| --- | --- |
| [来信清扫](../../tests/m48/m47_retention_test.cpp) | 持有收件锁时，Executor 中的扫描仍能进入嵌套检查并取消。过期和取消均保留正文及游标，重试按凭据清理。129 项受理记录分两轮到尾并回绕 |
| [记忆监督器](../../tests/m4/m4_supervisor_test.cpp) | 用阻塞中的全局清扫占住在途名额，立即到期的关闭报告未收敛，释放后任务看到取消，第二次关闭完成 |
| [SQLite 清扫](../../tests/m4/m4_retention_sweep_test.cpp) | 取消或零预算不越界删除。提交后在事件擦除回调取消，下轮不重复删除记忆，补清事件正文 |

在 `ce8dd2b` 工作树使用 Linux x86_64、GCC 13.3.0、CMake 3.28.3、Debug、仓内 kairo 和受控模型。沿用上一节全量构建与检查命令，定向复验如下。

```sh
ctest --test-dir build/debug -R '^mira_(m47_retention|m4_supervisor|m4_retention_sweep)_test$' --output-on-failure
ctest --test-dir build/debug --repeat until-fail:3 -j 3 -R '^mira_(m48_role_memory_recording|m4_supervisor|workflow_handoff|m47_retention)_test$' --output-on-failure
```

首次全量回归中，[历史窗口测试](../../tests/m48/m48_role_memory_recording_test.cpp)在第 130 次结算通知后抢先检查尾事件。改为等待尾事件写入并持锁核对已记录页。最终合并工作树 Debug 构建及 **221/221** 项通过（59.58 秒），清扫定向 3 项通过。另对监督器、来信清扫、历史窗口与流程交接各连续复验 3 次，均通过。架构无新增违规，14 条存量豁免及 1 条过期记录保持原样。平台边界、文档及差异空白检查通过。

B05-07 仍为 0/5。未测大规模历史吞吐、单次 I/O 最坏时延及物理掉电。Mira Maintainers 在长历史、并发写入及可控故障注入环境具备时补跑，不据本次协作取消用例承诺硬实时关闭。

## B05-05l

2026-12-31 · Mira Maintainers · [DEC-298](../decisions/DEC-298-memory-continuity.md) · [记忆连续性](../design/memory-continuity.md)

**在线回看与清扫。** 原来工具先读取来信，随后才在角色运行时登记预约。清扫可以在两步之间删除原件。现在[登记](../../src/model/agent_role_runtime.cpp#L568)覆盖原件核对到预约持久化。[清扫](../../src/host/service_retention.cpp#L334)在锁外核对预约、送达和关联注入，失效前再次检查登记代次，遇到竞争暂缓本件。普通收件无需等待清扫遍历日志。

- [受控交错](../../tests/m48/m47_retention_test.cpp#L24)在清扫已读取回看快照后放行真实工具调用，读到原件时暂停。此时另一次 SQLite 清扫返回未删除。预约落盘后，使用旧快照的清扫仍不能删除。重开再次清扫，待送预约仍能读取原件。
- [周期清扫先完成](../../tests/m48/m47_retention_test.cpp#L105)从正式服务接收来信，等待周期清理后在同一服务请求回看。工具失败，无新增预约，下一次模型请求没有旧来信正文。已登记回看送达后再清理的对照见[回看重开](../../tests/m48/m47_retention_test.cpp#L150)。

## B05-05m

**同源注入与迟到写入。** 原来选记过期按单个引用事件处理，未选记清扫则把引用查询和删除分开。现在两条路径在[SQLite 所有者](../../src/storage/sqlite_memory_store.cpp)的同一次工作中，按受理号、完整摘要核对[全部注入](../../src/host/service_retention.cpp#L159)。任一回合未结算、Record 水位不足或引用仍有效就保留。先标记原件失效，后清注入正文，保留无原文的恢复凭据。

[同源回归](../../tests/m48/m47_retention_test.cpp#L317)使用一件来信、三个注入事件，其中一个从未被记忆引用。第一条记忆到期后，另一回合尚未完成 Record，原件仍在。Record 完成后另一条有效记忆继续保护全部注入。关闭后调整最后一条记忆的到期时间，重开由选记清扫清空三份载荷。仅有遗忘凭据时和载荷已清空时，旧来源改用新记录号写入均返回 `PermissionDenied`。无关删除标记返回 `DataLoss`，保留现场。[在线前文回归](../../tests/m48/m46_outward_inbox_test.cpp)沿用同一存储入口，检查已读分页、来信和外发正文。

## B05-05n

**交付补记中断。** 交付经历写成后到补记回执落盘前，恢复还要读原件。[自动回收](../../src/host/service_retention.cpp#L252)逐一匹配操作、确定结果和补记回执。[交付回归](../../tests/m48/m47_managed_tasks_test.cpp#L614)保留 SQLite 写入，将事件日志截到工具结果，离线提前到期。此时清扫删除 0 件、报告待处理，仍可读取原件。正式服务重开完成补记，总发送 1 次、查证 0 次。随后清扫删除 1 件，重开不重发。同文的另一笔交付按自己的操作号处理。

[容量压力对照](../../tests/m48/m47_managed_tasks_test.cpp#L270)在补记未结时将 SQLite 文件上限设为 2 MiB，连续写入较高重要性的经历。主库已超过回收目标，当时触发写入拒绝 `ResourceExhausted`。自 [B05-06b](#b05-06b) 起，跳过受保护的外发项，普通经历可回收时继续接纳写入。两个版本的准入峰值均未超过硬上限。检查外发原件仍可读，待补记恰为 1 条。随后恢复原部署预算再重开。本项不验证容量评分排序的完整性。

### 验证与未覆盖范围

基线 `ce8dd2b` 加当前工作树，Linux x86_64、GCC 13.3.0、CMake 3.28.3、Debug、仓内 kairo 0.7.4，隔离部署、受控模型与渠道。复验命令如下。

```sh
cmake --preset debug
cmake --build build/debug -j 11
ctest --test-dir build/debug -j 4 --output-on-failure
ctest --test-dir build/debug -j 3 --repeat until-fail:3 -R '^mira_m(47_retention|47_managed_tasks|46_outward_inbox|48_memory_changes|4_retention_sweep)_test$' --output-on-failure
python3 tools/check_architecture.py
python3 tools/check_platform_boundary.py
python3 tools/check_docs.py .
git diff HEAD --check
```

最终 Debug 构建成功，CTest **223/223** 通过（61.57 秒）。来信清扫、交付恢复、对外收件、记忆变化与 SQLite 清扫共 5 组各连续通过 3 次（15 次执行，38.97 秒）。架构检查无新增违规，14 条存量豁免及 1 条过期基线记录维持原状。平台边界、文档链接与代码块、差异空白检查通过。

同源偏好、独立提醒与索引重建已在 [B05-05o 至 q](#b05-05o) 续验。多个受保护和可淘汰事项并存时的容量选择由 Mira Maintainers 在 B05-06 补验。当前只按可追溯来源核对，未覆盖其他工具或模型另行复述、旧实验日志迁移、仓外备份及物理掉电。不撤回已交给模型的请求。待可控中断、容量和长历史样本齐备后，从正式服务复验。真实模型和渠道待 B08 隔离部署具备后由 Mira Maintainers 与 Mirage 集成者补跑。B05-07 的 S02、S04、S07、S08、S09 联合验收仍为 **0/5**。

## B05-05o

2026-12-31 · Mira Maintainers · [DEC-298](../decisions/DEC-298-memory-continuity.md) · [清理顺序](../design/memory-continuity.md#自述偏好与独立提醒的清理顺序)

**同一来信中的自述偏好与订餐提醒。** [联合回归](../../tests/m48/m48_preference_retention_test.cpp#L125)从 `ManagedConversation::open + receive` 接收一封来信。对外角色只转交订餐事项，决策角色建立有期限的约定。窗口整理把口味选为自述社会属性，同时产生一条措辞不同的经历摘要。社会属性没有默认期限，测试在服务关闭后使用受信的单项擦除请求，明确范围、记录号、预期版本和操作号。没有通过聊天命令或伪造 TTL 删除社会属性。

- [原件与派生经历](../../src/storage/sqlite_memory_store.cpp#L2842)按选记变更凭据、[自述首条引用和受理摘要](../../src/host/service_retention.cpp#L223)核对。错误版本被拒且原件可读。正确版本擦除目标和同源选记经历。不同来源的对照记录仍可检索。
- 独立提醒使用原约定号及版本交付一次并履行，重开不重发。口味是必要条件时，受控角色查不到依据，通知决策重新核对。无交付准备、无任务启动、发送 0 次。目标保持待处理，标题、版本和原到期时间均不变。
- 首次对照尝试清空一次性约定的到期时间，工具拒绝。一次性提醒要求有到期时间，跳过周期计划某一期的语义不适用。改为核对本次不执行、不擅自改约。判断必要条件由受控模型给出，不声称可自动识别任意自然语言依赖或阻止不遵守约定的模型。

## B05-05p

**交换擦除、补记及索引重建顺序。** 之前单项擦除只处理目标记录，未清共同原话与选记摘要。来信载荷清空后，选记恢复也会把该项当成永久缺证。现在 [SQLite 1.16](../design/context_and_memory_design.md#164-保留期清扫retention-sweep) 在同一次提交中登记待清理来源，[恢复](../../src/context/memory_agent_selection.cpp#L212)区分明确清空和缺证。

| 顺序 | 核对结果 |
| --- | --- |
| 补记先完成 | 在模型请求中确认摘要可见，主动保留它并写出检查点。重建 FTS5 后擦除，再次重建并重开。历史、事件正文、版本、主动查询回执和后续完整对外模型请求均无旧口味及摘要 |
| 擦除先于补写 | 触发器只拒绝摘要写入，确认临时选记仍含摘要。占住回看登记锁，擦除返回 `Pending`，旧来源在事件正文尚在时换号写回已被拒绝。重开补清，原操作重试返回幂等完成。正式服务恢复选记不追加模型调用，临时工件已清除 |
| 重建与新证据 | 实际执行 FTS5 `rebuild`，旧摘要匹配 0 条、独立对照匹配 1 条。直接注入的旧向量条目被清除，向旧记录重写向量失败，独立记录能重建向量。普通经历不自动生成向量。新受理号下相同自述可重新学得，记录号和来源均变化，旧记录仍不可读 |

## B05-05q

**选记工件恢复。** [控制分区](../../src/context/memory_agent_selection.cpp#L135)在写入前记录预计描述符，清理确认后追加无正文回执。[两个中断点](../../tests/m48/m48_preference_retention_test.cpp#L71)在真实文件库中构造写成但未登记、结清但未删除的持久状态。首次重开检查两份工件均已擦除且无法读出，第二次重开不再追加清理回执。两次都不调用模型。已正式登记、未结清的正常选记仍走原恢复路径，缺证对照见[跨来源补记](../../tests/m48/m48_memory_multi_source_recording_test.cpp)。

### B05-05o 至 q 验证与边界

基线 `ce8dd2b` 加当前工作树。Linux x86_64、GCC 13.3.0、CMake 3.28.3、Debug、仓内 kairo 0.7.4。使用隔离数据目录、SQLite、文件工件库、受控模型与受控渠道。

```sh
cmake --preset debug
cmake --build build/debug -j 11
ctest --test-dir build/debug -j 4 --output-on-failure
ctest --test-dir build/debug -j 3 --repeat until-fail:3 -R '^mira_m(48_preference_retention|48_role_memory_recording|48_memory_multi_source_recording|47_retention|46_social_memory_recall|31_memory_capacity|30_record_erasure|4_store_open|4_memory_lexical|4_retention_sweep)_test$' --output-on-failure
python3 tools/check_architecture.py
python3 tools/check_platform_boundary.py
python3 tools/check_docs.py .
git diff HEAD --check
```

最终 Debug 构建成功。CTest **224/224** 通过（64.18 秒），10 组定向回归各连续通过 3 次（30 次执行，26.80 秒）。[打开与升级](../../tests/m4/m4_store_open_test.cpp)核对旧库升级和失败回滚，[词法索引](../../tests/m4/m4_memory_lexical_test.cpp)核对迁移后索引内容。架构检查无新增违规，14 条存量豁免和 1 条过期基线记录维持原状。平台边界、文档链接与代码块、差异空白检查通过。

B05-05 的受控分项覆盖已完成。B05-07 仍为 **0/5**，须由 Mira Maintainers 在 B05-06 容量条件具备后，用同一候选版本从正式服务统一复验 S02、S04、S07、S08、S09。此处验证可追溯的来信和选记副本，未执行物理掉电、旧版无登记孤件迁移、任意复述识别或仓外备份清除。Mira Maintainers 待可控掉电环境和历史样本具备时核对前两项。真实模型理解、真实渠道与仓外留存由 Mira Maintainers 和 Mirage 集成者在 B08 隔离部署中复核。

## B05-06b

2026-12-31，基线 `ce8dd2b` 加当前工作区。Mira Maintainers 根据 [S09](../design/implementation-sequence.md)、[记忆连续性 §6](../design/memory-continuity.md) 和 [DEC-116](../decisions/DEC-116-bounded-sqlite-memory-files.md) 核对容量回收。下列 06b 至 d 共用本轮验证环境。

- [x] [候选与停止条件](../../src/storage/sqlite_memory_store.cpp#L3357) 原先只选活跃项，按分数排序会先删低分新项。现先截断 WAL 复测，再按当前版本命中续期后的期限选出过期项，接着是超过保留期的墓碑。未结外发暂缓，继续核对其余候选。自我、持有范围、待保护擦除范围仍不参与。
- [x] [跨范围顺序](../../tests/m31/sqlite_memory_capacity_test.cpp#L337) 在停库时构造当前版本续期和新旧墓碑。以实际文件长度加 512 KiB 设限，超大写入触发拒绝并在重试后仍放不下。核对提交后的事件擦除顺序为高分过期项、到期墓碑、新低分项。续期项、临期高分项、未到期墓碑和受保护的外发项均保留。检查四文件合计降至预算 70% 以内，峰值不越上限。
- [x] [无进展](../../tests/m31/sqlite_memory_capacity_test.cpp#L434) 用测试触发器让删除后文件不缩小。只删除第一项，下一项保留，写入明确拒绝。另验 [2 MiB 未结外发](../../tests/m48/m47_managed_tasks_test.cpp#L270) 仍保有原件及补记依据，普通经历可回收时新写入成功。

## B05-06c

- [x] 根据 [DEC-298](../decisions/DEC-298-memory-continuity.md) 保留[两项分量](../../src/internal/mira/memory_contracts.hpp#L220)和版本。沿用独有性与 Mira 相关度等权，未接入经历当时的情绪。记录 schema 1.9 与 SQLite 表版本 1.16 独立。[契约回归](../../tests/m4/m4_contracts_test.cpp#L304) 核对旧标量、部分分量、版本和不一致聚合值。
- [x] [补评](../../src/context/memory_agent_model.cpp#L415) 只处理当前页缺分候选，限定一次模型请求。核对[乱序、重复行、无效响应、越界及模型自报情绪](../../tests/m36/m36_memory_agent_model_test.cpp#L9)，已有分量、正文和来源不被改写。补评失败不会使已决定的完整事项丢失。
- [x] 06b 另跑缺分对照。清完失效项后仍超过目标，保留已评分低分项与待评项，返回 `ResourceExhausted`，带阻塞原因、实际占用、目标和缺口。重开仍能读出已有分量，随后自然到期可独立清除。

## B05-06d

- [x] [正式入口触发回收](../../tests/m48/m48_memory_capacity_test.cpp#L63) 先离线填充隔离部署，按主库长度加 384 KiB 设限，关闭周期清扫。通过 `ManagedConversation::open + receive` 触发后台 Record，SQLite 测试触发器记录实际删除顺序。先清高分过期项，再淘汰低分新项，临期高分项仍可读。
- [x] 初次试验发现小记录删除后文件可能未缩小，首轮报告失败，随后原页已结清。拆为直接成功与首笔删除不释放字节两组。中断组依次核对选记、窗口失败、页面进度、结清与清理事件。两组均只选记一次，16 条正文各一份，版本均为 1，重开核对最后一条评分为 0.95。
- [x] [同源召回对照](../../tests/m48/m48_memory_capacity_test.cpp#L214) 由正式入口生成两条同源选记，停服后用同一部署的存储接口施压。重开核对对外模型收到的 `context_recall` 回执。0.05 分项淘汰，0.9 分项保留。仅改对方标点语气，两次均无情绪分量。拒绝补评时，两项均可召回，写入报告背压，重开不再选记。

### B05-06b 至 d 验证记录

Linux x86_64、GCC 13.3、CMake 3.28.3、Debug、kairo 0.7.4，隔离目录、真实 SQLite、受控推理。复验命令如下。

```sh
cmake --preset debug
cmake --build build/debug -j 10
ctest --test-dir build/debug -j 4 --output-on-failure
ctest --test-dir build/debug -j 3 --repeat until-fail:3 -R '^mira_m(4_contracts|4_retention_sweep|31_memory_capacity|36_memory_agent_model|47_managed_tasks|48_memory_capacity|48_memory_recall_renewal|48_preference_retention)_test$' --output-on-failure
build/debug/tests/mira_m31_memory_capacity_test
python3 tools/check_architecture.py
python3 tools/check_platform_boundary.py
python3 tools/check_docs.py .
git diff HEAD --check
```

首次全量验证 224/225 通过。新增服务场景只等首轮窗口成功事件，实际出现文件无进展后按原凭据续写。经检查回收错误、完成进度与选记清理事件，改为上述两组确定性验证。随后全量通过，连续复跑又发现[交接测试](../../tests/m48/m47_managed_tasks_test.cpp#L401)只等对外角色完成就尝试关闭，偶发重开后决策调用数不符。补上关闭前等待决策工具回执并检查成功，继续要求重开后调用数不增加、发送次数不变。未修改交付逻辑。

最终 Debug 全量构建通过，CTest **225/225** 通过（65.60 秒）。上列 8 个重点目标各连续 3 次通过（24 次，41.07 秒），容量目标单独运行 **743** 项检查通过。架构检查无新增违规，14 项存量豁免和 1 项可移除基线未调整。平台边界、文档链接与围栏、差异空白检查通过。B05-06b、06c、06d 在上述范围关闭。

06d 结束时尚无跨窗口续评。长期缺分与解除背压已在 [06e](#b05-06e) 和 [06f](#b05-06f) 续验。真实自身情绪本轮暂缓接入。
- [ ] B05-07 仍为 **0/5**。Mira Maintainers 在同一候选版本从唯一入口联合复验 S02、S04、S07、S08、S09。离线造数和单项测试不折算联合通过数。当前预算只含 SQLite 四文件。大库成本及物理掉电待专项环境复测，Windows、Android 待 B07 目标工具链和设备，真实模型与渠道待 B08 和 Mirage 集成者隔离验证。

## B05-06e

2026-12-31，Mira Maintainers 在 `ce8dd2b` 加当前工作区上按 [DEC-298](../decisions/DEC-298-memory-continuity.md) 补齐长期续评。按本轮确认的范围，版本 1 仍只对独有性与 Mira 相关度等权评分。真实自身情绪暂缓接入。保留[产品目标与验收条件](../design/implementation-sequence.md)，不新增情绪字段或缺情绪待办。

- [x] [存储分页与回写](../../src/storage/sqlite_memory_store.cpp#L4063)沿用 schema 1.9 记录，按本部署和记录号扫描。每轮最多检查 128 条，提交 8 条以内且正文合计不超过 32 KiB。[存储回归](../../tests/m31/sqlite_memory_capacity_test.cpp#L640) 跨页核对无漏项、无重复，排除其他部署、持有和过期记录。按当前版命中续期保留的记录可参评。扫描和回写均不续期。
- [x] 关闭存储后用 SQLite 触发器拒绝同版历史更新。检查当前记录同步回滚，重新打开文件核对成功行、失败行的当前文档和同版历史一致。重复提交、新版本、已删除、取消、超时和覆盖原分量均不能产生迟到写入。
- [x] [续评作业](../../src/context/memory_agent_model.cpp#L478) 复用角色维护和记忆作业登记，不要求新消息或启用时间窗口。每页一次无工具请求，失败退避 5 至 300 秒，重开依据原记录重查。[生命周期回归](../../tests/m36/m36_memory_agent_model_test.cpp#L366) 验证并发准入、范围擦除、期限、异常和 Executor 拒绝。服务关闭期间有效迟到响应不落库。

## B05-06f

按 [DEC-116](../decisions/DEC-116-bounded-sqlite-memory-files.md) 和 [S09](../design/implementation-sequence.md)，同一 Debug 构建、隔离部署、真实 SQLite 与受控模型。服务由 `ManagedConversation::open + receive` 驱动。离线造数、设置保护、施压和查库均在服务关闭时执行。

- [x] [回收结果](../../tests/m48/m48_memory_capacity_test.cpp#L23) 独立读取 `MiraMemoryCapacityMeasured`，校验主库、WAL、SHM 和回滚日志之和、峰值、硬限额、删除数与阻塞原因。回收成功以重试写入前的实际占用不高于 70% 为准。删除一行或写入成功都不足以证明达到目标。
- [x] [正式入口](../../tests/m48/m48_memory_capacity_test.cpp#L63) 分别验证正常回收、删除后文件无进展、所有候选受保护三种路径。过期高分项先清，新低分项先于临期高分项淘汰。保护组使用主库长度加 72 KiB 的限额，确认无可清项且没有删除。仅恢复预算，保留保护，不追加来信，重开后按原页续写。三组均只选记一次，16 项各一份且版本为 1。
- [x] [2 MiB 对照](../../tests/m48/m48_memory_capacity_test.cpp#L214) 仅改发言者语气，情绪保持未知。缺分组核对低分项与缺分项均能进入下一次对外模型请求。首次续评失败后同一服务等待至少 5 秒重试，执行中关闭，重开无来信续评成功。保留独有性 1，补入相关度 0.8，总分 0.9。原预算再次施压，0.05 分项淘汰，回收达标。重开只召回高分项，不重复选记，日志不含两项正文。

首次续评联调发现普通选记带 `consolidation-model` 来源标记，原扫描只识别空标记。修正后可续评普通选记，仍排除其他导入来源。另一次试验中小记录删除后文件未缩小，下一次写入已获准但尚无达标测量。回归改为等待实际回收并核对独立测量事件。

### B05-06e、06f 验证记录

Linux x86_64，GCC 13.3，CMake 3.28.3，Debug，kairo 0.7.4。复验命令如下。

```sh
cmake --build build/debug -j 11
ctest --test-dir build/debug -j 4 --output-on-failure
ctest --test-dir build/debug -j 3 --repeat until-fail:3 -R '^mira_m(4_contracts|4_retention_sweep|31_memory_capacity|36_memory_agent_model|36_memory_agent_lifecycle|47_managed_tasks|48_memory_capacity|48_memory_recall_renewal|48_preference_retention)_test$' --output-on-failure
for n in 1 2 3; do build/debug/tests/mira_m31_memory_capacity_test || exit 1; done
python3 tools/check_architecture.py
python3 tools/check_platform_boundary.py
python3 tools/check_docs.py .
git diff HEAD --check
```

最终 Debug 构建通过，CTest **225/225** 通过（69.87 秒）。上列 9 个重点目标各连续 3 次通过（27 次，49.67 秒）。补入事务回滚及字节上限断言后，SQLite 容量目标单独再跑 3 次，每次 **953** 项检查通过。架构、平台边界、文档和差异空白检查通过。架构检查仍有 14 项存量豁免与 1 项可移除基线，本轮未调整。

B05-06 按两项评分范围完成。以下内容保留独立验收条件。

- [ ] 真实自身情绪暂缓。Mira Maintainers 待确认接入、具备可信的经历时状态与权重规则后，固定该状态，只改变发言者语气复验。当前未验证真实情绪分量。
- [ ] B05-07 仍为 **0/5**。Mira Maintainers 在同一候选版本用唯一入口联合复验 S02、S04、S07、S08、S09。此处的 S09 受控验证不折算联合进度。
- [ ] 本轮预算只覆盖 SQLite 四文件。大库成本和物理掉电由 Mira Maintainers 待专项环境具备后补测。Windows、Android 等待 B07 工具链及设备，真实模型和渠道由 Mira Maintainers 与 Mirage 集成者在 B08 隔离部署复验。

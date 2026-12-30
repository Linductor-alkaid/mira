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
| B05-02b | In Progress | 核对并接通六类记忆各自的来源，目标不复制可变状态（S02/S07）；已完成来源核对、当前目标读取、自我修订、来信归属和社会选记，其他接线与变化查询待验 |
| B05-02b-1 | Completed | 决策角色按关联或主动检索 B04 当前目标，改变和重开后从同一来源读取，不从召回建约或派发 |
| B05-02b-2 | Completed | 决策智能体修订 Mira 自我，普通交谈、重开后的到期决策读取同一版本，外来偏好不自动改写人格（S07 部分） |
| B05-02b-2a | Completed | 删除宿主人格配置、送审、批处理中的人格候选和网关注入，保留决策修订与通用模型生命周期 |
| B05-02b-3 | Completed | 在关闭的记忆窗口按已受理外来消息解析发言对象；验证同源重开、异源隔离、引用与伪造正文、长文预览，写入见 02b-4 |
| B05-02b-4 | Completed | 记忆智能体在关闭窗口自主选记社会属性、偏好和有向关系，区分本人陈述、转述和行为推断，沿用同一页的持久化选记与补记（S07 部分） |
| B05-03 | In Progress | 统一召回和连续前文（S02/S07）；已修正并验证当前社会属性入模；有向关系自动召回与候选竞争待核对 |
| B05-04 | Completed | 时态事实不回退；合格检索按请求与版本续期，到期未扫不可读（S07） |
| B05-05 | In Progress | 已验证已结清交付及选记来信清扫后重开；正式服务周期触发与其余同源副本清理待验（S07/S08） |
| B05-05a | Completed | 已结清的交付经历经清扫后，原件擦除、历史不再展示，重开不重发、不重新补记 |
| B05-05b | Completed | 已结清来信的普通选记遗忘后，清理原件和注入正文，重开与同件重投不重办 |
| B05-05c | Completed | 定时回看仍向模型展示来信，回看注入事件只留可核对的凭据，不另存展示正文 |
| B05-05d | Completed | 对外角色检查点只引用来信；重开保留有效前文，不恢复已忘的普通或回看展示 |
| B05-05e | Completed | 对外角色检查点不另存按受理号读取的工具分页；重开按原边界恢复，已忘的页只保留无正文占位 |
| B05-05f | Completed | 对外角色检查点不另存 `publish_external` 正文；重开按操作号恢复有效原件，不改变交付结算 |
| B05-05g | Completed | 角色检查点不另存召回正文；主动保留项按原范围核对当前记录，恢复不续期，已忘不再入模 |
| B05-05h | Completed | 不重启时，已结算的主动检索回执不再携带旧正文；不影响本轮工具续推、有效保留项与对话前文 |
| B05-05i | Completed | 对外角色不重启，原件擦除后的下一次运行不再使用旧来信展示、已读分页和外发正文；保留有效前文及交付结果 |
| B05-06 | Completed | 以 SQLite 主库/WAL/SHM/journal 的实际文件字节触顶，低重要性优先自动清至 70%；保护范围和旧非 FULL auto-vacuum 阻塞均可观察（S09 部分） |
| B05-07 | In Progress | 正式服务重跑五个场景，对照所有来源和残余路径，补齐证据 |
| B05-07a | Completed | 非空消息批次先切换上下文再检索，同批消息共同进入模型请求，不改变空批次工具续轮 |

**退出条件**：[S02、S04、S07、S08、S09](../design/implementation-sequence.md) 全部从唯一入口通过受控联合验收。组件测试不折算场景完成数。整理与业务等待的解耦方式、统一字节预算的具体文件范围待维护者确认，不由首项代决。

## 实施与验证记录

2026-12-21：启动 B05-01a。主要风险是将未决误作未发、将补记失败误作发送失败，以及让交付证据随最后来信改变。使用受控渠道和隔离目录注入中断，不触达真实渠道。

### B05-01a · 交付经历

- [正式入口](../../tests/m48/m47_managed_tasks_test.cpp#L524)：Alice 来信，工具明确发给 Bob。关闭前已见记忆完成标记，两条路线分别只见自己的内容。保留 SQLite 写入、将日志截断至 `ToolExecuted` 后重开，确认发送共 1 次、查证 0 次、推理共 2 次，记忆仍是版本 1，引用的原件含 Bob 的完整路由及正文。
- [逐笔核对](../../tests/m48/m46_outward_inbox_test.cpp#L145)：直接送达、直接未发、同正文两次即时查明、未明和交接后中断共 6 笔。先有 4 项，后两项分别查明才补齐。核对每项的准备事件、结果事件、记忆时间、原件和状态；正常轮没有请求记忆模型。另验[约定交付迟到](../../tests/m48/m47_managed_tasks_test.cpp#L247)只查原操作。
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

- [持久 Record](../../src/context/memory_agent_jobs.cpp#L1043) 按 [DEC-331 §24](../decisions/DEC-331-memory-consolidation-lifecycle.md) 在首次写入前固定分项。[续写](../../src/context/memory_agent_selection.cpp#L140)通过原 SQLite 变更凭据跳过已写项，不用页进度推断是否写成。无变更的重复项不另造写入凭据，同批未结时可再次按原策略判重。
- [正式入口](../../tests/m48/m47_managed_tasks_test.cpp#L736)：模型一次选出两项，SQLite 触发器拒绝第二项。确认第一项及凭据已写、跨范围查询被拒，登记日志不含选记正文。去掉触发器、关闭时间扫描且不投新输入，连续两次重开。两项均为版本 1，首项身份和时间未变，第二项保留原评分和来源，模型调用未增加。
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

### B05-02b · 正式服务的六类来源核对（2026-12-21）

从[部署存储](../../src/host/service_storage.cpp#L29)和[角色装配](../../src/model/agent_role_runtime.cpp#L81)核对。普通选记使用 `Agent/mira`，默认召回也查这个范围。[模型可提议的种类](../../src/context/memory_agent_model.cpp#L519)不是已写成的记忆：[普通模型候选](../../src/context/memory_agent_jobs.cpp#L1015)标为未验证，[归并](../../src/context/memory_consolidation.cpp#L423)还要检查[种类、来源和验证要求](../../src/context/memory_contracts.cpp#L347)。下表区分正式路径和现存组件，不按枚举数计算完成率。

| M-01 类别 | 可核实的来源和接线 | 待验或缺口 |
| --- | --- | --- |
| 人格与自我 | 02b-2 从决策角色的明确修订写入部署记忆，交谈和到期决策共读；02b-2a 删除旧宿主目录、送审和网关注入 | 已核对库内历史版本，面向智能体的变化查询、旧工具参数清理另验 |
| 经历 | 01a 已核对真实交付结果，01b 核对带出处的普通选记续写 | 不能据此推断各角色的内部决定、消息与行动结果都已完整可查 |
| 社会对象 | [对象目录](../../src/storage/sqlite_social_directory.cpp#L900)按环境和账号解析对象，02b-3 将发言对象按事件交给记忆智能体 | 02b-4 接入选记；03 已验证当前属性召回，跨渠道同人证据与关系入模待验 |
| 世界知识 | 环境、应用事实至少需要观察依据；[事实验证组件](../../src/runtime/verified_fact.cpp)不等于普通选记已经获得任务验证证据 | 待验任务观察与状态转移的写入及召回；图上导航归 B06 |
| 目标 | [正式装配](../../src/host/service_intake.cpp#L342)提供 B04 同一目标服务，02b-1 从中检索自主意向与约定 | 已区分到期通知和暂停计划；历史变化查询、同源遗忘后独立提醒仍需核对 |
| 技能 | `Procedure` 允许未验证的 Agent 方法；`RecoveryLesson` 需验证，`SkillHint` 至少需观察且不接受 Agent 范围 | 待验方法、提示及教训的各自来源与入模；[Workflow 提示](../../src/workflow/workflow_skill_hint.cpp)不是可执行工具 |

### B05-02b-1 · 从目标所有者召回当前状态

2026-12-21，基线 `6dda450` 加本项变更，Linux x86_64、GCC 13.3、CMake 3.28.3、Debug、警告视为错误。受控模型、隔离部署目录、文件事件库和 SQLite。

- [决策角色检索](../../src/model/agent_role_runtime_context.cpp#L121)复用[同一部署的目标列表](../../src/storage/sqlite_commitment_service.cpp#L118)，[按标题词或 ID 匹配](../../src/context/memory_agent_jobs.cpp#L190)。未加第二份目标表、工具或调度器。检索只表示读取时的状态，执行资格仍由 B04 核对。
- [正式服务测试](../../tests/m48/m47_managed_tasks_test.cpp#L909)：分别登记一次性约定和自主意向。前者由来信经对外角色转给决策，后者在重开时无输入复核。核对对外角色查询无目标、决策关联命中、已有复核快照不重复拼接；主动查询与 `commitment_list` 一致，沿用 `context_retain` 保留引用。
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

- [ ] Mira Maintainers 在 B05-02b 继续核对其余来源和历史变化，B05-03 验证多消息实际入模，B05-05/07 验证同源清理与独立提醒。不用本次重开推断旧工具回执已经清理。
- [ ] 当前按部署列出目标后做词匹配，未测大量目标时的时延和入模开销。Mira Maintainers 在 B07 隔离候选版补大规模样本和全量回归；B08 接入 Mirage 后验证真实来源。本轮不含设备验证或物理断电。

### B05-02b-2 · 交谈与到期决策共用 Mira 当前的自我描述

2026-12-21，基线 `3dc1297` 加本项变更，Linux x86_64、GCC 13.3、CMake 3.28.3、Debug、警告视为错误。受控模型、隔离部署目录、文件事件库和 SQLite。依据 [DEC-298](../decisions/DEC-298-memory-continuity.md)。

- [决策智能体的工具](../../src/model/agent_role_runtime.cpp#L330)明确提交完整描述和预期版本。[记录修订请求](../../src/model/agent_role_runtime_context.cpp#L372)只留摘要、版本，不能单凭这条事件认定已写成。[写入](../../src/context/memory_agent_jobs.cpp#L234)复用现有记忆库，成功才更新共享快照。普通提取和外部导入不能凭一个相同的 ID 成为自我，见[写入规则测试](../../tests/m4/m4_contracts_test.cpp#L436)。
- [正式入口测试](../../tests/m48/m47_managed_tasks_test.cpp#L807)从“我喜欢辣”开始，首次决策没有默认人格。决策智能体先写薄荷再改为茉莉，基于第一版的重复修改失败。核对两个角色的实际模型请求，第二版作为记忆而非系统指令出现；关键词和主动查询不重复追加。对外角色移出、恢复、再次移出后，新输入仍见第二版。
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

- [ ] 受控模型明确给出修订，不证明真实模型能正确区分自身和他人的偏好。Mira Maintainers 在 B05-02b 继续核对社会对象来源、其余种类和变化查询；B05-03 验证多消息及候选容量竞争下的实际入模，B05-05 核对旧工具参数等同源副本清理。
- [ ] 本轮未做全量、真实渠道或物理断电验证。Mira Maintainers 在 B07 候选版跑全量和持久化故障回归，在 B08 具备隔离的 Mirage 与真实模型后验证行为。

### B05-02b-2a · 删除旧宿主人格路径

2026-12-21，基线 `22a6f84` 加本项变更，Linux x86_64、GCC 13.3、CMake 3.28.3、Debug、警告视为错误。受控模型和隔离目录。依据 [DEC-298](../decisions/DEC-298-memory-continuity.md)。

- 删除 `22a6f84:src/model/agent_persona.cpp` 和 `agent_persona_suggestion.cpp`、对应内部头、构建注册和专用测试。旧配置、版本目录和发言摘录送审不保留兼容入口，不导入自我记忆。
- [网关](../../src/model/model_gateway.cpp#L119)不再改写请求或发布人格选择事件。[预览](../../src/model/model_gateway.cpp#L312)直接沿用调用选项，[响应](../../src/model/model_gateway.cpp#L393)仍检查取消、期限、上下文和任务世代。[正式服务回归](../../tests/m48/m47_managed_tasks_test.cpp#L807)核对 `revise_self` 的版本冲突、交谈与重开到期决策共读，描述作为记忆而非 System 指令出现。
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

- [ ] B05-02b 其余来源及变化查询待验。社会对象归属、直接写社会断言分别见后续 02b-3、02b-4。
- [ ] 本轮未跑全量或真实宿主。Mira Maintainers 在 B07 候选版执行全量回归，B08 具备隔离的 Mirage 与真实模型后验证实际行为。

### B05-02b-3 · 记忆窗口内逐条确定发言对象

2026-12-21，基线 `cbf6dcc` 加本项变更。Linux x86_64、GCC 13.3、CMake 3.28.3、Debug、警告视为错误。隔离部署目录、受控模型、正式 `open + receive`、文件事件库与 SQLite。

- [部署存储](../../src/host/service_storage.cpp#L52)将现有账号目录 `social.db` 与同一 `memory.db` 配对，复用 Kairo 管理，先关目录再关记忆库。不把发言另存一份，不启动旧社会推理链。
- [窗口整理](../../src/context/memory_agent_jobs.cpp#L873)只在原 Record 页处理取件事件。[核对来源](../../src/host/service_intake.cpp#L200)按认证来源、渠道与输入号定位受理事件，核对原件摘要，按账号解析稳定对象。[入模数据](../../src/context/memory_agent_model.cpp#L390)按被引用事件给出 `speaker`、内容、来信信息和预览标记；内部消息不带这项归属。没有为每条消息调用模型。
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

- [ ] 此处只证明发言归属。跨渠道同人、社会属性与关系写入及后续召回未验。直接选记的决策见后续 02b-4。
- [ ] 目录仍用[现有容量限制](../../src/internal/mira/sqlite_social_directory.hpp#L162)，目录失败会阻止该页完成。Mira Maintainers 在 B05-05/06 核对遗忘后的绑定、来源清理和文件字节预算，不把目录当作已纳入统一计量。
- [ ] 未跑全量与真实宿主。Mira Maintainers 在 B07 对候选版跑全量，B08 在隔离的 Mirage 与真实渠道上核实认证来源能否代表具体发言账号。

### B05-02b-4 · 记忆智能体直接选记社会属性、偏好与关系

2026-12-21，基线 `d20a573` 加本项变更。Linux x86_64、GCC 13.3、CMake 3.28.3、Debug、警告视为错误。受控模型、隔离部署目录、正式 `open + receive`、文件事件库、工件库与 SQLite。

- 按 [DEC-298](../decisions/DEC-298-memory-continuity.md)，在[原有 Record 请求](../../src/context/memory_agent_model.cpp#L504)中选择社会记忆。[归属与证据](../../src/context/memory_agent_jobs.cpp#L105)来自引用中的发言绑定，本人原话只证明说过，转述保留报告者，转述与推断均未核实。[记录格式](../../src/context/social_profile.cpp#L172)支持多条不同证据。没有单条来信推理、额外审批或新宿主入口。
- [普通与社会分项](../../src/context/memory_agent_jobs.cpp#L1036)在固定一页前分别绑定到 Mira、具体对象或有向关系。[首次写入](../../src/context/memory_consolidation.cpp#L310)和[补记](../../src/context/memory_agent_selection.cpp#L207)共用同一归并逻辑，补记先查凭据，未写项核对原始引用。
- [正式入口回归](../../tests/m48/m47_managed_tasks_test.cpp#L598)：甲、乙、甲三条来信关窗前未触发整理。关窗后一次提议同时包含普通经历、甲自述饮食偏好、乙转述甲喜欢猫、从甲两条消息推断摄影兴趣、从三条消息推断乙到甲的合作关系。核对归属、来源顺序、重要性、验证状态，错引、伪造对象或原话、冒充人工确认的分项未写入。首次只拒绝关系插入；重开前改为只准插入关系，关闭时间扫描且不投新输入。补齐并结清，首项和关系均为版本 1，模型调用仍为一次。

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

- [ ] 本次只核对同一整理页内的多次交互，不证明推断正确，也不证明能取回更早窗口的证据。B05-03 已独立验证现存属性入模；跨窗口证据、时态更新、遗忘和字节预算仍分别归后续工作项验证。
- [ ] 未跑全量和真实模型。Mira Maintainers 在 B07 候选版执行全量回归，B08 具备隔离的 Mirage、真实渠道和模型后验证实际归属与整理质量。

### B05-03 · 对外实际入模的统一记忆召回

2026-12-21，基线 `7301084` 加本项变更。Linux x86_64、GCC 13.3、CMake 3.28.3、Debug，使用受控模型、隔离部署目录、正式 `open + receive`、文件事件库、工件库与 SQLite。

- [对外角色上下文刷新](../../src/model/agent_role_runtime_context.cpp#L113)只在外部输入已经进入对外角色收件流程后，使用受理事件 ID 请求宿主解析社会对象 scope；解析依据是受理原件中的 `source/channel/input_id` 与已绑定账号，不从正文、显示名或模型输出猜测身份。无法解析时记录降级事件，不伪造社会记忆范围。
- [统一召回](../../src/context/memory_agent_jobs.cpp#L277)仍由 `MemoryAgentService::recall_agent_context` 完成：默认召回 Mira 的 `Agent/mira` scope，并在本次外部消息有已认证对象时追加其 `SocialObject` scope；原查询同时列出社会属性和社会关系，但没有按端点和谓词查关系，本次将来信检索明确为当前属性。Mira 自我仍由[角色上下文装配](../../src/model/agent_role_runtime_context.cpp#L414)直接使用当前版本；决策角色的目标仍由同一刷新路径查询权威约定服务。
- [连续对话前文](../../src/model/agent_role_runtime_context.cpp#L79)保持在对外角色自己的 history 中，并与本次召回的记忆去重后共同进入模型请求；不按社会对象拆分会话，不新增宿主历史库或第二条对话入口。正在运行的角色 loop 不会因新消息召回而清空当前上下文世代，消息仍按既有队列进入同一 loop。
- [正式服务回归](../../tests/m48/m46_social_memory_recall_test.cpp#L50)在测试库预置当前对象的 `cobalt` 属性与无关对象的 `quartz` 属性，再从唯一 `open + receive` 入口发送已绑定账号的外部消息，原断言检查请求包含 `cobalt`、不含 `quartz`。复核发现 `cobalt` 同时是来信正文，故保留原测试记录但撤回“当前对象记忆已入模”的结论，复验见下。

验证：`mira_m46_social_memory_recall_test`、`mira_m46_managed_service_test`、`mira_m48_role_integration_test`、`mira_m48_role_memory_recording_test`、`mira_m30_scope_binding_test`、`mira_m30_social_profile_test` 共 6 个目标通过；`check_docs.py` 和 `git diff --check` 通过。架构检查在拆出新增回归文件后通过；新增文件不突破现有测试文件行数预算。

本项未声称跨社会对象合并身份、真实 Mirage 渠道归属、跨窗口变化查询、遗忘或容量清理已完成；这些仍由 B05-05 至 B05-07 验证。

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

- [ ] 这里只验证预置属性的对外检索，不证明完整的跨窗口选记和召回、任意同义改写或关系自动入模。Mira Maintainers 在 B05-03 核对有向关系的端点与谓词、候选竞争，B05-07 联验真实整理结果；真实渠道和模型在 B08 隔离部署具备后验证。

### B05-04 · 时态事实不回退与合格检索续期

2026-12-21，基线 `27ef993` 加本项变更。Linux x86_64、GCC 13.3、CMake 3.28.3、Debug，使用隔离目录与 SQLite；本项只实现存储层语义，不进入 B05-05 的周期遗忘与同源副本清理。

- [记录版本绑定的续期表](../../src/storage/sqlite_memory_store.cpp#L69)以 `(record_id, version)` 保存最后一次合格检索时间。版本更新、状态改变、记录删除或历史版本删除时由 SQLite 触发器清除对应续期，避免新版本继承旧版本的命中时间。
- [有效期限计算](../../src/storage/sqlite_memory_store.cpp#L86)使用“原始记录寿命”从 `recorded_at` 平移到最后一次合格检索时间；没有续期时仍按原始 `recorded_at` 过期。普通查询只对最终返回的记录续期，未因 `max_results`、token budget 或其他筛选返回的候选不续期；只读诊断模式不写续期。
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


### B05-05 · 周期遗忘与同源副本清理（存储组件已验证，正式周期未接线）

2026-12-21，基线 `16b9012` 加本项变更。Linux x86_64、GCC 13.3、CMake 3.28.3、Debug，使用隔离目录与 SQLite/FileArtifactStore。

- [自然遗忘清理](../../src/storage/sqlite_memory_store.cpp#L3357)在调用 `sweep()` 时扫描有效期已到的 `memory_records`，通过既有 `erase_locked` 路径删除主记录、版本、索引和同源 evidence artifact；清理失败由 savepoint 回滚并计数，下一轮可重试。
- [自然遗忘写入屏障](../../src/context/memory_consolidation.cpp#L359)在冲突检查和 mutation 生成前核对显式 `expires_at` 或该记忆类型的默认期限。迟到事件、持久 selection 和重开恢复中的过期候选返回 `natural-expiry`，不能重新创建已遗忘记录；Mira 自我记忆按其独立生命周期处理。
- [selection 恢复](../../src/context/memory_agent_selection.cpp#L235)复用同一 `consolidate_bound` 路径，因此过期项会被拒绝而有效项仍可继续；selection 只有在所有可处理项完成后才结清，证据缺失仍保持 pending，不把失败伪装成已清理。
- [projection 恢复](../../src/context/memory_agent_artifacts.cpp#L90)只恢复压缩历史 artifact 的登记，不将其作为 memory record 重新写回或绕过 memory store 的有效期判断；当前没有证据表明该 projection artifact 会被普通 memory recall 直接重新注入。
- 独立目标、承诺和提醒由 goal/commitment store 持有，不属于 `IMemory::sweep()` 的候选；自然遗忘不会删除它们。
- [事件库接线](../../src/host/service_storage.cpp#L52)先恢复 `FileEventStore`，再把使用该实例清理来源正文的操作交给 `SqliteMemoryStore`。记录删除与事件文件重写不是跨存储单事务：SQLite 事务提交前只写入 `memory_pending_event_payload_erasures`，提交后才清理事件正文；失败返回可见错误并保留待处理行，下一次 `compact()`/`sweep()` 重试。这样不会在 SQLite 回滚后误删事件正文，也不会静默报告已清理。
- [事件 payload 清理](../../src/storage/event_store.cpp#L750)只清除不再被任何 live memory record 引用的 `payload.data`；事件 ID、运行/会话 ID、序号、类型、分类和时间等元数据保留，事件仍可定位和恢复，但正文不再可读。FileEventStore 重启后仍恢复为已清理状态；同一事件被多个 memory record 引用时，最后一个记录清除后才进入清理队列。

本项已覆盖事件正文的受控自然清理。仓外复制品、备份和已经被其他系统复制的内容仍不在 Mira 可控清理范围内；本项不承诺安全物理覆写。过期 memory record 在查询路径即时不可见，artifact、主记录和事件 payload 的物理回收需要显式执行 `sweep()`，未由正式服务周期触发。

验证：`mira_m4_consolidation_test`、`mira_m4_retention_sweep_test` 直接通过；新增测试核对事件元数据保留、FileEventStore 重启恢复、同源多记录延迟清理、失败重试语义以及 SQLite memory/event-store 接线。Debug 全量构建已通过；`check_architecture.py`、`check_docs.py` 和 `git diff --check` 均已通过。B05-06、B05-07 未在本项中推进。联合宿主验收仍留给 B05-07。


#### B05-05a · 已结清交付经历遗忘后重开

2026-12-21，基线 `715b4e2` 加本项变更。Linux x86_64、GCC 13.3、CMake 3.28.3、Debug；隔离目录、受控模型和渠道，使用正式 `open + receive`、文件日志、工件库和 SQLite。

- [复现](../../tests/m48/m47_managed_tasks_test.cpp#L219)：完成真实工具调用并关闭服务，只将该交付经历的 SQLite 有效期缩至 1 纳秒，再手动调用正式存储的 `sweep()`。改前原件已擦除，但重开报 `invalid publication preparation`：清扫清空了重建交付状态所需的准备和结果事件。
- [清理](../../src/host/service_intake.cpp#L284)：复用[原清理队列](../../src/storage/sqlite_memory_store.cpp#L2924)，由服务识别不含正文的交付凭据；不改变通用事件库的擦除语义。[外发原件](../../src/host/service_storage.cpp#L218)纳入操作号，避免两个相同内容的操作共用一份工件和擦除标记。旧实验目录不兼容。
- [直接送达](../../tests/m48/m47_managed_tasks_test.cpp#L524)：手动清扫一条经历，核对原件擦除标记。重开后 Bob 的已发历史为空，Alice 原来信仍在；发送仍为 1 次、查证 0 次、推理 2 次，无未结交付或补记。新动作可以再次发布相同正文，历史只见新操作。另验[原件意外缺失](../../tests/m48/m47_managed_tasks_test.cpp#L486)时历史报 `DataLoss`，不假装遗忘。
- [迟到查证](../../tests/m48/m47_managed_tasks_test.cpp#L247)：原约定的已交付状态与操作号仍可恢复；清扫重开后发送仍为 1 次、查证仍为 3 次、决策请求仍为 6 次。

```sh
cmake --build build/debug -j 10
ctest --test-dir build/debug -j 4 --output-on-failure
python3 tools/check_architecture.py
python3 tools/check_docs.py .
git diff --check
```

结果：Debug 全量构建通过，CTest **221/221** 通过（56.67 秒），包括 `mira_m47_managed_tasks_test`、`mira_m46_outward_inbox_test` 和 `mira_m4_retention_sweep_test`。架构检查无新增违规，文档和差异空白检查通过。

- [ ] Mira Maintainers 在启用周期清扫前，继续核对来信、角色注入记录与检查点的同源副本和重开，以及清扫触发容量回收的条件。本项未验证无输入自动清理、未结交付与清扫竞争或真实渠道；真实渠道在 B08 隔离部署具备后验证。B05-07 联合验收仍为 **0/5**。

#### B05-05b · 已结清来信遗忘后不重办

2026-12-21，基线 `37b805c` 加本项变更。Linux x86_64、GCC 13.3、CMake 3.28.3、Debug，隔离目录、模拟环境、受控模型，真实文件日志、工件和 SQLite。

- [复现与对照](../../tests/m48/m47_managed_tasks_test.cpp#L1012)：`open + receive` 分别接收 Alice 和 Bob 的同号长文，前 5000 字节相同。重开让时间窗口关闭，记忆智能体只选第一件。关闭服务后把该记忆期限缩至 1 纳秒，手动调用正式存储的 `sweep()`。改前清空了注入事件却留下原件，重建待办报 `invalid role input record`。
- [来源核对](../../src/host/service_intake.cpp#L200)复用选记时的受理号及原件摘要，不靠预览匹配。[清扫](../../src/host/service_intake.cpp#L284)先擦原件，再清注入正文。保留不含正文的受理凭据；[重建待办](../../src/host/service_intake.cpp#L395)只把指定原因的擦除视为正常遗忘。首轮回归发现其他原因擦除误改了待办丢件的错误码；修正为[原有的 NotFound](../../tests/m48/m48_role_integration_test.cpp#L456)。另测意外移走文件，历史报 `DataLoss`。
- [重投](../../src/host/service_intake.cpp#L541)：核对原件文件已删除、首次注入已清空、待交接为空；重开后 Alice 的历史为空，受理及进度查询报 `NotFound`，Bob 的全文和进度仍可查。原消息重投复用受理号，不恢复历史、不增加推理；改正文尾部、目的地或引用分别报 `AlreadyExists`。
- [定时回看](../../src/host/service_intake.cpp#L241)：由既有 `send_message` 安排回看。第一次清扫删除记忆记录，但保留待回看的原件。[原队列](../../src/storage/sqlite_memory_store.cpp#L2924)只移除清理已完成的项。重开待提醒送达，第二次清扫无需再删记忆记录即可清掉原件和首次注入。未新增提醒台账、定时器或宿主清扫入口。

```sh
cmake --build build/debug -j 10
ctest --test-dir build/debug -j 4 --output-on-failure
python3 tools/check_architecture.py
python3 tools/check_docs.py .
git diff --check
```

结果：Debug 全量构建通过，CTest **221/221** 通过（58.04 秒），包括 `mira_m47_managed_tasks_test`、`mira_m48_role_integration_test` 和 `mira_m4_retention_sweep_test`。架构检查无新增违规，文档和差异空白检查通过。

- [ ] 本项仅验证已选记来信与已登记回看，未启用周期清扫。Mira Maintainers 在启用前继续核对未选记来信的保留依据、检查点、工具与回看展示副本、未结补记和在线登记回看与清扫的竞争，以及容量触发条件。真实 Mirage 和模型留到 B08 隔离部署；本项不模拟物理掉电。B05-07 联合验收仍为 **0/5**。

#### B05-05c · 回看注入事件不另存来信正文

2026-12-21，基线 `465b029` 加本项变更。Linux x86_64、GCC 13.3、CMake 3.28.3、Debug，隔离目录、受控模型、真实日志与 SQLite。

- [清扫后检查](../../tests/m48/m47_managed_tasks_test.cpp#L1108)：沿用 05b 的 `open + receive` 场景。改前回看已送达，第二次清扫已擦原件，但 `MiraAgentReminderInjected.detail.text` 仍含预览，新增断言失败。改后核对回看事件只有一条、无 `text`，受理号和原件摘要与首次受理一致；不安排回看的对照组没有该事件。
- [收件箱](../../src/model/loop_support.hpp#L340)只改写回看事件的记录内容，不改变模型输入、首次来信选记或定时器。[回看测试](../../tests/m48/m46_outward_inbox_test.cpp#L678)覆盖长文预览、备注、按号读全文，以及推理时关闭后再次展示短文、只结清一次。

```sh
cmake --build build/debug -j 10
ctest --test-dir build/debug -j 4 --output-on-failure
python3 tools/check_architecture.py
python3 tools/check_docs.py .
git diff --check
```

结果：Debug 全量构建通过，CTest **221/221** 通过（55.64 秒），包括 `mira_m47_managed_tasks_test` 与 `mira_m46_outward_inbox_test`。架构检查无新增违规，文档和差异空白检查通过。

- [ ] 本项不迁移旧实验日志，也不证明所有可恢复副本已清除。Mira Maintainers 在启用周期清扫前须核对[角色检查点](../../src/model/agent_role_runtime_context.cpp#L512)与工具记录、未选记来信、未结补记及在线登记回看的竞争。真实渠道与模型待 B08 隔离部署验证；B05-07 联合验收仍为 **0/5**。

#### B05-05d · 对外角色检查点不再保存来信展示正文

2026-12-21，基线 `00d9381` 加本项变更。Linux x86_64、GCC 13.3、CMake 3.28.3、Debug，隔离目录、受控模型、真实日志、原件库及 SQLite。

- [正式入口回归](../../tests/m48/m47_managed_tasks_test.cpp#L1012)：改前先送达定时回看，再清扫原件并重开，收到新来信后模型请求仍含已忘预览的标记，新增断言失败。改后检查历次检查点不保存展示正文；同件重投不增加推理；再收新来信时，模型能看到新内容和另一封有效来信的 512 字节预览，不再看到已忘标记。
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

- [ ] 本项仅处理对外角色历史的来信展示，不迁移旧实验日志。Mira Maintainers 在启用周期清扫前须核对工具参数及结果、召回候选、在线前文、未选记来信、未结补记和回看登记与清扫的竞争。未做启动性能基准，待有代表性历史负载时测量重开读取成本。真实渠道和模型由 Mira Maintainers 在 B08 隔离部署验证。B05-07 联合验收仍为 **0/5**。

#### B05-05e · 按受理号读过的来信分页不另存正文

2026-12-21，基线 `ded11a7` 加本项变更。Linux x86_64、GCC 13.3、CMake 3.28.3、Debug，隔离目录、受控模型、真实日志、原件库及 SQLite。

- [普通和分组来信](../../tests/m48/m46_outward_inbox_test.cpp#L431)：改前按号读全文后，检查点中仍可找到预览没有的 `end-marker`。[定时回看](../../tests/m48/m47_managed_tasks_test.cpp#L1012)从偏移 5000 读尾页，清扫原件后，检查点中也仍有 `old-tail`。两项新增断言均在改前失败。
- [对外角色检查点](../../src/model/outward_inbox.cpp#L109)按工具调用号识别按受理号读取的成功结果，不改调用参数和摘要。[两页恢复](../../tests/m48/m46_outward_inbox_test.cpp#L567)在中文字符前分页，读完将模型上下文上限加倍再重开，对比实际模型请求中的两页结果与调用号；检查历次检查点无两页正文。
- [正式入口](../../tests/m48/m47_managed_tasks_test.cpp#L1086)等待回看轮写完检查点再关闭，核对当轮确实读到尾页。手动清扫后重开，同件重投不增加推理；新输入唤起对外角色时，上一轮读取仍为成功，结果只含 `forgotten` 标记，另一封有效来信仍可见。写回占位后再次重开。

```sh
cmake --build build/debug -j 10
ctest --test-dir build/debug -j 4 --output-on-failure
python3 tools/check_architecture.py
python3 tools/check_docs.py .
git diff --check
```

结果：Debug 全量构建通过，CTest **221/221** 通过（56.23 秒），包括占位再次重开。架构检查无新增违规（历史基线 16 项），文档和差异空白检查通过。

- [ ] 本项不迁移旧实验日志，不启用周期清扫。外发正文见 B05-05f；其余副本与清扫竞争仍待核对。受控模型不代替真实渠道与模型，由 Mira Maintainers 在 B08 隔离部署复验。B05-07 联合验收仍为 **0/5**。

#### B05-05f · 对外角色检查点不另存外发正文

2026-12-21，基线 `78e35c3` 加本项变更。Linux x86_64、GCC 13.3、CMake 3.28.3、Debug，隔离目录、受控模型和渠道、真实日志、原件库及 SQLite。

- 改前两项回归均失败：[对外检查点](../../tests/m48/m46_outward_inbox_test.cpp#L113)仍含 `private-body`，[正式服务日志](../../tests/m48/m47_managed_tasks_test.cpp#L542)仍含 `private-reply`。
- [检查点写入与恢复](../../src/model/outward_inbox.cpp#L147)仅替换 `publish_external` 调用的正文并重算历史摘要。用[本次尝试的操作号](../../src/model/conversation_loop.cpp#L862)定位[准备记录和原件](../../src/host/service_intake.cpp#L357)，不解析错误文字、不调用发布工具。
- [九次调用](../../tests/m48/m46_outward_inbox_test.cpp#L12)覆盖路由歧义、路由缺失、许可拒绝与异常、送达、明确未发及交付未明。重投原件再用新输入唤起，逐笔比较重开前后的调用号、参数与摘要：未准备的两次正文为空，有原件的七次保持原样。发送仍为五次，未明仍为失败回执。
- [正式服务](../../tests/m48/m47_managed_tasks_test.cpp#L510)保留断点补记与同文独立再发的验证，第二次不截断检查点。[手动清扫](../../tests/m48/m47_managed_tasks_test.cpp#L205)后重开并用新消息唤起，实际模型请求不再含旧正文，仍有第二次成功回执及操作号，累计发送两次、渠道查证零次。

```sh
cmake --build build/debug -j 10
ctest --test-dir build/debug -j 4 --output-on-failure
python3 tools/check_architecture.py
python3 tools/check_docs.py .
git diff --check
```

结果：Debug 全量构建通过，CTest **221/221** 通过（55.71 秒）。架构检查无新增违规（历史基线 16 项），文档和差异空白检查通过。

- [ ] 本项不迁移旧实验日志，不启用周期清扫。启用前由 Mira Maintainers 核对其他工具、召回候选、在线前文、未选记来信、未结补记和回看与清扫的竞争。真实模型与渠道由 Mira Maintainers 在 B08 隔离部署复验。B05-07 联合验收仍为 **0/5**。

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

- [ ] 不迁移旧实验日志，未启用周期清扫。自动清扫前由 Mira Maintainers 核对在线前文（包括当轮工具回执）、其他工具及模型另行复述、未选记来信、未结补记和回看与清扫的竞争。尚无代表性大工作集，逐条核对成本待具备负载后测量；真实模型和渠道由 Mira Maintainers 在 B08 隔离部署复验。B05-07 联合验收仍为 **0/5**。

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

- [ ] 仅验证受控对外角色跨运行的主动检索回执，不代表运行中途即时撤回已交给模型的内容。Mira Maintainers 在启用周期清扫前仍须核对在线来信、已读分页、外发参数、其他工具及模型复述、未选记来信、未结补记和回看与清扫竞争。真实模型和渠道待 B08 隔离部署复验。B05-07 联合验收仍为 **0/5**。

#### B05-05i · 连续运行时按已擦除的原件更新对外前文

2026-12-21，基线 `eb9523d` 加本项变更。Linux x86_64、GCC 13.3、CMake 3.28.3、Debug。隔离目录、受控模型与渠道，使用同一 `ServiceStorage`、`ServiceAgents` 和 `MiraRuntime`，不重启。测试直接触发已有清理操作，不代表服务已定期清扫。

- 改前[复现](../../tests/m48/m46_outward_inbox_test.cpp#L867)：第一封长来信只展示开头，模型从偏移 5000 读尾页，再发布一次。调用 `erase_memory_payloads` 擦除来信后，第二次运行的完整请求仍含 `preview713` 和 `page942`；按操作号擦除交付记忆及其证据后，第三次运行仍含 `outbound381`。检查点虽然不写这些正文，在线运行却直接复用内存中的历史。
- [服务装配](../../src/host/service_intake.cpp#L357)只比较已恢复工件库中擦除标记的数量。发现变化后，[对外角色](../../src/model/agent_role_runtime.cpp#L1000)在取新消息前复用 05d–05f 的核对逻辑，不新增清扫任务、历史索引或宿主调用。原件缺失不能仅凭计数判断为遗忘。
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

- [ ] 本项不处理正在进行的工具交换中的即时撤回，也不迁移旧实验日志。Mira Maintainers 在启用周期清扫前仍须核对未选记来信、未结补记、回看登记与清扫竞争及其他工具和模型复述的处理范围。有代表性长历史后再测核对成本；真实模型和渠道待 B08 隔离部署复验。B05-07 联合验收仍为 **0/5**。

### B05-06 · 容量管理与低重要性记忆清理（Completed）

2026-12-21，基线 `ff16d9b` 加本项变更。Linux x86_64、GCC 13.3、CMake 3.28.3、Debug，使用隔离目录、SQLite 和受控记忆数据；本项只完成 SQLite memory store 的容量治理，不推进 B05-07 的正式服务联合重跑。

- [容量快照](../../src/storage/memory_capacity_vfs.cpp#L254)以 SQLite 主库、WAL、SHM 和 rollback journal 四类文件的实际字节总和作为预算依据，不以事件数、记录数或索引条数替代。ArtifactStore、EventStore、目录项和文件系统块/目录开销不在这个预算内。
- `SqliteMemoryStore::apply()` 在接纳新 mutation 前自动尝试回收，不增加宿主清理入口。触发后按已持久化的重要性升序、记录时间升序和 ID 升序选择候选，缺失或非法重要性按中性值处理，不盲删；目标为预算的 70%，并在清理事务及 WAL checkpoint 后重新测量。
- 容量回收复用 `purge_record()`，同时清理主记录、版本、FTS、embedding、artifact 引用以及不再被任何 live memory provenance 引用的事件 payload。保护中的 `memory_scope_holds`、`memory_pending_guarded_erasures` 和必要补记资料不会直接成为候选。
- 新建容量受限数据库设置 `auto_vacuum=FULL`，避免回收依赖额外的整库临时 `VACUUM` 文件。已存在的非 `FULL` auto-vacuum 数据库不盲删：容量回收明确报告 `blocked`，写入返回 `ResourceExhausted`，原有记忆保持不变，等待迁移或明确处理。
- `MemoryCompactionResult` 暴露是否触发、是否阻塞、回收条数、回收前后字节数和目标字节数。删除失败、无法达到目标或没有安全候选均保持可见并允许后续重试。

新增/更新回归覆盖：低重要性优先、高重要性保留、四类文件字节求和、清理后回落至预算 70%、重启后读取、独占 owner、过小预算拒绝、已超预算旧库不截断、scope hold 全保护时的明确阻塞，以及非 `FULL auto_vacuum` 旧库的明确阻塞。`mira_m31_memory_capacity_test` 当前 **322/322** 通过。

验证命令与结果：`cmake --build build/debug -j 10` 通过；`ctest --test-dir build/debug -R 'mira_m31_memory_capacity_test' --output-on-failure` 通过；`python3 tools/check_architecture.py`、`python3 tools/check_docs.py .` 和 `git diff HEAD --check` 通过。补跑 `mira_(m4_|m30_|m31_|m48_)` 共 55 项时 54 项通过，`mira_m48_agent_architecture_test` 在 `tests/m48/m48_agent_architecture_test.cpp:821`、`:1022` 失败；该测试和失败位置不涉及本项修改文件，未将其作为 B05-06 的容量验收证据，也未在本项中扩展为新的修复任务。

B05-06 的容量测试是 S09 的组件证据，不等同于 B05-07 的正式服务联合验收；ArtifactStore/EventStore 的全局配额、真实 Mirage 部署、物理掉电和仓外副本清理仍未在本项中验证。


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

- [ ] B05-07 联合验收仍为 **0/5**。本项只修正批次顺序，不证明各类检索器都能命中。B05-03 已用不同于输入的社会属性值对照实际模型请求；真实模型和渠道留待 B08 隔离部署具备后验证。

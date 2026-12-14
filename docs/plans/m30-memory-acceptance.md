# M30 验收与验证记录

> 状态：In Progress
> 更新日期：2026-12-14
> 负责人：Mira Maintainers
> 所属计划：[M30 长期记忆接入](m30-long-term-memory-integration.md)
> 验收依据：[DEC-070](../decisions/DEC-070-long-term-memory-behavior-contract.md) 与
> [DEC-156](../decisions/DEC-156-m30-implementation-freeze.md)

## 1. 当前验收矩阵

验收按已验证的行为和环境登记。以下证据覆盖 Linux 离线范围。完整工作项状态以
[M30 工作项](m30-long-term-memory-integration.md#5-工作项)为准，各增量的命令、结果
与适用边界见[历史验收记录](#4-历史验收记录)。

| 门禁 | 当前证据 | 未完成的验收及归属 |
| --- | --- | --- |
| `M30-G1` 候选经既有写入管线 | `M30-03` 已在 Linux 离线验收六类候选的统一汇集、既有写入边界及共同回执。通用 Record 校验原行证据。见[写入验收索引](#evidence-recording) | `M30-38` 验收统一自动触发、重启消费及生产六类路由 |
| `M30-G2` 重复提及不抬高可信度，验证等级具备证据链 | Linux 离线已验收。`mira_m30_preference_approval_test` 同一主张重复提出仍为 Unverified。`mira_m4_write_evolution_test` 验证独立证据合并、严格晋升与防降级。见[偏好记录](#history-preference)和[写入演进](maintenance-2026-11-write-evolution.md) | — |
| `M30-G3` 主体映射与范围隔离 | Linux 离线已验收。`mira_m30_scope_binding_test` 验证 User、Session、Application 的稳定映射及主体摘要。`mira_m30_lifecycle_test` 验证跨 Session 仅复用授权用户偏好，并隔离其他用户、租户和 Session 范围。见[生命周期记录](#history-lifecycle) | — |
| `M30-G4` 承诺、到期与状态解释 | 终答证据接纳、存储创建、纠正、取消、擦除、到期索引和任务完成证据对账已有覆盖，见[目标验收索引](#evidence-goals) | `M30-37` 已验收 [CLI 到期文本承诺](#memory-chat-due-commitment)及[交付前中断恢复](#memory-chat-interrupted-commitment)。交付证据缺失时保留待兑现状态。`M30-05` 验收面向用户的状态与证据解释 |
| `M30-G5` 纠正、数据擦除与发起者区分 | 已覆盖显式偏好批准、[纠正证据和版本绑定](#history-prepared-preference-evidence)、范围擦除、[宿主擦除与对话分离](#history-autonomous-memory-erasure)。社交与会话已分别验收联合擦除 | `M30-05` 补开放表达的证据解析、其他类别及宿主回执。与 M31 联验容量回收、归档和 Erasure hold |
| `M30-G6` 删除解释与失败正文 | 已覆盖擦除后拒绝旧结果及旧证据。失败轮次的正文和结果分别保存，见[会话结算维护验收](maintenance-2026-11-conversation-outcomes.md) | `M30-05` 验收完整删除说明，`M30-09` 验收同 scope 新世代和对旧来源、摘要及在途结果的阻断 |
| `M30-G7` 记忆内容无授权效力 | `mira_m30_lifecycle_test` 覆盖当前 grant 检查，`mira_m30_preference_security_test` 覆盖越域及撤权拒绝，`mira_m36_context_admission_test` 覆盖候选准入的低权限边界。[偏好召回](#history-advisory-preference-recall)验证偏好作为带归属的可选参考进入真实 Gateway 请求 | `M30-07` 保留带授权字样的记忆与缺失当前授权的端到端验收，以及偏好与任务要求冲突时的真实模型复跑 |
| `M30-G8` 架构与契约同步 | 已实施增量持续通过本地文档、架构及平台边界检查 | `M30-08` 对照最终实现收口决策、设计、API、术语与总计划，按同一最终 Git head 收集目标矩阵 |

[Issue #111 的偏好场景](https://github.com/Linductor-alkaid/mira/issues/111)由
`M30-07` 汇总验收。Linux 离线已有批准、纠正、范围擦除和结构化单条遗忘的分段证据。
自然语言意图和目标解析仍归 `M30-05`。范围隔离和重复提及的结果分别归入 G3 和 G2。

## 2. 按交付能力查证

表中子项的完成状态由计划记录。汇总项引用这些证据。各项曾记录的延期和已补跑结果保留在
历史段落，当前统一补跑条件见第 3 节。

| 能力 | 工作项 | 已执行证据 |
| --- | --- | --- |
| 实施细则、主体绑定、低权限候选准入 | M30-01 / M30-02 / M30-04 | [生命周期](#history-lifecycle)、[实施细则与 scoped Record](#history-record-cursors)，以及 [M36 机制验收](m36-memory-agent-context-integration.md) |
| 偏好记住、审批与版本化纠正 | M30-05 已交付部分 | [结构化偏好意图](#history-preference-intents)、[偏好审批、恢复与擦除测试](#history-preference) |
| 逐记录擦除、宿主遗忘、重启续办及只读状态 | M30-05 已交付部分 | [精确范围和版本擦除](#history-scoped-record-erasure)、[宿主遗忘和派生失效](#history-host-record-forget)、[逐记录只读状态](#history-record-forget-status)、[原工作退出后的续办](#history-record-forget-resume) |
| User/Session 整范围擦除、重启回执与只读状态 | M30-05 存储与协调层 | [整范围擦除回执](#history-durable-scope-erasure)、[只读状态查询](#history-scope-forget-status)、[宿主擦除与对话分离](#history-autonomous-memory-erasure) |
| 单条纠正与遗忘的目标解析及歧义 | M30-05 已交付部分 | [当前主张精确查找](#history-memory-intent-target)、[按回复定位已写入的偏好版本](#history-reply-preference-correction)、[按相邻输入定位刚才的偏好](#history-adjacent-preference-reference)、[跨轮引用近期原话](#history-quoted-preference-reference)、[按偏好值短语定位](#history-preference-phrase-reference) |
| Mira 自主选择任务，对话遗忘表达交由普通会话 | M30-05 已交付部分 | [会话判断和宿主数据治理](#history-autonomous-memory-erasure) |
| 偏好提案准备与当前输入复核 | M30-05 已交付部分 | [按已接纳原文准备意图](#history-evidenced-preference-input)、[首次提交核对正文和目标版本](#history-prepared-preference-evidence)、[第一人称自述](#history-first-person-preference-evidence)、[第一人称自述偏好变化](#history-first-person-preference-change)、[宿主解释的原文证据](#history-interpreted-preference)、[模型解释接线](#history-model-preference-interpretation) |
| 偏好召回的归属、参考语义与字节接纳 | M30-05 已交付部分 | [带归属的偏好参考](#history-advisory-preference-recall)、[模型提案到参考宿主召回](#history-preference-host-loop) |
| 实际进入获准模型请求的记忆版本及持久计数 | M30-06 已交付部分 | [记忆使用回执](#history-admitted-memory-use)、[使用计数](#history-durable-memory-usage)、[当前工作授权入账](#history-authorized-memory-use)、[CLI 文件任务使用反馈](#memory-chat-value-signals) |
| 证据确认的记忆重要性与使用信号联合读取 | M30-06 验证事实、显式用户意图及当前工作授权读取 | [世界事实重要性](#history-verified-world-importance)、[显式偏好重要性](#history-explicit-preference-importance)、[当前工作授权读取](#history-authorized-memory-value) |
| 六类候选批处理及回执 | M30-03 | [统一批处理](#history-recording-batches)、[六类写入处置](#history-recording-receipts)、[逐行校验证据](#history-record-candidate-evidence) |
| 六类契约、人格目录、事件切片及会话资产索引 | M30-10 / M30-11 / M30-12 / M30-17 | [六类与人格](#history-systems)、[事件切片](#history-event-slices)、[持久会话片段](#history-conversation-index) |
| 从已记录原文提出人格建议 | M30-03 接通宿主待审接收器 | [人格候选交付](#history-persona-suggestions) |
| 社交目录、属性、关系及联合擦除 | M30-13 汇总 M30-18～21 | [身份、属性、双端关系与配对擦除](#history-social-foundation) |
| 世界事实及重新观察 | M30-14 汇总 M30-22 / M30-23，M30-03 接通验证事件写入，M30-38 接通消费与续跑 | [结构化事实、时间和导航重新观察](#history-world)、[验证事实写入](#history-verified-world-recording)、[世界记忆事件分页](#history-durable-world-fact-pages)、[独立进程恢复](#history-world-fact-process-crash)、[跨任务消费](#history-world-fact-session-consumption)、[周期入库](#history-periodic-world-fact-consumption)、[参考宿主联验](#history-host-memory-recovery-composition) |
| 目标持久层 | M30-15 汇总 M30-24～28，兑现证据来自 M30-46，M30-03 接纳终答承诺及重复计划 | [目标和计划存储、授权、纠正及提醒回执](#history-goals)、[派发与兑现](#history-goal-dispatch)、[终答承诺接纳](#history-evidenced-commitments)、[批量接纳](#history-batched-commitments)、[终答重复计划](#history-recurring-commitment) |
| 结算后自动记录承诺 | M30-38 已交付会话消费、来源发现与终答回执 | [终答分页、周期入库与重试](#history-conversation-commitment-consumption)、[跨进程发现及恢复](#history-conversation-commitment-discovery)、[游标提交前的恢复](#history-conversation-commitment-receipt) |
| 从普通终答提取承诺 | M30-38 已交付可配置模型分类及本地日历计划 | [模型分类与目标写入](#history-model-conversation-commitments)、[日历承诺入库](#history-local-calendar-commitments) |
| 技能目录、带版本的恢复经验与提示 | M30-16 汇总 M30-29～34，M30-03 接通技能提示候选报告，M30-38 接通来源分页、跨会话发现与周期恢复 | [技能发布、撤回、版本、授予范围及故障续办](#history-skills)、[技能提示候选报告](#history-skill-hint-candidate-report)、[技能提示来源验收](#history-durable-skill-hint-source)、[技能来源分页验收](#history-durable-skill-hint-pages)、[技能会话发现验收](#history-skill-hint-session-discovery)、[技能周期恢复验收](#history-periodic-skill-hint-recovery) |
| 社交来源账号与消息归因、自动提及、候选写入 | M30-35 / M30-40～42，M30-03 与 M30-36 的已交付部分 | [CLI 普通消息归因](#memory-chat-speaker-attribution)、[来源账号、消息证据和正文提及](#history-social-recording)、[属性](#history-social-attributes)、[有向关系](#history-social-relations)、[前序指代双证据](#history-social-references) |
| 到期派发与已确认事实恢复 | M30-43～52，M30-37 的已交付部分 | [待派发、重复计划、兑现、只读对账、准入和完成证据](#history-goal-dispatch)、[一次性目标协调层派发](#history-coordinated-goal-dispatch)、[重复计划协调层派发](#history-coordinated-recurring-dispatch)、[持久结果兑现](#history-coordinated-goal-completion-recovery)、[在途任务评估](#history-inflight-goal-recovery-evaluation)、[未决副作用核验](#history-inflight-goal-recovery-verification)、[核验后续跑与兑现](#history-inflight-goal-continuation)、[周期自动续跑](#history-inflight-goal-automatic-recovery) |
| Record 候选与持续处理 | M30-39，M30-03 与 M30-38 的已交付部分 | [多页提取](#history-social-recording)、[进度持久化](#history-record-cursors)、[结算后续跑](#history-settled-record-continuation)、[首个提取页失败后恢复](#history-record-snapshot-start)、[从结算台账重开恢复](#history-settled-record-recovery)、[待续发现](#history-pending-settled-records)、[宿主恢复推进](#history-settled-memory-recovery-advance)、[周期恢复](#history-periodic-settled-memory-recovery)、[进程强制终止和恢复](#history-settled-memory-process-crash)、[前台与恢复竞争](#history-settled-recovery-coordinator-contention)、[补齐结算台账](#history-settled-memory-ledger-repair)、[Runtime 终态证据](#history-record-before-runtime-settlement)、[进程内周期结算](#history-live-settled-memory-projection)、[Episode 与分类处置](#history-loop-episodes)、[逐行校验证据](#history-record-candidate-evidence) |

<a id="evidence-recording"></a>

写入门禁的主要证据来自[人格建议](#history-persona-suggestions)、[Record 与循环事件](#history-loop-episodes)、
[偏好](#history-preference)、[社交候选](#history-social-attributes)、[验证事实写入](#history-verified-world-recording)、
[目标候选](#history-evidenced-commitments)及[技能提示](#history-skill-hint-candidate-report)。
各自沿对应的范围与证据规则验收。
六类入口的宿主接线与回执汇总见[统一批处理](#history-recording-batches)和
[六类写入处置](#history-recording-receipts)。

<a id="evidence-goals"></a>

目标门禁的证据见[终答承诺接纳](#history-evidenced-commitments)、[目标存储](#history-goals)和[派发及兑现](#history-goal-dispatch)。

<a id="production-memory-lifecycle"></a>

### 2026-12-08 宿主接线审查与现场验收

审查基线为 Mira `d7b8d9d`，对照 DEC-070、DEC-119、DEC-156、M30 设计及现有调用点。
本机 Mirage 检出中启用工作流学习时启动独立 SQLite 存储。工作区中的对话代码用会话历史构建
按请求使用的内存索引。两条路径使用当前宿主自己的装配。该检出的 Mira 依赖版本早于审查基线，
普通对话入口未发现 `MemoryAgentService` 和 `DurableMemoryRecoveryHost` 的装配。mira-bridge
的接口反馈见[维护记录](maintenance-2026-11-26-mira-bridge-feedback.md)，生产入口需按其实际部署版本复核。

| 工作项 | 实现和调用点 | 剩余接线或缺失能力 |
| --- | --- | --- |
| M30-38、M30-04 | `InteractionCoordinator::set_memory_service`、输入确认触发 Recall、任务结算触发 Record。`ModelGateway::set_context_supplier` 在 `memory_agent_host_consumer` 已调用。`DurableMemoryRecoveryHost::start` 在安装消费者和组合宿主测试中调用。 | 生产宿主需用实际消息、终答和任务执行结果驱动同一协调器与事件源，接通正常启动和关闭。自动通用 Record 使用精确 Session scope，跨会话的 User 偏好需走已有带来源的偏好入口。持久会话索引的 `advance`、`retrieve` 仍由宿主调用。 |
| M30-05 | `prepare_memory_intent` 和可选模型解释覆盖已知偏好表达。宿主可批准或纠正指定版本，单条与整范围擦除提供提交和查询接口。 | 真实输入和独立宿主控制入口需消费这些接口并显示处置结果。开放表达及其他类别的纠正需按实测补齐。 |
| M30-09 | 现有屏障阻止被擦除范围和旧来源重新进入。 | 同 scope 新世代尚未接通。按 DEC-156 使用明确新输入重新接纳，并验证新记忆可召回且旧来源仍被阻断。 |
| M30-38 剩余类别、M30-36 | `record_memory_batch` 的直接调用点在测试。现有组合宿主装配结算 Record、技能提示、世界事实和对话承诺四路。画像和关系有类型化输入与离线用例。 | 自动触发按实际宿主来源接入。人格加载和批准、真实渠道的社交记录及跨来源身份纠正、实际环境和技能目录需联验。 |
| M30-37、M30-06 | `start_with_dispatch` 在组合测试走准入、执行及对账。记忆示例调用 `record_admitted_memory_use`，使用版本和用量查询已通。 | 生产宿主需消费已接纳承诺并观察一次实际到期任务结果，同一路径登记实际模型请求的记忆使用回执。 |

现场首验由 Mira Maintainers 与一个目标宿主的集成者负责。Mirage 是当前可核对的候选宿主，
可用同一流程验收 mira-bridge。需要具备 M30 接线的宿主构建、可用模型配置、测试主体及一个可观察且
可复跑的实际任务。模型请求只带验收语料，记录来源 ID、范围、版本与结果，凭据及用户原始正文留在宿主控制域。

| 能力 | 事件来源与触发 | 执行入口、数据去向和消费方 | 可观察结果 |
| --- | --- | --- | --- |
| 自动记录与同范围跨重启召回 | 普通消息经输入确认，终答或任务结果已持久结算 | 协调器提交 Record，沿现有写入管线落库。重启保留主体和已授权会话，下一请求自动 Recall 并由 Gateway 装配 | 记忆有来源事件，重开后入模请求出现相同范围内的记录或片段。 |
| 跨会话偏好和纠正 | 已接纳的普通输入含可解释偏好或对旧值的纠正 | 协调器准备证据和目标，按已有批准或纠正路径存入 User scope。新会话的 Gateway 消费当前有效版本 | 新会话可以引用旧值。纠正生效后能看到新版本和原文出处，旧版本退出召回。 |
| 擦除和新输入 | 用户经独立宿主入口提交精确擦除。之后提供明确新输入 | 擦除 owner 清理记忆及索引并返回回执。新世代随后从正常写入入口接纳新证据 | 可见擦除状态。后续请求不再读取旧内容，旧来源重投受阻，新输入可再次入库并召回。 |
| 人格与社交 | 版本化宿主配置和真实渠道的已记账消息 | 当前人格进入 Gateway。消息经来源账号与证据映射进入画像和关系 owner，相关任务消费已授权对象 | 模型请求带当前人格版本。能按真实发言归因召回画像，同名歧义可见。 |
| 世界事实与技能 | 实际任务的动作核验事件和技能运行结果已提交 | 类型化 owner 记录当前环境事实或版本化技能经验，后续任务或恢复规划按当前环境和发布版消费 | 事实有可追溯观察。后续任务命中适用事实或经验，过期事实触发重观。 |
| 目标与使用反馈 | 已接纳承诺到期。Gateway 完成实际含记忆的请求 | 现有派发器交给宿主执行并核对完成证据。协调器按实际使用回执入账 | 可见任务和完成回执。可查询实际进入请求的记忆版本及其使用次数。 |

Linux Debug 复跑以下参考宿主和组件组合，通过 **16/16**。文档检查通过。现场场景待接线后执行，
首条闭环通过后展开剩余类别和跨平台矩阵。后续增强按真实复现记录排期。

```bash
ctest --test-dir build/debug -j 6 --output-on-failure \
  -R '^(mira_memory_agent_host_consumer_test|mira_m36_(context_admission|memory_agent|memory_agent_lifecycle|memory_agent_model)_test|mira_m30_(lifecycle_test|recording_test|scope_forget_test|preference_lifecycle_test|settled_memory_recovery_poller_test|conversation_index_test|world_fact_test|goal_commitment_consumer_test|persona_test|skill_hint_source_test|social_erasure_recovery_test))$'
cmake --build build/debug --target docs-check
git diff --check
```

## 3. 里程碑关闭与补跑

`M30-07` 管理验收覆盖和环境证据，`M30-08` 管理最终契约同步。所有实施项、门禁、
目标宿主场景和对应矩阵的复跑证据齐备后才关闭 M30。

| 未执行或待完成 | 负责人 | 补跑条件 |
| --- | --- | --- |
| 当前分支的完整远端 CI，包括 Windows/MSVC、Android/NDK 及仓库指定 sanitizer 组合 | Mira Maintainers | 推送被测提交并触发完整平台矩阵，保存同一 head 的 CI run 与平台结果。早期偏好主干 CI 只覆盖其被测版本 |
| 社交账号推断、多方指代和生产事件触发 | Mira Maintainers、Mirage 宿主集成者 | 使用 QQ/B 站合成双来源和生产 Adapter 场景验收 M30-36，覆盖多方群聊、同人多账号、同名不同人、反证纠正、跨环境隔离与擦除 |
| 技能、世界事实和目标的真实宿主联动 | Mira Maintainers、宿主集成者 | 世界记忆已通过 [Linux 参考宿主的强制终止恢复](#history-world-fact-process-crash)。接通生产授权及技能目录后补 M30-16 的宿主和真实环境验证。验证世界事实过期重观，并在 M30-37 检查漏触发、重复、取消、纠正、兑现和进程退出恢复 |
| 价值信号进入容量策略 | Mira Maintainers、宿主集成者 | CLI 已接通任务召回版本的使用入账和授权读回，协调层测试补充撤权和重放。接入能提供明确评估和 `TaskFactVerified` 的宿主任务后，复验世界事实确认值。M31 验证容量策略读取 |
| 真实模型的提取、巩固、召回质量及长会话稳定性 | Mira Maintainers、宿主集成者 | 固定端点、模型、测试语料与真实工作负载，提交可复跑的准确率、延迟及稳定性结果 |
| 自动记忆生命周期与宿主擦除 | Mira Maintainers、宿主集成者 | M30-05 接通宿主独立控制路径并复跑实际对话与授权。M30-09 接通新世代后复跑来源回灌。M31 验收自动衰退、保留、归档、容量回收与擦除屏障 |
| 生产宿主调度待续的结算 Record | Mira Maintainers、宿主集成者 | Linux 离线已验证进程内自动结算、周期续跑及强制终止恢复。M30-38 接入生产终态和六类事件触发后，用生产授权和存储拓扑复跑原终态水位、页回执、幂等、Executor 派发背压与擦除屏障 |

### 2026-12-14 M30-07 分支 CI 修复与复验

[8d304ec 的 CI](https://github.com/Linductor-alkaid/mira/actions/runs/49195210755) 有 6 项失败。
修复 MSVC 的 `std::chrono::last` 遮蔽、NDK 的时间整数到 JSON 转换、Android 安装前缺少
`mira_memory_host` 以及宿主 clang-tidy 诊断。CLI 测试按 UTF-8 读写事件文件。

TSAN 报告的两组访问均由 `walIndexWriteHdr` 写入，与另一连接的 `walIndexTryHdr` 或
`walTryBeginRead` 读取交错。随仓 SQLite 3.53.4 的 `sqlite3.c` 在 `tag-20200519-1`
说明了双份头部、内存屏障和校验重试。仅在 `mira_m7_tool_runtime_skill_test` 的 TSAN
构建中对该写函数登记 `race` 例外，保留双连接并发、重开、擦除和跨租户断言。该函数栈内
的其他竞争也可能被遮蔽，升级 SQLite 或 TSAN 时由 Mira Maintainers 移除例外复测。

`8d304ec` 加本次修复，Ubuntu 24.04 x86_64，GCC 13.3，离线测试结果如下。

- `cmake --preset debug && cmake --build build/debug -j4 && ctest --test-dir build/debug -j4 --output-on-failure` 通过 234/234。
- `cmake --preset tsan && cmake --build build/tsan --target mira_m7_tool_runtime_skill_test -j5` 后，
  `setarch x86_64 -R env TSAN_OPTIONS=halt_on_error=1 ctest --test-dir build/tsan -R '^mira_m7_tool_runtime_skill_test$' --repeat until-fail:20 --output-on-failure` 通过 20/20。
- NDK 26.3.11579264、API 24 按 [CI](../../.github/workflows/ci.yml) 的 Android 两个 Release
  preset 构建、安装并通过 `RunAndroidConsumerLink.cmake`，不含设备运行。
- `cmake --build build/debug --target format-check docs-check sbom-check platform-boundary-check architecture-check`
  通过。clang-tidy 18.1.8 按 `-p build/debug` 检查 `src/host/*.cpp` 及其余改动的生产编译单元，修复后通过。
- `python3 tools/notify_ci.py --pr <编号> HEAD` 等待同一提交的 push 和 PR 结果，终端及可用的
  `notify-send` 各通知一次。模拟验证旧提交、其他 PR、排队、成功、失败、超时和 API 错误。
  Windows/MSVC 和完整远端矩阵由 Mira Maintainers 在对应 PR 保存同一提交的运行链接，
  不据本地结果关闭 M30-07。

`0de4c4d` 的 [push](https://github.com/Linductor-alkaid/mira/actions/runs/49201927111)
及 [PR](https://github.com/Linductor-alkaid/mira/actions/runs/49201966745) 已通过 Android 和
quality。MSVC 继续编译时暴露代码页、宏字符串化及系统时钟精度差异。为 Mira 目标指定
`/utf-8`，把转义样本移出断言宏并按 `system_clock::duration` 构造学习记录。上述 Linux
Debug 环境重建后 `ctest --test-dir build/debug -R '^mira_(text_segmentation_contract|m13_learning_persistence|m30_preference_intent|m30_recall_groups)_test$' --output-on-failure`
通过 4/4。PR 的 TSAN 在 CLI 测试仍有回环请求时达到 90 秒，TSAN 与 Windows 的多进程
用例总预算改为 180 秒，单进程等待和断言不变。`cmake --build build/tsan --target mira_memory_chat`
后 `setarch x86_64 -R ctest --test-dir build/tsan -R '^mira_memory_chat_process_test$' --output-on-failure`
通过，用时 83.46 秒。MSVC 复验及最终矩阵继续由 Mira Maintainers 在 PR #133 取证。

`ef8b10a` 的 [push](https://github.com/Linductor-alkaid/mira/actions/runs/49210273103)
及 [PR](https://github.com/Linductor-alkaid/mira/actions/runs/49210277569) 仅 Windows 测试失败。
CLI 按完整行匹配使用次数，兼容 CRLF。恢复探针按成功回调计满四页，关闭前要求零失败，
关闭时仅允许额外一页被取消，仍要求写入和应用各三次。上述 Linux Debug 环境重建后，
`ctest --test-dir build/debug -R '^mira_m30_world_memory_kill_matrix$' --repeat until-fail:30 --output-on-failure`
通过 30/30，`mira_memory_chat_process_test` 在原始输出和模拟 CRLF 标准错误输出下均通过。
Windows 实际结果由 Mira Maintainers 在 PR #133 随同一提交的完整矩阵保存。

`5b84276` 的 [push](https://github.com/Linductor-alkaid/mira/actions/runs/49217691610)
及 [PR](https://github.com/Linductor-alkaid/mira/actions/runs/49217695294) 仅 Windows Debug 的
`mira_m30_settled_memory_recovery_poller_test` 失败。Linux Debug 临时将重开后的 Record 间隔
调为 1 ms，第 2 次复现任务接纳核对遇到协调器繁忙。两条路径均以 `try_to_lock` 获取提交锁。
测试在重开时先核对已完成的周期任务，再授权 Record，确认后者成功回调。保留调度零失败、
零新提交和两次输入断言。按 1 ms 复测通过 50/50，恢复原 10 ms 后重建该目标，
`setarch x86_64 -R ctest --test-dir build/debug -R '^mira_m30_settled_memory_recovery_poller_test$' --repeat until-fail:10 --output-on-failure`
和同命令替换为 `build/tsan` 各通过 10/10。远端复验由 Mira Maintainers 在 PR #133 取证。

`3e3fca4` 的 [push](https://github.com/Linductor-alkaid/mira/actions/runs/49223297501)
通过。[PR](https://github.com/Linductor-alkaid/mira/actions/runs/49223305489) 仅 Clang Debug
的 `erase_record` 断言失败，原日志未输出错误，无法确认具体原因。将 200 ms 的注入超时限定在
暂停 worker 和检查超时后记录仍在的阶段，后续擦除与回放恢复存储默认预算，补充安全错误消息。
上述 Linux Debug 环境重建该目标后，
`ctest --test-dir build/debug -R '^mira_m30_record_erasure_test$' --repeat until-fail:30 --output-on-failure`
通过 30/30，Clang Debug 及其余矩阵由 Mira Maintainers 在 PR #133 保存远端结果。

### 2026-12-08 命令行宿主与真实模型首验

Linux Debug 新增 [`mira_memory_chat`](../api/durable-memory-host.md#运行命令行记忆宿主)，按
M30-38、M30-04 和 M30-07 接线。回环 HTTP 用例 `mira_memory_chat_process_test` 运行独立进程，
检查实际请求、SQLite 记录和使用反馈。真实模型联验使用本机已配置的 HTTPS Chat Completions
模型 `gpt-6.1-sol` 和临时独占数据目录，模型和数据目录配置沿上面的宿主用法。真实调用只发送两条
测试输入，进程退出后移除测试数据。

| 能力 | 事件来源与触发 | 执行入口、数据去向和消费方 | 实测结果 |
| --- | --- | --- | --- |
| 普通对话自动记录 | 标准输入触发 `submit_input`，`ConversationLoop` 从已注册 sink 收到消息。真实终答生成 `ConversationSettled`，Runtime 确认终态 | 协调器调用 `record_settlement`，Memory Agent 从共享 FileEventStore 提取 Episode，走持久 Record 页写入 SQLite Session scope | 实际模型两次均结算成功，每次写入 1 条。回环测试另核对 Episode 的 Session、来源事件 ID 和陈述。 |
| 用户偏好跨进程使用 | 已确认输入含 `请记住偏好：answer.language=中文`，本地用户批准。关闭后同目录启动并提交 `What is 6 times 7? Explain briefly.` | 协调器从原输入解析偏好证据，写入 User scope。新输入确认触发 Recall，Gateway 把已获准的当前偏好准入实际请求并由协调器入账 | 新 Session 采用原记录 `8990c3c6b325a155d5bdfcf8d5c758ed` 的 v1，请求 `11f3e4d8854140418f55c47128fb4a7b` 返回中文答案 42。回环测试还核对旧 Session 的 Episode，以及同一数据库内另一用户的偏好均未进入请求。 |

Linux Debug 全量通过 233/233，包含 43 项 M30 测试。`docs-check`、`architecture-check`、
`platform-boundary-check` 和改动文件的格式检查通过。

现场复验由 Mira Maintainers 与目标宿主集成者负责。条件是目标版本在其默认对话入口装配持久记忆，
提供一个可重开的真实会话和一个带观察结果的实际设备任务。用相同的结算与入模回执核对同 Session
的 Episode 召回，并接通纠正、独立擦除和擦除后重新接纳。M30-38 保持 `In Progress`。

### 2026-12-08 同一会话重启续聊

Linux Debug 下使用 [`mira_memory_chat`](../api/durable-memory-host.md#运行命令行记忆宿主)
和已配置的 HTTPS 模型 `gpt-6.1-sol` 运行三次独立进程。首次提供测试项目代号
`Juniper-421` 并要求只答 `OK`。以同一目录重启，只询问刚才的项目代号，模型答出原值。
索引保持同一 Session ID，水位从 9 推进到 18，两轮各写入 1 条 Session Episode。
再用 `--new-session` 重启并询问项目代号，响应未出现原值，新 Session 的索引从自身事件推进。

| 事件来源与触发 | 执行入口和数据流 | 消费方和可观察结果 |
| --- | --- | --- |
| 输入汇接收用户发言，ConversationLoop 记录终答，协调层结算本轮新 Task | 结算后由 Kairo 推进 `SqliteConversationIndex::advance`。重启从宿主归属记录找到同一 Session，新任务入模前按精确 Session scope 读取最近片段并保留来源 | Gateway 按原生 User 和 Assistant 角色准入历史发言，当前用户输入排在历史之后。宿主报告索引水位，模型可引用前一进程的输入。 |

回环测试核对历史发言的角色与顺序，同时验证新 Session 隔离和已批准 User 偏好的独立召回。
协调层路由测试覆盖稳定 ID 重复打开、同一会话中的不同 Task、跨主体拒绝及人工接管后的拒绝。
Linux Debug 全量测试通过 233/233，其中包含 43 项 M30 测试。文档、架构和平台边界检查通过。
M30-38 继续由 Mira Maintainers 和 Mirage 集成者负责目标宿主复验。补跑需要更新 Mira 依赖，
将 Mirage 当前会话归属和默认对话入口接到同一持久链路，并执行一个有观察和验证结果的设备任务。

<a id="memory-chat-preference-controls"></a>

### 2026-12-08 命令行宿主偏好纠正和精确擦除

本节记录 DEC-266 前的验证。[当前默认对话路径](#memory-chat-autonomous-preferences)使用 Mira 的自主选择。

在 Linux Debug 上用 [`mira_memory_chat`](../api/durable-memory-host.md#运行命令行记忆宿主)
和 HTTPS 模型 `gpt-6.1-sol` 联验。先保存 `answer.language=German`，批准纠正为 `Chinese`，
再拒绝改为 `Spanish`。用 `--new-session` 询问三角形的定义，并请模型遵循已保存的语言偏好。
模型用中文作答，`memory-use` 只有获准的替代记录（新 ID、版本 1）。关闭模型配置后执行
`--forget-preference answer.language`，回执为 `Complete`，删除目标的 1 条记录和 1 个版本。
再开新会话提出同一问题，模型用英文作答，宿主无 `memory-use` 回执。

| 事件来源与触发 | 执行入口和数据流 | 消费方和可观察结果 |
| --- | --- | --- |
| 当前主体的对话输入被解析为对既有偏好的纠正，用户批准、拒绝或提交相同值 | `prepare_memory_intent` 和 `submit_preference_intent` 绑定当前输入及目标版本，`decide_preference` 消费宿主确认。获准的替代记录写入 SQLite User 范围，历史记录转为 `superseded` | 宿主展示旧值、版本和拟替换值，并报告审批结果。新 Session 的 Recall 与 Gateway 仅消费当前记录，回执可核对 ID 和版本 |
| 操作者对独占数据目录执行 `--forget-preference KEY` | Runtime 打开一个绑定当前主体和 User scope 的控制 Task。Kairo 有限作业调用 `resolve_memory_target`，再将操作 ID、记录 ID 和预期版本交给 `submit_forget_intent`，并等待擦除结算 | CLI 报告状态和删除计数。后续新会话的模型请求不再携带该偏好。旧对话发言和其他历史记录按各自的保留契约处理 |

回环 HTTP 进程测试核对批准、拒绝、相同值、跨用户隔离和擦除后的实际请求内容，并检查
SQLite 替代关系、记录删除和再次擦除的 `not-found` 回执。Linux Debug 全量通过 233/233，
其中含 43 项 M30 测试。文档、架构、平台边界和格式检查通过。

M30-05 和 M30-38 继续由 Mira Maintainers 与 Mirage 集成者负责。目标宿主按 DEC-266 接通
默认对话与数据管理入口后，在其持久目录复验自主偏好和擦除并执行实际设备任务。整 Session 擦除与旧范围阻断
见下方验收记录。M30-09 的同范围新输入接纳仍需实现和验收。

<a id="memory-chat-autonomous-preferences"></a>

### 2026-12-09 Mira 自主选择跨会话偏好（原 User 路径）

| 事件来源与触发 | 执行入口和数据流 | 消费方和可观察结果 |
| --- | --- | --- |
| 当前对话收到普通偏好自述或纠正，证据解析成功 | `prepare_memory_intent` 绑定原输入、当前主体和目标版本。`ConversationLoop` 提供空参数 `retain_preference` 工具。模型可调用工具选择该证据 | 模型收到待结算的选择回执。未调用时直接答复，SQLite 保留原状态 |
| 模型选择该证据且对话成功答复 | Kairo 作业通过 `submit_preference_intent` 和原偏好事务写入当前主体的 User scope | CLI 报告 `decision=agent`、记录 ID 和版本。纠正将旧值转为 `superseded`，同值保留版本。对话失败时终止写入 |
| 同主体在新进程开启新会话并提出普通问题 | Recall 读取当前 User 偏好，Gateway 将当前版本作为参考装入获准模型请求 | `memory-use` 回执列出实际准入的记录 ID 和版本。跨主体请求无法取得该偏好 |

回环 HTTP 进程测试检查自主保存、纠正、主动跳过、选择后答复失败、同值、跨进程与跨会话
准入、身份隔离及精确擦除。记录级验证仍为 `unverified`。Linux Debug 233/233 通过，
含 43 项 M30 测试。格式、文档、SBOM、平台边界和架构检查通过。

使用 HTTPS `gpt-6.1-sol` 和独立临时目录。模型从自述 `I prefer to communicate in German.`
选择保存偏好。用 `--new-session` 重启后，`memory-use` 报告原记录的版本 1。模型随后自主
选择将偏好纠正为 `Chinese`，SQLite 记录替代关系。再次开启新进程和新会话，Gateway 只准入
当前版本，模型用中文回答三角形定义。早期模型调用在等待响应头时超时，CLI 将单次模型请求
及首字节预算设为 60 秒，有准备偏好证据的整轮预算设为 90 秒，复跑通过。

Mirage 的隔离服务验证见[普通对话自主偏好联验](#mirage-autonomous-preferences)。

<a id="memory-chat-speaker-preferences"></a>

### 2026-12-09 CLI 发言者偏好社交画像

| 事件来源与触发 | 执行入口和数据流 | 消费方和可观察结果 |
| --- | --- | --- |
| 本地受信入口收到当前账号的普通偏好自述或带支持字段的纠正 | `extract_social_preference` 从当前原文提取候选。`ConversationLoop` 让 Mira 自主选择 `retain_preference`。答复成功后 Kairo 作业追加原文事件、通过 `index_message` 解析发言者，并经配对的 SQLite 存储保留 `SelfReported` 断言 | 诊断报告 `decision=agent` 和写入计数。跳过和失败轮次不写画像。偏好更新追加带新证据的断言 |
| 同一账号开始新会话或重启 CLI | Social Directory 按账号映射和字段选出最新自述，Gateway 按 `RetrievedMemory` 准入 `use=advisory` | 实际模型请求只携带当前发言者的当期偏好。`memory-use` 记录准入的记录和版本。当轮输入独立进入请求 |
| 当前本地操作者运行 `--forget-preference KEY` | 按账号和键逐条发出精确范围与版本的擦除请求 | 报告对应记录状态。对方账号和独立会话历史按各自契约管理 |

Linux Debug 233/233 通过。回环模型进程测试核对两个账号的不同画像、同账号跨会话和重启、
纠正、跳过、失败轮次、字段擦除、Gateway 实际请求及 Episode 回归。HTTPS `gpt-6.1-sol`
自主保留德语偏好。新进程的新会话携带这项画像，同时 Mira 按当轮请求用中文回答三角形定义。
Mira 随后自主保留改用中文的自述。再次重启只准入新断言，模型用中文回答质数定义。
首次纠正遇到响应头超时，独立轮次复跑通过。

<a id="memory-chat-natural-preferences"></a>

### 2026-12-09 CLI 自然表达的偏好留存

| 事件来源与触发 | 执行入口和数据流 | 消费方和可观察结果 |
| --- | --- | --- |
| 受信本地账号在普通对话中发言，固定解析器未识别其中的偏好 | `ConversationLoop` 提供 `retain_social_preference`。Mira 可选择交流语言或回答风格字段，并给出当前输入中的精确引文 | 工具反馈选择结果。只有答复成功后，Kairo 作业才登记来源事件并通过 Social Directory 写入该发言者的 `Inferred` 断言 |
| 同一账号在新进程的新会话中发言 | CLI 按账号和字段查询社交画像，从结果中选出最新断言，Gateway 把它作为 `RetrievedMemory` 准入 | HTTP 请求中的候选带原文、`use=advisory` 和 `verification=unverified`。Mira 按当轮语境选用 |

Linux Debug 233/233 通过。回环 HTTP 验证了完整自然表达、主动略过临时要求、来自历史消息的
引文拒绝、选择后答复失败和进程重启后的实际召回。使用 HTTPS `gpt-6.1-sol` 时，首次自然表达
得到当轮回应，模型略过持久写入。复跑时，对方用自然语言表达希望今后使用项目符号，Mira
选择原文并保存为未验证推断。新进程的新会话只准入这条新记录，Mira 分条解释了三角形的
三个基本性质。另一个会话明确要求单段回答，Mira 用单段解释了质数，且未保存该临时要求。
Mira Maintainers 和 Mirage 集成者负责在产品对话入口复用原文选择策略，使用部署配置重跑以上场景。

<a id="memory-chat-agent-persona"></a>

### 2026-12-09 CLI 启动加载人格版本

依据 DEC-120，普通对话启动时读取独占状态目录中的 `agent-persona.json`。`run_dialog` 将
本地租户、稳定 Agent ID 和版本交给 `AgentPersonaCatalog`。`chat` 为已路由的 Task、Session
和 epoch 绑定快照供应器。`ModelGateway` 在对话请求及工具续轮中把生效版本组装为 System 项。
社交画像在同一请求中仍以 User 角色提供可选上下文。后续启动读取已提交的新版本。

`mira_memory_chat_process_test` 在回环请求中核验人格和画像的角色、工具续轮、重启读取版本、
旧版本退出请求、其他目录隔离及无效版本在发送前报错。Linux Debug 全量 233/233 通过。
HTTPS `gpt-6.1-sol` 在同一状态目录的两个进程和新会话中，分别按测试版本 1 和版本 2
回答 `Mira Cedar`、`Mira Maple`。脚本和脱敏结果保存在本机 `.zcode/plans/m30-mirage-episode/`。
Mira Maintainers 和 Mirage 集成者在产品版本接入人格配置后复跑。M37-02/04 继续负责
Mira 自主形成和修订人格的持久化路径。

<a id="memory-chat-older-history-recall"></a>

### 2026-12-08 跨重启召回较早的会话发言

命令行宿主按 [DEC-122](../decisions/DEC-122-durable-conversation-index.md) 的事件水位续建索引，
复用 [DEC-147](../decisions/DEC-147-lexical-segmentation-and-query-composition.md) 的 SQLite 词法检索。

| 事件来源与触发 | 执行入口和数据流 | 消费方和可观察结果 |
| --- | --- | --- |
| 同一已授权会话在重启后收到普通用户输入 | Kairo 有限作业推进 SQLite 索引，用当前消息按精确 Session scope 检索。合并近期与相关片段并按资产 ID 去重，沿用四个片段和 2,048 估算 token 的预算 | Gateway 保留来源事件、发言顺序与原生角色，在当前问题前回放选中片段。新会话只检索自身事件 |

Linux Debug 实机使用 HTTPS 模型 `gpt-6.1-sol` 写入 `Alderlock` 检查的验收标签 `Marigold-739`。
用回环模型填充 17 轮独立话题，经 SQLite 核对该标签已不在最新四个片段中。再用原 HTTPS 模型
跨进程询问原检查标签，同一 Session 答出 `Marigold-739`，索引推进至 171。换新 Session 提出
同一问题，模型答 `UNKNOWN`。回环进程测试覆盖实际 HTTP 请求中的去重、角色、顺序与隔离。
Linux Debug 全量通过 233/233，含 43 项 M30 测试。文档、架构、平台边界及格式检查通过。

本机 Mirage 工作区基于 `f83a647`，实际检出的 Mira 依赖为 `a70f10a`。普通对话和工具对话分别
由 `complete_dialog_turn` 与 `complete_harness_turn` 进入 `DialogRecallScope`，当前从产品会话快照
构建按请求使用的内存索引。工作流经验使用独立的 SQLite 写入路径。M30-38 产品验收仍由
Mira Maintainers 与 Mirage 集成者负责。升级所用 Mira 版本后，复用该 Gateway 接点组合获准记忆，
将已归属的真实发言及终态接到同一持久事件源，重跑上述会话场景并验收实际设备任务的结算与召回。

<a id="memory-chat-verified-file-task"></a>

### 2026-12-08 实际文件检查任务的自动记忆

Linux Debug 命令行宿主使用 HTTPS 模型 `gpt-6.1-sol` 和临时数据目录。模型通过工具读取
操作者选定的 7,319 字节文件，第一轮只回复 `ACK`。任务结算自动写入一条 `EnvironmentFact`
和一条 `Episode`。SQLite 记录的事实为 `file.size_bytes.observed=7319`，版本为 1，来源包含
原生观测与验证事件。删除验收文件，重启并在同一会话询问先前测得的大小，模型答 `7319`，
`memory-use` 登记该记录的版本 1。启动新会话提出同一问题，模型答 `UNKNOWN`。

| 事件来源与触发 | 执行入口和数据流 | 消费方和可观察结果 |
| --- | --- | --- |
| 操作者选定文件，模型在当前任务中调用 `inspect_file_size` | Kairo 上的 ConversationLoop 执行原生文件大小检查，发布 `ObservationRecorded`。可信 lease 验证字节数后，通过 `VerifiedFactPublisher` 将观测发布到当前 Session 范围 | 模型收到结构化字节数。宿主打印验证事件 ID。无有效观测时任务失败 |
| 当前任务完成并结算，随后在同一个会话中收到新的相关问题 | 协调层自动触发 `MemoryAgentService` 的 Record，向 SQLite 写入已验证事实。下次 Recall 按当前会话范围读取，Gateway 对候选执行准入 | 后续模型使用有来源和版本的历史观测。`memory-use` 记录本次实际准入版本 |

回环进程测试使用真实本地文件，检查工具结果、两条来源、模型请求中的记忆版本、跨会话隔离、
文件缺失时的失败结算和事实数量。验证事实契约测试覆盖错误 Session 范围的拒绝及 v1 事件的范围校验。
Linux Debug 全量通过 233/233，其中包含 43 项 M30 测试。文档、架构、平台边界及格式检查通过。
Mirage 默认对话和设备任务由 Mira Maintainers 与 Mirage 集成者负责复验。补跑条件为采用支持
DEC-263 的 Mira 版本，将宿主真实工具的受信观测、任务结算及后续 Gateway 请求接至同一持久链路。

<a id="memory-chat-speaker-attribution"></a>

<a id="context-time-annotations"></a>

### 2026-12-10 模型上下文的紧凑时间标注

M30-53 按 [DEC-270](../decisions/DEC-270-context-time-annotations.md) 接通以下路径。

| 来源与触发 | 执行入口、数据去向和模型可见内容 |
| --- | --- |
| 对话或任务发起模型推理 | `ModelGateway::infer` 固定本次调用的当前时钟，`admit_model_request` 将日期、时分及宿主的 UTC 偏移加入系统上下文。 |
| 用户消息入队、会话循环记录助手发言 | 入队时间随 `UserMessageInjected` 进入 FileEventStore，助手使用 `AssistantSpeech` 事件时间。SQLite 保存片段中发言的原始时间，Gateway 准入后按同一组规则处理用户与助手发言。CLI 重开旧索引时可从原事件取回缺失时间。 |
| 对话或任务召回带时间的记忆 | Memory Agent 和 CLI 为召回项附上结算时间、有效起点或承诺创建时间，Gateway 以五分钟窗口合并准入条目的时间标注。精确的承诺到期时间仍可用于执行与推理。 |

`mira_m36_context_admission_test` 固定墙钟核对两种发言角色合并、记忆独立分组、精确五分钟边界、
跨日历边界及上下文顺序。`mira_memory_chat_process_test` 核对独立进程发出的 Chat Completions 请求，
验证当前时钟、UTC+08:00、重启读取旧索引后的时间回填和缺失时间的发言正文。
Linux CLI 以临时会话向已配置的 HTTPS `gpt-6.1-sol` 提交一条合成输入，要求读回上下文的日期、
时间和 UTC 偏移，答复的 UTC+08:00 时间落在请求时钟的三分钟校验窗内。历史标注的格式和取舍由确定性请求测试验证。

```bash
cmake --build build/debug -j 8
ctest --test-dir build/debug -j 10 --output-on-failure
cmake --build build/debug --target format-check docs-check sbom-check platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **233/233**。构建和 CTest 日志见 `/tmp/mira-m30-context-time-build.log`
和 `/tmp/mira-m30-context-time-ctest.log`。

目标产品宿主联验由 Mira Maintainers 与宿主集成者在其默认对话入口启用本版 Core 后补跑，
使用该宿主的 UTC 偏移、历史消息及真实召回，核对实际请求。

### 2026-12-10 CLI 普通消息的发言者归因

| 事件来源与触发 | 执行入口和数据流 | 消费方和可观察结果 |
| --- | --- | --- |
| 受信本地入口的短消息已投递给当前 `ConversationLoop` | 循环持久写入 `UserMessageInjected`。对话返回后，CLI 在 Kairo 有限作业中核对当前 Session、Task、Runtime 和原文，再调用 `index_message`，以持久事件为证据绑定本地账号 | SQLite 保存来源位置、摘要和发言对象。普通消息及模型答复失败的已投递消息都有 `social-message` 诊断。同一账号在新进程及新会话沿用原对象 |
| Mira 选择保留当前消息的偏好，且本轮成功答复 | CLI 将已登记位置提交给类型化画像入口。社交证据读取解码原事件正文并复核原文摘录 | 画像记录引用相同的 `UserMessageInjected`。后续交互按当前发言者读取带来源的可选上下文 |

`mira_memory_chat_process_test` 核对普通消息、失败答复、同账号跨会话、另一账号在正文中引用旧账号、
带引号的偏好原文，以及画像与归因引用的同一原事件。既有社交测试覆盖原文事件兼容读取。

在独占临时目录用配置的 HTTPS 模型 `gpt-6.1-sol` 完成两轮普通问答。第二次启动时开启新会话。
`social.db` 中的两条消息具有不同的事件 ID 和会话 ID，发言对象一致。Linux Debug 全量
233/233 通过，文档、格式、架构、平台边界及 SBOM 检查通过。其余入口的账号绑定、跨平台身份与
关系召回由 Mira Maintainers 在受信入口接通后使用多个来源账号验证。

<a id="memory-chat-value-signals"></a>

### 2026-12-10 CLI 文件任务的实际记忆使用反馈

| 事件来源与触发 | 执行入口和数据流 | 消费方和可观察结果 |
| --- | --- | --- |
| 只读文件检查结算，随后的同一会话问题触发 Recall | Memory Agent 读取当前 Session 的已验证事实。Gateway 为实际准入且获准响应的请求发出使用回执 | 模型收到精确版本的历史观测。未获准的模型响应不产生回执 |
| 对话模型调用返回，原任务仍有效 | Kairo 有限任务交给 `record_admitted_memory_use`，SQLite 以请求、记录及版本去重。CLI 在结算前调用 `read_memory_value`，协调层确认原工作、主体及精确范围 | `memory-value` 报告当前版本的持久 `use-count`，有确认值时一并报告。Session 文件观测沿 DEC-263 写入，此场景无独立确认值 |
| 操作者从控制入口擦除原 Session | SQLite 删除事实的记录版本、使用计数和去重行。旧会话受擦除屏障约束 | 新会话的模型请求不再携带该事实，CLI 无原版本的使用回执或读回结果 |

`mira_memory_chat_process_test` 用实际的 7319 字节文件和回环 HTTP 模型核对请求中的观测。
服务返回 HTTP 400 时计数仍为空，随后两个独立进程对同一版本读回 `1` 和 `2`。验证了私有目录
隔离、擦除及新会话请求。`mira_m30_lifecycle_test` 另外验证同一回执重投只计一次，以及撤权和
错误工作世代下的拒绝。CLI 的社交画像与技能继续使用各自的宿主范围入账。

Linux Debug 全量 233/233 通过，包含 43 项 M30 测试。文档、格式、架构、平台边界和 SBOM 检查通过。
真实 HTTPS 模型 `gpt-6.1-sol` 在文件检查阶段等待响应头超时。普通消息归因联验通过后再次
复跑文件任务，仍在同一阶段超时，端到端验收待补。
Mira Maintainers 在模型端点恢复后，用独占临时目录执行 `--inspect-file` 测量样本文件，随后重启两次
并在同一会话追问历史字节数，核对两次实际答复、精确版本及计数，再擦除原会话并检查新会话请求。

<a id="memory-chat-file-skill"></a>

### 2026-12-09 命令行宿主文件检查技能

| 事件来源与触发 | 执行入口和数据流 | 消费方和可观察结果 |
| --- | --- | --- |
| 本地操作者在 `--inspect-file` 下发起任务 | CLI 在 Kairo 有限作业中验证并发布固定版本的只读 Workflow，并同步当前 `Procedure` 到 SQLite 工作环境范围 | 同版本投影有稳定记录 ID。文件路径由宿主绑定，模型接到检查工具规格 |
| 模型调用文件检查工具，技能子运行成功，外层任务结算 | ConversationLoop 经发布目录调用 `WorkflowRuntime` 的技能 handler。文件工具读取真实字节数，沿 `VerifiedFactPublisher` 发布当次 Session 观测。若模型选择保留方法，宿主在任务结算后按子 run 的事件写入 `SkillHint` | 模型收到当次字节数，宿主报告 `file-skill-run`、`file-observation` 和可选的 `skill-memory`。缺少成功观测的任务不会保留方法 |
| 新进程再次进入文件检查 | CLI 按本地工作环境和当前描述符读取已存 `Procedure`、`SkillHint`，由 Model Gateway 准入；原生工具读取实际文件 | 模型请求携带原记录版本，`memory-use` 和 SQLite 使用计数可核验。另一私有目录和普通对话不提供这些技能候选 |

`mira_memory_chat_process_test` 在回环模型请求中验证首次写入和重启后的两条记录准入、失败或未选中
时无提示写入，以及换用 69 字节文件后得到新观测。技能记忆只记录发布及测量方法。

Linux Debug 全量 233/233 通过。文档、格式、架构、平台边界及 SBOM 检查通过。
真实模型的完整技能链路仍待验收。本地 HTTPS 模型 `gpt-6.1-sol` 已调用工具并产生文件验证事件，
最终答复在等待响应头时超时，任务未成功结算。Mira Maintainers 在工具模型稳定响应后，用同一
私有目录对两个不同大小的测试文件运行两次 CLI，核对实际字节数及首次写入的技能提示版本在
新进程中的准入回执。

Mirage 当前 Workflow 事件桥以 `MemoryEventStore` 实现，已发布工作流可调用技能，但未形成技能
来源的跨进程持久链路。Mira Maintainers 与 Mirage 集成者负责在 Mirage 采用持久事件库和版本化
工作流目录后，使用实际桌面任务复验技能结算及重启消费。本次暂以 CLI 文件检查验证该能力。

<a id="memory-chat-agent-commitment"></a>

### 2026-12-09 普通对话的一次性承诺

| 事件来源与触发 | 执行入口和数据流 | 消费方和可观察结果 |
| --- | --- | --- |
| Mira 在普通对话中自主选择有明确时限的后续事项 | `retain_commitment` 在当前任务暂存终答原句和等待秒数。任务成功结算后，CLI 在 Kairo 有限作业中用耐久结算回执调用 `record_conversation_commitment`，按当前主体和原终答写入 `goals.db` | `commitment-record` 报告目标与原终答事件 ID。终答不含所选原句时拒绝写入，任务失败时不提交选择 |
| 同一私有目录重启，在新会话继续对话 | 宿主用 tenant 和 user 查询待处理承诺，经 Model Gateway 作为低优先级上下文提供给当前对话 | 新会话的模型请求含原承诺及到期时间。不同主体即使打开含有该目标的测试库也读不到该承诺 |

`mira_memory_chat_process_test` 验证略过、选择与终答不符、选择后任务失败、成功写入及跨进程新会话
召回，核对目标 ID、来源事件、到期时间和 SQLite 中的待处理状态。

使用配置的 HTTPS 模型 `gpt-6.1-sol` 发起 Lime-432 检查清单的测试对话。Mira 选择一小时后跟进，
SQLite 写入一条承诺。重启后使用 `--new-session` 查询待办，模型答 `Lime-432`，两次成功进程均
正常退出。首次召回因等待响应头超时，随后在新会话重试成功。Linux Debug 全量 233/233 通过，
文档、格式、架构、平台边界及 SBOM 检查通过。

Mirage 的正式宿主接线仍待验收。Mira Maintainers 与 Mirage 集成者在产品宿主接通当前主体的
终答声明和目标派发后，验证实际任务执行及兑现证据。

<a id="memory-chat-due-commitment"></a>

### 2026-12-10 CLI 到期承诺的自动执行和兑现

| 事件来源与触发 | 执行入口和数据流 | 消费方和可观察结果 |
| --- | --- | --- |
| 普通对话的耐久终答产生 `Pending` 一次性承诺，原进程退出 | 同一私有目录启动 `--serve-commitments`。Kairo 扫描当前 tenant/user 归属的到期目标，协调器在已打开的自主会话下登记任务及派发回执 | 到期前没有模型请求。到期后调用该宿主配置的模型评估原承诺 |
| Mira 自主选择 `deliver_follow_up`，终答与选定文本一致并成功结算 | 宿主输出带原派发 operation、session 和 task 的文本结果。Runtime 持久写入任务完成证据，派发器按原归属和回执消费该证据 | stdout 收到实际计算结果 `17 × 23 = 391.`，目标从 `Pending` 推进到 `Fulfilled`。再次启动无重复交付 |

`mira_memory_chat_process_test` 通过本地 HTTP 模型验证记录、到期触发、实际输出、回执绑定、持久兑现和
再次重启去重。尚未到期的承诺保持原状态。模型自主跳过交付时，宿主取消任务，目标保留待处理状态。
入口参数和关闭方式见
[宿主文档](../api/durable-memory-host.md#运行-cli-到期承诺)。

配置的 HTTPS 模型 `gpt-6.1-sol` 自主接纳了五秒后提供计算结果的承诺。原对话进程退出后，
常驻进程输出 `17 × 23 = 391.`，SQLite 的任务、会话、派发操作与 stdout 一致。目标标记为
`Fulfilled`，再次启动无输出且派发计数为零。Linux Debug 全量 233/233 通过，文档、格式、架构、
平台边界及 SBOM 检查通过。

<a id="memory-chat-interrupted-commitment"></a>

### 2026-12-10 CLI 在交付前重启评估承诺

| 事件来源与触发 | 执行入口和数据流 | 消费方和可观察结果 |
| --- | --- | --- |
| 旧进程已登记派发，在 `deliver_follow_up` 暂存文本后退出，任务流还没有评估关闭事件 | `--serve-commitments` 新进程打开自主会话，持久兑现扫描核对当前主体、原准入及原任务的评估事件，在 SQLite 切换为新派发并调用同一个文本任务入口 | 模型重新评估并交付。`continued=1`，输出行的操作、会话和任务均匹配新派发。再次启动无输出 |
| stdout 已成功输出，宿主已记录 `CommitmentDelivered` | 若 Runtime 完成证明缺失，扫描读取同一派发任务流中的交付回执，核对准入与授权并恢复完成证据 | 同一目标从 `Pending` 推进为 `Fulfilled`。原绑定可用于核对结果 |

`mira_memory_chat_process_test` 在模型收到工具结果时终止原 CLI 并复跑。核对原进程无输出、
重启后只输出一次、新任务绑定和 SQLite 兑现。配置的 HTTPS 模型 `gpt-6.1-sol` 也跑通这条路径，
重启后交付 `17 × 23 = 391.`，关闭报告 `continued=1`、`fulfilled=1`，再次启动两个计数均为零。

另用 GDB 在 `MiraRuntime::complete_task` 入口终止 CLI。此时 stdout 已输出，目标仍是 `Pending`。
重启后派发器以 `CommitmentDelivered` 恢复原派发的完成证据，目标进入 `Fulfilled`，模型请求数和
stdout 输出数均无新增。Linux Debug 全量 233/233 通过，文档、格式、架构、平台边界及 SBOM 检查通过。

若进程在写 stdout 与持久回执之间退出，CLI 保留目标的待兑现状态。Mira Maintainers
在宿主具备可查询交付回执时补验该边界。Mirage 正式集成后的复跑由其宿主集成者跟踪。

<a id="memory-chat-recurring-commitment"></a>

### 2026-12-10 CLI 接纳并执行固定间隔承诺

基线 `8226ab0`，分支 `feat/m30-memory-systems` 工作区，Linux x86_64 Debug，GCC 13.3。
本增量覆盖 M30-38 和 M30-37 的固定间隔文本计划，见 [DEC-271](../decisions/DEC-271-cli-recurring-commitments.md)。

| 事件来源与触发 | 执行入口和数据流 | 消费方和可观察结果 |
| --- | --- | --- |
| 普通对话中 Mira 选择 `retain_recurring_commitment`，终答包含选定原句且任务成功结算 | CLI 以当前 tenant/user 和 `ConversationSettled` 回执调用 `record_conversation_recurring_plan`，将终答来源、间隔和下次时间写入 `goals.db` | CLI 报告计划及来源事件 ID，无单次目标记录 |
| 当前主体的计划达到预定时间 | `--serve-commitments` 由 Kairo 扫描计划，协调层为该次触发建立独立任务和派发绑定。配置的模型可选 `deliver_follow_up` | stdout 输出任务绑定和提醒文本。派发器验证持久交付回执后累计 `completed-occurrences`，下一次触发保留原定间隔 |

```bash
cmake --build build/debug -j 8 --target mira_memory_chat
ctest --test-dir build/debug -j 10 --output-on-failure
cmake --build build/debug --target format-check docs-check sbom-check platform-boundary-check architecture-check
git diff --check
```

回环 HTTP 进程测试提交两秒后首次提醒、随后每六秒提醒的合成请求。两个独立常驻进程各交付一次，
核对模型请求在到期后发出、交付操作 ID 不同、SQLite 触发记录和下次预定时间正确。请求测试也核对
两种承诺工具的严格 schema。首次真实模型请求暴露可选参数与严格 schema 不兼容，已拆成独立工具。

HTTPS 模型 `gpt-6.1-sol` 通过普通对话自主登记了每隔 60 秒提醒检查合成样例 `Elm-439` 的计划。
关闭对话进程后启动常驻进程，stdout 收到含 `Elm-439` 的提醒，`completed-occurrences=1`。
测试使用临时数据目录，结束后移除。Linux Debug 全量 **233/233** 通过。格式、文档、SBOM、
平台边界和架构检查通过。日志见 `/tmp/mira-m30-recurring-cli-ctest.log` 与
`/tmp/mira-m30-recurring-cli-live-closed.log`。

跨会话召回见[重复计划召回验收](#memory-chat-recurring-plan-recall)。产品宿主复验由其集成者在目标版本
接通到期派发后执行。

<a id="memory-chat-recurring-plan-recall"></a>

### 2026-12-10 CLI 跨会话召回活跃重复计划

基线 `bef3ba4`，分支 `feat/m30-memory-systems` 工作区，Linux x86_64 Debug，GCC 13.3。
按 [DEC-272](../decisions/DEC-272-recall-active-recurring-plans.md) 接通 M30-38。
CLI 每轮普通对话以当前 tenant/user 触发目标记忆召回。Executor 作业通过 `list_active_plans` 读取
SQLite 的当前活跃定义。Gateway 把获准的计划和精确下一次触发加进推理上下文。Mira 在回答时可参考该计划。

`mira_m30_goal_store_test` 覆盖分页、未来计划、规则覆盖耗尽、换版、取消、擦除、归属和独立列表授权。
`mira_memory_chat_process_test` 完成两次派发后以新进程和新会话发出普通请求，核对实际送入模型的计划、
间隔和推进后的时间。将同一数据库交给另一主体时，请求不含原计划。
HTTPS 模型 `gpt-6.1-sol` 在临时数据目录自主保存了每 17 分钟提醒检查 `Zircon-843` 的计划，随后在
新进程和新会话正确回答计划名称与间隔。召回问题没有提供这两个值。

```bash
cmake --build build/debug -j 8
ctest --test-dir build/debug -j 10 --output-on-failure
cmake --build build/debug --target format-check docs-check sbom-check platform-boundary-check architecture-check
git diff --check
```

CLI 从普通对话接纳日历规则仍由 Mira Maintainers 跟踪。具备宿主时区规则快照后，用跨日或每周对话
联验接纳及重启召回。产品入口由宿主集成者在接通当前授权与目标记忆召回后复跑同主体和异主体请求。

Linux Debug 全量 **233/233** 通过。格式、文档、SBOM、平台边界及架构检查通过。
日志见 `/tmp/mira-m30-recurring-recall-final-ctest.log` 和 `/tmp/mira-m30-recurring-recall-live.log`。

<a id="memory-chat-social-relationships"></a>

### 2026-12-10 普通对话中的社交关系

按 [DEC-273](../decisions/DEC-273-cli-social-relationship-memory.md) 推进 M30-36。事件来自本轮已提交的
`UserMessageInjected`。当 Mira 选择关系工具且本轮成功回答时，CLI 在 Executor 内复核该事件与原文，
绑定主体目录的两个端点，再通过 `MemoryConsolidator` 写入 SQLite。后续从不同进程和会话提交普通
问题，由 Gateway 消费最近的关系报告和源记录引用。CLI 输出写入与实际使用回执。

回环模型场景覆盖具名两人有向导师关系，两人关系结束后优先召回新报告并保留历史，发言者与 Mira
的关系报告，引文伪造被丢弃，以及同一数据库和租户内的不同主体隔离。关系报告只作为外部叙述供
Mira 参考。

HTTPS `gpt-6.1-sol` 使用临时账户与合成对话，保存 Ira-Mica 指导 Sam-Cobalt 的报告，并在新进程和新
会话中复述方向。初次试验中，模型理解了更正但未调用关系工具。显式说明会话历史和持久关系的各自
写入入口后，模型自主保存了关系结束的更正，下一个新进程和新会话回答关系已结束并指出其未经证实。
同一轮联验还保存了发言者将 Mira 视为朋友的报告，新会话回答时明确归于发言者视角。全量 Linux Debug
**233/233** 通过，格式、文档、SBOM、平台边界及架构检查通过。日志见
`/tmp/mira-m30-social-policy-live.log` 和 `/tmp/mira-m30-social-policy-ctest.log`。

主体级关系擦除及来源撤回继续由 Mira Maintainers 按 M30-05/09 接线，补跑后续召回退出。
多入口来源、单对象邻居召回、跨轮指代和历史状态查询由 Mira Maintainers 在 M30-36 联验，分别补跑
同名对象、隐式指代、时态反证和多会话问题。

<a id="memory-chat-on-demand-social-memory"></a>

### 2026-12-10 社交记忆按需召回

按 [DEC-274](../decisions/DEC-274-on-demand-social-memory-in-cli.md) 推进 M30-36。每轮社交候选集
从空开始。Mira 根据当前任务决定是否调用查询工具，工具在 Executor 所管理的对话内执行。CLI 从当前
主体的目录和 SQLite 读取指定对象对与谓词，或读取当前发言者的指定偏好字段。工具返回命中状态，
记录由 Gateway 为本轮后续请求按预算准入。实际入模的版本产生使用回执，候选集随本轮退出。

回环测试核对 HTTP 请求。首次模型请求没有社交记录。带姓名的无关任务只发一次模型请求，也没有
关系回执。针对关系的问题只召回目标对象对和谓词，之后的普通对话无需继续携带报告。针对风格的
查询仅提供风格字段。测试还覆盖新进程和新会话、不同主体以及偏好擦除后的查询。

12 月 11 日使用 HTTPS `gpt-6.1-sol` 和合成对话联验。点到两位已登记的第三方时，模型只完成当轮的
计算任务，CLI 没有记忆使用回执。问及两人的导师关系和当前发言者偏好时，模型分别主动查询并作答，
CLI 生成了入模回执。关系查询的一次首次响应头等待超时，重试后通过。日志见
`/tmp/mira-m30-ondemand-live.log`。

Linux Debug 全量复跑 **233/233** 通过。首次全量运行期间宿主时钟跨夜跳变，导致一小时后的测试承诺
提前到期并触发夹具断言。时钟稳定后复跑通过。格式、文档、SBOM、平台边界和架构检查通过。全量日志见
`/tmp/mira-m30-ondemand-rerun-ctest.log`。

<a id="memory-chat-social-neighbors"></a>

### 2026-12-11 命令行宿主单对象关系查询

| 事件来源与触发 | 执行入口和数据流 | 消费方和可观察结果 |
| --- | --- | --- |
| 新会话中的 `UserMessageInjected` 询问一位已知对象的特定关系，Mira 决定发起查询 | `recall_social_neighbors` 解析所属主体内的对象绑定，SQLite 通过端点索引按谓词及方向读取，CLI 从同一目录获取另一端身份 | 后续 Gateway 请求按预算接入相关报告，实际入模时记录使用回执。模型可从学员名回答导师是谁，并看到最新的结束报告 |
| 消息仅借用姓名处理无关任务 | Mira 无需调用关系工具，本轮社交候选保持为空 | 模型完成当前任务，CLI 不产生社交记忆使用回执 |

Linux Debug 专项测试 **2/2** 通过。CLI 回环覆盖两个查询方向、同一对象的其他谓词不入模、关系
结束后仅提供最新报告和主体隔离。存储测试覆盖双方查询、历史查询限制和邻居的待擦除屏障。专项日志
见 `/tmp/mira-m30-neighbors-target-ctest.log`。

同日在 Linux CLI 以 HTTPS `gpt-6.1-sol` 和合成对话联验。Mira 记录导师关系及同一对象的同事关系。
新会话仅凭学员名召回导师和入模回执，收到结束报告后再次查询能区分当前状态和此前的报告。在包含
同一姓名的计算任务中直接作答，CLI 没有记录记忆使用回执。日志见 `/tmp/mira-m30-neighbors-live.log`。

`ctest --test-dir build/debug -j 5 --output-on-failure` 全量通过 **233/233**。格式、文档、SBOM、
平台边界和架构检查通过。全量日志见 `/tmp/mira-m30-neighbors-ctest.log`。

<a id="memory-chat-social-coreference"></a>

### 2026-12-11 命令行宿主跨轮关系指代

| 事件来源与触发 | 执行入口和数据流 | 消费方和可观察结果 |
| --- | --- | --- |
| 用户先提到姓名，后续发言用代词报告关系，Mira 选择保存 | `retain_social_relationship` 从当轮有预算的会话历史定位较早的用户发言，答复成功后复核已索引的发言者与原事件，保存报告事件和较早的发言事件 | SQLite 中保存具体有向端点和两条出处，关系保持未经证实。缺少相符的前序发言时，工具返回 `unresolved_reference` |
| 用户在同会话用代词追问一方的关系 | Mira 根据 Gateway 提供的会话历史选择已知对象，调用既有关系查询 | 后续请求仅接入相关关系报告，实际入模版本产生使用回执 |

Linux Debug 专项 **2/2**，全量 **233/233**。CLI 回环核对了两条原始事件的顺序、跨会话缺少出处
时的拒绝，以及代词查询在首个模型请求中没有关系记录、工具命中后才产生使用回执。格式、文档、
架构、平台边界和 SBOM 检查通过。日志见 `/tmp/mira-m30-coreference-target.log` 和
`/tmp/mira-m30-coreference-ctest.log`。

在 Linux CLI 用 HTTPS `gpt-6.1-sol` 和合成对话联验。模型从本轮代词与较早的人名写入一条带两条
出处的导师关系。后续会话先建立话题，模型根据代词追问找到了正确的学员，产生实际使用回执。
包含代词的无关计算任务直接作答。一次供应商响应头超时经重试恢复，日志见
`/tmp/mira-m30-coreference-live.log`。

<a id="memory-chat-shared-mentors"></a>

### 2026-12-11 命令行宿主共同导师推断

| 事件来源与触发 | 执行入口和数据流 | 消费方和可观察结果 |
| --- | --- | --- |
| 用户询问两名学员是否有同一位导师，Mira 选择查询 | `recall_shared_mentors` 在当前主体图中查阅两人的导师报告，以稳定对象标识匹配导师，保留双方最新报告均为持续的交集 | Gateway 成组准入两条报告，模型可说明答案来自用户的既有报告。同一请求的回执记录两个版本 |
| 后续发言报告其中一段关系结束，再次询问共同导师 | 关系写入保留结束报告。查询按有向对象对取最新报告，再筛选仍被报告为持续的关系 | 缺少支持时返回 `insufficient_evidence`，本轮没有共同导师候选 |

Linux Debug 全量 **233/233**。回环进程测试验证两个来源报告同组进入模型请求、同一请求产生两个版本
引用，以及结束报告生效后返回证据不足。格式、文档、架构、平台边界和 SBOM 检查通过。全量日志见
`/tmp/mira-m30-shared-mentors-ctest.log`。

同日在 Linux CLI 以 HTTPS `gpt-6.1-sol` 和合成对话联验。模型引用两份报告回答两名学员有同一位导师。
更新其中一段关系为结束后，模型回答目前证据不足。含相同姓名的计算任务直接作答，CLI 未产生社交记忆
使用回执。结束后的查询遇到一次供应商响应头超时，重试后通过。日志见
`/tmp/mira-m30-shared-mentors-live.log`。

<a id="memory-chat-social-reporters"></a>

### 2026-12-11 命令行宿主多来源关系报告

| 事件来源与触发 | 执行入口和数据流 | 消费方和可观察结果 |
| --- | --- | --- |
| 两位本地发言来源分别报告同一段关系，Mira 选择保留 | CLI 按本地配置归因 `UserMessageInjected`，持久断言保存原发言事件和该报告的来源 | 同一有向对象对保留不同来源的记录。同一来源的新报告用于更新该来源的当前视图 |
| Mira 针对关系发起按需查询 | SQLite 按有向对象对和来源各选最新报告，CLI 按关系成组提供候选 | Gateway 准入后提供每个来源和状态，并记录使用版本。共同导师推断遇到支持关系存在结束报告时返回证据不足 |

CLI 回环测试通过，覆盖同一关系的两种说法、单对象查询、同一来源更正后保留其他来源和历史证据，
以及冲突报告阻止共同导师推断。专项日志见 `/tmp/mira-m30-reporters-target.log`。

Linux CLI 用 HTTPS `gpt-6.1-sol` 和合成对话联验。两个本地来源分别报告关系持续和结束。新会话里的
模型回答引用两个来源并明确关系状态不确定，同一请求记录两个版本。含相同姓名的无关计算任务直接
作答，CLI 没有记录记忆使用回执。日志见 `/tmp/mira-m30-reporters-live.log`。

Linux Debug 全量 **233/233** 通过。格式、文档、架构、平台边界和 SBOM 检查通过。全量日志见
`/tmp/mira-m30-reporters-ctest.log`。

<a id="memory-chat-social-effective-dates"></a>

### 2026-12-11 命令行宿主关系状态生效日期

| 事件来源与触发 | 执行入口和数据流 | 消费方和可观察结果 |
| --- | --- | --- |
| 发言者在普通对话中报告关系状态及生效日，Mira 选择保留 | `retain_social_relationship` 选择原文和日期。CLI 在结算时从已索引 `UserMessageInjected` 取报告时间，按宿主时区换算生效时间，再写入 SQLite | 关系记忆保存原文、报告时间、生效时间和来源。未提供生效日时使用发言时间 |
| Mira 发现当前问题需要某日的关系状态 | `recall_social_relationship` 接收具体对象、谓词与日期。按 `as_of_valid` 选出生效的报告，再为每个来源选最新一条 | 只有适用的报告由 Gateway 准入供模型作答，记录实际使用版本。同一来源回溯更正时，其他来源的证据仍可被使用 |

Linux Debug 全量 **233/233** 通过。CLI 进程测试覆盖开始日前无证据、生效日边界、结束前后、来源分歧、
同一来源回溯更正、无效日期和未来查询。测试以 UTC+08:00 验证落库时间与原发言时间，核对模型请求中
的版本使用回执。格式、文档、架构、平台边界和 SBOM 检查通过。全量日志见
`/tmp/mira-m30-effective-strict-ctest.log`。

Linux CLI 用 HTTPS `gpt-6.1-sol` 和合成实验室协作对话联验。模型选择保留两条带日期的报告，SQLite
分别保存原发言时间与生效时间。跨会话查询 2024-10-15 得到关系持续，查询 2024-11-15 得到关系结束，
每次查询均记录实际使用的一条版本。同名对象出现在无关计算任务时，模型直接作答。联验发现模型供应商
要求严格工具 schema 的所有字段均为必填，修复后以空字符串表示无指定日期，并在进程测试中校验请求的
schema。联验中的一次响应头超时经重试恢复。日志见 `/tmp/mira-m30-effective-strict-live.log`。

<a id="memory-chat-session-erasure"></a>

### 2026-12-08 命令行宿主整会话记忆擦除

| 事件来源与触发 | 执行入口和数据流 | 消费方和可观察结果 |
| --- | --- | --- |
| 本地操作者在当前会话执行 `--forget-session-memory` | 宿主在当前主体的 Session 范围建立控制任务。Kairo 有限作业调用 `submit_scope_forget_intent`，由 Memory Agent 擦除 SQLite 记忆及会话索引并持久化回执 | CLI 打印会话和操作 ID、完成状态、记录和版本计数以及索引状态。原会话的旧材料被屏障阻断 |
| 操作者在重启后用原始 Session 和操作 ID 调用同一命令 | 协调层复核当前主体和原范围，恢复已有操作或读取持久回执 | 返回同一完成结果。提供其他会话 ID 时请求被拒绝，当前活动会话选择保持原值 |

复用本节文件任务及 HTTPS 模型 `gpt-6.1-sol`。同一会话重启后先召回 `7319`，实际准入
记忆版本 1。在无模型环境下执行擦除并得到 `Complete` 和 `conversation-index=erased`。
重启后重取相同回执，旧会话无回答，另一会话收到同一问题后回答 `UNKNOWN`。回环进程测试
检查旧会话未发送模型请求，SQLite 记录与版本已移除，会话片段为空并保留擦除屏障。
Linux Debug 全量 233/233 通过，其中含 43 项 M30 测试。原始事件日志继续按其保留策略管理。
M30-09 的同范围新世代由 Mira Maintainers 负责，接通明确新输入与世代绑定后复验旧证据回灌。

### 2026-12-08 Mirage 服务接线复核

将 Mirage 本地源码基线 `f83a647` 及现有工作树改动复制到隔离目录，构建时引用 Mira
`1d27fbd` 加本轮增量。Linux Release 构建了 `mirage-service`、`mirage` 和 `runtime_service_test`。
该依赖组合用于本地验证，Mirage 正式依赖锁仍待集成。构建中遇到擦除回执解析的 GCC 13
`maybe-uninitialized` 和目标时间格式化缓冲区的 `format-truncation`，两处修复随本轮 Mira 代码交付。

`mira_dialog_memory` 首次复跑发现 Agent 工具会话未注入历史。宿主筛选 `DialogRecallScope` 时
匹配了旧版 `mira.conversation-loop.system.v1`，实际 Continuous 请求使用
`mira.conversation-loop.system.continuous.v2`。在隔离副本调整匹配后，`runtime_service_test`
与两项隔离环境测试全部通过。真实 HTTPS 模型 `gpt-6.1-sol` 经 IPC 在普通对话确认一条验收标签，
服务正常重启后在同一会话的只读 Agent 路径答出 `Nacre-6731`，另一普通会话回答 `UNKNOWN`。

| 事件来源与触发 | 执行入口和数据流 | 消费方和可观察结果 |
| --- | --- | --- |
| 普通对话结算，随后服务重启且同一会话发来只读 Agent 请求 | Runtime Service 从产品会话快照选择已结算发言。`complete_harness_turn` 按当前提示标识为对应任务供给历史，由 Gateway 准入 | 真实模型从产品历史复述标签。独立会话只收到自身历史 |

<a id="mirage-session-episode"></a>

### 2026-12-08 Mirage 会话 Episode 联验

基于 Mirage `f83a647` 及本机待合并的宿主改动构建隔离的 Linux Release 服务，使用 Mira
`4085e25` 加 DEC-264 增量。通过 Unix socket 提交合成语料，使用 HTTPS 模型 `gpt-6.1-sol`，
复用临时数据目录正常重启一次。隔离宿主补丁已核对可应用于该本机 Mirage 工作树，产品合并和
正式 Mira 依赖锁更新待做。

| 事件来源与触发 | 执行入口、数据去向和消费方 | 实测结果 |
| --- | --- | --- |
| Mirage IPC 普通对话和只读 Agent 对话各成功结算一次 | 对话 driver 接纳当前轮次的成功终态后，用产品 Session ID 和轮次 ID 持久追加 `ConversationSettled`。Memory Agent Record 消费原事件，并写入 SQLite 的当前 Session scope。 | 两条 Episode 均为版本 1，各自的来源 ID 与产品轮次 ID 一致。 |
| 正常重启后原会话和新会话各收到同一问题 | 对话 driver 为已授权的当前产品会话执行 Recall。`DialogRecallScope` 只为匹配当前任务和模板的请求供给候选，Gateway 准入并在服务诊断中留下使用条数。 | 原会话准入 1 条 Episode，与重启前该范围唯一的版本 1 记录对应。新会话未准入 Episode。模型在原会话复述验收标签，在新会话回答 `UNKNOWN`。标签正文来自产品会话历史。 |

Mira Linux Debug 通过 233/233，其中 M30 43 项。Mirage `runtime_service_test` 及隔离环境的
准备、清理测试通过 3/3。持久化使用次数由 M30-06 负责。

<a id="mirage-session-memory-reset"></a>

### 2026-12-09 Mirage 会话擦除与主会话重置

在 Mirage `f83a647` 的隔离 Linux Release 服务中加载 Mira `f323983` 加
[DEC-265](../decisions/DEC-265-reset-external-dialog-memory-sessions.md) 增量。经 Unix socket
提交合成语料，使用 HTTPS 模型 `gpt-6.1-sol`，用同一数据目录正常重启服务。

| 事件来源与触发 | 执行入口、数据去向和消费方 | 实测结果 |
| --- | --- | --- |
| 普通会话及主会话各成功结算一轮，客户端对两个会话调用 `session.delete` | 服务确认会话归属且没有正在结算的轮次，持久更新产品历史，Memory Agent 按 Session scope 擦除 Episode。主会话将新的记忆 Session ID 写入事件库。 | 两个请求均返回删除回执，SQLite 中两条旧 Episode 均移除。普通会话退出注册表，主会话保留原产品 ID 且聊天历史为空。 |
| 主会话重置后发来包含新标签的输入，随后重启并询问新旧标签 | 服务从事件库解析当前记忆 Session，按对应范围执行 Record 和 Recall，Gateway 消费准入结果。 | 首轮准入 0 条 Episode，随后把新终态记录为版本 1。重启后 Gateway 准入新范围的 1 条 Episode，两个旧范围仍为空。模型能从产品历史复述新标签，旧标签回答 `UNKNOWN`。 |

`mira_m30_scope_forget_test` 另外验证缺少管理授权或活动绑定时拒绝首次擦除，已完成操作可跨重启
重取回执。旧记忆范围拒绝绑定，旧结算 ID 改投新 Session 被事件库拒绝。Linux Debug 通过 233/233，
Mirage 服务回归及环境准备、清理测试通过 3/3。原事件按事件库的保留策略管理。

Mirage 日常检出包含其他宿主改动。本次配套补丁已核对可应用于该检出，尚待 Mira Maintainers
与 Mirage 集成者合并产品接线和更新依赖锁。在该构建上继续复验发言者社交画像、实际环境任务，
并补跑 Windows/MSVC 和 Android/NDK。M30-09 的通用同范围再接纳保持进行中。

<a id="mirage-autonomous-preferences"></a>

### 2026-12-09 Mirage 普通对话自主偏好联验（原 User 路径）

在 Mirage `f83a647` 及本机宿主快照的隔离 Linux Release 构建中验证了原 User 范围方案。
使用独立状态目录、Unix socket 和 HTTPS 模型 `gpt-6.1-sol`。

| 事件来源与触发 | 执行入口和数据流 | 消费方和可观察结果 |
| --- | --- | --- |
| 普通对话成功结算，当前主体自述偏好 | Mirage driver 将产品轮次 ID 和已接纳原文交给 `prepare_host_preference_intent`。存在候选时，原模型配置经 Gateway 发起一次有界记忆判断。`retain` 由现有偏好事务写入 SQLite User scope | 自述 `I prefer to communicate in German.` 触发自主保存。日志报告 `decision=agent`、记录 ID 和版本 1。回环模型对限于当前轮次的候选返回 `skip`，SQLite 保留原记录 |
| 同主体在另一会话自述从 German 改为 Chinese | Mira 将候选绑定到原记录和版本。模型选择 `retain` 后由原事务提交纠正 | SQLite 中原记录为 `superseded`，当前记录指向原记录，验证等级为 `unverified` |
| 新会话发来普通问题，包括服务正常重启后 | Memory Agent Recall 读取当前 User scope，Gateway 将候选作为参考装入请求。产品轮次记录保留实际准入条数 | 两个新会话均准入 1 条偏好。真实模型在重启后的新会话回答 `Chinese`。回环验收还核对请求正文只有当前偏好 |

早期真实模型尝试遇到上游响应阶段超时。使用独立轮次重跑后完成本节验证。Mira Linux Debug
233/233 通过，Mirage `runtime_service_test` 及配套环境测试 3/3 通过。Mira Maintainers 与
Mirage 集成者负责合并已核对可应用的补丁及更新依赖锁。在该版本上补跑原生界面、真实设备任务
及其他类型化记忆来源。

<a id="mirage-speaker-preferences"></a>

### 2026-12-09 Mirage 本地普通对话的社交画像

Mirage `f83a647` 及本机宿主快照的隔离 Linux Release 服务使用同用户 IPC 入口和独立状态目录。
普通对话成功结算后，原模型配置对来源明确的候选返回 `retain` 或 `skip`，选中的原文提交给
配对的 Social Directory 和 SQLite 记忆存储。服务取当前受信入口账号的最新字段，通过 Gateway
提供可选上下文。Agent 任务路径读取 Session Episode。回环模型核对普通对话的实际请求正文，
验证跨会话更新、主动略过及重启后只准入最新自述。`runtime_service_test` 与配套环境检查 3/3
通过。HTTPS `gpt-6.1-sol` 自主保留德语自述和之后的中文自述。重启后的新会话只准入一条画像，
模型回答 `Chinese`。Mirage Maintainers 负责合并宿主补丁及更新依赖锁。正式构建的原生界面、
实际设备任务和其他消息入口待验收。

<a id="mirage-dialog-speaker-evidence"></a>

### 2026-12-11 Mirage 普通对话的发言归因

| 事件来源与触发 | 执行入口和数据流 | 消费方和可观察结果 |
| --- | --- | --- |
| 同用户 Unix socket 收到 `session.chat` 普通对话并接纳轮次 | 现有 Kairo driver 在请求模型前按当前记忆 Session 和入口账号调用 `index_received_message` | Event Store 保存原文事件，Social Directory 保存发言者、来源和事件完整性摘要。同一账号在不同会话沿用对象 ID |
| 普通对话完成且 Mira 选择保留偏好 | 结算将当轮已有消息定位交给 `record_self_reported_message_attributes` 或 `record_inferred_message_attributes` | 画像引用模型调用前已登记的原文。Mira 跳过偏好保留的普通轮次仍有发言证据 |
| 服务重启后同一账号开启新会话 | 读取原账号画像，经 Gateway 准入至普通对话请求，新消息继续独立登记 | 模型可以回答画像中的语言偏好，新旧会话的发言者对象一致 |

Linux Debug 社交记忆与 CLI 进程测试通过 6/6。Mirage `f83a647` 加现有 M30 宿主补丁的隔离 Linux
Release 服务通过 `runtime_service_test` 和环境夹具 3/3。回环 HTTP 在请求到达时核对原文事件已落盘，
在服务关闭后核对 SQLite 对象和事件摘要。普通发言的模型决定为 `skip`，仍产生一条归因证据。偏好
断言复用当轮唯一的消息事件，新会话在重启后读取原画像。复现脚本和增量补丁见本机
`.zcode/plans/m30-mirage-episode/`。Mira Maintainers 与 Mirage 集成者负责将补丁合入产品分支并
更新依赖锁。产品通道的关系主张写入、按需关系召回和多账号身份由 M30-36 续验。

HTTPS `gpt-6.1-sol` 联验用两个普通对话验证同一发言者对象和原文证据。模型为偏好自述选择保留，
记录引用原消息事件。隔离服务重启后，模型在新会话从已有画像回答德语，SQLite 保留同一发言者对象。
首次联验的等待窗口使测试提前关闭服务，延长等待后完成联验。日志见
`/tmp/mira-m30-speaker-live-final.log`。

<a id="mirage-dialog-relationship-memory"></a>

### 2026-12-11 Mirage 普通对话的关系记忆

| 事件来源与触发 | 入口和数据流 | 消费方与可观察结果 |
| --- | --- | --- |
| 同用户 IPC `session.chat` 接纳普通聊天，其中 Mira 选择一条有引文的关系报告 | 现有 Kairo driver 先索引发言。`select_dialog_relationship` 暂存选择。在回复成功后，`DialogRelationships::retain` 复核来源与引文，提交到 SQLite | 社交图保存带原文事件、报告者、时间和版本的未验证关系 |
| 新会话需要了解具体两人的关系，Mira 调用 `recall_social_relationship` | 按授权社交图解析两个端点，只查给定谓词或日期。返回的候选与版本经 Gateway 准入，最多续答一次 | 模型看到原文支撑的关系报告。当轮需要可以使用，单纯提到相同人名可以直接回复 |

Mira Linux Debug 验证了原生 CLI 回归和外部入站事件的公共 API。新增契约用例核对发言者与 Mira 的
关系端点、被替换的归因回执、不同 Session 的结算拒绝以及召回候选的精确记录版本。
Mirage `f83a647` 加现有 M30 宿主补丁的隔离 Linux Release 服务通过 `runtime_service_test` 及环境夹具
3/3。回环 HTTP 确认第三方导师关系引用原始发言，服务重启后在新会话按需准入。同名标签排序任务
的回答请求没有附带关系报告。复现材料和宿主增量补丁保存在本机 `.zcode/plans/m30-mirage-episode/`。
Mirage Maintainers 负责合入真实产品分支、更新 Mira 依赖锁，并在该构建补跑普通聊天、实际账户的
角色绑定、早期对话指代与精确日期的验收。

同一隔离宿主用已配置的 HTTPS `gpt-6.1-sol` 自主保存 Ira-Mica 指导 Sam-Cobalt 的合成报告。
重启后，模型在新会话中完成同名排序任务，再在另一会话查询关系，并将答案归因于先前发言。
服务的初始流式试验只得到文本答复。联验版对携带社交工具的首个请求使用非流式响应，调用工具后的
续答沿用原来的流式设置。数据库核对所保存版本与原始事件一致。Mira Linux Debug 运行
`ctest --test-dir build/debug -L '^m30$' --output-on-failure -j 6`，通过 43/43。格式、文档、架构、
平台边界和依赖锁检查通过。

<a id="mirage-natural-preferences"></a>

### 2026-12-09 Mirage 从普通对话记住自然表达的偏好

Mirage `f83a647` 加本机宿主快照，以隔离的 Linux Release 服务和独立状态目录运行。事件源为
同用户 IPC 的当前发言。普通对话成功结算后，`settle_dialog_turn` 在原 Kairo driver 中经
`ModelLayer::select_dialog_preference` 发出一次 Gateway 判断。Mira 可选择跳过，或给出一个
支持字段和原文引文。两个宿主共用引文校验。Mirage 将通过校验的原文写入事件存储，再经
Social Directory 存为 `Inferred`、`Unverified` 的画像断言。普通对话在新会话中按当前账号与
字段选取最新断言，以 `use=advisory` 供 Gateway 准入并报告实际记录数。

回环 HTTP 验证了自然表达写入、跨会话修正、拒绝来自旧消息的引文和不支持的字段、略过
临时要求，以及固定句式自述和重启之后的消费。`runtime_service_test` 及环境夹具共 3/3 通过，
涵盖原有会话历史链路。Mira Linux Debug 全量 233/233 通过。真实 HTTPS 路径使用
`gpt-6.1-sol` 验证自主保留回答风格。询问泡茶方法的新会话在服务重启后准入一条社交记忆，
实际回答使用分点。另一轮明确要求单段回答时，模型按当轮要求回应。回环已核验修正，
真实模型修正的独立尝试遇到供应商请求阶段超时，Mira Maintainers 在同配置可用时补跑。

回环脚本、真实模型脚本、脱敏结果及宿主补丁在本机
`.zcode/plans/m30-mirage-episode/`。宿主补丁对本机快照通过 `git apply --check`。
Mirage Maintainers 需在快照所依赖的宿主变更落入产品分支后合并接线、更新依赖锁，
并复跑正式构建的原生界面、实际设备任务和其他消息入口。

<a id="mirage-agent-persona"></a>

### 2026-12-09 Mirage 普通对话与只读任务加载人格版本

隔离的 Mirage Linux Release 服务在开启会话持久化的启动路径从产品状态目录读取
`agent-persona.json`。宿主使用 `read_agent_persona_config` 解析配置，以本地租户和配置的
Agent ID 激活 `AgentPersonaCatalog`。同用户 IPC 的 `session.chat` 经现有 Kairo driver
将当前版本绑定到普通对话或 Agent 任务。Gateway 按本轮 Task、Session、epoch 和取消状态
准入人格 System 项。回环 HTTP 核对发言者偏好仍在 User 上下文中，结算后偏好选择请求不带
人格配置。无效版本产生失败回执，未发起模型请求。

HTTPS `gpt-6.1-sol` 普通对话使用配置版本 1 并回答 `Mira Cedar`。保留同一状态目录，
更新到版本 2 后重启，新的只读任务回答 `Mira Maple`。该任务验证了 Agent 入口的请求装配
与结算，实际设备动作待验收。Mira Linux Debug 全量 233/233 通过。Mirage 服务回归首次
遇到会话历史用例失败，独立复跑 3/3 通过。复现脚本、结果和宿主补丁保存在本机
`.zcode/plans/m30-mirage-episode/`。补丁通过本机宿主快照的 `git apply --check`。
Mirage Maintainers 负责产品合并及依赖锁更新，并在正式构建复跑上述用例。

### 2026-11-25 计划与证据复核

以 `c0d572a` 为代码基线，在 Linux Debug 运行
`ctest --test-dir build/debug -j 10 --output-on-failure`，通过 214/214。按子项证据核对
M30-13～16 的实现范围，按门禁条件核对 G2 和 G3 的现有离线覆盖。
`cmake --build build/debug --target docs-check` 通过。逐项校对了 52 个工作项编号、8 个门禁、
45 节搬移的历史记录以及计划与验收之间的链接。Windows、Android、真实宿主及模型的当前
分支结果仍待上表条件满足后取证。

### 2026-11-26 mira-bridge 宿主反馈

内置记忆处理器的结构化提议、人格 System 提示顺序、索引绑定诊断和画像并发召回的离线
覆盖见 [宿主反馈维护计划](maintenance-2026-11-26-mira-bridge-feedback.md)。真实宿主复跑
继续使用当前的 Continuous 自主推进契约。

会话未验证事实和结构化 claim 的分类写入与召回取证登记在同一维护计划的 004、005。
会话发言检索、中文命中证据与旧索引迁移登记在 006。
会话索引按水位续建、分批结果的一致性及容量和擦除测试登记在 007。
直接集成宿主登记持久完成证据、兑现和重放测试登记在 011。
进程重开后的派发归属发现与权限过滤测试登记在 013。
已知社交别名的正文识别、歧义及模型提及逐行处置测试登记在 014。
社交候选的逐行处置、容量、画像字段说明及自报姓名的证据校验登记在 015、016。

<a id="history-record-candidate-evidence"></a>

### 2026-11-26 通用 Record 的逐行证据处置

以 `96c943c` 加本增量验证 M30-03 的通用 Record，依据
[DEC-177](../decisions/DEC-177-record-candidate-evidence-report.md)。
`mira_m30_recording_test` 覆盖宿主处理器的越界引用、同页有效记录、跨页行号、工具状态、
持久拒绝计数及从已提交水位重开。通用提议绕过社交来源和技能验证等级的路径均被拒绝。
`mira_m36_memory_agent_model_test` 覆盖模型未知类型、越界引用与可用行混合，以及整份
响应损坏。`mira_m36_memory_agent_test` 复跑通用作业契约。

Linux Debug 全量 **215/215**，`mira_m30_recording_test` 连续复跑 **10/10**，上述三项
ASan 测试 **3/3**。改动实现的 clang-tidy 严格检查和格式、文档、SBOM、平台边界及架构
门禁通过。复现命令如下。

```bash
ctest --test-dir build/debug -j 10 --output-on-failure
ctest --test-dir build/debug --output-on-failure -R '^mira_m30_recording_test$' --repeat until-fail:10
ctest --test-dir build/asan --output-on-failure -R '^mira_(m30_recording|m36_memory_agent(_model)?)_test$'
```

Mira Maintainers 继续统一六类候选收集与报告。真实模型、生产宿主及目标平台按第 3 节的
环境条件补证。

<a id="history-recording-receipts"></a>

### 2026-11-26 六类写入处置汇总

以 `8bbeb08` 加本增量验证 M30-03 的统一宿主回执，依据
[DEC-178](../decisions/DEC-178-memory-recording-receipts.md)。`mira_m30_recording_test`
检查六类混合结果、分类总计、待审批及重放、入口失败，以及实际 Record 工具结果。
`mira_m30_social_inference_test` 用持久画像及关系推断核对校验拒绝、合并拒绝、未解析、
容量、重放和无重复计数。`mira_m4_consolidation_test` 复核共享写入管线，
`mira_memory_agent_host_consumer_test` 通过公开头文件收集两个已授权工作的 Record 回执。

Linux Debug 全量 **215/215**，上述四项 ASan 通过 **4/4**。clang-tidy、格式、文档、
SBOM、平台边界及架构检查通过。复现命令如下。

```bash
ctest --test-dir build/debug -j 10 --output-on-failure
ctest --test-dir build/asan --output-on-failure \
  -R '^mira_(m30_(recording|social_inference)|m4_consolidation|memory_agent_host_consumer)_test$'
```

Mira Maintainers 继续接通共同的候选收集。生产事件的重启消费、真实模型和目标平台按
M30-38 和第 3 节补证。

<a id="history-recording-batches"></a>

### 2026-11-26 六类候选批处理

以 `31dee9e` 加本增量按 [DEC-179](../decisions/DEC-179-memory-recording-batches.md) 完成
M30-03 的 Linux 离线验收。`mira_m30_recording_batch_test` 从真实会话事件、社交目录和
目标库验证混合批，覆盖待审人格、Episode、画像属性及关系、一次性承诺和重复计划，核对
证据错误、权限撤回、结果顺序、取消、截止和目标重放。`mira_m30_world_fact_test` 从已
验证的事件通过批次写入世界观察。`mira_m7_tool_runtime_skill_test` 从实际成功的技能调用
通过批次记录 SkillHint，并复核原证据及授权边界。

混合批运行在 Kairo 阻塞 worker。测试让 Record 提取器通过同一个 Executor 的单线程有限池
完成子任务，验证等待中的批次不会占用该槽。Linux Debug 全量 **216/216**，批处理专项连续
通过 **10/10**，上述三项 ASan 通过 **3/3**。clang-tidy、格式、文档、SBOM、平台边界和
架构检查通过。

```bash
ctest --test-dir build/debug -j 10 --output-on-failure
ctest --test-dir build/debug --output-on-failure \
  -R '^mira_m30_recording_batch_test$' --repeat until-fail:10
ctest --test-dir build/asan --output-on-failure \
  -R '^mira_(m30_(recording_batch|world_fact)|m7_tool_runtime_skill)_test$'
```

Mira Maintainers 与宿主集成者在接通生产事实源和当前授权后完成 M30-38 的默认分类、触发、
幂等重放及跨重启消费验收。真实模型和目标平台按第 3 节补证。

<a id="history-preference-intents"></a>

### 2026-11-27 结构化偏好记住与纠正

以 `0bfd317` 加本增量验证 M30-05 的偏好意图入口，依据
[DEC-180](../decisions/DEC-180-explicit-preference-intent.md)。`mira_m30_preference_intent_test`
通过协调层和持久记忆库检查当前用户范围、管理授权缺失、授权到期、跨用户和跨范围拒绝。
同值提案保持原版本及出处，冲突值和歧义分别拒绝；纠正按当前目标 ID 与版本参加既有审批，
重开后相同意图与 ID 可恢复原提案。全量验收覆盖原偏好审批、安全、恢复及范围擦除。

Linux Debug 全量 **217/217**，偏好意图连续复跑 **10/10**，偏好意图和审批 ASan 专项
通过 **2/2**。clang-tidy、格式、文档、SBOM、平台边界与架构门禁通过。

```bash
ctest --test-dir build/debug -j 10 --output-on-failure
ctest --test-dir build/debug --output-on-failure \
  -R '^mira_m30_preference_intent_test$' --repeat until-fail:10
ctest --test-dir build/asan --output-on-failure \
  -R '^mira_m30_preference_(intent|approval)_test$'
```

Mira Maintainers 继续按 M30-05 补自然语言到受控意图的路由、逐记录遗忘与擦除回执，
并由宿主集成者在真实输入及当前授权接通后验收。目标平台按第 3 节补证。

<a id="history-scoped-record-erasure"></a>

### 2026-11-27 逐记录擦除和持久回执

以 `1f397a0` 加本增量验证 M30-05 的 SQLite 逐记录擦除，依据
[DEC-181](../decisions/DEC-181-scoped-record-erasure.md)。`mira_m30_record_erasure_test`
覆盖范围外与缺失的同样拒绝、过时版本、工件删除未确认、待处理范围读写屏障和排除保留期
清扫、重开续办、精确删除版本及两类索引、回执重放和拦截已擦除 ID。`mira_m4_store_open_test`
验证 schema 1.10 与旧文件迁移同事务回滚。既有 SQLite、词法索引及清扫测试复核兼容性。

Linux Debug 全量 **218/218**，逐记录擦除连续复跑 **10/10**，逐记录擦除与保留期清扫
ASan 专项 **2/2**。clang-tidy、格式、文档、SBOM、平台边界和架构门禁通过。

```bash
ctest --test-dir build/debug -j 10 --output-on-failure
ctest --test-dir build/debug --output-on-failure \
  -R '^mira_m30_record_erasure_test$' --repeat until-fail:10
ctest --test-dir build/asan --output-on-failure \
  -R '^mira_(m30_record_erasure|m4_retention_sweep)_test$'
```

Mira Maintainers 继续接通 M30-05 的交互入口和提案、缓存等派生内容清理。接通持久来源和
宿主授权后联验旧证据的重新提取、目标平台及真实宿主场景。条件见第 3 节。

<a id="history-host-record-forget"></a>

### 2026-11-27 宿主单条遗忘与派生失效

以 `30da99d` 加本增量验证 M30-05 的结构化遗忘，依据
[DEC-182](../decisions/DEC-182-host-record-forget-intent.md)。`mira_m30_preference_intent_test`
覆盖 User 和 Session 的授权资源匹配、过时版本、失效的请求快照与压缩工件、涉及被擦除
记录的提案清理，以及其他提案继续审批。故障测试覆盖偏好提案回执不确定时先恢复目录，
以及遗忘准备回执和结算回执丢失后的范围隔离、跨重开续办和幂等结果。

Linux Debug 全量 **218/218**，遗忘入口连续复跑 **10/10**，遗忘入口与逐记录擦除
ASan 专项 **2/2**。clang-tidy、格式、文档、SBOM、平台边界和架构检查通过。

```bash
ctest --test-dir build/debug -j 10 --output-on-failure
ctest --test-dir build/debug --output-on-failure \
  -R '^mira_m30_preference_intent_test$' --repeat until-fail:10
ctest --test-dir build/asan --output-on-failure \
  -R '^mira_m30_(preference_intent|record_erasure)_test$'
```

Mira Maintainers 与宿主集成者在自然语言路由、目标解析和持久来源接通后，按
M30-05、M30-09 和 M30-38 验证删除说明与旧来源回灌阻断。目标平台补跑条件见第 3 节。

<a id="history-memory-intent-target"></a>

### 2026-11-27 按主张键解析当前目标

基线 `b478822`。M30-05 增加按精确范围、类型和主张键解析单条记录的宿主入口，依据
[DEC-183](../decisions/DEC-183-exact-memory-intent-target.md)。`mira_m30_preference_intent_test`
覆盖无匹配、规范化键、当前版本、授权隔离、取消和截止、歧义，以及解析后按版本纠正与
遗忘。在 SQLite 放入两条正文相同的记录，确认召回去重不会让意图目标解析遗漏另一个 ID。

Linux Debug 全量 **218/218**，其中偏好与逐记录擦除回归 **6/6**。意图入口连续复跑
**10/10**，ASan 专项 **2/2**。clang-tidy、格式、文档、SBOM、平台边界和架构检查通过。

```bash
ctest --test-dir build/debug -j 10 --output-on-failure
ctest --test-dir build/debug --output-on-failure \
  -R '^mira_m30_(preference|record_erasure).*_test$'
ctest --test-dir build/debug --output-on-failure \
  -R '^mira_m30_preference_intent_test$' --repeat until-fail:10
ctest --test-dir build/asan --output-on-failure \
  -R '^mira_m30_(preference_intent|record_erasure)_test$'
```

Mira Maintainers 与宿主集成者在接通原始自然语言解释后，补跑明确请求、跨来源引用和歧义
澄清的生产宿主测试。范围级回执仍由 M30-05 跟踪，目标平台补跑条件见第 3 节。

<a id="history-evidenced-preference-input"></a>

### 2026-11-27 从已接纳原文准备偏好意图

基线 `1eb9958`。M30-05 增加中英文显式偏好命令入口，依据
[DEC-184](../decisions/DEC-184-evidenced-preference-input-intents.md)。`mira_m30_preference_intent_test`
通过真实协调层和 SQLite 验证已接纳原文、输入未交付、内容不匹配、引用文案、幂等准备、
记住与纠正审批、遗忘目标缺失，以及新输入替代旧命令。恢复用例验证遗忘回执丢失后，原
输入已不在当前绑定时仍能使用已登记的操作 ID 和原请求续办。

Linux Debug 全量 **218/218**，偏好意图连续复跑 **10/10**，ASan 专项 **2/2**。
clang-tidy、格式、文档、SBOM、平台边界和架构检查通过。

```bash
ctest --test-dir build/debug -j 10 --output-on-failure
ctest --test-dir build/debug --output-on-failure \
  -R '^mira_m30_preference_intent_test$' --repeat until-fail:10
ctest --test-dir build/asan --output-on-failure \
  -R '^mira_m30_(preference_intent|record_erasure)_test$'
```

Mira Maintainers 与宿主集成者在接通开放表达与指代解析后，补跑生产宿主的歧义澄清和
其他类别的意图路由。范围级回执仍由 M30-05 跟踪，目标平台补跑条件见第 3 节。

<a id="history-advisory-preference-recall"></a>

### 2026-11-27 带归属的可选偏好参考

以 `1eb9958`、DEC-184 工作区增量及本轮变更为基线，按
[DEC-185](../decisions/DEC-185-advisory-preference-recall.md) 验证 M30-05 偏好召回。
`mira_m30_lifecycle_test` 检查实际发出的 Gateway 请求，当前任务的音量要求和已召回的
不同音量偏好分别保留，偏好仍以低权限 User 消息出现。`mira_m30_recall_groups_test`
验证当前用户、当前会话和不同获准范围的标签及槽位、主体标识省略、引号和换行转义，
以及默认与分组召回下的渲染预算和降级。现有事实、偏好意图和 M36 工作绑定测试继续复验。

Linux Debug 全量 **218/218**，生命周期和召回组测试各连续复跑 **10/10**，ASan 专项
**2/2**。clang-tidy、格式、文档、SBOM、平台边界和架构检查通过。

```bash
ctest --test-dir build/debug -j 10 --output-on-failure
ctest --test-dir build/debug --output-on-failure \
  -R '^mira_m30_(lifecycle|recall_groups)_test$' --repeat until-fail:10
ctest --test-dir build/asan --output-on-failure \
  -R '^mira_m30_(lifecycle|recall_groups)_test$'
```

Mira Maintainers 与宿主集成者在配置真实模型后补跑本轮任务与历史偏好冲突、不同对象的
偏好交错及偏好与已承诺目标冲突场景，核对模型的实际选择。目标平台补跑条件见第 3 节。

<a id="history-admitted-memory-use"></a>

### 2026-11-27 已准入记忆使用回执

以 `e10cf5a` 加本增量验证 M30-06，依据
[DEC-186](../decisions/DEC-186-admitted-memory-use-receipts.md)。`mira_m30_lifecycle_test`
从 SQLite 中的偏好记录经协调层、Memory Agent 和真实 Gateway 检查精确范围摘要、版本与
实际尝试信息。`mira_m36_context_admission_test` 验证备选 profile 的实际选择、预算裁掉的
候选、同版本去重、逻辑请求重放标识、迟到、拒绝、失败和宿主回调异常。

Linux Debug 全量 **218/218**，生命周期和上下文准入测试各连续复跑 **10/10**，
ASan 专项 **2/2**。clang-tidy、格式、文档、SBOM、平台边界和架构检查通过。

```bash
ctest --test-dir build/debug -j 10 --output-on-failure
ctest --test-dir build/debug --output-on-failure \
  -R '^mira_(m30_lifecycle|m36_context_admission)_test$' --repeat until-fail:10
ctest --test-dir build/asan --output-on-failure \
  -R '^mira_(m30_lifecycle|m36_context_admission)_test$'
```

持久投影及关联补跑见[使用计数](#history-durable-memory-usage)。已确认重要性由 M30-06
跟踪，目标平台补跑条件见第 3 节。

<a id="history-durable-memory-usage"></a>

### 2026-11-27 记忆版本使用计数

以 `5b5b3da` 加本增量验证 M30-06，依据
[DEC-187](../decisions/DEC-187-durable-memory-usage.md)。宿主示例把获准调用的回执提交
到 SQLite，按任务范围读取记录版本的计数和时间。记录擦除测试覆盖旧版和过期引用、错
范围、乱序、同一逻辑请求换尝试后跨库重开去重、待擦除阻断，以及记录和范围擦除后的
派生行删除，也验证只读诊断能读出已入账值。存储打开测试验证 schema 1.11 和版本戳在
迁移失败后一起回滚。

Linux Debug 全量 **218/218**，四项专项各连续复跑 **10/10**，ASan 专项 **3/3**。
变更编译单元的 clang-tidy 及格式、文档、SBOM、平台边界和架构检查通过。

```bash
ctest --test-dir build/debug -j 10 --output-on-failure
ctest --test-dir build/debug -j 4 --output-on-failure --repeat until-fail:10 \
  -R '^mira_(m30_record_erasure|m4_(store_open|memory_lexical)|memory_agent_host_consumer)_test$'
ctest --test-dir build/asan -j 3 --output-on-failure \
  -R '^mira_(m30_record_erasure|m4_store_open|memory_agent_host_consumer)_test$'
```

生产宿主回执消费和 ACL 撤权联动需要宿主集成者在接入生产授权后补跑。确认重要性
的验证见[世界事实重要性](#history-verified-world-importance)。目标平台补跑条件见第 3 节。

<a id="history-verified-world-importance"></a>

### 2026-11-30 世界事实的确认重要性

以 `18636e0` 加本增量验证 M30-06，依据
[DEC-188](../decisions/DEC-188-verified-world-memory-importance.md)。`mira_m30_world_fact_test`
以真实事件发布、授权租约和 SQLite 为入口检查空值、跨范围/属性/版本拒绝、不同观察的
证据隔离、排队超时和执行中取消、重启幂等、评估冲突、两种信号联合读取和范围擦除。迁移
测试复验新增表、触发器和版本戳在同一事务生效，并在迁移错误下一起回滚。

Linux Debug 全量 **218/218**，四项专项各连续复跑 **10/10**，ASan 专项 **3/3**。
变更编译单元的 clang-tidy 及格式、文档、SBOM、平台边界和架构检查通过。

```bash
ctest --test-dir build/debug -j 10 --output-on-failure
ctest --test-dir build/debug -j 4 --output-on-failure --repeat until-fail:10 \
  -R '^mira_(m30_(world_fact|record_erasure)|m4_(store_open|memory_lexical))_test$'
ctest --test-dir build/asan -j 3 --output-on-failure \
  -R '^mira_(m30_(world_fact|record_erasure)|m4_store_open)_test$'
```

显式用户意图验证见[显式偏好重要性](#history-explicit-preference-importance)。生产宿主
验证实际授权租约的撤销、重放与联合擦除。目标平台补跑条件见第 3 节。

<a id="history-explicit-preference-importance"></a>

### 2026-11-30 显式偏好重要性

以 `2118a33` 加本增量验证 M30-06，依据
[DEC-189](../decisions/DEC-189-explicit-preference-importance.md)。偏好意图测试使用真实
协调层、Memory Agent 和 SQLite，覆盖输入交付边界、原文和准备结果替换、当前授权、同一
输入重试、修订后版本冻结、写事务结算前撤权及逐记录遗忘。跨连接读出已入账的输入来源；
schema 1.12 迁移验证已有世界事实来源和确认值保留。

Linux Debug 全量 **218/218**，五项专项各连续复跑 **10/10**，ASan 专项 **4/4**。
变更编译单元的 clang-tidy 及格式、文档、SBOM、平台边界和架构检查通过。

```bash
ctest --test-dir build/debug -j 10 --output-on-failure
ctest --test-dir build/debug -j 5 --output-on-failure --repeat until-fail:10 \
  -R '^mira_(m30_(preference_intent|world_fact|record_erasure)|m4_(store_open|memory_lexical))_test$'
ctest --test-dir build/asan -j 4 --output-on-failure \
  -R '^mira_(m30_(preference_intent|world_fact|record_erasure)|m4_store_open)_test$'
```

生产宿主需用其实际授权和输入接线补跑跨重启重放、撤权与联合擦除。目标平台补跑条件见第 3 节。

<a id="history-durable-scope-erasure"></a>

### 2026-11-30 整范围擦除回执

以 `c25bd49` 加本增量验证 M30-05，依据
[DEC-190](../decisions/DEC-190-durable-scope-erasure-receipts.md)。SQLite 记录擦除测试
覆盖整范围排队超时、工件未确认、跨重开续办、与单条擦除互斥、错范围及错类型拒绝、
保留期与向量写入屏障，并注入完成回执写失败，验证事务回滚后可恢复原计数。完成后重放
原操作不会移除后续记录。存储打开测试验证 schema 1.14 的迁移失败与版本戳原子性。

Linux Debug 全量 **218/218**，五项专项各连续复跑 **10/10**，ASan 专项 **3/3**。
变更编译单元的 clang-tidy 及格式、文档、SBOM、平台边界和架构检查通过。

```bash
ctest --test-dir build/debug -j 10 --output-on-failure
ctest --test-dir build/debug -j 5 --output-on-failure --repeat until-fail:10 \
  -R '^mira_(m30_record_erasure|m4_(store_open|memory_lexical|memory_embedding|retention_sweep))_test$'
ctest --test-dir build/asan -j 3 --output-on-failure \
  -R '^mira_(m30_record_erasure|m4_(store_open|retention_sweep))_test$'
```

协调层接入见[整范围遗忘意图](#history-host-scope-forget)。生产授权及历史来源联验由
M30-05/M30-09 跟踪，目标平台补跑条件见第 3 节。

<a id="history-host-scope-forget"></a>

### 2026-11-30 整范围遗忘意图

以 `0c43735` 加本增量验证 M30-05，依据
[DEC-191](../decisions/DEC-191-host-scope-forget-intent.md)。`mira_m30_scope_forget_test`
覆盖实际输入准备、替换原文或目标、当前授权、准备回执丢失、摘要和偏好提案正文清理、
SQLite 完成后的回执丢失、重开续办和已结算回执的独立读取。Session 场景使用持久会话
索引验证旧片段重建阻断、同 Session 回执恢复和 User 记录保留。

Linux Debug 全量 **219/219**，五项专项各连续复跑 **10/10**，ASan 专项 **4/4**。
变更编译单元的 clang-tidy 及格式、文档、SBOM、平台边界和架构检查通过。

```bash
ctest --test-dir build/debug -j 10 --output-on-failure
ctest --test-dir build/debug -j 5 --output-on-failure --repeat until-fail:10 \
  -R '^mira_m30_(scope_forget|preference_intent|conversation_index|record_erasure|preference_security)_test$'
ctest --test-dir build/asan -j 4 --output-on-failure \
  -R '^mira_m30_(scope_forget|preference_intent|conversation_index|record_erasure)_test$'
```

Mira Maintainers 与宿主集成者用生产授权复验撤权及联合擦除，原始事件及删除后新世代
由对应所有者和 M30-09 验收。目标平台补跑条件见第 3 节。

<a id="history-scope-forget-status"></a>

### 2026-12-01 整范围遗忘状态查询

以 `d7bd8cf` 加本增量验证 M30-05，依据
[DEC-192](../decisions/DEC-192-read-only-scope-forget-status.md)。`mira_m30_scope_forget_test`
覆盖 User 与 Session 的准备和完成确认丢失、只读查询与并行提交、重开后的控制状态恢复、
SQLite 存储关闭后读取已确认回执、撤权及精确请求不匹配拒绝，以及查询的协作式取消和截止时间。

Linux Debug 全量 **219/219**，五项专项各连续复跑 **10/10**，ASan 专项 **4/4**。
变更编译单元的 clang-tidy 及格式、文档、SBOM、平台边界和架构检查通过。

```bash
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -j 5 --output-on-failure --repeat until-fail:10 \
  -R '^mira_m30_(scope_forget|preference_intent|conversation_index|record_erasure|preference_security)_test$'
ctest --test-dir build/asan -j 4 --output-on-failure \
  -R '^mira_m30_(scope_forget|preference_intent|conversation_index|record_erasure)_test$'
```

生产授权与目标平台验收由 Mira Maintainers 和宿主集成者按第 3 节复跑。

<a id="history-record-forget-status"></a>

### 2026-12-02 单条擦除状态查询

以 `f133a97` 加本增量验证 M30-05，依据
[DEC-205](../decisions/DEC-205-read-only-record-forget-status.md)。扩展
`mira_m30_scope_forget_test`，覆盖会话单条擦除的准备与结算确认丢失、结算中快速返回、
重开及 SQLite 关闭后的只读查询、请求身份不匹配、撤权、取消和截止时间。使用与源记录
写入并发的 User 擦除验证目标版本变化及其重开回执。

Ubuntu 24.04 x86-64、GCC 13.3。Linux Debug 全量 **221/221**，五项专项各连续复跑
**10/10**，ASan 专项 **3/3**。变更编译单元的 clang-tidy、格式、文档、架构、平台
边界及 SBOM 检查通过。

```bash
cmake --build build/debug --parallel 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -j 5 --output-on-failure --repeat until-fail:10 \
  -R '^mira_m30_(scope_forget|record_erasure|preference_intent|preference_security|conversation_index)_test$'
cmake --build build/asan --target mira_m30_scope_forget_test mira_m30_record_erasure_test mira_m30_preference_intent_test --parallel 4
ctest --test-dir build/asan -j 3 --output-on-failure -R '^mira_m30_(scope_forget|record_erasure|preference_intent)_test$'
```

Mira Maintainers 与宿主集成者在独立数据治理入口接通生产授权和原请求保留后，按第 3 节
补跑生产宿主、目标平台及失联恢复。

<a id="history-record-forget-resume"></a>

### 2026-12-02 原工作退出后的单条擦除续办

以 `59962f8` 加本增量验证 M30-05，依据
[DEC-206](../decisions/DEC-206-resume-registered-record-erasure.md)。
`mira_m30_scope_forget_test` 使用实际控制日志和 SQLite，分别在准备已持久化、
SQLite 已擦除但联合完成事件未落盘的状态重开。用原 Session 和当前授权续办，
任务 ID 保持为空。覆盖重复取回同一计数、取消、无原工作时拒绝新操作、撤权、换主体
身份版本、修改范围或目标，以及旧操作的目标冲突重放。

Ubuntu 24.04 x86-64、GCC 13.3。Linux Debug 全量 **221/221**，五项专项各连续复跑
**10/10**，ASan 专项 **3/3**。变更编译单元的 clang-tidy、格式、文档、架构、平台
边界及 SBOM 检查通过。

```bash
cmake --build build/debug --parallel 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -j 5 --output-on-failure --repeat until-fail:10 \
  -R '^mira_m30_(scope_forget|record_erasure|preference_intent|preference_security|conversation_index)_test$'
cmake --build build/asan --target mira_m30_scope_forget_test mira_m30_record_erasure_test mira_m30_preference_intent_test --parallel 4
ctest --test-dir build/asan -j 3 --output-on-failure -R '^mira_m30_(scope_forget|record_erasure|preference_intent)_test$'
```

生产宿主需要保留原请求及 Session ID 并接通当前授权。由 Mira Maintainers 与宿主
集成者按第 3 节验证实际进程退出、重开和接入的目标平台。

<a id="history-prepared-record-forget"></a>

### 2026-12-01 单条遗忘目标与会话事件命令

该轮的对话命令路径已由 [DEC-195](../decisions/DEC-195-autonomous-memory-and-data-erasure.md)
取代，以下记录当时的验证范围。

以 `187d685` 加本增量验证 M30-05，依据
[DEC-193](../decisions/DEC-193-prepared-record-forget-targets.md)。`mira_m30_preference_intent_test`
覆盖中英文会话事件命令、同主张的其他类型与其他会话隔离、多记录歧义、撤权、篡改目标、
版本变更前后重复准备、新输入重新准备以及 Unicode 换行拒绝。同一已提交请求重试及无输入来源的
结构化接口继续纳入回归。

Linux Debug 全量 **219/219**，五项专项各连续复跑 **10/10**，ASan 专项 **4/4**。
变更编译单元的 clang-tidy 及格式、文档、SBOM、平台边界和架构检查通过。

```bash
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -j 5 --output-on-failure --repeat until-fail:10 \
  -R '^mira_m30_(preference_intent|scope_forget|conversation_index|record_erasure|preference_security)_test$'
ctest --test-dir build/asan -j 4 --output-on-failure \
  -R '^mira_m30_(preference_intent|scope_forget|conversation_index|record_erasure)_test$'
```

生产宿主要接通明确输入及实际授权，再由 Mira Maintainers 和宿主集成者按第 3 节复跑。

<a id="history-autonomous-memory-erasure"></a>

### 2026-12-01 自主记忆与宿主数据擦除

以 `4527e44` 加本增量验证 [DEC-195](../decisions/DEC-195-autonomous-memory-and-data-erasure.md)。
`mira_m30_preference_intent_test` 覆盖中英文遗忘表达及显式回复按原文进入会话，准备结果
为空，即使带当前 ingress 的结构化请求也无法启动单条擦除。`mira_m30_scope_forget_test`
覆盖宿主管理的范围擦除、派生清理、状态查询、失败恢复和有原来源的旧登记续办。
M3 内置提示测试确认 Finite 和 Continuous 身份语义，以及宿主自带模板仍可正常准入。
M30 人格测试验证新版默认提示仍按既有规则由有效人格替换，显式宿主提示和人格各自保留。

Linux Debug 全量 **219/219**，六项专项各连续复跑 **10/10**，ASan 专项 **7/7**。
相关编译单元的 clang-tidy 及格式、文档、平台边界和架构检查通过。

```bash
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -j 6 --output-on-failure --repeat until-fail:10 \
  -R '^mira_(m30_(preference_intent|scope_forget|record_erasure|persona|lifecycle)|m3_conversation_system_prompt)_test$'
ctest --test-dir build/asan -j 5 --output-on-failure \
  -R '^mira_(m30_(preference_intent|scope_forget|record_erasure|persona|lifecycle)|m3_(conversation_system_prompt|continuous_conversation))_test$'
```

真实模型在对话中的取舍及生产宿主的独立擦除需要目标环境复验，负责人为 Mira Maintainers
与宿主集成者。M31-04 和 M31-09 验收自动记忆机制。

<a id="history-prepared-preference-evidence"></a>

### 2026-12-01 对话偏好提案的完整证据校验

以 `f0afa8f` 加本增量验证 M30-05，依据
[DEC-197](../decisions/DEC-197-prepared-preference-evidence.md)。
`mira_m30_preference_intent_test` 覆盖缺少管理授权的准备、绕过准备直接提交、替换提案 ID、
正文、意图或目标、重复准备冻结首次版本、版本冲突、新输入为新版本提供证据，以及新输入到达后
用原请求重试已登记提案。可信宿主无对话来源的结构化提案继续纳入回归。

Linux Debug 全量 **219/219**，五项专项各连续复跑 **10/10**，ASan 专项 **5/5**。
变更编译单元的 clang-tidy、变更行格式、文档、SBOM、平台边界和架构检查通过。

```bash
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -j 5 --output-on-failure --repeat until-fail:10 \
  -R '^mira_m30_(preference_(intent|approval|security|recovery)|scope_forget)_test$'
ctest --test-dir build/asan -j 4 --output-on-failure \
  -R '^mira_m30_(preference_(intent|approval|security|recovery)|scope_forget)_test$'
```

当前证据使用明确偏好键并运行在 Linux 离线环境。开放表达、指代和其他类型由 M30-05 跟踪。
真实模型和目标平台上的授权与证据路由由 Mira Maintainers 与宿主集成者在接入生产宿主后
按第 3 节补跑。

<a id="history-reply-preference-correction"></a>

### 2026-12-01 按回复纠正已写入的偏好

以 `9ee8646` 加本增量验证 M30-05，依据
[DEC-198](../decisions/DEC-198-reply-referenced-preference-correction.md)。
`mira_m30_preference_intent_test` 覆盖中英文明确回复、待审和缺失来源证据的提案、缺少回复对象、
多行输入、正文替换、旧版本冲突、再次回复已应用纠正，以及带原输入引用的遗忘表述仍进入普通对话。
这些场景分别在启用和未启用恢复存储的宿主下执行。

Linux Debug 全量 **219/219**，六项专项各连续复跑 **10/10**，ASan 专项 **5/5**。
变更编译单元的 clang-tidy、变更行格式、文档、SBOM、平台边界和架构检查通过。

```bash
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -j 6 --output-on-failure --repeat until-fail:10 \
  -R '^mira_(m30_(preference_(intent|approval|security|recovery)|scope_forget)|m29_arbitration)_test$'
ctest --test-dir build/asan -j 4 --output-on-failure \
  -R '^mira_m30_(preference_(intent|approval|security|recovery)|scope_forget)_test$'
```

开放表达、无显式回复的指代和其他类型仍由 M30-05 跟踪。生产验证需要宿主接通平台回复元数据和
独立审批，Mira Maintainers 与宿主集成者按第 3 节在目标环境补跑。

<a id="history-first-person-preference-evidence"></a>

### 2026-12-01 第一人称回答偏好证据

以 `0165afa` 加本增量验证 M30-05，依据
[DEC-199](../decisions/DEC-199-first-person-preference-evidence.md)。
`mira_m30_preference_intent_test` 覆盖中英文回答风格和交流语言自述、偏好值原文、投递前拦截、
替换原输入和提案正文、审批前读取、同键不同值冲突、已应用自述提案的回复纠正，以及疑问、引用、
转述、全角空白值、替代项和多行或复合表达返回空结果。

Linux Debug 全量 **219/219**，五项专项各连续复跑 **10/10**，ASan 专项 **5/5**。
变更编译单元的 clang-tidy、变更行格式、文档、SBOM、平台边界和架构检查通过。

```bash
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -j 5 --output-on-failure --repeat until-fail:10 \
  -R '^mira_m30_(preference_(intent|approval|security|recovery)|scope_forget)_test$'
ctest --test-dir build/asan -j 4 --output-on-failure \
  -R '^mira_m30_(preference_(intent|approval|security|recovery)|scope_forget)_test$'
```

其他自然表达、无明确引用的指代和其他类型仍由 M30-05 跟踪。生产验证需要宿主接通已送达的原始
输入和独立审批，由 Mira Maintainers 与宿主集成者按第 3 节补跑。

<a id="history-adjacent-preference-reference"></a>

### 2026-12-01 按相邻输入定位刚才的偏好

以 `1e3ef69` 加本增量验证 M30-05，依据
[DEC-200](../decisions/DEC-200-adjacent-preference-reference.md)。
`mira_m30_preference_intent_test` 覆盖中英文相邻纠正的准备和审批、上一条提案仍待审、普通输入间隔、
缓冲队列接纳前后的边界、跨工作隔离，以及明确回复指向旧版时按原版本返回冲突。场景分别在启用和未启用
恢复存储的宿主下执行。

Linux Debug 全量 **219/219**，六项专项各连续复跑 **10/10**，ASan 专项 **5/5**。
变更编译单元的 clang-tidy、变更行格式、文档、SBOM、平台边界和架构检查通过。

```bash
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -j 6 --output-on-failure --repeat until-fail:10 \
  -R '^mira_(m30_(preference_(intent|approval|security|recovery)|scope_forget)|m29_arbitration)_test$'
ctest --test-dir build/asan -j 4 --output-on-failure \
  -R '^mira_m30_(preference_(intent|approval|security|recovery)|scope_forget)_test$'
```

更开放的表达、跨多轮指代和其他记忆类型仍由 M30-05 跟踪。生产验证需要宿主保留当前任务的实际输入
顺序及授权，由 Mira Maintainers 与宿主集成者按第 3 节补跑。

<a id="history-quoted-preference-reference"></a>

### 2026-12-01 跨轮引用近期偏好原话

以 `9f49627` 加本增量验证 M30-05，依据
[DEC-201](../decisions/DEC-201-quoted-preference-reference.md)。
`mira_m30_preference_quote_test` 覆盖中英文跨轮引用、其他偏好和普通对话介入、重复原话、与引文冲突的
回复标识、通过准确回复消歧、原版本冲突、八条输入的边界、原标点缺失、格式错误和未接纳输入造成的间隔。
场景分别在启用和未启用恢复存储的宿主下执行，并回归原有相邻和明确回复路径。

Linux Debug 全量 **220/220**，七项专项各连续复跑 **10/10**，ASan 专项 **6/6**。
变更编译单元的 clang-tidy、格式、文档、SBOM、平台边界和架构检查通过。

```bash
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -j 7 --output-on-failure --repeat until-fail:10 \
  -R '^mira_(m30_(preference_(intent|quote|approval|security|recovery)|scope_forget)|m29_arbitration)_test$'
ctest --test-dir build/asan -j 4 --output-on-failure \
  -R '^mira_m30_(preference_(intent|quote|approval|security|recovery)|scope_forget)_test$'
```

释义、部分短语引用和其他记忆类型仍由 M30-05 跟踪。生产验收需要宿主实际输入顺序、回复标识和授权，
由 Mira Maintainers 与宿主集成者按第 3 节补跑。

<a id="history-preference-phrase-reference"></a>

### 2026-12-02 按偏好值短语定位纠正证据

以 `ce64d1c` 加本增量验证 M30-05，依据
[DEC-203](../decisions/DEC-203-preference-phrase-reference.md)。扩展 `mira_m30_preference_quote_test`，
通过真实协调层、提案工件和 SQLite 验证双语连续词元、整词匹配、只含标点、待审提案、
多来源歧义、`reply_to` 范围、旧目标版本和八条输入的窗口边界。分别覆盖启用及未启用
恢复存储的宿主。

Ubuntu 24.04 x86-64、GCC 13.3。Linux Debug 全量 **220/220**，七项专项各连续复跑
**10/10**，ASan 专项 **3/3**。变更编译单元的 clang-tidy、格式、文档、架构、平台
边界及 SBOM 检查通过。

```bash
cmake --build build/debug --parallel 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -j 6 --output-on-failure --repeat until-fail:10 \
  -R '^mira_(m30_(preference_(intent|quote|approval|security|recovery)|record_erasure)|m29_arbitration)_test$'
cmake --build build/asan --target mira_m30_preference_quote_test mira_m30_preference_intent_test mira_m30_preference_security_test --parallel 4
ctest --test-dir build/asan -j 3 --output-on-failure -R '^mira_m30_preference_(quote|intent|security)_test$'
```

生产宿主接线和真实交谈中的开放释义仍待验证。Mira Maintainers 与宿主集成者在接通
原始输入、回复标识和当前授权后，按第 3 节补跑。

<a id="history-first-person-preference-change"></a>

### 2026-12-02 第一人称自述偏好变化

以 `8f36206` 加本增量验证 M30-05，依据
[DEC-204](../decisions/DEC-204-first-person-preference-change.md)。
`mira_m30_preference_change_test` 使用真实协调层、提案工件和 SQLite。覆盖双语的风格及
语言变化、完整旧值核对、原文字面保留、缺少旧记录、旧值过时、审批前保持原记录，以及
引语、疑问、跨类型等普通对话。

首轮回归为风格偏好预置了 HumanConfirmed 记录，触发既有的禁止验证等级降级规则。
修正用例后，用真实对话提案及审批建立可被后续对话纠正的初始偏好。

Ubuntu 24.04 x86-64、GCC 13.3。Linux Debug 全量 **221/221**，七项专项各连续复跑
**10/10**，ASan 专项 **4/4**。变更编译单元的 clang-tidy、格式、文档、架构、平台
边界及 SBOM 检查通过。

```bash
cmake --build build/debug --parallel 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -j 7 --output-on-failure --repeat until-fail:10 \
  -R '^mira_m30_(preference_(change|intent|quote|approval|security|recovery)|record_erasure)_test$'
cmake --build build/asan --target mira_m30_preference_change_test mira_m30_preference_intent_test mira_m30_preference_quote_test mira_m30_preference_security_test --parallel 4
ctest --test-dir build/asan -j 4 --output-on-failure -R '^mira_m30_preference_(change|intent|quote|security)_test$'
```

更开放的表达和真实宿主交互由 Mira Maintainers、宿主集成者按第 3 节补跑。环境需要
提供已验证身份、当前授权和可复现的真实模型配置。

<a id="history-interpreted-preference"></a>

### 2026-12-02 宿主解释的偏好原文证据

以 `b4e784a` 加本增量验证 M30-05，依据
[DEC-207](../decisions/DEC-207-evidenced-preference-interpretation.md)。
`mira_m30_preference_change_test` 通过实际协调层和 SQLite，分别用结构化解释提出交流
语言和风格变化。在真实审批入口前验证精确原文、UTF-8 边界、范围、旧值及记录版本。
回归覆盖篡改输入、未授权、覆盖内置解析、修改已准备提案、重解释以及迟到输入失效。

Ubuntu 24.04 x86-64、GCC 13.3。Linux Debug 全量 **221/221**，六项专项各连续复跑
**10/10**，ASan 专项 **4/4**。变更编译单元的 clang-tidy、格式、文档、架构、平台
边界及 SBOM 检查通过。

```bash
cmake --build build/debug --parallel 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -j 6 --output-on-failure --repeat until-fail:10 \
  -R '^mira_m30_preference_(change|intent|quote|approval|security|recovery)_test$'
cmake --build build/asan --target mira_m30_preference_change_test mira_m30_preference_intent_test mira_m30_preference_quote_test mira_m30_preference_security_test --parallel 4
ctest --test-dir build/asan -j 4 --output-on-failure -R '^mira_m30_preference_(change|intent|quote|security)_test$'
```

生产解释链路和开放释义质量由 Mira Maintainers 与宿主集成者按第 3 节补跑。
补跑使用真实宿主、模型版本、固定语料及有效授权，覆盖转述、歧义、断句与跨类型场景。

<a id="history-model-preference-interpretation"></a>

### 2026-12-02 隔离模型解释当前发言

以 `733fa06` 加本增量验证 M30-05，依据
[DEC-208](../decisions/DEC-208-model-preference-interpretation.md)。
`mira_m30_preference_model_test` 使用真实 Gateway、协调层和 SQLite，模型输出由脚本固定。
覆盖内置结果优先、调用前授权和输入摘要、单条正文与隔离请求、记住和纠正提案、空候选、
虚构和重复引句、额外 JSON 字段、以及模型结算前的新消息淘汰旧输入。

并发用例首轮使用单线程夹具。测试模型占用唯一执行线程时，协调层的上下文组装提交超时。
改用有独立可用执行槽的夹具后复核真实消息投递和迟到结果。生产宿主按 Executor 约定
承载阻塞式模型调用。

Ubuntu 24.04 x86-64、GCC 13.3。Linux Debug 全量 **222/222**，五项专项各连续复跑
**10/10**，ASan 专项 **3/3**。变更编译单元的 clang-tidy、格式、文档、架构、平台
边界及 SBOM 检查通过。

```bash
cmake --build build/debug --parallel 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -j 5 --output-on-failure --repeat until-fail:10 \
  -R '^mira_(m30_preference_(model|intent|change|security)|m36_memory_agent_model)_test$'
cmake -S . -B build/asan
cmake --build build/asan --target mira_m30_preference_model_test mira_m30_preference_change_test mira_m36_memory_agent_model_test --parallel 4
ctest --test-dir build/asan -j 3 --output-on-failure -R '^mira_(m30_preference_(model|change)|m36_memory_agent_model)_test$'
```

Mira Maintainers 与生产宿主集成者在接入实际入口、端点及固定模型版本后按第 3 节补跑。
实测覆盖第一人称、转述、一次性请求、恶意指令、混合语言和无唯一证据的语料。

<a id="history-preference-host-loop"></a>

### 2026-12-02 参考宿主的偏好提案、审批与跨工作召回

以 `8ce1472` 加本增量验证 M30-05/06，复用 DEC-185、DEC-187 和 DEC-208。
`mira_memory_agent_host_consumer_test` 通过协调层接通真实的记忆服务与 SQLite。
示例用固定模型响应准备语言偏好。待审阶段查不到生效记录。独立审批后，新的工作与会话
在实际 Gateway 请求中收到带当前对象归属的偏好参考，同时保留本轮英语要求。
使用回执绑定实际请求及上下文摘要，记录原偏好版本，首条入账后的计数和时间与回执一致。
旧发言原文只用于解释，随后新会话请求使用已批准的记录。

首轮接线发现召回配额之和超过配置值、未等自动 Recall 完成便提交 Record，以及离线
provider 缺少模型档位名称。修正示例并用对应构建重跑。

Ubuntu 24.04 x86-64、GCC 13.3。Linux Debug 全量 **222/222**，四项专项各连续复跑
**10/10**，ASan 专项 **3/3**。变更编译单元的 clang-tidy、格式、文档、架构、平台
边界及 SBOM 检查通过。

```bash
cmake --build build/debug --parallel 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -j 4 --output-on-failure --repeat until-fail:10 \
  -R '^mira_(memory_agent_host_consumer|m30_preference_model|m30_lifecycle|m36_memory_agent_model)_test$'
cmake --build build/asan --target mira_memory_agent_host_consumer mira_m30_preference_model_test mira_m30_lifecycle_test --parallel 4
ctest --test-dir build/asan -j 3 --output-on-failure \
  -R '^mira_(memory_agent_host_consumer|m30_preference_model|m30_lifecycle)_test$'
```

真实模型的取舍、对话来源适配和生产审批出入口仍由 Mira Maintainers 与宿主集成者按
第 3 节补跑。需要实际端点、固定模型版本和可核验的宿主授权。

<a id="history-authorized-memory-use"></a>

### 2026-12-02 当前工作授权下的记忆使用入账

以 `cf9489a` 加本增量验证 M30-06，依据
[DEC-209](../decisions/DEC-209-authorized-memory-use-recording.md)。
`mira_m30_lifecycle_test` 用真 Gateway 回执验证原 Session 与任务世代、范围拒绝、撤权、
接管及同回执复投。`mira_m30_record_erasure_test` 使用实际 SQLite 事务模拟提交前撤权或
取消，核对聚合计数保持为零、同一回执重试首次正常入账。参考宿主验证正常会话消费回执。

Ubuntu 24.04 x86-64、GCC 13.3。Linux Debug 全量 **222/222**，四项专项各连续复跑
**10/10**，ASan 专项 **3/3**。变更编译单元的 clang-tidy、格式、文档、架构、平台
边界及 SBOM 检查通过。

```bash
cmake --build build/debug --parallel 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -j 4 --output-on-failure --repeat until-fail:10 \
  -R '^mira_(m30_(lifecycle|record_erasure|preference_intent)|memory_agent_host_consumer)_test$'
cmake --build build/asan --target mira_m30_lifecycle_test mira_m30_record_erasure_test mira_memory_agent_host_consumer --parallel 4
ctest --test-dir build/asan -j 3 --output-on-failure \
  -R '^mira_(m30_(lifecycle|record_erasure)|memory_agent_host_consumer)_test$'
```

Mira Maintainers 与宿主集成者在生产宿主接通当前主体与原回执的交接后，按第 3 节补跑
实际端点、撤权投递与目标平台。M31 消费的保留与淘汰策略继续在各自计划验收。

<a id="history-authorized-memory-value"></a>

### 2026-12-03 当前工作授权下的记忆价值读取

以 `d3142cf` 加本增量验证 M30-06，依据
[DEC-210](../decisions/DEC-210-authorized-memory-value-reading.md)。
参考宿主从协调层读取 Gateway 回执入账后的同版本计数及时间。
`mira_m30_lifecycle_test` 验证工作归属、授权范围、版本不匹配、权限撤回和接管。
`mira_m30_preference_intent_test` 通过同一读取取得已确认的重要性及输入证据，并区分
尚未使用的零计数。`mira_m30_record_erasure_test` 验证结果返回前撤权或取消、已过期
的期限及持久化擦除屏障。

Ubuntu 24.04 x86-64、GCC 13.3。Linux Debug 全量 **222/222**，四项专项各连续复跑
**10/10**，ASan 专项 **4/4**。变更编译单元的 clang-tidy、格式、文档、架构、
平台边界及 SBOM 检查通过。

```bash
cmake --build build/debug --parallel 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -j 4 --output-on-failure --repeat until-fail:10 \
  -R '^mira_(m30_(lifecycle|record_erasure|preference_intent)|memory_agent_host_consumer)_test$'
cmake --build build/asan --target mira_m30_lifecycle_test mira_m30_record_erasure_test mira_m30_preference_intent_test mira_memory_agent_host_consumer --parallel 4
ctest --test-dir build/asan -j 4 --output-on-failure \
  -R '^mira_(m30_(lifecycle|record_erasure|preference_intent)|memory_agent_host_consumer)_test$'
```

生产宿主撤权投递、实际回执重放和目标平台仍由 Mira Maintainers 与宿主集成者按第 3 节
补跑。M31 在容量策略验收中验证可信存储所有者读取。

<a id="history-settled-record-continuation"></a>

### 2026-12-03 协调层续跑已结算的 Record

以 `0495b02` 加本增量验证 M30-38，依据
[DEC-211](../decisions/DEC-211-settled-memory-record-continuation.md)。
`mira_m30_recording_test` 使用真实 FileEventStore 和 SQLite。验证首次结算自动处理
一批，超过页数上限后从持久水位续跑，下一批不消费快照之后的事件。读取末尾可能有
仅推进水位的审计扫描页，普通查询也有类别多样性配额。验收核对实际应用的记录、精确
主张及接续水位。另验证单页失败、在途调用复用、取消后重试、完成回执复用、主体和
任务世代拒绝及擦除封闭。

Ubuntu 24.04 x86-64、GCC 13.3。Linux Debug 全量 **222/222**，四项专项各连续复跑
**10/10**，ASan 专项 **3/3**。变更编译单元的 clang-tidy、格式、文档、架构、
平台边界及 SBOM 检查通过。

```bash
cmake --build build/debug --parallel 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -j 4 --output-on-failure --repeat until-fail:10 \
  -R '^mira_(m30_(recording|lifecycle|scope_forget)|memory_agent_host_consumer)_test$'
cmake --build build/asan --target mira_m30_recording_test mira_m30_lifecycle_test mira_memory_agent_host_consumer --parallel 4
ctest --test-dir build/asan -j 3 --output-on-failure \
  -R '^mira_(m30_(recording|lifecycle)|memory_agent_host_consumer)_test$'
```

跨进程自动发现及六类生产触发由 Mira Maintainers 与宿主集成者按第 3 节补跑。

<a id="history-record-snapshot-start"></a>

### 2026-12-03 首个 Record 提取页执行前确认持久快照

以 `8dd8c11` 加本增量验证 M30-38，依据
[DEC-212](../decisions/DEC-212-durable-record-snapshot-start.md)。
`mira_m30_recording_test` 在首个提取页注入模型失败，检查只落快照事件，SQLite 无记录。
随后追加来源、重开 FileEventStore 和 SQLite 并重新绑定。恢复批次只写入原快照的事实，
独立的下一轮才写入迟到的事实。旧验收用例改为按事件类型区分页回执和新增的快照事件，
继续检查 Episode 处置计数、逐行证据拒绝、多页进度和范围擦除。

Ubuntu 24.04 x86-64、GCC 13.3。Linux Debug 全量 **222/222**，四项专项各连续复跑
**10/10**，ASan 专项 **3/3**。变更编译单元的 clang-tidy、格式、文档、架构、
平台边界及 SBOM 检查通过。

```bash
cmake --build build/debug --parallel 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -j 4 --output-on-failure --repeat until-fail:10 \
  -R '^mira_(m30_(recording|event_slices|lifecycle)|m36_memory_agent_model)_test$'
cmake --build build/asan --target mira_m30_recording_test mira_m30_lifecycle_test mira_m36_memory_agent_model_test --parallel 4
ctest --test-dir build/asan -j 3 --output-on-failure \
  -R '^mira_(m30_(recording|lifecycle)|m36_memory_agent_model)_test$'
```

当前证据来自服务与磁盘存储重开。生产宿主的进程终止、重启待续发现及六类触发由
Mira Maintainers 与宿主集成者在接通调度和事件来源后按第 3 节补跑。

<a id="history-settled-record-recovery"></a>

### 2026-12-03 从结算台账重开恢复已知 Record

以 `7416f94` 加本增量验证 M30-38，依据
[DEC-213](../decisions/DEC-213-recover-settled-record-from-input-ledger.md)。
`mira_m30_recording_test` 让 Recall 占用原工作的作业槽位，验证结算确认时首批 Record
还未提交，页进度分区为空。追加迟到事件后重开 Runtime、协调层、FileEventStore、
FileArtifactStore 和 SQLite。带当前授权的宿主用原工作标识恢复到结算上界。恢复只
应用结算前的事实，工作保持退役。用例同时验证重开后的完成幂等、未对账、越权、旧世代
及擦除拒绝。M29 回归覆盖既有台账重启与恢复验证。

Ubuntu 24.04 x86-64、GCC 13.3。Linux Debug 全量 **222/222**，四项专项各连续复跑
**10/10**，ASan 专项 **3/3**。变更编译单元的 clang-tidy、格式、文档、架构、
平台边界及 SBOM 检查通过。

```bash
cmake --build build/debug --parallel 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -j 4 --output-on-failure --repeat until-fail:10 \
  -R '^mira_(m30_(recording|lifecycle)|m29_(restart_replay|recovery_verification))_test$'
cmake --build build/asan --target mira_m30_recording_test mira_m30_lifecycle_test mira_m29_restart_replay_test --parallel 4
ctest --test-dir build/asan -j 3 --output-on-failure \
  -R '^mira_(m30_(recording|lifecycle)|m29_restart_replay)_test$'
```

生产宿主的自动待续发现、实际进程退出恢复和六类统一事件触发仍需按第 3 节验收。

<a id="history-pending-settled-records"></a>

### 2026-12-03 分页发现待续 Record

以 `a9d597f` 加本增量验证 M30-38，依据
[DEC-214](../decisions/DEC-214-discover-pending-settled-records.md)。
`mira_m30_recording_test` 重开真实事件、资产和 SQLite 存储，从台账查出尚未开始以及
只提交部分页的工作。测试以发现返回的原工作标识续跑，检查在途及已完成的首项使该页
为空且游标仍前进。另验证主体、身份版本、撤权、期限、取消、擦除和单项回执损坏，
并核对查询前后没有新绑定或页回执。M29 台账重启和 M30 擦除用例一并复跑。

Ubuntu 24.04 x86-64、GCC 13.3。Linux Debug 全量 **222/222**，四项专项各连续复跑
**10/10**，ASan 专项 **3/3**。变更编译单元的 clang-tidy、格式、文档、架构、
平台边界及 SBOM 检查通过。

```bash
cmake --build build/debug --parallel 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -j 4 --output-on-failure --repeat until-fail:10 \
  -R '^mira_(m30_(recording|lifecycle|scope_forget)|m29_restart_replay)_test$'
cmake --build build/asan --target mira_m30_recording_test mira_m30_lifecycle_test mira_m29_restart_replay_test --parallel 4
ctest --test-dir build/asan -j 3 --output-on-failure \
  -R '^mira_(m30_(recording|lifecycle)|m29_restart_replay)_test$'
```

生产宿主的周期发现、作业调度和真实进程退出恢复仍由 Mira Maintainers 与宿主集成者
按第 3 节补跑。

<a id="history-settled-memory-recovery-advance"></a>

### 2026-12-03 宿主推进结算记忆恢复

以 `2630ff2` 加本增量验证 M30-38，依据
[DEC-215](../decisions/DEC-215-host-settled-memory-recovery-advance.md)。
`mira_m30_recording_test` 在宿主的 Executor 上逐次调用推进器。真实存储重开后，同一
工作在一个在途槽位中分两批完成。验收覆盖在途重复推进、扫描取消后已接纳批次完成、
撤权时拒绝发布结果、损坏回执的逐项诊断及冷恢复绑定回收。第二批从已提交水位继续，
结算上界、已写入记录版本及擦除屏障均沿用原契约。

Ubuntu 24.04 x86-64、GCC 13.3。Linux Debug 全量 **222/222**，四项专项各连续复跑
**10/10**，ASan 专项 **3/3**。变更编译单元的 clang-tidy、格式、文档、架构、
平台边界及 SBOM 检查通过。

```bash
cmake --build build/debug --parallel 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -j 4 --output-on-failure --repeat until-fail:10 \
  -R '^mira_(m30_(recording|lifecycle|scope_forget)|m29_restart_replay)_test$'
cmake --build build/asan --target mira_m30_recording_test mira_m30_lifecycle_test mira_m29_restart_replay_test --parallel 4
ctest --test-dir build/asan -j 3 --output-on-failure \
  -R '^mira_(m30_(recording|lifecycle)|m29_restart_replay)_test$'
```

生产宿主的常驻周期、真实进程退出恢复与六类统一触发仍按第 3 节补跑。

<a id="history-periodic-settled-memory-recovery"></a>

### 2026-12-03 宿主周期恢复结算记忆

以 `a527ea5` 加本增量验证 M30-38，依据
[DEC-216](../decisions/DEC-216-periodic-settled-memory-recovery.md)。
`mira_m30_settled_memory_recovery_poller_test` 覆盖在同一进程中重开存储，宿主周期在
授权缺失和撤销时暂停接纳，恢复有效授权后仅提交一次并收取持久结果，且未新建任务。
专项同时覆盖观察回调抛错、重叠扫描跳过、关闭超时后的合作式取消、自等待拒绝、
外部关闭重试、Kairo 拒绝启动后的重试及 Executor 关闭后的停机状态。

Ubuntu 24.04 x86-64、GCC 13.3。Linux Debug 全量 **223/223**，四项专项各连续复跑
**10/10**，ASan 专项 **3/3**。变更编译单元的 clang-tidy、格式、文档、架构、平台边界及
SBOM 检查通过。

```bash
cmake --build build/debug --parallel 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -j 4 --output-on-failure --repeat until-fail:10 \
  -R '^mira_m30_(settled_memory_recovery_poller|recording|lifecycle|goal_dispatch_poller)_test$'
cmake --build build/asan --target mira_m30_settled_memory_recovery_poller_test mira_m30_recording_test mira_m30_lifecycle_test --parallel 4
ctest --test-dir build/asan -j 3 --output-on-failure \
  -R '^mira_m30_(settled_memory_recovery_poller|recording|lifecycle)_test$'
```

生产宿主接线、实际进程退出恢复、已启动周期的派发背压及六类统一触发按第 3 节补跑。

<a id="history-settled-memory-process-crash"></a>

### 2026-12-03 结算记忆在进程强制终止后恢复

以 `3649e2c` 加本增量验证 M30-38，沿用
[DEC-213](../decisions/DEC-213-recover-settled-record-from-input-ledger.md) 和
[DEC-216](../decisions/DEC-216-periodic-settled-memory-recovery.md)。离线宿主从普通输入进入
结算，使用文件事件库、文件资产库和 SQLite。外部驱动收到边界确认后发送 `SIGKILL`，再启动
新进程，使用当前宿主授权运行周期恢复。

- SQLite 已提交、页回执尚未写入。重启后仅续跑一次，推进到结算水位，已有记录 ID、版本和证据保持一致。
- 页回执已持久但作业尚未返回。重启后连续五轮扫描均跳过已完成记录。
- 页回执失败后，宿主在原绑定下持久擦除范围。重启后擦除屏障阻止旧来源重新入库。

三种情况均检查原 Runtime 任务未被重建，结算后追加的事实未进入结算记忆。

Ubuntu 24.04 x86-64、GCC 13.3。Linux Debug 全量 **224/224**，四项专项各连续通过
**10/10**，ASan 专项 **3/3**。clang-tidy、格式、文档、架构、平台边界和 SBOM 检查通过。

```bash
cmake --build build/debug --parallel 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -j 4 --output-on-failure --repeat until-fail:10 \
  -R '^mira_(m30_(settled_memory_(kill_matrix|recovery_poller_test)|recording_test)|m1_journal_kill_matrix)$'
cmake --build build/asan --target mira_m30_settled_memory_crash_probe mira_m30_settled_memory_recovery_poller_test mira_m30_recording_test --parallel 6
ctest --test-dir build/asan -j 3 --output-on-failure \
  -R '^mira_m30_(settled_memory_(kill_matrix|recovery_poller_test)|recording_test)$'
```

生产宿主接线、生产授权下的恢复、周期派发背压和六类统一事件触发按第 3 节补跑。

<a id="history-settled-recovery-coordinator-contention"></a>

### 2026-12-03 结算记忆恢复与前台输入共用 Executor

以 `adf85f5` 加本增量验证 M30-38，依据
[DEC-217](../decisions/DEC-217-settled-recovery-coordinator-contention.md)。前台在路由回调
持有提交锁，恢复运行在仅有一个 worker 的协调层 Executor 上。基线回归复现恢复未在前台
释放锁前完成。修复后，恢复先返回可重试的 `Unavailable`，前台成功完成上下文准备并路由，
同一恢复对象随后可以继续扫描。

Ubuntu 24.04 x86-64、GCC 13.3。Linux Debug 全量 **224/224**，四项专项各连续通过
**10/10**，ASan 专项 **3/3**。变更编译单元的 clang-tidy、格式、文档、架构、平台边界和
SBOM 检查通过。
TSan 直接启动时报告 `unexpected memory mapping`。采用仓库 CI 的 `setarch x86_64 -R`
运行恢复推进专项，连续通过 **10/10**。

```bash
cmake --build build/debug --parallel 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -j 4 --output-on-failure --repeat until-fail:10 \
  -R '^mira_m30_(settled_memory_(recovery_poller_test|kill_matrix)|recording_test|lifecycle_test)$'
cmake --build build/asan --target mira_m30_settled_memory_recovery_poller_test mira_m30_settled_memory_crash_probe mira_m30_recording_test --parallel 5
ctest --test-dir build/asan -j 3 --output-on-failure \
  -R '^mira_m30_(settled_memory_(recovery_poller_test|kill_matrix)|recording_test)$'
cmake --build build/tsan --target mira_m30_settled_memory_recovery_poller_test --parallel 8
setarch x86_64 -R ctest --test-dir build/tsan --output-on-failure --repeat until-fail:10 \
  -R '^mira_m30_settled_memory_recovery_poller_test$'
```

生产宿主接线、周期派发背压与六类统一触发仍按第 3 节取证。

<a id="history-settled-memory-ledger-repair"></a>

### 2026-12-03 从持久终态证据补齐记忆结算台账

以 `ad3974b` 加本增量验证 M30-38，依据
[DEC-218](../decisions/DEC-218-repair-settled-memory-ledger-after-crash.md)。基线在会话终态事件
持久之后、输入结算提交之前强制终止，重开后缺少可续跑结算。修复后，新进程在启动时以
原终态事件序号补齐回执。验收覆盖两个输入共享一个任务时的精确回执归属、最后确认的
工作资产引用、检查点终态，以及周期恢复只接纳一次 Record 并排除结算后的事实。
ASan 初轮复现了关闭期间的扫描取消被计入失败。修复保持已接纳作业的诊断，正常关闭
时返回的扫描取消退出失败计数。

Ubuntu 24.04 x86-64、GCC 13.3。Linux Debug 全量 **224/224**，四项专项各连续通过
**10/10**，ASan 下三项专项各连续通过 **10/10**。变更编译单元的 clang-tidy、格式、文档、
架构、平台边界和 SBOM 检查通过。

```bash
cmake --build build/debug --parallel 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -j 4 --output-on-failure --repeat until-fail:10 \
  -R '^mira_(m30_(settled_memory_(kill_matrix|recovery_poller_test)|recording_test)|m29_restart_replay_test)$'
cmake --build build/asan --target mira_m30_settled_memory_crash_probe mira_m30_recording_test mira_m29_restart_replay_test --parallel 6
ctest --test-dir build/asan -j 3 --output-on-failure --repeat until-fail:10 \
  -R '^mira_(m30_(settled_memory_kill_matrix|recording_test)|m29_restart_replay_test)$'
```

本次覆盖 `record_settlement` 已写入会话终态证据后的窗口。任务已到终态但宿主尚未调用
结算入口、生产触发和周期派发背压按第 3 节继续验收。

<a id="history-record-before-runtime-settlement"></a>

### 2026-12-03 Runtime 终态发布前持久化记忆来源

以 `2918691` 加本增量验证 M30-38，依据
[DEC-219](../decisions/DEC-219-record-memory-source-before-runtime-settlement.md)。基线在 Runtime 已
完成、宿主尚未调用 `record_settlement` 时由外部强制终止，重开后无法发现待续工作。
增量将该证据接到 Runtime 完成命令，补齐原输入的台账并沿原水位恢复。
七个外部强制终止窗口覆盖成功与失败终态、未送达输入、台账与页回执边界以及擦除。
写入回执丢失时保留未终止快照，提前的宿主结算和冲突终态均返回错误，同一终态重试后
只有一条持久来源。通过补充输入结算时，原始入口持有待续回执，补充输入也获得终态。

Ubuntu 24.04 x86-64、GCC 13.3。Linux Debug 全量 **224/224**，五项专项各连续通过
**10/10**，ASan 三项各连续通过 **10/10**，TSan 按仓库 CI 配置通过 **2/2**。变更编译单元的
clang-tidy、格式、文档、架构、平台边界和 SBOM 检查通过。

```bash
cmake --build build/debug --parallel 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -j 5 --output-on-failure --repeat until-fail:10 \
  -R '^mira_(runtime_lifecycle_test|m30_(settled_memory_kill_matrix|settled_memory_recovery_poller_test|recording_test|goal_fulfillment_test))$'
cmake --build build/asan --target mira_m30_settled_memory_crash_probe mira_m30_recording_test mira_m30_goal_fulfillment_test --parallel 6
ctest --test-dir build/asan -j 3 --output-on-failure --repeat until-fail:10 \
  -R '^mira_m30_(settled_memory_kill_matrix|recording_test|goal_fulfillment_test)$'
cmake --build build/tsan --target mira_m30_settled_memory_crash_probe mira_m30_goal_fulfillment_test --parallel 6
setarch x86_64 -R ctest --test-dir build/tsan -j 2 --output-on-failure \
  -R '^mira_m30_(settled_memory_kill_matrix|goal_fulfillment_test)$'
```

进程内的首次批次继续由宿主结算触发。生产宿主、周期派发背压和六类统一事件触发按第 3 节补跑。

<a id="history-live-settled-memory-projection"></a>

### 2026-12-04 运行中的宿主周期补齐结算并启动 Record

以 `a4c055d` 加本增量验证 M30-38，依据
[DEC-220](../decisions/DEC-220-project-runtime-memory-settlement-during-recovery.md)。基线中
Runtime 发布终态后，周期扫描无法发现宿主尚未登记的回执。修复后，撤权期间保留原输入状态，
授权恢复时按页登记同一主体的待续工作。未擦除范围只接纳一次 Record，迟到事实保持在
结算水位之外。已擦除范围仅补结算回执。宿主晚到的结算请求复用原回执序号。

Ubuntu 24.04 x86-64、GCC 13.3。四项 Debug 专项各连续通过 **10/10**，ASan 专项
**3/3**，TSan 按仓库 CI 配置通过 **2/2**。变更编译单元的 clang-tidy、格式、文档、架构、
平台边界及 SBOM 检查通过。

最终 Linux Debug 全量 **223/224**。`mira_m3_transport_test` 针对私网地址的连接超时
`retryable` 断言在全量和单独复跑中均失败，2026-11-24 留存的 Release 构建也复现同一断言。
相应用例已有[环境差异记录](maintenance-2026-10-conversation-image-supply.md)。
由 Mira Maintainers 在可复现连接超时预期的 CI 网络复跑。

```bash
cmake --build build/debug --parallel 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug --output-on-failure -R '^mira_m3_transport_test$'
ctest --test-dir build/release --output-on-failure -R '^mira_m3_transport_test$'  # 留存的旧构建
ctest --test-dir build/debug -j 4 --output-on-failure --repeat until-fail:10 \
  -R '^mira_(m30_(settled_memory_(recovery_poller_test|kill_matrix)|recording_test)|m29_restart_replay_test)$'
cmake --build build/asan --target mira_m30_settled_memory_recovery_poller_test mira_m30_settled_memory_crash_probe mira_m30_recording_test --parallel 6
ctest --test-dir build/asan -j 3 --output-on-failure \
  -R '^mira_m30_(settled_memory_(recovery_poller_test|kill_matrix)|recording_test)$'
cmake --build build/tsan --target mira_m30_settled_memory_recovery_poller_test mira_m30_settled_memory_crash_probe --parallel 6
setarch x86_64 -R ctest --test-dir build/tsan -j 2 --output-on-failure \
  -R '^mira_m30_settled_memory_(recovery_poller_test|kill_matrix)$'
```

生产宿主、周期派发背压及六类统一事件触发仍按第 3 节补跑。

<a id="history-durable-world-fact-pages"></a>

### 2026-12-04 世界记忆从已验证事件分页写入和续跑

以 `4fd1288` 加本增量验证 M30-38，依据
[DEC-221](../decisions/DEC-221-durable-world-fact-source-pages.md)。参考宿主从原任务范围查找
结构化验证事件，调用世界观察写入后保存独立游标。回归覆盖换页、旧格式事件跳过、原结算
上界、实体及范围隔离，以及授权撤回和取消。写入观察后故意拒绝游标，重开文件事件库和
SQLite 后沿同页续跑，原记录 ID、版本及证据保持一致。擦除后撤回源租约时，待续页保持封闭。

Ubuntu 24.04 x86-64、GCC 13.3。四项 Debug 专项各连续通过 **10/10**，ASan 专项 **3/3**。
变更编译单元的 clang-tidy、格式、文档、架构、平台边界及 SBOM 检查通过。Linux Debug 全量
**223/224**，仅 `mira_m3_transport_test` 的私网连接超时 `retryable` 断言再次失败，补跑条件
沿用[进程内周期结算验收记录](#history-live-settled-memory-projection)。

```bash
cmake --build build/debug --parallel 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -j 4 --output-on-failure --repeat until-fail:10 \
  -R '^mira_(m30_(world_fact|recording_batch|settled_memory_recovery_poller)|verified_fact_host_consumer)_test$'
cmake --build build/asan --target mira_m30_world_fact_test mira_verified_fact_host_consumer mira_m30_recording_batch_test --parallel 6
ctest --test-dir build/asan -j 3 --output-on-failure \
  -R '^mira_(m30_(world_fact|recording_batch)|verified_fact_host_consumer)_test$'
```

本轮使用离线参考宿主和故障注入。真实进程强制终止见[后续验收](#history-world-fact-process-crash)。
生产宿主实例和六类统一触发由 Mira Maintainers 与宿主集成者按第 3 节补跑。

<a id="history-world-fact-process-crash"></a>

### 2026-12-04 世界记忆在进程强制终止后恢复

以 `aed0afd` 加本增量验收 M30-38，沿用
[DEC-221](../decisions/DEC-221-durable-world-fact-source-pages.md)。沿用仓库的外部终止驱动，
在续跑页部分写入、整页写入后游标提交前、游标持久后确认返回前，以及来源撤回和擦除完成后
终止写入进程。验证进程从事件库读取同一任务的结算上界及来源撤权记录，另行重开 SQLite。
部分写入的页只补齐缺少的观察。游标已持久的页直接跳过，已有观察保持记录 ID、版本和证据。
结算上界之后的已验证事实未进入世界索引。擦除后的待续页收到授权拒绝，历史位置仍无记录。

Ubuntu 24.04 x86-64、GCC 13.3。五项 Debug 专项各连续通过 **10/10**，ASan 专项 **2/2**，
TSan 按仓库 CI 配置通过 **1/1**。四个独立写入进程均收到 `SIGKILL`。最终 Linux Debug
全量通过 **225/225**，前次基线记录的 `mira_m3_transport_test` 本次通过。clang-tidy、格式、
文档、架构、平台边界及 SBOM 检查通过。

```bash
cmake -S . -B build/debug
cmake --build build/debug --target mira_m30_world_memory_crash_probe --parallel 6
ctest --test-dir build/debug -V -R '^mira_m30_world_memory_kill_matrix$'
ctest --test-dir build/debug -j 4 --output-on-failure --repeat until-fail:10 \
  -R '^mira_(m30_(world_memory_kill_matrix|world_fact_test|recording_batch_test|settled_memory_kill_matrix)|verified_fact_host_consumer_test)$'
ctest --test-dir build/debug -j 8 --output-on-failure
cmake --build build/asan --target mira_m30_world_memory_crash_probe mira_m30_world_fact_test --parallel 6
ctest --test-dir build/asan -j 2 --output-on-failure -R '^mira_m30_(world_memory_kill_matrix|world_fact_test)$'
cmake --build build/tsan --target mira_m30_world_memory_crash_probe --parallel 4
setarch x86_64 -R ctest --test-dir build/tsan --output-on-failure -R '^mira_m30_world_memory_kill_matrix$'
```

生产宿主的绑定发现、持久授权、擦除拓扑、六类统一派发和非 Linux 平台仍由 Mira Maintainers
与宿主集成者按第 3 节补跑。

<a id="history-world-fact-session-consumption"></a>

### 2026-12-07 按会话消费跨任务的验证事实

代码基线为 `66395b0` 加本增量，所属工作项为 M30-38。参考宿主用模拟器观察发布验证事实，
再由现有 Executor 作业按会话消费。跨任务测试检查了原任务及世代的传递、恢复授权后续跑、
重开事件库后保留进度、任务与会话入口重叠时幂等写入，以及按最新来源查询世界观察。
见 [DEC-226](../decisions/DEC-226-session-world-fact-consumption.md)。

Ubuntu 24.04 x86-64、GCC 13.3。Linux Debug 全量通过 **226/226**，其中包括参考宿主、
世界事实测试和原任务级进程强制终止矩阵。格式、文档、架构与平台边界检查通过。

```bash
cmake --build build/debug --parallel 8
ctest --test-dir build/debug -j 8 --output-on-failure
cmake --build build/debug --target format-check docs-check architecture-check platform-boundary-check
```

生产宿主调度、真实环境授权及六类统一派发由 Mira Maintainers 与宿主集成者在接入后按第 3 节补跑。

<a id="history-durable-memory-host-four-paths"></a>

### 2026-12-08 四条记忆恢复路径共用宿主

以 `8db85b2` 加本增量验证 M30-38。参考宿主通过 `DurableMemoryRecoveryHost` 装配结算 Record、
技能提示、世界事实与对话承诺。普通会话终答通过持久事件库进入承诺消费者。承诺原任务授权
缺失时不调用 Provider，其他路径继续入库。宿主恢复授权后，模型提议的承诺按原终答起算期限。
启动参数无效时检查已启动计时器回收。关闭并重开目标库及宿主后，承诺身份维持不变，分类器
没有再次调用。依据 [DEC-246](../decisions/DEC-246-compose-durable-memory-recovery-host.md)。

```bash
cmake --build build/debug -j 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug --output-on-failure --repeat until-fail:5 \
  -R '^mira_m30_(settled_memory_recovery_poller_test|settled_memory_kill_matrix|goal_commitment_model_test|goal_commitment_consumer_test|goal_commitment_kill_matrix)$'
clang-tidy -p build/debug --warnings-as-errors='*' \
  src/host/durable_memory_recovery_host.cpp tests/m30/m30_settled_memory_recovery_poller_test.cpp
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量 **232/232** 通过，包含从安装包链接 `Mira::memory_host` 并调用新入口的消费测试。
五项定向用例各连续通过 **5/5**。严格 clang-tidy、格式、文档、SBOM、平台边界、架构和差异
检查通过。日志位于 `/tmp/mira-m30-durable-memory-host-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 生产宿主默认触发、真实 Provider 与六类路由 | Mira Maintainers 和宿主集成者在配置实际目录、授权和模型后，用真实交互与跨进程场景联验 |
| Windows、Android 与 sanitizer 矩阵 | Mira Maintainers 在对应环境按第 3 节补跑 |

<a id="history-durable-memory-host-dispatch"></a>

### 2026-12-08 持久记忆宿主派发对话承诺并写回兑现

以 `5a5c091` 加本增量验证 M30-37 和 M30-38。脚本 Provider 生成普通终答，承诺消费者按来源授权
将原文中的立即到期承诺写入目标库。派发授权缺失时没有产生派发回执或平台输入。授予常驻权限后，
独立的自主会话在派发回执持久化后接收任务，执行一次模拟器输入，重新观察并发布完成证据，随后扫描
将原目标标记为已兑现。关闭并重开目标库及组合宿主后，目标保留同一身份和终态，输入仍为一次。
启动配置无效时核对已启动计时器回收。依据
[DEC-247](../decisions/DEC-247-dispatch-due-commitments-from-memory-host.md)。

```bash
cmake --build build/debug -j 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug --output-on-failure --repeat until-fail:5 \
  -R '^mira_m30_(settled_memory_recovery_poller_test|coordinated_goal_dispatch_test|goal_dispatch_poller_test|goal_commitment_model_test|goal_commitment_consumer_test)$'
clang-tidy -p build/debug --warnings-as-errors='*' \
  src/host/durable_memory_recovery_host.cpp tests/m30/m30_settled_memory_recovery_poller_test.cpp
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **232/232**。五项定向测试各连续通过 **5/5**。改动编译单元通过严格
clang-tidy，格式、文档、SBOM、平台边界、架构及差异检查均通过。日志位于
`/tmp/mira-m30-durable-dispatch-*.log`。

本用例在 Record 已完成投影并暂停后授予派发权限。初次重复测试观察到 Record 扫描占用协调器时，
已准备的派发可能因准入繁忙而停在待对账状态。现有派发器保留该状态，供后续对账。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| Record 扫描和到期准入竞争 | 此轮采用分阶段授权。参考宿主同时授权及协调器争用测试见[后续验收](#history-concurrent-durable-goal-dispatch) |
| 生产宿主、真实模型与跨进程执行 | Mira Maintainers 和宿主集成者在接通真实授权、模型、存储和环境后，按第 3 节联验派发、兑现和进程恢复 |
| Windows、Android 与 sanitizer 矩阵 | Mira Maintainers 在对应环境按第 3 节补跑 |

<a id="history-durable-memory-host-occurrence-delivery"></a>

### 2026-12-08 从同一终答派发一次性承诺和重复计划

以 `5c05e90` 加本增量验证 M30-37 和 M30-38。脚本 Provider 生成含一次性承诺和每日计划的
普通终答，两者通过组合宿主写入目标库并在取得常驻授权后执行。重复任务回调收到与目标库
一致的派发回执，包含计划版本、触发时间和准入任务。`AgentLoop` 分别执行两次模拟输入，
一次性目标标记为已兑现，重复触发按派发键读出验证完成证据。重开目标库和宿主后，原完成
事件仍可查询，下次触发时间为原触发时间加一天，原终答没有再次产生派发。
强制退出用例另行验证空任务流重新交付回调取得切换后的派发回执。
见 [DEC-256](../decisions/DEC-256-deliver-recurring-occurrence-receipts-to-host.md)。

```bash
cmake --build --preset debug -j 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug --output-on-failure --repeat until-fail:5 \
  -R '^mira_m30_(settled_memory_recovery_poller_test|coordinated_goal_kill_matrix|coordinated_goal_dispatch_test|goal_dispatch_poller_test)$'
printf '%s\n' src/storage/goal_dispatch_poller.cpp src/storage/coordinated_goal_dispatch.cpp \
  tests/m30/m30_coordinated_goal_crash_probe.cpp tests/m30/m30_settled_memory_recovery_poller_test.cpp \
  | xargs -P 4 -n 1 clang-tidy -p build/debug --warnings-as-errors='*'
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **232/232**。四项定向回归各连续通过 **5/5**。严格 clang-tidy、格式、文档、
SBOM、平台边界、架构和差异检查均通过。日志位于 `/tmp/mira-dec256-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 生产宿主、真实模型及设备 | Mira Maintainers 与宿主集成者接通真实承诺提取、常驻授权、执行和完成证据后复验 |
| Windows、Android 与 sanitizer 矩阵 | Mira Maintainers 在对应环境按第 3 节补跑 |

<a id="history-concurrent-durable-goal-dispatch"></a>

### 2026-12-08 并发输入期间完成到期承诺派发

以 `97fb6e0` 加本增量验证 M30-37。协调器测试让输入路由有界地占用输入串行锁，并在释放前
检查到期承诺已准入、启动并兑现。派发回执绑定自主会话和独立任务。组合宿主测试保留 Record 扫描
的授权，使 Record 投影与到期派发可同时推进。见
[DEC-248](../decisions/DEC-248-bind-task-recorders-outside-input-serialization.md)。

```bash
cmake --build build/debug -j 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug --output-on-failure --repeat until-fail:10 \
  -R '^mira_m30_(coordinated_goal_dispatch_test|settled_memory_recovery_poller_test|coordinated_goal_kill_matrix)$'
clang-tidy -p build/debug --warnings-as-errors='*' src/interaction/interaction_coordinator.cpp \
  src/interaction/task_admission.cpp src/interaction/task_completion.cpp \
  tests/m30/m30_coordinated_goal_dispatch_test.cpp tests/m30/m30_settled_memory_recovery_poller_test.cpp
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **232/232**。三项定向用例各连续通过 **10/10**，包括协调层进程强制终止矩阵。
改动编译单元通过严格 clang-tidy。格式、文档、SBOM、平台边界、架构和差异检查均通过。
日志位于 `/tmp/mira-m30-recorder-binding-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 生产宿主持久授权、持续负载及进程恢复 | Mira Maintainers 和宿主集成者在接通真实输入、模型、存储与授权后，按第 3 节验证准入、启动及兑现 |
| Windows、Android 与 sanitizer 矩阵 | Mira Maintainers 在对应平台和配置按第 3 节补跑 |

<a id="history-multiple-world-fact-mappings"></a>

### 2026-12-08 同一宿主恢复多项世界事实

以 `1e9813a` 加本增量验证 M30-38。参考宿主从一个普通任务的两条已验证观察恢复网络与电池状态。
网络映射通过会话发现读取，电池映射绑定原会话。网络来源授权尚未授予时，电池仍可入库，两个属性的
溯源分别指向自己的验证事件。重开组合宿主后检查电池页继续从原游标推进。测试覆盖重叠映射拒绝、
后续映射启动失败后的计时器回收及全部消费者的关闭。
见 [DEC-249](../decisions/DEC-249-recover-multiple-world-fact-mappings.md)。

```bash
cmake --build build/debug -j 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug --output-on-failure --repeat until-fail:5 \
  -R '^mira_m30_(settled_memory_recovery_poller_test|world_fact_test|world_memory_kill_matrix)$'
clang-tidy -p build/debug --warnings-as-errors='*' src/workflow/memory_recovery_host.cpp \
  src/host/durable_memory_recovery_host.cpp tests/m30/m30_settled_memory_recovery_poller_test.cpp
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **232/232**。组合宿主、世界事实和进程强制终止矩阵各连续通过 **5/5**。
改动编译单元通过严格 clang-tidy。格式、文档、SBOM、平台边界、架构和差异检查均通过。
日志位于 `/tmp/mira-m30-world-mappings-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 生产宿主的事实来源目录、授权和多映射重启 | Mira Maintainers 与宿主集成者接通实际观察、授权和存储后，验证独立游标、撤权与恢复 |
| Windows、Android 和 sanitizer 矩阵 | Mira Maintainers 在对应环境和配置按第 3 节补跑 |

<a id="history-recurring-occurrence-query"></a>

### 2026-12-08 查询重复触发历史及验证完成证据

以 `537d229` 加本增量验证 M30-37。目标库测试覆盖手动登记、未提交准备、跨版本分页和查询授权。
参考宿主派发重复任务，执行模拟输入并重新观察。重开目标库后，从历史页找到原触发并查询 Runtime
保存的验证完成证据。已准入且未完成的任务、已过期的操作身份和擦除后的触发查询均为空。
见 [DEC-250](../decisions/DEC-250-read-recurring-occurrence-history.md)。

```bash
cmake --build build/debug -j 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug --output-on-failure --repeat until-fail:5 \
  -R '^mira_m30_(goal_occurrence_store_test|coordinated_goal_dispatch_test|goal_fulfillment_test|coordinated_goal_kill_matrix)$'
clang-tidy -p build/debug --warnings-as-errors='*' src/storage/sqlite_goal_occurrence.cpp \
  src/storage/sqlite_goal_dispatch.cpp tests/m30/m30_goal_occurrence_store_test.cpp \
  tests/m30/m30_coordinated_goal_dispatch_test.cpp
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **232/232**。四项定向用例各连续通过 **5/5**，包括协调层进程强制终止矩阵。
改动编译单元通过严格 clang-tidy。格式、文档、SBOM、平台边界、架构和差异检查均通过。
日志位于 `/tmp/mira-m30-occurrence-history-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 生产宿主查询及实际任务 | Mira Maintainers 与宿主集成者接通可信部署事件库和查询授权后，复验实际调度和跨进程查询 |
| Windows、Android 与 sanitizer 矩阵 | Mira Maintainers 在对应环境按第 3 节补跑 |

<a id="history-interrupted-recurring-occurrence"></a>

### 2026-12-08 评估已中断的重复触发任务

以 `dd1d0b4` 加本增量验证 M30-37。Linux 进程终止矩阵新增 `recurring-uncertain-action`。
旧进程登记重复触发，持久化任务检查点和结果不明的动作，再关闭该触发的自动启动恢复扫描。
进程被强制终止后，新宿主从触发历史定位原准入，恢复同一个待核验动作并获得原任务会话的
新截图。再次评估返回不同的观察和相同的历史序号。测试核对派发回执与下次触发时间，并验证
模拟环境的输入执行次数为零。错误操作 ID、撤权、请求取消和计划取消均有覆盖。
见 [DEC-251](../decisions/DEC-251-evaluate-interrupted-recurring-occurrences.md)。

```bash
cmake --build build/debug -j 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug --output-on-failure --repeat until-fail:5 \
  -R '^mira_m30_(goal_occurrence_store_test|coordinated_goal_dispatch_test|coordinated_goal_kill_matrix)$'
clang-tidy -p build/debug --warnings-as-errors='*' src/storage/coordinated_goal_recovery.cpp \
  tests/m30/m30_coordinated_goal_crash_probe.cpp
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **232/232**。三项定向回归各连续通过 **5/5**。严格 clang-tidy、
格式、文档、SBOM、平台边界、架构和差异检查均通过。日志位于 `/tmp/mira-dec251-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 生产宿主、真实模型及设备 | Mira Maintainers 与宿主集成者接通实际事件库、检查点库和原任务环境后，复验中断恢复 |
| Windows、Android 与 sanitizer 矩阵 | Mira Maintainers 在对应环境按第 3 节补跑 |

<a id="history-recurring-occurrence-verification"></a>

### 2026-12-08 持久核验已中断的重复触发任务

以 `278c01c` 加本增量验证 M30-37。`recurring-uncertain-action` 首次强制终止发生在原任务记录
未决动作后。第二个进程从历史页定位同一派发，覆盖回调未确认、任务流推进，以及观察已写入时
授权被撤回的情形。授权恢复后，通过新观察完成核验。第二次强制终止发生在核验结果持久化后。
第三个进程重放原任务流，核对已接受的事件序号，确认相同核验请求跳过回调并返回原见证。
测试还检查触发的派发回执、下次触发时间及模拟输入执行次数。
见 [DEC-252](../decisions/DEC-252-record-recurring-occurrence-verification.md)。

```bash
cmake --build build/debug -j 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug --output-on-failure --repeat until-fail:5 \
  -R '^mira_m30_(goal_occurrence_store_test|coordinated_goal_dispatch_test|coordinated_goal_kill_matrix)$'
clang-tidy -p build/debug --warnings-as-errors='*' src/storage/coordinated_goal_recovery.cpp \
  tests/m30/m30_coordinated_goal_crash_probe.cpp
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **232/232**。三项定向回归各连续通过 **5/5**。严格 clang-tidy、
格式、文档、SBOM、平台边界、架构和差异检查均通过。日志位于 `/tmp/mira-dec252-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 生产宿主、真实模型及设备 | Mira Maintainers 与宿主集成者接通原任务环境、可信事件库及实际核验器后复验 |
| Windows、Android 与 sanitizer 矩阵 | Mira Maintainers 在对应环境按第 3 节补跑 |

<a id="history-recurring-occurrence-continuation"></a>

### 2026-12-08 续跑已核验的重复触发任务

以 `95a8b3c` 加本增量验证 M30-37。`recurring-uncertain-action` 在首次退出后拒绝从未核验的
任务续跑，在第二次强制终止后重放原核验回执。第三个进程以同一个触发准入新任务，核对恢复的
约束后通过 `AgentLoop` 重新观察、执行一次模拟输入并完成核验。测试从新派发键读取验证完成证据，
并检查旧派发键失效且 `next_at` 保持原值。目标库测试覆盖 1.8 到 1.9 迁移、来源回执重开后读取、
原登记时间和已替换绑定拒绝再次写入。
见 [DEC-253](../decisions/DEC-253-continue-verified-recurring-occurrences.md)。

```bash
cmake --build build/debug -j 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug --output-on-failure --repeat until-fail:5 \
  -R '^mira_m30_(goal_occurrence_store_test|goal_store_test|goal_commitment_consumer_test|coordinated_goal_dispatch_test|coordinated_goal_kill_matrix)$'
clang-tidy -p build/debug --warnings-as-errors='*' src/storage/coordinated_goal_recovery.cpp \
  src/storage/sqlite_goal_occurrence.cpp src/storage/sqlite_goal_store.cpp \
  tests/m30/m30_coordinated_goal_crash_probe.cpp tests/m30/m30_goal_occurrence_store_test.cpp \
  tests/m30/m30_goal_commitment_consumer_test.cpp
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **232/232**。五项定向回归各连续通过 **5/5**。严格 clang-tidy、格式、
文档、SBOM、平台边界、架构和差异检查均通过。日志位于 `/tmp/mira-dec253-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 生产宿主、真实模型及设备 | Mira Maintainers 与宿主集成者接通原任务事件、实时授权与执行适配器后复验 |
| Windows、Android 与 sanitizer 矩阵 | Mira Maintainers 在对应环境按第 3 节补跑 |

<a id="history-recurring-occurrence-continuation-redelivery"></a>

### 2026-12-08 跨进程重新交付尚未启动的重复任务续跑

以 `beb6572` 加本增量验证 M30-37。`recurring-uncertain-action` 首次强制终止后恢复原任务，
持久核验并准入续跑。第二次强制终止发生在续跑派发切换后、写入执行事件前。第三个进程在
人工接管解除后自动重新准入。从原核验引用恢复约束，启动 `AgentLoop`，执行一次模拟输入，
从新派发键读取完成证据。原登记时间与 `next_at` 保持原值。目标库用例覆盖 1.9 到 1.10
迁移、保留原核验来源及有执行历史时关闭启动恢复。
见 [DEC-254](../decisions/DEC-254-redeliver-unstarted-occurrence-continuations.md)。

```bash
cmake --build build/debug -j 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug --output-on-failure --repeat until-fail:5 \
  -R '^mira_m30_(goal_occurrence_store_test|coordinated_goal_dispatch_test|coordinated_goal_kill_matrix)$'
printf '%s\n' src/storage/coordinated_goal_dispatch.cpp src/storage/coordinated_goal_recovery.cpp \
  src/storage/sqlite_goal_occurrence.cpp src/storage/sqlite_goal_store.cpp \
  tests/m30/m30_coordinated_goal_crash_probe.cpp tests/m30/m30_goal_occurrence_store_test.cpp \
  | xargs -P 6 -n 1 clang-tidy -p build/debug --warnings-as-errors='*'
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **232/232**。三项定向回归各连续通过 **5/5**。严格 clang-tidy、格式、
文档、SBOM、平台边界、架构和差异检查均通过。日志位于 `/tmp/mira-dec254-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 生产宿主、真实模型及设备 | Mira Maintainers 与宿主集成者接通原事件库、授权和启动回调后复验 |
| Windows、Android 与 sanitizer 矩阵 | Mira Maintainers 在对应环境按第 3 节补跑 |

<a id="history-recurring-occurrence-automatic-recovery"></a>

### 2026-12-08 轮询恢复已有执行历史的重复任务

以 `382fabc` 加本增量验证 M30-37。`recurring-automatic-recovery` 在原任务持久记录未决副作用
后强制终止宿主。恢复进程处于人工接管时不核验或执行。解除接管后，核验首次返回 `false`，
原派发保持有效。随后核验通过，派发器切换到继承原约束的新任务，启动 `AgentLoop` 并执行
一次模拟输入。完成证据从新派发键读到，触发退出恢复扫描，原登记时间与 `next_at` 保持原值。
目标库用例验证 1.10 到 1.11 迁移重新纳入已关闭且没有续跑来源的派发。
见 [DEC-255](../decisions/DEC-255-poll-started-recurring-occurrence-recovery.md)。

```bash
cmake --build --preset debug -j 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug --output-on-failure --repeat until-fail:5 \
  -R '^mira_m30_(goal_occurrence_store_test|coordinated_goal_dispatch_test|coordinated_goal_kill_matrix)$'
printf '%s\n' src/storage/coordinated_goal_dispatch.cpp src/storage/coordinated_goal_recovery.cpp \
  src/storage/sqlite_goal_store.cpp tests/m30/m30_coordinated_goal_crash_probe.cpp \
  tests/m30/m30_goal_occurrence_store_test.cpp \
  | xargs -P 5 -n 1 clang-tidy -p build/debug --warnings-as-errors='*'
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **232/232**。三项定向回归各连续通过 **5/5**。严格 clang-tidy、格式、
文档、SBOM、平台边界、架构和差异检查均通过。日志位于 `/tmp/mira-dec255-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 生产宿主、真实模型及设备 | Mira Maintainers 与宿主集成者接入持久事件库、设备核验与续跑回调后复验 |
| Windows、Android 与 sanitizer 矩阵 | Mira Maintainers 在对应环境按第 3 节补跑 |

<a id="history-recurring-occurrence-result-reconciliation"></a>

### 2026-12-08 重启后核验重复任务的完成回执

以 `e7f9162` 加本增量验证 M30-37。`recurring-after-result` 在任务结果持久化后强制退出首个
进程。新进程在人工接管期间按原派发定位结果，首次校验拒绝时查不到完成证据。接受结果后，
扫描写入完成证据并关闭该触发的恢复记录，`completed_occurrences` 增加一次。后续进程可读取
同一派发的证据，`next_at` 仍为原触发时间加一天。全程无需准入替代任务或产生模拟输入。
见 [DEC-257](../decisions/DEC-257-reconcile-recurring-occurrence-completion.md)。

```bash
cmake --build --preset debug -j 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug --output-on-failure --repeat until-fail:5 \
  -R '^mira_m30_(goal_fulfillment_test|goal_dispatch_poller_test|coordinated_goal_dispatch_test|coordinated_goal_kill_matrix|goal_occurrence_store_test)$'
printf '%s\n' src/storage/goal_dispatch_poller.cpp src/storage/coordinated_goal_dispatch.cpp \
  src/storage/sqlite_goal_dispatch.cpp src/storage/sqlite_goal_occurrence.cpp \
  tests/m30/m30_coordinated_goal_crash_probe.cpp \
  | xargs -P 5 -n 1 clang-tidy -p build/debug --warnings-as-errors='*'
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **232/232**。五项定向回归各连续通过 **5/5**。严格 clang-tidy、格式、文档、
SBOM、平台边界、架构和差异检查均通过。日志位于 `/tmp/mira-dec257-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 生产宿主、真实模型及设备 | Mira Maintainers 与宿主集成者接通生产结果事件和校验器后，复验执行、强制终止和完成对账 |
| Windows、Android 与 sanitizer 矩阵 | Mira Maintainers 在对应环境按第 3 节补跑 |

<a id="history-recurring-recovery-owner-discovery"></a>

### 2026-12-08 从待恢复重复触发发现派发归属

以 `06daea3` 加本增量验证 M30-37。关闭并重开目标库后，授权策略只开放重复触发恢复集合。
归属发现按页返回符合条件的两个归属，其中一位的两条触发共用一个归属。查询覆盖
仅已准备、已关闭、计划已修订、计划已取消和权限被拒的记录。返回的归属可直接读取待恢复
触发。一次性目标和计划派发现有发现路径通过回归验证。
见 [DEC-258](../decisions/DEC-258-discover-recurring-recovery-owners.md)。

```bash
cmake --build --preset debug -j 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug --output-on-failure --repeat until-fail:5 \
  -R '^mira_m30_(goal_fulfillment_test|goal_occurrence_store_test|coordinated_goal_kill_matrix)$'
clang-tidy -p build/debug --warnings-as-errors='*' \
  src/storage/sqlite_goal_dispatch.cpp tests/m30/m30_goal_occurrence_store_test.cpp
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **232/232**。三项定向回归各连续通过 **5/5**。严格 clang-tidy、格式、
文档、SBOM、平台边界、架构和差异检查均通过。日志位于 `/tmp/mira-dec258-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 生产宿主启动发现与派发、真实模型及设备联验 | Mira Maintainers 与宿主集成者接入发现接口和生产授权、结果校验器后复验 |
| Windows、Android 与 sanitizer 矩阵 | Mira Maintainers 在对应环境按第 3 节补跑 |

<a id="history-recurring-recovery-only"></a>

### 2026-12-08 只扫描已有重复触发的恢复队列

以 `ee32029` 加本增量验证 M30-37。组合宿主重开目标库后找到待恢复归属，在省略启动回调的
配置下凭已有完成证据关闭恢复记录。授权策略拒绝三类常规扫描，测试确认派发器未尝试这些扫描，
未新增模拟器输入，待恢复归属退出发现结果。强制退出矩阵覆盖从原任务持久结果补写完成证据，
以及在人工接管解除后核验并续跑已有执行历史、重新交付尚未启动的续跑。恢复保持原登记时间和
计划的 `next_at`。见 [DEC-259](../decisions/DEC-259-run-recurring-recovery-without-due-dispatch.md)。

```bash
cmake --build --preset debug -j 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug --output-on-failure --repeat until-fail:5 \
  -R '^mira_m30_(goal_occurrence_store_test|goal_dispatch_poller_test|coordinated_goal_dispatch_test|coordinated_goal_kill_matrix|settled_memory_recovery_poller_test)$'
printf '%s\n' src/storage/coordinated_goal_dispatch.cpp src/host/durable_memory_recovery_host.cpp \
  tests/m30/m30_coordinated_goal_crash_probe.cpp tests/m30/m30_settled_memory_recovery_poller_test.cpp \
  | xargs -P 4 -n 1 clang-tidy -p build/debug --warnings-as-errors='*'
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **232/232**。五项定向回归各连续通过 **5/5**，改动编译单元的严格
clang-tidy 与格式、文档、SBOM、平台边界、架构及差异检查均通过。日志位于 `/tmp/mira-dec259-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 生产宿主、真实模型及设备 | Mira Maintainers 与宿主集成者接通启动发现、生产授权、执行回调和结果校验器后，复验强制退出后的对账及续跑 |
| Windows、Android 与 sanitizer 矩阵 | Mira Maintainers 在对应环境按第 3 节补跑 |

<a id="history-recurring-recovery-only-owner-discovery"></a>

### 2026-12-08 筛选有待恢复重复触发的归属

以 `6af7257` 加本增量验证 M30-37。重开授权目标库后，默认查询仍列出未来计划、一次性目标
和等待完成证据的归属。恢复专用查询按每页一条返回两个归属，同一归属的两条触发共用一条
结果。仅有准备回执、已关闭、计划已修订或取消、恢复权限被拒的触发均不计入恢复发现。
组合宿主使用同一查询发现并对账已完成的任务，随后查询为空。测试记录的常规扫描授权检查数
为零。见 [DEC-260](../decisions/DEC-260-discover-only-recurring-recovery-owners.md)。

```bash
cmake --build --preset debug -j 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug --output-on-failure --repeat until-fail:5 \
  -R '^mira_m30_(goal_occurrence_store_test|goal_fulfillment_test|coordinated_goal_kill_matrix|settled_memory_recovery_poller_test)$'
printf '%s\n' src/storage/sqlite_goal_dispatch.cpp tests/m30/m30_goal_occurrence_store_test.cpp \
  tests/m30/m30_settled_memory_recovery_poller_test.cpp \
  | xargs -P 3 -n 1 clang-tidy -p build/debug --warnings-as-errors='*'
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **232/232**，四项定向回归各连续通过 **5/5**。改动编译单元的严格
clang-tidy 与格式、文档、SBOM、平台边界、架构及差异检查均通过。日志位于 `/tmp/mira-dec260-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 生产宿主、真实模型及设备 | Mira Maintainers 与宿主集成者接通生产启动发现、授权和派发回调后，验证部分归属待恢复时的轮询启动及完成对账 |
| Windows、Android 与 sanitizer 矩阵 | Mira Maintainers 在对应环境按第 3 节补跑 |

<a id="history-local-calendar-commitments"></a>

### 2026-12-08 从普通终答入库本地日历计划

以 `3cfe2a2` 加本增量验证 M30-38。普通 `ConversationLoop` 产生持久终答，周期发现器发现原会话，
用脚本 Provider 提议每周本地计划。第一次提议包含重复星期并被拒绝，后续扫描成功保存同一终答。
库重开后核对快照和首次触发，登记该触发后验证偏移转换令下周的 UTC 触发提前一小时。事件库重开
后复用原游标，模型调用次数保持不变。依据
[DEC-245](../decisions/DEC-245-interpret-local-calendar-commitments.md)。

```bash
cmake --build build/debug -j 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug --output-on-failure --repeat until-fail:5 \
  -R '^mira_m30_(goal_commitment_model_test|goal_commitment_consumer_test|goal_commitment_kill_matrix|recurring_commitment_test|goal_store_test)$'
clang-tidy -p build/debug --warnings-as-errors='*' \
  src/storage/goal_commitment_model.cpp tests/m30/m30_goal_commitment_model_test.cpp
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **232/232**，五项定向测试各连续通过 **5/5**。变更编译单元通过严格
clang-tidy。格式、文档、SBOM、平台边界、架构和差异检查通过。日志位于
`/tmp/mira-m30-calendar-model-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 生产 Provider、真实日历语料与宿主时区规则供给 | Mira Maintainers 与宿主集成者在接入生产规则供给后验证每日、跨周、歧义、时区覆盖不足和重启消费 |
| Windows、Android 和 sanitizer 矩阵 | Mira Maintainers 在对应环境按第 3 节补跑 |

<a id="history-conversation-commitment-receipt"></a>

### 2026-12-07 对话承诺写入后的游标恢复

以 `82ce6aa` 加本增量验证 M30-38，依据
[DEC-244](../decisions/DEC-244-commit-conversation-goals-with-receipts.md)。目标库从 schema 1.7
升级到 1.8 后，测试注入回执写入失败，确认一次性承诺与重复计划一起回滚。事件游标写入失败后重开，
空分类与混合分类均复用已有回执。混合分类重放仍检查原任务授权，获准后返回幂等创建回执。
独立进程探针在两类目标已入库、游标未写入时强制终止持有数据库的进程。恢复进程擦除这两类
目标，随后在没有重新分类的情况下消费原终答，并分类同一会话的下一条终答。再次重开时进度
已保存。

```bash
cmake --build build/debug -j 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug --output-on-failure --repeat until-fail:5 \
  -R '^mira_m30_(goal_store_test|goal_occurrence_store_test|goal_commitment_consumer_test|goal_commitment_kill_matrix|goal_commitment_model_test|recurring_commitment_test)$'
clang-tidy -p build/debug --warnings-as-errors='*' \
  src/storage/goal_commitment_recording.cpp src/storage/sqlite_goal_store.cpp \
  src/storage/sqlite_goal_commitment.cpp tests/m30/m30_goal_commitment_consumer_test.cpp \
  tests/m30/m30_goal_store_test.cpp
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **232/232**，六项定向测试各连续通过 **5/5**。五个变更编译单元通过严格
clang-tidy。格式、文档、SBOM、平台边界、架构和差异检查均通过。日志位于
`/tmp/mira-m30-commitment-receipt-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 生产模型、真实语料与六类默认接线 | Mira Maintainers 与宿主集成者在具备授权模型配置、真实语料和生产宿主入口后，按 M30-38 联验普通交互和跨重启消费 |
| Windows、Android、sanitizer 矩阵及远端 CI | Mira Maintainers 在对应环境按第 3 节补跑 |

<a id="history-model-conversation-commitments"></a>

### 2026-12-07 用专用模型分类对话承诺

以 `30104c6` 加本增量验证 M30-38。脚本 Provider 走 ModelGateway 和持久结算消费者，将一条
终答入库为两个一次性承诺和一个固定间隔计划。回归核对原文顺序、UTC 日期、自原记录时间起算
的期限和共同的来源事件。普通终答的空分类推进游标。原任务授权缺失时 Provider 未启动，非法
时间、捏造摘录和未知字段返回错误，取消中止分类。非法时间所在页重试后成功。验证请求只携带
终答和原记录时间，禁用工具和远端留存选项。
依据 [DEC-243](../decisions/DEC-243-interpret-conversation-commitments-with-model.md)。

```bash
cmake --build build/debug -j 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug --output-on-failure --repeat until-fail:5 \
  -R '^mira_m30_(goal_commitment_model_test|goal_commitment_consumer_test|goal_commitment_kill_matrix|recurring_commitment_test|preference_model_test)$'
clang-tidy -p build/debug --warnings-as-errors='*' \
  src/storage/goal_commitment_model.cpp tests/m30/m30_goal_commitment_model_test.cpp
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **232/232**，五项定向测试各连续通过 **5/5**。新增编译单元通过严格
clang-tidy，格式、文档、SBOM、平台边界和架构检查均通过。日志位于
`/tmp/mira-m30-commitment-model-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 生产模型的语料质量、真实 Provider 与六类默认接线 | Mira Maintainers 与宿主集成者提供授权的模型配置、真实语料和宿主入口后，按 M30-38 验收日志与跨重启消费 |
| 重新分类输出变化或游标提交前的目标状态变化 | 已补跑回执复用、擦除及后续结算，见[游标提交前的恢复](#history-conversation-commitment-receipt)。升级前没有回执的记录继续遵循既有创建冲突规则 |
| Windows、Android、sanitizer 矩阵及远端 CI | Mira Maintainers 在对应环境按第 3 节补跑 |

<a id="history-conversation-commitment-discovery"></a>

### 2026-12-07 跨进程发现会话并恢复承诺入库

以 `9ac1ccf` 加本增量验证 M30-38。写入进程在两个 Runtime 的两个会话产生三条真实
`ConversationSettled`，确认事件持久化后被强制终止。恢复进程按类型分页发现两个会话，
同时验证去重和 Runtime 过滤。一个会话暂缺授权时，另一个会话成功写入承诺。授权恢复后，
剩余终答全部处理。第三个进程重建索引，读取两条目标并验证分类器未再次执行。
依据 [DEC-242](../decisions/DEC-242-discover-conversation-commitment-sources.md)。

```bash
cmake --build build/debug -j 10
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug --output-on-failure --repeat until-fail:5 \
  -R '^mira_(event_durability_test|file_event_time_test|m30_(event_slices_test|goal_commitment_consumer_test|goal_commitment_kill_matrix))$'
clang-tidy -p build/debug --warnings-as-errors='*' src/storage/event_store.cpp \
  src/storage/goal_commitment_recording.cpp tests/m30/m30_goal_commitment_consumer_test.cpp
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **231/231**，包含独立进程强制终止、恢复及再重开。五项定向测试各连续
通过 **5/5**。修改的编译单元通过严格 clang-tidy，格式、文档、SBOM、平台边界和架构检查均
通过。日志位于 `/tmp/mira-m30-commitment-discovery-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 生产分类器与六类默认接线 | Mira Maintainers 与宿主集成者接入真实模型、时间解释和生产授权后，按 M30-38 联验普通交互与重启消费 |
| 写入成功后、游标提交前发生目标状态变化 | Mira Maintainers 明确旧定义冲突的宿主处置后，补跑同会话后续结算和擦除屏障 |
| Windows、Android、sanitizer 矩阵及远端 CI | Mira Maintainers 在对应环境按第 3 节补跑 |

<a id="history-conversation-commitment-consumption"></a>

### 2026-12-07 周期消费已结算的对话承诺

以 `c60386c` 加本增量验证 M30-38。脚本模型通过 `ConversationLoop` 在同一会话产生多个任务的
结算。普通终答的空分类推进水位，截断正文跳过。会话或原任务授权拒绝时，分类器收不到
受阻正文。恢复授权后从同一完整终答写入一次性承诺和重复计划。注入游标提交失败后重开
事件库和 SQLite 目标库，两类写入均返回幂等回执。成功提交游标后擦除目标并重开，两类承诺
均未再次提交。另一个用例以 Kairo 计时器接收入库回执并从宿主侧关闭推进器。
依据 [DEC-241](../decisions/DEC-241-consume-conversation-commitments-from-settlements.md)。

```bash
cmake --build build/debug -j 6
ctest --test-dir build/debug --output-on-failure --repeat until-fail:5 \
  -R '^mira_m30_(goal_commitment_consumer|recurring_commitment|goal_store|goal_dispatch_poller)_test$'
ctest --test-dir build/debug -j 8 --output-on-failure
clang-tidy -p build/debug --warnings-as-errors='*' \
  src/storage/goal_commitment_recording.cpp tests/m30/m30_goal_commitment_consumer_test.cpp
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **230/230**。四项定向测试各连续通过 **5/5**。修改的编译单元通过严格
clang-tidy，格式、文档、SBOM、平台边界和架构检查通过。日志位于
`/tmp/mira-m30-commitment-consumer-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 生产分类器、旧会话来源发现及六类默认接线 | Mira Maintainers 与宿主集成者接上真实模型、时间解释和已授权会话发现后，使用普通交互和独立进程重启验收 |
| 未提交游标前目标状态变化的处置 | Mira Maintainers 在明确旧定义冲突的宿主处置后，覆盖擦除屏障和后续结算可继续消费 |
| Windows、Android、sanitizer 矩阵及远端 CI | Mira Maintainers 在具备对应构建环境后按第 3 节矩阵验证 |

<a id="history-world-fact-session-discovery"></a>

### 2026-12-07 从持久目录发现旧会话的世界事实

以 `47f64d2` 加本增量验证 M30-38。写入进程在两个 Runtime 的两个会话发布三条已核验事实，
随后被强制终止。验证进程从目录分页发现会话，先在一个来源授权暂缺时消费另一来源，授权恢复
后继续入库其余事实。重开推进器复用持久进度，写入租约累计只发放三次。集成宿主同时验证发现
模式与结算 Record、技能提示共同运行，以及最后一路配置失效时的启动回收。
依据 [DEC-240](../decisions/DEC-240-discover-world-fact-source-sessions.md)。

```bash
cmake --build build/debug -j 6
ctest --test-dir build/debug --output-on-failure --repeat until-fail:5 \
  -R '^mira_(verified_fact_test|m30_(world_fact_test|world_memory_kill_matrix|settled_memory_recovery_poller_test))$'
ctest --test-dir build/debug -j 8 --output-on-failure
printf '%s\n' src/runtime/verified_fact.cpp src/context/world_fact_recovery_poller.cpp \
  src/workflow/memory_recovery_host.cpp tests/contract/verified_fact_test.cpp \
  tests/m30/{m30_settled_memory_recovery_poller_test,m30_world_memory_crash_probe}.cpp \
  | xargs -P 3 -n 1 clang-tidy -p build/debug --warnings-as-errors='*'
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **229/229**。四项定向测试各连续通过 **5/5**，修改的编译单元通过严格
clang-tidy。格式、文档、SBOM、平台边界和架构检查通过。日志位于
`/tmp/mira-m30-world-directory-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 生产宿主的跨会话来源授权和六类自动消费 | Mira Maintainers 与宿主集成者接通生产事件、授权及记忆写入后，按 M30-38 验收普通交互和跨重启消费 |
| Windows、Android、sanitizer 矩阵及远端 CI | Mira Maintainers 在具备对应构建环境后按第 3 节矩阵验证 |

<a id="history-periodic-world-fact-consumption"></a>

### 2026-12-07 周期消费会话世界事实

以 `eb69a8c` 加本增量验证 M30-38。参考宿主先启动推进器，再从模拟器观察发布验证事实。
Kairo 周期重新取得会话授权后自动入库，宿主读取世界观察及原事件引用。重开事件库后再次
启动推进器，验证持久游标和无重复写入。Human Takeover 期间回报会话拒绝。
生命周期测试覆盖启动拒绝、扫描超时、外部关闭时的协作取消和观察回调异常。
见 [DEC-227](../decisions/DEC-227-periodic-world-fact-consumption.md)。

Ubuntu 24.04 x86-64、GCC 13.3。Linux Debug 全量通过 **226/226**。参考宿主、世界事实
测试和任务级外部终止矩阵各连续通过 **10/10**。格式、文档、SBOM、平台边界和架构检查通过。

```bash
cmake --build build/debug --parallel 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -j 3 --output-on-failure --repeat until-fail:10 \
  -R '^mira_(m30_world_fact_test|m30_world_memory_kill_matrix|verified_fact_host_consumer_test)$'
cmake --build build/debug --target format-check docs-check sbom-check platform-boundary-check architecture-check
```

生产宿主的绑定供应和六类统一派发由 Mira Maintainers 与宿主集成者在接入后按第 3 节补跑。

<a id="history-host-memory-recovery-composition"></a>

### 2026-12-07 三条持久记忆恢复路径的宿主联验

以 `beeaf9f` 加本增量验证 M30-38。参考宿主使用同一 Executor、事件库和 SQLite 记忆库，
提交普通任务、执行已发布技能并发布验证事实。世界读取授权被拒绝期间，结算 Record 和
技能提示仍可入库，恢复授权后再查询到带原事件引用的世界事实。测试还覆盖第三条路径
启动失败后的回收和宿主反复关闭。见 [DEC-228](../decisions/DEC-228-host-memory-recovery-composition.md)。

Ubuntu 24.04 x86-64、GCC 13.3。Linux Debug 全量通过 **226/226**，集成测试连续通过
**10/10**。格式、文档、SBOM、平台边界和架构检查通过。

```bash
cmake --build build/debug --parallel 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug --output-on-failure --repeat until-fail:10 \
  -R '^mira_m30_settled_memory_recovery_poller_test$'
cmake --build build/debug --target format-check docs-check sbom-check platform-boundary-check architecture-check
```

生产宿主的绑定供应与其余记忆类型的统一分派由 Mira Maintainers 和宿主集成者在接入后按第 3 节补跑。

<a id="history-durable-skill-hint-source"></a>

### 2026-12-04 技能调用证据与提示续写

以 `0fefc91` 加本增量验证 M30-38，依据
[DEC-222](../decisions/DEC-222-durable-skill-hint-source.md)。新 WorkflowRuntime 重开文件
事件库和 SQLite 后，可以按原任务的技能成功来源补写提示。已写过的来源复用原 ID、变更
回执和成功结算证据。测试覆盖普通工作流、越域、撤权、旧发布、内容拒绝及擦除后重放。
另验证取消、仅缓冲存储的证据提交诊断，以及会话级发布事件在文件事件库中的持久化。

Ubuntu 24.04 x86-64、GCC 13.3。五项 Debug 专项各连续通过 **10/10**，ASan 专项
**2/2**，TSan 按仓库 CI 配置通过 **1/1**。最终 Linux Debug 全量通过 **226/226**，
clang-tidy、格式、文档、架构、平台边界及 SBOM 检查通过。

```bash
cmake -S . -B build/debug
cmake --build build/debug --parallel 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -j 4 --output-on-failure --repeat until-fail:10 \
  -R '^mira_(m30_(skill_hint_source_test|world_memory_kill_matrix|recording_batch_test)|m7_tool_runtime_skill_test|m11_publish_test)$'
cmake --build build/asan --target mira_m30_skill_hint_source_test mira_m7_tool_runtime_skill_test --parallel 3
ctest --test-dir build/asan -j 2 --output-on-failure -R '^mira_(m30_skill_hint_source|m7_tool_runtime_skill)_test$'
cmake --build build/tsan --target mira_m30_skill_hint_source_test --parallel 3
setarch x86_64 -R ctest --test-dir build/tsan --output-on-failure -R '^mira_m30_skill_hint_source_test$'
```

生产技能目录、提示自动提取、带游标的统一消费与真实进程强制终止，由 Mira Maintainers
与宿主集成者按 M30-38 和第 3 节补跑。

<a id="history-durable-skill-hint-pages"></a>

### 2026-12-04 技能提示跨载体任务分页与续跑

以 `c505b12` 加本增量验证 M30-38，依据
[DEC-223](../decisions/DEC-223-durable-skill-hint-source-pages.md)。测试以同一会话中的
多项技能调用作为来源。已写入的提示复用旧回执，已擦除提示保持缺失。当前授权拒绝先于
提示提供器，范围分别保有进度。提示提供器或游标写入失败时保留原页，重开文件事件库和
SQLite 后续跑，已写入的观察保持原版本与溯源。回归覆盖明确无候选、内容拒绝、结算水位
和换版处置，以及世界记忆对共享游标的兼容。

Ubuntu 24.04 x86-64、GCC 13.3。五项 Debug 专项各连续通过 **10/10**，ASan 专项 **3/3**，
TSan 按仓库 CI 配置通过 **1/1**，最终 Linux Debug 全量通过 **226/226**。
clang-tidy、格式、文档、架构、平台边界及 SBOM 检查通过。

```bash
cmake --build build/debug --parallel 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -j 4 --output-on-failure --repeat until-fail:10 \
  -R '^mira_(m30_(skill_hint_source_test|world_fact_test|world_memory_kill_matrix|recording_batch_test)|m7_tool_runtime_skill_test)$'
cmake --build build/asan --target mira_m30_skill_hint_source_test mira_m30_world_fact_test mira_m30_world_memory_crash_probe --parallel 3
ctest --test-dir build/asan -j 3 --output-on-failure -R '^mira_m30_(skill_hint_source_test|world_fact_test|world_memory_kill_matrix)$'
cmake --build build/tsan --target mira_m30_skill_hint_source_test --parallel 3
setarch x86_64 -R ctest --test-dir build/tsan --output-on-failure -R '^mira_m30_skill_hint_source_test$'
```

生产技能目录及提示提供器、跨会话待续发现、宿主持续调度与技能消费进程强制终止验收，
由 Mira Maintainers 与宿主集成者按 M30-38 和第 3 节补跑。

<a id="history-skill-hint-session-discovery"></a>

### 2026-12-04 技能记忆跨会话待续发现

以 `acf8320` 加本增量验证 M30-38，依据
[DEC-224](../decisions/DEC-224-durable-skill-hint-session-discovery.md)。重开原事件库与
SQLite 后按范围分页发现两个原 Runtime 的会话。测试覆盖独立会话授权、单项读取失败、
游标已完成的会话、仅有目录的部分提交和目录不可用时保留原技能结果。旧事件库由精确
原来源授权补登，重复登记复用同一目录行。新一轮扫描能发现该会话后续提交的新来源。

Ubuntu 24.04 x86-64、GCC 13.3。五项 Debug 专项各连续通过 **10/10**，ASan 专项 **2/2**，
TSan 按仓库 CI 配置通过 **1/1**，最终 Linux Debug 全量通过 **226/226**。
clang-tidy、格式、文档、架构、平台边界及 SBOM 检查通过。

```bash
cmake --build build/debug --parallel 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -j 4 --output-on-failure --repeat until-fail:10 \
  -R '^mira_(m30_(skill_hint_source_test|world_fact_test|world_memory_kill_matrix|recording_batch_test)|m7_tool_runtime_skill_test)$'
cmake --build build/asan --target mira_m30_skill_hint_source_test mira_m7_tool_runtime_skill_test --parallel 3
ctest --test-dir build/asan -j 2 --output-on-failure -R '^mira_(m30_skill_hint_source|m7_tool_runtime_skill)_test$'
cmake --build build/tsan --target mira_m30_skill_hint_source_test --parallel 3
setarch x86_64 -R ctest --test-dir build/tsan --output-on-failure -R '^mira_m30_skill_hint_source_test$'
```

生产周期派发、真实技能提示提供器、技能消费进程强制终止及六类自动触发仍由 Mira
Maintainers 与宿主集成者按第 3 节复跑。

<a id="history-periodic-skill-hint-recovery"></a>

### 2026-12-04 技能提示的宿主周期恢复

以 `f8b46a3` 加本增量验证 M30-38，依据
[DEC-225](../decisions/DEC-225-periodic-skill-hint-recovery.md)。参考宿主通过原
Executor 周期查询跨会话目录、刷新授权并推进各会话。首次缺少当前授权时保留来源，
获得授权后产生处理结果。单个会话失败或超时时，其余会话仍可推进。重开事件库和
推进器后，已提交会话直接复用持久游标。测试覆盖定时启动拒绝、回调重叠、关闭超时和
合作取消。结算记忆的原周期恢复与进程终止矩阵一并回归。

Ubuntu 24.04 x86-64、GCC 13.3。四项 Debug 专项各连续通过 **10/10**，ASan 专项 **3/3**，
TSan 按仓库 CI 配置通过 **2/2**。最终 Linux Debug 全量通过 **226/226**。clang-tidy、格式、
文档、架构、平台边界及 SBOM 检查通过。

```bash
cmake -S . -B build/debug
cmake --build build/debug --parallel 8
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -j 4 --output-on-failure --repeat until-fail:10 \
  -R '^mira_m30_(skill_hint_source_test|settled_memory_recovery_poller_test|settled_memory_kill_matrix|world_memory_kill_matrix)$'
cmake --build build/asan --target mira_m30_skill_hint_source_test mira_m30_settled_memory_recovery_poller_test mira_m30_settled_memory_crash_probe --parallel 4
ctest --test-dir build/asan -j 3 --output-on-failure \
  -R '^mira_m30_(skill_hint_source_test|settled_memory_recovery_poller_test|settled_memory_kill_matrix)$'
cmake --build build/tsan --target mira_m30_skill_hint_source_test mira_m30_settled_memory_recovery_poller_test --parallel 3
setarch x86_64 -R ctest --test-dir build/tsan -j 2 --output-on-failure \
  -R '^mira_m30_(skill_hint_source|settled_memory_recovery_poller)_test$'
```

2026-12-07：代码提交 `c10d407` 对应本增量。在 Ubuntu 24.04 x86-64 通过
`cmake --preset debug` 配置，执行上面的 Debug 构建和全量 CTest 命令，复核 **226/226** 通过。
格式、文档、SBOM、平台边界及架构检查通过。

生产宿主编排、真实提示生成及六类自动触发由 Mira Maintainers 与宿主集成者按第 3 节验收。

## 4. 历史验收记录

以下保留各增量当时的基线、测试命令、结果和未执行说明。记录中的待办与平台覆盖只对应
当时的被测范围。当前验收状态见第 1 至 3 节。

### 2026-11-10：首批实现开始

基线 `a2c33a2`，分支 `feat/memory-interaction-lifecycle`。本轮承接 M30-02/03/04/07/08：
三类内部 scope 映射、协调层显式绑定、投递成功边界的 Recall、结算后的 Record、
当前主体可查询的异步结果与错误。复用 M36 Executor worker、写入管线及 Layer 0，
不新增自动重试、授权来源或物理删除路径。承诺、完整记忆意图/审批/纠正/删除、
价值信号及同 scope 新世代接纳保持未完成。最终验收结果在实现结束后追加。

### 2026-11-10：召回原生角色化增量（DEC-108）

部署反馈：召回上下文的说话人仅靠文本前缀标注，模型无法在输入层面分辨身份。
按 DEC-108 交付：`ConversationEntry::Kind` 贯穿投影（segment entry/索引资产/
候选 turns），`ContextItem::wire_role`（仅 RetrievedMemory，只允许
User/Assistant）与 `context_items_from_candidate` 逐轮原生角色展开；事实召回
合并为单个 `[recalled memory v1|count=N]` 带框块；`conversation_log` 去除
`assistant said:` 前缀烘焙（`entry_line` 成为唯一前缀渲染器）；compress 提示
要求摘要归因 speaker。M30-04/M30-08 的范围随之更新。

验证（Independent-Verification-Agent 独立执行，主循环复核）：更新
m17/m3/m30_lifecycle/m36_context_admission/m36_memory_agent/
m36_memory_agent_model 六个测试文件并新增 per-run 原生角色展开、turns JSON
round-trip、索引 entries 校验、wire_role 准入 fail-closed、召回带框块去重等
测试点；`cmake --build build/debug -j 8` 退出 0；`ctest --output-on-failure
-j 8` 176/176 通过、0 失败；`tools/check_architecture.py` clean。剩余补跑
条件：真实长会话触顶 `max_input_items` 的逐轮回放、supervisor 组合路由、
真实模型质量评估，保持未验证并记录于此。

<a id="history-lifecycle"></a>

### 2026-11-10：首批生命周期增量验收

基线 `a2c33a2` 上的未提交工作树。交付 DEC-107、三类内部 scope 映射、可选
set_memory_service、stage/ack 输入帧、Recall/terminal Record 接线及主体过滤的
memory_status。所有作业复用 M36 worker/句柄/future；没有修改 third_party、
架构策略或 baseline，没有新增授权或写入旁路。

四组测试与范围：

| 测试 | 验证结果 |
| --- | --- |
| m30_scope_binding_test | 映射可复现、tenant/domain 分离、约束容量、旧 revision 拒绝、主体/Session/scope 不可改、退休不可复活、探针 false/异常保守封闭 |
| m30_lifecycle_test | 队列接纳前无 Recall，当前用户跨 Session 复用偏好、其他用户/租户/Session 不泄漏、重复输入不重派、真实 Gateway 请求及 selection digest、纠正与 Runtime 接管失效、删除后不再发放旧 future |
| m30_recording_test | 首次结算后才 Record，TaskFactVerified 经 consolidation 成为 Verified，模型 Preference 保持 Unverified 且待审批，RecoveryLesson 等级不足拒绝，重复结算不重写 |
| m30_lifecycle_faults_test | 拒绝/异常投递封闭候选、纠正取消迟到结果、旧作业未退出显式背压、最新约束传入语义工作、取消/超时/模型异常/close/Executor 拒绝均可消费且不回滚输入 |

环境：Linux 7.0.0-42-generic / x86_64，GCC 13.3.0，C++20 Debug、
WarningsAsErrors；SQLite 3.53.4、kairo pin `78c6f5575331`。离线 Provider、
FileEventStore 与 SQLite，无真实模型网络或设备输入。准确复验命令：

```bash
cmake --preset debug
cmake --build build/debug -j 4
ctest --test-dir build/debug --output-on-failure -j 4
# 176/176 通过，无 skip。

mira_m30_targets=(
  mira_m30_scope_binding_test mira_m30_lifecycle_test
  mira_m30_recording_test mira_m30_lifecycle_faults_test
  mira_m36_context_admission_test mira_m36_memory_agent_test
  mira_m36_memory_agent_lifecycle_test mira_m36_memory_agent_model_test
  mira_m29_arbitration_test mira_m29_ledger_atomicity_test mira_m29_delivery_test
  mira_m29_lifecycle_test mira_m29_loop_interruption_test
  mira_m29_clarification_recovery_test mira_m29_restart_replay_test
  mira_m29_recovery_verification_test mira_m29_recovery_faults_test
  mira_m29_recovery_lifecycle_test mira_m28_lifecycle_test
  mira_m3_assistant_speech_test mira_m4_recovery_test
  mira_memory_agent_host_consumer mira_interaction_recovery_host_consumer
)
# 此 regex 对应以上 23 个测试；旧宿主验证未启用该功能时行为保持。
mira_m30_regex='mira_m30_|mira_m36_|mira_m29_|mira_m28_lifecycle_test|mira_m3_assistant_speech_test|mira_m4_recovery_test|mira_memory_agent_host_consumer_test|mira_interaction_recovery_host_consumer_test'
cmake --preset asan -DMIRA_ENABLE_UBSAN=ON
cmake --build build/asan --target "${mira_m30_targets[@]}" -j 2
ctest --test-dir build/asan -R "$mira_m30_regex" --output-on-failure -j 2
# ASAN+UBSAN 23/23 通过。
cmake --preset tsan
cmake --build build/tsan --target "${mira_m30_targets[@]}" -j 2
setarch x86_64 -R ctest --test-dir build/tsan -R "$mira_m30_regex" --output-on-failure -j 2
# TSan 23/23 通过；与 CI 一样禁用 ASLR。

for mira_unit in src/context/{memory_agent,memory_agent_binding,memory_agent_jobs,memory_agent_model,memory_agent_seams}.cpp src/interaction/{interaction_memory,interaction_coordinator,interaction_delivery}.cpp; do
  clang-tidy -p build/debug "$mira_unit" --quiet || exit 1
done
# 8 个生产编译单元严格检查通过，无 warning/error。
cmake --build build/debug --target format-check docs-check sbom-check platform-boundary-check architecture-check
git diff --check
# 全部通过；架构 baseline 保持 16，无新增豁免。
```

首轮测试编译修正了 fixture 对字段名的误用（proposed、requested_intent 和 provenance
非 optional），没有改变生产契约。新增擦除断言在首次旧构建产物上失败（175/176），
修正回执再校验并重编后全绿。短 deadline 测试允许在取得回执时已显式失败，避免用
“必须仍在途”的调度假设冒充超时语义。最终复查还将新绑定与 input_pending 的发布
放入同一提交锁，并让 bind/stage 共用结构及容量校验；上述全量、Sanitizer 与
8 单元静态检查均已在这次调整后重跑通过。最终验证日志：
`/tmp/mira-m30-{full,targeted}-{build,test}.log`、
`/tmp/mira-m30-{asan,tsan}-{configure,build,test}.log`、
`/tmp/mira-m30-tidy-*.log`、`/tmp/mira-m30-quality.log`；首轮回归另存
`/tmp/mira-m30-initial-full-test.log`。

本轮只关闭 M30-02/04 的 Linux 离线机制验收；其余工作项和完整 M30 退出条件继续
未完成。固定排序公式、承诺实体与自动纠正/删除状态机没有实现或被本轮隐式批准。

| 未执行/待完成项 | 原因与声明边界 | 负责人及补跑条件 |
| --- | --- | --- |
| M30 当前增量的远端 CI、Windows/MSVC、Android/NDK | PR #124 的 CI 只能证明旧基线；本分支尚未推送 | Mira Maintainers；提交后运行仓库 CI 全矩阵并保存 head/run 链接 |
| 真实模型召回/提取质量与真机长期运行 | 本轮使用脚本 Provider；不宣称语义准确率、长期资源增长或稳定性保证 | Mira Maintainers；配置受控端点、设备与标注工作负载，记录版本、样本与指标 |
| 持久化的记忆意图/审批/纠正/删除、承诺及价值信号 | 尚未交付完整用户交互及存储形态，M30-01/03/05/06/07/08 保持未完成 | Mira Maintainers；按 DEC-070 冻结剩余细则，补充跨重启与联合幂等测试后验收 |
| 同 scope 删除后的新知识接纳 | M36 屏障仍保守封闭；本轮没有移除屏障或自动重放旧事件 | Mira Maintainers；按 M30-09 冻结新世代及来源水位，与 M31 协同验收后开放 |
| 与宿主恢复 P3/Working Context 的组合 | supplier 的其他 owner 仍由宿主显式合并；不会自动覆盖已有回调 | Mira Maintainers/宿主集成者；合并候选及各自 current 探针，按实际宿主链路补端到端验证 |

### 2026-11-10：长期偏好审批增量开始

已同步 master `23f1291`（PR #125，含 DEC-108 原生角色召回），在
`feat/memory-preference-approval` 推进 M30-03/05/07/08。交付目标为：模型只提出
User Preference 候选，宿主持当前 grant 预览并按摘要确认/拒绝，经原 consolidation
与 apply_pending 写入；持久 Artifact/事件、scope 擦除和重开幂等闭合。
完整 M30 继续 In Progress。

<a id="history-preference"></a>

### 2026-11-10：长期偏好协议验收

基线 `23f1291`，分支 `feat/memory-preference-approval` 的未提交工作树。
交付 DEC-109、强制待审批 policy 开关、User Preference 提案/预览/决定 API、
只可提案的模型工具，以及事件/Artifact 恢复与删除联动。没有修改 third_party、
没有新建线程/定时设施或第二套 IMemory 写入路径；到期测试用 kairo one-shot timer
并消费 future。DEC-108 的原生角色和带框事实召回继续保留。

验证对象：

| 测试 | 核心证据 |
| --- | --- |
| m30_preference_approval_test | 提案不写 MemoryRecord；当前用户按 digest 确认；纠正 HumanCorrection 仍先待审批；Supersede 版本链；重复不提升 Unverified；拒绝清理；禁止内容/注入过滤；模型无批准工具；事件不含正文 |
| m30_preference_security_test | user/tenant/identity_version/缺 grant/过期 grant/非精确 resource/Anonymous 拒绝；摘要不匹配拒绝；同 claim 两提案只允许当前版本；批准使旧请求快照失效；scope 外部失效和擦除阻止旧提案回写 |
| m30_preference_recovery_test | 提案、审批意图、完成回执三个窗口，写入前失败及写入后丢 ack 均重开 EventStore/SQLite/ArtifactStore 验证；弱 ack 封锁；重复确认只留一条记录；拒绝/擦除重建不可恢复正文 |
| m30_preference_lifecycle_test | 缺 deadline、取消、额度、到期（仅元数据）、关闭；取消发生在耐久 intent 后不写入，显式续办；Artifact commit 未知与中断后清理失败都封锁，最多一份未知 Artifact/封锁窗口 |

环境：Linux 7.0.0-42-generic / x86_64、GCC 13.3.0、C++20 Debug、
WarningsAsErrors；SQLite 3.53.4、kairo pin `78c6f5575331`。Provider 为离线 fixture，
没有真实模型端点、用户记忆数据或设备输入。可复验命令与最终结果：

```bash
cmake --preset debug
cmake --build build/debug -j 4
ctest --test-dir build/debug --output-on-failure -j 4
# 180/180，通过且无 skip。

mira_preference_targets=(
  mira_m30_scope_binding_test mira_m30_lifecycle_test
  mira_m30_recording_test mira_m30_lifecycle_faults_test
  mira_m30_preference_approval_test mira_m30_preference_security_test
  mira_m30_preference_recovery_test mira_m30_preference_lifecycle_test
  mira_m36_context_admission_test mira_m36_memory_agent_test
  mira_m36_memory_agent_lifecycle_test mira_m36_memory_agent_model_test
  mira_m29_arbitration_test mira_m29_ledger_atomicity_test mira_m29_delivery_test
  mira_m29_lifecycle_test mira_m29_loop_interruption_test
  mira_m29_clarification_recovery_test mira_m29_restart_replay_test
  mira_m29_recovery_verification_test mira_m29_recovery_faults_test
  mira_m29_recovery_lifecycle_test mira_m28_lifecycle_test
  mira_m3_assistant_speech_test mira_m4_recovery_test mira_m4_consolidation_test
  mira_m23_promotion_test mira_memory_agent_host_consumer mira_interaction_recovery_host_consumer
)
mira_preference_regex='mira_m30_|mira_m36_|mira_m29_|mira_m28_lifecycle_test|mira_m3_assistant_speech_test|mira_m4_(recovery|consolidation)_test|mira_m23_promotion_test|mira_memory_agent_host_consumer_test|mira_interaction_recovery_host_consumer_test'
cmake --preset asan -DMIRA_ENABLE_UBSAN=ON
cmake --build build/asan --target "${mira_preference_targets[@]}" -j 2
ctest --test-dir build/asan -R "$mira_preference_regex" --output-on-failure -j 2
# ASAN+UBSAN 29/29 通过，包含旧 consolidation/promotion 默认行为。
cmake --preset tsan
cmake --build build/tsan --target "${mira_preference_targets[@]}" -j 2
setarch x86_64 -R ctest --test-dir build/tsan -R "$mira_preference_regex" --output-on-failure -j 2
# TSan 29/29 通过，按 CI 方式禁用 ASLR。

for mira_unit in src/context/{memory_preference,memory_preference_storage,memory_preference_tool,memory_consolidation,memory_agent,memory_agent_seams}.cpp; do
  clang-tidy -p build/debug "$mira_unit" --quiet || exit 1
done
# 六个生产编译单元严格检查通过，无 warning/error。
cmake --build build/debug --target format-check docs-check sbom-check platform-boundary-check architecture-check
git diff --check
```

开发时修正了 JsonValue 的 const 对象访问/boolean API 名称与测试头引用；没有放宽
生产校验或测试断言。最后追加的审批前 TTL 重验已重新构建并全量通过。日志：
`/tmp/mira-m30-preference-{configure,core-build,targeted-build,targeted-test}.log`、
`/tmp/mira-m30-preference-full-{build,test}.log`、
`/tmp/mira-m30-preference-{asan,tsan}-{configure,build,test}.log`、
`/tmp/mira-m30-preference-tidy-*.log`、`/tmp/mira-m30-preference-quality.log`。

工作项仍按增量记录：M30-03 已有显式偏好持久路径，其他临时报表的统一收集不冒充
完成；M30-05 尚未交付完整自然语言意图/逐记录遗忘与前端 UI 集成，M30-01/06/09
的承诺、价值信号与删除后新世代仍未完成。没有改动已通过的 DEC-108 召回契约。

| 未执行/待完成 | 原因及负责人 | 补跑条件 |
| --- | --- | --- |
| Windows/Android 真实设备与模型运行 | CI 只覆盖 Windows 离线测试、Android 构建与交叉链接；Mira Maintainers/宿主集成者 | 在目标设备、固定模型与真实授权环境执行交互/取消/恢复矩阵，记录模型和设备版本 |
| 真实用户界面与模型选择偏好工具的语义质量 | Mirage UI/模型凭据不在本轮；宿主集成者/Mira Maintainers | 接入真实认证与确认 UI，验证“只授权保存”的文案、跨会话回执与操作取消，记录模型版本和标注场景 |
| OS 强杀/断电、长期容量与物理 GC | 本轮为关闭/重开及故障注入，未知注册 Artifact 的回收归 M31；Mira Maintainers | 目标平台故障矩阵、固定负载/时长与 Artifact/回执预算；不能将超时或到期当作已回收字节 |
| 完整记忆纠正/忘掉/承诺/新世代 | 首批仅覆盖 Preference 与 scope 屏障联动；Mira Maintainers | 后续 M30 增量冻结剩余契约，补精确范围、前端反馈、联合幂等与已删除来源不回灌测试 |

2026-11-10 CI 复核：原 master 的 GCC Release optional 警告与 Windows scope-budget
夹具清理已由 [PR #126](https://github.com/Linductor-alkaid/mira/pull/126) 修复。代码 head
`8585e49` 的两组 CI 合计 **24/24 job 通过**：Linux GCC/Clang Debug/Release、三套
sanitizer、Windows Debug/Release（各 180/180 离线测试）、Android 双架构构建与安装
消费交叉链接、quality 全部通过。具体 run、复现及历史分支核对见
[存储维护记录](maintenance-2026-11-memory-storage.md)。原“远端 CI/Windows/NDK 待补跑”
已由该证据补齐，真实设备/模型、强杀/断电及本里程碑其他工作项保持未完成。

<a id="history-systems"></a>

### 2026-11-20：六类契约与独立召回组

基线为 `a70f10a`，分支 `feat/m30-memory-systems`。按维护者决定冻结人格、事件记忆、
社交对象画像、世界模型记忆、目标记忆和技能记忆的来源、写入、索引、纠正与失效边界。
依据为 DEC-119 与六类记忆设计。M30-10 通过 MemoryAgentConfig 的宿主配置将现有类型
分组查询，独立消耗记录和文本额度，在同一次受管工作内去重并按组发布 P4 候选。
SQLite 继续使用现有格式，实体和专用索引由 M30-11～16 各自验收。

构建环境为 Linux x86_64、GCC 13.3.0、CMake 3.28.3。复现命令：

```bash
cmake --build build/release -j 10
ctest --test-dir build/release -j 6 --output-on-failure
cmake -S . -B build/asan -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 6 --target mira_m30_recall_groups_test \
  mira_m30_lifecycle_faults_test mira_m36_memory_agent_lifecycle_test
ctest --test-dir build/asan --output-on-failure \
  -R 'mira_(m30_(recall_groups|lifecycle_faults)|m36_memory_agent_lifecycle)_test'
clang-tidy -p build/release --warnings-as-errors='*' \
  src/context/memory_agent.cpp src/context/memory_agent_jobs.cpp
cmake --build build/release --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
```

Linux Release 全量 **196/196**，ASAN 定向 **3/3**。定向集成测试经
InteractionCoordinator 自动触发已授权工作的 Recall，以真实 SQLite 验证按类独立配额、
追加查询去重、跨租户及未配置类型排除、空结果、无效配置和快照失效。
宿主示例经 Gateway 使用分组召回。既有生命周期用例覆盖提交拒绝、异常、取消、超时、
关停与接管。格式、文档、SBOM、平台边界、架构检查及生产变更单元严格 clang-tidy 通过。

| 未执行/待完成 | 负责人及补跑条件 |
| --- | --- |
| 远端 CI、Windows、Android 和 Linux 其他 sanitizer | Mira Maintainers，分支提交后运行仓库完整矩阵，按对应 head 回填 |
| 真实模型召回质量和规模延迟 | Mira Maintainers 与宿主集成者，固定数据集、部署硬件、授权与模型配置后执行分类召回与配额矩阵 |
| 六类实体和专用索引 | Mira Maintainers，按 M30-11～16 实施并验证各自的读取、重启与失效路径 |

### 2026-11-20：人格目录与 Gateway 准入

在同一分支的 M30-10 基础上执行 M30-11。DEC-120 冻结宿主配置加载、按租户与 Agent
ID 解析、具体激活版本失效、完整请求预算及角色边界。宿主以现有授权和持久配置作为
事实源。Core 目录只保留有界的当前版本，不创建新任务、定时器或持久库。

模型请求的宿主指令前缀内加入 Internal System 人格项，原历史及工具选择保持原权限。
调用内的重试沿用已捕获人格，发送、预览和完成均复核版本与任务授权。失效完成结算用量
并丢弃正文、工具提议及续接。宿主示例展示生效配置从 v1 到 v2 后在正常请求中切换。
测试覆盖回滚不会复活旧快照、撤销、身份隔离、容量、预算和三种模型协议映射。

构建环境为 Linux x86_64、GCC 13.3.0、CMake 3.28.3。复现命令：

```bash
cmake -S . -B build/release
cmake --build build/release -j 10
ctest --test-dir build/release -j 6 --output-on-failure
cmake -S . -B build/asan -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 4 --target mira_m30_persona_test \
  mira_m36_context_admission_test mira_m3_conversation_system_prompt_test
ctest --test-dir build/asan --output-on-failure \
  -R 'mira_(m30_persona|m36_context_admission|m3_conversation_system_prompt)_test'
clang-tidy -p build/release --warnings-as-errors='*' \
  src/model/agent_persona.cpp src/model/model_gateway.cpp \
  examples/memory_agent_host_consumer.cpp
cmake --build build/release --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
```

Linux Release 全量 **197/197**，ASAN 定向 **3/3**。严格 clang-tidy、格式、文档、
SBOM、平台边界及架构门禁通过。首轮静态检查发现宿主示例的异常退出路径，已在示例
入口显式处理并复跑，异常仍按原 owner 顺序关闭 Executor。

| 未执行/待完成 | 负责人及补跑条件 |
| --- | --- |
| Mirage 持久配置与已认证任务映射接线 | Mirage Maintainers，在商定产品配置格式及授权来源后接线，验证配置保存、重启恢复与回滚 |
| Windows/Android、远端 CI、其他 sanitizer | Mira Maintainers，提交分支后运行 CI 矩阵，并以相应 head 回填 |
| 在线模型人格效果 | Mira Maintainers 与宿主集成者，使用实际模型与固定场景验证配置合成和更新效果 |

<a id="history-event-slices"></a>

### 2026-11-20：事件切片与 Record 取证水位

沿用 `feat/m30-memory-systems`。DEC-121 / M30-17 接通 M30-12 的证据源层。MemoryEventStore
按 Session、Session/Task、Session/type 构建有界位置索引，FileEventStore 从原日志校验
并重建。切片按会话序号分页，返回固定上界与已扫描水位，按墙钟过滤且跳过未知时间
的旧事件。每页的返回数、扫描位置和载荷字节独立设限。原日志格式与幂等追加语义延续。

MemoryAgent 的 Record 直接读取已绑定任务的证据，排除自己的审计记录。多页处理在
进程内的工作绑定上保留原上界，即使本轮有空页也推进扫描水位。旧适配器显式返回 UnsupportedCapability
时使用原有会话分页。读失败或后端水位不一致时作业失败，后续重试使用原水位。
擦除屏障继续阻止已删除 scope 在重开后重新绑定与写入。

构建环境为 Linux x86_64、GCC 13.3.0、CMake 3.28.3。复现命令：

```bash
cmake -S . -B build/release
cmake --build build/release -j 10
ctest --test-dir build/release -j 6 --output-on-failure
cmake -S . -B build/asan -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 4 --target mira_m30_event_slices_test \
  mira_file_event_time_test mira_m36_memory_agent_lifecycle_test
ctest --test-dir build/asan --output-on-failure \
  -R 'mira_(m30_event_slices|file_event_time|m36_memory_agent_lifecycle)_test'
clang-tidy -p build/release --warnings-as-errors='*' \
  src/storage/event_store.cpp src/context/memory_agent_jobs.cpp
cmake --build build/release --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
```

Linux Release 全量 **198/198**、最终重开场景定向 **2/2**，ASAN 定向 **3/3**。
严格 clang-tidy、格式、文档、SBOM、平台边界和架构门禁通过。
定向覆盖跨 Session/Task、类型与时间条件、固定上界、空页、字节额度、重开和损坏
拒绝。记录测试在每页一条的条件下穿过同会话的其他任务事件和自身审计事件，并验证
后续追加、旧适配器、有错误的切片后端以及擦除后重开日志并重启服务。

| 未执行/待完成 | 负责人及补跑条件 |
| --- | --- |
| 持久会话片段索引和派生物联合擦除 | Mira Maintainers，按 M30-12 和 MS-04 冻结派生物存储、时间索引与水位恢复后补测 |
| Windows/Android、远端 CI、其他 sanitizer | Mira Maintainers，分支提交后运行 CI，按被测 head 回填 |
| 规模、驻留、分段归档与真实崩溃 | Mira Maintainers，在 M31 分段及回收契约与目标资料集就绪后补测 |

<a id="history-conversation-index"></a>

### 2026-11-23：持久会话片段与联合擦除

在 `feat/m30-memory-systems` 上按 DEC-122 实施 M30-12。SqliteConversationIndex 复用
会话投影、窗口分段和 StoreChannel。宿主以授权 Session 及稳定租户 scope 从原日志
重建固定水位，读取前及提交时核对会话归属与擦除屏障。SQLite 事务同时替换片段、
全文索引及水位。按会话与精确 scope 过滤，保留来源事件和原生对话角色。

MemoryAgent 把会话片段纳入已提交的 scope 擦除。索引失败时本实例封闭召回和重建，
既有长期记忆清理仍执行。定向用例覆盖文件重开、全文/字面匹配、租户隔离、降级、超时、
同水位冲突、容量回滚、内容门禁、已擦除源禁止重建，以及索引侧容量故障后的擦除重放。

构建环境为 Linux x86_64、GCC 13.3.0、CMake 3.28.3。复现命令：

```bash
cmake -S . -B build/release
cmake --build build/release -j 10
ctest --test-dir build/release -j 6 --output-on-failure
cmake -S . -B build/asan -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 5 --target mira_m30_conversation_index_test \
  mira_m30_event_slices_test mira_m36_memory_agent_lifecycle_test
ctest --test-dir build/asan --output-on-failure \
  -R 'mira_(m30_(conversation_index|event_slices)|m36_memory_agent_lifecycle)_test'
clang-tidy -p build/release --warnings-as-errors='*' \
  src/storage/sqlite_conversation_index.cpp src/storage/sqlite_support.cpp \
  src/storage/sqlite_memory_store.cpp src/context/memory_agent.cpp \
  src/model/conversation_log.cpp src/support/content_markers.cpp
cmake --build build/release --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
```

Linux Release 全量 **199/199**，ASAN 定向 **3/3**。严格 clang-tidy、格式、文档、
SBOM、平台边界和架构门禁通过。架构检查的私有头引用已改为公开内容标记检查接口。
一次构建期间更新源码使 Release 留下旧索引实现，强制重编后擦除前置检查与全量复跑均通过。

| 未执行/待完成 | 负责人及补跑条件 |
| --- | --- |
| 真实 Mirage 宿主通过认证绑定挂载 | Mirage Maintainers，在产品采用本库版本后验证启动重放顺序、索引刷新与授权所有权 |
| Windows/Android、远端 CI、其他 sanitizer | Mira Maintainers，分支提交后运行完整矩阵，按被测 head 回填 |
| 其他上下文资产、规模与联合物理回收 | Mira Maintainers，续按 MS-04/MS-06、M31 的负载与回收契约验证 |

<a id="history-social-foundation"></a>

### 2026-11-23：社交身份与别名索引

基线 `b7a958d`，分支 `feat/m30-memory-systems`。按 DEC-123 验收 M30-18。
`SqliteSocialDirectory` 按租户和社交环境保存稳定对象 ID、版本与别名。测试验证同名结果
在候选截断后仍标为歧义，跨租户和环境的同 ID 互不影响，同版本重试幂等，较高版本
原子替换别名。对象和环境屏障在重开后仍拒绝旧写；容量不足的擦除会停用当前目录，
宿主增容重开并补做擦除后恢复服务。M30-13 的属性级证据、时态与关系断言继续开放。

构建环境为 Linux x86_64、GCC 13.3.0、CMake 3.28.3。复现命令：

```bash
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DMIRA_BUILD_TESTS=ON
cmake --build build/release -j 10
ctest --test-dir build/release -j 6 --output-on-failure
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 5 --target mira_m30_social_directory_test \
  mira_m30_conversation_index_test
ctest --test-dir build/asan --output-on-failure \
  -R 'mira_m30_(social_directory|conversation_index)_test'
clang-tidy -p build/release --warnings-as-errors='*' src/storage/sqlite_social_directory.cpp
cmake --build build/release --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Release 全量 **200/200**，ASAN 定向 **2/2**。生产编译单元 clang-tidy 和格式、
文档、SBOM、平台边界、架构门禁通过。

| 未执行/待完成 | 负责人及补跑条件 |
| --- | --- |
| Mirage 宿主认证绑定和接入 | Mirage Maintainers，采用目录 API 后验证授权、同名确认与启动时的擦除补做 |
| Windows/Android、远端 CI、其他 sanitizer | Mira Maintainers，提交并触发对应矩阵后按被测 head 回填 |
| 属性级证据、时态、关系断言及规模验证 | Mira Maintainers，M30-13 后续增量接入既有记忆提交管线后验收，并结合 M31 的容量和回收契约补测 |

### 2026-11-23：社交画像的字段断言与有效区间

在 `feat/m30-memory-systems` 上承接 M30-18，按 DEC-124 实施 M30-19。自述、用户确认和
推断分别保留来源和验证级别。对象、字段、来源与事件共同确定断言身份，重复提交保持
幂等，冲突正文或区间被拒绝。SQLite 迁移在同一事务中安装字段索引并更新 schema 版本。
宿主在授权对象范围内读取，可独立选择有效时点和记录时点。首轮回归发现通用文本去重
会合并异源断言，画像字段读取已保留这些断言。测试覆盖边界时点、停用和物理擦除、跨
租户与环境隔离、模型提案拒绝、文件重开，以及迁移失败回滚。

构建环境为 Linux x86_64、GCC 13.3.0、CMake 3.28.3。复现命令：

```bash
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DMIRA_BUILD_TESTS=ON
cmake --build build/release -j 9
ctest --test-dir build/release -j 6 --output-on-failure
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 4 --target mira_m30_social_profile_test \
  mira_m30_social_directory_test mira_m4_store_open_test
ctest --test-dir build/asan --output-on-failure \
  -R 'mira_(m30_(social_profile|social_directory)|m4_store_open)_test'
for unit in src/context/{social_profile,memory_contracts,memory_consolidation,memory_agent_binding}.cpp \
  src/storage/sqlite_memory_store.cpp src/workflow/workflow_learning.cpp; do
  clang-tidy -p build/release --warnings-as-errors='*' "$unit" || exit 1
done
cmake --build build/release --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Release 全量 **201/201**，ASAN 定向 **3/3**。严格 clang-tidy、格式、文档、
SBOM、平台边界和架构门禁通过。日志见 `/tmp/mira-m30-profile-{full-test,asan-test,tidy,quality}.log`。

| 未执行/待完成 | 负责人及补跑条件 |
| --- | --- |
| 画像关系、目录与知识的联合擦除恢复、实时撤权 | Mira Maintainers，M30-13 接通关系端点和持久清理序列后，验证部分失败、重开重试及撤权在途结果 |
| Mirage 产品调用链 | Mirage Maintainers，在产品层绑定授权、来源事件和目录版本后，补写读与删除端到端测试 |
| Windows/Android、远端 CI、其他 sanitizer 与规模 | Mira Maintainers，提交并触发对应矩阵后按被测 head 回填，按 M31 目标工作负载验证限额和回收 |

### 2026-11-23：社交关系断言与双端点擦除

在 `feat/m30-memory-systems` 上承接 M30-19，按 DEC-125 实施 M30-20。有向关系 scope
绑定同一社交环境内的两个对象，读取由谓词与双时态筛选。共用断言的内容门禁、来源标注、
不可变提交和版本读取。SQLite schema 1.5 原子安装关系及端点索引，保留 1.4 的画像记录。
对象 scope 擦除同时清理该对象的出入关系。注入删除失败并重开，验证待擦除端点封闭关系
查询、按 ID 读取与提交。补做成功后，精确范围内的画像与关系历史消失，其他租户和对象
对可读。持久屏障写入失败显式返回错误，由拥有目录屏障的宿主收拢。

构建环境为 Linux x86_64、GCC 13.3.0、CMake 3.28.3。复现命令：

```bash
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DMIRA_BUILD_TESTS=ON
cmake --build build/release -j 9
ctest --test-dir build/release -j 6 --output-on-failure
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 4 --target mira_m30_social_relationship_test \
  mira_m30_social_profile_test mira_m30_social_directory_test mira_m4_store_open_test
ctest --test-dir build/asan --output-on-failure \
  -R 'mira_(m30_social_(relationship|profile|directory)|m4_store_open)_test'
for unit in src/context/{social_profile,memory_contracts,memory_consolidation,memory_agent_binding}.cpp \
  src/storage/sqlite_memory_store.cpp src/workflow/workflow_learning.cpp; do
  clang-tidy -p build/release --warnings-as-errors='*' "$unit" || exit 1
done
cmake --build build/release --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

| 未执行/待完成 | 负责人及补跑条件 |
| --- | --- |
| 目录与知识库之间的擦除恢复、实时撤权 | Mira Maintainers，在 M30-13 接通持久擦除序列后，验证跨库中断及撤权时的在途结果 |
| Mirage 产品调用链 | Mirage Maintainers，完成双端点授权、目录版本复核和来源映射后补测 |
| Windows/Android、远端 CI、其他 sanitizer 与规模 | Mira Maintainers，提交后执行目标矩阵，按被测 head 回填；M31 负载就绪后验证容量和回收 |

Linux Release 全量 **202/202**，ASAN 定向 **4/4**。严格 clang-tidy、格式、文档、SBOM、
平台边界和架构门禁通过。日志见 `/tmp/mira-m30-rel-{full-test,asan-test,tidy,quality}.log`。

### 2026-11-23：社交目录与记忆库的擦除恢复

在 `feat/m30-memory-systems` 上承接 M30-20，按 DEC-126 实施 M30-21。目录 schema 1.1
在同一事务登记擦除意图并持久封闭目标；记忆库 schema 1.6 增加精确环境擦除索引。
启动通过持久库 ID 验证配对，恢复未结算擦除后才开放目录。对象擦除沿已有端点索引，
环境擦除覆盖目录中没有当前版本的画像与关系，保留其他环境和租户的内容。
故障注入覆盖记忆清理失败、最终回执失败和超时后已接纳的清理继续执行。升级测试保留
旧目录的别名和对象身份。错误配对和恢复失败均返回错误。本轮验证使用正常关闭与重开。

构建环境为 Linux x86_64、GCC 13.3.0、CMake 3.28.3。复现命令：

```bash
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DMIRA_BUILD_TESTS=ON
cmake --build build/release -j 9
ctest --test-dir build/release -j 6 --output-on-failure
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 4 --target mira_m30_social_erasure_recovery_test \
  mira_m30_social_relationship_test mira_m30_social_profile_test \
  mira_m30_social_directory_test mira_m4_store_open_test
ctest --test-dir build/asan --output-on-failure \
  -R 'mira_(m30_social_(erasure_recovery|relationship|profile|directory)|m4_store_open)_test'
for unit in src/context/{social_profile,memory_contracts}.cpp \
  src/storage/{sqlite_memory_store,sqlite_social_directory}.cpp; do
  clang-tidy -p build/release --warnings-as-errors='*' "$unit" || exit 1
done
cmake --build build/release --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

| 未执行/待完成 | 负责人及补跑条件 |
| --- | --- |
| Mirage 产品授权和实时撤权接线 | Mirage Maintainers，在产品接通稳定对象 ID、当前目录版本和在途访问收拢后补端到端测试 |
| 强杀、断电、备份恢复及大环境清理 | Mira Maintainers，目标故障环境与 M31 负载及回收契约就绪后验证 |
| Windows/Android、远端 CI、其他 sanitizer | Mira Maintainers，提交后执行目标矩阵并按被测 head 回填 |

Linux Release 全量 **203/203**，ASAN 定向 **5/5**。严格 clang-tidy、格式、文档、SBOM、
平台边界和架构门禁通过。日志见 `/tmp/mira-m30-cross-erase-{full-test,asan-test,tidy,quality}.log`。

<a id="history-world"></a>

### 2026-11-23：世界事实的结构化索引与新鲜度

基线 `20d1579`，分支 `feat/m30-memory-systems`。按 DEC-127 实施 M30-22。宿主将
已提交的观察转换为独立 `EnvironmentFact` 或 `ApplicationFact` 记录。SQLite schema
1.7 按精确 scope、实体与属性索引。查询可独立选择有效时点及记录时点。最新观察过期
时省略正文并要求重新观察，即使旧观察有效期更长。相同值的新观察保有自己的时态和证据。
验证覆盖延迟写入、重复与冲突提交、歧义、重开、租户/环境/应用隔离、模型写入拒绝和
作用域擦除。迁移测试覆盖新索引和 schema 标记的联合回滚。

构建环境为 Linux x86_64、GCC 13.3.0、CMake 3.28.3。复现命令：

```bash
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DMIRA_BUILD_TESTS=ON
cmake --build build/release -j 9
ctest --test-dir build/release -j 6 --output-on-failure
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 4 --target mira_m30_world_fact_test \
  mira_m30_social_erasure_recovery_test mira_m4_store_open_test
ctest --test-dir build/asan --output-on-failure \
  -R 'mira_(m30_(world_fact|social_erasure_recovery)|m4_store_open)_test'
for unit in src/context/{world_fact,memory_contracts,memory_agent_binding,memory_consolidation}.cpp \
  src/storage/sqlite_memory_store.cpp; do
  clang-tidy -p build/release --warnings-as-errors='*' "$unit" || exit 1
done
cmake --build build/release --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

| 未执行/待完成 | 负责人及补跑条件 |
| --- | --- |
| 运行时重新观察及 AppModel 版本联动 | Mira Maintainers，M30-14 接通真实观察入口后验证过期、应用更新和权限撤销时不会依旧事实推进动作 |
| 生产宿主、目标平台与规模验证 | Mira Maintainers 和宿主集成者，产品接通稳定环境/实体键后按被测 head 执行 Windows/Android、远端 CI 和 M31 负载验证 |

Linux Release 全量 **204/204**，ASAN 定向 **3/3**。严格 clang-tidy、格式、文档、SBOM、
平台边界和架构门禁通过。日志见 `/tmp/mira-m30-world-{full-test,asan-test,tidy,quality}.log`。

### 2026-11-23：导航重新观察与 AppModel 版本联动

在 `feat/m30-memory-systems` 上承接 M30-22，按 DEC-128 实施 M30-23。WorkflowRuntime
可安装导航世界事实绑定，以已安装模型摘要选择应用 scope。SQLite 时间证据须获现行读屏
佐证，否则 Runtime 用 Executor 调用 `IEnvironment::observe` 并依新观察规划；到达验证
也读取新观察。模型世代、授权、任务世代和截止在工具派发入口复核。AppModel 置信度回写
不会改变当前安装的 scope，旧世代的在途动作结果不会回写新模型。

在 SQLite 与 Simulator 组合中验证过期、当前读屏佐证、新模型隔离、识别缺失、取消、
观察期间人工接管、工作线程入口撤权和在途换版。未安装世界事实绑定的导航以既有
M12 测试复验。生产宿主的绑定和真机识别作为单独验证项保留。

构建环境为 Linux x86_64、GCC 13.3.0、CMake 3.28.3。复现命令：

```bash
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DMIRA_BUILD_TESTS=ON
cmake --build build/release -j 9
ctest --test-dir build/release -j 6 --output-on-failure
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 4 --target mira_m30_navigation_world_test \
  mira_m12_navigation_test mira_m30_world_fact_test mira_m9_control_test
ctest --test-dir build/asan --output-on-failure \
  -R 'mira_(m30_(world_fact|navigation_world)|m12_navigation|m9_control)_test'
for unit in src/context/world_fact.cpp src/workflow/workflow_runtime.cpp; do
  clang-tidy -p build/release --warnings-as-errors='*' "$unit" || exit 1
done
cmake --build build/release --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

| 未执行/待完成 | 负责人及补跑条件 |
| --- | --- |
| 产品授权及真机观察识别 | Mira Maintainers 与宿主集成者，在宿主接通授权探针及目标设备识别器后执行更新、撤权、重新观察与到达测试 |
| Windows/Android、远端 CI、其他 sanitizer | Mira Maintainers，提交后执行目标矩阵并按 head 回填 |

Linux Release 全量 **205/205**，ASAN 定向 **4/4**。严格 clang-tidy、格式、文档、SBOM、
平台边界和架构门禁通过。日志见 `/tmp/mira-m30-nav-{full-test,asan-final,tidy,quality}.log`。

<a id="history-goals"></a>

### 2026-11-23：一次性任务与承诺的持久状态

基线 `b49f6e1`，分支 `feat/m30-memory-systems`。按 DEC-129 完成 M30-24。独立
SQLite 目标库按租户、用户与稳定 ID 接纳任务及承诺，独立提供状态列表及到期页。待完成
额度和全库额度分别控制。结算携带事件证据并使用版本校验，擦除清理正文并持久保留 ID
屏障。测试覆盖无截止任务、同截止时间分页、精确归属、并发终态、过期、重开、旧 ID
拒绝和关闭后的请求。目标库复用 Executor StoreChannel。

构建环境为 Linux x86_64、GCC 13.3.0、CMake 3.28.3。复现命令：

```bash
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DMIRA_BUILD_TESTS=ON
cmake --build build/release -j 9
ctest --test-dir build/release -j 6 --output-on-failure
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 4 --target mira_m30_goal_store_test \
  mira_m30_social_erasure_recovery_test mira_m4_store_open_test
ctest --test-dir build/asan --output-on-failure \
  -R 'mira_(m30_(goal_store|social_erasure_recovery)|m4_store_open)_test'
clang-tidy -p build/release --warnings-as-errors='*' src/storage/sqlite_goal_store.cpp
cmake --build build/release --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Release 全量 **206/206**，ASAN 定向 **3/3**。严格 clang-tidy、格式、文档、
SBOM、平台边界和架构门禁通过。日志见 `/tmp/mira-m30-goal-{full-test,asan-test,tidy,quality}.log`。

| 未执行/待完成 | 负责人及补跑条件 |
| --- | --- |
| 重复计划、纠正及提醒计数 | Mira Maintainers，M30-15 冻结重复计划与触发身份后，验证重启、变更及取消 |
| 主动派发、生产宿主授权及总量治理 | Mira Maintainers 和宿主集成者，按 M33 派发及 M31 预算接入后执行端到端用例 |
| Windows/Android、远端 CI 与其他 sanitizer | Mira Maintainers，提交后按目标矩阵和被测 head 回填 |

### 2026-11-23：重复计划与持久触发回执

基线 `fde5a4f`，分支 `feat/m30-memory-systems`。按 DEC-130 完成 M30-25。目标库
schema 1.1 接入固定 UTC 间隔计划，按归属和下一次触发时间查询。回执由计划 ID、版本
和预定时间确定，和下次到期时间同事务提交。停机后可按原预定顺序逐次补登。

测试覆盖旧库迁移并保留一次性目标、租户隔离、到期分页、并发重试、故障回滚、重开后
回执恢复、停机积压、换版与取消隔离、擦除和额度。测试用 SQLite 触发器拒绝时间更新，
验证回执写入一并回滚。回执额度达到上限时保持原到期时间，擦除释放回执额度。

构建环境为 Linux x86_64、GCC 13.3.0、CMake 3.28.3。复现命令：

```bash
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DMIRA_BUILD_TESTS=ON
cmake --build build/release -j 9
ctest --test-dir build/release -j 6 --output-on-failure
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 4 --target mira_m30_goal_store_test \
  mira_m30_social_erasure_recovery_test mira_m4_store_open_test
ctest --test-dir build/asan --output-on-failure \
  -R 'mira_(m30_(goal_store|social_erasure_recovery)|m4_store_open)_test'
clang-tidy -p build/release --warnings-as-errors='*' src/storage/sqlite_goal_store.cpp
cmake --build build/release --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

| 未执行/待完成 | 负责人及补跑条件 |
| --- | --- |
| 一次性目标纠正、提醒计数及日历计划 | Mira Maintainers，后续冻结时区、计划修改与提醒证据后验收 |
| 实际派发、产品授权和回执回收 | Mira Maintainers 与宿主集成者，M33 接入当前授权和动作准入，M31 接入容量与回收后补测 |
| Windows/Android、远端 CI 与其他 sanitizer | Mira Maintainers，提交后运行对应矩阵并按被测 head 回填 |

Linux Release 全量 **206/206**，ASAN 定向 **3/3**。严格 clang-tidy、格式、文档、SBOM、
平台边界和架构门禁通过。日志见 `/tmp/mira-m30-recurring-{full-test,asan-test,tidy,quality}.log`。

### 2026-11-24：一次性目标纠正与提醒回执

基线 `8e68713`，分支 `feat/m30-memory-systems`。按 DEC-131 实施 M30-26。目标库
schema 1.2 保存此前的目标定义及提醒回执。纠正以期望版本和新来源事件提交，旧定义、
新期限和版本在同一事务落盘。提醒计数从送达证据计算，重试、纠正和结算均不重复计数。
擦除同时清理正文、定义历史与提醒回执并保留 ID 屏障。

测试覆盖从 1.0 和 1.1 迁移、旧修订上限放宽、迁移标记失败后重试、纠正历史回滚、
变更后的到期页、竞争登记、提醒与纠正额度、终态、擦除失败回滚、重开、租户隔离及
同 ID 的重复计划不受一次性目标擦除影响。

构建环境为 Linux x86_64、GCC 13.3.0、CMake 3.28.3。复现命令：

```bash
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DMIRA_BUILD_TESTS=ON
cmake --build build/release -j 9
ctest --test-dir build/release -j 6 --output-on-failure
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 4 --target mira_m30_goal_store_test \
  mira_m30_social_erasure_recovery_test mira_m4_store_open_test
ctest --test-dir build/asan --output-on-failure \
  -R 'mira_(m30_(goal_store|social_erasure_recovery)|m4_store_open)_test'
clang-tidy -p build/release --warnings-as-errors='*' src/storage/sqlite_goal_store.cpp
cmake --build build/release --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

| 未执行/待完成 | 负责人及补跑条件 |
| --- | --- |
| 日历及时区计划 | Mira Maintainers，冻结日历规则与夏令时行为后验证 |
| 提醒送达、主动派发与生产授权 | Mira Maintainers 和宿主集成者，宿主及 M33 接入当前授权和送达回执后验证 |
| Windows/Android、远端 CI 与其他 sanitizer | Mira Maintainers，提交后运行对应矩阵并按被测 head 回填 |

Linux Release 全量 **206/206**，ASAN 定向 **3/3**。严格 clang-tidy、格式、文档、SBOM、
平台边界和架构门禁通过。日志见 `/tmp/mira-m30-goal-history-{full-test,asan-test,tidy,quality}.log`。

### 2026-11-24：日历计划与持久时区规则

基线 `adb1d1c`，分支 `feat/m30-memory-systems`。按 DEC-132 实施 M30-27。目标库
schema 1.3 支持以本地时分和星期计算 UTC 触发，将宿主提供的时区快照和规则版本与计划
一同保存。夏令时缺口跳过，回拨选较早解释。规则耗尽后计划保留历史回执，通过换版恢复。

测试使用合成偏移规则，覆盖首次下界、星期选择、缺口、回拨重复时刻、快照不足、旧库
迁移、归属隔离、重开、规则耗尽、版本失效与擦除。已有固定间隔计划和其他目标记录保留。

构建环境为 Linux x86_64、GCC 13.3.0、CMake 3.28.3。复现命令：

```bash
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DMIRA_BUILD_TESTS=ON
cmake --build build/release -j 9
ctest --test-dir build/release -j 6 --output-on-failure
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 4 --target mira_m30_goal_store_test \
  mira_m30_social_erasure_recovery_test mira_m4_store_open_test
ctest --test-dir build/asan --output-on-failure \
  -R 'mira_(m30_(goal_store|social_erasure_recovery)|m4_store_open)_test'
for unit in src/context/goal_calendar.cpp src/storage/{sqlite_goal_store,sqlite_goal_calendar}.cpp; do
  clang-tidy -p build/release --warnings-as-errors='*' "$unit" || exit 1
done
cmake --build build/release --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

| 未执行/待完成 | 负责人及补跑条件 |
| --- | --- |
| 宿主时区数据、送达及当前授权 | Mira Maintainers 与宿主集成者，产品接通实际时区数据源、提醒送达及 M33 派发入口后验证 |
| Windows/Android、远端 CI 与其他 sanitizer | Mira Maintainers，提交后运行对应矩阵并按被测 head 回填 |

Linux Release 全量 **206/206**，ASAN 定向 **3/3**。严格 clang-tidy、格式、文档、SBOM、
平台边界和架构门禁通过。日志见 `/tmp/mira-m30-calendar-{full-test,asan-test,tidy,quality}.log`。

### 2026-11-24 目标存储的当前授权

基线 `93f4768`，分支 `feat/m30-memory-systems`。按 DEC-133 实施 M30-28。目标库新增
`open_authorized`。授权查询与实际存储访问在同一个现有 Executor StoreChannel 内相继执行。
按归属、资源、操作及单条记录 ID 授权，列表与到期筛选分别核验。空探针在开库之前拒绝。

`mira_m30_goal_store_test` 使用可撤回的宿主策略验证租户、用户、记录和操作的隔离，覆盖
读取、旧记录和到期分页、写入和回执重试的撤权、探针异常及闭库。用已有回执的原输入重试
仍须通过授权；重新获准后回执可幂等读取或登记。存储 schema 沿用 1.3。

构建环境为 Linux x86_64、GCC 13.3.0、CMake 3.28.3。复现命令如下。

```bash
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DMIRA_BUILD_TESTS=ON
cmake --build build/release -j 9
ctest --test-dir build/release -j 6 --output-on-failure
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 4 --target mira_m30_goal_store_test \
  mira_m30_social_erasure_recovery_test mira_m4_store_open_test
ctest --test-dir build/asan --output-on-failure \
  -R 'mira_(m30_(goal_store|social_erasure_recovery)|m4_store_open)_test'
clang-tidy -p build/release --warnings-as-errors='*' src/storage/sqlite_goal_store.cpp
cmake --build build/release --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

| 未执行/待完成 | 负责人及补跑条件 |
| --- | --- |
| 产品级身份与权限、时区数据、提醒送达和 M33 派发 | Mira Maintainers 与宿主集成者，接通真实会话身份、当前授权数据源、时区数据及派发入口后，使用真实主体验证撤权与送达 |
| Windows/Android、远端 CI 与其他 sanitizer | Mira Maintainers，提交后运行对应矩阵并按被测 head 回填 |

Linux Release 全量 **206/206**，ASAN 定向 **3/3**。严格 clang-tidy、格式、文档、SBOM、
平台边界和架构门禁通过。日志见 `/tmp/mira-m30-goal-auth-{test,asan-test,tidy,quality}.log`。

<a id="history-skills"></a>

### 2026-11-24 当前技能发布的记忆读取

基线 `907d3fa`，分支 `feat/m30-memory-systems`。按 DEC-134 实施 M30-29。新增
`WorkflowRuntime::recall_skill_procedure`。宿主提供当前授权，目录确定当前版本；
`MemoryQuery::record_id` 在既有 SQLite 记忆查询中按主键过滤，沿用 exact scope 和擦除屏障。
复用现有投影写入与持久记录身份。升级后等新版同步再返回，旧版可单独查证。

M7 技能运行接线用 SQLite 验证目录与记忆同步、精确租户隔离、重开、升级、旧版本拒绝、
失效记录、内容不一致、墓碑、读取期间撤回与撤权、学习绑定重载，以及运行时关闭。既有
M7 技能执行测试继续验证已撤回的技能注册无法执行。

构建环境为 Linux x86_64、GCC 13.3.0、CMake 3.28.3。复现命令如下。

```bash
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DMIRA_BUILD_TESTS=ON
cmake --build build/release -j 8
ctest --test-dir build/release -j 6 --output-on-failure
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 4 --target mira_m7_tool_runtime_skill_test mira_m4_memory_retrieval_test
ctest --test-dir build/asan --output-on-failure \
  -R '^mira_(m7_tool_runtime_skill|m4_memory_retrieval)_test$'
clang-tidy -p build/release --warnings-as-errors='*' src/workflow/tool_runtime_wiring.cpp \
  src/context/memory_contracts.cpp src/storage/sqlite_memory_store.cpp
cmake --build build/release --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

| 未执行/待完成 | 负责人及补跑条件 |
| --- | --- |
| `SkillHint` / `RecoveryLesson` 的版本及环境检索、同一发布写入多个 scope | Mira Maintainers，冻结索引键与现有写入身份的兼容方式后验收 |
| 生产授权、目录重载、Windows/Android 与远端 CI | Mira Maintainers 与宿主集成者，接入真实策略/发布目录后验证，提交后运行对应平台矩阵 |

Linux Release 全量 **206/206**，ASAN 定向 **2/2**。严格 clang-tidy、格式、文档、SBOM、
平台边界和架构门禁通过。日志见 `/tmp/mira-m30-skill-{test,asan-test,tidy,quality}.log`。

### 2026-11-24 技能发布的范围化写入

基线 `c1d8f5a`，分支 `feat/m30-memory-systems`。按 DEC-135 实施 M30-30。新技能发布投影
按规范化学习 scope 和发布版本派生记录与 mutation ID。SQLite 使用原有 Add 事务保留旧
回执语义，读取先查新身份，再在同一授权范围查旧身份。既有自定义后端继续用旧身份。

M7 技能运行接线使用两个 SQLite 写入连接验证同一发布在不同 scope 的并发同步、旧投影
保留、跨租户隔离、两类身份擦除后重开与继续同步，以及旧写入方遇到保留回执。M4 SQLite
测试验证新写入失败时旧身份预留随事务回滚，并覆盖旧回执归属缺失时拒绝写入。

构建环境为 Linux x86_64、GCC 13.3.0、CMake 3.28.3。复现命令如下。

```bash
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DMIRA_BUILD_TESTS=ON
cmake --build build/release -j 9
ctest --test-dir build/release -j 6 --output-on-failure
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 4 --target mira_m7_tool_runtime_skill_test mira_m4_sqlite_memory_test
ctest --test-dir build/asan --output-on-failure \
  -R '^mira_(m7_tool_runtime_skill|m4_sqlite_memory)_test$'
clang-tidy -p build/release --warnings-as-errors='*' src/workflow/tool_runtime_wiring.cpp \
  src/context/memory_legacy_add.cpp src/storage/sqlite_memory_store.cpp
cmake --build build/release --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

| 未执行/待完成 | 负责人及补跑条件 |
| --- | --- |
| `SkillHint` / `RecoveryLesson` 的版本和环境检索 | Mira Maintainers，冻结经验索引键并接通学习和读取入口后验收 |
| 生产宿主及 Windows/Android、远端 CI | Mira Maintainers 与宿主集成者，接入真实策略和目录后验证，提交后运行对应平台矩阵 |

Linux Release 全量 **206/206**，ASAN 定向 **2/2**。严格 clang-tidy、格式、文档、SBOM、
平台边界和架构门禁通过。日志见 `/tmp/mira-m30-skill-scope-{test,asan-test,tidy,legacy-tidy,quality}.log`。

### 2026-11-24 按版本和失败键读取恢复经验

基线 `de2ae8a`，分支 `feat/m30-memory-systems`。按 DEC-136 实施 M30-31。SQLite 1.8
对现有恢复经验投影建立部分表达式索引，按学习 scope、工作流版本和完整失败键匹配。
宿主入口复用学习检索额度，读取前后复核授权，拒绝跨绑定结果。

`mira_m13_learning_persistence_test` 用带数据的 1.7 文件验证迁移、记录 ID 和来源、
同一工作流的多个版本和不同失败原因、步骤 ID、步骤类型及空步骤，覆盖纯文本旧记录、
跨租户授权、读取中撤权、学习绑定变化和擦除。`mira_m4_store_open_test` 覆盖索引创建
与版本戳写入的回滚及正常迁移。

构建环境为 Linux x86_64、GCC 13.3.0、CMake 3.28.3。复现命令如下。

```bash
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DMIRA_BUILD_TESTS=ON
cmake --build build/release -j 9
ctest --test-dir build/release -j 6 --output-on-failure
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 4 --target mira_m13_learning_persistence_test mira_m4_store_open_test
ctest --test-dir build/asan --output-on-failure \
  -R '^mira_(m13_learning_persistence|m4_store_open)_test$'
clang-tidy -p build/release --warnings-as-errors='*' src/workflow/workflow_recovery_memory.cpp \
  src/context/memory_recovery_key.cpp src/context/memory_contracts.cpp src/storage/sqlite_memory_store.cpp
cmake --build build/release --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

| 未执行/待完成 | 负责人及补跑条件 |
| --- | --- |
| 自动失败升级接入、`SkillHint` 和独立环境索引 | Mira Maintainers，冻结版本与环境迁移语义后验证真实回忆场景 |
| 生产宿主、Windows/Android 与远端 CI | Mira Maintainers 与宿主集成者，接入真实权限后验证，提交后运行各平台矩阵 |

Linux Release 全量 **206/206**，ASAN 定向 **2/2**。严格 clang-tidy、格式、文档、SBOM、
平台边界和架构门禁通过。日志见 `/tmp/mira-m30-recovery-{test,asan-test,tidy,quality}.log`。

### 2026-11-24 自动失败升级接入精确恢复经验

基线 `d58c315`，分支 `feat/m30-memory-systems`。按 DEC-137 实施 M30-32。失败驱动的
WaitingAgent 先读当前版本和失败键的恢复经验，再使用剩余条数、文本和软截止读 Episode。
两次读取间复核载体和学习绑定，返回前检查等待世代，绑定或世代变化使装配结果失效。

`mira_m13_learning_persistence_test` 使用 SQLite 验证旧版本和其他失败原因无法挤占额度，
覆盖条数、共享文本预算、擦除后的 Episode 回补、学习绑定换版和零时间预算。
`mira_m13_learning_test` 覆盖精确查询失败后的回补、读取中替换绑定、撤回载体和检查点
跳过读取。`mira_m14_recovery_test` 复验续跑、队列与模型上下文装配。

构建环境为 Linux x86_64、GCC 13.3.0、CMake 3.28.3。复现命令如下。

```bash
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DMIRA_BUILD_TESTS=ON
cmake --build build/release -j 9
ctest --test-dir build/release -j 6 --output-on-failure
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 4 --target mira_m13_learning_test \
  mira_m13_learning_persistence_test mira_m14_recovery_test
ctest --test-dir build/asan --output-on-failure \
  -R '^mira_(m13_(learning|learning_persistence)|m14_recovery)_test$'
clang-tidy -p build/release --warnings-as-errors='*' src/workflow/workflow_runtime.cpp \
  src/workflow/workflow_recovery_memory.cpp src/storage/sqlite_memory_store.cpp
cmake --build build/release --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

| 未执行/待完成 | 负责人及补跑条件 |
| --- | --- |
| `SkillHint` 和独立环境索引 | Mira Maintainers，冻结技能经验写入证据和环境归属后验证 |
| 生产宿主、真实模型和 Windows/Android | Mira Maintainers 与宿主集成者，接入实际运行设置后复跑故障、模型与平台矩阵 |

Linux Release 全量 **206/206**，ASAN 定向 **3/3**。严格 clang-tidy、格式、文档、SBOM、
平台边界和架构门禁通过。日志见 `/tmp/mira-m30-escalation-{test,asan-test,tidy,quality}.log`。

### 2026-11-24 记录和读取带技能调用证据的提示

基线 `904d8de`，分支 `feat/m30-memory-systems`。按 DEC-138 实施 M30-33。只接受当前
学习绑定中成功返回的技能子 run 作为来源。记录通过 consolidation 校验，使用结算事件
及按 scope、发布摘要和 run 派生的稳定身份。SQLite 沿现有 scope、类型和标签检索，
读取前后复核授权和发布版本。

`mira_m7_tool_runtime_skill_test` 使用 SQLite 验证普通 Workflow 运行不能作为技能调用
证据、读写授权分离、指令形态拒绝、首次提示与持久回执、擦除后重试、重开、跨租户范围、
查询中撤权和发布换版后的失效。`mira_m4_consolidation_test` 复验既有候选处理。

构建环境为 Linux x86_64、GCC 13.3.0、CMake 3.28.3。复现命令如下。

```bash
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DMIRA_BUILD_TESTS=ON
cmake --build build/release -j 9
ctest --test-dir build/release -j 6 --output-on-failure
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 4 --target mira_m7_tool_runtime_skill_test mira_m4_consolidation_test
ctest --test-dir build/asan --output-on-failure \
  -R '^mira_(m7_tool_runtime_skill|m4_consolidation)_test$'
clang-tidy -p build/release --warnings-as-errors='*' src/workflow/workflow_skill_hint.cpp \
  src/workflow/tool_runtime_wiring.cpp src/workflow/workflow_runtime.cpp src/context/memory_consolidation.cpp
cmake --build build/release --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

| 未执行/待完成 | 负责人及补跑条件 |
| --- | --- |
| 独立环境索引与自动提示提取 | Mira Maintainers，冻结环境地址和候选来源规则后验证 |
| 生产宿主、真实模型和 Windows/Android | Mira Maintainers 与宿主集成者，接入实际策略后复跑模型和平台矩阵 |

Linux Release 全量 **206/206**，ASAN 定向 **2/2**。严格 clang-tidy、格式、文档、SBOM、
平台边界和架构门禁通过。日志见 `/tmp/mira-m30-hint-{test,asan-test,tidy,quality}.log`。

### 2026-11-24 技能记忆按工作和社交环境隔离

基线 `4d17d2d`，分支 `feat/m30-memory-systems`。按 DEC-139 实施 M30-34。宿主可配置
独立 `SkillEnvironment` scope，隔离发布投影、提示和恢复经验。事件范围继续独立配置。
现有 SQLite 范围及失败键索引承载查询。Memory 记录 schema 1.6 支持环境范围，旧记录
保留原身份。环境、事件范围或后端改换后，旧运行及其技能子运行的经验不会进入新绑定。

`mira_m13_learning_persistence_test` 覆盖工作与社交共用内部 ID、租户不符拒绝、恢复经验
实际写入、原事件范围读取、自动升级分范围查询、旧记录不回填、运行换绑后丢弃及单范围
擦除。`mira_m13_learning_test` 覆盖换绑前后嵌套技能子运行继承父运行绑定。
`mira_m7_tool_runtime_skill_test` 覆盖环境范围的发布投影、提示、跨租户和重开。
`mira_m4_contracts_test` 复验现有记录与查询契约。

构建环境为 Linux x86_64、GCC 13.3.0、CMake 3.28.3。复现命令如下。

```bash
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DMIRA_BUILD_TESTS=ON
cmake --build build/release -j 9
ctest --test-dir build/release -j 6 --output-on-failure
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 4 --target mira_m13_learning_test mira_m13_learning_persistence_test \
  mira_m7_tool_runtime_skill_test mira_m4_contracts_test
ctest --test-dir build/asan --output-on-failure \
  -R '^mira_(m13_(learning|learning_persistence)|m7_tool_runtime_skill|m4_contracts)_test$'
printf '%s\n' src/context/{skill_environment,memory_query_contract,memory_contracts,memory_agent_binding}.cpp \
  src/workflow/{workflow_runtime,workflow_recovery_memory,workflow_skill_hint,tool_runtime_wiring}.cpp \
  src/storage/sqlite_memory_store.cpp | xargs -P 2 -n 1 clang-tidy -p build/release --warnings-as-errors='*'
cmake --build build/release --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

| 未执行/待完成 | 负责人及补跑条件 |
| --- | --- |
| 生产工作与社交环境绑定、自动技能提示提取 | Mira Maintainers 与宿主集成者，接入真实环境授权与候选入口后复跑检索、换版、撤权和擦除 |
| Windows/Android、远端 CI 和真实模型 | Mira Maintainers，提交后运行目标矩阵并用当前环境场景回填 |

Linux Release 全量 **206/206**，ASAN 定向 **4/4**。严格 clang-tidy、格式、文档、SBOM、
平台边界和架构门禁通过。日志见 `/tmp/mira-m30-environment-{final-test,asan-test,tidy,nested-tidy,quality}.log`。

<a id="history-social-recording"></a>

### 2026-11-24 来源账号及结算后多页提取

基线 `2d29886`，分支 `feat/m30-memory-systems`。DEC-140 交付从已认证来源取得当前发言者
的持久目录 API、已有可靠证据时绑定新账号、按账号精确读取画像断言和擦除后的重放屏障。
DEC-141 增加协调层终态 Record 的有界多页提取，复用已有作业、截止时间和提交管线。

- `mira_m30_social_directory_test` 覆盖同名不同人、QQ 与 B 站合成来源、并发首次观察、
  重开、来源回执、绑定冲突、跨租户和环境、账号容量、对象及环境擦除。
- `mira_m30_social_erasure_recovery_test` 覆盖旧目录迁移及配对画像召回，验证联合擦除
  未结算时读写封闭，恢复后旧账号消息被拒。
- `mira_m30_recording_test` 覆盖结算后自动多页写入、页上限、同一快照排除后到事件、
  部分提交后再次读取及无效页上限拒绝。`mira_m30_lifecycle_faults_test` 和
  `mira_m36_memory_agent_test` 复验现有生命周期及服务契约。

Linux x86_64，GCC 13.3.0，CMake 3.28.3。复现命令如下。

```bash
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DMIRA_BUILD_TESTS=ON
cmake --build build/release -j 9
ctest --test-dir build/release -j 6 --output-on-failure
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 4 --target mira_m30_recording_test mira_m30_lifecycle_faults_test \
  mira_m30_social_directory_test mira_m30_social_profile_test mira_m30_social_relationship_test \
  mira_m30_social_erasure_recovery_test mira_m36_memory_agent_test
ctest --test-dir build/asan --output-on-failure \
  -R '^mira_(m30_(recording|lifecycle_faults|social_(directory|profile|relationship|erasure_recovery))|m36_memory_agent)_test$'
printf '%s\n' src/storage/sqlite_social_directory.cpp src/context/memory_agent_jobs.cpp \
  src/interaction/interaction_memory.cpp | xargs -P 2 -n 1 clang-tidy -p build/release --warnings-as-errors='*'
cmake --build build/release --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

| 未执行或待完成 | 负责人及补跑条件 |
| --- | --- |
| 真实 QQ/B 站和模型推断 | 建立真实 Adapter 与证据提取后由 Mira Maintainers 和宿主集成者复跑多人对话、同人归并与反证纠正 |
| 承诺自动派发及跨进程提取水位 | Mira Maintainers 按 M30-37/38 交付，在持久实现中补跑重启、漏触发、执行回执以及证据重放 |
| Windows、Android 与远端 CI | Mira Maintainers 提交后运行目标平台矩阵 |

Linux Release 全量 **206/206**，ASAN 定向 **7/7**。严格 clang-tidy、格式、文档、SBOM、
平台边界和架构门禁通过。日志见 `/tmp/mira-m30-auto-record-{release-test,asan-test,tidy,quality}.log`
和 `/tmp/mira-m30-accounts-tidy.log`。

### 2026-11-24 社交消息发言证据

基线 `684d1e1`，分支 `feat/m30-memory-systems`。DEC-142 交付 M30-40 的社交消息索引。
复用事件切片核对会话、位置、事件身份及完整性引用，原子接纳发言对象与消息证据。
按精确环境和会话区间分页读取，擦除按原目录和记忆库流程执行。

- `mira_m30_social_directory_test` 覆盖同会话多个发言者及来源、精确事件不符、
  来源和正文冲突、位置冲突回滚、限额回滚、作用域、重开和擦除后重放。
- `mira_m30_social_erasure_recovery_test` 覆盖 1.0 旧目录迁移、配对记忆库擦除失败
  时封闭证据读取、恢复后旧消息拒绝重新接纳。

Linux x86_64，GCC 13.3.0，CMake 3.28.3。复现命令如下。

```bash
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DMIRA_BUILD_TESTS=ON
cmake --build build/release -j 9
ctest --test-dir build/release -j 6 --output-on-failure
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 4 --target mira_m30_social_directory_test \
  mira_m30_social_erasure_recovery_test mira_m30_social_profile_test \
  mira_m30_social_relationship_test mira_m30_event_slices_test
ctest --test-dir build/asan --output-on-failure \
  -R '^mira_m30_(social_(directory|erasure_recovery|profile|relationship)|event_slices)_test$'
clang-tidy -p build/release --warnings-as-errors='*' src/storage/sqlite_social_directory.cpp
cmake --build build/release --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

| 未执行或待完成 | 负责人及补跑条件 |
| --- | --- |
| 真实平台事件触发、正文提及及跨来源推断 | Mira Maintainers 和宿主集成者在真实消息适配器与模型接线后补跑 M30-36 |
| Windows、Android 与远端 CI | Mira Maintainers 提交后运行目标平台矩阵 |

Linux Release 全量 **206/206**，ASAN 定向 **5/5**。严格 clang-tidy、格式、文档、SBOM、
平台边界和架构门禁通过。日志见 `/tmp/mira-m30-message-{test,asan-test,tidy,quality}.log`。

### 2026-11-24 社交消息参与者查询

基线 `18d8f7a`，分支 `feat/m30-memory-systems`。DEC-143 交付 M30-41。在同一目录工作单元
解析发言者和已知引用，按原输入顺序返回账号证据、消息证据、别名候选或未解析状态。
继续使用目录的环境、擦除和版本规则。

`mira_m30_social_directory_test` 覆盖同一群聊内发言者与多来源提及、引用消息、别名的
唯一和同名歧义、未知引用、跨会话限制、引用数量上限，以及擦除后引用和发言证据失效。
社交画像、关系和联合擦除用例复验现有读写行为。

Linux x86_64，GCC 13.3.0，CMake 3.28.3。复现命令如下。

```bash
cmake --build build/release -j 9
ctest --test-dir build/release -j 6 --output-on-failure
cmake --build build/asan -j 4 --target mira_m30_social_directory_test \
  mira_m30_social_erasure_recovery_test mira_m30_social_profile_test mira_m30_social_relationship_test
ctest --test-dir build/asan --output-on-failure \
  -R '^mira_m30_social_(directory|erasure_recovery|profile|relationship)_test$'
clang-tidy -p build/release --warnings-as-errors='*' src/storage/sqlite_social_directory.cpp
cmake --build build/release --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

| 未执行或待完成 | 负责人及补跑条件 |
| --- | --- |
| 真实平台引用、正文指代提取与跨来源推断 | Mira Maintainers 与宿主集成者在真实消息适配器和模型接线后补跑 M30-36 |
| Windows、Android、远端 CI | Mira Maintainers 提交后运行目标平台矩阵 |

Linux Release 全量 **206/206**，ASAN 定向 **4/4**。严格 clang-tidy、格式、文档、SBOM、
平台边界和架构门禁通过。日志见 `/tmp/mira-m30-mentions-{test,asan-test,tidy,quality}.log`。

### 2026-11-24 社交正文引用提取

基线 `7195aae`，分支 `feat/m30-memory-systems`。DEC-144 交付 M30-42。宿主可在消息索引
后启动提取，模型只看到当前正文和同会话近期消息及发言者代号。原文和前序行号经确定性
校验后用现有目录解析，模型输出继续作为候选。

`mira_m30_social_inference_test` 通过文件事件日志、SQLite 目录及离线模型供应替身验收
前序发言指代、同名歧义、未知名称、模型协议、账号隔离、原文与行号校验、会话检查、
来源完整性、禁用远端存储、禁止内容、取消与推断期间证据擦除。

Linux x86_64，GCC 13.3.0，CMake 3.28.3。复现命令如下。

```bash
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DMIRA_BUILD_TESTS=ON
cmake --build build/release -j 9
ctest --test-dir build/release -j 6 --output-on-failure
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 4 --target mira_m30_social_inference_test \
  mira_m30_social_directory_test mira_m30_event_slices_test
ctest --test-dir build/asan --output-on-failure \
  -R '^mira_m30_(social_(inference|directory)|event_slices)_test$'
printf '%s\n' src/context/social_mention_extraction.cpp src/storage/social_message_inference.cpp \
  | xargs -P 2 -n 1 clang-tidy -p build/release --warnings-as-errors='*'
cmake --build build/release --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

| 未执行或待完成 | 负责人及补跑条件 |
| --- | --- |
| 真实平台、模型表现与跨平台身份推断 | Mira Maintainers 与宿主集成者在真实适配器与授权模型接线后补跑 M30-36 |
| Windows、Android、远端 CI | Mira Maintainers 提交后运行目标平台矩阵 |

Linux Release 全量 **207/207**，ASAN 定向 **3/3**。严格 clang-tidy、格式、文档、SBOM、
平台边界和架构门禁通过。日志见 `/tmp/mira-m30-inference-{test,asan-test,tidy,quality}.log`。

<a id="history-recurring-redelivery"></a>

### 2026-12-07 已登记的重复触发在新进程启动

以 `5e3e3c5` 加本增量验证 M30-37。首进程登记重复触发并推进 `next_at` 后被强制终止。
第二进程在人工接管期间保留原绑定，恢复自主后重新准入，模拟启动失败后再次被强制终止。
第三进程为同一触发准入新任务，经 `AgentLoop` 执行一次模拟器动作并用新观察核验。Runtime
记录完成证据，恢复扫描关闭该触发的自动启动恢复。各代保留原触发登记时间及下一次计划时间。
目标库测试覆盖从 1.6 升级、按触发分页、跨归属隔离、旧版本排除、绑定更新和恢复窗口关闭。
依据 [DEC-239](../decisions/DEC-239-redeliver-unstarted-recurring-occurrences.md)。

```bash
cmake --build build/debug -j 6
ctest --test-dir build/debug --output-on-failure --repeat until-fail:5 \
  -R '^mira_m30_(goal_occurrence_store_test|coordinated_goal_(dispatch_test|kill_matrix))$'
ctest --test-dir build/debug -j 8 --output-on-failure
printf '%s\n' src/storage/{coordinated_goal_dispatch,coordinated_goal_recovery,goal_dispatch_poller,sqlite_goal_occurrence,sqlite_goal_store}.cpp \
  tests/m30/{m30_goal_store_test,m30_goal_occurrence_store_test,m30_coordinated_goal_crash_probe}.cpp \
  | xargs -P 3 -n 1 clang-tidy -p build/debug --warnings-as-errors='*'
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **229/229**。重复触发存储、协调层派发和强制退出矩阵各连续通过
**5/5**。修改的编译单元通过严格 clang-tidy，格式、文档、SBOM、平台边界和架构检查通过。
日志见 `/tmp/mira-m30-occurrence-recovery-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 生产宿主与真实模型、设备 | Mira Maintainers 与宿主集成者接通生产执行循环后，联验重复任务的恢复及持久结果。已有执行记录的重复任务由宿主按自身恢复策略处理 |
| Windows、Android、sanitizer 矩阵及远端 CI | Mira Maintainers 推送被测版本并具备对应环境后，按第 3 节矩阵补跑 |

<a id="history-initial-goal-redelivery"></a>

### 2026-12-07 已登记的一次性目标在新进程启动

以 `c51878f` 加本增量验证 M30-37。强制退出探针在首次派发回执写入、任务执行前终止宿主。
第二进程确认人工接管期间派发绑定保持原样，恢复自主后准入新任务。探针在新回执登记后模拟
启动失败，随后强制终止第二进程。第三进程再次准入，Linux 参考宿主通过 `AgentLoop` 完成一次
模拟器动作和新观察核验，后续扫描凭新任务的持久完成证据兑现目标。每代旧任务流均为空，当前
目标修订及准备时间保持一致。已有执行记录的任务继续走原任务恢复评估。
依据 [DEC-238](../decisions/DEC-238-redeliver-unstarted-goal-dispatches.md)。

```bash
cmake --build build/debug -j 6
ctest --test-dir build/debug --output-on-failure --repeat until-fail:5 \
  -R '^mira_m30_coordinated_goal_(dispatch_test|kill_matrix)$'
ctest --test-dir build/debug -j 8 --output-on-failure
printf '%s\n' src/storage/coordinated_goal_dispatch.cpp src/storage/coordinated_goal_recovery.cpp \
  tests/m30/m30_coordinated_goal_crash_probe.cpp \
  | xargs -P 2 -n 1 clang-tidy -p build/debug --warnings-as-errors='*'
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **228/228**，协调层派发测试与强制退出矩阵各连续通过 **5/5**。
修改的编译单元通过严格 clang-tidy。格式、文档、SBOM、平台边界和架构检查通过。
日志见 `/tmp/mira-m30-initial-redelivery-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 重复触发的跨进程启动恢复 | 已补跑，见[重复触发恢复验收](#history-recurring-redelivery) |
| 生产宿主与真实模型、设备 | Mira Maintainers 与宿主集成者接通生产执行循环、模型和环境核验后，联验新会话动作及持久完成证据 |
| Windows、Android、sanitizer 矩阵及远端 CI | Mira Maintainers 推送被测版本并具备对应环境后，按第 3 节矩阵补跑 |

<a id="history-dispatched-goal-execution"></a>

### 2026-12-07 到期派发启动一次性任务与重复任务

以 `95736ee` 加本增量验证 M30-37。Linux 参考宿主在提交回执可读后收到一次性任务与重复
触发的标题、会话、任务、世代和截止时间。两类任务各通过一次 `AgentLoop` 模拟器动作和新观察
核验。Runtime 记录完成结果，后续扫描兑现一次性目标，重复计划的下次触发按持久准入推进。
启动失败进入扫描状态并保留原回执。人工接管期间，重复触发仍可补记准入回执，启动由宿主
后续处置。依据 [DEC-237](../decisions/DEC-237-start-dispatched-goal-tasks.md)。

```bash
cmake --build build/debug -j 6
ctest --test-dir build/debug --output-on-failure --repeat until-fail:5 \
  -R '^mira_m30_coordinated_goal_(dispatch_test|kill_matrix)$'
ctest --test-dir build/debug -j 8 --output-on-failure
printf '%s\n' src/storage/goal_dispatch_poller.cpp src/storage/coordinated_goal_dispatch.cpp \
  tests/m30/m30_coordinated_goal_dispatch_test.cpp tests/m30/m30_coordinated_goal_crash_probe.cpp \
  | xargs -P 2 -n 1 clang-tidy -p build/debug --warnings-as-errors='*'
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **228/228**，协调层派发测试与强制退出矩阵各连续通过 **5/5**。
修改的编译单元通过严格 clang-tidy。格式、文档、SBOM、平台边界及架构检查通过。
日志见 `/tmp/mira-m30-goal-start-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 生产宿主与真实模型、设备 | Mira Maintainers 与宿主集成者接通生产执行循环、模型和环境核验后，联验到期动作和任务完成证据 |
| 首次派发的跨进程启动恢复 | 一次性目标已补跑，见[双次退出验收](#history-initial-goal-redelivery)。重复触发见[重复触发恢复验收](#history-recurring-redelivery) |
| Windows、Android、sanitizer 矩阵及远端 CI | Mira Maintainers 推送被测版本并具备对应环境后，按第 3 节矩阵补跑 |

<a id="history-goal-continuation-redelivery"></a>

### 2026-12-07 派发切换后的续跑跨进程重新交付

以 `da48010` 加本增量验证 M30-37。目标库 schema 1.6 将核验来源与当前派发一起提交。强制
退出矩阵先终止原动作进程，再让第二个进程核验原任务并切换派发。启动回调报告失败，外部驱动
随后终止该进程。第三个进程在恢复自主后读取同一核验引用，准入新任务，经 `AgentLoop` 执行一次
模拟器点击并兑现原承诺。若第二个进程已写入新任务的动作开始事件，第三个进程进入该任务的核验，
在核验暂不通过时保留派发。目标库测试从 schema 1.5 升级，并比对升级前后的提交回执。
依据 [DEC-236](../decisions/DEC-236-redeliver-unstarted-goal-continuations.md)。

```bash
cmake --build build/debug -j 6
ctest --test-dir build/debug -V --repeat until-fail:5 \
  -R '^mira_m30_coordinated_goal_kill_matrix$'
ctest --test-dir build/debug -j 8 --output-on-failure
printf '%s\n' src/storage/coordinated_goal_dispatch.cpp src/storage/coordinated_goal_recovery.cpp \
  src/storage/sqlite_goal_dispatch.cpp src/storage/sqlite_goal_store.cpp \
  tests/m30/m30_coordinated_goal_crash_probe.cpp tests/m30/m30_goal_store_test.cpp \
  | xargs -P 2 -n 1 clang-tidy -p build/debug --warnings-as-errors='*'
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **228/228**。强制退出矩阵七个场景各通过 **5/5**，包括两个二次强制
退出场景。修改的编译单元通过严格 clang-tidy。格式、文档、SBOM、平台边界和架构检查通过。
日志见 `/tmp/mira-m30-redeliver-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 生产宿主与真实模型、设备 | Mira Maintainers 和宿主集成者接通生产任务启动器、模型及环境核验后，复测派发切换后的启动故障与已执行动作的续跑 |
| Windows、Android、sanitizer 矩阵及远端 CI | Mira Maintainers 推送被测版本后按第 3 节矩阵补跑 |

<a id="history-inflight-goal-agent-loop"></a>

### 2026-12-07 自动恢复的新任务通过 AgentLoop 执行及兑现

以 `de71bca` 加本增量验证 M30-37。强制终止原进程后，Linux 参考宿主在自主状态下观察并
核验原任务。探针验证原任务核验阶段没有输入。派发切换后，新任务使用源检查点的目标和
Runtime 恢复的约束，经脚本模型决策执行一次模拟器点击，再采集新截图验证。模型请求、
动作日志、核验、循环结算及 Runtime 持久完成证据都归属新任务且顺序一致。后续扫描只兑现
一次原承诺。依据 [DEC-235](../decisions/DEC-235-poll-interrupted-coordinated-goals.md)。

```bash
cmake --build build/debug -j 6
ctest --test-dir build/debug -V --repeat until-fail:5 \
  -R '^mira_m30_coordinated_goal_kill_matrix$'
ctest --test-dir build/debug -j 8 --output-on-failure
clang-tidy -p build/debug --warnings-as-errors='*' tests/m30/m30_coordinated_goal_crash_probe.cpp
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **228/228**。强制退出矩阵的五个场景各通过 **5/5**，其中两个手动
续跑场景的独立重开检查也各通过 **5/5**。严格 clang-tidy、格式、文档、SBOM、平台边界及
架构检查通过。日志见 `/tmp/mira-m30-goal-loop-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 生产宿主与真实模型、设备端到端验证 | Mira Maintainers 和宿主集成者在接通生产任务启动器、真实环境核验及模型配置后，按同一目标执行强制退出恢复并验证完成证据 |
| 派发切换后的启动故障及跨进程重新交付 | Mira Maintainers 和宿主集成者在接入生产任务启动器后，补跑启动失败及切换后强制终止窗口 |
| Windows、Android、sanitizer 矩阵及远端 CI | Mira Maintainers 在推送被测版本并具备对应环境后，按第 3 节矩阵补跑 |

<a id="history-inflight-goal-automatic-recovery"></a>

### 2026-12-07 派发周期自动恢复中断的一次性承诺

以 `1d46415` 加本增量验证 M30-37。外部驱动在写入未决副作用后强制退出原进程。独立进程
启用协调层自动恢复。人工接管期间暂停观察，恢复自主后由派发周期采集新截图。宿主无法确认时
保留原派发。宿主确认后，派发器自动记录核验、准入新任务并将新任务和源检查点交给启动回调。
回调提交模拟完成结果，后续周期兑现原承诺，且启动回调只接收一次。见
[DEC-235](../decisions/DEC-235-poll-interrupted-coordinated-goals.md)。

```bash
cmake -S . -B build/debug
cmake --build build/debug -j 6
ctest --test-dir build/debug -V --repeat until-fail:5 \
  -R '^mira_m30_coordinated_goal_kill_matrix$'
ctest --test-dir build/debug -j 8 --output-on-failure
printf '%s\n' src/storage/coordinated_goal_dispatch.cpp src/storage/goal_dispatch_poller.cpp \
  | xargs -P 2 -n 1 clang-tidy -p build/debug --warnings-as-errors='*'
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **228/228**。强制退出矩阵的五个窗口各通过 **5/5**。两个手动续跑
窗口的独立重开验证也通过。改动的生产编译单元通过严格 clang-tidy，格式、文档、SBOM、
平台边界及架构门禁均通过。日志见 `/tmp/mira-m30-goal-automatic-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 生产环境中自动续跑与实际完成结果采集 | Mira Maintainers 与宿主集成者接通真实环境核验、执行循环和完成结果采集后，验证一次性承诺的自动续跑与兑现 |
| 派发切换后的启动故障及跨进程重新交付 | Mira Maintainers 和宿主集成者在接入生产任务启动器后，补跑启动失败及切换后强制终止窗口 |
| Windows、Android、sanitizer 矩阵及远端 CI | Mira Maintainers 按第 3 节在推送被测版本后补跑，本轮环境使用 Linux Debug |

<a id="history-inflight-goal-continuation"></a>

### 2026-12-07 核验后续跑并兑现一次性承诺

以 `0577109` 加本增量验证 M30-37。动作开始和记录未决副作用后，外部驱动分别强制退出原进程。
恢复进程先核验，另一独立进程重开任务流，以核验回执与检查点为依据准入新任务。探针确认
新任务使用当前会话和原约束。参考宿主提交模拟完成结果，重开目标库后由常规派发器按新任务
的完成证据兑现原承诺。见 [DEC-234](../decisions/DEC-234-continue-verified-coordinated-goals.md)。

```bash
cmake --build build/debug -j 6
ctest --test-dir build/debug -V --repeat until-fail:5 \
  -R '^mira_m30_coordinated_goal_kill_matrix$'
ctest --test-dir build/debug -j 8 --output-on-failure
printf '%s\n' src/storage/coordinated_goal_dispatch.cpp src/storage/coordinated_goal_recovery.cpp \
  src/storage/sqlite_goal_dispatch.cpp tests/m30/m30_coordinated_goal_crash_probe.cpp \
  | xargs -P 2 -n 1 clang-tidy -p build/debug --warnings-as-errors='*'
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **228/228**。强制退出矩阵各窗口通过 **5/5**，两个动作窗口各完成
**5/5** 次独立进程续跑和兑现。严格 clang-tidy、格式、文档、SBOM、平台边界和架构检查通过。
clang-tidy 批量检查探针时分析器退出，单独复跑探针通过。日志见
`/tmp/mira-m30-goal-continuation-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 生产环境的自动续跑和实际结果采集 | Mira Maintainers 与宿主集成者接入真实环境、现有执行循环和结果采集后，使用一次性承诺验收自动核验、续跑与兑现 |
| 续跑准入到派发切换之间再次强制退出 | Mira Maintainers 增加独立进程退出窗口后，核对原派发及新会话续跑准入 |
| Windows、Android、sanitizer 矩阵及远端 CI | Mira Maintainers 按第 3 节在推送被测版本后补跑，本轮环境使用 Linux Debug |

<a id="history-inflight-goal-recovery-verification"></a>

### 2026-12-07 一次性目标的未决副作用核验

以 `f7d250c` 加本增量验证 M30-37。外部驱动在动作开始或记录未决副作用后强制终止原进程。
恢复进程从模拟器采集新截图，在原任务身份下调用宿主核验。宿主返回 `false` 时保持原事件水位。
核验期间原任务事件前缀变化时拒绝确认。写入观察后撤权时，重放仍保留待核验状态和未决动作。
授权恢复后重新观察和核验，确认原任务事件流接受核验回执，并清除待核验状态和未决动作。
独立进程再次重开存储后读到相同的核验水位。探针核对原派发回执，整个恢复期间输入事件数为零。
见 [DEC-233](../decisions/DEC-233-record-coordinated-goal-verification.md)。

```bash
cmake -S . -B build/debug
cmake --build build/debug -j 6
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -V --repeat until-fail:10 \
  -R '^mira_m30_coordinated_goal_kill_matrix$'
printf '%s\n' src/storage/coordinated_goal_recovery.cpp tests/m30/m30_coordinated_goal_crash_probe.cpp \
  | xargs -P 2 -n 1 clang-tidy -p build/debug --warnings-as-errors='*'
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **228/228**。强制终止矩阵的四个窗口各通过 **10/10**，两个动作窗口
的核验回执各通过 **10/10** 独立进程重开。严格 clang-tidy、格式、文档、SBOM、平台边界和
架构检查通过。日志见 `/tmp/mira-m30-goal-verification-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 两次写入之间的真实强制终止、续跑及生产宿主兑现 | Mira Maintainers 与宿主集成者完成后续任务准入及生产环境接线后，在观察与结论写入之间强制终止，验证重开后重新核验、续跑和原目标兑现。本轮该窗口通过撤权中断模拟 |
| Windows、Android、sanitizer 矩阵及远端 CI | Mira Maintainers 按第 3 节在推送被测版本后补跑，本轮环境使用 Linux Debug |

<a id="history-inflight-goal-recovery-evaluation"></a>

### 2026-12-07 一次性目标的在途任务恢复评估

以 `e652a9c` 加本增量验证 M30-37。外部驱动在目标持久准入后、动作开始事件写入后、
副作用不确定事件写入后强制终止进程。新进程重开原事件库、目标库和检查点库，在人工接管中
评估原任务。无历史返回 `NoState`。动作开始后需核验时返回 `ResumeVerifying` 和新观察。
有未决副作用时返回 `ResumeObserving`、新观察和原动作 ID。测试同时覆盖取消、撤权、
派发回执一致性以及恢复期间的零输入事件。原持久结果兑现窗口继续通过。
见 [DEC-232](../decisions/DEC-232-evaluate-inflight-goal-recovery.md)。

```bash
cmake -S . -B build/debug
cmake --build build/debug -j 6
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -V --repeat until-fail:10 \
  -R '^mira_m30_coordinated_goal_kill_matrix$'
clang-tidy -p build/debug --warnings-as-errors='*' src/storage/coordinated_goal_recovery.cpp
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **228/228**。四个窗口各通过 **10/10**，均观察到 `SIGKILL` 和独立
进程重开。严格 clang-tidy 与项目门禁通过。日志见 `/tmp/mira-m30-goal-evaluation-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 续跑及未决副作用的持久核验 | Mira Maintainers 与宿主集成者接入宿主核验和后续任务准入后，使用真实环境在动作前后强制终止，验证观察、核验、续跑和原目标兑现 |
| Windows、Android、sanitizer 矩阵及远端 CI | Mira Maintainers 按第 3 节在推送被测版本后补跑 |

<a id="history-coordinated-goal-completion-recovery"></a>

### 2026-12-07 进程退出后按持久结果兑现一次性目标

以 `de1251e` 加本增量验证 M30-37。外部驱动在目标任务持久准入后强制终止进程，分别
覆盖宿主结果写入前和写入后。独立进程重开目标库和事件库，以新的 Runtime 会话在人工
接管期间查原任务。前一窗口保留待兑现目标。后一窗口在授权可用时按原操作、会话和任务
核验结果并补写完成证明。验证中撤权的扫描保留待兑现状态，授权恢复后可以再试。两种
窗口都保留原派发回执。见 [DEC-231](../decisions/DEC-231-recover-coordinated-goal-completion.md)。

```bash
cmake -S . -B build/debug
cmake --build build/debug -j 6
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -V --repeat until-fail:10 \
  -R '^mira_m30_coordinated_goal_kill_matrix$'
clang-tidy -p build/debug --warnings-as-errors='*' src/storage/coordinated_goal_dispatch.cpp
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **228/228**。强制终止专项两个窗口各通过 **10/10**，观察到 Linux
`SIGKILL` 和独立进程重开。静态检查和项目门禁通过。日志见 `/tmp/mira-m30-goal-recovery-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 生产常驻授权与结果定位、验证 | Mira Maintainers 与宿主集成者接入生产宿主的持久送达或环境结果后，复跑结果写入前和写入后的强制终止 |
| 结果缺失时的在途执行恢复 | Mira Maintainers 与宿主集成者接通任务检查点和恢复入口后，复跑动作前后的强制终止并验证未决效果 |
| Windows、Android、sanitizer 矩阵及远端 CI | Mira Maintainers 按第 3 节在推送被测版本后补跑 |

<a id="history-coordinated-recurring-dispatch"></a>

### 2026-12-07 重复计划的协调层派发与对账

以 `87d24a2` 加本增量验证 M30-37。参考宿主验证仅在启用重复派发、准入授权有效且会话
恢复自主状态时准备首次触发。测试在 Runtime 持久准入后阻止目标库登记回执。重开目标库，
在人工接管期间按原操作 ID 找回原任务并补写回执，计划随之推进一个预定间隔。较早的
无准入证据触发保留原到期位置，后续计划仍可对账。见
[DEC-230](../decisions/DEC-230-coordinated-recurring-goal-dispatch.md)。

```bash
cmake --build build/debug -j 6
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -j 3 --output-on-failure --repeat until-fail:10 \
  -R '^mira_m30_(coordinated_goal_dispatch|goal_fulfillment|goal_dispatch_poller)_test$'
clang-tidy -p build/debug --warnings-as-errors='*' \
  src/storage/coordinated_goal_dispatch.cpp src/storage/goal_dispatch_poller.cpp
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **227/227**，三个专项各重复 **10/10**。严格 clang-tidy 与项目门禁
通过。日志见 `/tmp/mira-m30-recurring-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 生产常驻授权、实际任务运行和在途任务进程恢复 | Mira Maintainers 与宿主集成者接通生产宿主和 Runtime 恢复入口后，复跑一次性和重复计划的实际执行及准入至终态之间的强制终止恢复 |
| Windows、Android、sanitizer 矩阵及远端 CI | Mira Maintainers 按第 3 节在推送被测版本后补跑 |

<a id="history-coordinated-goal-dispatch"></a>

### 2026-12-07 一次性目标的协调层派发与兑现

以 `04225b3` 加本增量验证 M30-37。参考宿主在授权供给不可用、主体缺少协调器要求的授权或
会话处于 Human Takeover 时保持目标待派发。授权和自主会话恢复后，周期派发创建带原操作 ID
的 Runtime 任务，协调器可回查持久准入。模拟任务完成后，重开目标数据库并再次启动派发循环，
可根据原完成事件兑现目标。人工接管期间，缺少准入证据的既有准备记录仍可对账，并继续保留
待查状态。见 [DEC-229](../decisions/DEC-229-coordinated-goal-dispatch.md)。

```bash
cmake --build build/debug -j 6
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug --output-on-failure \
  -R '^mira_m30_(goal_fulfillment|goal_dispatch_poller)_test$' --repeat until-fail:10
clang-tidy -p build/debug --warnings-as-errors='*' \
  src/storage/coordinated_goal_dispatch.cpp src/storage/goal_dispatch_poller.cpp
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **226/226**，两个专项各重复 **10/10**。严格 clang-tidy、格式、文档、
SBOM、平台边界和架构检查通过。日志见 `/tmp/mira-m30-coordinated-goal-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 常驻授权供给、重复计划准入、在途任务进程恢复 | Mira Maintainers 与宿主集成者在接入生产授权、重复计划任务准入和恢复入口后，验收真实任务执行，并在准入到完成证据写入之间强制终止进程后复跑 |
| Windows、Android、sanitizer 矩阵及远端 CI | Mira Maintainers 按第 3 节在推送被测版本后补跑 |

<a id="history-goal-dispatch"></a>

### 2026-11-24 一次性目标派发准备与提交回执

基线 `b93b338`，分支 `feat/m30-memory-systems`。DEC-145 交付 M30-43。在到期索引上
发现待派发目标，SQLite 按当前修订和期限原子准备派发身份。登记提交回执可以对账，
并从待派发列表移除已提交目标。兑现仍使用独立结算事件。

`mira_m30_goal_store_test` 验收从 1.3 迁移、到期和过期筛选、归属、分页、并发准备、
跨重开重放、提交冲突、纠正、取消、擦除、授权分离。`mira_m30_lifecycle_test` 复验
现有交互生命周期。

Linux x86_64，GCC 13.3.0，CMake 3.28.3。复现命令如下。

```bash
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DMIRA_BUILD_TESTS=ON
cmake --build build/release -j 9
ctest --test-dir build/release -j 6 --output-on-failure
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 4 --target mira_m30_goal_store_test mira_m30_lifecycle_test
ctest --test-dir build/asan --output-on-failure -R '^mira_m30_(goal_store|lifecycle)_test$'
printf '%s\n' src/storage/sqlite_goal_store.cpp src/storage/sqlite_goal_dispatch.cpp \
  | xargs -P 2 -n 1 clang-tidy -p build/release --warnings-as-errors='*'
cmake --build build/release --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

| 未执行或待完成 | 负责人及补跑条件 |
| --- | --- |
| 周期发现、到期任务提交及重复计划派发 | Mira Maintainers 接入协调层自主入口与 Executor 检查后，按 M30-37 复验实际任务去重、补跑和兑现 |
| Windows、Android、远端 CI | Mira Maintainers 提交后运行目标平台矩阵 |

Linux Release 全量 **207/207**，ASAN 定向 **2/2**。严格 clang-tidy、格式、文档、SBOM、
平台边界和架构门禁通过。日志见 `/tmp/mira-m30-dispatch-{test,asan-test,quality}.log`。
clang-tidy 初轮检查见 `/tmp/mira-m30-dispatch-tidy.log`，派发实现的修正复验见
`/tmp/mira-m30-dispatch-recheck-tidy.log`。

### 2026-11-24 一次性目标的周期发现与宿主派发

基线 `ccb222c`，分支 `feat/m30-memory-systems`。DEC-146 交付 M30-44。派发器通过 kairo
可取消延时任务检查一个已授权归属，按到期索引分页，使用稳定操作 ID 调用宿主提交
接口。已确认提交写入原派发回执，关闭时回收下一次检查并等待在途结果。

`mira_m30_goal_dispatch_poller_test` 覆盖较早目标的提交结果不明、后续页继续发现、
模拟重开后按原 ID 对账、未到期目标、在途取消、确认回执保留、关闭与 Executor 停止。
`mira_m30_goal_store_test` 复验准备、持久回执和现有目标行为。

Linux x86_64，GCC 13.3.0，CMake 3.28.3。复现命令如下。

```bash
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DMIRA_BUILD_TESTS=ON
cmake --build build/release -j 9
ctest --test-dir build/release -j 6 --output-on-failure
ctest --test-dir build/release --output-on-failure -R '^mira_m30_goal_dispatch_poller_test$' \
  --repeat until-fail:30
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 4 --target mira_m30_goal_dispatch_poller_test mira_m30_goal_store_test
ctest --test-dir build/asan --output-on-failure -R '^mira_m30_goal_(dispatch_poller|store)_test$'
clang-tidy -p build/release --warnings-as-errors='*' src/storage/goal_dispatch_poller.cpp
cmake --build build/release --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

| 未执行或待完成 | 负责人及补跑条件 |
| --- | --- |
| 生产协调层提交和重复计划派发 | Mira Maintainers 与宿主集成者接入自主提交后，按 M30-37 补跑真实任务、重启对账、兑现与重复触发 |
| Windows、Android、远端 CI | Mira Maintainers 提交后运行目标平台矩阵 |

Linux Release 全量 **208/208**，周期派发器连续复跑 **30/30**，ASAN 定向 **2/2**。
严格 clang-tidy、格式、文档、SBOM、平台边界和架构门禁通过。日志见
`/tmp/mira-m30-poller-{test,repeat-test,asan-test,tidy,quality}.log`。

### 2026-11-25 重复计划的周期派发与持久回执

基线 `5fda1f9`，分支 `feat/m30-memory-systems`。DEC-148 交付 M30-45。待提交的触发
占用一条原有的触发记录额度，数据库重开后用原操作 ID 继续对账。宿主确认任务准入后，
目标库在一个事务中保存提交回执并推进原计划版本。一次性目标和重复计划沿独立游标
在同一 Executor 定时任务中轮换检查。

`mira_m30_goal_store_test` 覆盖 1.4 迁移、已有手动回执、日历规则耗尽、并发准备、
提交写入失败的事务回滚、重放、额度、撤权、换版、取消及擦除。
`mira_m30_goal_dispatch_poller_test` 覆盖混合检查、分页绕过结果未知的触发、跨重开
对账及按序补跑。使用离线宿主提交回调。

Linux x86_64，GCC 13.3.0，CMake 3.28.3，捆绑 SQLite 3.53.4。复现命令如下。

```bash
cmake --preset debug
cmake --build build/debug -j 10
ctest --test-dir build/debug -j 10 --output-on-failure
ctest --test-dir build/debug --output-on-failure -R '^mira_m30_goal_dispatch_poller_test$' \
  --repeat until-fail:30
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 5 --target mira_m30_goal_store_test mira_m30_goal_dispatch_poller_test
ctest --test-dir build/asan --output-on-failure -j 2 -R '^mira_m30_goal_(store|dispatch_poller)_test$'
cmake -S . -B build/ubsan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_UBSAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/ubsan -j 4 --target mira_m30_goal_store_test mira_m30_goal_dispatch_poller_test
ctest --test-dir build/ubsan --output-on-failure -j 2 -R '^mira_m30_goal_(store|dispatch_poller)_test$'
printf '%s\n' src/storage/sqlite_goal_store.cpp src/storage/sqlite_goal_occurrence.cpp \
  src/storage/goal_dispatch_poller.cpp | xargs -P 2 -n 1 clang-tidy -p build/debug --warnings-as-errors='*'
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

| 未执行或待完成 | 负责人及补跑条件 |
| --- | --- |
| 真实协调层任务提交、持久对账和实际兑现 | Mira Maintainers 与宿主集成者接入真实提交端后，按 M30-37 验收停机补跑和任务结算 |
| Windows、Android、远端 CI | Mira Maintainers 提交 PR 后运行平台矩阵 |

Linux Debug 全量 **213/213**，派发器连续复跑 **30/30**，ASan 和 UBSan 各 **2/2**。
三个实现文件通过严格 clang-tidy，格式、文档、SBOM、平台边界和架构检查通过。
日志见 `/tmp/mira-m30-recurring-final-*.log`、`/tmp/mira-m30-recurring-tidy*.log` 和
`/tmp/mira-m30-recurring-quality.log`。

### 2026-11-25 以持久任务完成证据兑现一次性目标

基线 `be218ad`，分支 `feat/m30-memory-systems`。DEC-149 交付 M30-46：协调层校验
当前主体、会话归属及 Runtime 无错误完成终态后写入任务事件。目标库通过原派发回执
读取同一个受信任务事件库，复核证据归属、持久化和时间，并复用原版本的原子结算。

`mira_m30_goal_fulfillment_test` 使用真实 Runtime 命令、FileEventStore 与 SQLite，
覆盖独立于交互台账的证据、仅缓冲事件拒绝、撤权和主体隔离、并存冲突事件、过期、失败
任务、旧修订、擦除和重开后的幂等兑现。录制和兑现的宿主入口由离线测试直接调用。

Linux x86_64，GCC 13.3.0，CMake 3.28.3，捆绑 SQLite 3.53.4。复现命令如下。

```bash
cmake --preset debug
cmake --build build/debug -j 10
ctest --test-dir build/debug -j 10 --output-on-failure
ctest --test-dir build/debug --output-on-failure -R '^mira_m30_goal_fulfillment_test$' \
  --repeat until-fail:25
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 4 --target mira_m30_goal_fulfillment_test \
  mira_m30_goal_store_test mira_m30_goal_dispatch_poller_test
ctest --test-dir build/asan -j 3 --output-on-failure \
  -R '^mira_m30_goal_(fulfillment|store|dispatch_poller)_test$'
printf '%s\n' src/interaction/task_completion.cpp src/storage/sqlite_goal_dispatch.cpp \
  | xargs -P 2 -n 1 clang-tidy -p build/debug --warnings-as-errors='*'
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

| 未执行或待完成 | 负责人及补跑条件 |
| --- | --- |
| 自主准入、实际宿主跨重启对账与结算自动关联 | Mira Maintainers 与宿主集成者完成 M30-37 的协调层接线后，以自主派发任务验收 |
| Windows、Android、远端 CI | Mira Maintainers 提交 PR 后运行平台矩阵 |

Linux Debug 全量 **214/214**，兑现测试连续复跑 **25/25**，ASan 定向 **3/3**。
严格 clang-tidy、格式、文档、SBOM、平台边界及架构检查通过。日志见
`/tmp/mira-m30-fulfillment-recheck-*.log`、`/tmp/mira-m30-fulfillment-tidy*.log` 和
`/tmp/mira-m30-fulfillment-quality.log`。

### 2026-11-25 周期核对一次性目标完成证据

基线 `bd95f29`，分支 `feat/m30-memory-systems`。DEC-150 交付 M30-47。按归属和目标 ID
有界分页查询已提交的当前版本目标。派发器复用同一 Executor 定时任务核对持久完成
证据，自动兑现。重开后重新遍历待结算集合，实际完成时间继续约束过期规则。

`mira_m30_goal_fulfillment_test` 覆盖分页、跨主体隔离、准备阶段与旧版本筛选、取消和
截止时间、当前写授权、仅结算配置、与新目标派发并存、重开及过期后的合法补结算。
`mira_m30_goal_dispatch_poller_test` 复验一次性与重复派发的生命周期。

Linux x86_64，GCC 13.3.0，CMake 3.28.3，捆绑 SQLite 3.53.4。复现命令如下。

```bash
cmake --preset debug
cmake --build build/debug -j 10
ctest --test-dir build/debug -j 10 --output-on-failure
ctest --test-dir build/debug --output-on-failure \
  -R '^mira_m30_goal_(fulfillment|dispatch_poller)_test$' --repeat until-fail:25
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 4 --target mira_m30_goal_fulfillment_test \
  mira_m30_goal_store_test mira_m30_goal_dispatch_poller_test
ctest --test-dir build/asan -j 3 --output-on-failure \
  -R '^mira_m30_goal_(fulfillment|store|dispatch_poller)_test$'
printf '%s\n' src/storage/goal_dispatch_poller.cpp src/storage/sqlite_goal_dispatch.cpp \
  | xargs -P 2 -n 1 clang-tidy -p build/debug --warnings-as-errors='*'
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

| 未执行或待完成 | 负责人及补跑条件 |
| --- | --- |
| 生产自主准入、持久提交对账及完成证据自动发布 | Mira Maintainers 与宿主集成者接入 M30-37 的生产任务后，按真实端到端派发、停机和恢复场景验收 |
| Windows、Android、远端 CI | Mira Maintainers 提交 PR 后运行平台矩阵 |

Linux Debug 全量 **214/214**，兑现与派发两项测试各连续复跑 **25/25**，ASan 定向
**3/3**。严格 clang-tidy、格式、文档、SBOM、平台边界和架构检查通过。日志见
`/tmp/mira-m30-auto-fulfill-recheck-*.log`、`/tmp/mira-m30-auto-fulfill-tidy.log` 和
`/tmp/mira-m30-auto-fulfill-quality.log`。

### 2026-11-25 自动发布待结算目标的 live 完成证据

基线 `e6a46a0`，分支 `feat/m30-memory-systems`。DEC-151 交付 M30-48。派发器先核对已有
持久证据。需要补齐时，从原提交回执确定任务和会话，经宿主当前主体解析调用协调层。
协调层只发布实际成功完成的证据。持久确认后由派发器重新读取证据并结算。

`mira_m30_goal_fulfillment_test` 使用 Runtime、FileEventStore 与 SQLite，覆盖运行中与
失败任务、目标归属和会话不匹配、发布授权恢复、承载库缺失或虚假确认、协调层准入锁
竞争、取消、幂等及重开后的持久证据优先。现有目标存储和派发器测试复验基础行为。

Linux x86_64，GCC 13.3.0，CMake 3.28.3，捆绑 SQLite 3.53.4。复现命令如下。

```bash
cmake --preset debug
cmake --build build/debug -j 10
ctest --test-dir build/debug -j 10 --output-on-failure
ctest --test-dir build/debug --output-on-failure -R '^mira_m30_goal_fulfillment_test$' \
  --repeat until-fail:25
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 4 --target mira_m30_goal_fulfillment_test \
  mira_m30_goal_store_test mira_m30_goal_dispatch_poller_test
ctest --test-dir build/asan -j 3 --output-on-failure \
  -R '^mira_m30_goal_(fulfillment|store|dispatch_poller)_test$'
printf '%s\n' src/interaction/task_completion.cpp src/storage/goal_dispatch_poller.cpp \
  | xargs -P 2 -n 1 clang-tidy -p build/debug --warnings-as-errors='*'
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

| 未执行或待完成 | 负责人及补跑条件 |
| --- | --- |
| 生产自主准入、提交对账及证据写入前丢失 Runtime 的恢复 | Mira Maintainers 与宿主集成者接入持久任务提交与快照后，按 M30-37 复验跨进程任务恢复和兑现 |
| Windows、Android、远端 CI | Mira Maintainers 提交 PR 后运行平台矩阵 |

Linux Debug 全量 **214/214**，兑现测试连续复跑 **25/25**，ASan 定向 **3/3**。
严格 clang-tidy、格式、文档、SBOM、平台边界与架构检查通过。日志见
`/tmp/mira-m30-live-proof-recheck-*.log`、`/tmp/mira-m30-live-proof-tidy.log` 和
`/tmp/mira-m30-live-proof-quality-final.log`。

### 2026-11-25 区分目标首次提交与持久只读对账

基线 `53db56e`，分支 `feat/m30-memory-systems`。DEC-152 交付 M30-49。复用已有派发
准备事务，只在新插入并确认持久化后返回首次准备资格。配置对账回调后，已有准备记录的
目标沿原操作 ID 查询宿主回执，查不到时保留准备身份并继续分页。

`mira_m30_goal_store_test` 覆盖一次性和重复触发的并发准备，验证二者都只产生一次
首次准备资格。`mira_m30_goal_dispatch_poller_test` 模拟宿主准入成功而确认丢失，覆盖
一次性和重复计划重开后的只读对账、既有未确认准备记录、分页继续推进和原回执回填。
兑现测试复验已有任务完成证据和结算接线。

Linux x86_64，GCC 13.3.0，CMake 3.28.3，捆绑 SQLite 3.53.4。复现命令如下。

```bash
cmake --preset debug
cmake --build build/debug -j 10
ctest --test-dir build/debug -j 10 --output-on-failure
ctest --test-dir build/debug --output-on-failure -R '^mira_m30_goal_dispatch_poller_test$' \
  --repeat until-fail:30
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 4 --target mira_m30_goal_fulfillment_test \
  mira_m30_goal_store_test mira_m30_goal_dispatch_poller_test
ctest --test-dir build/asan -j 3 --output-on-failure \
  -R '^mira_m30_goal_(fulfillment|store|dispatch_poller)_test$'
printf '%s\n' src/storage/sqlite_goal_dispatch.cpp src/storage/sqlite_goal_occurrence.cpp \
  src/storage/goal_dispatch_poller.cpp | xargs -P 2 -n 1 clang-tidy -p build/debug --warnings-as-errors='*'
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

| 未执行或待完成 | 负责人及补跑条件 |
| --- | --- |
| 生产自主准入、宿主持久准入结果和不明准备身份的确认 | Mira Maintainers 与宿主集成者接入 M30-37 的真实任务提交台账后，验收停机中断和跨进程对账 |
| Windows、Android、远端 CI | Mira Maintainers 提交 PR 后运行平台矩阵 |

Linux Debug 全量 **214/214**，派发器测试连续复跑 **30/30**，ASan 定向 **3/3**。
严格 clang-tidy、格式、文档、SBOM、平台边界与架构检查通过。日志见
`/tmp/mira-m30-submit-reconcile-recheck-*.log`、`/tmp/mira-m30-submit-reconcile-tidy*.log`
和 `/tmp/mira-m30-submit-reconcile-quality-final.log`。

### 2026-11-25 持久记录并回查任务准入

基线 `4becbb1`，分支 `feat/m30-memory-systems`。DEC-153 交付 M30-50。稳定操作 ID 通过
现有 `TaskSpec` 与 Runtime 命令结果传递。协调层从已生效的提交命令取原任务、会话和
接纳时间，按当前主体归属写入受信任务事件库。重开后可以只凭归属和操作 ID 读取回执。

`mira_m30_goal_fulfillment_test` 使用真实 Runtime、FileEventStore 和 SQLite，覆盖操作
和任务关联、撤权和跨主体隔离、重试、冲突、仅缓冲事件拒绝、原 Runtime 停止后的回查，
以及通过派发器对账回填已确认任务。相关 Runtime 和派发器原用例由全量测试复验。

Linux x86_64，GCC 13.3.0，CMake 3.28.3，捆绑 SQLite 3.53.4。复现命令如下。

```bash
cmake --preset debug
cmake --build build/debug -j 8
ctest --test-dir build/debug -j 10 --output-on-failure
ctest --test-dir build/debug --output-on-failure -R '^mira_m30_goal_fulfillment_test$' \
  --repeat until-fail:25
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 6 --target mira_m30_goal_fulfillment_test mira_m30_goal_dispatch_poller_test
ctest --test-dir build/asan -j 2 --output-on-failure \
  -R '^mira_m30_goal_(fulfillment|dispatch_poller)_test$'
printf '%s\n' src/runtime/runtime.cpp src/interaction/task_admission.cpp \
  | xargs -P 2 -n 1 clang-tidy -p build/debug --warnings-as-errors='*'
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

| 未执行或待完成 | 负责人及补跑条件 |
| --- | --- |
| 生产自主准入和登记前的任务恢复 | Mira Maintainers 与宿主集成者接通 M30-37 的自主准入和可恢复执行边界后，验收进程在命令生效与台账写入之间丢失的情形 |
| Windows、Android、远端 CI | Mira Maintainers 提交 PR 后执行目标平台矩阵 |

Linux Debug 全量 **214/214**，兑现及准入测试连续复跑 **25/25**，ASan 定向 **2/2**。
严格 clang-tidy、格式、文档、SBOM、平台边界与架构检查通过。日志见
`/tmp/mira-m30-admission-final-*.log`、`/tmp/mira-m30-admission-repeat.log`、
`/tmp/mira-m30-admission-asan-*.log`、`/tmp/mira-m30-admission-tidy.log` 和
`/tmp/mira-m30-admission-quality.log`。

### 2026-11-25 在发布任务前确认持久准入回执

基线 `e4d7984`，分支 `feat/m30-memory-systems`。DEC-154 交付 M30-51。宿主可把当前
授权下绑定的记录器随 `SubmitTask` 提交。Runtime 先检查会话，记录器持久确认后才对外
发布任务。持久记录阶段释放 Runtime 记录锁，记录失败通过命令拒绝反馈。

`mira_runtime_lifecycle_test` 检查记录期间候选任务不可见、命令未结算及失败结果。
`mira_m30_goal_fulfillment_test` 使用实际 Runtime、FileEventStore 与 SQLite，覆盖发布前
已能读取同一回执、跨会话拒绝、绑定后过期、仅缓冲写入、重复提交冲突以及新 Runtime
下补记目标派发，覆盖过程中省略原提交后的手动登记。

Linux x86_64，GCC 13.3.0，CMake 3.28.3，捆绑 SQLite 3.53.4。复现命令如下。

```bash
cmake --preset debug
cmake --build build/debug -j 9
ctest --test-dir build/debug -j 10 --output-on-failure
ctest --test-dir build/debug --output-on-failure \
  -R '^mira_(m30_goal_fulfillment|runtime_lifecycle)_test$' --repeat until-fail:25
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 5 --target mira_m30_goal_fulfillment_test mira_runtime_lifecycle_test
ctest --test-dir build/asan -j 2 --output-on-failure \
  -R '^mira_(m30_goal_fulfillment|runtime_lifecycle)_test$'
printf '%s\n' src/runtime/runtime.cpp src/interaction/task_admission.cpp \
  | xargs -P 2 -n 1 clang-tidy -p build/debug --warnings-as-errors='*'
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

| 未执行或待完成 | 负责人及补跑条件 |
| --- | --- |
| 生产自主准入与任务完成证据的恢复 | Mira Maintainers 与宿主集成者接入 M30-37 的自主准入和完成证据持久化后，验收生产任务的跨进程闭环 |
| Windows、Android、远端 CI | Mira Maintainers 提交 PR 后执行目标平台矩阵 |

Linux Debug 全量 **214/214**，Runtime 生命周期和目标兑现测试各连续复跑 **25/25**，
ASan 定向 **2/2**。严格 clang-tidy、格式、文档、SBOM、平台边界与架构检查通过。
日志见 `/tmp/mira-m30-admission-before-recheck-*.log`、`/tmp/mira-m30-admission-before-tidy.log`
和 `/tmp/mira-m30-admission-before-quality-final.log`。

### 2026-11-25 发布成功终态前确认持久完成证据

基线 `c176ef5`，分支 `feat/m30-memory-systems`。DEC-155 为现有 Runtime `CompleteTask`
命令接入任务绑定的记录器。第一次验证请求固定证据时间和因果序号。持久确认成功后才
发布 Runtime 终态。重试使用同一份证据，最终快照保留生效命令的序号。

`mira_runtime_lifecycle_test` 检查记录期间的快照可见性、新增操作拒绝、迟到结果、
确认不明、接管、取消、异常和稳定重试。`mira_m30_goal_fulfillment_test` 使用实际的
Runtime、FileEventStore 和 SQLite 验证写入成功而回执丢失。原 Runtime 退出后，派发器
从持久事件恢复准入并兑现目标。验收流程省略了手动完成证据发布。

Linux x86_64，GCC 13.3.0，CMake 3.28.3，捆绑 SQLite 3.53.4。复现命令如下。

```bash
cmake --preset debug
cmake --build build/debug -j 9
ctest --test-dir build/debug -j 10 --output-on-failure
ctest --test-dir build/debug -j 2 --output-on-failure \
  -R '^mira_(m30_goal_fulfillment|runtime_lifecycle)_test$' --repeat until-fail:25
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 4 --target mira_m30_goal_fulfillment_test mira_runtime_lifecycle_test
ctest --test-dir build/asan -j 2 --output-on-failure \
  -R '^mira_(m30_goal_fulfillment|runtime_lifecycle)_test$'
printf '%s\n' src/runtime/runtime.cpp src/interaction/task_completion.cpp \
  | xargs -P 2 -n 1 clang-tidy -p build/debug --warnings-as-errors='*'
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

| 未执行或待完成 | 负责人及补跑条件 |
| --- | --- |
| 生产自主准入和写入前丢失 Runtime 的恢复 | Mira Maintainers 与宿主集成者接入 M30-37 的自主准入和可恢复执行后，验收提交、执行、重新验证、兑现和重启闭环 |
| Windows、Android、远端 CI | Mira Maintainers 提交 PR 后执行目标平台矩阵 |

Linux Debug 全量 **214/214**，Runtime 生命周期与目标兑现测试各连续通过 **25/25**，
ASan 定向 **2/2**。严格 clang-tidy、格式、文档、SBOM、平台边界与架构检查通过。
日志见 `/tmp/mira-m30-completion-debug-*.log`、`/tmp/mira-m30-completion-asan-*.log`、
`/tmp/mira-m30-completion-tidy-final.log` 和 `/tmp/mira-m30-completion-quality.log`。

<a id="history-record-cursors"></a>

### 2026-11-25 按工作项顺序补齐实施细则和 Record 页进度

基线 `cd8f8b0`，分支 `feat/m30-memory-systems`。M30-01 冻结承诺存储、候选触发、
记忆意图、价值信号和删除后同 scope 新世代的实现边界。验收任务、所有者和依赖见
[计划 §4.1](m30-long-term-memory-integration.md#41-实施细则验收)。执行契约由 DEC-156 承载。

M30-03 的本轮增量修复同一任务向不同获准 scope 写入时共用水位而漏提取的问题。
DEC-157 增加可选的持久页回执。`mira_m30_recording_test` 在真实 FileEventStore
和 SQLite 中验证范围隔离、固定快照续跑、存储重开、擦除屏障以及待审批页保留。

Linux x86_64，GCC 13.3.0，CMake 3.28.3，捆绑 SQLite 3.53.4。复现命令如下。

```bash
cmake --preset debug
cmake --build build/debug -j 9
ctest --test-dir build/debug -j 10 --output-on-failure
ctest --test-dir build/debug --output-on-failure -R '^mira_m30_recording_test$' \
  --repeat until-fail:25
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 4 --target mira_m30_recording_test
ctest --test-dir build/asan --output-on-failure -R '^mira_m30_recording_test$'
printf '%s\n' src/context/memory_agent_jobs.cpp src/context/memory_agent_record.cpp \
  | xargs -P 2 -n 1 clang-tidy -p build/debug --warnings-as-errors='*'
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

| 未执行或待完成 | 负责人及补跑条件 |
| --- | --- |
| 其他类型候选的统一收集和触发 | Mira Maintainers 在 M30-03 补齐其他写入入口的证据回执和候选触发。M30-38 验收默认自动恢复及六类路由 |
| 真实模型、Windows、Android 与远端 CI | Mira Maintainers 提供模型验收环境并提交 PR 后执行目标平台矩阵 |

Linux Debug 全量 **214/214**，`mira_m30_recording_test` 连续复跑 **25/25**，
ASan 定向 **1/1**。严格 clang-tidy、格式、文档、SBOM、平台边界与架构检查通过。
日志见 `/tmp/mira-m30-early-debug-*.log`、`/tmp/mira-m30-early-record-repeat.log`、
`/tmp/mira-m30-early-asan-*.log`、`/tmp/mira-m30-early-tidy.log` 和
`/tmp/mira-m30-early-quality-final.log`。

<a id="history-loop-episodes"></a>

### 2026-11-25 记录实际循环结算及按类型核对候选

基线 `c32ffbd`，分支 `feat/m30-memory-systems`。DEC-158 在 M30-03 交付设备循环
和会话循环结算的 Episode 提取。旧平面设备事件继续兼容，新信封按任务和原事件 ID
校验并去重。持久 Record 页回执同步保存按 `MemoryKind` 归类的处置计数。

`mira_m30_recording_test` 通过真实 ConversationLoop、协调层、FileEventStore 和 SQLite
验证普通问答后无需提取模型即可写入 Episode，并校验证据及分类回执。
`mira_m4_consolidation_test` 验证旧格式、归属不符、非状态事件、失败结果、同序号隔离、
重放及可靠时间缺失。

Linux x86_64，GCC 13.3.0，CMake 3.28.3，捆绑 SQLite 3.53.4。复现命令如下。

```bash
cmake --preset debug
cmake --build build/debug -j 9
ctest --test-dir build/debug -j 10 --output-on-failure
ctest --test-dir build/debug -j 2 --output-on-failure \
  -R '^mira_(m30_recording|m4_consolidation)_test$' --repeat until-fail:25
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 4 --target mira_m30_recording_test mira_m4_consolidation_test
ctest --test-dir build/asan -j 2 --output-on-failure -R '^mira_(m30_recording|m4_consolidation)_test$'
printf '%s\n' src/context/memory_consolidation.cpp src/context/memory_agent_record.cpp \
  src/context/memory_agent_seams.cpp | xargs -P 2 -n 1 clang-tidy -p build/debug --warnings-as-errors='*'
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

| 未执行或待完成 | 负责人及补跑条件 |
| --- | --- |
| 专用 owner 的候选汇集和触发 | Mira Maintainers 完成 M30-03 的各写入入口接线后，核对来源、范围、分类和持久处置回执。M30-38 验收六类自动路由 |
| 真实模型、Windows、Android 与远端 CI | Mira Maintainers 提供模型验收环境并提交 PR 后执行目标平台矩阵 |

Linux Debug 全量 **214/214**，提取与合并测试各连续通过 **25/25**，ASan 定向 **2/2**。
严格 clang-tidy、格式、文档、SBOM、平台边界与架构检查通过。
日志见 `/tmp/mira-m30-loop-debug-*.log`、`/tmp/mira-m30-loop-repeat.log`、
`/tmp/mira-m30-loop-asan-*.log`、`/tmp/mira-m30-loop-tidy.log` 和 `/tmp/mira-m30-loop-quality.log`。

<a id="history-social-attributes"></a>

### 2026-11-25 已归因消息的社交画像候选

基线 `fd51735`，分支 `feat/m30-memory-systems`。DEC-159 在 M30-03 交付从已索引
消息自动推断并提交发言者属性的宿主入口，另提供接纳结构化候选的专用写入方法。两条
路径均复核发言对象、正文摘要和逐字摘录，并返回原 `ConsolidationReport`。

`mira_m30_social_inference_test` 使用真实 FileEventStore、配对社交目录和 SQLite 记忆库，
验证伪造或越界候选、绑定 QQ/B 站账号后的同人召回、重开幂等、同证据冲突、独立来源、
在途取消、擦除及关闭。模型为离线脚本。原目录、画像和擦除恢复测试继续复验。

Linux x86_64，GCC 13.3.0，CMake 3.28.3，捆绑 SQLite 3.53.4。复现命令如下。

```bash
cmake --preset debug
cmake --build build/debug -j 9
ctest --test-dir build/debug -j 10 --output-on-failure
ctest --test-dir build/debug -j 4 --output-on-failure \
  -R '^mira_m30_social_(inference|directory|profile|erasure_recovery)_test$' --repeat until-fail:25
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 4 --target mira_m30_social_inference_test mira_m30_social_profile_test \
  mira_m30_social_erasure_recovery_test
ctest --test-dir build/asan -j 3 --output-on-failure \
  -R '^mira_m30_social_(inference|profile|erasure_recovery)_test$'
printf '%s\n' src/context/social_mention_extraction.cpp src/storage/social_message_inference.cpp \
  src/storage/sqlite_social_directory.cpp \
  | xargs -P 3 -n 1 clang-tidy -p build/debug --warnings-as-errors='*'
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

| 未执行或待完成 | 负责人及补跑条件 |
| --- | --- |
| 生产宿主统一触发和其他专用候选汇集 | Mira Maintainers 和宿主集成者在 M30-03 接好生产消息触发及其他候选入口后验收全链路。跨账号同人推断及关系候选继续由 M30-36 验收 |
| 真实模型、Windows、Android 与远端 CI | Mira Maintainers 提供模型验收环境并提交 PR 后执行目标平台矩阵 |

Linux Debug 全量 **214/214**，四项社交测试各连续通过 **25/25**，ASan 定向 **3/3**。
严格 clang-tidy、格式、文档、SBOM、平台边界与架构检查通过。日志见
`/tmp/mira-m30-social-candidate-final-debug-*.log`、`/tmp/mira-m30-social-candidate-final-repeat.log`、
`/tmp/mira-m30-social-candidate-final-asan-*.log`、`/tmp/mira-m30-social-candidate-final-tidy.log` 和
`/tmp/mira-m30-social-candidate-final-quality.log`。

<a id="history-social-relations"></a>

### 2026-11-25 已归因消息的有向社交关系

基线 `f31d407`，分支 `feat/m30-memory-systems`。DEC-160 在 M30-03 交付从当前发言、
逐字引文和同环境唯一别名提出有向关系的宿主入口。属性与关系共用写入前复核、擦除
串行与合并管线。报告保留歧义与缺失候选，并将已解析候选交给原管线。

`mira_m30_social_inference_test` 使用离线模型、真实 FileEventStore 和配对 SQLite
存储，验证两种方向、伪造原文、合成群聊中的同名及跨环境别名、重复提交、写入前
别名变更与关系另一端擦除。原目录、关系和联合擦除测试继续复验。

Linux x86_64，GCC 13.3.0，CMake 3.28.3，捆绑 SQLite 3.53.4。复现命令如下。

```bash
cmake --preset debug
cmake --build build/debug -j 9
ctest --test-dir build/debug -j 10 --output-on-failure
ctest --test-dir build/debug -j 4 --output-on-failure \
  -R '^mira_m30_social_(inference|directory|relationship|erasure_recovery)_test$' --repeat until-fail:25
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 4 --target mira_m30_social_inference_test mira_m30_social_relationship_test \
  mira_m30_social_erasure_recovery_test
ctest --test-dir build/asan -j 3 --output-on-failure \
  -R '^mira_m30_social_(inference|relationship|erasure_recovery)_test$'
printf '%s\n' src/context/social_mention_extraction.cpp src/storage/social_message_inference.cpp \
  src/storage/sqlite_social_directory.cpp \
  | xargs -P 3 -n 1 clang-tidy -p build/debug --warnings-as-errors='*'
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

| 未执行或待完成 | 负责人及补跑条件 |
| --- | --- |
| 生产统一触发及其他专用候选入口 | Mira Maintainers 和宿主集成者在 M30-03 接通生产消息、世界和技能候选后验收。代词或前序引用关系及跨来源同人推断由 M30-36 验收 |
| 真实模型、Windows、Android 与远端 CI | Mira Maintainers 提供模型验收环境并提交 PR 后执行目标平台矩阵 |

Linux Debug 全量 **214/214**，四项社交测试各连续通过 **25/25**，ASan 定向 **3/3**。
严格 clang-tidy、格式、文档、SBOM、平台边界与架构检查通过。日志见
`/tmp/mira-m30-relations-final-debug-*.log`、`/tmp/mira-m30-relations-final-repeat.log`、
`/tmp/mira-m30-relations-final-asan-*.log`、`/tmp/mira-m30-relations-final-tidy.log` 和
`/tmp/mira-m30-relations-final-quality.log`。

<a id="history-social-references"></a>

### 2026-11-25 前序发言与关系双证据

基线 `f1228b3`，分支 `feat/m30-memory-systems`。DEC-161 为 M30-03 的关系候选入口
增加同会话前序发言归因，供 M30-36 复用。自动提取使用原 `Executor` 作业与有界语境，
目录复核原发言、前序来源和锁内证据快照。记忆文档 1.7 保存主张和归因事件，SQLite
复用已有 provenance 索引。

`mira_m30_social_inference_test` 使用离线模型、FileEventStore 和配对 SQLite 验证代词归因、
当前行和跨会话引用拒绝、两条来源证据、证据变更冲突、在途擦除、幂等重试和双端擦除。
`mira_m30_social_relationship_test` 复验旧文档读取、证据形态及原有有向关系契约。

Linux x86_64，GCC 13.3.0，CMake 3.28.3，捆绑 SQLite 3.53.4。复现命令如下。

```bash
cmake --preset debug
cmake --build build/debug -j 9
ctest --test-dir build/debug -j 10 --output-on-failure
ctest --test-dir build/debug -j 4 --output-on-failure \
  -R '^mira_m30_social_(inference|directory|relationship|erasure_recovery)_test$' --repeat until-fail:25
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 4 --target mira_m30_social_inference_test mira_m30_social_relationship_test \
  mira_m30_social_erasure_recovery_test
ctest --test-dir build/asan -j 3 --output-on-failure \
  -R '^mira_m30_social_(inference|relationship|erasure_recovery)_test$'
printf '%s\n' src/context/social_profile.cpp src/context/social_mention_extraction.cpp \
  src/storage/social_message_inference.cpp \
  | xargs -P 3 -n 1 clang-tidy -p build/debug --warnings-as-errors='*'
cmake --build build/debug --target format-check docs-check sbom-check \
  platform-boundary-check architecture-check
git diff --check
```

| 未执行或待完成 | 负责人及补跑条件 |
| --- | --- |
| 生产消息触发、其他候选入口、跨来源同人推断 | Mira Maintainers 与宿主集成者在 M30-03 / M30-36 接好生产接线后，以合成多来源和线上授权场景验收 |
| 真实模型、Windows、Android 和远端 CI | Mira Maintainers 提供模型验收环境并提交 PR 后执行目标平台矩阵 |

Linux Debug 全量 **214/214**，四项社交测试各连续通过 **25/25**，ASan 定向 **3/3**。
严格 clang-tidy、格式、文档、SBOM、平台边界与架构检查通过。日志见
`/tmp/mira-m30-reference-final-debug-*.log`、`/tmp/mira-m30-reference-final-repeat.log`、
`/tmp/mira-m30-reference-asan-*.log`、`/tmp/mira-m30-reference-final-tidy.log` 和
`/tmp/mira-m30-reference-final-quality.log`。

<a id="history-verified-world-recording"></a>

### 2026-11-26 从验证事件记录世界观察

基线 `27c0b1e`，分支 `feat/m30-memory-systems`。M30-03 按
[DEC-162](../decisions/DEC-162-verified-world-fact-recording.md) 接通类型化世界事实写入。
测试通过生产者 `VerifiedFactPublisher` 生成验证事件，再由宿主入口从 FileEventStore
取证并写入 SQLite。覆盖候选处置、同租户错误 scope、跨租户拒绝、错误事实键及事件定位、
世代不符、截止与提交前取消、重开幂等、擦除后拒绝失效来源，以及租约释放。

```bash
cmake --build build/debug -j 8
ctest --test-dir build/debug -j 10 --output-on-failure
ctest --test-dir build/debug --output-on-failure -R '^mira_m30_world_fact_test$' --repeat until-fail:15
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 3 --target mira_m30_world_fact_test
ctest --test-dir build/asan --output-on-failure -R '^mira_m30_world_fact_test$'
clang-tidy -p build/debug --warnings-as-errors='*' src/context/world_fact_recording.cpp
cmake --build build/debug --target format-check docs-check sbom-check platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量 **214/214**，世界事实定向重复通过 **15/15**，ASan 定向 **1/1**。
严格 clang-tidy、格式、文档、SBOM、平台边界和架构检查通过。日志见
`/tmp/mira-m30-world-record-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 生产宿主的事件选择、租约和自动消费 | Mira Maintainers 与宿主集成者在 M30-38 接通生产事件和当前授权后，以重启、撤权和擦除并发场景验收 |
| Windows、Android、远端 CI 和真实宿主 | Mira Maintainers 在推送被测版本并具备对应环境后，按第 3 节矩阵补跑 |

<a id="history-skill-hint-candidate-report"></a>

### 2026-11-26 技能提示候选处置报告

基线 `2e753aa`，分支 `feat/m30-memory-systems`。M30-03 按
[DEC-163](../decisions/DEC-163-skill-hint-candidate-report.md) 把成功技能调用的
`SkillHint` 写入接入标准候选报告。测试通过实际技能调用和 SQLite 验证候选分类、首次写入、
策略拒绝、截止后跳过授权、提交前取消、幂等重放、擦除后无记录回灌及旧回执兼容。
为满足文件规模预算，将测试的 `--report` 生成逻辑移到独立编译单元，拆分前后输出逐字节一致。

```bash
cmake --build build/debug -j 8
ctest --test-dir build/debug -j 10 --output-on-failure
ctest --test-dir build/debug --output-on-failure -R '^mira_m7_tool_runtime_skill_test$' --repeat until-fail:15
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 3 --target mira_m7_tool_runtime_skill_test
ctest --test-dir build/asan --output-on-failure -R '^mira_m7_tool_runtime_skill_test$'
clang-tidy -p build/debug --warnings-as-errors='*' src/workflow/workflow_skill_hint.cpp
cmake --build build/debug --target format-check docs-check sbom-check platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **214/214**，定向重复 **15/15**，ASan 定向 **1/1**。严格
clang-tidy、格式、文档、SBOM、平台边界和架构检查通过。日志见
`/tmp/mira-m30-skill-candidate-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 从生产技能结算触发候选处理及跨重启消费 | Mira Maintainers 与宿主集成者在 M30-38 接通持久技能来源消费后，运行重开、换版、撤权和擦除重放用例 |
| Windows、Android、完整远端 CI 和真实宿主 | Mira Maintainers 在推送被测版本并具备对应环境后，按第 3 节矩阵补跑 |

<a id="history-evidenced-commitments"></a>

### 2026-11-26 从终答证据接纳一次性承诺

基线 `045c31c`，分支 `feat/m30-memory-systems`。M30-03 按
[DEC-164](../decisions/DEC-164-evidenced-conversation-commitments.md) 接通一次性承诺证据。
实际 `ConversationLoop` 运行产生终答和结算，FileEventStore 持久保存引用，SQLite 记录
承诺并通过到期索引读取。回归覆盖失败结算和错误事件引用拒绝、任务世代不符、原文不匹配、
来源撤权、提交前取消、目标库独立拒绝、重复结算与重开幂等、变更冲突及擦除后重放。

```bash
cmake --build build/debug -j 8
ctest --test-dir build/debug -j 10 --output-on-failure
ctest --test-dir build/debug --output-on-failure -R '^mira_m30_goal_store_test$' --repeat until-fail:15
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 3 --target mira_m30_goal_store_test
ctest --test-dir build/asan --output-on-failure -R '^mira_m30_goal_store_test$'
printf '%s\n' src/model/conversation_loop.cpp src/storage/goal_commitment_recording.cpp src/storage/sqlite_goal_store.cpp \
  | xargs -P 3 -n 1 clang-tidy -p build/debug --warnings-as-errors='*'
cmake --build build/debug --target format-check docs-check sbom-check platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **214/214**，目标库定向重复 **15/15**，ASan 定向 **1/1**。
严格 clang-tidy、格式、文档、SBOM、平台边界和架构检查通过。日志见
`/tmp/mira-m30-commitment-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 生产自动提取和消费、到期执行 | Mira Maintainers 与宿主集成者在 M30-38 接通结算消费，按原文语料验收承诺与期限解释。在 M30-37 连通已授权的到期派发、进程恢复与兑现 |
| Windows、Android、完整远端 CI 和真实宿主 | Mira Maintainers 在推送被测版本并具备对应环境后，按第 3 节矩阵补跑 |

<a id="history-batched-commitments"></a>

### 2026-11-26 批量接纳同一终答的承诺

基线 `a42c8f7`，分支 `feat/m30-memory-systems`。M30-03 按
[DEC-165](../decisions/DEC-165-batched-conversation-commitments.md) 接纳同一终答中的多项
一次性承诺。回归从实际会话结算和 SQLite 验证非原文提交顺序、首项沿用单项身份、重复
摘录定位、区间重叠拒绝、批次上限、逐项目标授权、超配额整批回滚、独立到期索引、重开
幂等和擦除屏障。

```bash
cmake --build build/debug -j 8
ctest --test-dir build/debug -j 10 --output-on-failure
ctest --test-dir build/debug --output-on-failure -R '^mira_m30_goal_store_test$' --repeat until-fail:15
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 3 --target mira_m30_goal_store_test
ctest --test-dir build/asan --output-on-failure -R '^mira_m30_goal_store_test$'
printf '%s\n' src/storage/goal_commitment_recording.cpp src/storage/sqlite_goal_store.cpp \
  | xargs -P 2 -n 1 clang-tidy -p build/debug --warnings-as-errors='*'
cmake --build build/debug --target format-check docs-check sbom-check platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **214/214**，目标库定向重复 **15/15**，ASan 定向 **1/1**。
严格 clang-tidy、格式、文档、SBOM、平台边界和架构检查通过。日志见
`/tmp/mira-m30-batched-commitment-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 生产的多承诺提取与跨重启消费 | Mira Maintainers 与宿主集成者在 M30-38 接通结算消费后，验证稳定排序、失败重试和擦除后重放。到期执行由 M30-37 联验 |
| Windows、Android、完整远端 CI 和真实宿主 | Mira Maintainers 在推送被测版本并具备对应环境后，按第 3 节矩阵补跑 |

<a id="history-recurring-commitment"></a>

### 2026-11-26 从终答证据接纳重复计划

基线 `0618c33`，分支 `feat/m30-memory-systems`。M30-03 按
[DEC-166](../decisions/DEC-166-evidenced-recurring-plan-recording.md) 在现有目标库接纳来自
已结算终答的重复计划。新增测试走实际 `ConversationLoop`、FileEventStore 和 SQLite。
覆盖固定间隔、日历快照、来源与计划资源权限、错误摘录、到期索引、触发推进后重开重放、
定义冲突、取消与擦除屏障，以及与同一终答的一次性承诺共存。

```bash
cmake --build build/debug -j 8
ctest --test-dir build/debug -j 10 --output-on-failure
ctest --test-dir build/debug --output-on-failure -R '^mira_m30_recurring_commitment_test$' --repeat until-fail:15
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 3 --target mira_m30_recurring_commitment_test mira_m30_goal_store_test
ctest --test-dir build/asan -j 2 --output-on-failure -R '^mira_m30_(recurring_commitment|goal_store)_test$'
printf '%s\n' src/storage/goal_commitment_recording.cpp src/storage/sqlite_goal_store.cpp \
  | xargs -P 2 -n 1 clang-tidy -p build/debug --warnings-as-errors='*'
cmake --build build/debug --target format-check docs-check sbom-check platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **215/215**，重复计划定向重复 **15/15**，ASan 定向 **2/2**。
严格 clang-tidy、格式、文档、SBOM、平台边界和架构检查通过。日志见
`/tmp/mira-m30-recurring-commitment-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 生产环境的重复计划提取、规则供给及自动执行 | Mira Maintainers 与宿主集成者在 M30-38 接入结算与时区供给后，验证自然语言规则解释及跨重启消费。到期执行与任务恢复按 M30-37 联验 |
| Windows、Android、完整远端 CI 和真实宿主 | Mira Maintainers 在推送被测版本并具备对应环境后，按第 3 节矩阵补跑 |

<a id="history-persona-suggestions"></a>

### 2026-11-26 从用户消息提交待审人格建议

基线 `41c75e3`，分支 `feat/m30-memory-systems`。M30-03 按
[DEC-167](../decisions/DEC-167-evidenced-agent-persona-suggestions.md) 接通已记录用户原文
到宿主待审接收器。测试走实际 `ConversationLoop` 和 FileEventStore，使用测试接收器
核对基准版本、建议身份及回执。覆盖重复摘录定位、UTF-8 区间、错误归属、任务世代、
摘要不符、指令形态拒绝、撤权、取消、交付前换版、日志重开后的原 ID 重放，以及生效
人格仍由宿主管理。

```bash
cmake --build build/debug -j 8
ctest --test-dir build/debug -j 10 --output-on-failure
ctest --test-dir build/debug --output-on-failure -R '^mira_m30_persona_test$' --repeat until-fail:15
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DMIRA_ENABLE_ASAN=ON -DMIRA_BUILD_TESTS=ON
cmake --build build/asan -j 3 --target mira_m30_persona_test
ctest --test-dir build/asan --output-on-failure -R '^mira_m30_persona_test$'
clang-tidy -p build/debug --warnings-as-errors='*' src/model/agent_persona_suggestion.cpp
cmake --build build/debug --target format-check docs-check sbom-check platform-boundary-check architecture-check
git diff --check
```

Linux Debug 全量通过 **215/215**，人格定向重复 **15/15**，ASan 定向 **1/1**。严格
clang-tidy、格式、文档、SBOM、平台边界和架构检查通过。日志见
`/tmp/mira-m30-persona-suggestion-*.log`。

| 待验证 | 负责人及补跑条件 |
| --- | --- |
| 宿主持久待审接收器与生产触发 | Mira Maintainers 与宿主集成者在接通待审队列及 M30-38 自动提取后，验证接收器重开、授权变动、来源清理和审查前基准版本复核 |
| Windows、Android、完整远端 CI 和真实宿主 | Mira Maintainers 在推送被测版本并具备对应环境后，按第 3 节矩阵补跑 |

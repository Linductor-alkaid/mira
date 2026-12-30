# M30 六类记忆体系

> 状态：Active（契约冻结，实施状态见 M30）
> 版本：1.26
> 更新日期：2026-12-21
> 历史范围：下文的宿主人格目录、送审和网关注入已由 [B05-02b-2a](../plans/b05-memory.md) 删除。现行自我记忆见 [DEC-298](../decisions/DEC-298-memory-continuity.md)。
> 负责人：Mira Maintainers
> 决策：[DEC-119](../decisions/DEC-119-six-memory-systems.md)、
> [DEC-120](../decisions/DEC-120-agent-persona-admission.md)、
> [DEC-121](../decisions/DEC-121-indexed-event-slices.md)、
> [DEC-122](../decisions/DEC-122-durable-conversation-index.md)、
> [DEC-123](../decisions/DEC-123-social-identity-directory.md)、
> [DEC-124](../decisions/DEC-124-social-attribute-assertions.md)、
> [DEC-125](../decisions/DEC-125-social-relationship-assertions.md)、
> [DEC-126](../decisions/DEC-126-social-erasure-recovery.md)、
> [DEC-127](../decisions/DEC-127-world-fact-address-and-freshness.md)、
> [DEC-128](../decisions/DEC-128-navigation-world-fact-refresh.md)、
> [DEC-129](../decisions/DEC-129-durable-goals-and-commitments.md)、
> [DEC-130](../decisions/DEC-130-durable-recurring-goal-plans.md)、
> [DEC-131](../decisions/DEC-131-goal-corrections-and-reminder-receipts.md)、
> [DEC-132](../decisions/DEC-132-calendar-goal-plans.md)、
> [DEC-133](../decisions/DEC-133-goal-store-live-authorization.md)、
> [DEC-134](../decisions/DEC-134-current-skill-procedure-recall.md)、
> [DEC-135](../decisions/DEC-135-scoped-skill-procedure-writes.md)、
> [DEC-136](../decisions/DEC-136-exact-recovery-lesson-recall.md)、
> [DEC-137](../decisions/DEC-137-exact-recovery-during-escalation.md)、
> [DEC-138](../decisions/DEC-138-evidenced-skill-hints.md)、
> [DEC-139](../decisions/DEC-139-environment-scoped-skill-memory.md)、
> [DEC-140](../decisions/DEC-140-source-account-identity.md)、
> [DEC-142](../decisions/DEC-142-social-message-evidence.md)、
> [DEC-143](../decisions/DEC-143-social-message-references.md)、
> [DEC-144](../decisions/DEC-144-social-mention-extraction.md)、
> [DEC-145](../decisions/DEC-145-durable-goal-dispatch-receipts.md)、
> [DEC-146](../decisions/DEC-146-goal-dispatch-polling.md)

持续工作需要身份连续性、经历查证、对象关系、环境认知、待办恢复和能力复用。
六类分别规定权威来源、写入时机、可用查询键、可见范围与变更传播。
普通用户偏好继续使用 Preference，按其主体、适用范围与来源查询。它可以作为
用户画像上的一个有来源属性供给，Agent 的人格由宿主配置提供。
召回的偏好属于可选参考。Mira 可结合自身目标、已接下的承诺和当前工作判断是否采纳。
模型可见的归属及验证级别见 [DEC-185](../decisions/DEC-185-advisory-preference-recall.md)。

| 类别 | 权威源与写入 | 索引与读取 | 纠正、失效与验证 |
| --- | --- | --- | --- |
| 人格 | 宿主的版本化 Agent 配置。授权维护者更新身份、语气和角色约定。聊天推断只能提出候选。 | 按租户、Agent ID 与生效版本加载获准配置，由宿主形成角色约束。 | 替换配置使依赖旧版本的待发送投影失效。验收重载、回滚和历史文本无指令权。 |
| 事件记忆 | EventStore 接纳原始事件。结算后按提交水位提炼 Episode 或会话片段，记录来源事件和结果。 | 按授权 Task/Session、时间、事件类型和 ID 查证。关键词找相关片段，语义索引适用于单独的派生摘要。 | 按来源去重。删除影响记录、摘要、索引和在途结果。验收重开、重复提交和旧记录不会回灌。 |
| 社交对象画像 | 受授权的稳定对象 ID 和字段级断言。自述、用户确认与推断保留各自证据。关系有独立端点、来源和有效期。 | 在授权社交环境内按对象 ID 及别名解析，再按属性和时间查。相似度用于候选排序。 | 同名有歧义时由宿主澄清；跨域关联需要显式授权和身份依据。验收撤权后缓存和派生索引失效。 |
| 世界模型记忆 | 观察和可验证结果维护 EnvironmentFact/ApplicationFact 与 AppModel。当前会话的 WorldState 随观察推进。 | 按稳定环境、实体、属性和有效时间读取；环境可指工作区、设备、应用或社交空间。 | 观察缺失、版本变化或事实到期触发重新核验。验收同名环境隔离及旧状态无法直接触发动作。 |
| 目标记忆 | 任务、承诺及重复计划由确定性 owner 接纳，使用稳定 ID、状态、期限、下次触发、授权和去重身份。 | 按归属、未完成状态及到期时间读取，语义召回提供背景。执行前核对部署授权与当前目标版本。 | 重启恢复未完成状态，按去重身份处理到期；变更、取消和兑现优先于历史文本。到期派发见 M30-37，主动输出与打断预算见 M33。 |
| 技能记忆 | 可执行 Skill、工具、Workflow 本体来自注册表和发布目录。验证结果按任务与资产版本沉淀 Procedure、SkillHint 或 RecoveryLesson。 | 按能力、环境、适用版本、前置条件和失败签名找候选；从当前已授权注册表解析实际执行入口。 | 发布、撤回或换版本使旧执行索引失效，旧经验可带版本解释。验收已撤回能力无法调用。 |

CLI 的一次性承诺由 Mira 在对话任务中选择，宿主以耐久终答验证选择，再提交给目标库。
后续会话按归属读取待处理承诺。选择、当前任务结算和到期派发是不同的阶段。
见 [DEC-268](../decisions/DEC-268-record-cli-agent-selected-commitments.md)。到期后，CLI 从
原派发的持久事件判断能否重新评估。输出前记录交付边界，输出成功后记录交付回执，重启时先对账
已完成的交付。见 [DEC-269](../decisions/DEC-269-restart-interrupted-commitment-evaluation.md)。

## 提交、检索和恢复

宿主绑定当前 Principal、tenant、Task、Session 和精确 allowlist。分类和对象匹配均
在 ACL 内收窄候选。一条已提交事件可以派生多个知识候选，各类按自己的写入门槛、
来源与有效期校验，再提交到既有 Memory 写入管线。目标和配置类的状态变更由对应
owner 处理，候选摘要仅可引用其已提交版本。

授权宿主汇总六类入口回执时，实际写入、未变更、待审批、拒绝、未解析和截断分别计数。
幂等重放可在未变更或待审批条目中核对，入口失败独立于候选处置。汇总输出保持调用顺序，
证据和版本仍由各自的所有者返回。见 [DEC-178](../decisions/DEC-178-memory-recording-receipts.md)。

已归类候选可以在一个获准的宿主作业内按顺序交给各所有者。批处理保留各条目的原始回执，
遇到取消或截止保留已处理前缀。证据绑定、审批、版本校验和写入事务仍位于对应所有者。
见 [DEC-179](../decisions/DEC-179-memory-recording-batches.md)。

每类独立生成有界候选，按组分配记录和文本预算，再交 Gateway 计入完整请求预算。
有确定性键的读取优先走结构化匹配。专用索引是可重建投影，其更新身份包含来源、水位
和版本。重建时应用删除与撤权屏障。工件正文继续通过引用读取，按既有规则脱敏和计量。

索引的前导键跟随各自的授权与读取边界。事件索引以 Session、事件类型、时间和序列
支持分页，任务通过稳定关联索引读取。画像以授权环境和对象 ID 查字段，别名索引
返回有界候选。世界事实以环境、实体和属性查有效区间，并保留记录时间。目标的主键
由租户、用户和目标 ID 绑定，按归属、未完成状态及下一次到期顺序读取。重复计划的一次触发
以计划 ID、版本及计划触发时间去重，恢复仅恢复待办状态。技能经验按资产 ID、版本
与环境索引，能力词和失败签名用于寻找相关候选。人格配置由宿主以 Agent ID 和版本
管理，Gateway 依请求绑定的配置版本复核。

记录的保留期沿已有类型策略。活跃任务和未兑现承诺进入受配额保护的状态集合。
画像撤权、环境或资产撤回通过对应 owner 使依赖投影失效。M31 按类别计量派生索引、
工件与版本所用空间，并处理回收。

首个增量按宿主配置用现有 MemoryKind 为事件、世界事实、技能经验（以及可选的用户
偏好）配置召回组。同一工作内的首查与模型追加查询都留在这些组和原 allowlist 内。
每组文本和记录总量独立封顶，累积结果去重，Gateway 按组分别准入。宿主可为偏好配置独立
的首查组，在已获准的当前 User scope 内读取活跃偏好，使回答语言、风格等偏好能随普通请求
供模型参考。其余类别按 M30 工作项逐步交付。

M30-11 由宿主加载并激活版本化人格目录。任务绑定解析器供给租户、Agent 的当前配置
和授权探针，Gateway 将其作为受预算保护的宿主指令。人格身份和激活快照由目录维护；
快照在重新激活历史版本时仍以本次激活为准。回放记录只提供提示摘要，产品配置文件由
宿主负责。此方案已撤销，见[自我记忆](../api/model-agent-loop.md#mira-自我记忆)。

M30-03 为宿主提供带用户原文证据的人格候选。入口按原任务绑定复核 Agent 和当前版本，
将版本摘要、来源位置及稳定 ID 交给宿主待审接收器。已提交的人格配置仍经 M30-11 的
宿主管理入口进入 Gateway。见 [DEC-167](../decisions/DEC-167-evidenced-agent-persona-suggestions.md)。

M30-17 提供事件切片作为事件片段的取证入口。现有日志在重开时重建 Session/Task/type
索引。已授权的 Record 按 task 读取并保存扫描水位，同轮分页固定上界，墙钟范围
在有界扫描内验证。M30-12 接通 SQLite 会话片段与 FTS5。宿主按固定来源水位重建
整个有界会话前缀。作用域授权、正文检查、片段与索引事务，以及重放擦除屏障沿 DEC-122。
M30-39 在交互结算后自动推进至多八个同一快照的 Record 页。每页沿原合并管线提交，
同一任务向不同获准范围提取时使用独立水位。宿主可启用持久页回执，在相同绑定下恢复
固定快照。六类专用候选可按 M30-03 统一汇集，持久事件触发及自动恢复归 M30-38。
见 [DEC-141](../decisions/DEC-141-automatic-record-pages.md) 与 [DEC-157](../decisions/DEC-157-scoped-durable-record-pages.md)。

普通会话回答和设备任务完成可从实际循环结算事件进入 Episode 的确定性提取。结果
由相同合并管线校验和写入，以原事件 ID 区分不同会话中的同序号事件。持久页回执按
类型保留候选处置的计数。见 [DEC-158](../decisions/DEC-158-loop-settlement-memory.md)。

[DEC-270](../decisions/DEC-270-context-time-annotations.md) 在模型请求里提供一个当前时钟。
持久会话片段保留原发言时间，召回块保留有时间属性的条目位置。Gateway 选定上下文以后，按五分钟
间隔分别合并消息和记忆的标注。原始事件保留精确时间。CLI 对旧片段核对原始事件，取不到时间时省略标注。

M30-18 接通社交身份目录。版本化别名按租户与经授权的社交环境共同索引，返回确定性
候选及歧义。对象和环境擦除保存持久屏障。M30-19 将字段断言提交给现有 IMemory，按
环境内对象 ID 与精确字段预过滤，再按有效时间和记录时间读取。每条断言保留一份来源事件，
同一字段可同时持有自述、用户确认和推断。字段与来源经宿主校验，自动模型提取不能创建
这类记录。M30-20 以独立有向对象对 scope 保存关系断言，按谓词、有效时点和记录时点
查询。对象擦除用两端索引在同一记忆库内清理出入关系，待擦除端点封闭相关读取与写入。
M30-21 为目录和记忆库保存配对及擦除意图。目录先持久关闭对象或环境，记忆清理确认后
结算意图。重开须先恢复未结算擦除。运行时的授权和撤权联动仍归 M30-13。

M30-35 通过消息来源和不透明账号 ID 精确解析当前交谈对象。已核验的多个来源账号可以
绑定同一对象并按账号召回画像字段。同名别名仍保留歧义。跨来源推断、指代归因及自动
画像更新见 [M30 自动记忆设计输入](m30-memory-automation-references.md)。

M30-40 从已持久化的会话事件建立消息与发言者关联，保存来源账号和原事件摘要。
精确会话查询提供有界证据，账号接纳与证据提交同事务，擦除后的旧消息无法重新归因。
CLI 默认对话从 `UserMessageInjected` 登记发言者，跨会话继续使用同一受信账号绑定。
Mira 选择保留偏好且答复成功后，画像写入复用已登记的事件位置。
见[消息证据 API](../api/durable-memory-host.md#索引社交消息证据)。

M30-36 的 CLI 路径允许 Mira 从本轮发言选留一条关系报告。宿主区分报告者与关系两端，用所属
主体的目录绑定发言者、Mira 和具名对象。持久报告带上发言事件、记录时间和所报告的状态，仍标为
未经证实。Mira 根据本轮需要主动查询精确对象对，或用一个已知对象、谓词和方向查询相关邻居。
交流偏好按当前发言者和具体字段查询。
匹配结果作为低优先级记忆候选进入后续 Gateway 请求。Mira 可用同会话历史解析代词。跨轮关系写入
同时保留本轮发言和较早的用户发言，供后续核对。共同导师推断比对两个入向导师关系的稳定对象标识。
同一关系按来源保留各自最新状态，互相矛盾的报告作为一组提供。共同导师推断要求两段关系均有持续
报告，并且各自的最新有效来源状态中没有结束报告。带明确生效日的报告区分报告时间和关系状态
生效时间。Mira 可按需查询精确对象对在指定日期的关系状态，回看时仍保留各来源的独立意见。
见 [DEC-273](../decisions/DEC-273-cli-social-relationship-memory.md) 和
[DEC-274](../decisions/DEC-274-on-demand-social-memory-in-cli.md)、
[DEC-275](../decisions/DEC-275-social-relationship-neighbor-recall.md)、
[DEC-276](../decisions/DEC-276-cli-social-relationship-coreference.md)、
[DEC-277](../decisions/DEC-277-cli-shared-mentor-evidence.md)、
[DEC-278](../decisions/DEC-278-cli-social-relationship-reporters.md)、
[DEC-279](../decisions/DEC-279-cli-social-relationship-effective-dates.md)。

外部普通对话沿用宿主授予的入站账号和轮次身份。已接纳消息可在请求模型前独立归因。
没有 Mira 原生输入事件时，宿主登记原文事件并取得定位。模型选择保留画像或关系时复用该来源。
Mirage 的同用户 IPC 路径使用本地账号绑定和实际生效的记忆 Session。
见 [DEC-280](../decisions/DEC-280-external-dialog-speaker-evidence.md)。

[DEC-281](../decisions/DEC-281-shared-dialog-relationship-memory.md) 将 CLI 的关系工具和结算逻辑提取到
`DialogRelationships`。宿主在同一个受管轮次中持有选择、归因回执和按需召回快照。成功回答后复核
并提交已选报告。召回得到的证据、时间和记录版本只在对应轮次交给 Gateway。Mirage 的隔离 IPC
服务使用两个普通对话工具验证第三方关系和当前发言者与 Mira 的关系入口。

M30-41 从同一会话证据读取当前发言者，并将显式账号提及、早期引用消息和正文别名
分别关联到证据或候选。别名保留同名歧义，已擦除的引用失效。见
[参与者解析 API](../api/durable-memory-host.md#解析当前发言者和引用对象)。

M30-42 使用经核对的当前消息与有界会话历史自动提取正文引用。模型给出原文片段和
可选前序行号，目录返回别名候选或发言证据。处置保留模型推断来源，推断期间被擦除的
消息会使结果失效。见[正文引用提取 API](../api/durable-memory-host.md#自动提取正文中的对象引用)。

已索引的发言可进入专用画像属性提取。配对目录为候选绑定发言对象，复核字段、原文字面
和消息摘要后，按推断等级交给原记忆合并管线。宿主可提供自定义字段说明及字面值前缀。
说明发送给模型，前缀由本地对照消息正文。宿主可按已绑定的来源账号召回同一画像。
见[画像提取 API](../api/durable-memory-host.md#从已索引消息推断并记录画像字段)。

同一消息的关系候选携带方向、原文摘录与另一端的指称。目录通过唯一别名或同会话前序
消息的发言者确定另一端。前序发言与当前主张的证据可一同查证。报告保留未解析位置和
已解析候选的处置。写入前复核语境和目录归因，双端擦除覆盖关系及证据关联。
见[关系提取 API](../api/durable-memory-host.md#从已索引消息推断有向关系)。

提及、属性和关系的模型提议均按原始数组行返回处置和原因，每批检查前八行并报告超出
数量。无效提议只影响自身，其余候选继续依照目录、原文、来源授权及合并策略处理。
整份模型响应无法解析或入库条件失效时返回错误。见
[DEC-176](../decisions/DEC-176-social-claim-row-results.md)。

M30-22 以独立环境和应用 scope 保存世界观察。实体和属性在精确 scope 内索引。读取先
选择对应时点的最新已知观察，再核对有效区间。缺失、过期或歧义返回重新观察信号，旧观察
保持可按历史时点查证。M30-23 将信号接入 WorkflowRuntime 的 Navigate 入口。
安装时的 AppModel 内容摘要参与应用 scope，进程内的安装世代约束计划与派发。
失效的事实或不一致的读屏快照触发新观察，再按该观察规划，派发前复核当前授权。

宿主可按固定映射将已持久化的环境或应用验证事件转为世界观察。来源类型、租户、任务世代
及事实键都匹配时，由已有写入管线处理并返回候选处置。正文及有效区间沿用已验证事实，
观察的 provenance 指向验证事件。写入受宿主租约约束。见
[DEC-162](../decisions/DEC-162-verified-world-fact-recording.md)。

宿主可按已授权的会话和事实映射消费一页验证事件，逐条以事件携带的原任务和世代复核
写入租约。会话游标在整页成功后提交，重开后续跑，观察继续使用原事件身份。
见 [DEC-226](../decisions/DEC-226-session-world-fact-consumption.md)。

参考宿主通过已有 Kairo 周期恢复设施持续推进会话，每轮刷新读取授权并最多推进一页。宿主
在关闭原事件库和世界存储前排空推进器。见 [DEC-227](../decisions/DEC-227-periodic-world-fact-consumption.md)。

集成宿主可同时装配结算 Record、技能提示和世界事实的周期消费者。它们共享宿主 Executor，
各自刷新授权并维护已有的持久进度。见 [DEC-228](../decisions/DEC-228-host-memory-recovery-composition.md)。

配置目标库和来源分类器后，持久记忆宿主也装配对话承诺消费者。它使用同一持久事件库发现会话，
复用目标库回执和原会话游标。来源授权不影响其他恢复路径的进度。见
[DEC-246](../decisions/DEC-246-compose-durable-memory-recovery-host.md)。

参考宿主可显式启用到期派发。承诺消费者和派发器共享目标归属、目标库、事件库和 Executor。
协调层使用独立的常驻授权，在持久登记后向宿主交付任务，后续扫描按可信完成证据结算。
装配顺序为先启动恢复，再启动派发。关闭按相反顺序排空。见
[DEC-247](../decisions/DEC-247-dispatch-due-commitments-from-memory-host.md)。

一次性承诺和时间计划可以来自同一条终答。重复任务配置专用回调后，持久派发器在准入登记后
将当前触发回执和执行上下文一同交付。空任务流重新交付使用切换后的回执，核验续跑使用附带
检查点的入口。完成证据按具体触发的派发键查询。见
[DEC-256](../decisions/DEC-256-deliver-recurring-occurrence-receipts-to-host.md)。

协调器为派发绑定准入和完成记录器时只读取事件库绑定、生命周期及授权配置。绑定使用独立的
短临界区，可以与 Record 恢复、输入路由并行。已准备派发的对账继续依赖持久准入回执。
见 [DEC-248](../decisions/DEC-248-bind-task-recorders-outside-input-serialization.md)。

世界事实发布器按来源范围和事实键维护持久会话目录。宿主可通过目录发现来自旧 Runtime 的
会话。目录按会话分页，事实消费继续按来源 Runtime、会话和目标映射保存进度。
见 [DEC-240](../decisions/DEC-240-discover-world-fact-source-sessions.md)。

持久记忆宿主可同时运行多项世界事实映射，每项独立发现或绑定来源会话，并按映射维护授权与游标。
同一游标覆盖的来源 Runtime 与会话范围应各由一个消费者负责。
见 [DEC-249](../decisions/DEC-249-recover-multiple-world-fact-mappings.md)。

M30-24 由独立 SQLite 目标库保存一次性任务和承诺。宿主按租户、用户和目标 ID 接纳
稳定来源，按归属和状态列出记录，并以截止时间索引发现待处理事项。结算和擦除持久化，
擦除保留身份屏障。M30-25 在同一目标库接通固定 UTC 间隔计划，登记的触发与下一次
截止时间一起提交。计划版本约束待登记触发，重复登记返回持久回执。M30-26 接通一次性
目标纠正和已送达提醒回执。纠正保留旧版本，提醒计数由回执计算；擦除清理两者的历史。
宿主可分页读取一项计划的触发历史，包括准备、持久准入或宿主直接登记的触发。已准入的触发可按
当前绑定核对任务的可信完成证据。列表与证据沿用触发行和任务事件，擦除计划同时清除查询入口。
见 [DEC-250](../decisions/DEC-250-read-recurring-occurrence-history.md)。

提醒回执的送达端由宿主接入。M30-37 交付从持久目标自动发起任务的接线，供 M33 复用。

宿主可为已承诺的一次性目标接通协调层周期派发。常驻授权和自主会话就绪后才准备派发，
Runtime 使用原操作身份保存准入和完成证据，派发器按证据核对兑现。
见 [DEC-229](../decisions/DEC-229-coordinated-goal-dispatch.md)。
宿主可用同一派发器接入重复计划。已确认的触发回执和下次到期时间同事务写入，
未确认的触发保留原操作 ID 供对账。见 [DEC-230](../decisions/DEC-230-coordinated-recurring-goal-dispatch.md)。
提交回执持久化后，派发器可把一次性目标和重复触发交给同一个宿主启动入口。协调层提供
已接纳任务的身份及 Runtime 世代。宿主验证循环结果后，通过 Runtime 持久记录完成证据。
见 [DEC-237](../decisions/DEC-237-start-dispatched-goal-tasks.md)。
原 Runtime 任务丢失且任务流中已有宿主结果时，一次性目标可由协调层按原准入回执核验结果并
补写完成证明。见 [DEC-231](../decisions/DEC-231-recover-coordinated-goal-completion.md)。
结果缺失时，宿主按原派发和准入身份重放检查点及后续事件。恢复评估提供新观察和未决副作用，
供宿主核验。核验入口按宿主配置采集观察组件，复查授权、派发回执和原任务事件前缀，沿
DEC-106 在原任务流分两次持久写入观察引用和核验结果。回放只有接受关联当前观察及全部未决
动作的结论时才清除待核验状态。单独写入观察后仍可重新观察和核验。见
[DEC-232](../decisions/DEC-232-evaluate-inflight-goal-recovery.md) 和
[DEC-233](../decisions/DEC-233-record-coordinated-goal-verification.md)。

核验通过后，宿主可以在同归属的自主会话准入新任务。Mira 按原派发和目标会话派生的操作 ID
对账准入。目标库在事务中将当前派发切换至新任务，原任务的事件流继续提供恢复上下文。
后续选取新派发的持久完成证据兑现目标。见 [DEC-234](../decisions/DEC-234-continue-verified-coordinated-goals.md)。
协调层派发器可在其待兑现扫描中自动调用上述入口。它先对账原任务结果，再为缺少结果的任务
核验并准入续跑。宿主启动回调收到新任务及源检查点，按既有执行边界启动任务。见
[DEC-235](../decisions/DEC-235-poll-interrupted-coordinated-goals.md)。

派发切换事务保留源任务的核验引用。新 Runtime 可在旧执行生产者已经退出、当前派发的任务
流为空时重放该核验并重新准入。当前任务已有历史时，恢复以该任务的事件流为依据。
见 [DEC-236](../decisions/DEC-236-redeliver-unstarted-goal-continuations.md)。

同一待兑现扫描也可恢复首次派发时退出的单次目标。当当前绑定没有续跑来源或任务事件，且旧
生产者已退出时，协调层可按目标定义在新自主会话准入，替换已登记的派发。首次启动入口收到
新任务，原绑定继续保留在持久准入日志中。见
[DEC-238](../decisions/DEC-238-redeliver-unstarted-goal-dispatches.md)。

重复计划按已登记触发独立分页恢复，扫描范围为当前活跃计划版本。派发切换保留原预定时刻和
登记时间，计划的 `next_at` 只在首次登记时推进。持久任务事件会结束该触发的自动启动恢复。
见 [DEC-239](../decisions/DEC-239-redeliver-unstarted-recurring-occurrences.md)。

对于已有执行历史的触发，宿主可以从触发历史定位当前活跃版本的派发，核对原准入、重放任务并
取得新的核验观察。已退出自动启动恢复扫描的触发仍支持这项评估。检查点和未决副作用由原任务
流投影，供后续核验和续跑使用。见 [DEC-251](../decisions/DEC-251-evaluate-interrupted-recurring-occurrences.md)。

宿主确认新观察涵盖全部待核验结果和未决动作后，可沿 DEC-233 的事件协议在原重复任务流写入
观察及结论。需要以当前计划版本和原派发绑定通过复核，重放生效后才返回核验事件序号。核验
更新原任务投影，触发回执与 `next_at` 继续由派发流程维护。
见 [DEC-252](../decisions/DEC-252-record-recurring-occurrence-verification.md)。

宿主可从最新核验回执申请续跑。新任务在目标自主会话准入，沿用计划标题和原任务约束。
目标库在事务中比对原派发及活跃计划版本，再切换至新任务，同时持久记录源任务和核验序号。
触发登记时间和 `next_at` 沿用首次派发结果，完成查询随新绑定切换。
见 [DEC-253](../decisions/DEC-253-continue-verified-recurring-occurrences.md)。

已准入但尚未留下任务事件的续跑可跨进程重新交付。派发器从原任务流重放核验引用，在新自主
会话准入任务并切换派发，再连同源检查点交给宿主。见
[DEC-254](../decisions/DEC-254-redeliver-unstarted-occurrence-continuations.md)。

已有任务事件时，派发器先查当前绑定的完成证据。宿主提供重复任务核验和续跑回调后，
同一轮询器还能评估已退出 Runtime 的原任务。核验未通过则保留原派发键，当前持久核验通过
后才能切换并启动续跑。完成证据或持久终态关闭该触发的恢复扫描。计划 `next_at` 仍由首次
派发推进。见 [DEC-255](../decisions/DEC-255-poll-started-recurring-occurrence-recovery.md)。

如果原任务已有持久交付结果，重复任务与一次性任务共用完成核验和事件发布逻辑。宿主按
具体触发回执定位并核验原任务的结果事件。完成对账先于续跑，已确认的结果按原派发键查询，
恢复扫描关闭该记录。见 [DEC-257](../decisions/DEC-257-reconcile-recurring-occurrence-completion.md)。

宿主重启时可依据目标库的待恢复触发发现派发归属。归属发现与恢复队列使用同一集合权限，
范围限于当前活跃版本中已有准入回执且尚待恢复的触发。见
[DEC-258](../decisions/DEC-258-discover-recurring-recovery-owners.md)。

宿主可用 `recover_recurring_only` 为待恢复归属仅启动重复触发扫描。扫描沿用已有完成证据、
持久结果核验与任务续跑的顺序，并跳过新到期工作和一次性完成扫描。仅对账时组合宿主可省略
启动回调，重新交付和续跑仍使用当前自主会话。见
[DEC-259](../decisions/DEC-259-run-recurring-recovery-without-due-dispatch.md)。同名归属查询选项让宿主按待恢复触发
筛选分页结果，避免为仅有将来到期计划或一次性工作的归属创建恢复轮询。见
[DEC-260](../decisions/DEC-260-discover-only-recurring-recovery-owners.md)。

M30-03 接纳来自已结算会话终答的一次性承诺。宿主解释承诺语义与期限，写入边界
复核当前归属和原文证据。批次共用终答取证，按原文顺序为各项分配 ID，首项沿用单项目标
身份。每项通过当前授权、配额和一致性校验后在同一事务提交。旧来源重放受已创建定义和
擦除屏障约束。见 [DEC-164](../decisions/DEC-164-evidenced-conversation-commitments.md) 与
[DEC-165](../decisions/DEC-165-batched-conversation-commitments.md)。

宿主可按固定 Runtime、会话和目标归属消费对话结算。在当前会话与原任务授权通过后，宿主
分类器按完整终答区分普通回答、一次性承诺和重复计划。候选复用既有终答证据校验，整页
处理成功后提交进度。Kairo 周期推进器由宿主持有，重开时复用来源会话身份。
见 [DEC-241](../decisions/DEC-241-consume-conversation-commitments-from-settlements.md)。

承诺推进器也可从已载入的结算日志发现旧 Runtime 的会话，复用事件库按类型及 Runtime、会话
建立的去重索引。发现位置只控制轮询顺序，写入进度仍保存在原会话游标。单个会话授权拒绝或
处理失败时，其余会话可以继续推进。见 [DEC-242](../decisions/DEC-242-discover-conversation-commitment-sources.md)。

承诺消费者可使用专用 ModelGateway 请求分类终答。模型仅提供逐字摘录、一次性期限或固定间隔
规则，C++ 校验证据与时间并依据原终答时间计算相对期限。分类使用自身的任务、请求与预算身份，
沿用来源推进的取消与截止时间。授权与写入仍由来源消费者和目标库各自核对。见
[DEC-243](../decisions/DEC-243-interpret-conversation-commitments-with-model.md)。

目标库按归属和原终答事件保存消费回执，同一 SQLite 事务提交一次性承诺、重复计划及回执。
空分类也生成回执。写入成功后若进程在游标推进前退出，消费者在来源授权通过后按回执推进，
复用仍处于初始版本的记录，并跳过已结算、纠正或擦除的记录。回执保存条数和计划标志。
见 [DEC-244](../decisions/DEC-244-commit-conversation-goals-with-receipts.md)。

宿主配置版本化时区快照后，承诺模型还可从终答提议按本地时分运行的每日或每周计划。
模型只提出原文摘录、时分和星期。C++ 使用宿主快照，从终答记录时间起定位首个触发，并将
快照连同计划一起持久化。首次触发所需的规则覆盖不足时保留待处理终答。
见 [DEC-245](../decisions/DEC-245-interpret-local-calendar-commitments.md)。

M30-27 增加本地时分和星期计划，使用宿主提供的版本化时区规则计算 UTC。夏令时缺口
跳过，回拨选较早时间。规则耗尽后保留已登记回执，宿主换版可恢复下一次触发。

终答证据也可用于重复计划。宿主先解释间隔或日历规则，写入边界核对原文摘录和归属后
交给计划存储，复用既有的首次触发计算与容量约束。原定义重放保留已经推进的下次触发。
见 [DEC-166](../decisions/DEC-166-evidenced-recurring-plan-recording.md)。
CLI 默认对话由 Mira 选择固定间隔和终答证据，经同一入口保存计划。常驻文本任务派发器为每次
到期触发登记独立绑定，按交付回执完成对账。见 [DEC-271](../decisions/DEC-271-cli-recurring-commitments.md)。
普通对话按当前目标归属查询活跃定义和下一次预定时间，送入 Gateway 的低优先级记忆候选。
独立的列表授权覆盖未来计划和日历规则耗尽的计划。见 [DEC-272](../decisions/DEC-272-recall-active-recurring-plans.md)。

M30-28 提供目标存储授权入口。宿主从认证身份指定精确归属。读写、分页和回执重试
均在 SQLite worker 内向宿主复核当前策略，按资源及操作分别准入。存储的授权决定
仅覆盖这次操作，后续派发前仍需当前授权。见[宿主 API](../api/durable-memory-host.md#目标存储授权)。

M30-43 为到期一次性目标保存派发准备身份和提交回执。准备限于当前待处理版本，同版本
重试复用操作 ID。待派发查询省略已提交或还需对账的旧版本，兑现仍由结算证据推进。
见[一次性目标派发 API](../api/durable-memory-host.md#一次性目标的派发回执)。

M30-44 让已获宿主授权的派发器通过 Executor 周期检查一次性目标，使用稳定派发身份
调用宿主任务提交接口，确认后登记回执。M30-45 在同一派发器接入固定间隔和日历计划。
每次触发先保存独立操作 ID，得到提交确认后才推进计划。版本变化后可登记已确认的历史
提交，历史回执不改变新版本的时间。执行端的协调层接线由 M30-37 跟踪。见
[到期目标周期检查 API](../api/durable-memory-host.md#周期检查到期目标和计划)。

M30-46 为一次性目标接通实际任务完成证据。协调层从已归属的 Runtime 任务写入无错误
完成事件，目标库按派发回执关联事件与原目标版本。文件事件库重开后可继续结算。
M30-47 让派发器按归属分页核对持久待结算目标。尚无证据的目标留待后续扫描，过期后仍
可按原完成时间补结算。见[目标兑现 API](../api/durable-memory-host.md#按任务完成证据兑现一次性目标)。

M30-48 在上述检查中增加 live 完成证据发布。派发回执和现行宿主授权约束协调层读取的
任务与会话，已持久化证据优先走重放路径。证据发布前 Runtime 丢失的窗口留待任务持久
对账接线处理。

M30-49 用派发准备事务区分首次提交资格和只读对账。配置对账回调后，未确认的派发沿
原操作 ID 查询宿主持久准入结果，在回执可用后继续结算。见
[派发对账 API](../api/durable-memory-host.md#按原操作-id-对账)。

M30-50 为对账提供持久的任务准入结果。稳定操作 ID 随 Runtime 命令传入，协调层核对
已生效的命令和归属后写入任务台账。查询可在新的协调层内恢复已登记的准入回执。
M30-51 允许在 Runtime 发布任务前确认同一台账回执，消除该入口先发布后登记的间隔。
见[协调层准入 API](../api/interaction-coordinator.md#持久任务准入回执)。
M30-52 为持久派发的任务绑定完成记录器，在 Runtime 发布成功终态前写入相同的验证事件。
如果 Runtime 在证据持久化后丢失，派发器可同时回填准入并兑现该目标。证据写入前丢失的
任务仍需通过可恢复执行重新验证。见[完成证据 API](../api/interaction-coordinator.md#持久任务完成证据)。

M30-29 以宿主技能目录的当前描述符定位 `Procedure` 记录，在精确学习 scope 内按版本化
记录 ID 查询。升级会切换索引，撤回和撤权会关闭当前召回，旧版保留作查证。运行入口仍由
已授权工具注册表解析。见[当前技能记忆 API](../api/workflow-contracts.md#当前技能记忆)。

M30-30 把学习 scope 纳入新 `Procedure` 记录与写入身份。SQLite 保留旧归属回执，已同步
的同 scope 旧记录或擦除结果继续幂等处理。新身份写入时预留空缺的旧身份，旧调用方随后
重试无法重新添加副本。不同 scope 使用各自的新身份，独立同步和擦除。

M30-31 为宿主提供按工作流版本和失败签名读取 `RecoveryLesson` 的入口。SQLite 在现有
记录上索引完整失败键，按精确学习 scope 查询。返回前复核权限、学习绑定、来源及文档内容。
历史记录通过原 ID 查证。见[按版本读取恢复经验 API](../api/workflow-contracts.md#按版本读取恢复经验)。

M30-32 接通自动升级。在学习 scope 内读取 run 当前的精确恢复经验，再以剩余额度补充
Episode。工作流等待世代、载体恢复世代或学习绑定变化会使迟到的续跑材料失效。

M30-33 记录技能调用的宿主提示。写入以成功子 run 的结算事件为证据，通过既有
consolidation 校验。发布摘要标签在精确 scope 与 `SkillHint` 分类内缩小候选，读取
复核当前授权和发布版本。M30-03 的候选入口沿用同一写入路径，向宿主返回生效、策略拒绝
或幂等重放的处置。见 [DEC-163](../decisions/DEC-163-skill-hint-candidate-report.md) 和
[技能提示 API](../api/workflow-contracts.md#记录和读取技能提示)。

M30-38 为技能工具完成增加可选的持久来源事件，绑定原载体、成功结算、发布和学习范围。
重开后的宿主可以凭原事件位置和当前授权提交同一来源的提示，沿用写入身份与溯源。
宿主可按会话分页发现跨载体的来源，先核对结算、权限和版本，再调用提示提供器。整页持久
提交后才推进游标。无候选与旧发布均可返回明确处置，记录冲突或来源错误保留待续页。生产的
提示提供器与统一事件派发仍由 M30-38 跟踪。见
[DEC-222](../decisions/DEC-222-durable-skill-hint-source.md) 与
[DEC-223](../decisions/DEC-223-durable-skill-hint-source-pages.md)。

技能来源先登记按学习范围划分的会话目录。重启扫描按当前授权分别复查目录中的原会话，
以原流和原持久游标判断是否待续。目录水位与原会话水位分别使用，读取错误保留在各会话的
结果中。仅有目录的部分提交能够在后续扫描重新对账，早期原来源也可经授权补录。
见 [DEC-224](../decisions/DEC-224-durable-skill-hint-session-discovery.md)。

技能提示和结算 Record 共用 Kairo 周期回调的接纳、重叠计数和关闭机制。技能推进器每次
刷新授权并按启动时的学习绑定消费目录。期限用完时保留本页待处理会话，已尝试的会话在
下一轮目录扫描复查持久游标。宿主重启可从目录起点恢复。见
[DEC-225](../decisions/DEC-225-periodic-skill-hint-recovery.md)。

M30-34 将发布投影、技能提示和恢复经验绑定到宿主指定的工作或社交环境。范围包含租户、
环境域和内部 ID，事件记忆仍使用原范围。重新绑定会阻止旧运行把经验带入新环境。
见[环境技能记忆 API](../api/workflow-contracts.md#按环境隔离技能记忆)。

## 执行与验收

复用记忆服务现有 Executor worker、取消句柄和 revision 检查。分组查询串行，有界
读取，组间检查取消、硬截止和工作版本；发布前再次复核。每个查询文本的存储读取共享
软截止，超时返回已收集结果并标记降级。底层错误保留给调用方。写入、擦除、关停、
资源所有权沿 DEC-101 和 DEC-107。配置及持久目标以可恢复状态表达，回放只重建状态；
用户撤回、删除或任务接管后的历史不能重放为模型请求或真实副作用。

验证矩阵按 [M30 工作项](../plans/m30-long-term-memory-integration.md) 记录。容量及
物理收敛归 M31，主动行为准入归 M33。阈值、引擎调整和真实模型效果以目标场景验收为准。

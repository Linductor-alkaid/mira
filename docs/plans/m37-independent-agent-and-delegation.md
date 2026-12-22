# M37：独立智能体决策、委托与社会参与实验

> 状态：In Progress（已冻结目标与迁移顺序；各项完成以证据为准）
> 负责人：Mira Maintainers；生产接线及通道验收由各宿主集成者共同负责
> 所属计划：[Mira 实施总计划](mira-implementation-plan.md)
> 依据：[DEC-196](../decisions/DEC-196-agent-owned-decisions-and-social-participation.md)、[DEC-195](../decisions/DEC-195-autonomous-memory-and-data-erasure.md)、[DEC-202](../decisions/DEC-202-outward-and-task-conversations.md)、
> [DEC-288](../decisions/DEC-288-task-execution-strategy.md)、[DEC-290](../decisions/DEC-290-unified-agent-host.md)
> 更新日期：2026-12-21
> 发布边界：先交付可重复的隔离实验和宿主参考接线，再逐项验收生产通道

**2026-12-21 新阶段适用范围**（[DEC-294](../decisions/DEC-294-product-baseline.md)）：
`P-03`、`I-03`、`W-06` 将任务调度和失败交接归于 Mira。
下列宿主接线及实验记录保留原范围，不作为新阶段的分工依据。

## 1. 实验与交付顺序

Mira 是实验中的行动主体。外部参与者提供消息、约定、环境与资源授权。Mira 由自身状态
决定是否接下工作、如何安排已承担的义务、何时主动行动以及如何报告结果。默认实验须能
观察到跨会话身份、接纳或拒绝、普通工作委托、关系变化、成本结算与重启续行。

先修正已有权限边界（M37-01），并行冻结状态所有权（M37-02）与委托接纳（M37-03）。M32
消费 M37-02/03 的快照与决策回执，M33 在这些契约上接通主动意图与通道。它们可以独立
开发和验收各自的机制。M37 的综合实验消费 M30 生产接线、M31 自动维护及 M32/M33 运行
机制。无需等综合实验结束才开始前置里程碑。

[对外会话与任务会话设计](../design/outward-and-task-conversations.md)按 M37-08/09 接通收件、
决策与进度，结合 M32-09 验收执行中投递。M37-10 使用 M30 的分类记忆和 M31 的价值信号
组成每轮上下文。M37-07 的综合实验覆盖这条链路。

### 近期实施顺序（2026-12-15）

1. M37-02/03/04 先交付状态与委托接纳基础。按 [DEC-292](../decisions/DEC-292-versioned-delegation.md)
   在一次性与周期性跟进上验证决定与实际履约关联，随后扩展普通工作。
2. M37-08/09/11 接通对外会话、独立任务进度和逐步选路。同步冻结 M38-02，使用 M39-05d
   在 Mirage 隔离验证同一任务内的 Workflow、环境探索和视觉回流。
3. M38-03～09 交付失败草稿、指导重开、验证发布与复用，M37-10 验证上下文连续性。
4. 接续 M32/M33、M39-06/07，再做 M37-05～07 综合实验。各项仍按独立证据验收。

## 2. 已实现路径的调整

| 已实现路径 | 要调整的边界 | 归属与迁移验收 |
| --- | --- | --- |
| M28/M29 入站消息默认新建任务、更新 `user_constraints`，路由建议能提议 Pause/Cancel | 入站先登记单独的观察或委托。Mira 以状态版本为依据记录接受、拒绝或反提案；接受后才由协调层接纳 Task。正文和建议只提供证据，运行控制由独立权限与操作入口承担 | M37-01/03。保留原输入台账与 `TaskSpec` 兼容入口；互动宿主逐调用点替换。已创建的真实任务保留归属与历史，不从旧消息反推 Mira 同意 |
| 两种 Loop 在执行边界检视后续消息，并可跳过尚未派发的动作 | 对外会话决定输入归属。被路由的消息在目标任务的当前单元结算后进入；Mira 根据事实和已接约定决定是否调计划。可信停止、撤权和 Human Takeover 保留快速通道 | M37-08 与 M32-09。验证模型、工具和连续动作分别在安全边界接纳，并使已派发结果进入核验 |
| 宿主 System 模板、人格快照替换默认提示，宿主可收紧模型工具选项 | 将不可变执行纪律与可演进人格拆分。宿主模板描述通道和能力，Mira 的人格与价值在本体快照中按版本读取，由 Mira 的受验证决策更新。限制工具暴露的能力检查继续有效 | M37-02/04。对话、外部数据和未经接纳的建议无法成为 System、权限、人格修订或强制工具动作；可回滚的初始化人格保持可加载 |
| M30 偏好意图、已确认的重要性、承诺及社交存储 | 记住、纠正和重要性陈述保留来源，通过提案和证据管线采纳。按 Agent ID 区分自我与对方，保留关系主体及委托方。用独立的接纳回执生成可执行承诺 | M30-05/06/36～38 与 M37-03/05。已有用户 scope 和经验证目标继续可读；历史映射须持有可验证的 Agent、对方和授权证据，无法证明时进入旧数据投影待对账 |
| M31 TTL 清扫、任务级模型预算、M29 恢复 | 自动维护按时间、实际使用、重要性、负荷与保存成本运行。Mira 的资源账户按 Agent ID 持久化，区分每次请求的工程限额与可支配资源。恢复承诺时核验未决动作 | M31-04/08/09、M33-08、M37-02/06。过期未复核记录、重复扣费、重复发信和失效授权都有明确处置与回执 |
| Mirage 宿主直接用外部 `goal` 调用 `submit_task`，其他消息宿主各有通道 | 保留受权运维的低层提交面，各宿主的社交与委托入口使用观察、提案、Mira 回执和安全控制的新边界 | M37-03/07。每个生产通道对照参考宿主验收角色、认证、常驻授权、停止和反馈；宿主切换由各自仓库验证 |

## 3. 工作项与验收

- [x] `M37-01` 跳过语义路由的暂停和取消建议。保持可信宿主显式控制及既有归属校验，
      复跑路由、澄清、幂等、显式控制、在途动作和恢复测试。独立控制权限与生产入口迁移归 M37-03/07。
- [ ] `M37-02` 交付持久个体状态。用稳定 Agent ID、明确的单一写入者和快照版本维护内在状态。
      将时间、状态观察、已核验行动和账户结算接入可重放的转移。验证跨会话连续性、低余额或高负荷时改变选项，
      以及相同初始状态与事件序列的确定性投影。比较模型输出时保留请求、响应和版本证据。
- [ ] `M37-03` 交付委托接纳和协商。登记提案、目标、验收条件、期限、双方、资源范围及可选报酬，
      记录 Mira 的接受、拒绝或反提案。使用同一接纳 ID 绑定持久承诺与 Runtime 任务并对账。
      验证单纯收件、伪造同意文字、并发变更和重启重放均不会产生重复承诺、无主任务或重复副作用。
- [ ] `M37-04` 统一决定与动作准入。用结构化策略校验工具、资源、已接目标、状态版本、有效授权与幂等身份，
      审计普通输入、外部资料、工具响应、召回记忆、回放和宿主表单。获得常驻授权后，范围内的执行无需逐次确认。
- [ ] `M37-05` 接通主动社交实验。Mira 在无人发消息时也能根据状态产生候选，决定是否发起联系、协商和履约，
      随证据更新关系。验收同人多入口、多人指代、接收者拒收的范围、跨渠道恢复和不代替他人做身份声明。
- [ ] `M37-06` 接通个体资源及经济实验。用隔离账本实行报价、承诺、可验证交付、报酬、代价、余额和预留结算。
      以相同文字、不同资源和既有义务做对照，观察接单、机会成本和继续执行的选择。已接受工作受真实资源约束时，
      由 Mira 调整方案、等待资源或协商条款，保留可查询的义务、进度和反馈。
- [ ] `M37-07` 交付可重复的独立个体实验。固定模型版本、提示、初始状态和场景，分别验证相同请求下的取舍、
      无外部输入时的主动性、跨重启持续履约、间接注入下的权限边界及社交经济反馈。交付参考宿主与结果报告，
      再分通道验证生产接线。实验结论用行为指标与基线对照，单独记录模型随机性和失败样本。
- [ ] `M37-08` 接通单一逻辑对外会话。按 Agent ID 持久登记跨通道输入、调度决定和外发回执，
      通过当前授权选择给定交谈对象可见的任务状态及结果，验收并行运行时继续交互、跨重启去重与跨对象隔离。
      已接通受管文本及终端参考渠道，默认终端也使用受管轮次。见[运行与验证](#m37-08-受管文本收发首轮验证)。
- [ ] `M37-09` 接通独立任务会话、步骤计划与持久进度。复用 TaskCheckpoint、EventStore 和适用的
      WorkflowRuntime 记录，验收依赖推进、核验完成、重规划与恢复，并让 Mira 查询当前版本及证据。
- [ ] `M37-10` 实现对外会话逐轮上下文选择及遗忘。联合近期相关交谈、任务状态、六类记忆和当前授权，
      按模型总窗口 20%～50% 的常见目标控制输入占用。验收主题切换、回到旧主题、撤权、供给器续接与超额诊断。
      M37-12 已覆盖首轮长文和历史回读。跨模型连续多轮的召回质量及撤权后排除仍需验收。
- [ ] `M37-11` 按 [DEC-288](../decisions/DEC-288-task-execution-strategy.md) 接通任务步骤的执行选择。
      依赖 M37-08/09 的接纳回执与版本化进度。按[会话验收矩阵](../design/outward-and-task-conversations.md#5-实现验收)
      验证完整匹配、局部复用、环境探索和工具调用。执行中可对话，切换时保持逻辑任务与原 Run
      的关联。覆盖策略拒绝、超时、重启对账、接管及迟到结果。向 [M38](m38-incremental-workflow-learning.md)
      提供有来源的尝试记录，选路本身不依赖学习系统先交付。

- [x] `M37-12` 按 [DEC-290](../decisions/DEC-290-unified-agent-host.md) 统一终端基础能力、
      宿主装配及资源回收。验收默认输入主动派发、长消息工具一致性、模型窗口准入、
      首轮分段阅读、离线管理、两种模型协议的工具与格式映射复用和无调用内部代码清理。
      跨主体连续性另由 M37-02/08 验收。

## 4. 风险、依赖与验证记录

任务创建、外部副作用和决策回执存在不同崩溃窗口。复用 EventStore、TaskAdmission、已有
任务快照及幂等回执，旧版本读写沿 DEC-002 进行兼容性验收。内在状态、预算和任务生命周期均通过
明确 owner 与 kairo 管理。受保护数据、接管和授权撤回继续走既有治理入口。

2026-12-01 审计基线为 `4527e44` 加工作区的 DEC-195 修正。Linux Debug 已有 17 项相关机制
回归，范围包括输入路由、记忆准入、偏好、人格、社交推断和承诺派发。未执行真实模型与平台
联验。补跑条件为可复现模型配置、固定合成语料、隔离经济账户，以及可提供身份和授权的生产宿主。

### DEC-202 设计验证

2026-12-01，Linux 工作区基于 `9f49627`。Markdown 链接及代码围栏检查
（`python3 tools/check_docs.py .`）、架构门禁（`python3 tools/check_architecture.py .`）
及 `git diff --check` 通过。Mira Maintainers 在会话运行链路和参考宿主就绪后执行
[会话验收矩阵](../design/outward-and-task-conversations.md#5-实现验收)，真实模型占用和接纳时序仍待验证。

### M37-01 路由控制首轮验证

Linux Debug 全量 **219/219**。M28 路由和输入接纳、M29 仲裁和执行中插话各连续复跑
**10/10**，ASan 对应 **4/4**。变更编译单元通过 clang-tidy，格式、文档及架构门禁通过。
`mira_m28_routing_test` 同时断言语义暂停和取消建议走正常回落且状态、世代不变，
显式可信控制可以暂停及取消，终态仍保持幂等保护。

```bash
ctest --test-dir build/debug -j 8 --output-on-failure
ctest --test-dir build/debug -j 4 --output-on-failure --repeat until-fail:10 \
  -R '^mira_(m28_(routing|input_admission)|m29_(arbitration|loop_interruption))_test$'
ctest --test-dir build/asan -j 4 --output-on-failure \
  -R '^mira_(m28_(routing|input_admission)|m29_(arbitration|loop_interruption))_test$'
```

### M37-08 受管文本收发首轮验证

2026-12-11，Linux Debug。按 [DEC-282](../decisions/DEC-282-managed-text-message-delivery.md) 将
收件去重、普通文本任务准入、模型执行、轮次结算、外发和回执贯通。命令行适配器使用
`--message-ids`（`b94b27f:docs/api/managed-conversation.md#运行-cli-参考宿主`）。

- `ctest --test-dir build/debug --output-on-failure -R '^mira_managed_conversation(_process)?_test$'`
  两项通过。行为测试验证渠道和主体隔离、地址绑定、收件／发送事件写入失败、发送结果不确定、
  模型期间撤权、取消、接管、Executor 容量拒绝与关闭。进程测试使用回环 HTTP 模型夹具、stdout
  渠道和实际 `FileEventStore`，跨进程重开并核对重复消息只触发一次模型请求和一次输出。
- Linux Debug 定向回归 17/17，包括 Runtime、Executor、ConversationLoop、M28、M29 和默认记忆 CLI
  进程测试。受管文本行为测试连续复跑 10/10。`docs-check`、`architecture-check`、
  `platform-boundary-check`、`format-check` 和 `git diff --check` 均通过。
- Mira Maintainers 继续负责默认记忆对话迁移、并行任务进度查询、耐久唤醒和对账接线。真实模型与
  两个外部渠道未联验，补跑需要可复现模型配置、两个具备身份与授权的测试渠道、可触发发送未知状态的
  对账环境。任务继续保持开放。

### M37-08 到期承诺与回复共用外发

2026-12-11，Linux Debug。按 [DEC-283](../decisions/DEC-283-shared-conversation-egress.md) 将承诺评估、
任务世代核验、渠道授权、发送和回执接入 `ManagedConversation`。受管文本 CLI 启动时绑定现有到期
检查器。进程测试保持 stdin 打开且不写入，待承诺到期后从 stdout 收到主动结果，并核对共同发送栅栏、
送达回执、履约证据的顺序。另验收独立派发模式、失效能力拒绝、重启不重复发送、中断恢复和周期承诺。

- 以下定向回归 4/4 通过。
- `docs-check`、`architecture-check`、`platform-boundary-check`、`format-check` 和
  `git diff --check` 均通过。

```bash
ctest --test-dir build/debug -j 4 --output-on-failure \
  -R '^mira_(memory_chat_process|managed_conversation(_process)?|m30_coordinated_goal_dispatch)_test$'
```

本项验收使用回环 HTTP 模型夹具和本地 stdout 渠道。Mira Maintainers 在真实模型和两个有独立授权的
外部渠道就绪后补跑联验。异步收件与通用持久唤醒队列继续按 M37-08 跟踪，自主提出目标与联系对象的
策略按 M33、M37-05 跟踪。

### M37-08 受管入口接管承诺派发

2026-12-14，Linux Debug。按 [DEC-284](../decisions/DEC-284-managed-conversation-owns-commitment-dispatch.md)
将终端的承诺调度、恢复和履约核验迁入 `Mira::memory_host`。`ManagedConversation::start` 绑定可选
承诺服务，`close` 等待派发退出后关闭承诺库并返回结果。公开 `receive` 保留同步轮次契约，已关闭的
实例拒绝新输入。安装包消费者可直接链接该入口。判定依据和后续接线路径见
[宿主接口审计](../api/host-api-surface.md)。

```bash
ctest --test-dir build/debug -j 4 --output-on-failure \
  -R '^mira_(memory_chat_process|managed_conversation(_process)?|m30_(coordinated_goal_dispatch|goal_dispatch_poller))_test$'
ctest --test-dir build/debug -j 2 --output-on-failure \
  -R '^mira_(public_headers|installed_consumer)_test$'
```

定向回归 5/5，公共头文件及安装包契约 2/2。文档、架构、平台边界和格式检查通过。进程用例覆盖
零入站主动外发、重启去重、中断恢复、拒绝发送和周期履约。M37-08 继续跟踪默认记忆轮次迁移、宿主
启动接线、异步收件和渠道对账。Mira Maintainers 在真实模型与独立授权的外部测试渠道就绪后补跑联验。

### M37-08 受管轮次接入记忆

2026-12-14，Linux Debug。按 [DEC-285](../decisions/DEC-285-managed-conversation-memory.md)，受管入口复用
Coordinator 的记忆绑定，等待 Recall、登记实际使用并收取结算后的 Record 结果。进程用例用真实 SQLite
和回环模型验证重启召回、去重和使用回执。注入写回失败后，仍确认已发回复并在重投时只返回原回执。

```bash
ctest --test-dir build/debug -j 8 --output-on-failure \
  -R '^mira_(memory_chat_process|managed_conversation(_process)?|m36_memory_agent_lifecycle|m30_(coordinated_goal_dispatch|goal_dispatch_poller|settled_memory_recovery_poller)|public_headers|installed_consumer)_test$'
```

定向测试 9/9，文档、架构、平台边界、格式和 diff 检查通过。Mira Maintainers 继续迁移默认 CLI 的
历史索引、社交工具和承诺记录。真实模型及生产渠道在测试配置与渠道账号可用后补跑。

### M37-08 受管轮次接管历史、社交与承诺记录

2026-12-14，Linux Debug。按 [DEC-286](../decisions/DEC-286-managed-dialog-turn.md)，默认 CLI 和
`--message-ids` 共用同一受管轮次，Mira 内部推进会话索引、装配社交工具并核验新承诺。进程用例使用
真实 SQLite 和回环模型。覆盖重启召回、社交出处与遗忘、单次与周期履约、文件核验，以及同一受管实例
录入承诺后无后续输入仍能一次外发。重投同一入站 ID 只产生一次承诺记录。

`cmake --build build/debug -j 6` 和 `ctest --test-dir build/debug -j 8 --output-on-failure` 通过，
全量回归 234/234，含公共头文件与安装包消费者。格式、文档、架构、平台边界和 diff 检查通过。

Mira Maintainers 在测试模型与独立授权的外部渠道就绪后补跑联验。启动资源装配收敛、异步收件、
已交付答复后的承诺写入恢复和渠道对账继续按 M37-08 跟踪。

### M37-08 嵌入式交付对账边界

2026-12-16，[M40-04o28](m40-unified-tool-access.md) 已在 Mirage 验证保存失败不登记目标、已登记目标重启恢复和重投去重。产品回答保存后、目标登记前中断仍可能丢失内存中的待确认选择。重新提交原消息只返回原回执。M37-08 继续跟踪跨库对账。验收需在两次写入之间中断进程，重启后核对原路由、原答复与授权，证明恢复时不会重放工具、重复登记或重复投递。

### M37-08 持久文本会话默认装配

2026-12-14，Linux Debug。按 [DEC-287](../decisions/DEC-287-managed-conversation-open.md)，普通 CLI、
`--message-ids` 和 `--serve-commitments` 使用 `ManagedConversation::open`。Mira 负责默认服务的
装配与关闭。宿主保有认证路由、会话身份、模型连接与外部 Executor 的所有权。

受管入口测试覆盖外部 Executor 未启动、两个 Gateway 误用同一 Provider、部分存储启动失败后重开、
单路由隔离、幂等关闭及重启去重。以下 Linux Debug 回归通过 8/8，含回环模型、真实 SQLite、
到期派发、恢复、公共头文件和安装包消费者。格式、文档、架构、平台边界和 diff 检查通过。

```bash
cmake --build build/debug -j 6 --target mira_memory_chat mira_managed_conversation_test
ctest --test-dir build/debug -j 6 --output-on-failure \
  -R '^mira_(managed_conversation(_process)?|memory_chat_process|m30_(coordinated_goal_dispatch|goal_dispatch_poller|settled_memory_recovery_poller)|public_headers|installed_consumer)_test$'
```

`cmake --build build/debug -j 6` 和 `ctest --test-dir build/debug -j 8 --output-on-failure` 通过，
全量回归 234/234。

异步收件与通用持久唤醒仍按 M37-08 跟踪。Mira Maintainers 在测试模型与外部测试渠道可用后补跑联验。

### DEC-288 步骤选路设计验证

2026-12-14，确认任务接纳、步骤选路和切换时的动作租约边界。文档和静态检查通过，命令及结果见
[M38 验证记录](m38-incremental-workflow-learning.md#验证记录)。M37-11 尚未实现。Mira Maintainers
在 M37-08/09 接纳与进度契约就绪、步骤调度接通后执行[会话验收矩阵](../design/outward-and-task-conversations.md#5-实现验收)。

### M37-12 统一对话能力与模型窗口

2026-12-14，基于 `fd4a632` 的 `feat/unified-agent-host` 工作树。Linux x86_64 Debug，GCC 13.3.0，
kairo v0.7.4，mbedTLS 3.6.7，OpenSSL 开启，PNG 关闭。终端使用模拟器、临时目录、真实 SQLite 和
回环 HTTP 模型夹具。按 [DEC-290](../decisions/DEC-290-unified-agent-host.md) 调整后核对以下行为。

- 普通输入和显式 ID 输入均可在无后续入站时履约。验证重复消息、旧身份迁移、重启补派、周期任务、
  外发回执、私有偏好隔离与跨主体稳定 Agent ID。读接纳台账时先在绑定锁内取得事件库引用，
  避免到期查询与入站互斥造成虚假繁忙。文件检查、离线擦除和对话共用持久服务的初始化和关闭。
- 4096、4097、65537 和 134000 字节的普通文本在 256000 窗口均提供相同的八个工具，重开目录可见原文。
  切换至 32000 窗口和 512 输出上限后，历史保留带标记的首尾。路由只比较单次生成和模型上限。
- 长文回归曾复现最终请求遗漏前轮指示、累计请求上限不足。修正候选预算和阅读额度后，
  300009 字节中文在 32000 窗口下分成超过 15 页，拼接请求逐字节匹配原文。阅读页不带工具，
  最终请求带前轮指示和原有工具。重启切换至 512000 窗口可取回完整原文。第二页截断时无答复。
- 三种模型配置复用端点主机名解析。Chat Completions 与 Responses 的工具声明、选择和格式校验共用，
  相同输入逐项核对各自的嵌套格式与未暴露工具拒绝。移除无调用的内部 `last_insert_rowid` 包装与
  `WorkflowRuntime::predicate_context_copy`。保留供 SDK、回放和恢复使用的独立接口。

```bash
cmake --build build/debug -j 7
ctest --test-dir build/debug -j 6 --output-on-failure
cmake --build build/debug --target format-check
python3 tools/check_architecture.py .
python3 tools/check_platform_boundary.py
python3 tools/check_docs.py .
git diff --check
```

中间一次全量测试与重新链接 CLI 同时发生，进程测试启动时遇到 `PermissionError`。顺序完成构建和
测试后，最终全量 234/234 通过。格式检查 519 个文件通过。架构检查沿用 16 条存量基线，无新增违规。
平台边界、文档与 diff 检查通过。

真实模型对长文细节的保留率、并发多路由联验和其他平台运行未验证。回环夹具只检查请求和交付行为。
Mira Maintainers 在测试模型、独立授权的外部渠道与目标平台可用后补跑对应测试，持续状态、并发收件和
跨轮召回质量按 M37-02/08/10 跟踪。

#### Mirage 宿主隔离验证（2026-12-15）

按 [DEC-290](../decisions/DEC-290-unified-agent-host.md) 在 Linux x86_64、GCC 13.3、Release 下对照
Mirage `f83a647` 工作树快照。使用独立配置、状态目录和 Unix socket，通过 `session.chat` 访问真实
`mirage-service`，回环 HTTP 模型按脚本返回结果。仅快照关闭依赖拉取与锁检查，关闭原生前端、
预览及视觉模型。选跑 `runtime_service_test`、工作流恢复（host/service）、IPC（协议及 golden）、
持久化、对话预算和桌面上下文共 8 项，另含 2 项测试环境准备与清理。

- 原依赖 `a70f10a` 的 `runtime_service_test` 连续 3 次通过。换入本工作树后 7/8 项业务测试通过，
  `scenario_mira_dialog_memory` 首跑及 3 次复跑均失败。改造前的 Mira `fd4a632` 同样失败。
  同会话发送带标记文本，切至 Agent 和重启后再次请求 Agent 时，模型请求均缺少标记，切回普通聊天可见。
- Mirage `DialogRecallScope` 按首项来源精确匹配。`complete_harness_turn` 传入 `system.v1`，当前
  Mira 使用 `system.continuous.v2`。只在副本改正该值后，切换和重启均可召回，选跑 10/10 通过。
  此对照仅定位原因。宿主应避免依赖内部提示模板版本。
- 原样宿主两条入口均可发送 16384 字节，16385 字节即被拒绝，模型调用为零。服务与持久化有独立的
  16 KiB 限制。单独在测试副本将两处预算放宽到 1 MiB，接入 `ManagedConversation::open`。
  两种入口各测 4096、4097、16384、16385、65537、134000 字节，模型收到完整原文和相同的八个工具。
- 夹具配置 32000 上下文和 512 输出额度。300009 字节中文分 19 页，拼接与原文一致，最终请求带前轮
  指示和工具。重启切换 512000 窗口可读完整原文。第二页模拟截断时明确失败，无部分答复。
  合成主体 A/B/A 在新会话中的偏好召回依次为有、无、有。停服后重启，无新入站也能向测试文件履约，
  再次重启未观察到重复交付。独立目录重放四组 IPC 脚本，结果一致。

上述宿主调整仅存在于隔离夹具。Mirage 的正式接入、超出 IPC 帧的输入、真实模型语义、桌面工具、
界面推送和并发多用户鉴权未验收。Mira 与 Mirage Maintainers 在正式接通统一入口、分段传输、
独立授权渠道及测试模型后补跑。原宿主工作树及依赖锁保持不变。

### 2026-12-15 M37-12 正式宿主迁移复验

继上述隔离实验，Mirage M15-27 已在正式仓库消费 Mira `26ae70d` 和 `b7fd364`，删除分离的
模型调用入口与 IPC `agent` 字段。三种桌面权限共享连续对话、历史和长文处理。阅读进度允许缓冲，
拒绝优先于续写，截断失败的正文单独保留。Linux Debug 234/234、架构、平台、文档及格式检查通过。
Mirage Linux Release 149/149 通过，含私有 Xvfb。`tests/manual/unified_conversation_acceptance.py`
启动真实服务和回环模型，验证权限切换、重启后同会话召回与不同会话隔离。三种权限下 70006 字节均
一次发送，300015 字节中文在 32000 窗口分 19 页，逐页拼回与重启读取均为原文。

本轮消费 `ConversationLoop`。Mirage 使用原生历史与工具，仍有 1 MiB IPC 帧、8 MiB 会话文件和
检索预算约束。此前夹具的托管社会记忆及主动交付结果不计入正式宿主验收。Mira 与 Mirage 维护者
待产品具备可信多主体身份、可投递渠道及独立生命周期后补验。真实模型、用户桌面与 Windows
验证待目标环境和授权账号可用后由 Mirage 维护者补跑。

2026-12-15，PR #134 静态分析复验。分段阅读先判定响应完整性，再更新笔记并拒绝空白结果，
移除条件内赋值。clang-tidy 18 对 `conversation_loop.cpp` 检查通过。Linux Debug 的
`mira_m3_conversation_loop_test`、`mira_managed_conversation_process_test` 和
`mira_managed_conversation_test` 通过 3/3，覆盖长文逐页读取和拒绝不完整响应。

2026-12-15，PR #134 Windows Debug 和 Release 的进程夹具使用 cp1252 写入中文失败。
本地以 `LC_ALL=C PYTHONUTF8=0 PYTHONCOERCECLOCALE=0` 复现相同位置的编码错误。
两个文本管道均显式使用 UTF-8 后原夹具在 ASCII 和常规环境通过。Windows 由 PR CI 复验。

## M37-02/03/04 跟进委托验证（2026-12-15）

- Linux Debug，`ctest --test-dir build/debug -R 'm30_goal_(occurrence_)?store_test'` 2/2。
  目标库迁移至 1.12，旧版恢复修复仅对 1.11 之前的库执行。保留旧目标和周期计划，决定表初始为空。
- Linux Debug，`mira_m30_goal_commitment_consumer_test` 通过。1.11 重开、终答核对、权限拒绝、
  决定落库时注入故障、重试与重放、跨主体计数隔离、旧决定版本、同版本待办数量变化、拒绝、
  反提案及周期计划均有断言。当前快照只覆盖决定版本和待办计数，完整个体状态仍待验收。
- 默认 `ManagedConversation` 将一次性和周期性工具合并为 `decide_follow_up`。Linux Debug
  `ctest --test-dir build/debug -R 'managed_conversation|mira_memory_chat_process'` 3/3。
  扩展进程断言后重跑 `mira_memory_chat_process_test` 通过。拒绝、反提案未创建义务，重投一次的
  即时跟进仅执行一次，由决定关联已履约 Goal 和实际派发的 Runtime Task。普通工作的接纳仍待接线。
- M37-08，Linux Debug，`ctest --test-dir build/debug -R 'managed_conversation|mira_m30_goal_commitment_consumer'` 3/3。
  在送达后注入决定写入失败，移除故障并重启，同一交付 ID 仍提示待对账。成功结算后重启无误报。
  两条路径均无新模型调用、回复或重复义务。覆盖拒绝读取和跨主体查询。此步只识别缺失回执，
  未完成决定的授权补救和渠道侧不确定送达仍由 Mira Maintainers 在接入恢复流程后验证。
- M37-02，Linux Debug，`mira_m30_goal_commitment_consumer_test` 和 `mira_managed_conversation_process_test`
  通过 2/2。快照增加排序后的负荷摘要，重开稳定，同数量的期限修订和周期推进会拒绝旧决定。
  当前委托方有工作时，模型收到负荷总数。固定回环模型对同样请求在空闲时接受，重开后有一项待办时
  给出反提案，数据库只含一项义务。这项对照验证状态接线，真实模型选择质量由 Mira Maintainers
  在有隔离模型配置后验证。
- M37-04，Linux Debug，`mira_managed_conversation_test` 连续通过 5 次。带已有到期义务重开，
  无收件时由派发器复核渠道授权。拒绝和授权器异常均返回权限错误，不分配派发身份、不发送，保留原待办。
- M37-03/08，Linux Debug，受管会话、进程和承诺存储测试通过 3/3。动态注册的工具完成接纳后，
  首次回执和重开后的重投回执包含相同决定和义务标识。周期来源回执损坏返回 `DataLoss`。
- M37-04/11，Linux Debug，跟进进程、受管会话和履约测试通过 4/4。相同标题、同一委托方的普通工作
  更早到期，单条分页只派发跟进。普通工作保持待办，已有任务绑定也不交给文本恢复。通用查询仍可
  取得两类目标。普通工作的独立准入与执行由 Mira Maintainers 在 M37-03/09 接线后另验。
- M37-08/09，Linux Debug，`mira_m30_goal_fulfillment_test` 与 `mira_memory_chat_process_test` 通过。
  进程重开并切换会话后，同一请求的模型上下文能区分待办、已提交未核验和已有履约证据的跟进。
  验证归属、类型、读取权限与擦除，模型正文不含派发标识。此处尚未覆盖通用任务步骤与计划版本。

### 跟进委托阶段复验（2026-12-15）

基于 `a7718ea` 的 Linux Debug 构建通过。`ctest --test-dir build/debug -j8 --output-on-failure`
通过 238/238。`architecture-check`、`docs-check`、`platform-boundary-check`、`format-check`
以及 `git diff a7718ea --check` 通过。阶段覆盖默认受管会话、终端进程、回环模型、实际 SQLite
存储和 Runtime 调度。M37-02/03/04/08/09/11 保持进行中。

Mira Maintainers 在普通工作具备验收条件、资源范围及独立执行路径后补验普通委托。
当前 Mirage 产品使用 `ConversationLoop`，本步未改动其消费接口。Mira 与 Mirage Maintainers
待 M39-05d 接通任务调度后，在隔离桌面验证 Workflow、环境探索和视觉回流。真实模型验证
待隔离配置可用，其他平台构建与测试待相应 CI 环境复验。

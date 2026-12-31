# M48：Mira 内部智能体架构正式接线

> 状态：Completed
> 负责人：Mira Maintainers
> 所属计划：[Mira 实施总计划](mira-implementation-plan.md)
> 前置：B02 和 M47 的内部任务推进能力；不依赖 B04 整批验收
> 更新日期：2026-12-21

## 目标

在不恢复旧入口、宿主编排或第二套 AgentLoop 的前提下，建立 Mira 内部统一的智能体运行
协调边界。行为进入共享记忆，显式消息唤醒指定角色。约定到期只通知决策智能体，由其决定是否建立任务；
外部对话入口先进入对外智能体，不直接激活任务智能体。四类智能体分别维护上下文，按需工作；任务只有在真实观察、动作效果和目标验证完成后才结算。

## 范围与非目标

### 范围

- 显式记录对外、决策、任务、记忆四类角色身份。
- 建立 Mira 内部角色运行协调者和统一任务激活入口。
- 将现有任务角色能力从显式外部装配收敛到内部激活路径。
- 让对外、决策和具体任务按接收者收件，保留当前对话脉络和独立工作上下文。
- 接通任务观察、工具动作、效果查证、目标验证和 Runtime 终态。
- 明确角色结果交接、内部取消、关闭和迟到结果边界；资源占用只在相关工具侧处理。

### 非目标

- 不改 Mirage 或 Miracle。
- 不维护旧版本、双入口、回退路线或临时兼容线路。
- 不新增角色专用 AgentLoop、Workflow 专用恢复循环或到期任务专用循环。
- 不给 Harness 增加工具轮次、Agent 轮次、Token 或任务总时长预算。
- 不把平台工具下沉进 Core；环境工具由宿主提供或 Mira 自建。

## 结论（2026-12-21）

**13/13 项按 Mira 内部范围完成**。角色如何协作、何时整理、如何唤醒、谁能结算见下方「验收证据」。
[M46 §2.16](m46-conversation-capability.md) 随后按 [DEC-328](../decisions/DEC-328-managed-conversation-assembly-gate.md) 从[唯一服务](../../src/host/host_service.cpp)完成 B03 受控联验。下文各切片的阻塞、待接与测试数量均指当时版本，不是当前入口状态。

**四角色独立选模，不等于四者已经共用同一循环。** 对外、决策使用 [ConversationLoop](../../src/model/conversation_loop.cpp#L944)，任务使用 [AgentLoop](../../src/model/agent_loop.cpp#L766)，都由 `Driver::drive` 推进。[Runtime](../../src/runtime/runtime.cpp#L189) 持有记忆服务，按窗口在后台调用 [infer_memory_json](../../src/context/memory_agent_model.cpp#L530) 整理和评分，不经过该驱动，也没有常驻的第四个业务循环。

## 工作项

### 2026-12-21 审查修订与执行顺序

按 [DEC-325](../decisions/DEC-325-role-messages-and-continuity.md) 修订。下文原切片保留为历史证据，专用交接、手动逐条推进、自动报告和到期直启
不再是验收目标。先撤错误路径，再接新行为；缺失依赖保持阻塞，不用过渡入口填补。

- [x] `M48-07` 撤销父执行自动报告及强制汇报提示。成功、失败均不写决策输入；保留父子收尾、
  取消、关闭拒绝、真实结果和任务验证边界。
- [x] `M48-03` 由决策决定新建任务（内部验证）。
  - [x] 撤销一次和重复到期预建、直启及专用续派，移除触发分类和 starter 装配。
  - [x] 由决策角色主动创建任务。验证未选择时不建任务，显式决定后才进入唯一内部任务执行路径。
    到期只通知决策的端到端验证与 M48-12 合验。
- [x] `M48-08` 分离角色身份、任务存续和单次推进。验证等待回信不占 worker，按原 `TaskId`
  唤醒时仍有工作上下文；不重复认领，不复活终态，不以一次模型回答结算目标。
  为验证真实唤醒，先接 M48-10 的即时、定时及自身消息切片，继续使用同一个 `send_message`，不增加手动续办入口。
- [x] `M48-09` 统一收件与唤醒，替代按 ID 手动推进和对外到决策专线。外部输入只进入对外角色；
  对外、决策和已有任务共用消息工具与收件语义，空闲角色由收件直接启动，运行中进入有界收件箱，
  不抢占当前推理或已选工具批次。已验证角色间双向消息、决策创建任务、取消、关闭和真实 Executor worker。
- [x] `M48-10` 同一工具发送即时、定时及自身消息。已接入同一 `send_message`：支持
  `recipient`、`content` 和可选 `send_at_unix_nanos`；即时、自身、角色间、已有任务地址均复用同一收件路径，
  定时投递由 Kairo one-shot timer 管理。已验证对外/决策到期投递、任务终态跳过、稳定运行时身份恢复、
  不重复投递和关闭保留未结消息；不另设会话或定时线程。
- [x] `M48-11` 连接角色前文、自动检索和自主保留/移出/检索。连续历史跨空闲保留，空召回时仍能
  理解前文；检索候选按 sequence 排序并与历史文本去重；未发送的模型草稿不进入历史；角色可通过
  `context_recall`、`context_retain`、`context_remove` 自主整理工作上下文，移出项在同一 generation
  不立即回填，后续新关联仍可召回；角色 checkpoint 由事件存储恢复。上下文工具按需装配，不注入工作脚本。
  当前实现的剩余风险是 provenance/source identity 去重和记忆智能体真实评分接入仍待后续切片，不在本项中扩张。
  - [x] `M48-11a` 修复 M48-05s 验证发现的关闭与回合检查点竞态。按 [DEC-325](../decisions/DEC-325-role-messages-and-continuity.md)
    验证结算期间关闭后重建可接续前文，取消先发生时不保存该轮，存储错误仍可见。
    验证记录（2026-12-21）：仓库外临时 main 用 Debug 目标的编译、链接参数单跑原重建用例，
    修改前首次即返回 `InvalidState: role checkpoint is not available`。关闭发生在二次 stop 检查与
    检查点加锁之间会误报，早一步则直接跳过写入。[回归测试](../../tests/m48/m48_agent_architecture_test.cpp)
    用事件库回调暂停结算写入，先请求零等待关闭，再放行并等候正常关闭；旧实现未写检查点。
    修复后两种关闭时序均写一次检查点，重建后的模型请求包含前次输入、回答和新追问。取消测试检查
    后续请求不含被取消的输入和回答；注入检查点写入失败，关闭返回 `DataLoss`。原重建用例单跑
    100/100 通过。重建 M48 Debug 目标后 `ctest --test-dir build/debug -L '^m48$' -j3 --output-on-failure`
    7/7 通过，`mira_m48_agent_architecture_test` 另跑 `--repeat until-fail:3` 全部通过。架构、文档和
    `git diff --check` 检查通过。验证覆盖共享测试事件库下的正常关闭与重建，不证明进程崩溃恢复。
  - [x] `M48-11b` 启动时恢复角色前文。按 [DEC-325](../decisions/DEC-325-role-messages-and-continuity.md)，
    [一次扫描](../../src/model/agent_role_runtime_context.cpp#L427)当前 Runtime 的检查点，分别恢复对外和决策角色的最新前文。
    没有检查点的角色从空历史开始；读取失败或最新检查点缺少历史则返回错误，不安装角色。
    [定时消息和约定](../../src/model/agent_role_runtime.cpp)在前文恢复成功后才开始恢复。
    验证记录（2026-12-21）：Linux Debug、模拟器和脚本模型。沿用 Debug 目标参数，单独对
    `agent_role_runtime_context.cpp` 加 `-D_GLIBCXX_ASSERTIONS` 编译并将对象置于 `libmira_core.a`
    之前链接角色架构测试，修改前空库启动触发 `std::optional` 空值断言；普通 Debug 下
    [缺少历史的检查点](../../tests/m48/m48_agent_architecture_test.cpp)被误当作装配成功。
    修复后该用例返回 `DataLoss`，不接收新输入或覆盖检查点；[双角色重建](../../tests/m48/m48_agent_architecture_test.cpp)
    检查两个角色的首个模型请求均接续各自前文，未混入对方的私有内容。
    修复后同样的标准库断言构建通过。重建 M48 目标后，
    `ctest --test-dir build/debug -L '^m48$' -j3 --output-on-failure` 7/7 通过，
    `mira_m48_agent_architecture_test` 另跑 `--repeat until-fail:3` 全部通过。架构、文档和
    `git diff --check` 检查通过。本项使用共享测试事件库重建 Runtime，不验证跨进程持久化或记忆整理游标恢复。
- [x] `M48-05` 贯通各角色行动与记忆整理：未发消息的进展也能检索，发送及结果有经历，
  写入或召回不额外唤醒业务角色；记忆角色在主路径外评分，不接普通通信。
  - [x] 首个投影切片：内部 `RoleMessageInjected` 进入既有会话记忆投影，与 `UserMessageInjected`、
    `AssistantSpeech` 一样按统一事件时序参与分段和检索；未新增双边会话或业务角色唤醒。
  - [x] 行为经历投影接入 `MemoryAgentService` Record 输入；模型看到标准化的工具、观察、动作、
    验证和结算顺序，但记忆候选仍只能引用同一事件页的原始事件索引。
  - [x] 记忆模型在 Record 输出中给每条候选提供独有性、Mira 相关度和可选的
    Mira 自身情绪评分；Runtime 按已有分量归一化计算 `MemoryRecord.importance`，缺失情绪不按零处理。
  - [x] 统一候选准入按原始事件 ID 保序去重并合并 `candidate.evidence` 与记录
    `provenance`；模型重复引用不会重复计数，历史上只保留首个来源的候选也不会丢失其余来源。
  - [x] 角色回合结算已接入 Runtime 唯一持有的 `MemoryAgentService::Record`；记忆整理在业务角色主通信路径外执行，Record 失败写入可观察事件且不阻断角色结算。
  - [x] 已按时间与上下文长度窗口整理完成部分、裁切已处理前文并保留连续性。Mira 自身情绪来源尚未实现，缺失时不计该分量。
  - [x] 完成记忆智能体生命周期审计：确认 `MiraRuntime` 内部装配层应作为唯一
    `MemoryAgentService` owner；记忆角色不加入 `send_message` 普通通信图。现有
    历史 `offer_to_memory()` 证据接线已移除；当前只有 Runtime-owned `MemoryAgentService::Record`
    作为角色行为进入记忆整理的生产路径。详见 [DEC-329](../decisions/DEC-329-memory-agent-lifecycle-owner.md)
    与 [DEC-334](../decisions/DEC-334-remove-memory-offer-seam.md)。
  - [x] 完成记忆工作身份与装配契约审查：提出独立的 `MemoryWorkId`、`MemoryWorkSpec`、
    canonical event partition 和 work-owner 操作上下文，禁止复用业务 `TaskId`、外部
    `SessionId` 或 `AgentLoopSpec` 伪造记忆工作。详见 [DEC-330](../decisions/DEC-330-memory-work-identity.md)。
    `DEC-330` 已接受；实现按独立切片推进，尚未宣称完成 Runtime owner、持久化恢复或操作上下文改造。
  - [x] 形成记忆整理端到端生命周期设计：明确事件即时持久化与批量整理解耦、事项安全封闭边界、长度/时间窗口、`MemoryWorkBatch`、Record/Compress/Recall 顺序、上下文裁切、失败恢复与关闭语义。详见 [DEC-331](../decisions/DEC-331-memory-consolidation-lifecycle.md)。
    `DEC-331` 已接受；当前只实现角色回合结算到既有 `MemoryAgentService::Record` 的最小接线，窗口协调与长期周期整理仍未实现。
  - [x] `M48-05a` 建立 `MemoryWorkId`、不依赖业务任务的来源范围、批次状态转换和确定性来源身份契约；仅验证契约，不接入生产协调器。
    验证记录（2026-12-21）：`cmake --build build/debug --target mira_m48_memory_work_contract_test -j2`、`ctest --test-dir build/debug -R '^mira_m48_memory_work_contract_test$' --output-on-failure`、`python3 tools/check_architecture.py`、`python3 tools/check_docs.py .` 和 `git diff --check` 均通过。测试覆盖来源范围确定性身份、来源 revision 变化、独立工作身份校验、批次状态推进及非法来源范围拒绝。本切片未接入生产协调器、窗口扫描器或 `MemoryAgentService`。
  - [x] `M48-05b` 建立独立 `MemoryWorkSpec` owner 契约：固定 `MemoryWorkId`、事件来源分区、工作代次、目标约束快照和 scope allowlist；仅验证 owner 契约，不改造 `MemoryAgentService`。
    验证记录（2026-12-21）：在同一 `mira_m48_memory_work_contract_test` 中验证合法 spec、空 scope、空来源分区拒绝；未接入 Runtime、持久化恢复或生产协调器。
  - [x] `M48-05c` 将 `MemoryAgentRequest` 的工作身份切换为独立 `MemoryWorkId`：绑定校验非空且不重复，取消、当前性和释放检查按 memory work identity 关联 job；业务 `TaskId` 仅保留为事件来源、上下文 owner 校验和过渡性 `work_id_for(TaskId)` 查询，不再进入请求对象。验证记录（2026-12-21）：构建并通过 12 个受影响的 M4/M30/M36 测试目标，`git diff --check` 通过；尚未改造 `State::works` 的主索引、`OperationContext` owner、Runtime 唯一装配或持久化恢复。
  - [x] `M48-05d` 将 `MemoryAgentService::State::works` 的唯一主索引切换为 `MemoryWorkId`：绑定、输入暂存和释放按 work identity 直接寻址；仍需按业务 `TaskId` 查询的生命周期、记录、偏好和 seam 代码统一经过 `find_work(TaskId)`，不维护第二个可变索引。验证记录（2026-12-21）：`mira_core` 构建通过，受影响的 M4/M30/M36 测试 12/12 通过，`git diff --check`、文档检查和架构检查通过；未涉及 `OperationContext` owner、Runtime 唯一装配、稳定 identity 持久化恢复或协调器接线。
  - [x] `M48-05e` 将 `MiraRuntime` 设为唯一 `MemoryAgentService` 生命周期 owner：由 Runtime 使用自己的 Kairo Executor 根据显式 `MemoryAgentRuntimeConfig` 创建并初始化服务，拒绝空依赖、非运行态配置和重复配置，并在 Runtime 关闭阶段先于角色/任务 owner 协作关闭。新增只读配置状态查询；未开放第二入口。验证记录（2026-12-21）：`mira_core` 构建通过，新增 owner 契约测试及受影响的 M48 测试共 3/3 通过，`git diff --check`、文档检查和架构检查通过。该切片未接入角色提交 seam、`InteractionCoordinator` 历史路径、`OperationContext` owner、稳定身份恢复或 `open`。
  - [x] `M48-05f` 将角色回合结算接入安全封闭事件前缀：结算事件使用统一事件存储返回的 `AppendReceipt.session_sequence` 作为本轮 `Record` 的 `record_through`，`MemoryAgentService` 只读取不超过该水位的事件；结算之后追加的事件留给后续协调，不会被当前批次提前整理。Record 仍复用既有 `more_pending` 分页，不新增窗口扫描器、事件库、AgentLoop 或 Harness 预算。验证记录（2026-12-21）：`cmake --build build/debug --target mira_m48_role_memory_recording_test -j10`、`./build/debug/tests/mira_m48_role_memory_recording_test`、`git diff --check` 通过；测试在结算后追加尾部事件并确认当前 Record 不接收该事件。该切片仍不是完整窗口协调器，不包含上下文裁切、长期周期整理、稳定身份恢复、重启恢复或 Mirage/Miracle 接入。
  - [x] `M48-05j` 接入时间窗口候选发现：`AgentRoleRuntime` 在显式配置 `memory_time_window` 与 `memory_time_scan_interval` 时，复用 Kairo 管理的周期扫描；扫描以 `EventEnvelope.timestamp` 为截止条件，只选择已经产生 `MiraAgentRoleLoopSettled` 的角色事件，并把最新安全结算水位交给既有 `MemoryAgentService::record_closed_prefix()`。未配置时间窗口时不启动扫描；不为单个事件创建 timer，不把时间窗口当作自然遗忘期限，也不裁切历史或实现容量治理。索引读取不可用时退回同一事件会话的顺序读取，时间语义不变。验证记录（2026-12-21）：`cmake --build build/debug -j10 --target mira_m48_role_memory_time_window_test`、`ctest --test-dir build/debug -R '^mira_m48_role_memory_time_window_test$' --output-on-failure`、`git diff --check`、`python3 tools/check_architecture.py` 和 `python3 tools/check_docs.py .` 均通过；测试确认时间窗口会触发 Record，结算后的尾部事件不会进入该批次，关闭会回收周期任务。
  - [x] `M48-05k` 增加第一条可落地的持续事项安全封闭判断：时间窗口和回合即时 Record 都按同一事件序列检查 `MiraAgentMessageScheduled` 是否已有 `MiraAgentMessageDelivered`/`MiraAgentMessageSkipped` 终态；存在未结算内部消息时只保留事件并延后整理，不把角色回合误写成完成事项。该切片只覆盖当前角色事件分区中已有的显式消息状态，不推测尚未落地的工具/任务/验证状态，也不引入第二套协调器或 AgentLoop。验证记录（2026-12-21）：`mira_m48_role_memory_time_window_test`、`mira_m48_role_memory_recording_test` 和 `mira_m48_agent_architecture_test` 通过；新增测试确认未结算内部消息会阻止时间窗口 Record。
  - [x] `M48-05l` 将已有的 `MiraAgentRoleLoopSettled` 与 `MiraTaskAgentSettled` 结算事件纳入统一 `BehaviorExperience` 投影；任务结算校验事件中的 `task_id` 与事件分区一致，角色/任务结算分别保留可辨识的经历摘要，避免记忆模型只看到动作而看不到对应终态。该切片只补齐事件投影，不声称已经解决跨任务事件分区的 Record 协调或未完成工具/验证状态的安全封闭；后者仍需在真实统一事件分区协调器中处理。验证记录（2026-12-21）：`mira_m36_memory_agent_test` 通过，覆盖三种结算事件的有序投影、任务身份校验和摘要。
  - [x] `M48-05m` 完成统一事件分区与任务终态证据审计（2026-12-21）：确认 `AgentRoleRuntime` 在构造时生成独立的 `event_session_`，对外/决策角色共用该 session 但各自拥有角色 task；`MiraRuntime::submit_task(TaskSpec)` 使用宿主环境 session，`TaskSnapshot.session_id` 不与角色 `event_session_` 建立正式关系；`TaskAgentRuntime` 只在 `AgentLoop::run`、阶段投影和 `complete_task` 之后追加 `MiraTaskAgentSettled`，该事件只能证明任务结算路径已经尝试完成，不能证明角色事件前缀中的所有工具、动作、验证和 workflow 子事项均已安全封闭。现有 `MemoryAgentService::Record` 仍以绑定的精确 `session_id + task_id` 读取事件，当时的 `MemoryWorkSpec::source_partition` 只有单一 `SessionId`，因此来源契约不足以表达“同一 Mira canonical session 下多个业务 task 分区”的读取范围。该契约缺口已由后续 `M48-05n` 以 `source_ranges[]` 闭合；但结论仍保持：当前没有安全的生产 Record 实现可直接接入；跨分区协调、工具/动作/验证终态判断继续阻塞，禁止临时伪造父 task、第二事件库或第二 AgentLoop。验证记录：代码证据复核并通过文档/架构检查；未修改生产代码。
  - [x] `M48-05n` 定义 canonical 多分区来源范围契约：`MemoryWorkSourceRange` 明确携带
    `runtime_id`、`session_id`、可选精确 `task_id`、序号边界和 `source_revision`；
    `MemoryWorkSpec::source_ranges` 要求非空、稳定排序、同一选择器不重叠；多范围
    `MemoryWorkId` identity 与来源列表顺序无关。该切片只闭合来源表达和契约校验，不接入
    `MemoryAgentService::Record`、来源授权、跨范围合并或安全封闭协调。详见
    [DEC-332](../decisions/DEC-332-memory-canonical-source-ranges.md)。验证记录（2026-12-21）：
    `cmake --build build/debug --target mira_m48_memory_work_contract_test -j2`、
    `ctest --test-dir build/debug -R '^mira_m48_memory_work_contract_test$' --output-on-failure`
    通过。
  - [x] `M48-05o` 让 `MemoryAgentService::Record` 按 owner 提供的
    `source_ranges[]` 分别读取多个 canonical 来源并在服务内去重、稳定排序后合并为一次
    Memory Agent 输入。精确 task 范围不会吸收其他 task；session 级范围允许该 session
    中的多个 task；首次 cursor 从 `from_sequence - 1` 开始。多来源不伪造父 task，也不
    改变单来源路径。多来源 `record_through` 与 durable cursor 暂拒绝，因为单一 settlement
    水位和现有持久 cursor 格式不能安全表达多个 session；来源发现、安全封闭协调、重启恢复
    和长期窗口整理仍未实现。详见 [DEC-333](../decisions/DEC-333-memory-agent-multi-source-record-read.md)。
    验证记录（2026-12-21）：`cmake --build build/debug --target mira_core mira_m48_memory_multi_source_recording_test -j2`、
    `ctest --test-dir build/debug -R '^mira_m48_memory_multi_source_recording_test$' --output-on-failure`、
    `python3 tools/check_docs.py .`、`python3 tools/check_architecture.py .` 和 `git diff --check`
    均通过。
  - [x] `M48-05p` 将角色回合的安全封闭判断扩展到已接线的角色→任务交接：共享角色事件
    分区中只认当前角色作为 sender 的 task handoff；消息已 Delivered 后，只有在 canonical
    `MiraTaskAgentSettled` 已出现在事件存储时，角色前缀才允许进入 Record。任务结算索引不可读
    时按未封闭处理。即时 Record 与时间窗口扫描复用同一判断；不把任务事件伪装进角色 task，
    不新增父 task、第二事件库、第二 AgentLoop 或新的调度设施。该切片只闭合已显式接线的
    角色→任务交接，尚未声称通用工具/workflow/验证事项以及多来源 Record 水位已经完成。
    验证记录（2026-12-21）：`cmake --build build/debug --target mira_m48_role_memory_recording_test -j10`、
    `./build/debug/tests/mira_m48_role_memory_recording_test`、`git diff --check`、
    `python3 tools/check_architecture.py` 和 `python3 tools/check_docs.py .` 通过；新增测试确认
    未结算任务交接会阻止 Memory Agent Record。
  - [x] `M48-05q` 时间窗口按最后一个可整理的角色结算点推进。删除先按角色 task 过滤再
    复查的两次扫描，改为与即时路径共用一次角色 session 顺序扫描，按消息 ID 匹配投递或跳过
    回执。后续任务尚未结算时，先整理较早的完整回合；任务结算后，无需新外部输入即可在后续
    时间扫描补记。即时路径仍只在本轮完整时释放历史，不扩大 Record 的来源。详见
    [DEC-331](../decisions/DEC-331-memory-consolidation-lifecycle.md)。验证记录（2026-12-21）：
    `mira_m48_role_memory_time_window_test` 使用真实 `send_message(self)`，注入跨分区任务交接和
    结算事件，核对两次 Record 收到的角色结算事件 ID 各一次且有序；未验证真实任务执行链。
    构建 M48 各测试目标后，`ctest --test-dir build/debug -L '^m48$' --output-on-failure` 7/7
    通过，时间窗口测试 `--repeat until-fail:10` 通过；架构、文档与 `git diff --check` 通过。
  - [x] `M48-05r` 用真实任务交接验证时间窗口整理，区分执行失败与结算失败，避免将
    携带 `settlement_error` 的事件当作任务终态。见 [DEC-331](../decisions/DEC-331-memory-consolidation-lifecycle.md)。
    验证记录（2026-12-21）：`mira_m48_agent_architecture_test` 使用脚本模型、模拟器和共享事件库，
    由决策角色调用 `create_task`，测试从工具回执取出真实 ID，让对外角色在第二回合通过
    `send_message` 把变更交给执行中的任务。任务模型暂停响应时，Record 收到首个对外回合和
    创建任务的决策回合；恢复响应后，下一次任务推理包含变更，Runtime 快照为 `Completed`，
    无需新输入即补记第二个对外回合。`mira_m48_role_memory_time_window_test` 注入结算错误，
    修复前未等到延期事件；修复后先保留该交接，另补正常结算的失败任务事件后放行。
    错误场景未模拟真实命令超时；不包含结算重试或将任务事件并入角色 Record。
    构建 M48 测试目标后，`ctest --test-dir build/debug -L '^m48$' -j3 --output-on-failure` 7/7
    通过，上述两项 `--repeat until-fail:3` 均通过；`python3 tools/check_architecture.py`、
    `python3 tools/check_docs.py .` 与 `git diff --check` 通过。
  - [x] `M48-05s` 在角色安全前缀的同一次 Record 中读取已投递且已正常结算的交接任务事件，
    按角色和任务分别续读，不将独立创建任务或后续未闭合回合的任务归入该前缀。见
    [DEC-331](../decisions/DEC-331-memory-consolidation-lifecycle.md)、
    [DEC-333](../decisions/DEC-333-memory-agent-multi-source-record-read.md)。
    验证记录（2026-12-21）：`mira_m48_agent_architecture_test` 增加真实交接的事件断言，
    修改前缺少 `UserMessageInjected`，修改后该事件及 `LoopSettled`、`MiraTaskAgentSettled`
    经历各出现一次，任务结算与对外回合在同一页。`mira_m48_role_memory_time_window_test`
    以每页两条事件注入两个交接任务，核对未封闭回合的已完成任务不提前进入，重复交接不重复
    读取，同 session 无关任务与结算后尾部不进入；结算错误与正常结算的失败任务摘要可区分，
    第三回合只续读新内容。此处验证的是 Record 输入，不证明模型最终采纳或跨重启去重。
    构建受影响目标后，`ctest --test-dir build/debug -R '^mira_(m48_.*|m36_memory_agent)_test$' -j3 --output-on-failure`
    8/8 通过。时间窗口测试 `--repeat until-fail:3` 通过；以相同编译和链接参数用仓库外临时
    main 仅调用上述真实交接用例，3/3 通过。架构、文档和 `git diff --check` 检查通过。
    另行单跑及重复运行时，未装配记忆服务的 `role_checkpoint_restores_continuous_history_after_reconstruction`
    在 `close_agent_role_runtime(3s)` 断言间歇失败。该问题单独归入 M48-11a，非记忆 Record 改动。
  - [x] `M48-05t` 修复角色收件进入记忆时的正文丢失和错位。按
    [DEC-325](../decisions/DEC-325-role-messages-and-continuity.md)，`Inbox::drain` 从当前消息
    一次生成 `RoleMessageInjected` 的正文、字节数、摘要和接收时间。原来回调在当前消息追加到
    上下文之前读取队尾，导致首条没有正文、后续条目误用前一条正文。此次只修正新事件，不回填旧事件。
    验证记录（2026-12-21）：Linux Debug、模拟器和脚本模型。修改前，两个新增断言分别在
    事件正文比对和会话投影处失败。修复后，[角色收件测试](../../tests/m48/m48_agent_architecture_test.cpp)
    在首次推理期间再送入两条消息，逐条对比三条事件与第二次模型请求的正文、字节数及摘要；
    [时间窗口测试](../../tests/m48/m48_role_memory_time_window_test.cpp#L63) 从实际 Record 输入投影出
    唯一的外来消息，核对发送方、正文及接收时间。两项 `--repeat until-fail:3` 均通过。
    重建相关测试后，`ctest --test-dir build/debug -R '^mira_(m48_.*|m36_memory_agent.*|m3_(agent_loop|conversation_loop|conversation_projection|assistant_speech))_test$' -j3 --output-on-failure`
    14/14 通过；架构、文档和 `git diff --check` 检查通过。
    验证到 Record 输入和会话投影，不代表记忆模型一定会将该消息保留为长期记忆。
  - [x] `M48-05u` 跳过没有新增内容的角色窗口整理。按 [DEC-331 §4.3](../decisions/DEC-331-memory-consolidation-lifecycle.md)
    与 [DEC-333 §3](../decisions/DEC-333-memory-agent-multi-source-record-read.md)，在分配 Record 作业前
    检查角色和交接任务的现有游标，全部读完时不启动 worker，也不重复写入时间窗口整理成功事件。
    验证记录（2026-12-21）：Linux Debug、模拟器与脚本模型。修改前，[时间窗口测试](../../tests/m48/m48_role_memory_time_window_test.cpp#L403)
    在首轮已整理、次轮交接尚未结算时等到三次后续扫描，作业启动数不变的断言失败。旧实现
    在 worker 内才发现无需处理，不是重复调用模型。[多来源测试](../../tests/m48/m48_memory_multi_source_recording_test.cpp#L91)
    检查较早前缀可跳过、角色不变时仍补记未读任务，重复提交该范围不再启动作业。
    修复后，三次后续扫描中启动数不变，成功事件保持一条；任务结算后继续补记。两项测试
    `--repeat until-fail:3` 均通过。重建相关目标后，
    `ctest --test-dir build/debug -R '^mira_(m48_.*|m36_memory_agent.*)_test$' -j3 --output-on-failure`
    10/10 通过；架构、文档与 `git diff --check` 检查通过。本项不改变扫描频率和查找结算点的
    读取范围，不验证跨重启恢复。
  - [x] `M48-05v` 将对外发布结果不确定的事实保留到记忆整理输入。按
    [DEC-327](../decisions/DEC-327-external-publication-tool.md) 与
    [DEC-331 §4.1](../decisions/DEC-331-memory-consolidation-lifecycle.md)，沿用统一工具回执、
    `ToolExecuted`、`AssistantSpeech` 和 Record 行为经历，不增设发布记忆通道或重发策略。
    验证记录（2026-12-21）：Linux Debug、模拟器和脚本模型。
    [发布回归测试](../../tests/m48/m48_agent_architecture_test.cpp) 让执行器以相同描述分别返回
    `ExecutionUncertain` 和 `PermissionDenied`。修改前，时间窗口触发的 Record 将前者投影为普通失败，
    行为摘要断言失败。修复后，两种场景各执行一次，下一轮模型回执、两类事件和 Record 工具经历
    均能区分结果，事件未携带目标、正文或错误原文。角色架构测试 `--repeat until-fail:3` 通过；重建后
    `ctest --test-dir build/debug -R '^mira_(m48_.*|m36_memory_agent.*|m3_(agent_loop|conversation_loop|conversation_projection|assistant_speech|tool|tool_executor|tool_loop))_test$' -j3 --output-on-failure`
    17/17 通过；架构、文档与 `git diff --check` 检查通过。
    只验证到整理输入，不代表记忆模型采纳、真实渠道投递或查证送达。
  - [x] `M48-05w` 迟到的内部消息回执解除发送回合的整理等待。按
    [DEC-331 §4.2](../decisions/DEC-331-memory-consolidation-lifecycle.md)，现有时间窗口扫描按调度
    位置判断消息属于哪个回合，扫描完再用仍未结算的消息确定可整理范围，不额外唤醒发送方。
    验证记录（2026-12-21）：Linux Debug、模拟器、脚本模型。修改前，[定时投递](../../tests/m48/m48_agent_architecture_test.cpp)
    和[注入跳过回执](../../tests/m48/m48_role_memory_time_window_test.cpp#L195)均超时等不到发送回合的整理。
    修复后，对外角色定时发给决策角色，投递前不整理，投递后两方各整理一个回合，对外角色仍仅
    推理两次，整理输入止于原结算点；跳过也能解除等待。[任务交接](../../tests/m48/m48_role_memory_time_window_test.cpp#L265)
    的投递回执晚于角色结算时，仍等待任务有效结算，先前完整回合可独立整理。重建相关目标后，
    `ctest --test-dir build/debug -R '^mira_(m48_.*|m36_memory_agent.*)_test$' -j3 --output-on-failure`
    10/10 通过。角色架构和时间窗口测试 `--repeat until-fail:3` 均通过；架构、文档与
    `git diff --check` 检查通过。本项不改变投递机制，不验证跨重启恢复。
  - [x] `M48-05x` 长度窗口按完整旧回合释放前文。按
    [DEC-331 §18](../decisions/DEC-331-memory-consolidation-lifecycle.md)，[裁切位置](../../src/model/agent_role_runtime_context.cpp#L253)
    只选在上次请求历史中已经存在的角色最终回答之后。继续使用该请求的 token 估算，保留最新
    回合，即使未能降到目标水位也不拆开来信与回答。不改变时间窗口、记忆准入或事件保留策略。
    验证记录（2026-12-21）：Linux Debug、模拟器和脚本模型。[回归测试](../../tests/m48/m48_role_memory_recording_test.cpp#L179)
    分别让第一条或第二条来信携带 1100 字节附加正文，第二次模型请求触发整理。修复前第三次
    请求的角色历史分别以旧回答（4 项）或最近回答（2 项）开头，都缺少对应问题。修复后两例
    都只保留最近的问题、回答和新追问（3 项）。重建相关目标后，
    `ctest --test-dir build/debug -R '^mira_(m48_.*|m3_(conversation_loop|tool_loop))_test$' -j3 --output-on-failure`
    9/9 通过，`mira_m48_role_memory_recording_test` 另跑 `--repeat until-fail:3` 全部通过。
    架构、文档和 `git diff --check` 检查通过。
  - [x] `M48-05y` 时间窗口整理后释放已完成的旧回合。按
    [DEC-331 §19](../decisions/DEC-331-memory-consolidation-lifecycle.md#L613)，[角色结算](../../src/model/agent_role_runtime.cpp)
    标出历史位置，[时间扫描](../../src/model/agent_role_runtime_memory.cpp#L318)只使用实际整理到的
    结算点。角色空闲时先写[裁切后的检查点](../../src/model/agent_role_runtime_context.cpp#L357)，
    再释放旧回合，保留最近完整问答。忙时或写入失败留到后续扫描，不重复提交已完成的 Record。
    验证记录（2026-12-21）：Linux Debug、模拟器与脚本模型。[任务交接测试](../../tests/m48/m48_role_memory_time_window_test.cpp#L392)
    在第二轮交接仍未结束时继续到第四轮。改前第四轮请求的历史未通过 5 项断言；改后第一轮
    及工具往返已移除，第二、三轮问答和第四轮输入完整。任务结算后，第五轮只接续第四轮
    问答及新输入。另注入检查点写入失败，恢复写入后原有扫描完成裁切，记忆作业启动次数不变。
    重建相关目标后，`ctest --test-dir build/debug -R '^mira_(m48_.*|m36_memory_agent.*)_test$' -j3 --output-on-failure`
    10/10 通过；`mira_m48_role_memory_time_window_test` 另跑 `--repeat until-fail:5` 全部通过。
    架构、文档及 `git diff --check` 通过。本项不覆盖跨进程恢复、模型压缩和原始事件遗忘。
  - [x] `M48-05z` 长度窗口先整理未结消息之前的完整回合。按
    [DEC-331 §18](../decisions/DEC-331-memory-consolidation-lifecycle.md#L580)，[长度窗口](../../src/model/agent_role_runtime_memory.cpp#L156)
    与时间扫描共用选段结果，[历史释放](../../src/model/agent_role_runtime_context.cpp#L253)不超过实际整理到的回合。
    验证记录（2026-12-21）：Linux Debug、模拟器与脚本模型。[回归测试](../../tests/m48/m48_role_memory_recording_test.cpp#L236)
    不开启时间扫描，第二轮通过 `send_message` 给自己定时发消息，第三轮触发长度窗口。
    修改前未释放第一轮；修改后只启动一次记忆作业，整理到第一轮结算为止。第四轮模型请求中
    第二轮来信、工具调用、回执和回答完整，随后是第三轮问答与第四轮来信，共 7 项。
    重建相关目标后，`ctest --test-dir build/debug -R '^mira_(m48_.*|m36_memory_agent.*|m3_(conversation_loop|tool_loop))_test$' -j3 --output-on-failure`
    12/12 通过，`mira_m48_role_memory_recording_test` 另跑 `--repeat until-fail:5` 全部通过。
    架构、文档和 `git diff --check` 通过。不改变调度与投递，不验证跨进程恢复。
  - [x] `M48-05aa` 让记忆整理区分已结束的任务循环和未验证的动作。按
    [DEC-331 §4.2](../decisions/DEC-331-memory-consolidation-lifecycle.md#L183)，[任务循环](../../src/model/agent_loop.cpp#L737)
    在取得非拒绝回执但未完成验证时，把动作 ID 和停止原因写入既有 `LoopSettled`，由
    [行为经历](../../src/model/behavior_experience.cpp#L140)交给 Record。不改变任务结算、恢复和窗口选段。
    验证记录（2026-12-21）：Linux Debug、模拟器和脚本模型。[动作回归](../../tests/m3/m3_agent_loop_test.cpp#L248)
    修改前未通过未验证动作摘要断言；修改后取消、观察失败、无效判断和不确定执行的摘要均对应
    检查点中待验证的同一动作。明确拒绝、未装配派发器及正常验证不产生该标记。
    [时间窗口测试](../../tests/m48/m48_role_memory_time_window_test.cpp#L381)注入任务分区事件，验证结算失败时
    不提前整理，任务正常结算后 Record 收到动作 ID 和原因。未验证无回执、事件写入失败或真实设备。
    重建相关目标后，`ctest --test-dir build/debug -R '^mira_(m48_.*|m36_memory_agent.*|m4_(checkpoint|recovery)|m3_(agent_loop|action_dispatch|conversation_projection))_test$' -j3 --output-on-failure`
    15/15 通过，`mira_m48_role_memory_time_window_test` 另跑 `--repeat until-fail:5` 全部通过。
    架构、文档和 `git diff --check` 通过。
  - [x] `M48-05ab` 未收到交接消息的独立任务在结算后进入既有 Record。按
    [DEC-331 §4.2](../decisions/DEC-331-memory-consolidation-lifecycle.md#L191)，从
    [创建工具回执](../../src/model/loop_support.hpp#L269)保留任务 ID，供[角色窗口](../../src/model/agent_role_runtime_memory.cpp#L227)
    定位已结算的任务来源。不让决策回合等任务结束；已安排的角色交接仍由发送方处理，跳过后解除占用。
    验证记录（2026-12-21）：Linux Debug、模拟器、脚本模型、共享事件库与 SQLite。
    [双场景测试](../../tests/m48/m48_agent_architecture_test.cpp)修改前独立任务结束后等不到第三次 Record；
    修改后阻塞任务时先完成两个角色回合的整理，释放后不需新消息就能补记。独立执行和对外交接两种场景
    均只收到一次任务循环和任务结算经历，SQLite 仅检索到一条 `task completed`，来源为该任务的
    `LoopSettled`。无新输入时的补记依赖已开启的时间扫描，不验证重启恢复或运行中进度。
    重建相关目标后，`ctest --test-dir build/debug -R '^mira_(m48_.*|m36_memory_agent.*|m3_(agent_loop|tool_loop|conversation_loop|conversation_projection))_test$' -j3 --output-on-failure`
    首轮 13/14，[时间窗口用例](../../tests/m48/m48_role_memory_time_window_test.cpp#L483)的五次结算 ID 顺序断言失败一次；
    未修改代码重跑 14/14 通过。`mira_m48_agent_architecture_test` 与 `mira_m48_role_memory_time_window_test`
    并行 `-j2 --repeat until-fail:5` 各通过 5 次。首轮失败原因未定位，由 Mira Maintainers 在 Linux Debug
    并行回归时继续跟踪。架构、文档和 `git diff --check` 通过。
  - [x] `M48-05ac` 让有事件引用的 `Episode` 摘要按 `Unverified` 进入统一记忆库并可按内容召回。
    按 [DEC-331 §7.3](../decisions/DEC-331-memory-consolidation-lifecycle.md#L364)，不把模型归纳提升为运行时观察。
    修复 M48-05ab 发现的冲突：[Record](../../src/context/memory_agent_jobs.cpp#L805) 将模型候选设为
    `Unverified`，旧类型规则要求 `Observed`，导致有效的情节摘要也被拒绝。[统一类型规则](../../src/context/memory_contracts.cpp#L393)
    现在允许有来源的未验证情节，[Recall](../../src/context/memory_agent_jobs.cpp#L31) 在展示时标注 `[unverified]`。
    验证记录（2026-12-21）：Linux Debug、模拟器、脚本模型和 SQLite。修改前以下三项均复现失败，修改后均通过：
    [类型校验](../../tests/m4/m4_contracts_test.cpp#L436)接受有事件出处的 Agent 情节，拒绝空来源、空 ID 或错误作用域；
    [记忆模型](../../tests/m36/m36_memory_agent_model_test.cpp#L32)经内置处理器解析候选、拒绝越界引用并按关键词召回带标记的摘要；
    [角色任务](../../tests/m48/m48_agent_architecture_test.cpp)由脚本处理器提交引用 `MiraTaskAgentSettled` 的摘要，
    独立任务和交接任务都可分别查到 `Release review` 摘要与 `LoopSettled` 的 `task completed` 事实，
    各一条，来源和验证等级各自正确。未验证真实模型生成摘要的质量，未对历史已跳过的候选做补录。
    重建相关目标后，`ctest --test-dir build/debug -R '^mira_(m48_.*|m36_memory_agent.*|m4_(contracts|consolidation|sqlite_memory|memory_retrieval|memory_embedding|memory_lexical|claim_key|extraction_supply|write_evolution))_test$' -j3 --output-on-failure`
    19/19 通过，架构、文档和 `git diff --check` 通过。
  - [x] `M48-05ad` 将事件库追加时间与事件内容一起送入[内置 Record 模型](../../src/context/memory_agent_model.cpp#L454)。
    按 [DEC-331 §5](../decisions/DEC-331-memory-consolidation-lifecycle.md#L273)，不改变窗口、排序、事实有效期或记忆写入时间。
    验证记录（2026-12-21）：Linux Debug。[脚本 Provider](../../tests/m36/m36_memory_agent_model_test.cpp#L135)
    在修改前复现文件事件库经 Record 送到模型时缺少时间，修改后通过。另用固定时间的事件页核对跨 UTC
    午夜的 `PersistedWall`、`AppendProcess` 和时间未知的 `UnavailableLegacy`，请求中的时间、正文与索引
    一一对应。此项只验证请求内容，不验证真实模型的时间推理质量或跨进程恢复。重建相应目标后，
    `ctest --test-dir build/debug -R '^mira_(m48_.*|m36_memory_agent.*)_test$' -j3 --output-on-failure`
    10/10 通过，架构、文档和 `git diff --check` 通过。
  - [x] `M48-05ae` 按 [DEC-331 §22](../decisions/DEC-331-memory-consolidation-lifecycle.md#L695)，
    让 Record 从[任务结算事件](../../src/model/task_agent_runtime.cpp#L450)取得任务认领时的原始目标。
    验证记录（2026-12-21）：Linux Debug、模拟器、脚本模型与 SQLite。[双场景测试](../../tests/m48/m48_agent_architecture_test.cpp)
    不再预填摘要，改从结算事件读取目标与结果。修改前独立任务按目标查不到摘要；修改后，独立和交接任务
    分别按各自目标查到一条 `Unverified` 情节，`Observed` 结算事实仍单独保存。命中默认敏感标记的
    [测试目标](../../tests/m48/m48_agent_architecture_test.cpp)不进入结算事件，结果仍在。另用构造的任务事件核对
    [内置 Record 请求](../../tests/m36/m36_memory_agent_model_test.cpp#L136)保留目标、结果并去掉任务 ID。
    未验证真实模型归纳质量或超长目标；目标计入现有 `max_source_bytes`，敏感标记不保证识别所有凭据。
    重建相关目标后，`ctest --test-dir build/debug -R '^mira_(m48_.*|m36_memory_agent.*)_test$' -j3 --output-on-failure`
    10/10 通过，架构、文档和 `git diff --check` 通过。
  - [x] 移除 `InteractionCoordinator` 的历史记忆装配路径：删除 `set_memory_service()`、
    `MemoryWork`/settled-memory 恢复、偏好意图和忘记 API 及其旧实现文件；保留协调器的输入台账、
    路由、投递和宿主控制职责。旧 M30 协调器记忆测试不迁移为新入口；直接记忆与 M48 Runtime
    测试继续保留。该切片不解锁 `ManagedConversation::open()` 或 Mirage 接线。详见
    [DEC-335](../decisions/DEC-335-remove-interaction-memory-path.md)。
  - [x] 移除历史 `offer_to_memory()` / `offer_memory_agent_record()` 证据入口；角色行为只通过
    canonical 事件与 Runtime-owned `MemoryAgentService::Record` 进入记忆整理，避免保留一条
    不具备准入、评分和整理语义的第二记忆路径。验证记录（2026-12-21）：代码搜索确认无生产调用，
    `mira_core`、受影响的角色/记忆测试、文档检查和架构检查通过；未改变 Record 的窗口协调、
    安全封闭、持久游标恢复或宿主接线边界。详见 [DEC-334](../decisions/DEC-334-remove-memory-offer-seam.md)。
  - [x] 任务阶段、任务终态及跨角色交接沿用原始事件分区；持久进度按来源推进，重开无新输入也能补记。
    业务角色从同一记忆库取回已整理内容。覆盖文件事件库和 SQLite 的正常关闭与重开，非进程强杀。
- [x] `M48-13` 统一对外发布工具边界：内部收件只接纳外部消息并唤醒对外智能体（`receive` 后由 B03 联验）；只有显式
  `publish_external` 工具调用才产生外部发布尝试。工具执行器可由 Mira、宿主适配器或已准入的
  外部/MCP 工具提供；普通模型文本不自动发送。真实渠道装配、外部工具副作用审查和投递查证仍待后续。
  - [x] 角色装配限制验证：`publish_external` 仅在存在发布执行器时装配给对外智能体，
    决策角色不接收该工具；新增测试覆盖对外显式发布和决策角色工具目录隔离。
  - [x] 失败/不确定交付证据验证：发布执行器返回 `ExecutionUncertain` 时，工具执行事件保留
    `failed=true`，模型下一轮收到失败回执，且不会把结果当作已送达；真实渠道交付仍未接入。
- [x] `M48-12` 约定工具和到期通知。验证决策角色能查询全部当前约定、调整、撤销、记录履行；
  一次和重复到期只唤醒决策，可不履行。定时消息不创建承诺，复用内部时间调度。
  - [x] Core 约定工具接线切片：`commitment_list`、`commitment_adjust`、
    `commitment_cancel`、`commitment_fulfill` 只装配给决策角色；使用
    `ICommitmentService` 抽象，不让 `mira_core` 依赖 `SqliteGoalStore`。调整和结算均携带
    expected revision 与 evidence ID，冲突由服务显式拒绝。
  - [x] 状态层适配器已接入 `SqliteCommitmentService`：固定绑定一个 `GoalOwner`，复用
    `SqliteGoalStore` 的列表、revision 校验、修订和结算事务；不复制约定状态，也不让 Core
    直接接触 SQLite。适配器测试覆盖跨 owner 隔离、调整证据、revision 冲突、结算和取消。
  - [x] 到期查询已加入同一 `ICommitmentService` 状态边界：`due(cutoff)` 只发现绑定 owner
    下已到期且仍为 Pending 的约定，不通知角色、不创建任务；SQLite 适配器复用现有
    `SqliteGoalStore::due` 分页查询并保持 owner 隔离。
  - [x] 持久通知去重已落在状态层：`notify_due` 以 `(owner, commitment, due_at)` 为幂等键，
    重复调用返回首次 evidence，不重复产生通知记录；`goal_due_notifications` 随状态库迁移到
    schema `1.13`，重开同一 SQLite 数据库后仍能重放首次 receipt。测试覆盖同进程重放和重启恢复。
  - [x] 统一通知调度已接线：由 Kairo one-shot timer 驱动下一次 `due` 发现，复用统一
    `send_message` 只投递给决策角色；通知使用持久 receipt 的 evidence 作为稳定消息 ID，重启后
    恢复未结 timer，并对已 Delivered 的消息去重。发送拒绝不会把可重试的 commitment-due 消息
    永久结算；不添加临时扫描器、宿主入口或第二调度器。详见
    [DEC-326](../decisions/DEC-326-commitment-tools-core-seam.md)。
  - [x] 部署主体绑定 `GoalOwner`，真实 SQLite 一次约定和周期计划均走决策收件；连续两期、重开、改期和撤销已验。
    宿主身份认证与整个渠道交付不属于内部联验。

### M48：唯一 `open + receive` 装配依赖审计（历史，2026-12-25）

按 [DEC-328](../decisions/DEC-328-managed-conversation-assembly-gate.md) 完成 Mira-only 装配
依赖核对。审计时 `ManagedConversation::open` 因事件/工件/记忆/上下文/任务能力、输入映射、
显式对外发布和逆序关闭证据未闭合而保持 `UnsupportedCapability`。本次不接 Mirage/Miracle，
不把宿主旧历史或临时 AgentLoop 接回入口。后续正式装配与逆序关闭证据见 [M46 §2.16](m46-conversation-capability.md)。


### M48-05 行为经历投影切片（2026-12-21，独立于对话视图）

新增 `src/internal/mira/behavior_experience.hpp` 与
`src/model/behavior_experience.cpp`，从既有事件存储只读重建任务经历投影，覆盖工具执行/跳过、
观察、恢复观察、动作日志（准备、派发、回执、不确定）、验证、恢复验证和任务循环结算。
该投影不创建第二事件库、不维护独立游标，也不修改 `ConversationEntry`；对话视图仍只表达
用户/角色消息、助手发言和对话结算，行为经历作为后续记忆记录与整理的独立证据源。

识别到的事件若载荷不可解析则 fail-closed 返回 `DataLoss`，未识别事件继续忽略；支持按
`TaskId` 过滤而不改变事件顺序。`mira_m3_conversation_projection_test` 覆盖对话视图不被
动作/观察/验证事件污染、五类经历顺序及损坏载荷拒绝；
`mira_m36_memory_agent_test` 覆盖 Record 处理器收到有序行为经历而不改变原始事件引用边界。

本切片已将可重建经历投影接入 `MemoryAgentService` 的 Record 输入：同一事件页被只读投影后，
作为记忆模型理解顺序的辅助证据传入；模型引用仍通过原始事件索引回到规范事件来源，未创建第二事件库。
动作日志解析复用既有 `ActionJournal` 内部解析器，避免行为投影维护第三套动作日志语法。
这仍未宣称记忆角色评分、长期整理或 provenance/source identity 级去重已经完成。

### M48-05 角色回合到记忆 Record 接线切片（2026-12-21）

`AgentRoleRuntime` 现在使用 `MiraRuntime` 唯一持有的 `MemoryAgentService`。对外和决策角色各自
绑定一个长期 `MemoryWorkId`，角色事件统一写入 `AgentRoleRuntime` 的 `event_session_`；每次角色
回合追加 `MiraAgentRoleLoopSettled` 后，使用同一工作身份、`Agent` scope 和控制上下文提交
`MemoryAgentMode::Record`。当 Record 返回 `more_pending` 时继续消费后续页，不创建第二事件库、
第二 AgentLoop 或宿主侧记忆 owner。

`MiraRuntime` 在配置顺序允许的情况下自动完成 Runtime 与角色的接线，并从部署环境 session（无则
在只有一个 session 时使用该 session）取得 `PrincipalContext`。绑定失败会回滚本次已绑定的全部
角色工作，避免角色持有未登记的部分服务。Record 失败不改变角色回合结算，只追加
`MiraAgentRoleMemoryRecordFailed` 事件供 Observer/审计查询。

验证证据：`tests/m48/m48_role_memory_recording_test.cpp` 构造 Runtime、MemoryAgentService、
AgentRoleRuntime 和 processor，接收外部输入后验证角色结算事件进入 Record，并通过统一
`IMemory::query()` 查到整理出的 `Episode`。本切片完成的是角色回合到现有 Record/IMemory 路径的
真实接线，不代表窗口协调、持续事项边界、上下文裁切、遗忘容量治理、稳定身份持久化恢复或
Mirage/Miracle 接入已经完成。

### M48-05 对外发布工具契约切片（2026-12-21）

按 [DEC-327](../decisions/DEC-327-external-publication-tool.md) 修订对外行动边界：`receive` 只
接纳并唤醒对外智能体，不等待回复；对外智能体只有显式调用 `publish_external` 工具才会产生
外部发布尝试。新增 `ExternalPublisher` 注入边界，实际执行器可由 Mira、宿主适配器或已准入的
外部/MCP 工具提供；工具只装配到对外角色，普通模型文本不会自动发送。调用参数在对话事件中
脱敏，工具返回的结构化结果由统一工具执行记录保留。

验证：`cmake --build build/debug -j10`、`ctest --test-dir build/debug -j4 --timeout 90 --output-on-failure`
（224/224）、`python3 tools/check_architecture.py .`、`python3 tools/check_platform_boundary.py .`、
`python3 tools/check_docs.py .` 和 `git diff --check` 均通过。`mira_m48_agent_architecture_test` 覆盖普通
文本不调用发布器、显式工具调用传递目标与正文，以及发布工具只出现在对外角色的工具快照中。
本切片不宣称已完成真实渠道交付、外部工具副作用审查、投递查证或 Mirage 接入；M48-13 仍未完成。

### M48-05 记忆重要性评分切片（2026-12-21）

记忆模型的 Record 契约现在要求每条候选提供 `importance.uniqueness` 与
`importance.mira_relevance`，两者都使用 `[0,1]`。原先预留的
`importance.mira_emotional_state` 已移除：产品定义中的情绪维度指 Mira 自己在经历当时的
状态，但当前没有该状态的真实生产来源，因此模型不得从外部说话人的语气或文本自行推断，
也不得以零或中性值伪造。待自维持状态系统实际接线后，是否恢复这一维度需重新审查。
Runtime 以 0.4/0.4 的权重聚合已提供的两个分量，结果写入已有 `MemoryRecord.importance`，
仍只作为容量取舍/检索先验，不改变真实性、权限或期限判断。

模型输出校验拒绝缺少独有性或 Mira 相关度、越界或非数值的评分；没有真实模型处理器的
确定性候选保留默认中性值。`mira_m36_memory_agent_model_test` 覆盖真实模型输出、持久化聚合值、
提示语义及缺失情绪的重归一化。情绪状态的生产来源、固定周期容量治理和遗忘清理仍未在本切片中实现。来源身份切片已在
共享 `MemoryConsolidator::consolidate_candidates` 准入点完成：以原始 `EventId` 作为来源身份，
保留首次出现顺序、删除重复 ID，并将候选 `evidence` 与 `MemoryRecord.provenance` 做并集；
因此模型重复 citation 与旧候选只写首个来源两类情况都收敛到同一持久化语义，nil 来源会显式拒绝。

### 既有实施与验证记录

- [x] `M48-01` 在共享循环规格中显式记录四类角色身份；任务角色默认使用 Task，事件
  审计携带角色身份。该切片不宣称正式自动接线。

### M48-01 验证记录

2026-12-21：`cmake --build build/debug -j10` 通过；`ctest --test-dir build/debug -j4
--timeout 90 --output-on-failure` 全量通过（224/224）；`python3 tools/check_architecture.py .`、
`python3 tools/check_platform_boundary.py .`、`python3 tools/check_docs.py .` 和 `git diff --check`
通过。该验证只确认角色字段、共享循环和事件审计的编译及现有回归兼容性，不把角色身份
字段解释为 M48 正式生产自动接线。
- [x] `M48-02` 建立 Mira 内部角色运行协调者，持有模型、工具、事件和工件依赖，统一
  创建任务角色上下文；`start_parent()` 不再作为宿主任务入口。

### M48-02 验证记录

2026-12-21：新增 `TaskAgentRuntime` 作为 Mira Core 的唯一任务角色激活边界。
`MiraRuntime::configure_task_agent_runtime()` 一次性持有模型路由、Provider、事件和工件
依赖；`activate_task_agent()` 复制内部协调器所有权后再调用现有
`SubagentCoordinator::start_parent()`，避免 Runtime admission lock 与任务认领重入死锁。
触发来源和到期派发接线遵循 [DEC-323](../decisions/DEC-323-task-activation-triggers.md)。
激活仅接受 `Idle` 任务，重复激活由内部所有者返回 `AlreadyExists`；关闭路径先请求
取消，再关闭并回收已有协调器。没有新增 AgentLoop、线程池、调度器或 Harness 预算。

验证证据：`cmake --build build/debug --target mira_m48_agent_architecture_test -j10`
通过；`./build/debug/tests/mira_m48_agent_architecture_test` 通过。测试覆盖 Runtime
内部激活、共享任务循环执行、重复激活拒绝和关闭回收。该切片尚未接入决策立即派发和
自主状态触发；到期派发接线在 M48-03 第一切片中验证，也尚未接入 Mirage/Miracle。

### M48-03 原任务激活切片（到期直启已被替代）

  2026-12-21：完成统一激活契约和到期派发的第一切片。新增
  `TaskAgentActivationRequest` 和四种触发来源，`MiraRuntime` 统一转交给 Mira-owned
  `TaskAgentRuntime`；当 Runtime 已配置任务运行时，到期与递归到期派发改用
  `TaskAgentTrigger::Scheduled`，不再选择传入的 starter 回调。

  复核后撤销错误的第二切片：`InteractionCoordinator` 曾把新外部输入直接以
  `TaskAgentTrigger::Immediate` 激活任务智能体。这违反对话入口应先进入对外智能体、再由
  决策智能体决定是否派发任务的架构，因此已移除。当前对话/交互协调边界只接纳并记录输入，
  不负责唤起任务智能体；对话进入对外智能体的正式内部运行边界属于后续 M48-05，不能用任务
  激活临时替代。`Immediate` 仅保留为 Mira 内部决策路径的审计触发类型。

  验证记录：`mira_m48_agent_architecture_test`、`mira_m30_coordinated_goal_dispatch_test`
  构建并通过；M48 测试明确验证交互入口不会激活任务智能体。`check_architecture.py`、
  `check_platform_boundary.py`、`check_docs.py` 和 `git diff --check` 通过。未执行带参数的
  crash probe；该程序无参数运行按设计返回用法状态 2，不作为失败回归。
- [x] `M48-04` 完成任务闭环：观察、模型决策、工具/环境动作、重新观察、效果查证、目标
  验证、Runtime 终态和必要交付相互区分。任务主路径已收敛到 Mira 内部唯一 `AgentLoop`；
  宿主不再组建 `SubagentCoordinator` 任务循环。

### M48-04 统一任务 AgentLoop 接线（2026-12-21）

`TaskAgentRuntime::start()` 现在从已认领的任务构建共享 `AgentLoop`，装配任务环境、统一工具注册表、
动作分派器和 `ILoopVerifier`，并通过 Kairo blocking worker 运行。任务执行不再依赖旧的
`SubagentCoordinator::start_parent()`，也没有新增任务专用循环、线程池或宿主编排入口。循环返回的
`Observed`、`Reasoned`、`Acted`、`Verified`、`Recovering` 阶段由 `MiraRuntime::advance_task_state()`
投影到唯一的任务状态所有者；最终结算只接受 verifier 认可后的 `Completed`，否则记录 `Failed` 或
`Cancelled`。模型文本中的 `done` 不再直接结算任务。

启动阶段在 verifier、动作分派器、Runtime 认领、任务注册或 Executor worker 拒绝时会清理已认领任务，
避免留下 `Observing` 孤儿任务。循环异常、取消和迟到结果均不会复活终态；`MiraTaskAgentSettled`
只记录任务 ID、结果、阶段序列、恢复/修复计数及安全摘要，不复制完整模型输出或敏感动作参数。
任务仍可通过统一 `send_message` 接收内部消息；Mirage 的唯一 `open + receive` 装配、外部渠道交付、
Workflow 接续和 Miracle 重构不在本切片中提前接入。

涉及代码：[任务运行时](../../src/model/task_agent_runtime.cpp)、[Runtime 任务状态投影](../../src/runtime/runtime.cpp)、
[核心命令契约](../../include/mira/core_contracts.hpp)；测试：[M48 Agent 架构测试](../../tests/m48/m48_agent_architecture_test.cpp)。

验证证据：`cmake --build build/debug -j10` 成功；`ctest --test-dir build/debug -j4 --timeout 90
--output-on-failure` 全部通过（224/224，含 `mira_m48_agent_architecture_test`）；
`python3 tools/check_architecture.py .`、`python3 tools/check_platform_boundary.py .`、
`python3 tools/check_docs.py .` 和 `git diff --check` 通过。该切片尚未宣称真实 Mirage/设备动作或
外部对话入口已完成接线。

### M48-05 原角色交接切片（历史记录，专线与手动推进已撤）

  2026-12-21：完成 M48-05 第一切片。新增 Mira-owned `AgentRoleRuntime`，由
  `MiraRuntime::configure_agent_role_runtime()` 持有四类角色的独立上下文和交接记录。
  外部消息只能进入对外角色的单一时间序列；对决策角色的提供必须通过显式
  `offer_agent_signal_to_decision()`，不会因为接纳外部消息而自动唤起决策、创建任务或
  触发工具。决策派发只能经 `dispatch_decision_task()` 进入既有唯一
  `activate_task_agent()`，强制审计为 `Decision` 触发；记忆角色通过显式记录候选接收主路径
  外的整理输入。该切片只建立职责和接线边界，不把模型输出、记忆评分或 `open + receive`
  公开入口提前接入，也没有新增 AgentLoop、调度器或预算。

  验证证据：`mira_m48_agent_architecture_test` 构建并通过；测试证明外部接纳只改变对外
  上下文，显式提供后才进入决策上下文，且任务在决策派发前保持 `Idle`。事件记录不写入
  外部正文，仅记录角色、输入 ID、顺序和字节数。该切片仍不宣称对外角色已经完成模型推理、
  工具调用或渠道交付；这些能力需在后续 M48-05/M48-06 完成后接入唯一 `open + receive`。

  2026-12-21：完成 M48-05 第二切片。`AgentRoleRuntime` 可选装配一个共享
  `ModelGateway`，当时为对外、决策角色各持有一个 `ConversationLoop` 实例（M48-06 改为每轮独立实例）。
  `accept_external()` 与 `offer_to_decision()` 仍只接纳和记录；只有内部显式调用
  `advance_outward_agent()` 或 `advance_decision_agent()` 才会把已接纳内容送入对应循环。
  两个循环均由 Kairo blocking worker 管理，返回共享 future，完成后记录角色结算事件；不创建
  角色专用 loop、第二调度器或公开对话入口。该切片未接入外部工具授权、渠道交付、任务结果回传
  或记忆评分。

  验证证据：`mira_m48_agent_architecture_test` 构建并通过；测试证明模型 provider 在外部
  接纳后仍无调用，显式推进后对外和决策各完成一轮，并复用同一个 provider/ConversationLoop
  实现。
- [x] `M48-06` 验证内部取消、关闭、迟到模型响应、迟到动作结果和 Executor 提交拒绝；
  通过后才恢复 B03 唯一 `open + receive` 装配。

  2026-12-21：第一切片 `8d848b8` 接入角色协作取消与 owner 关闭；同时加入的角色接管
  与资源占用边界冲突，按 [DEC-324](../decisions/DEC-324-internal-role-handoff-boundary.md)
  撤销，不沿用其接管测试作为验收证据。真实桌面占用与恢复另按 [S15](../design/implementation-sequence.md) 验证。

  2026-12-21：删除 `AgentRoleRuntime` 的接管标志、推进阻断、停止和释放入口、释放事件及
  `MiraRuntime` 转发。保留共享循环、内部协作取消与关闭，未添加替代控制通道。生产文件净减
  55 行（4 增、59 删）。[角色测试](../../tests/m48/m48_agent_architecture_test.cpp)
  覆盖正常取消、模型忽略取消后返回、迟到回答结算为 `Cancelled`、下一轮无需释放即可回答、
  关闭后拒绝推进。当时尚缺 Executor 提交拒绝专项、迟到动作结果与角色结果交接，B03 仍阻塞。

  验证：Linux Debug `cmake --build build/debug -j10` 成功；`ctest --test-dir build/debug -R m48`
  1/1、`ctest --test-dir build/debug -j4 --timeout 90 --output-on-failure` 225/225 通过。
  架构检查（16 项既有基线）、平台边界检查、文档检查和 `git diff --check` 均通过。

### M48-06 历史控制路径清退（2026-12-21）

按 [DEC-324](../decisions/DEC-324-internal-role-handoff-boundary.md) 第 7、8 条推进：先移除宿主控制、
会话接管及向子工作与流程的传播，验证内部取消、任务隔离、关闭和失效代次；再清理 Workflow 人工裁决。
不增加宿主替代入口，不改 Mirage 的实际输入释放机制。

- [x] **宿主和会话接管清退**。从[公开服务](../../include/mira/managed_conversation.hpp)移除
  `HostAccess::Control`、`control`、`inspect_control` 及其请求、回执；保留只读查询、停止等待、
  关闭和人工定义流程。移除[会话与任务状态](../../include/mira/core_contracts.hpp#L310)中的接管状态、
  两个命令、检查点触发标签、SubAgent 接管别名和 Workflow 接管分支。会话 `environment_epoch`
  仅由旧释放命令递增，连同导航中的空比较一起撤销；保留[观察、任务代次、授权及导航配置检查](../../src/workflow/workflow_runtime.cpp#L2184)。
  关闭仍可请求环境中断；[会话关闭](../../src/runtime/runtime.cpp#L528)不检查中断返回值，不充当输入释放证明。
  此变更要求使用新头文件重新编译，无旧数据迁移。B03 仍阻塞。

  证据：[共享环境下的两个任务](../../tests/m45/m45_runtime_convergence_test.cpp#L82)中，暂停 A 使其旧操作失效且拒绝新操作，
  B 可在 A 暂停期间取得操作并在 A 恢复后正常结算，期间没有中断共享环境。
  [Workflow 恢复](../../tests/m9/m9_control_test.cpp#L216)重新观察，过时场景不继续；
  [取消承载任务](../../tests/m14/m14_recovery_test.cpp#L573)后恢复尝试不消费模型响应。
  在 `src include tests adapters examples` 中检索 `takeover|humancontrolled|HostControl|inspect_control`（忽略大小写）无命中。

  验证：Linux Debug `cmake --build build/debug -j10` 成功；`ctest --test-dir build/debug -j4 --timeout 90 --output-on-failure`
  最终 225/225 通过，包含安装消费、子执行生命周期、到期派发与进程终止恢复矩阵。架构（16 项既有基线）、
  平台边界、文档及 `git diff --check` 通过。未运行真实设备或切换宿主；S15/B08 补测责任与条件见下。

- [x] **Workflow 运行中人工裁决清退**。原 `4c7e4de:src/workflow/workflow_runtime.cpp:1960,4007`
  两条人工等待路径和 `:3202,3768` 的待批准补丁路径一起撤销。移除 `Interactive`、`WaitingUser`、
  `request_user_input`、裁决 ID、两类裁决事件、运行中补丁队列及旧协议映射。保留人工预先定义流程。
  [局部恢复耗尽](../../src/workflow/workflow_runtime.cpp#L1871)后旧策略仍决定失败或进入 `WaitingAgent`；
  [新修补](../../src/workflow/workflow_runtime.cpp#L3017)只在允许智能体介入的等待点提交，
  [写回](../../src/workflow/workflow_runtime.cpp#L3312)前复核运行与补丁代次。旧内部恢复模型不再请求宿主裁决：
  无效响应、补丁拒绝等在修复耗尽时以 `Aborted` 结束本次尝试，不替任务作继续或取消决定。

  证据：[运行中拒绝补丁、终态重放与冲突](../../tests/m10/m10_patch_test.cpp#L74)、
  [脚本模型通过注册表修补](../../tests/m10/m10_interaction_test.cpp#L136)、
  [旧动作不重发工具且不改变等待状态](../../tests/m14/m14_recovery_test.cpp#L148)、
  [再次失败后明确取消](../../tests/m15/m15_eval_profile_harness.cpp#L1428)及
  [18 类事件编码](../../tests/contract/workflow_event_encoding_test.cpp#L19)。
  `src include adapters examples` 中未发现裁决入口或排队补丁引用；`attempt_recovery` 和 `start_recovery*`
  只见内部声明、实现与自身转调。**尚无原任务 AgentLoop 自动接手失败的生产接线**，不以测试代替。

  验证：Linux Debug `cmake --build build/debug -j10`，`ctest --test-dir build/debug -j4 --timeout 90 --output-on-failure`
  225/225 通过。架构（16 项既有基线）、平台边界、文档与 `git diff --check` 通过。未切换宿主或运行实体桌面，
  S15/B08 补测条件及责任人见下。角色提交拒绝与迟到工具回执见下一切片，B03 仍阻塞。

### M48-06 角色提交拒绝与迟到工具回执（2026-12-21）

- **复现。** 在 `2243b56` 上，先推进已过期的 `a`，再推进正常的 `b`，首个实际模型请求中
  仍出现 `a` 的 `expired-only`。旧实现启动 worker 前就向常驻循环入队，首轮未消费的消息会留给
  下一轮；同时按输入 ID 注册 worker，停止并不注销名称。
- **修正。** [角色推进](../../src/model/agent_role_runtime.cpp)按 Runtime 和角色复用 Kairo
  注册项，上一轮退出后再启动。[实际执行](../../src/model/agent_role_runtime.cpp)才创建本轮
  收件箱并注入输入。角色仍持有原时间序列；本项不代表已将连续历史装配进模型请求。
- **拒绝与异常。** [专项测试](../../tests/m48/m48_agent_architecture_test.cpp)验证多轮注册项
  数量不增长、过期输入不串轮。同一 Executor 上重名注册连续两次被 Kairo 拒绝，调用方收到
  `ResourceExhausted`，有拒绝事件，无消息注入、模型调用或虚假结算；决策角色仍可推进。
  结算事件写入抛异常时，调用方从 future 收到错误。
- **迟到回执。** [对外角色](../../tests/m48/m48_agent_architecture_test.cpp)在首个工具执行中
  拒绝同角色重入，内部取消或关闭等待超时后，工具迟到成功仍只记一次执行，第二个调用不执行，
  不再推理。取消后可推进新输入，关闭超时后可再次等待回收。[任务角色](../../tests/m48/m48_agent_architecture_test.cpp)
  经 `activate_task_agent()` 和 `cancel_task()` 验证迟到回执不改变已取消任务的终态、代次或控制序号。

Linux Debug：`cmake --build build/debug -j10` 成功；`ctest --test-dir build/debug -R m48 --repeat until-fail:50 --timeout 20 --output-on-failure`
连续 50 次通过；`ctest --test-dir build/debug -j4 --timeout 90 --output-on-failure` 全量 225/225 通过。
架构（16 项既有基线）、平台边界、文档检查及 `git diff --check` 通过。

本次使用 `BuiltinToolRegistry` 受控工具，不证明真实平台效果或资源释放。未接 Mirage，设备补测按下文
S15/B08 执行。当时角色结果交接、M48-04 原操作效果与目标验证仍未完成，不能凭 `Answered` 或工具成功
认定任务完成。M48-06 保持未完成，B03 仍阻塞。

### M48-04/05 父执行向决策角色交接工作报告（2026-12-21）

> Superseded：下列代码位置、测试及结论对应 `ac3688c`，由 M48-07 撤销自动汇报。

- **原缺口。** 在 `ba22a0c` 上，先提供一条对外信号，再由决策角色派发任务。父执行返回了回答，
  但[决策输入仍只有原信号](../../tests/m48/m48_agent_architecture_test.cpp)。
  [任务认领](../../src/runtime/runtime.cpp#L510)只将 `Idle` 推进为 `Observing`，没有完成证据。
- **交接。** 按 [DEC-324](../decisions/DEC-324-internal-role-handoff-boundary.md) 和
  [任务交接 §2.3](../design/task-handoff.md)，[父执行](../../src/model/subagent.cpp#L332)收齐子工作后，
  在原 future 发布前向启动时已装配的[决策上下文](../../src/model/agent_role_runtime.cpp)交一份报告。
  复用现有决策输入顺序、父执行 ID 和角色摘要长度，按 UTF-8 边界截断并标注。交接事件只写元数据，
  决策角色显式推进才收到报告；不另起 worker、轮询器、宿主回调或模型请求。
- **实际验证。** 脚本模型先调用注册的 `echo`，再回答；此时只有两次模型请求，决策输入已增加一条，
  对外序列未变。显式推进决策后第三次请求包含 `Answered`、一次工具执行和 `Observing`，没有原工具
  参数或外来正文。任务仍无终态或完成证据。[模型拒绝](../../tests/m48/m48_agent_architecture_test.cpp)
  交 `Failed` 报告；交接事件写入失败则原 future 返回 `DataLoss`，决策输入不增加，不重跑。
  此处 `Scheduled` 是统一激活参数，不代表实际定时器触发。
- **取消与关闭。** 首版在等待子工作前取样取消状态，测试在 `SubagentParentSettled` 写入时发出取消，
  仍错误新增了决策输入。现将正常收尾和停止父 worker 分开，[收齐后再检查取消](../../tests/m48/m48_agent_architecture_test.cpp)，
  丢弃迟到回答。任务取消后迟到的工具回执仍有执行记录，不再上报为可用回答。
  [已关闭的决策角色](../../tests/m48/m48_agent_architecture_test.cpp)在任务认领前拒绝派发。

Linux Debug：`cmake --build build/debug -j10` 成功；`ctest --test-dir build/debug -R m48 --repeat until-fail:50 --timeout 20 --output-on-failure`
连续 50 次通过；`ctest --test-dir build/debug -j4 --timeout 90 --output-on-failure` 全量 225/225 通过。
架构（16 项既有基线）、平台边界、文档检查及 `git diff --check` 通过。

本次只验证内部报告，不验证自主决策、任务续接、原操作效果、真实目标达成、Runtime 终态或对外交付。
M48-04/05/06 未整项完成，B03 仍阻塞。未接 Mirage/Miracle，未运行设备测试；Mira Maintainers 和
Mirage 集成者在 S15/B08 具备隔离设备和真实桌面工具后补测。

### M48-07 撤销父执行自动汇报（2026-12-21）

- **先复现。** 在 `4c12da6` 的生产实现上，仅更新[任务回答测试](../../tests/m48/m48_agent_architecture_test.cpp)，
  `ctest --test-dir build/debug -R m48 --timeout 20 --output-on-failure` 失败于第 145 行：
  父执行收尾后，决策输入 ID 列表不再等于原列表。没有角色要求发送这条报告。
- **撤销。** [任务提示](../../src/model/subagent.cpp#L264)只陈述角色身份。[父执行](../../src/model/subagent.cpp#L325)
  收齐子工作、核对审计结果和取消后返回原执行结果，不再持有角色运行时或调用 `offer_task_report`。
  此前的对外信号工具注册位于[角色工具视图](../../src/model/agent_role_runtime.cpp)，现由统一收件替代单独的对外→决策专线。
- **行为验证。** 脚本模型调用一次 `echo` 后回答，共两次模型请求，决策只收到原来的显式信号；
  任务仍为 `Observing`，没有目标完成证据。[拒绝信号事件写入](../../tests/m48/m48_agent_architecture_test.cpp)
  时，模型拒答仍返回 `Failed`，显式发信返回 `DataLoss` 且不入队。
  [收尾期间取消](../../tests/m48/m48_agent_architecture_test.cpp)丢弃迟到回答，角色关闭后派发不认领任务。

Linux Debug：`cmake --build build/debug -j10` 通过；`ctest --test-dir build/debug -R m48 --repeat until-fail:50 --timeout 20 --output-on-failure`
连续 50 次通过；`ctest --test-dir build/debug -j4 --timeout 90 --output-on-failure` 全量 225/225 通过。
`python3 tools/check_architecture.py .`（既有基线 16 项）、`python3 tools/check_platform_boundary.py .`、
`python3 tools/check_docs.py .` 和 `git diff --check` 通过。

本次不代表行为自动入记忆、消息唤醒或连续对话已经接通；B03 仍阻塞。未接 Mirage/Miracle，
未运行设备测试；Mira Maintainers 和 Mirage 集成者在 S15/B08 具备真实桌面工具与隔离设备后补测。

### M48-03 撤销到期直启与专用续派（2026-12-21，部分完成）

- **删除前**（`a636079`）：`src/storage/goal_dispatch_poller.cpp:217,249` 先准备一次或周期绑定；
  `src/storage/coordinated_goal_dispatch.cpp:467,542–576` 提交任务再选内部启动或宿主回调。
  `src/storage/coordinated_goal_recovery.cpp:453,536,638,770` 恢复时也可提交后继任务。仓内调用只见于旧测试，
  不是已上线的宿主接线。以上模块、专用准入头和装配已删除，没有另建通知通道。
- **当时边界**（`5fbfb4f`）：`src/runtime/runtime.cpp:192`、`src/model/agent_role_runtime.cpp:296`、
  `src/model/task_agent_runtime.cpp:41` 仍要求调用者预先准入任务，再显式传入 `TaskId`。
  这个只见于测试的派发方法已在下一切片撤销，不再作为现行入口。
- **保留证据**：[履行测试](../../tests/m30/m30_goal_fulfillment_test.cpp#L403)直接核对重开后的绑定、当前授权、
  完成事件和幂等结算。移除两个只测试旧派发的 CTest 及其回调重投场景。
  [进程终止矩阵](../../tests/m30/m30_goal_evidence_crash_probe.cpp#L14)分别检查一次、重复到期查询不产生绑定或推进期次；
  对夹具显式绑定的工作，检查无结果不兑现、有结果可核验，已派发或结果未知的动作仍待核。
  9 个场景均在写入进程被杀后独立重开两次，未测试设备断电或真实履约。

Linux Debug：`cmake --build build/debug -j10` 通过；
`ctest --test-dir build/debug -j4 --timeout 90 -R 'm48|m30_goal' --repeat until-fail:5 --output-on-failure`
5 项各连续通过 5 次；`ctest --test-dir build/debug -j4 --timeout 90 --output-on-failure` 全量 223/223 通过。
`python3 tools/check_architecture.py .`（既有基线 16 项）、`python3 tools/check_platform_boundary.py .`、
`python3 tools/check_docs.py .` 和 `git diff --check HEAD` 通过。

本次不代表决策已能创建任务，也不代表约定已能唤醒决策。B03 仍阻塞。未接 Mirage/Miracle，未测设备；
由 Mira Maintainers 和 Mirage 集成者在 S15/B08 具备隔离设备和真实桌面工具后补测。

### M48-03 决策角色主动建任务（2026-12-21，内部完成）

- 按 [DEC-325 §4](../decisions/DEC-325-role-messages-and-continuity.md) 和[任务交接 §2.3](../design/task-handoff.md)，
  删除 `dispatch_decision_task` 和 `TaskAgentActivation`。[Runtime](../../src/runtime/runtime.cpp#L185)
  取出角色和任务服务后释放准入锁；仅在已装配任务服务时，[决策轮](../../src/model/agent_role_runtime.cpp)
  在[独立工具视图](../../src/model/tool_discovery.cpp#L36)注册 `create_task`。复用工具参数校验和反馈，
  不修改对外和任务角色共享的原目录，不解析正文。
- [任务运行时](../../src/model/task_agent_runtime.cpp#L41)用工具操作 ID、目标和约束提交到绑定的运行环境，
  核对准入结果后沿用 `start_parent` 和 Runtime 认领。若启动失败，只清算仍空闲的任务。
  成功返回新 `task_id`，不等待父执行，不把决策单轮的取消或期限传给新任务。
  [关闭](../../src/model/task_agent_runtime.cpp#L131)停止接纳、请求取消并在回收后读取父执行结果。
- Linux Debug 脚本模型和模拟器：[模型请求与回执](../../tests/m48/m48_agent_architecture_test.cpp)
  验证外部来信、普通决策文本均不启动任务；真正调用时只建一个任务，核对工具可见性、环境、目标和约束。
  [结算与拒绝](../../tests/m48/m48_agent_architecture_test.cpp)核对任务拒答、决策取消后的迟到调用、
  非法指定任务 ID、父启动写入失败、环境关闭和服务关闭；父执行回答或拒答均不直接结算目标或通知决策。
  [阻塞动作](../../tests/m48/m48_agent_architecture_test.cpp)验证决策已返回时任务仍可执行；关闭决策轮不停止任务，
  按 ID 取消任务则保留迟到动作记录、不再执行下一项。重复认领由 Runtime 拒绝。

Linux Debug：`cmake --build build/debug -j10` 通过；
`ctest --test-dir build/debug -j4 --timeout 90 -R 'm48|m34_subagent' --repeat until-fail:5 --output-on-failure`
4 项各通过 5 次；`ctest --test-dir build/debug -j4 --timeout 90 --output-on-failure` 全量 223/223 通过。
`python3 tools/check_architecture.py .`（既有基线 16 项）、`python3 tools/check_platform_boundary.py .`、
`python3 tools/check_docs.py .` 和 `git diff --check HEAD` 通过。

本次只验从决策工具调用到任务首次执行，不代表外部消息已能自动唤醒角色或约定已接通。B03 仍阻塞。
未接 Mirage/Miracle，未测设备；由 Mira Maintainers 和 Mirage 集成者在 S15/B08 具备隔离设备和真实桌面工具后补测。

### M48-08 原任务空闲与续办（2026-12-21，内部完成）

- [任务协调器](../../src/model/subagent.cpp#L259)只在首次启动时向 [Runtime](../../src/runtime/runtime.cpp#L491)
  认领目标、约束和有效代次。每次执行单独持有操作上下文与结果承诺。父执行收齐子工作后返回，
  不因正常空闲取消原任务。下次收件读取上次结果、复用 Kairo 注册、生成新执行 ID，不再提交或认领任务。
- [角色工具视图](../../src/model/agent_role_runtime.cpp)向对外、决策提供同一个 `send_message`；
  本次只接[即时投递至已有任务](../../src/model/task_agent_runtime.cpp#L105)，目标用 `create_task` 返回的 `task_id`。
  [收件](../../src/model/subagent.cpp#L311)和[发布空闲](../../src/model/subagent.cpp#L379)共用任务锁，
  忙时沿用共享队列，不以新消息作废当前推理或跳过工具。[下一次请求](../../src/model/conversation_loop.cpp#L541)
  在原工作前文后追加来源与正文。收件事件只记摘要、大小和时间，不冒充外部用户输入；发送工具事件不复制正文。
- Linux Debug、模拟器、脚本模型：[同一任务两次续办](../../tests/m48/m48_agent_architecture_test.cpp)
  核对三个执行 ID、同一任务代次和控制序号、原约束和工具回执、前文顺序及单次工具执行。验证启动记录失败、
  目标不存在和取消后拒收；[执行状态](../../tests/m48/m48_agent_architecture_test.cpp)直接核对 Kairo
  `WorkerReturned`、不在运行且 Runtime 拒绝重复认领。
  [工具批次](../../tests/m48/m48_agent_architecture_test.cpp)两份回执均先于新消息；
  [推理及收尾收件](../../tests/m48/m48_agent_architecture_test.cpp)验证当前回答保留、队列满显式拒绝、
  已接受消息按序出现一次。回执不证明目标完成或信息已对外交付。

Linux Debug：`cmake --build build/debug -j10` 通过；
`ctest --test-dir build/debug -j4 --timeout 90 -R 'm48|m34_subagent' --repeat until-fail:5 --output-on-failure`
4 项各连续通过 5 次；`ctest --test-dir build/debug -j4 --timeout 90 --output-on-failure` 全量 223/223 通过。
`python3 tools/check_architecture.py .`（既有基线 16 项）、`python3 tools/check_platform_boundary.py .`、
`python3 tools/check_docs.py .` 和 `git diff --check HEAD` 通过。

本次不包含约定到期通知或记忆检索装配；这些仍由 M48-12、M48-11 和后续记忆切片负责。M48-10 已完成，
B03 仍阻塞。外部入口尚未接入本切片，未接 Mirage/Miracle，未测设备；由 Mira Maintainers
和 Mirage 集成者在 S15/B08 具备隔离设备和真实桌面工具后补测。

### M48-09 统一角色收件与唤醒（2026-12-21，内部完成）

- [统一入口](../../src/runtime/runtime.cpp#L158)只接受外部输入并投递到对外角色；不再暴露按输入 ID 手动推进、
  对外到决策专线或角色上下文快照。投递回执只表示进入对外时间序列，不表示回答、任务创建或外部交付。
- [角色运行时](../../src/model/agent_role_runtime.cpp)为对外和决策角色使用同一个 `receive` 路径。
  `send_message` 既可投递对外或决策角色，也可按已有 `TaskId` 投递任务；空闲角色由首次收件直接
  启动，运行中的消息进入同一个有界收件箱。接收不会抢占当前模型推理、已选工具批次或发送者的取消上下文。
- 每个角色只复用一套 ConversationLoop 实现和 Kairo worker 注册；跨空闲保留角色自己的工作前文，
  取消时撤销本轮未完成的回答，关闭或收件失败均返回明确错误。角色行为仍需由工具产生，模型文本不会
  自动成为外部交付。
- 测试 [m48_agent_architecture_test.cpp](../../tests/m48/m48_agent_architecture_test.cpp) 通过独立的
  对外/决策探针验证：外部输入只唤醒对外角色；对外主动通知决策；角色消息双向往返；决策工具可
  创建任务；取消后可再次收件；关闭后拒绝新输入。

本切片仍不包含任务主动发信、定时投递、约定到期通知、记忆检索装配或重启恢复；不接 Mirage/Miracle，
也不构成 B03 唯一 `open + receive` 入口的宿主验收。

### M48-05：共享角色消息进入统一记忆投影（2026-12-21，首个切片）

`src/model/conversation_log.cpp` 现在将内部 `RoleMessageInjected` 与外部 `UserMessageInjected` 使用同一
消息投影路径。角色发送的消息因此不再只存在于角色工作上下文；在同一事件会话中，它可以被既有会话分段器
和 `IContextRetriever` 的索引消费。`AssistantSpeech` 原本已记录角色终端发言和工具调用状态。

验证：新增 `tests/m3/m3_conversation_projection_test.cpp` 用例，用手工构造的事件确认内部消息和后续角色发言
被重建为同一会话经历；实际收件生成的事件见 M48-05t。M3 投影测试与 M48 角色架构测试均通过。
该切片没有把记忆写入/召回变成业务角色消息，也没有
宣称 M48-05 完成；任务动作/结果投影、记忆角色评分和长期整理仍保持未完成。

### M48-11：角色连续上下文与统一记忆检索（2026-12-21，已完成）

- [角色运行时](../../src/model/agent_role_runtime.cpp)接收新消息时通过统一 `IContextRetriever`
  检索共享 Mira 记忆，并将候选转换为角色自己的工作上下文；查询使用 Runtime 级统一事件会话范围，
  不按社会对象或宿主入口另建历史路径。角色模型请求只从已缓存的上下文快照读取，Gateway 不直接访问宿主存储。
- 每个角色保留有界的连续模型历史，保留完整的工具调用/结果协议项和已完成 assistant 输出；未发送的
  模型草稿不写入历史。历史在空召回、跨空闲和下一次消息进入时仍然存在，满足“就第二个”一类追问的连续性。
- `context_recall`、`context_retain`、`context_remove` 作为角色工具按需注册。移出只改变该角色的工作上下文，
  以 generation 防止同一轮自动检索立即回填；新的消息 generation 或显式 recall 可以再次召回。上下文按
  `ContextItem.sequence` 排序，历史正文与召回正文通过 digest 去重。
- `MiraAgentRoleCheckpoint` 持久化角色历史、工作上下文、移出 generation、保留项和 generation 计数；
  重建 Runtime 时从同一稳定 Runtime 身份恢复最新 checkpoint。M48-11a 修正了仅先请求停止 worker 仍可能
  跳过检查点或误报失败的问题：是否写回与是否保留历史取同一次结算判断，关闭等待已结算检查点写完。
- [M48 测试](../../tests/m48/m48_agent_architecture_test.cpp)覆盖跨空闲连续历史、按序召回、历史/召回去重、
  同轮移出不回填、后续新关联恢复，以及 checkpoint 重建后的历史恢复。验证命令：
  `cmake --build build/debug -j10 --target mira_m48_agent_architecture_test`、
  `ctest --test-dir build/debug -R '^mira_m48_agent_architecture_test$' --output-on-failure`。

本切片不宣称完成 M48-05 的行为记忆整理、记忆智能体评分、Mirage/Miracle 接入或 B03 唯一
`open + receive` 宿主入口；provenance/source identity 级别的高级去重留待后续记忆切片。

### M48-10：统一即时、定时及自身消息（2026-12-21，已完成）

- [角色运行时](../../src/model/agent_role_runtime.cpp)将 `send_message` 扩展为统一的即时或定时收件工具。
  `recipient` 支持 `outward`、`decision`、`self` 和已有任务 ID；任务角色只能发给自己、对外或决策，
  不允许任务间互发。任务角色通过 [TaskAgentRuntime](../../src/model/task_agent_runtime.cpp#L42) 注册同一工具，
  不建立角色间双边会话或第二套 AgentLoop。
- 定时消息写入 `MiraAgentMessageScheduled`，使用 Kairo `submit_delayed` 管理一次性计时；成功收件写入
  `MiraAgentMessageDelivered`，无效接收者写入 `MiraAgentMessageSkipped`。事件中的消息 ID、收件者、发送时刻和
  内容用于去重与重启后补投；运行时用单次派发保护避免 timer 与配置绑定并发造成重复收件。定时消息不创建承诺，
  也不在关闭期间执行。
- 关闭后保留未结事件；新的角色运行时会从同一 `stable_runtime_id` 的事件源恢复尚未
  `Delivered`/`Skipped` 的消息并重新挂载 timer。未提供稳定 ID 时，每次 `MiraRuntime` 构造都使用新的运行时身份，
  不会误恢复其他运行时的消息。任务父执行已进入终态时，迟到消息写入 `MiraAgentMessageSkipped`，不会复活任务。
- [M48 测试](../../tests/m48/m48_agent_architecture_test.cpp)已验证自身唤醒、对外/决策角色到期投递、到期前不触发、
  共享事件存储在同一稳定运行时身份下补投不重投、不同运行时身份不串投、任务角色使用统一工具向对外角色发信，
  以及终态任务迟到消息不复活。关闭只取消当前 timer，不写入 Delivered/Skipped，因此未结消息仍可由同一稳定运行时身份
  在重启后补投；投递到已停止角色或终态任务会写入 Skipped，不会留下可再次派发的悬挂消息。Linux Debug 目标及
  全量 223 项测试通过。

## M48-06 复核：谁应该让出桌面（2026-12-21）

**结论：工具让出资源，不交出智能体。** 下列复核保留删除前的证据，源码位置按 Mira `23bf0cb`、Mirage `b160389` 读取。
`rg -in 'takeover|humancontrolled' src include adapters` 剩 23 文件 86 行命中，包含注释和
枚举，不等于 86 行可删除代码。`rg -n '(request|release)_human_takeover\(' tests` 仍有 16 个
测试文件 38 处命中；在 Mira 的 `src`、`include`、`adapters`、`examples` 只见声明或定义，未见调用。
未发现 Mirage 生产代码调用这两个 Mira 方法；仓外调用未知。不能据此声称移动鼠标已会停止 Mira 推理。
保留的 cancel_agent_role_turns（`23bf0cb:src/runtime/runtime.cpp:251`） 是内部取消方法，当前只在 M48 测试中看到调用，不是宿主操作。

**来源。** M1 已有会话级命令（`4449dcd:src/runtime/runtime.cpp:325,366`）。M48 计划把接管列入角色验收
（`262be35:docs/plans/m48-agent-architecture.md:24,54,65`），随后 `8d848b8:src/model/agent_role_runtime.cpp:185,323–347`
用同一个标志阻止新推进，并向对外和决策两个 worker 发停止请求。这是把环境动作中断误套到角色生命周期，
不是设备侧的调用需求。[DEC-300](../decisions/DEC-300-runtime-lifecycle.md) 已明确否决按会话接管。

### 旧会话机制的可复现问题

Linux Debug 临时探针复用 M45 ProbeEnvironment（`23bf0cb:tests/m45/m45_runtime_convergence_test.cpp:24`），
不注册长期测试来固化错误语义。两个会话 A、B 共用同一环境对象，各提交一个任务；A 再提交一个
任务并先 `pause_task`，每步等命令结算。将 `on_interrupt` 设为返回 `Unavailable`，然后依次操作：

| 步骤 | 实测（仅 Runtime，不执行输入） | 代码原因 |
| --- | --- | --- |
| `request_human_takeover(A)` | 中断失败一次，仍报 `Applied` | 按会话修改任务并丢弃中断结果（`23bf0cb:src/runtime/runtime.cpp:525`）；不能证明鼠标按键已释放 |
| B 调用 `begin_operation` | A 已暂停，B 仍获操作凭据 | 操作准入（`23bf0cb:src/runtime/runtime.cpp:700`）看任务状态，不知道两者共享设备 |
| 不释放 A，直接 `resume_task(A 的首任务)` 再申请操作 | 恢复成功，会话仍 `HumanControlled`，操作获准 | 恢复目标是 Observing（`23bf0cb:src/runtime/runtime.cpp:471`），状态表（`23bf0cb:include/mira/core_contracts.hpp:448`）允许，通用命令（`23bf0cb:src/internal/mira/runtime_impl.hpp:343`）不查桌面 |
| `release_human_takeover(A)` | 原本单独暂停的第二个任务也变成 `Observing` | 释放时统一改状态（`23bf0cb:src/runtime/runtime.cpp:580`），原暂停原因丢失；转入观察并不证明取得了新观察 |

这些结果证明旧状态既影响无关工作，也不能充当设备互斥。它们不证明真实平台已执行输入。
M45 原测试（`23bf0cb:tests/m45/m45_runtime_convergence_test.cpp:82`）覆盖单会话、成功中断及状态变化，未证明上述边界。

### 调用链与后续建议（清退前快照）

| 判定 / 置信度 | 证据与影响 | 处理边界与风险 |
| --- | --- | --- |
| REMOVE · 高：对话服务的人工控制声明 | HostAccess、HostControl、control/inspect_control（`23bf0cb:include/mira/managed_conversation.hpp:103`） 预留取消工作、接管和释放；消费样例（`23bf0cb:tests/consumer/main.cpp:40`）引用，但 open（`23bf0cb:src/host/host_service.cpp:5`） 固定拒绝，未接到角色或工具 | 接入口前一起清理声明、授权枚举、消费用例和说明。影响源码契约，不删除整机关闭或停止等待 |
| REMOVE · 高：按会话接管 | 两条命令（`23bf0cb:src/runtime/runtime.cpp:495`）位于 495–596 行，连带公开状态与转换（`23bf0cb:include/mira/core_contracts.hpp:313`）、状态名（`23bf0cb:src/support/task_state.cpp:18`）、检查点标签（`23bf0cb:src/storage/checkpoint_store.cpp:980`）。旧入口拒绝新任务（`23bf0cb:src/interaction/interaction_coordinator.cpp:510`），到期派发（`23bf0cb:src/storage/coordinated_goal_dispatch.cpp:60`）和续办（`23bf0cb:src/storage/coordinated_goal_recovery.cpp:434`）也检查 `Autonomous` | 与状态消费者一起清退。保留关闭、终态、代次和迟到结果校验，不能全删 `Autonomous` 判断；检查点只见标签，未见接管写入调用 |
| REMOVE · 高：子智能体接管别名及间接取消 | 直接入口（`23bf0cb:src/model/subagent.cpp:225`）与取消共用 `stop`，父子全部停止。另一条路是会话接管清空 `execution`，令父（`23bf0cb:src/model/subagent.cpp:319`）和子（`23bf0cb:src/model/subagent_child.cpp:92`）的弱引用失效，触发协作取消。M34（`23bf0cb:tests/m34/m34_subagent_lifecycle_test.cpp:35`） 分别覆盖两路 | 只删别名不能解决后一条；保留真正的任务取消、父结束收子与关闭。不能用资源释放复活已结束的父执行 |
| SIMPLIFY · 高：Workflow | 监视（`23bf0cb:src/workflow/workflow_runtime.cpp:1532`）读取任务撤回；步边界（`23bf0cb:src/workflow/workflow_runtime.cpp:1647`）按暂停或取消结算；恢复（`23bf0cb:src/workflow/workflow_recovery.cpp:935`）中止的是这次恢复尝试，不等于整个逻辑任务一定终止 | 移除接管专属分支及状态映射（`23bf0cb:src/workflow/workflow_run.cpp:148`）。保留等待、重观察、原效果核对；不能在空闲后重放未核实的动作 |
| REMOVE · 高：旧 Workflow 人工裁决路线 | `Interactive` 在局部恢复耗尽（`23bf0cb:src/workflow/workflow_runtime.cpp:1965`）时可提议跳步并转 `WaitingUser`；request_user_input（`23bf0cb:src/workflow/workflow_runtime.cpp:4042`） 也能提出裁决。resolve_decision（`23bf0cb:src/workflow/workflow_runtime.cpp:3735`） 可取消、拒绝或接受补丁继续。另一路恢复模型的 need_user（`23bf0cb:src/workflow/workflow_recovery.cpp:1063`） 只结算为 `DeferredToHost`，按约定（`23bf0cb:src/internal/mira/workflow_recovery.hpp:78`）保留 `WaitingAgent`，不是转 `WaitingUser` | Mira 与 Mirage 均未见生产调用 `decision_tool_registrations` 或 `resolve_decision`。不接回宿主裁决；应连同进入等待的分支审查，避免只删出口而挂起。保留人工编写流程、原任务 AgentLoop 介入和 Mira 自主向外询问的能力 |
| KEEP · 高：记忆撤权与服务收尾 | 记忆头文件（`23bf0cb:src/internal/mira/memory_agent.hpp:336`）提到接管，但撤销调用（`23bf0cb:src/interaction/interaction_delivery.cpp:18`）来自取消、关闭或绑定失效（`23bf0cb:src/interaction/interaction_memory.cpp:83`），未找到桌面占用直接触发。关闭时 Runtime 核对中断结果（`23bf0cb:src/internal/mira/runtime_impl.hpp:265`） | 不按关键词删除撤权、中断或补记。会话关闭仍忽略中断结果（`23bf0cb:src/runtime/runtime.cpp:633`），不能据此证明设备已释放 |
| KEEP · 高：工具释放；UNKNOWN：空闲自动恢复 | Mirage `platform/linux/src/x11_input_session.cpp:380` 检出物理输入；`integration/mira/src/controlled_input_session.cpp:77–139` 请求让出并核对后端释放；`desktop/environment/src/action_coordinator.cpp:36–103` 阻断新输入、取消在途操作，释放失败保留 `dirty` | `runtime/service/src/runtime_service.cpp:4482–4489` 有显式恢复，未找到生产调用证明能自动判断用户离开。`!busy && !dirty` 只说明 Mira 自己已释放，不说明人已离开。不能删除实际释放链 |

工程约定（`23bf0cb:AGENTS.md:96`）中的接管验证，按 [DEC-324](../decisions/DEC-324-internal-role-handoff-boundary.md)
在使用对应资源的工具与适配器处执行，不向每个循环增加开关。本次只读复核 Mirage；模拟器的
interrupt（`23bf0cb:adapters/simulator/simulator_environment.cpp:669`）只置标志，不能验证实体桌面。
由 Mira Maintainers 和 Mirage 集成者在 S15/B08 具备真实桌面工具与隔离设备后补测：同一桌面跨任务停止输入，
独立推理继续，释放失败不报告成功，空闲后自动重观察，再次占用仍可让出。未据静态检查宣称平台通过。

## 设计与决策依据

- [DEC-325](../decisions/DEC-325-role-messages-and-continuity.md)
- [DEC-322](../decisions/DEC-322-internal-agent-activation.md)
- [角色、任务和执行交接](../design/task-handoff.md)
- [目标架构与状态所有权](../design/target-architecture.md)
- [新版实施顺序](../design/implementation-sequence.md)
- [DEC-317](../decisions/DEC-317-role-context-and-action.md)
- [DEC-321](../decisions/DEC-321-real-service-dependencies.md)

### M48-12 持久到期通知去重切片（2026-12-24）

新增 `ICommitmentService::notify_due` 与状态层
`SqliteGoalStore::record_due_notification`。通知收据以 `(tenant, owner, goal_id, due_at)`
为持久幂等键，记录首次 `evidence`、revision 和 `notified_at`；同一约定同一到期时刻重复
发现时只返回首次收据，不重复产生通知记录。Goal Store schema 从 `1.12` 迁移到 `1.13`，
新表在新库创建、旧库升级时均执行。

`tests/m48/m48_sqlite_commitment_service_test.cpp` 覆盖首次记录、同进程重复调用以及关闭并
重开 SQLite 状态库后的重复调用；重开后仍返回首次 evidence，证明去重状态不依赖进程内内存。
该切片只完成持久通知准入，不代表已经唤醒决策角色，也不自动创建任务。

统一通知调度已经完成：`AgentRoleRuntime` 在构造时发现并挂载下一次到期，使用 Kairo
one-shot timer 触发 `ICommitmentService::due`，通过 `notify_due` 获得持久幂等 receipt，再以
receipt evidence 作为稳定消息 ID复用统一 `send_message` 投递给 `decision`。调整或结算约定后
会重新挂载下一次 timer；关闭只取消当前 timer，不把未结通知标记为已交付。重启恢复会重建未结
消息和 timer，并把已经 `Delivered` 的消息恢复为 settled，避免重复唤醒；可重试的
`commitment_due` `Skipped` 不会永久阻塞后续重试。测试覆盖到期唤醒不建任务、消息 ID/receipt
去重和重启后的重复投递防止。

仍未完成：真实 runtime/host 的 `GoalOwner` 授权装配，以及唯一 `open + receive` 的正式宿主
入口接线。禁止以临时扫描器、宿主 callback 或第二条 AgentLoop 路线填补这些缺口。

### M48-05 记忆智能体生命周期审计（2026-12-21）

本次只完成一项独立任务：审查记忆智能体是否已经具备可以接入 Mira 统一生命周期的真实依赖，
并冻结其 owner 和主路径边界。

审查确认：`AgentRoleRuntimeConfig` 尚未提供 `IMemory` 或 `MemoryAgentService`；当时的
`AgentRoleRuntime::offer_to_memory()` 只写 `MiraAgentRoleMemoryOffered` 事件和本地
`memory_context_`，不具备记忆准入或整理语义；现有 `MemoryAgentService`
（`src/internal/mira/memory_agent.hpp:140-156,234-251`）仍以任务绑定、范围和 epoch 作为
授权/恢复边界；`MiraRuntime` 当前只对任务角色和业务角色完成构造、绑定及关闭。该历史
`offer_to_memory()` 入口已由 [DEC-334](../decisions/DEC-334-remove-memory-offer-seam.md) 删除。

因此本项没有进行表面代码接线。新增 [DEC-329](../decisions/DEC-329-memory-agent-lifecycle-owner.md)，
将 Mira 内部装配层定为唯一记忆服务 owner，保持记忆智能体在普通业务消息图之外，要求后续接线
复用现有 `MemoryAgentService`，不得新增记忆事件库、第二 AgentLoop、临时 `TaskId` 或宿主侧
记忆 owner。

验证：`python3 tools/check_docs.py .` 通过；`git diff --check` 通过。未宣称记忆智能体已经
运行，也未宣称 `ManagedConversation::open` 已解锁。

### M48-05g：统一安全封闭前缀协调入口（2026-12-21）

将角色运行时中重复的 Record 分页提交循环收敛到
`MemoryAgentService::record_closed_prefix()`。角色回合只提供已经由
`MiraAgentRoleLoopSettled` 证明的 `SessionSequence` 水位，记忆服务统一负责
Record 请求构造、`more_pending` 分页消费、取消/截止检查和 Executor 结果回收。

本切片没有引入窗口扫描器、私有定时器、第二 AgentLoop、第二事件库或 Harness 预算；
也没有把当前接口误称为完整窗口协调器。长度/时间窗口发现、持续事项边界识别、上下文裁切、
持久游标恢复和长期周期整理仍保持为后续独立任务。

验证记录（2026-12-21）：`cmake --build build/debug -j10 --target mira_core mira_m48_role_memory_recording_test`、
`./build/debug/tests/mira_m48_role_memory_recording_test`、`git diff --check`、
`python3 tools/check_architecture.py` 和 `python3 tools/check_docs.py .` 均通过。
### M48-05h：长度窗口触发安全封闭前缀整理（2026-12-21，历史切片）

本切片首次把角色历史窗口接入记忆 Record。其最初实现曾使用 256 条目/256 KiB 的角色检查点
上限作为代理阈值；该代理已由 M48-05i 替换，不再是当前上下文长度判定依据。

Record 仍只在 `continuous_support::complete_protocol()` 证明协议流闭合后执行，且 Record 成功后才允许
释放历史；时间窗口、持续事项跨回合边界、Compress 检查点、长期周期整理、遗忘/容量治理、重启恢复
和 Mirage/Miracle 接线仍未实现。

### M48-05i：基于实际上下文 token 水位触发角色记忆整理（2026-12-21）

角色记忆整理不再依据 `ModelInputItem` 数量或 JSON 序列化字节数。每次真实模型调用由现有
`ModelContextAdmission` 统一组装并估算完整请求（系统提示、请求信封、角色历史、工具 schema、供应商
开销及图片/文件估算），`ConversationLoopResult` 保存该次真实 admission 结果及请求前历史快照。
角色运行时仅使用该结果的 `checkpoint_recommended` 作为整理触发信号；这表示实际模型上下文达到既有
checkpoint 水位，不是 Harness 的工具轮次、Agent 轮次或任务时长预算。

Record 成功后，角色运行时复用同一次 admission 的逐项 token 估算，将历史从最早的完整协议前缀开始
释放到现有 trim 水位；不会重新构造一个缺少系统提示、工具和上下文检索项的“历史专用请求”，也不引入
第二套 token counter。Record 失败仍保留原始历史。检查点序列化保留当前历史，不再偷偷套用条目数/字节数
上限。

本切片明确不实现时间窗口。时间窗口候选发现留给后续 M48-05j，届时使用 `EventEnvelope.timestamp`，
由 Kairo 周期任务统一扫描，不为每条事件创建独立倒计时；也不混入自然遗忘、容量治理或宿主接线。

验证记录（2026-12-21）：`cmake --build build/debug -j10`、受影响测试
`ctest --test-dir build/debug -R '^mira_m48_role_memory_recording_test$' --output-on-failure`、
`git diff --check` 已执行并通过。测试显式使用较小模型上下文和输出上限，验证短历史不触发、实际 token
checkpoint 水位触发 Record、Record 成功后释放历史以及结算后追加事件不进入此前批次。全量 `ctest`、
`python3 tools/check_architecture.py` 和 `python3 tools/check_docs.py .` 仍待本切片提交前执行。

## 验收证据

### 实际路径与反例（2026-12-21）

- **M48-01–03、07–11**：[角色运行时](../../src/model/agent_role_runtime.cpp)按时间接收外部消息，
  只有显式 `send_message` 才唤醒其他角色。决策可用 `create_task`，已有任务按原 ID 续办，
  没有父执行自动汇报。见[角色测试](../../tests/m48/m48_agent_architecture_test.cpp)的双向收件、
  连续前文、原任务收件、关闭重开与定时去重；[内部联验](../../tests/m48/m48_role_integration_test.cpp)
  的 `decision_may_create_work_on_due_or_self_wake` 验证到期后直接选择或定时自唤醒后选择，均由同一决策工具创建任务。
- **M48-04**：[任务运行时](../../src/model/task_agent_runtime.cpp)组建已有 [AgentLoop](../../src/model/agent_loop.cpp)，
  M46-04e 已撤销注入验收器。现行[动作与目标分判用例](../../tests/m48/m48_role_integration_test.cpp#L855)在模拟器上核对新观察、原动作号、模型决策和运行终态：确认上一步后仍可继续，`done` 但没有确认上一动作效果则失败且不重做。取不到验证观察、操作结果不明及取消时迟到的动作见 [M3](../../tests/m3/m3_agent_loop_test.cpp)。这不是到期履约或真实平台的验收。
- **M48-05**：[窗口](../../src/model/agent_role_runtime_memory.cpp)只整理已结束的部分。批次回执、
  确认过的动作可形成任务阶段，不代替整项终态或未投递消息的收件证明。`stage_records_before_task_completion`
  阻塞下一次模型请求，验证先记已结束阶段，终态不重记。连续前文与裁切见[长度窗口](../../tests/m48/m48_role_memory_recording_test.cpp)
  及[时间窗口](../../tests/m48/m48_role_memory_time_window_test.cpp)。[时间窗口与扫描间隔](../../include/mira/managed_conversation.hpp#L122)默认均为零，两者均为正才[启动周期扫描](../../src/model/agent_role_runtime_memory.cpp#L430)，不影响长度触发。
  `unattended_record_and_business_recall_after_reopen` 先完成一项没有主动汇报的任务，重开文件事件库后由
  Kairo 时间窗口驱动 [Record](../../src/context/memory_agent_jobs.cpp)，受控模型引用真实事件并打分；
  按来源保存[进度](../../src/context/memory_agent_record.cpp)。再重开事件库和 SQLite，已记部分不再请求模型，
  后续对外、决策、任务三份模型输入均有相同的未核实经历标记。无新消息时业务模型调用为零。
- **M48-12**：[状态层](../../src/storage/sqlite_commitment_service.cpp)只读写部署主体的约定；
  [调度](../../src/model/agent_role_runtime_commitments.cpp)复用一套消息和 Kairo 定时器。
  `deployment_commitment_reopens_without_duplicate_wake`、`two_due_occurrences_wake_only_decision`
  验证一次通知与连续两期补到，重开不重发，不直接派发或标记履行。改期、撤销、过期和修订冲突见
  [SQLite 测试](../../tests/m48/m48_sqlite_commitment_service_test.cpp)。
- **M48-06、13**：对外角色有执行器才获得 `publish_external`；正文不发送，失败或效果不明保留回执，
  不算送达。`late_publication_does_not_resume_cancelled_inference` 在发布中取消，放行后只有一次执行，
  不再推理或写成功检查点；`executor_rejection_is_visible_before_inference` 验证拒绝可见且无模型调用。
  资源让出见上文 M48-06 复核，不在角色上设置接管状态。

### 验证记录

2026-12-21，Linux Debug，以下均通过。专项与联验属于全量测试的子集，不重复计数。

| 验证 | 结果 |
| --- | --- |
| `cmake --build build/debug -j10` | 全量构建通过 |
| `ctest --test-dir build/debug -L '^m48$' -j3 --output-on-failure` | 8/8 通过 |
| `mira_m48_role_integration_test`，CTest `--repeat until-fail:5` | 连续 5 轮通过 |
| `ctest --test-dir build/debug -j5 --timeout 100 --output-on-failure` | 221/221 通过 |
| `python3 tools/check_architecture.py .`、`python3 tools/check_platform_boundary.py .`、`python3 tools/check_docs.py .`、`git diff --check` | 通过 |

## 范围与未验证项

- Mira Maintainers：B03 已验证唯一入口、未结输入、受控发布和逆序关闭。M48 使用受控模型、
  测试发布器和模拟器，没有真实设备、在线模型或渠道投递结论，不能用内部调用替代公开入口验收。
- Mira Maintainers：B04 核验目标登记、实际履约与子工作结果；B05 核验六类记忆、遗忘容量、长期负载和中断恢复；
  B06 核验 Workflow 失败后原任务接手。正常关闭重开不证明 SQLite 与事件文件之间有跨库原子事务，
  未做两次写入之间的进程强杀、长时间满负荷运行或真实桌面争用。
- Mirage 集成者在 Mira 受限整体验证后按 B08 接入；本轮未改 Mirage 或 Miracle，也未提供旧入口或新 SDK。

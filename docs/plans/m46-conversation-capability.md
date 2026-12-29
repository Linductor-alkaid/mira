# M46：B03 受限对话与能力收敛

> 状态：Completed · 更新日期：2026-12-21 · 负责人：Mira Maintainers
>
> 所属：[实施总计划](mira-implementation-plan.md) · 前置：[M45](m45-runtime-coordination.md) 已完成 · 批次：B03
>
> 设计依据：[能力收敛](../design/capability-convergence.md)、[运行收敛](../design/runtime-convergence.md)、
> [分批实施与受限验证](../design/implementation-sequence.md) 及 [DEC-305](../decisions/DEC-305-capability-convergence.md)。

## 1. 当前裁定（2026-12-21）

**M46 完成，范围为 Mira 侧 B03 本地受控交付。** [唯一入口](../../src/host/host_service.cpp)按 [DEC-328](../decisions/DEC-328-managed-conversation-assembly-gate.md) 装配 [M48](m48-agent-architecture.md) 的四角色、统一记忆和任务运行时。`receive` 只受理，渠道输出来自显式工具。当前契约见[宿主指南](../api/managed-conversation.md)，联验和限制见 §2.16。未接 Mirage，未发布 SDK。

按 [DEC-321](../decisions/DEC-321-real-service-dependencies.md)，§26 的临时线路验收仍撤销，M46-02/03 不恢复。§2.1–2.15 的“不开放”等描述是各步提交时的状态；§3 保留协议结论，§4–28 留作历史与清除依据，不据旧记录恢复第二种装配或抵扣本次验收。

## 2. 工作项与退出条件

| 工作项 | 状态 | 本次审查后的范围 |
| --- | --- | --- |
| `M46-01` | Completed | 同步与 SSE 思考别名、去重和预算离线验证保留（§3、§7、§26）。原部署未复验，`MIRA-20261208-001` 仍 Open，补跑条件见 §26 |
| `M46-02` | Cancelled | 取消以测试 `TurnEngine` 交付受限轮次，保留上下文、工具反馈与行动反例 |
| `M46-03` | Cancelled | 取消旧轮次专用补记实现；送达后只补记、不重发由正式记忆和效果链路合验 |
| `M46-04` | Completed | 唯一 `open + receive` 已完成受控联验（§2.16），不恢复 §8–26 临时装配 |
| `M46-04a` | Completed | 按[运行收敛 §4](../design/runtime-convergence.md)归还执行器所有权，同一外部执行器关闭、重开并续办角色记忆；不开放未装配的服务 |
| `M46-04b` | Completed | 由 Mira 按部署身份打开事件、工件、记忆与约定存储，复验角色重开、续办及约定防重；不放通公开入口 |
| `M46-04c` | Completed | 同一模型目录，四角色独立配置；已验证自主切换、任务初始选择、跨重开恢复和候选撤回（§2.4）；不放通公开入口 |
| `M46-04d` | Completed | 由任务运行时直接派发并按原操作号核对环境输入，验证取消与过期坐标；目标判断见 04e |
| `M46-04e` | Completed | 任务智能体用当前决策判断目标，下一次正常观察与决策核对动作效果，撤验收器注入 |
| `M46-04f` | Completed | 持久受理、重投核对与首次交接对外角色；验证跨渠道、更正、重开及失败，不放通公开入口 |
| `M46-04g` | Completed | 重开自动补交已受理但对外循环尚未取出的原件；验证队列等待、交接失败、重复重开与原件缺失 |
| `M46-04h` | Completed | 复核修订：撤销按积压条数拒收，已验证忙时及重开积压的分批续取、顺序和防重（§2.9.1） |
| `M46-04i` | Completed | 单一对外时间线按可用上下文展示短文、长文预览或来源概览；可按原件读取，允许只看预览或按来源忽略当批 |
| `M46-04j` | Completed | 复用 `send_message` 定时自发关联原件，验证待处理、到点优先回看、忙时不中断及跨重开恢复 |
| `M46-04k` | Completed | 在内部部署把对外角色的显式 `publish_external` 接至 `HostChannel.send`，验证目标选择、原操作依据与渠道回执，不开放公开入口 |
| `M46-04l` | Completed | [原操作查证](../decisions/DEC-327-external-publication-tool.md)：外发不明时和重开时，按原路由与操作号查证；验证只补证、不重发、不重放推理 |
| `M46-04m` | Completed | 按 [DEC-327](../decisions/DEC-327-external-publication-tool.md) 将迟到查证结果按原操作补入统一经历记忆，验证中断续记、不重发及正常召回 |
| `M46-04n` | Completed | 按 [DEC-328](../decisions/DEC-328-managed-conversation-assembly-gate.md) 只读核对原输入的受理依据，验证路由、重开及未能核实的情形，不重投、不唤醒 |
| `M46-04o` | Completed | 按路由和受理号查询进度、历史及变更提示 |
| `M46-04p` | Completed | 同一工具目录接入可信宿主工具和平台基础操作 |
| `M46-04q` | Completed | 更正受理与显式外发在渠道交接点排序 |
| `M46-04r` | Completed | 停收、协作收敛、未结报告与重复关闭 |
| `M46-04s` | Completed | 唯一公开服务装配，移除固定拒绝 |
| `M46-04t` | Completed | 公开入口受限联验、示例及证据核对 |
| `M46-05` | Completed | 清除临时公开工作及旧测试装配，含穿插的 [M47-02](m47-task-convergence.md) 旧路径。边界及独立验收见 §27–28 |

M46-04a–t 共 20 项已完成。按[实施顺序 §3](../design/implementation-sequence.md) 区分入口实测、组件反例及尚未取得的外部证据。B04/B05 跨批场景不在此结算。

### 2.1 M46-04a：同一外部执行器上的启动、关闭与重开（2026-12-21）

依据 [DEC-302 第 3 项](../decisions/DEC-302-runtime-convergence.md) 和 [DEC-328](../decisions/DEC-328-managed-conversation-assembly-gate.md)。
移除 `RuntimeConfig` 和 Runtime 内建执行器，不再有备用构造路径。外部所有者负责 `initialize` / `shutdown(true)`；
内部 Runtime 只管理自己的命令与角色。测试专用 `RuntimeExecutor` 只为没有宿主的独立用例提供所有者。

- [生命周期契约](../../tests/contract/runtime_lifecycle_test.cpp)：未启动或已关闭的执行器不能启动 Runtime，不隐式创建执行器；正常关停后原执行器仍能执行独立任务。
- [角色集成](../../tests/m48/m48_role_integration_test.cpp) `unattended_record_and_business_recall_after_reopen`：同一外部执行器（普通任务池一个线程）、同一 `RuntimeId`，先由对外唤醒决策、创建任务；关闭后重开，无新输入补记；重开 SQLite 和事件库后再由三角色召回。模型为脚本，事件、存储、记忆与角色执行使用实际实现。
- 新增反例在修正前复现：`request_shutdown()` 后仍可送入新消息；销毁首个 Runtime 后旧任务验证器仍被 worker 注册项持有。现验证拒收及旧验证器释放。重开的角色使用独立 worker 注册名，不改变持久事件身份。
- [关闭中断点](../../tests/m48/m48_agent_architecture_test.cpp) `role_checkpoint_restores_continuous_history_after_reconstruction`：阻塞角色结算写入，第一次 `finish_shutdown()` 等待超时不固定终态；释放写入后再次关闭并核对检查点与历史。
- 共享执行器后首次全量回归有 3 项失败。原用例将 Runtime 的独立池当作前提。改为分别验证[提前关闭宿主执行器会明确拒绝新建任务](../../tests/m28/m28_lifecycle_test.cpp)、[普通线程全忙时仍能为已受理任务整理补充上下文](../../tests/m29/m29_lifecycle_test.cpp)、[父任务领取后占满普通线程仍可派发并收回两个子任务](../../tests/m34/m34_subagent_test.cpp)。这 3 项各连续通过 3 次。没有增加线程；不主张普通线程全忙时新建任务或领取命令仍可完成。
- 验证结果：Linux Debug `cmake --build build/debug -j10` 成功，`ctest --test-dir build/debug -j5 --timeout 100 --output-on-failure` 全量 **221/221 通过**。`check_architecture.py`（沿用 16 条基线，无新增）、`check_platform_boundary.py`、`check_docs.py` 及 `git diff --check` 通过。
- **仍未验证**：`ManagedConversation::open` 仍明确拒绝启动。Mira Maintainers 待唯一服务接入真实存储、模型和任务依赖后，再从同一公开入口验证持久收件、显式发布、关闭及重开。未接 Mirage，未做真实模型、跨平台或长时间反复重开验证。

### 2.2 M46-04b：部署存储装配（2026-12-21）

依据 [DEC-328](../decisions/DEC-328-managed-conversation-assembly-gate.md) 和[运行收敛 §4](../design/runtime-convergence.md)。
[服务内存储](../../src/host/service_storage.cpp)按稳定的 `agent_id` 打开同一套事件、工件、记忆和目标库，向现有角色配置提供存储；不新建会话、历史索引或执行循环。

[角色集成测试](../../tests/m48/m48_role_integration_test.cpp)使用临时目录、真实文件与 SQLite、同一外部 Kairo 执行器、模拟器和脚本模型：

- `storage_open_and_failure_recovery`：公开入口拒启且不落盘。内部装配拒绝空身份、零预算、目录冲突、超限日志及重复打开；保留超限文件，解除故障或关闭后可重开。验证角色共享事件、记忆容量、任务工件换路由仍可读、不同部署隔离，以及执行器停止时服务和两个库均拒绝启动。
- `unattended_record_and_business_recall_after_reopen`：任务结算后关闭全部存储，重开无需新输入即可补记；再重开不重复整理，对外、决策、任务三者均能在模型请求中看到记忆。
- `deployment_commitment_reopens_without_duplicate_wake`：同一部署的到期约定只唤醒决策角色，查询不混入其他所有者的约定；再重开后仍只有一条投递记录。
- Linux Debug `cmake --build build/debug -j10` 成功；`mira_m48_role_integration_test` 单独通过；`ctest --test-dir build/debug -j5 --timeout 100 --output-on-failure` **221/221 通过**。架构检查沿用 16 条基线，无新增；平台边界、文档与 `git diff --check` 通过。
- **不在本项验收内**：记忆库和事件日志是分别限额，不是目录合计预算。Mira Maintainers 待容量治理接线后验证按重要性清理至 70%；待模型、环境任务与收发依赖接齐后，沿公开入口验证持久受理、显式外发、查证和重开。未接 Mirage；真实模型、跨平台和强杀或断电恢复需在相应部署与故障环境另验。B03 仍阻塞。

### 2.3 M46-04c：模型与角色装配（2026-12-21）

原实现 `f652dc0`（单模型约束由 §2.4 替代）：按 [DEC-328](../decisions/DEC-328-managed-conversation-assembly-gate.md) 和[运行收敛 §4](../design/runtime-convergence.md)，[服务内装配](../../src/host/service_storage.cpp)使用一个工厂、一份模型快照和 M46-04b 的存储。角色不再各自登记 provider 列表，记忆也不再单独打开模型。没有新增对话入口、调度器或推理轮次限制。

验证环境：`2d6eaf0` 上的 04c 工作树，Linux x86_64、GCC 13.3、Debug、`MIRA_WITH_MBEDTLS=ON`、Kairo v0.7.4。使用模拟器、SQLite、文件日志与脚本 provider，未向网络发送模型请求。

- [角色集成测试](../../tests/m48/m48_role_integration_test.cpp) `deployment_model_factory_failures`：缺工厂、返回空指针、复用单例、工厂异常和缺少严格结构化输出能力均不能完成装配。保持 ID 但改变模型选择器，记忆调用在推理前报告 `CapabilityMismatch`。
- `unattended_record_and_business_recall_after_reopen`：先在记忆离线的测试夹具中留下已完成任务；首次重开只触发无工具的记忆整理，再重开不重复处理。发送内部测试输入后，对外通知决策、决策创建任务，三个角色均用同一 profile 召回 `cobaltmarker`。工厂创建次数等于两次装配读取加实际推理次数。
- `cmake --build build/debug -j10` 成功。`ctest --test-dir build/debug -R '^mira_m48_role_integration_test$' --repeat until-fail:3 --timeout 100 --output-on-failure` 连续三次通过；`ctest --test-dir build/debug -j5 --timeout 100 --output-on-failure` **221/221 通过**。`python3 tools/check_architecture.py .`（沿用 16 条基线，无新增）、`python3 tools/check_platform_boundary.py .`、`python3 tools/check_docs.py .`、`git clang-format --diff HEAD` 和 `git diff --check` 通过。
- **仍未验证**：测试从内部角色入口输入，使用测试验证器和显式短记忆窗口。Mira Maintainers 待环境动作与目标验证、持久收件、显式发布接齐后，从唯一 `open + receive` 复验关闭与重开；有隔离部署及真实端点后补做互操作和并发验证。未接 Mirage，不宣称跨平台通过。B03 仍阻塞。

### 2.4 M46-04c 修订：按角色和任务选择模型（2026-12-21）

按 [DEC-328 修订](../decisions/DEC-328-managed-conversation-assembly-gate.md) 和[配置示例](../api/managed-conversation.md)，撤销单工厂入口。沿用同一套推理网关和部署事件日志；[选模实现](../../src/model/agent_models.cpp)仅保存稳定的目录键，不复制上下文，不把 provider 或凭据写入日志。

验证环境：`f652dc0` 上的修订工作树，Linux x86_64、GCC 13.3、Debug、`MIRA_WITH_MBEDTLS=ON`、Kairo v0.7.4。使用模拟器、SQLite、文件日志及七个脚本模型，不访问网络。

- [角色集成测试](../../tests/m48/m48_role_integration_test.cpp) `autonomous_role_models`：对外查询并切换，下一次请求保留输入和两次工具反馈；决策自身固定，仍能指定一个任务的模型。该任务推理期间，另一个任务按默认模型启动；前者自行换模后保留自己的任务 ID 和目标。两次记忆整理分别使用两个不支持工具的模型，共两次推理。
- 重开时更换 profile ID、改变任务默认模型，检查按稳定键和原任务 ID 恢复；其他角色引用未知模型时不提前清除选择。候选撤回后不自动复活旧选择，也不锁死当时的默认值。
- `cmake --build build/debug -j10` 成功；`ctest --test-dir build/debug -R '^mira_m48_role_integration_test$' --repeat until-fail:3 --timeout 100 --output-on-failure` 连续三次通过；`ctest --test-dir build/debug -j5 --timeout 100 --output-on-failure` **221/221 通过**，含安装包消费者。`python3 tools/check_architecture.py .`（16 条存量，无新增）、`python3 tools/check_platform_boundary.py .`、`python3 tools/check_docs.py .`、`git clang-format --diff HEAD` 和 `git diff --check` 通过。
- **未验证**：同 ID 恢复选择不是任务自动续跑。任务目标仍用测试验证器；公开 `open` 未放通，未接 Mirage 或 Miracle。Mira Maintainers 待具备隔离的多模型端点和正式入口后补验跨方言切换、真实上下文容量、并发及重开。M46-04 仍在进行，B03 仍阻塞。

### 2.5 M46-04d：任务环境输入派发（2026-12-21）

按 [DEC-328](../decisions/DEC-328-managed-conversation-assembly-gate.md) 和[输入派发设计](../design/journaled_input_dispatch_design.md)，[任务运行时](../../src/model/task_agent_runtime.cpp)用任务所属环境、会话与部署事件库装配[现有派发器](../../src/model/action_dispatcher.cpp)，删除测试提供派发器的工厂。任务仍用共用 AgentLoop。一次交接不排队，原动作号与观察纪元随输入到达[模拟器](../../adapters/simulator/simulator_environment.cpp)。

验证环境：`0576056` 上的 04d 工作树，Linux x86_64、GCC 13.3、Debug、`MIRA_WITH_MBEDTLS=ON`、Kairo v0.7.4。使用模拟器、脚本模型和测试验收器，不访问网络。

- [角色集成测试](../../tests/m48/m48_role_integration_test.cpp) `task_effect_and_goal_are_independent`：从内部对外输入经决策创建任务，使用部署存储与角色装配。重开文件核对准备、开始、回执及效果确认的顺序和原动作号。效果未确认时只执行一次且任务失败；效果确认但目标未满足时仍须继续，不能凭平台回执完成任务。
- `task_input_withdrawn_before_execution`：在写入派发开始后、执行前撤回任务或改变显示纪元，两者均零输入。前者曾因退出时向已取消任务回写阶段而产生 `settlement_error`，现只记录本次循环退出，断言 `Cancelled` 且无结算错误；后者记录拒绝，重新推理。
- 角色集成测试 `ctest --test-dir build/debug -R '^mira_m48_role_integration_test$' --repeat until-fail:3 --timeout 100 --output-on-failure` 连续三次通过。`cmake --build build/debug -j10` 成功；`ctest --test-dir build/debug -j5 --timeout 100 --output-on-failure` **221/221 通过**。`python3 tools/check_architecture.py .`（16 条存量，无新增）、`python3 tools/check_platform_boundary.py .`、`python3 tools/check_docs.py .`、`git clang-format --diff HEAD`、`git diff --check` 通过。
- **未验证**：[正式装配](../../src/host/service_storage.cpp)还没有任务效果和自然语言目标的验收器，缺失时不启动任务；上述测试不证明 `open + receive` 已可用。Mira Maintainers 待判据确定后替换测试验收器并复验，从真实隔离环境补验并发争用、资源让出和设备动作。未接 Mirage 或 Miracle，未覆盖真实断电。M46-04 仍在进行，B03 仍阻塞。

### 2.6 M46-04e：任务智能体在原循环核对效果与目标（2026-12-21）

按 [DEC-322 修订](../decisions/DEC-322-internal-agent-activation.md)和 [DEC-328](../decisions/DEC-328-managed-conversation-assembly-gate.md)，[任务运行时](../../src/model/task_agent_runtime.cpp)不再要求验收器或工厂。[共用循环](../../src/model/agent_loop.cpp)把执行后的新观察、上一步动作摘要和回执交给任务智能体。下一次决策用 `effect_confirmed` 核对上一动作，用 `action` 决定下一步或结束，不另发验收请求。Workflow 的确定性验证不变。

验证环境：`a175a0b` 上的 04e 工作树，Linux x86_64、GCC 13.3、Debug、`MIRA_WITH_MBEDTLS=ON`、Kairo v0.7.4。使用模拟器、脚本模型和部署文件存储。

- [角色集成](../../tests/m48/m48_role_integration_test.cpp) `task_effect_and_goal_are_independent`：从内部对外输入经决策创建任务。点击、确认点击并返回、确认返回并完成，共 3 次请求、3 次观察、2 次输入。反例中 `done` 同时否认效果，任务失败且只执行 1 次输入。重开事件库逐项核对动作号、回执、确认、阶段结算与终态。
- [循环](../../tests/m3/m3_agent_loop_test.cpp)与[检查点](../../tests/m4/m4_checkpoint_test.cpp)：观察失败、无可用观察（包括只有无文字节点的 UI 树）、取消或缺少确认时保留原待核号，不自动重发。未知回执可由后续明确的效果确认结清，不要求目标同时达到。
- [工具反馈](../../tests/m3/m3_tool_loop_test.cpp)测试发现原动作回填曾包含 `type.text`，已改为只带动作、坐标与理由，工具结果和待核动作可同时进入下一决策。M25 两项和 M29 一项原用空观察，改用有内容的测试观察；[更正测试](../../tests/m29/m29_loop_interruption_test.cpp)核对执行后界面、原动作与新消息同轮到达。
- `cmake --build build/debug -j10` 成功；`ctest --test-dir build/debug -j5 --timeout 100 --output-on-failure` **221/221 通过**。`ctest --test-dir build/debug -R '^mira_m48_role_integration_test$' --repeat until-fail:3 --timeout 100 --output-on-failure` 连续三次通过。`python3 tools/check_architecture.py .`（16 条存量，无新增）、`python3 tools/check_platform_boundary.py .`、`python3 tools/check_docs.py .`、`git clang-format --diff HEAD`、`git diff --check` 通过。
- **未验证**：脚本结果不证明真实模型判断准确或外部效果实际发生。Mira Maintainers 待真实模型与隔离设备就绪后补验；待持久收件与显式发布接通后，从唯一 `open + receive` 复验收发、关闭与重开。未开放公开入口，未接 Mirage 或 Miracle。M46-04 仍在进行，B03 仍阻塞。

### 2.7 M46-04f：持久收件与对外角色首次交接（2026-12-21）

依据 [DEC-328](../decisions/DEC-328-managed-conversation-assembly-gate.md) 和[收件设计 §3](../design/host-intake.md)。[服务内部收件](../../src/host/service_intake.cpp)先查路由权限，再用部署、来源、渠道及输入号核对同一日志已有的事件索引。正文、地址和引用作为同一敏感 JSON 原件保存。`MiraExternalInputAccepted` 只记 `{id,digest,bytes}`，其事件号就是 `acceptance`，以文件日志 `ProcessCrash` 写入为受理点，不声明断电耐久。已有角色历史检查点仍保存上下文，不能据此声称整个日志不含正文。

[对外角色](../../src/model/agent_role_runtime.cpp)接收同一份编码，按原有队列进入当前上下文；检索仍取 `content`。未恢复旧收件库、独立对话或第二条角色循环。若受理日志未写入，已存工件本身不触发工作，同号同文重试可复用；未关联工件清理仍须与容量管理合验。

验证环境：`8922e03` 上的 04f 工作树，Linux x86_64、GCC 13.3、Debug、`MIRA_WITH_MBEDTLS=ON`、Kairo v0.7.4。[角色集成](../../tests/m48/m48_role_integration_test.cpp) `durable_outward_intake` 使用模拟器和脚本模型，实际部署存储及 Kairo 工作线程。

- 两个并发调用取得同一受理号。首轮模型阻塞时，另一渠道同号更正已受理；第二次请求依次包含原件、带引用的更正。两次有效交接只唤醒对外角色，模型正文零外发。关闭角色模拟交接失败，第三件仍已收且有错误原因。重开后逐件核对工件与事件顺序，重投不再推理。
- 取消、过期、未绑定路由和撤权均拒收；同号改文、改目的地或引用不覆盖原件。人为填满事件日志时，只有工件不算受理；恢复容量后同号重试成功。移除第三件原件后再核对返回 `WriteUncertain`，不重建、不唤醒。
- `cmake --build build/debug -j10` 成功；`ctest --test-dir build/debug -j5 --timeout 100 --output-on-failure` **221/221 通过**。`ctest --test-dir build/debug -R '^mira_m48_role_integration_test$' --repeat until-fail:3 --timeout 100 --output-on-failure` 连续三次通过。`python3 tools/check_architecture.py .`（16 条存量，无新增）、`python3 tools/check_platform_boundary.py .`、`python3 tools/check_docs.py .`、`git clang-format --diff HEAD`、`git diff --check` 通过。
- **未验证/未接通**：`pending_inputs` 未结容量、自动续办与副作用查证、显式发布、公开查询和关闭仍由 Mira Maintainers 在对应装配完成后从唯一入口联验。未做进程故障注入；待续办可用后补测受理和交接之间中断。真实模型与隔离设备就绪后另验；不接 Mirage、Miracle。M46-04 仍在进行，B03 仍阻塞。

### 2.8 M46-04g：重开补交尚未取出的外部消息（2026-12-21）

依据 [DEC-328](../decisions/DEC-328-managed-conversation-assembly-gate.md) 和[收件设计 §3](../design/host-intake.md)。[内部装配](../../src/host/service_storage.cpp)启动角色前从[部署日志](../../src/host/service_intake.cpp)按序核对受理与取件证据，只读取待补交的敏感原件；恢复角色历史后通过同一 `accept_external_agent_message` 交接。无新线程、持久队列或宿主回调。重开扫描按页进行，待补交原件暂存在本次装配中，尚未接入 `pending_inputs`。

[共用循环](../../src/model/conversation_loop.cpp)使用已有 `RoleMessageInjected`，其摘要覆盖整份消息而非正文。文件日志写入成功才允许角色进入推理。一次取件记录不证明模型收到、行动成功或完成记忆；即使在写入后、推理前中断，也不能仅凭未见检查点自动重跑。

验证环境：`59a9dbd` 上的 04g 工作树，Linux x86_64、GCC 13.3、Debug、`MIRA_WITH_MBEDTLS=ON`、Kairo v0.7.4。使用部署文件存储、模拟器和脚本模型。

- [角色集成](../../tests/m48/m48_role_integration_test.cpp) `durable_outward_intake`：关闭角色后第三件已受理但交接失败。重开无需新输入便在先前更正之后读取原件；再次重开及重投后共 3 次推理、零外发。
- `reopen_preserves_queued_inputs`：同文不同号，首件在推理中关闭，后两件已交队列。首次重开令队列拒收，装配明确报错；再开只按受理顺序补交后两件。删除下一份未取原件后装配返回 `NotFound`。
- [角色测试](../../tests/m48/m48_agent_architecture_test.cpp) `injection_write_failure_stops_before_inference`：注入取件写入失败，模型零调用，关闭报告 `DataLoss`。`ctest --test-dir build/debug -R '^mira_m48_(role_integration|agent_architecture)_test$' --repeat until-fail:3 --timeout 100 --output-on-failure` 两组各连续三次通过。
- `cmake --build build/debug -j10` 成功；`ctest --test-dir build/debug -j5 --timeout 100 --output-on-failure` **221/221 通过**。`python3 tools/check_architecture.py .`（16 条存量，无新增）、`python3 tools/check_platform_boundary.py .`、`python3 tools/check_docs.py .`、`git clang-format --diff HEAD`、`git diff --check` 通过。
- **未验证/未接通**：本次通过角色关闭及重开复现受理后未交接，未强杀进程。Mira Maintainers 待隔离进程及实际端点可用后补测进程中断和真实推理；待在途查证、未结容量、显式发布、查询和关闭接齐后再从唯一 `open + receive` 联验。未接 Mirage 或 Miracle。M46-04 仍在进行，B03 仍阻塞。

### 2.9 M46-04h：部署收件容量与取件释放（历史，已由 §2.9.1 替代）

依据 [DEC-328](../decisions/DEC-328-managed-conversation-assembly-gate.md) 和[收件设计 §3](../design/host-intake.md)。[服务装配](../../src/host/service_storage.cpp)在打开部署时固定正数 `pending_inputs`。[收件逻辑](../../src/host/service_intake.cpp)先核对原件，仅对新件在写入前检查容量。沿用 04g 的日志索引，重开重建，此后只读新增事件，分页止于本次快照。没有新增事件、持久队列或后台任务。

验证环境：`c7f1c60` 上的 04h 工作树，Linux x86_64、GCC 13.3、Debug、`MIRA_WITH_MBEDTLS=ON`、Kairo v0.7.4。使用部署文件存储、模拟器和脚本模型。见[角色集成测试](../../tests/m48/m48_role_integration_test.cpp)：

- `storage_open_and_failure_recovery`：容量为零时返回 `InvalidArgument`，不创建目录。
- `durable_outward_intake`：容量为 1，首件已取但模型被阻塞，另一渠道的更正仍可入队。满时重投得到原回执，改文冲突，新件拒绝且工件目录字节数不变。取件后同号新件可重试，交接失败仍占位。
- `reopen_preserves_queued_inputs`：排队 17 件，超过循环默认的 16 件，下一件明确拒绝。缩容至 1，模拟首次重开交接拒绝后再开，全部 17 件进入对外上下文，未重放首件或引入被拒件。
- `ctest --test-dir build/debug -R '^mira_m48_role_integration_test$' --repeat until-fail:3 --timeout 100 --output-on-failure` 连续三次通过。
- `cmake --build build/debug -j10` 成功；`ctest --test-dir build/debug -j5 --timeout 100 --output-on-failure` **221/221 通过**，31.91 秒。`python3 tools/check_architecture.py .`（16 条存量，无新增）、`python3 tools/check_platform_boundary.py .`、`python3 tools/check_docs.py .`、`git clang-format --diff HEAD` 和 `git diff --check` 通过。
- **未验证/未接通**：此次只验证收件容量，不证明已取件的效果、交付或记忆已经完成。Mira Maintainers 待显式发布、在途查证、查询和关闭接齐后，从唯一 `open + receive` 联验；待隔离进程和实际端点可用后补测强杀重开与真实推理。未接 Mirage 或 Miracle。M46-04 仍在进行，B03 仍阻塞。

#### 2.9.1 M46-04h 复核：忙时持续收件，按序分批续取（2026-12-21）

维护者确认：积压不是拒收理由。按 [DEC-328](../decisions/DEC-328-managed-conversation-assembly-gate.md) 撤销 `pending_inputs`、未取件常驻计数索引和按积压扩容。[收件](../../src/host/service_intake.cpp)先核重、持久受理，只交接原件引用。重开分页扫描日志快照，按受理顺序补交尚未取出的引用。[共用收件队列](../../src/model/loop_support.hpp)在锁外读取本批原件；[现有角色工作线程](../../src/model/agent_role_runtime.cpp)在取件时刷新召回，仍有积压则继续。没有另起调度器。

默认 16 是单批取件数量和未持久化内联消息的排队上限，不是外部积压上限、上下文长度或推理轮次限制。引用占用仍随积压增长；实际日志字节、工件和内存资源并非无限。取件证据只说明原件已取出，不是阅读或行动完成证明。

验证环境：`72c3e6a` 上的修订工作树，Linux x86_64、GCC 13.3、Debug、`MIRA_WITH_MBEDTLS=ON`、Kairo v0.7.4。使用文件存储、模拟器与脚本模型。见[角色集成测试](../../tests/m48/m48_role_integration_test.cpp)：

- `durable_outward_intake`：重投、冲突、跨渠道更正、受理后交接失败与重开、日志字节不足仍按实际结果报告。
- `busy_outward_drains_durable_backlog(false)`：阻塞首件推理，两个来源再交 33 件及一次重投。释放后共四次请求，新增输入为 1、16、16、1，顺序一致，无需新件触发或重开。
- `busy_outward_drains_durable_backlog(true)`：排队后移除第二份原件，整批不发起推理，首份健康原件也不误记取出。
- `reopen_preserves_queued_inputs`：首件在途停止，剩余 18 件经一次重开交接失败后再次重开，按序取出，不重放在途首件；已擦除的未取原件使装配明确失败。
- `ctest --test-dir build/debug -R '^mira_m48_role_integration_test$' --repeat until-fail:3 --timeout 100 --output-on-failure` 连续三次通过。
- `cmake --build build/debug -j10` 成功；`ctest --test-dir build/debug -j5 --timeout 100 --output-on-failure` **221/221 通过**，38.54 秒。`python3 tools/check_architecture.py .`（16 条存量，无新增）、`python3 tools/check_platform_boundary.py .`、`python3 tools/check_docs.py .`、`git clang-format --diff HEAD` 和 `git diff --check` 通过。
- **未验证/未接通**：目前按条数分批，不证明任意长正文都能进入上下文。Mira Maintainers 在 04i 接入预览、按来源选择和原件读取后验证超窗积压，在 04j 接入定时自发关联后验证优先回看与重开。交接失败仍依赖重开，未证明在途效果可恢复。待显式发布、查证、查询和关闭接齐后从唯一入口联验，待隔离进程和真实端点就绪后补测强杀重开与真实推理。未接 Mirage、Miracle。M46-04 仍在进行，B03 仍阻塞。

### 2.10 M46-04i：对外智能体按预览选择阅读或忽略（2026-12-21）

依据 [DEC-328](../decisions/DEC-328-managed-conversation-assembly-gate.md) 与[收件设计 §3](../design/host-intake.md)。[原件读取](../../src/host/service_intake.cpp)通过部署日志中的受理号找到原工件。沿用[同一角色队列](../../src/model/loop_support.hpp)分批取件，[对话循环](../../src/model/conversation_loop.cpp)在提交取件证据前按当前必需上下文预检。[展示和选择](../../src/model/outward_inbox.cpp)只处理本批或指定引用，沿用[对外角色工具](../../src/model/agent_role_runtime.cpp)；不增加模型总结、来源会话、工具或后台任务。

验证环境：`4a5bbe7` 上的工作树，Linux x86_64、GCC 13.3、Debug、`MIRA_WITH_MBEDTLS=ON`、Kairo v0.7.4。[收件集成测试](../../tests/m48/m46_outward_inbox_test.cpp)使用部署文件存储、模拟器与脚本推理：

- `choose_inputs(false)`：推理阻塞时加入三件，按序展示短文及长文预览，在多字节字符之前截断。角色先选中间一件并读到原文末尾，再忽略第一件，同源第三件仍可见。
- `choose_inputs(true)`：40,000 token 配置下，两来源 12 件超出可用输入窗口。按来源概览仍含全部受理号及原序号，按号打开所选原件。忽略一来源本批六件，保留其他来源、同来源前批和后来的新件。重开无重复补交，被忽略原件仍可查。
- `pages_after_reopen`：重开后按上轮受理号跨 UTF-8 分页阅读，两页拼回原文。`overview_cannot_fit`：来源名本身超过窗口，未调用推理、未误记取出，角色关闭报告 `MinimumSetTooLarge`，部署仍可识别未交件。
- 首次回归中，原收件测试仍要求整段原件 JSON 原样出现在请求里。改为核对短文全部原字段和新增的长度、受理号；超窗负例按实际语义检查关闭返回上下文失败而非正常关闭。`ctest --test-dir build/debug -R '^mira_(m46_outward_inbox|m48_role_integration|m48_agent_architecture)_test$' --repeat until-fail:3 --timeout 100 --output-on-failure -j3` 三项各连续通过三次。
- `cmake --build build/debug -j10` 成功；`ctest --test-dir build/debug -j5 --timeout 100 --output-on-failure` **222/222 通过**，34.98 秒。`python3 tools/check_architecture.py .`（16 条存量，无新增）、`python3 tools/check_platform_boundary.py .`、`python3 tools/check_docs.py .`、`git clang-format --diff HEAD` 和 `git diff --check` 通过。
- **限制与未验证**：按页读取不保证无限页同时留在上下文。最小请求超窗需要解决容量问题再重开，不自动换模。脚本只证明选择可执行，不代表真实模型会优先选某条。Mira Maintainers 在 04j 实现后补验定时优先回看和重开；待真实端点、隔离进程和显式发布、查证、查询及关闭就绪后，从唯一入口补验真实推理、外发与强杀重开。本项未接 Mirage、Miracle，不放通 `open`。M46-04 仍在进行，B03 仍阻塞。

### 2.11 M46-04j：定时回看待处理的外部原件（2026-12-21）

按 [DEC-325](../decisions/DEC-325-role-messages-and-continuity.md)、[DEC-328](../decisions/DEC-328-managed-conversation-assembly-gate.md) 与[收件设计 §3](../design/host-intake.md)，[对外角色](../../src/model/agent_role_runtime.cpp)在 `send_message` 的定时自发消息上记录受理号和可选说明。沿用 Kairo 定时投递及[同一队列](../../src/model/loop_support.hpp)，到期优先于普通积压，按号取回[原文或预览](../../src/model/outward_inbox.cpp)。[对话循环](../../src/model/conversation_loop.cpp)把回看和新来信分开记录；回看推理返回并被接纳才结算提醒。普通消息送达时点不变。[记忆整理](../../src/model/agent_role_runtime_memory.cpp)不因未到期的回看而保留整段工作历史。

验证环境：`a15a3e8` 上的工作树，Linux x86_64、GCC 13.3、Debug、`MIRA_WITH_MBEDTLS=ON`、Kairo v0.7.4。[收件集成测试](../../tests/m48/m46_outward_inbox_test.cpp)使用部署文件存储、模拟器与脚本模型：

- `revisit_input(false)`：从长文预览定时自发，返回 `pending_input`，定时记录只关联原件。到期时另一条输入正在推理，两件普通来信已排队。当前推理和 `context_recall` 正常完成，下一请求含工具结果、回看说明和预览，再下一请求按序带入两件普通来信。四件来信仅四次受理和四次普通取件。
- `revisit_input(true)`：无说明的定时回看不阻止时间窗整理。到期前关闭、到期后重开；在回看推理中再次关闭，尚无送达记录。再重开取回同一短文，成功送达一次，随后重开不重投。两次回看尝试均不算新来信。
- 首次联跑中，`busy_outward_drains_durable_backlog(true)` 发现普通原件丢失被误报为角色关闭失败。改回本批请求组装失败，既不提交取件证据，也不在已取空的队列上重试；保留原测试断言。
- `cmake --build build/debug -j10` 成功。修正后 `ctest --test-dir build/debug -R '^mira_(m46_outward_inbox|m48_role_integration|m48_agent_architecture)_test$' --repeat until-fail:3 --timeout 100 --output-on-failure -j3` 三项各连续通过三次。`ctest --test-dir build/debug -j5 --timeout 100 --output-on-failure` **222/222 通过**，36.97 秒。`python3 tools/check_architecture.py .`（16 条存量，无新增）、`python3 tools/check_platform_boundary.py .`、`python3 tools/check_docs.py .`、`git clang-format --diff HEAD` 和 `git diff --check` 通过。
- **限制与未验证**：送达只说明回看请求被模型处理并返回，不证明业务完成。原件缺失或最小上下文装不下须先解决原因再重开。Mira Maintainers 待隔离进程与真实端点就绪后补验强杀恢复及模型自主选择；待显式发布、在途效果查证、查询与关闭接通后，补验唯一入口与真实外发。未接 Mirage、Miracle，不开放 `open`。M46-04 仍在进行，B03 仍阻塞。

### 2.12 M46-04k：对外角色显式调用部署渠道（2026-12-21）

按 [DEC-327](../decisions/DEC-327-external-publication-tool.md) 和[效果设计 §3](../design/capability-effects.md)，[部署装配](../../src/host/service_storage.cpp)向[对外角色的原工具](../../src/model/agent_role_runtime.cpp)提供 `HostChannel.send`。`destination` 可附 `source`、`channel` 消歧；不使用最后一封来信选目标。发送前在原日志按工具操作号记录目标和正文摘要，之后复用 `ToolExecuted` 与现有记忆路径。不增加工具、回复循环或发件队列。

验证环境：`46c9a2d` 上的工作树，Linux x86_64、GCC 13.3、Debug、`MIRA_WITH_MBEDTLS=ON`、Kairo v0.7.4。使用文件存储、模拟器、脚本模型和受控渠道回调，不访问真实渠道。

- [收发集成测试](../../tests/m48/m46_outward_inbox_test.cpp) `explicit_channel_publication`：一件来信触发九次显式调用。目标不明确、不存在、发送权限拒绝、核权异常四次均未进入 `send`。另五次在回调中可核对同号准备记录，含跨来源同名目标消歧成功一次、明确未发一次、不确定、未知及抛异常各一次。核对下一请求的工具反馈、事件操作号、不确定标志及摘要不泄露测试标记。结尾普通文本、重开重投和再次提交原不明操作均未增加发送。`choose_inputs` 覆盖未配置发送回调时不绑定发布器。
- `cmake --build build/debug -j10` 成功。`ctest --test-dir build/debug -R '^mira_(m46_outward_inbox|m48_role_integration|m48_agent_architecture)_test$' --repeat until-fail:3 --timeout 100 --output-on-failure -j3` 三项各连续通过三次。`ctest --test-dir build/debug -j5 --timeout 100 --output-on-failure` **222/222 通过**，35.99 秒。`python3 tools/check_architecture.py .`（16 条存量，无新增）、`python3 tools/check_platform_boundary.py .`、`python3 tools/check_docs.py .`、`git clang-format --diff HEAD` 和 `git diff --check` 通过。
- **限制与未验证**：此处验证同一操作号，不把新的显式调用按文字相似度合并。只留准备记录、缺失回执时不得推断未发；本项没有调用 `lookup`。Mira Maintainers 待原操作查证、关闭与隔离渠道就绪后，补验中断重开、回执缺失、更正与最终交接排序、真实投递和唯一入口。未接 Mirage、Miracle，不宣称跨平台通过。`open` 未放通，M46-04 仍在进行，B03 仍阻塞。

### 2.13 M46-04l：外发不明时只查原操作（2026-12-21）

按 [DEC-327](../decisions/DEC-327-external-publication-tool.md) 和[效果设计 §3](../design/capability-effects.md)，[部署渠道](../../src/host/service_storage.cpp)在发送结果不明时用 `HostAccess::Inspect` 查一次，结果走原工具反馈。重开复用[角色事件扫描](../../src/host/service_intake.cpp)，在锁外查询尚无明确结果的操作。只按完整路由和原操作号查；迟到结果只补入原日志，不重发、不唤醒角色，不新增工具或发件队列。

验证环境：`c335075` 上的工作树，Linux x86_64、GCC 13.3、Debug、`MIRA_WITH_MBEDTLS=ON`、Kairo v0.7.4。文件存储、模拟器、脚本模型、受控渠道。

- [收发集成测试](../../tests/m48/m46_outward_inbox_test.cpp) `reconcile_channel_publications`：五次显式发布中，两次确定结果不查询，两次同文不同号分别查明已送达和未发，发送与查询均抛异常的一次向模型反馈不确定且不泄露异常原文。另直接调用同一部署发布器，在渠道接手后置取消，保留只有准备记录、没有工具回执的现场。
- 撤下发送回调后连续五次重开装配：同名异路由不查，查询权限拒绝不查，恢复授权后查两笔、确认一笔，随后只查剩余一笔，最终零查询。核对未决数 `2 → 2 → 1 → 0 → 0`、两个结果事件的原操作号及状态、模型推理和发送次数不增加。
- `cmake --build build/debug -j10` 成功。`ctest --test-dir build/debug -R '^mira_(m46_outward_inbox|m48_role_integration|m48_agent_architecture)_test$' --repeat until-fail:3 --timeout 100 --output-on-failure -j3` 三项各连续通过三次。`ctest --test-dir build/debug -j5 --timeout 100 --output-on-failure` **222/222 通过**，35.80 秒。`python3 tools/check_architecture.py .`（16 条存量，无新增）、`python3 tools/check_platform_boundary.py .`、`python3 tools/check_docs.py .`、`git clang-format --diff HEAD` 和 `git diff --check` 通过。
- **限制与未验证**：不是进程强杀或断电实验。查证依赖渠道正确绑定操作与载荷并配合截止时间；没有真实渠道、超时阻塞或跨平台证据。Mira Maintainers 待隔离进程和实际渠道就绪后补验上述场景、更正与最终交接排序；待迟到结果补记、查询和关闭接齐后再从唯一入口联验。未接 Mirage、Miracle。`open` 未放通，M46-04 仍在进行，B03 仍阻塞。

### 2.14 M46-04m：重开查明的外发结果进入经历记忆（2026-12-21）

按 [DEC-327](../decisions/DEC-327-external-publication-tool.md) 和[记忆连续性 §3](../design/memory-continuity.md)，[角色日志扫描](../../src/host/service_intake.cpp)区分还需查证的操作和已经查明、尚待补记的回执。[内部装配](../../src/host/service_storage.cpp)按原操作号写入统一经历库，凭据写成后才确认补记。复用原事件日志、记忆变更凭据和正常检索，不另建工具、持久表、调度器或模型轮次。

验证环境：`13ffd31` 上的工作树，Linux x86_64、GCC 13.3、Debug、`MIRA_WITH_MBEDTLS=ON`、Kairo v0.7.4。文件事件日志、SQLite 记忆、模拟器、脚本模型、受控渠道。

- [收发集成测试](../../tests/m48/m46_outward_inbox_test.cpp) `reconcile_channel_publications`：五次重开中，未查明不记确定结果；原工具报不明和仅有准备记录的两笔分别确认送达、未发。核对操作号、两项来源、版本及补记凭据数量，未增加发送或推理。
- `resume_publication_memory`：关闭记忆库使查证落盘后写入失败，装配报错；撤下查询回调仍可重开补记。再保留 SQLite 提交，截去日志末尾的补记确认，重开后版本仍为 1。此时共发送一次、查证一次、零推理。用原操作号作为下一条来信，核对对外模型请求的召回段有查明结果、没有原正文。显式写入过期墓碑后重开不复活。
- `cmake --build build/debug -j10` 成功。`ctest --test-dir build/debug -R '^mira_(m46_outward_inbox|m48_role_integration|m48_agent_architecture|m48_role_memory_recording)_test$' --repeat until-fail:3 --timeout 100 --output-on-failure -j4` 四项各连续通过三次。`ctest --test-dir build/debug -j5 --timeout 100 --output-on-failure` **222/222 通过**，35.66 秒。`python3 tools/check_architecture.py .`（16 条存量，无新增）、`python3 tools/check_platform_boundary.py .`、`python3 tools/check_docs.py .`、`git clang-format --diff HEAD` 和 `git diff --check` 通过。
- **限制与未验证**：只记操作结果，不复原完整发言，不证明自然语言一定命中或已完成自动遗忘。中断是受控模拟，不是强杀或断电实验。Mira Maintainers 待实际端点、渠道和隔离环境就绪后补验真实推理、渠道核验、更正与交接排序、进程故障和跨平台行为；待查询与关闭接齐后从唯一入口联验。未接 Mirage、Miracle，`open` 未放通，M46-04 仍在进行，B03 仍阻塞。

### 2.15 M46-04n：丢失回执后只读核对原输入（2026-12-21）

按 [DEC-328](../decisions/DEC-328-managed-conversation-assembly-gate.md) 和[收件 §3](../design/host-intake.md)，[内部服务存储](../../src/host/service_storage.hpp)的 `inspect` 与[收件及角色读件](../../src/host/service_intake.cpp)共用受理事件和原件查找。按查询权限核对完整输入引用，返回原受理号，不重投、不向模型或渠道发请求。没有新增索引、队列或公开入口。

验证环境：`e47630f` 上的工作树，Linux x86_64、GCC 13.3、Debug、`MIRA_WITH_MBEDTLS=ON`、Kairo v0.7.4，文件事件日志及工件、模拟器、脚本模型。

- [角色集成测试](../../tests/m48/m48_role_integration_test.cpp) `durable_outward_intake`：模型阻塞期间，跨渠道同号分别查到各自的受理号；同渠道改目的地与缺记录均报 `NotFound`。仅有收件权限不能查询，查询权限可独立使用；取消和过期等待均报查询错误。
- 工件写成但受理失败时查不到受理依据；受理成功但交接失败时仍能核实受理。两次重开均可在装配角色前查到原号，日志字节数不变；删除受理原件后查询返回 `WriteUncertain` 和原因，不给受理号。核对累计受理、交接、模型请求及外发次数。
- `cmake --build build/debug -j10` 成功。`ctest --test-dir build/debug -R '^mira_(m48_role_integration|m46_outward_inbox)_test$' --repeat until-fail:3 --timeout 100 --output-on-failure -j2` 两项各连续通过三次。`ctest --test-dir build/debug -j5 --timeout 100 --output-on-failure` **222/222 通过**，39.99 秒。`python3 tools/check_architecture.py .`（16 条存量，无新增）、`python3 tools/check_platform_boundary.py .`、`python3 tools/check_docs.py .`、`git clang-format --diff HEAD` 和 `git diff --check` 通过。
- **限制与未验证**：核对身份不等于核对本次提交的正文或处理进度。未接 Mirage、Miracle，未模拟真实宿主断连、进程强杀或真实渠道交接。Mira Maintainers 待进度、历史查询及关闭接齐，且隔离环境可用后，从唯一入口补验上述故障、渠道与跨平台行为。`open` 未放通，M46-04 仍在进行，B03 仍阻塞。

### 2.16 M46-04o–t：唯一服务联合交付（2026-12-21）

**交付与可观察结果**

- **04o**：[查询](../../src/host/service_intake.cpp)沿用受理原件、取件摘要和对应运行号。`progress` 不猜下游任务，`history` 每页最多 64 条，只返回当前授权路由的来信和确认送达正文。`changed` 只提示重新查询。未另建会话库。
- **04p**：[工具装配](../../src/host/service_storage.cpp)把可信本地工具和[基础操作](../../include/mira/basic_tool_adapter.hpp)交给已有循环。提供命令能力即可用 `exec`；快照支持 `read/grep`，条件提交支持 `edit/write`。不强制工具选路，局部编辑不授整写。未开放未经审查的第三方工具。
- **04q**：[受理](../../src/host/service_intake.cpp)与[渠道交接](../../src/host/service_storage.cpp)按 [DEC-327](../decisions/DEC-327-external-publication-tool.md) 排序。适配器在不可撤回接手时同步调用 `PublicationHandoff`。关联范围为目标来源和本轮取件来源，不声称覆盖任意任务依赖。未明只查原号，确认后补记，不重发。
- **04r/s**：[服务](../../src/host/host_service.cpp)借用外部 Kairo，独占同一部署。时间窗口和扫描间隔同时为正才启动已有记忆扫描。[关闭](../../src/runtime/runtime.cpp)先停收，等待控制、角色、任务和记忆；控制已静止但角色仍在渠道回调时返回 `Draining`，再次关闭可取得最终未取件数与未决操作号。成功关闭不关闭外部 Kairo。

**04t 验收证据（Linux Debug）**

- [公开入口测试](../../tests/m48/m46_managed_service_test.cpp)：S03 阻塞模型时同号同文复用、改文冲突、跨来源顺序；同来源跨渠道更正在先旧交接为零，交接在先只核原号，无关来源不拦截。阻塞渠道时仍受理 67 件，历史分页 64 + 3，关闭超时后续关，重开无需重投。另在[角色集成测试](../../tests/m48/m48_role_integration_test.cpp)中主动关闭角色，验证受理后交接拒绝、重开补交；不是每件输入都向 Kairo 单独提交，也未把该故障注入称为公开入口实测。
- S01/S04/S10 单轮：同一入口验证渠道可用时普通正文零发送、不强制唤醒其他角色；显式发布只到指定目标，未决报告、重复重开按原号查证、历史不重复。验证可信工具与五项基础能力、工具回执和路由权限。对外 `send_message` → 决策 `create_task` → 任务完成 → 时间窗口整理 → 另一来源重开召回。测试等到任务记忆提议之后出现时间窗口记录事件再关闭，以重开召回核实持久化。补记中断另见[收件测试](../../tests/m48/m46_outward_inbox_test.cpp)，文件观察反例见[基础工具测试](../../tests/m46/m46_basic_tools_test.cpp)。
- S11：[终端示例](../../examples/memory_chat.cpp)通过[本机 HTTP 服务](../../tests/contract/host_entry_test.py)实测同步 Chat Completions。双键无正文截断、工具截断、完整发布和私有正文共四次请求，仅一次可见外发；核对思考不回灌、工具回执与重开重投。同步与流式首个有效别名、跨块镜像、4 MiB 及超一字节分别由[方言](../../tests/m3/m3_dialect_test.cpp)与 [SSE](../../tests/m3/m3_sse_test.cpp)测试覆盖；逐笔核算和不隐式换源见[网关](../../tests/m3/m3_gateway_test.cpp)和[监督器](../../tests/m3/m3_supervisor_budget_test.cpp)。不把组件反例说成公开入口流式实测。

**验证记录**（`f5d5d30` 上的工作树，Linux x86_64 Debug）

- `cmake --build build/debug -j10` 成功。最终 `ctest --test-dir build/debug -j5 --timeout 100 --output-on-failure` **223/223 通过**，37.51 秒。另以 `-R '^mira_(m46_managed_service|m48_role_integration|m46_outward_inbox|host_entry)_test$' --repeat until-fail:3 -j4` 并行复跑，4 项各连续通过 3 次，12.28 秒。架构检查（16 条存量、无新增）、平台边界、文档、`git clang-format --diff HEAD`、`git diff --check` 通过。
- 早一轮全量 221/223：公开入口重开未召回，以及角色集成装配失败。前者的旧测试只等模型调用次数，不能证明指定任务已记下；已按上面的事件和重开证据改测，不另开连接读独占库。后者及随后收件测试各有一次 `configure` 断言失败，原断言未打印原因。已在两处保留错误诊断，未增加重试。诊断构建下公开服务、角色集成、收件测试并行各连续 12 次通过；另用临时程序 5 个进程各新建部署并打开、关闭 300 次未复现。**装配偶发失败根因未知**，上述复跑不证明已消除；Mira Maintainers 在并行测试再次失败时按错误消息及对应部署日志跟进。

**未验证与归属**：脚本模型、本机 HTTP、模拟器及受控渠道只用于隔离验证。`MIRA-20261208-001` 仍 Open；Mira Maintainers 与报告宿主取得原 vLLM/Qwen 部署后补跑同步、SSE 与思考开关两态，核对正文、预览、用量及终态。真实渠道查证、进程强杀、设备和跨平台运行待隔离环境与适配器可用后由 Mira Maintainers 补验。B04/B05 跨批履约与记忆策略、B06 Workflow 和外部工具审查、B07 全服务故障矩阵、B08 Mirage 接线均未在此放行。

## 3. M46-01 冻结：Chat Completions 思考字段归一化

### 3.1 行为

- 非流式 `message` 和流式 `delta` 均识别 `reasoning` 与 `reasoning_content`。
- 对同一对象，按 JSON 成员插入顺序选择第一个非空字符串；空值、`null` 和缺失值不锁定别名。
- SSE 在首个非空思考增量出现后锁定别名；后续镜像别名完全忽略，不能重复预览、预算或输出。
- 最终仍只生成一个非权威、不可回放为权威历史的 `ThinkingPart`；正文、工具调用、finish reason 和既有错误语义不变。
- 思考超过既有预算仍以 `ProtocolViolation` 失败闭合；`reasoning` 解析不会把 `finish_reason: length` 变成正文。

### 3.2 所有权、契约与依赖

- 状态所有者是 Chat Completions 方言解码器和 SSE 解析器；宿主不再根据供应商字段自行修正。
- 不增加公开类型、工具准入、模型换源或会话入口；复用现有 `ThinkingPart`、预算和预览路径。
- 只修改 `src/model` 与内部 SSE 头，不新增跨模块依赖，不修改 `tools/architecture-policy.json`。

### 3.3 时序、取消与生命周期

该切片是同步/流式响应归约的有界纯解析工作，不创建 Executor 任务、线程、定时器、句柄或新的
shutdown 路径。SSE 的取消、终端、预算和迟到结果继续由既有 Provider/Runtime 负责；别名锁定只在
当前响应实例内有效，不跨请求持久化。

### 3.4 最小验证集

- `tests/m3/m3_dialect_test.cpp`：同步 `reasoning`、双字段去重、空首字段后回退到别名。
- `tests/m3/m3_sse_test.cpp`：流式 `reasoning`、跨增量镜像去重、思考预览与终态归约。
- 命令：针对性构建并运行上述测试，运行 `check_docs.py`、`check_architecture.py`、格式和全量
  Debug CTest；真实 Qwen/vLLM 端点仍标记未执行，不能以 fixture 代替。

---

> **历史记录开始（§4–26）**：以 §1–2 的状态和 §27 的处置为准。

## 4. M46-02 冻结：内部 `TurnEngine` 的受限对话轮次

### 4.1 已验证闭环

- `TurnEngine::open` 只创建一个受管对话服务；测试不调用 Mirage、旧装配或第二对话入口。
- `receive` 接受一条稳定 `input_id` 后，模型请求携带原始外部消息；模型选择 `read_status` 后，受信工具执行一次并返回 `{"status":"ready"}`。
- 同一任务上下文的下一次模型请求携带规范化 `ToolResultPart`，模型随后生成 `status accepted`，渠道只收到一次已送达回复。
- 已确认终态的相同输入再次 `receive` 只返回 `duplicate`，不再次调用模型、不再次执行工具、不再次发送渠道副作用。
- 路由授权撤销后，新输入在入口核权阶段被拒绝，既不调用模型、不执行工具，也不发送渠道回复；关闭后不再接受新输入。

### 4.2 所有权与证据

- 模型上下文和工具反馈由 Mira 的 `ConversationLoop`/`TurnEngine` 组装；测试只观察 `ModelRequest` 中的原始文本、任务 ID 和 `ToolResultPart`，没有在宿主侧拼接第二份上下文。
- 工具准入由 `ManagedToolBinding::authorize` 统一判定，外部渠道准入由 `ConversationChannel::authorize` 在受理前判定；渠道回执由 `ConversationChannel::send` 返回并进入 `ManagedTurnReceipt`。
- 终态证据由 `ManagedTurnReceipt` 的 `Delivered`/`duplicate`/`needs_reconciliation` 组合和关闭后的 `InvalidState` 拒绝提供；测试不把“模型返回成功”当作对外送达证明。
- 测试使用共享 trace 记录模型请求，以证明两个模型轮次属于同一个 `task_id`，并以工具调用计数和渠道发送计数证明没有重复副作用。

### 4.3 范围与未执行项

- 该切片只证明 Core 内部受限闭环和 fixture provider 的结构化语义，不证明真实供应商端点、平台渠道或 Mirage 接入。
- `MIRA-20261208-001` 仍保持 `Open`：真实 Qwen/vLLM 的同步、SSE、思考开关、预览、用量和终态仍需原报告宿主复验。
- 未新增线程、定时器、恢复器、宿主上下文拼接或兼容入口；所有工作仍由既有 Kairo/TurnEngine 生命周期管理。

### 4.4 最小验证集

- `tests/m46/m46_restricted_conversation_test.cpp`：内部 `TurnEngine::open + receive`、模型上下文、受信工具反馈、渠道核权、送达回执、重复投递和关闭拒绝。
- 命令：

```text
cmake --build build/debug -j 8 --target mira_m46_restricted_conversation_test
ctest --test-dir build/debug -R '^mira_m46_restricted_conversation_test$' --output-on-failure
```

## 5. M46-03 冻结：已送达后的记忆结算与重开补缺

### 5.1 已验证闭环

- 对外回复送达后先追加 `mira.conversation.memory-pending.v1`，再等待现有 MemoryAgent 的 Record 工作；成功追加 `memory-written`，确定未写追加 `memory-not-written`，无法判断追加 `memory-uncertain`。
- `ManagedTurnReceipt::memory_write` 明确区分 `NotRequired`、`NotWritten`、`Written` 和 `Unknown`；记忆状态独立于渠道送达状态，未知状态不允许再次发送。
- 重开时读取同一 `TurnEngine` 对话日志。如果回复已经 `Delivered` 且记忆状态不是 `Written`，只调用 `InteractionCoordinator::continue_settled_memory` 补齐既有结算工作；该路径不调用渠道、不重新调用模型、不重新执行工具。
- 记忆修复成功后追加 `memory-written`，后续重复输入只返回终态回执；补记失败保留 `Delivered` 和记忆错误，等待后续可观察的修复，而不改变外部副作用。

### 5.2 实现边界与风险

- 记忆重开补缺复用既有 input ledger、settled memory 和 MemoryAgent 恢复接口，不新增宿主恢复器、线程、定时器或第二套调度器。
- 本切片用受限 fixture 模拟“送达与记忆回执之间进程停止”，证明恢复路径不重发；未宣称真实进程崩溃注入、断电持久性或真实生产渠道验证。
- 当前仍需在后续工作中补充真实记忆失败注入和不确定状态的端到端验证；生产 Qwen/vLLM 台账 `MIRA-20261208-001` 继续保持 `Open`。

### 5.3 最小验证集

- `tests/m46/m46_restricted_conversation_test.cpp`：首次受限轮次确认 `Written`；向已送达日志追加 pending 后重开，确认只补记、不重复渠道送达、模型请求数不变。
- 命令：

```text
cmake --build build/debug -j 8 --target mira_m46_restricted_conversation_test
ctest --test-dir build/debug -R '^mira_m46_restricted_conversation_test$' --output-on-failure
```

## 6. 决策记录

| 决策点 | 选择 | 被否备选 | 依据 |
| --- | --- | --- | --- |
| 状态所有者 | 方言同步解码器与 SSE 解析器 | 宿主识别字段或维护第二套思考状态 | DEC-305、能力收敛 §5 |
| 命令路径 | 复用现有解码/归约路径 | 新增供应商专用适配器或宿主分支 | 唯一入口与 Core 解耦 |
| 派生视图 | 从首个非空别名即时派生一个 ThinkingPart 和预览 | 双字段各自产生输出 | `JsonValue::Object` 保留成员顺序、共享预算 |
| 时序/幂等 | 首次非空别名锁定，镜像字段忽略；请求间不共享 | 按固定字段名优先或每块换源 | MIRA-20261208-001 期望语义 |
| Executor 路由 | 无异步路径；复用调用方已有 Executor 生命周期 | 新线程、定时器或第二调度器 | 根 AGENTS.md |
| 依赖登记 | 无新增跨模块依赖 | 刷新架构基线 | architecture policy |

## 7. 实施记录

- 2026-12-21：M45 完成 B02，Debug 全量 CTest 233/233 通过；推送提交 `74850a8` 到
  `origin/refactor/architecture-convergence`。
- 2026-12-21：启动并完成 M46-01：同步与 SSE 方言层接受 `reasoning`/`reasoning_content`，按首个非空别名锁定并去重；新增 M3 方言和 SSE 测试，更新 API 与能力文档。真实部署复验未执行。
- 2026-12-21：M46-01 定向验证通过：`cmake --build build/debug -j 8 --target mira_m3_dialect_test mira_m3_sse_test`、
  `ctest --test-dir build/debug -R '^(mira_m3_dialect_test|mira_m3_sse_test)$' --output-on-failure`。

- 2026-12-21：完成 M46-02：新增 `mira_m46_restricted_conversation_test`，在内部 `TurnEngine::open + receive` 路径中验证模型上下文、工具反馈、路由核权、渠道送达、去重终态和关闭拒绝；未接入 Mirage。
- 2026-12-21：M46-02 定向验证通过：`cmake --build build/debug -j 8 --target mira_m46_restricted_conversation_test`、`ctest --test-dir build/debug -R '^mira_m46_restricted_conversation_test$' --output-on-failure`（1/1）。

- 2026-12-21：完成 M46-03：增加送达后记忆 pending/written/not-written/uncertain 状态及重开补记；验证补记不重复渠道、模型或工具副作用。
- 2026-12-21：M46-03 定向验证通过：`cmake --build build/debug -j 8 --target mira_m46_restricted_conversation_test`、`ctest --test-dir build/debug -R '^mira_m46_restricted_conversation_test$' --output-on-failure`（1/1）。

- 2026-12-21：核对生产链接与测试接线，新增 M46-04。当时公开 `open` 仍拒绝启动，后续接入证据见 §8。

## 8. M46-04 第一切片冻结：公开受理和核对

依据[收件 §2–3](../design/host-intake.md)、[生命周期 §2–4](../design/runtime-lifecycle.md)和
[DEC-302](../decisions/DEC-302-runtime-convergence.md)。限定私有新目录与测试路由；本切片不交接效果，
不启动推理或任务，进度查询明确报 `UnsupportedCapability`。M46-04 和 B03 不因收件通过而退出。

| 决策点 | 选择 | 被否备选 | 依据 |
| --- | --- | --- | --- |
| 状态所有者 | state_store 单事务持有原件、受理号及顺序 | 分写原件和预约、再投旧账本 | DEC-302 |
| 命令路径 | 唯一公开 open、receive、inspect、close；沿用开发契约 | 包装同步整轮 | DEC-301 |
| 派生视图 | 查证读原件并校验绑定；无授权不揭示存在性 | 独立索引裁决受理 | 收件 §2 |
| 时序/幂等 | 身份先查重再判容量；提交后才受理，入队后停等按原件核对 | 过期回收未结、超时宣告未写 | 收件 §3 |
| Executor 路由 | 借用外部 Kairo 的 StoreChannel，关闭封口后排空，超时继续同一次关闭 | 自建 worker、关全池 | 生命周期 §2–4 |
| 依赖登记 | memory_host → state_store → SQLite/Kairo，沿用现有 policy | Core 引入平台或 SQL | 架构治理 |

门禁：`tests/m46/m46_public_intake_test.cpp` 只链接生产库，验证幂等、隔离、背压、异常、停等、
未决、关闭及重开；安装消费者验证无效启动及有效收件；终端按原 ID 跨进程复验；另跑全量 Debug、文档和架构检查。

### 第一切片验证（2026-12-21，Linux Debug，基准 `72c85a6`）

- 公开服务测试（`0cb17c0:tests/m46/m46_public_intake_test.cpp`）：并发同件只产生一个受理号；同号改文、改址、改引用拒绝，跨渠道不合并。满载仍可查重，降限重开不删原件。96 KiB 预算下大件未获受理，重开查无原件后提高预算才受理。
- 授权拒绝与异常、写入排队后停等再查、授权期间并发关闭及回调内关闭、重复关闭、目录独占、错误部署、执行器停止后拒绝启动通过。未开放接管、工作查询或外部效果；不把拒绝接管算作接管成功。
- 终端进程（`0cb17c0:tests/contract/host_entry_test.py`）：收到回执后强杀，重开同号返回同一受理号，改文拒绝；篡改原件后启动失败。安装消费者（`0cb17c0:tests/consumer/main.cpp`）从公开头验证收件、查证和关闭，不调用模型。
- `cmake --build build/debug -j 8`、`ctest --test-dir build/debug -j 4 --output-on-failure`：232/232 通过。`python3 tools/check_docs.py .`、`python3 tools/check_architecture.py .`、`git diff --check` 通过，未刷新基线。

**未验与后续**：没有输入分类和工作推进，受理名额不会自动释放。Mira Maintainers 须从同一条未结原件接续工作，
补齐原操作查证、模型核算、五项基础工具、交付及必记，再从公开服务复验 B03。真实 Qwen/vLLM 与 Mirage
联验须待受限渠道、端点和宿主接线就绪；Android 非本批宿主，待 Mirage 成熟后再适配验证。以上均未执行。

## 9. M46-04 第二切片冻结：原件驱动的受限文本推理

按[收件 §2–4](../design/host-intake.md)、[能力收敛 §5](../design/capability-convergence.md)和
[生命周期 §2–4](../design/runtime-lifecycle.md)，只推进非交付的文本工作。公开契约新增 `HostAccess::Infer`
以明确哪些路由的正文可交给配置的模型；沿用 `progress`、`WorkView` 和 `CloseReport`，不增加入口。
私有库换版，用空目录验证，不迁移。非目标：业务任务分类、更正裁决、工具、发送、补记、核算结清和释放受理名额。

| 决策点 | 选择 | 被否备选 | 依据 |
| --- | --- | --- | --- |
| 状态所有者 | 工作号和阶段随原件持久化；仅有一名消费者 | 第二份可独立确认的队列 | DEC-302 |
| 命令路径 | 提交和启动唤醒，取原件，复用 ConversationLoop 和 ModelGateway；推理前复核路由 | 宿主轮询驱动、旧整轮装配 | DEC-301/305 |
| 派生视图 | 受理号、精确路由及 Inspect 核对工作阶段；不显示候选正文 | 暴露未交付结果 | 收件 §2 |
| 时序/幂等 | 单次实际推理前先记操作；未交接可重开接续，未决只核对，迟到不采信 | 超时或重投触发重发 | DEC-305 |
| Executor 路由 | 借用 Kairo 独立阻塞 worker；封口、协作取消、回收，再排空写者 | 有限池等待自身、持库锁调模型 | DEC-302 |
| 依赖登记 | memory_host 复用 core、state_store 与 Kairo，私有存储不引用宿主契约 | 新增依赖边或刷新基线 | 架构治理 |

门禁：`tests/m46/m46_public_intake_test.cpp`、`tests/m46/m46_public_work_test.cpp`、安装消费者和终端，
覆盖阻塞时收件、核权隔离、未发接续、失败/未决不重发、关闭、无接管和无交付；全量 Debug、文档与架构检查。

### 第二切片验证（2026-12-21，Linux Debug，基准 `7dbd1e9`）

- 公开工作测试（`0cb17c0:tests/m46/m46_public_work_test.cpp`）只接生产服务和受控 Provider。Kairo 有限池仅一槽：调用者放弃回执后仍从原件推理；模型阻塞时第二件仍能受理。重投不增加调用；仅思考、截断、超期、关闭后迟到均不形成草稿。交接前撤权、重开撤路由、工厂异常均未把正文交给模型；未交接原件可在条件恢复后重开接续。回调内关闭先返回 `Draining`，外部所有者完成回收。接管仍明确拒绝，未验证实际资源接管。
- 中断探针（`0cb17c0:tests/m46/work_crash_test.py`）在 Provider 接手后、响应写回前退出进程。重开显示 `Recovering`，关闭报告保留同一操作号；下一件独立生成草稿并写入用量。旧库版本拒绝且不改写，篡改在途阶段及操作号也拒绝启动。
- 收件与权限（`0cb17c0:tests/m46/m46_public_intake_test.cpp`）、安装消费者（`0cb17c0:tests/consumer/main.cpp`）验证 `progress` 的工作身份、权限和路由隔离；终端进程（`0cb17c0:tests/contract/host_entry_test.py`）仍不授予 `Infer`。无工具或渠道交付。
- `cmake --build build/debug -j8`、`ctest --test-dir build/debug -j4 --output-on-failure`：234/234 通过。`ctest --test-dir build/debug -R 'm46_(public|work_crash)' --repeat until-fail:10 --output-on-failure -j3`：三项各连续通过 10 次。`python3 tools/check_docs.py .`、`python3 tools/check_architecture.py .`、`git diff --check` 通过，未刷新基线。

**未验与后续**：M46-04 与 B03 仍在进行。用量留存不等于成本已结清；Mira Maintainers 下一步从同一原件补齐模型逐笔核算、未决操作核对，再验证更正与当前授权约束下的工具和答复交接、必记恢复与受理名额释放。真实 Qwen/vLLM（`MIRA-20261208-001` 仍为 Open）、生产渠道与 Mirage 联验须待受限端点、渠道及宿主接线就绪后由 Mira Maintainers 与原报告宿主补跑。Android 非本批宿主，待 Mirage 成熟后另行适配验证。

## 10. M46-04 第三切片冻结：指定来源与逐次核算

依据 [DEC-305](../decisions/DEC-305-capability-convergence.md) 和[能力收敛 §4.3、§5](../design/capability-convergence.md)。
收紧网关和公开工作路径；不开放商业报价配置、供应商远端查单、其他来源发现或宿主调度接口。无报价不代表免费，
设置费用上限但无法估价则在派发前拒绝。公开服务仍只允许一次交接，不开放交付。

| 决策点 | 选择 | 被否备选 | 依据 |
| --- | --- | --- | --- |
| 状态所有者 | BudgetLedger 按实际请求号持有本次增量；Task 已花加未结，Request 仅限本笔 | 按累计余额释放、宿主重算 | DEC-305 |
| 命令路径 | 按请求指定的 profile 核能力、上下文和价；仅监督器允许确定未发的有限同源重试 | 按候选顺序重发、已写后按 Retry-After 重发 | 能力收敛 §4 |
| 派生视图 | 原件同一 usage 字段保存尝试身份、预留及结果；私有库换版拒旧，进度不含正文和账单 | 新增会话或第二份账本 | DEC-302/305 |
| 时序及契约 | TransportTrace 明示本次确定未写，缺证/矛盾/异常不释放；迟到核账不采信，重开不重发未决 | 空 trace 推定未发、超时当取消成功 | DEC-305 |
| Executor 路由 | 沿用串行工作、Kairo 阻塞 I/O 和单写者，关停顺序同 §9；撤无依据的延时重试 | 新调度器及后台查单 | DEC-302 |
| 依赖 | core、net adapter、memory_host、state_store 沿已有方向，无新增边 | 存储层解释模型协议 | 架构治理 |

门禁：`tests/m3/m3_supervisor_budget_test.cpp`、`m3_gateway_test.cpp`、`m3_gateway_settlement_test.cpp` 核对
两笔隔离、累计额度、异价来源、拒绝、写前和写后失败；`tests/m46/m46_public_work_test.cpp`、`work_crash_test.py`
核对原件、撤权、未发和在途重开。全量 Linux Debug、文档、架构与差异检查。

### 第三切片验证（2026-12-21，Linux Debug，基准 `389d02e`）

- [账本反例](../../tests/m3/m3_supervisor_budget_test.cpp)：先在原实现追加用例，第一笔缺少用量，第二笔确定未发并释放，`ledger.reserved(task2).requests == 1` 失败（实际为 0）。改为按实际请求号消费本笔增量后通过；另核对重复释放、超额、计数饱和，以及请求限额与任务累计限额的区别。
- [异价与撤权](../../tests/m3/m3_gateway_settlement_test.cpp)：离线两来源分别估价 11、83 微美元，指定后者、上限 20 时两者调用均为 0；限价而无报价也不派发。上限 22 时第一笔用量缺失，第二笔确定未写且撤权，两次调用后仍预留输入 3、输出 4、请求 1、费用 11。恢复授权但限额降至 21 后没有第三次调用。[网关](../../tests/m3/m3_gateway_test.cpp)只允许有本次未写证据的有限同源重试，不因写后失败自动换源或重发。
- 首轮全量 6 项失败。恢复工具超限的数量与上限诊断、为 Workflow 恢复关联逻辑请求号和实际尝试号；按新契约修正断流、选源、工具重试、连续轮次和上下文准入用例。`ctest --test-dir build/debug -j4 -R 'm3_(gateway|supervisor_budget|tool_selection|conversation_loop|agent_loop|conversation_input_supply|conversation_system_prompt)|m46_(public|work_crash)' --output-on-failure`：11/11 通过。
- 公开服务（`0cb17c0:tests/m46/m46_public_work_test.cpp`）：交接前撤权不调用模型；交接后仅匹配的明确未写记录判为 `unsent`，空记录、其他请求的记录或写入证据矛盾均保留 `pending`。重开重投不新增调用，新件独立推进，两件合计调用两次，无交付。进程中断探针（`0cb17c0:tests/m46/work_crash_test.py`）核对原操作号、实际请求号、来源摘要和预留；新件为 `responded`，输出用量 5，费用未知仍为 `null`。拒绝旧库 2.0 且不改写；交换核算记录、篡改阶段和操作号均拒启。
- `cmake --build build/debug -j9`、`ctest --test-dir build/debug -j4 --output-on-failure`：234/234 通过。`ctest --test-dir build/debug -R 'm46_(public|work_crash)' --repeat until-fail:10 --output-on-failure -j3`：三项各连续通过 10 次。`python3 tools/check_docs.py .`、`python3 tools/check_architecture.py .`、`git diff --check` 通过，未刷新基线。

**未验与后续**：M46-04 与 B03 仍在进行。原件记录不能替代供应商查单，`responded` 也不保证费用已结清。Mira Maintainers 后续需补未决操作查证、更正与当前授权约束、五项基础工具、交付防重、必记恢复和收件名额释放。尚无受限端点、供应商账单和宿主接线，真实 Qwen/vLLM（`MIRA-20261208-001` 仍 Open）、真实报价账单、渠道及 Mirage 联验待条件就绪后由 Mira Maintainers 与原报告宿主补跑。Android 非本批宿主，待 Mirage 成熟后另验。

## 11. M46-04 第四切片冻结：未决模型操作只读查证

依据 [DEC-302](../decisions/DEC-302-runtime-convergence.md)、[DEC-305](../decisions/DEC-305-capability-convergence.md) 和[效果查证 §3](../design/capability-effects.md)。只核对尚无终局证据的实际模型尝试，不准入新推理、答复、工具或收费查询。不是对供应商接口可用性的承诺。

| 决策点 | 选择 | 被否备选 | 依据 |
| --- | --- | --- | --- |
| 所有权 | 原件内既有预留和尝试身份不变，单写者按旧阶段、操作号和记录条件结算 | 新账本、按队尾消除未决 | DEC-302/305 |
| 命令路径 | 重开扫描每笔至多查一次；独立 `ReconcileModel` 许可，同一 Provider 配置只读核对 | 宿主驱动、用渠道查模型、重新推理探测 | 效果 §3 |
| 视图 | 未查清仍为 `Recovering`；确定未发或有终局响应仅补证，工作无可用答复为 `Failed` | 将迟到结果恢复为草稿、把响应当费用结清 | DEC-305 |
| 时序与幂等 | 无匹配来源、操作或尝试，权限不足、矛盾、超时、异常、查无记录均保持未决；已结清不再查 | 用查无记录证明未发、重投触发查询 | 效果 §3 |
| Executor | 沿用原 Kairo 工作读取者、协作取消和期限；存储不等 Provider | 新轮询器或后台调度器 | DEC-302 |
| 依赖与契约 | `IModelProvider` 增加默认未知的只读核对，适配器重编；不增加模块依赖、收件格式或宿主入口 | 通用 HTTP 猜测供应商协议、存储解释模型结果 | DEC-305 |

门禁：公开工作与进程中断测试核对缺证、错配、授权变化、部分结算、关停及再开，断言实际查证、推理与渠道调用次数；全量 Linux Debug、架构、文档和差异检查。

### 第四切片验证（2026-12-21，Linux Debug，基准 `720efdc`）

- 公开工作测试（`0cb17c0:tests/m46/m46_public_work_test.cpp`）：9 次推理产生 9 笔未决。首次重开只授权查证、不授权推理，查 9 笔，只有首尾两笔分别证实未发、已响应但缺用量。请求号、操作号或配置摘要错配、未发却带零用量、异常、未知和推理用量超过输出总量的 7 笔保留原操作号。再次重开仅查这 7 笔，累计查证 16 次、推理仍为 9 次、渠道调用 0 次。
- 同一测试覆盖工厂前拒权、查询前撤权、同 ID 配置改变和超期返回，均不消除未决。查证阻塞时仍可收件、核对重投和查看进度；关闭先返回 `Draining`，协作取消后不采纳迟到凭据。
- 进程中断测试（`0cb17c0:tests/m46/work_crash_test.py`）：Provider 接手后进程以 42 退出。首次重开缺证保持 `pending`，另一件独立生成草稿。取得证据后重开用原操作号与请求号查 1 次，补输入 3、输出 7，实际模型仅存摘要，保留原预留和未知金额；原工作为 `Failed`、无草稿，另一件不变。再开查证 0 次；补证与再开均未推理或调用渠道。旧库、交换核算记录及篡改阶段和操作号仍拒启。
- 首编测试索引触发 `-Werror=sign-conversion`，改为 `std::size_t` 后构建通过。`ctest --test-dir build/debug -R 'm46_(public_work|work_crash)' --output-on-failure -j2`：2/2 通过。首轮全量仅 `mira_docs_test` 失败，文档检查误将示例 Lambda 捕获和参数识别为链接；已调整示例间距，未改检查器。
- `cmake --build build/debug -j9` 通过。修正示例后重跑 `ctest --test-dir build/debug -j4 --output-on-failure`：234/234 通过。`ctest --test-dir build/debug -R 'm46_(public|work_crash)' --repeat until-fail:10 --output-on-failure -j3`：三项各连续通过 10 次。`python3 tools/check_docs.py .`、`python3 tools/check_architecture.py .`、`git diff --check` 通过，未刷新架构基线。

**未验与后续**：M46-04 与 B03 仍在进行。内置 Chat Provider 没有供应商查单实现，查证不代表费用结清。缺少受限端点、供应商查证接口与报价账单、生产渠道和宿主接线；真实 Qwen/vLLM（`MIRA-20261208-001` 仍 Open）、供应商查证与账单、渠道及 Mirage 联验均未执行，待条件就绪后由 Mira Maintainers 与原报告宿主补跑。Android 非本批宿主，待 Mirage 成熟后另行适配验证。下一步核对更正、当前授权与动作交接的先后关系，再接五项基础工具（`exec/read/write/edit/grep`）、渠道交付防重、必记恢复和收件名额释放。

## 12. M46-04 第五切片冻结：未分类新件与模型交接排序

依据 [DEC-296](../decisions/DEC-296-host-intake.md)、[DEC-305](../decisions/DEC-305-capability-convergence.md)、[收件 §4](../design/host-intake.md)与[效果 §3](../design/capability-effects.md)。只推进单次私有文本推理；不分类、不按关键词撤约，不开放工具和渠道。

| 决策点 | 选择 | 被否备选 | 依据 |
| --- | --- | --- | --- |
| 状态所有者 | 写者按原件顺序和认证来源、渠道索引找更新输入，格式 4.0 拒旧 | 另存一份暂缓清单、让宿主传任务号 | DEC-296/302 |
| 命令路径 | 受信模型适配器在接手时取确定请求，复核当前路由许可、期限与一次资格 | 预检后直接传正文，或持锁调用模型 | DEC-305 |
| 派生视图 | 在 `progress` 区分更新输入暂缓和工作阶段，不返回新件或草稿正文 | 把所有暂停都当作撤销 | 收件 §4 |
| 时序与幂等 | 新件先占用则旧件暂缓，确定未写释放，已接手仅核原操作；核对不受暂缓阻挡 | 引用赋权、重开清除限制 | 效果 §3 |
| Executor 与依赖 | 沿用单个 Kairo 工作读取者、SQLite 单写者；适配器重编 | 新线程、轮询器或新增依赖 | DEC-302 |

门禁：先复现核权中收件，再用公开服务核对两种次序、重投、冲突、不同身份、拒收、撤权、关闭及重开；进程中断探针核对顺序与范围绑定；全量 Linux Debug、文档、架构与差异检查。

### 第五切片验证（2026-12-21，Linux Debug，基准 `7310825`）

环境：Linux x86_64、GCC 13.3、CMake 3.28.3、Kairo 0.7.4、SQLite 3.53.4；`build/debug` 开启测试、示例、OpenSSL 和 mbedTLS，关闭 PNG 和 sanitizer。公开工作测试使用单普通线程的 Kairo、模拟环境、自定义 Provider 及内置 Chat Completions 适配器配模拟 HTTP 传输。

- **先复现**：仅加入公开工作测试（`0cb17c0:tests/m46/m46_public_work_test.cpp`）的 `correction_during_check`，让第二次 `Infer` 核权等待同来源更正受理，再放行。运行 `ctest --test-dir build/debug -R m46_public_work --output-on-failure`，旧实现未满足 `f.model->calls == 1`。修正交接后，自定义 Provider 仅推理新件；内置适配器只发出一份模拟 HTTP 请求，含新正文、不含旧正文。
- **新件在先**：分别在工厂和取件前阻塞，连续再受理两件（含无引用、换目的地）。前两件均 `Paused` 且 `held_by_newer_input=true`，仅末件推理。重投和重开不恢复被暂缓的资格。不同来源或渠道引用旧件、同号重投、冲突与收件名额用尽不阻止原件；三件独立工作各推理一次。
- **接手在先**：`busy` 验证新件在旧件推理期间仍可受理，旧件先为 `Reasoning` 后为 `Verifying`，暂缓标志在两个阶段和重开后都可见。原操作不重跑，渠道零调用。修正后首轮 `restart` 因同范围后件暂缓旧件而未进入预期的 `Recovering`；已让该独立恢复场景改用另一渠道，保留原操作的中断查证断言。
- **接手失败**：默认拒收、取件前撤权、核权中配置变化、异常、过期、关闭均未推理且关闭无未决，重开允许后只推理一次、无需查单。二次取件得不到请求，未取件返回的假答复不采纳。进程中断测试（`0cb17c0:tests/m46/work_crash_test.py`）继续按原号查证，不受后来输入阻挡；旧格式 `3.0`、分别篡改范围或顺序均拒启。
- `cmake --build build/debug -j9` 通过；`ctest --test-dir build/debug -R 'm46_(public|work_crash)' --repeat until-fail:10 --output-on-failure -j3` 三项各连续通过 10 次。
- `ctest --test-dir build/debug -j4 --output-on-failure`：234/234 通过，71.80 秒。`python3 tools/check_docs.py .`、`python3 tools/check_architecture.py .`、本次 C++ 文件的 `clang-format --dry-run --Werror`、`git diff --check` 通过，未刷新架构基线。

**限制与后续**：M46-04 与 B03 仍在进行。没有业务分类和跨渠道关联，无法自动解除同范围无关消息的暂缓；不保证外部权限变更与取件原子同步。尚未在写入失败与取件精确重叠的窗口注入 SQLite 故障，不能把名额拒收等同于该场景；由 Mira Maintainers 在具备可控故障注入条件后补验。缺少受限端点、供应商查证接口与报价账单、生产渠道和宿主接线，真实 Qwen/vLLM（`MIRA-20261208-001` 仍 Open）、查单与账单、渠道及 Mirage 联验待条件就绪后由 Mira Maintainers 与原报告宿主补跑。Android 非本批宿主，待 Mirage 成熟后另验。下一步按计划核对五项基础工具 `exec/read/write/edit/grep`，后续仍需渠道交付防重、必记恢复和收件名额释放。

## 13. M46-04 第六切片冻结：基础工具名称与提案身份

依据 [DEC-305](../decisions/DEC-305-capability-convergence.md)、[T-01/T-02](../design/product-requirements.md)和[能力收敛 §5–6](../design/capability-convergence.md)。先消除外部占名、静默忽略配置和同号跨工具误折叠，不改变单次模型工作或启用副作用。

| 决策点 | 选择 | 被否备选 |
| --- | --- | --- |
| 状态与命令 | 一次装配内核对全量别名，`open` 先拒冲突，再明确拒绝尚不支持的非空配置 | 只检查首屏、静默丢弃、另存别名目录 |
| 派生视图 | 统一碰撞规则，保留原名与签名，五项名不属供应商托管工具 | 自动改名、注册不可执行占位工具 |
| 时序与幂等 | 在打开库与恢复前拒绝；同一响应中只有同号同工具同参可折叠 | 先执行一部分、仅按参数去重 |
| Executor 与依赖 | 同步配置与提案校验，无新任务、依赖或库格式 | 新增派发通道或独立状态所有者 |

门禁：先复现公开配置和提案问题，核对原生/MCP 跨页与合并、离线摘要、内建注册和请求身份、网关整批拒绝，再跑 Linux Debug 全量及文档、架构、格式和差异检查。

### 第六切片验证（2026-12-21，Linux Debug，基准 `b7ac641`）

环境：Linux x86_64、GCC 13.3、CMake 3.28.3、Kairo 0.7.4、SQLite 3.53.4；`build/debug` 开启测试、示例、OpenSSL 和 mbedTLS，关闭 PNG 和 sanitizer。使用临时私有目录、可控 Provider、模拟环境及测试 MCP 服务。

- **先复现**：在原实现加入回归用例，`ctest --test-dir build/debug -R 'm46_public_intake|m3_tool(_loop|_executor)?_test|mcp_(catalog|digest)_test' -j3 --output-on-failure` 为 0/6。`open` 和目录未拒绝 `exec`，离线工具照常输出摘要，注册表允许 `double.number` 和 `double_number` 并存，同号同参换工具未报协议错误且已有处理器被调用。
- **公开服务**：收件测试（`0cb17c0:tests/m46/m46_public_intake_test.cpp`）核对五项名、控制与托管别名、批内重复和普通非空清单，分别拒绝且目录保持为空。工作测试（`0cb17c0:tests/m46/m46_public_work_test.cpp`）核对已有待恢复输入时，冲突部署不增加工厂调用；正文夹带未曝光的 `exec` 时工作为 `Failed`，重开不重发，渠道零调用。
- **目录及离线工具**：[原生与 MCP](../../tests/m40/mcp_catalog_test.cpp)核对第 65 个成员、跨来源及合并时的冲突，拒绝期间 MCP 调用为零。[离线摘要](../../tests/m40/mcp_digest_test.py)核对保留名、分隔符与数字首字符碰撞时不输出，既有合法样本摘要不变。[发现测试](../../tests/m40/loop_discovery_test.cpp)在三个槽位、四个工具时拒绝 `load.tools`，未发模型请求。
- **内部注册与派发**：[注册表](../../tests/m3/m3_tool_executor_test.cpp)和[请求与提案](../../tests/m3/m3_tool_test.cpp)核对别名、ID 和同号冲突；不同号同参保留两个提案。[内部 AgentLoop](../../tests/m3/m3_tool_loop_test.cpp)经网关验证同号同工具同参执行一次，同号跨工具整批零执行。不是公开服务已能执行工具的证据。
- `cmake --build build/debug -j9` 通过；`ctest --test-dir build/debug -R 'm46_(public|work_crash)|m3_tool(_loop|_executor)?_test|mcp_(catalog|digest)_test|^mira_(tool_catalog|loop_discovery)_test$' -j3 --repeat until-fail:10 --output-on-failure` 十项各连续通过 10 次。全量 `ctest --test-dir build/debug -j4 --output-on-failure`：234/234 通过，67.28 秒。`python3 tools/check_docs.py .`、`python3 tools/check_architecture.py .`、变更 C++ 文件的 `clang-format --dry-run --Werror` 和 `git diff --check` 通过，未刷新基线。

**限制与后续**：M46-04/B03 仍在进行。名称检查不证明实际工具效果或平台可用，也不承担供应商名称文法校验。下一步按[效果 §4](../design/capability-effects.md)核对工作权限、资源身份、版本与实际观察范围，验证局部编辑不能获得整写资格。五项工具的真实操作、条件提交、外部工具副作用审查与结果回流尚未接线；由 Mira Maintainers 在受限平台操作与审核路径就绪后补验。真实 Qwen/vLLM（`MIRA-20261208-001` 仍 Open）、供应商查单与账单、渠道交付及 Mirage 联验待端点、凭据和宿主接线就绪后由 Mira Maintainers 与原报告宿主补跑。Android 非本批宿主。

## 14. M46-04 第七切片冻结：五项基础工具与自由选路

依据 [DEC-309](../decisions/DEC-309-basic-tool-choice.md)、[T-02](../design/product-requirements.md) 和[能力与效果 §4](../design/capability-effects.md)。本切片在内部对话循环验证，公开服务的单次模型交接、持久格式与宿主配置边界不变。

| 决策点 | 选择 | 被否备选 |
| --- | --- | --- |
| 装配与选路 | 按工作装配已有注册表，命令与文件能力独立，适配器有命令能力即提供 | 默认关闭；把专用调用设为命令前置步骤 |
| 状态与反馈 | 仅按本工作实际交给模型的原生读取结果合并同对象同版字节范围；命令输出、搜索命中不扩大观察 | 把内部快照或同批尚未回传的读取算作观察 |
| 平台交接 | 有界文本快照、原子条件提交、带目录与有界输出的命令。适配器核实真实资源，冲突不重试 | Core 自启进程、解析命令推断文件变化、先检查再无条件覆盖 |
| 生命周期 | 复用现有同步处理器和取消上下文，不新增 worker、数据库或公开入口 | 单设宿主工具循环和会话状态 |

门禁：验证仅命令/混合装配、直接替代、模型反馈、专用分段观察、局部编辑、目标变化、新建冲突、取消和异常。跑 Linux Debug 定向和全量、文档、架构、格式及差异检查；真实平台与持久交接另验。

### 第七切片验证（2026-12-21，Linux Debug，基准 `acc4c9a`）

环境：Linux x86_64、GCC 13.3、CMake 3.28.3、Kairo 0.7.4、SQLite 3.53.4；`build/debug` 开启测试、示例、OpenSSL 和 mbedTLS，关闭 PNG 和 sanitizer。脚本 Provider 与内存适配器，不启动真实进程。

- **装配与选路**：[基础工具测试](../../tests/m46/m46_basic_tools_test.cpp)经内部 `ConversationLoop`、网关和[注册表](../../src/model/tool_executor.cpp)验证无能力、仅命令、只读、全量和混合装配。五项与获准的 `read_status` 共用同一个目录，`exec` 可先于任何读取改动未读文件。不同调用传入不同操作号，核对目录拒绝、异常、非零退出码、UTF-8 截断和 `AssistantSpeech` 参数脱敏。命令与专用工具不互为前置。
- **观察与提交**：[基础工具](../../src/tool/basic_tools.cpp)核对搜索分页、同批读写、分段缺口、完整合并、摘要替换、相同片段不同版本、局部编辑与全量替换、命令改版、目标换绑、提交时并发改写与新建冲突。工作或代次不符、超期、快照后取消均未提交。受控结果不能证明真实平台的资源撤销或文件提交原子性。
- **回归与纠正**：首次全量 234/235，[控制别名用例](../../tests/m40/loop_discovery_test.cpp)未通过。纯内建注册表没有外部可见性回调，[发现器](../../src/model/tool_discovery.cpp)因此未启用，四项工具直接触发三槽配置的数量限制，未报 `load.tools` 与控制名冲突。改为基础工具也可参与发现，独立检测控制名冲突。原断言不变；新增三槽配置下发现五项、加载并实际调用一次模拟 `exec` 的验证。普通自定义注册表的超限行为与显式选择器仍由[选择测试](../../tests/m3/m3_tool_selection_test.cpp)覆盖。
- **复验**：`cmake --build build/debug -j9` 通过；`ctest --test-dir build/debug -R 'm46_basic_tools|mira_loop_discovery_test|mira_m3_tool(_loop|_executor|_selection)?_test|mira_tool_catalog_test' -j3 --repeat until-fail:10 --output-on-failure` 七项各连续通过 10 次。`ctest --test-dir build/debug -j4 --output-on-failure` 全量 235/235 通过，69.66 秒。`python3 tools/check_docs.py .`、`python3 tools/check_architecture.py .`、`python3 tools/check_platform_boundary.py .`、变更 C++ 文件的 `clang-format --dry-run --Werror` 和 `git diff --cached --check` 通过，未刷新架构基线。

**限制与后续**：M46-04/B03 仍在进行。公开工作（`0cb17c0:src/host/host_work.cpp`）仍只交接一次模型请求，不执行工具。下一步在同一服务内为工具准备、交接、结果回传和后续模型尝试保留逐次依据与核算，验证中断重开不重复执行；仍需业务分类、渠道交付防重和必记恢复。没有真实平台适配、持久工具交接或对照负载，真实命令与文件操作、资源撤销、外部审核及上下文与推理消耗待 Mira Maintainers 在受限平台与对应路径就绪后补验。真实 Qwen/vLLM（`MIRA-20261208-001` 仍 Open）、供应商查单与账单、渠道和 Mirage 联验待端点、凭据和宿主接线就绪后由 Mira Maintainers 与原报告宿主补跑。Android 非本批宿主。

## 15. M46-04 第八切片：公开命令交接与反馈（2026-12-21）

**实施前冻结**：[DEC-310](../decisions/DEC-310-command-handoff.md)。在现有工作 worker、同一 ConversationLoop 和收件库内，验证一笔模型请求、一次平台 `exec`、一笔带工具反馈的模型请求。每次交接前持久准备，封存前笔，重开不重新执行。覆盖无适配能力、拒收、撤权、更正、取消、未决、进程中断和分笔用量。暂不接文件、外部声明、真实进程、社会效果和业务分类；不据此结束 B03。

### 2026-12-21 实施与验收

环境：Linux x86_64、GCC 13.3、CMake 3.28.3、Kairo 0.7.4、SQLite 3.53.4；`build/debug` 开启测试、示例、OpenSSL 和 mbedTLS，关闭 PNG 和 sanitizer。使用临时私有目录、可控 Provider 和模拟平台，不执行真实 shell。

- **入口与选路**：公开服务（`0cb17c0:include/mira/managed_conversation.hpp`）仍用 `open + receive`。工作循环（`0cb17c0:src/host/host_work.cpp`）在具备平台能力、路由许可和模型函数工具槽位时直接提供 `exec`，不要求先读或启用额外开关。无适配器、模型仅支持文本或路由不允许时仍可生成文本草稿。当前每件至多一次命令和一次同源反馈推理，未向渠道发送草稿。
- **交接与结算**：收件库（`0cb17c0:src/storage/sqlite_intake.cpp`）在同一提交中封存前笔并准备下一笔。两笔模型请求独立预留和记录用量；命令记录参数与目录组合摘要、输出摘要、退出码和截断位。公开工作测试（`0cb17c0:tests/m46/m46_public_work_test.cpp`）核对操作号、非零退出反馈、重复提案、拒收、撤权、错误回执、异常、超长或非法 UTF-8 输出，以及更正和关闭在平台取件前后的差异。取件后不能证明退出时不推断成功或失败。
- **中断与重开**：进程测试（`0cb17c0:tests/m46/work_crash_test.py`）分别在平台取走命令、模型取走反馈后 `_Exit`。前者用同一输入连续两次独立重开，原命令仍以同号未决，不重发、不查模型；后者只核对第二笔模型操作，前笔证据逐字节不变。清空 `prior` 或把库版本标为 4.0 均拒绝打开。收件库 5.0 要求新私有目录，不提供旧库迁移。
- **复验**：`cmake --build build/debug -j9` 通过。`ctest --test-dir build/debug -R 'm46_(public|work_crash|basic_tools)' -j3 --output-on-failure --repeat until-fail:10` 四项各连续通过 10 次，进程脚本改为显式传目录后单独再通过 10 次。全量复验曾为 234/235，文档检查将 C++ 示例中的 lambda 捕获与形参误读为链接；调整示例空格后 `ctest --test-dir build/debug -j4 --output-on-failure` 235/235 通过，70.43 秒。`python3 tools/check_docs.py .`、`python3 tools/check_architecture.py .`、`python3 tools/check_platform_boundary.py .`、变更 C++ 文件的 `clang-format --dry-run --Werror` 和 `git diff --cached --check` 通过，未刷新架构基线。

**限制与后续**：M46-04/B03 仍在进行。下一步将 `read/grep/edit/write` 的有界观察、模型反馈和条件提交接入同一持久交接路径，不将其作为 `exec` 的前置条件。尚无命令查单，准备后到结算前中断可能长期未决；同件不重发不等于跨输入业务防重，业务分类、社会交付与必记仍待接通。真实平台执行、资源撤销和上下文成本待 Mira Maintainers 在隔离平台、适配器与对照负载就绪后验证。真实 Qwen/vLLM（`MIRA-20261208-001` 仍 Open）、供应商查单与账单、渠道和 Mirage 联验待端点、凭据和宿主接线就绪后由 Mira Maintainers 与原报告宿主补跑。Android 非本批宿主。

## 16. M46-04 第九切片：公开文件观察与条件提交（2026-12-21）

**实施前冻结**：[DEC-311](../decisions/DEC-311-file-handoff.md)。在唯一服务内接入文件快照与条件提交。复用基础工具和已有反馈确认，不从搜索、局部编辑或命令推定完整观察。验证同版分段、局部编辑、创建冲突、反馈撤权、新件与取件排序、命令和文件组合、进程中断及原操作不重做。不接真实平台、渠道交付和外部工具，不据此退出 B03。

### 2026-12-21 实施与验收

环境：Linux x86_64、GCC 13.3、CMake 3.28.3、Kairo 0.7.4、SQLite 3.53.4；`build/debug` 开启测试、示例、OpenSSL 和 mbedTLS，关闭 PNG 和 sanitizer。临时私有目录、脚本模型和内存文件适配器，不启动 shell，不写真实目标文件。

- **职责和范围**：[唯一服务](../api/managed-conversation.md#文件快照与条件提交)只增平台快照和条件提交回调；只配提交时开库前拒绝。由同一工作循环（`0cb17c0:src/host/host_work.cpp`）装配[既有工具](../../src/tool/basic_tools.cpp)，不另建文件工具入口。命令仍可直接使用。受限工作有文件工具时至多八次工具、九次推理，每件至多一次命令。
- **行为核对**：公开文件用例（`0cb17c0:tests/m46/m46_public_files_test.cpp`）经 `open + receive` 验证：检索或局部读取不能覆盖，局部编辑成功也不自动获得新版本的覆盖资格；同版分段有缺口时拒绝，补齐后成功。另覆盖条件新建、并发冲突、命令改版、两槽直接命令、三槽发现与加载、只读授权以及第九次工具提案不执行。非法或超限快照不按不存在处理。
- **交接和中断**：平台取件与同范围新件、关闭排序；在提交前撤权、收到更正或进入关闭均未写。成功写入后撤销读权，反馈未交出且未重复写。错号回执保留原号未决。进程测试（`0cb17c0:tests/m46/work_crash_test.py`）在取走快照和模拟改写后分别强退，连续两次独立重开并重投原件。前者进度为 `Failed`，后者以原号 `Recovering`；均不重读、不重写、不查模型。正常路径核对收件库（`0cb17c0:src/storage/sqlite_intake.cpp`）中三次推理、两次观察、一次提交的关联和摘要，操作证据不含测试路径、对象名或正文。
- **复验**：`cmake --build build/debug -j9` 通过。`ctest --test-dir build/debug -R 'm46_(public|work_crash|basic_tools)' -j3 --output-on-failure --repeat until-fail:10` 五项各连续通过 10 次。`ctest --test-dir build/debug -j4 --output-on-failure` 全量 236/236 通过，68.42 秒。`python3 tools/check_docs.py .`、`python3 tools/check_architecture.py .`、`python3 tools/check_platform_boundary.py .`、变更 C++ 文件的 `clang-format --dry-run --Werror` 和 `git diff --cached --check` 通过，未刷新架构基线。

**限制与后续**：M46-04/B03 仍在进行。下一步处理业务分类和更正裁决，再接渠道交付防重与必记。受限版没有平台查单，准备后失去提交回执的操作可能长期未决。真实文件系统的原子比较提交、命令执行、资源撤销与成本差异，待受限平台、适配器和对照负载就绪后由 Mira Maintainers 补验。真实 Qwen/vLLM（`MIRA-20261208-001` 仍 Open）、供应商查单与账单、渠道和 Mirage 联验，待端点、凭据和宿主接线就绪后由 Mira Maintainers 与原报告宿主补跑。Android 非本批宿主。

## 17. M46-04 第十切片：输入关联与逐件解除暂缓（2026-12-21）

**实施前冻结**：[DEC-312](../decisions/DEC-312-input-relations.md)。从 `open + receive` 验证同一路由的有界关系判断、明确无关才解除、多个约束不互相覆盖、未交接旧件重新核权与原操作不重做。比较原文另需明确授权，仅进入无工具判断轮；验证错误输出、授权变化、目的地边界、受理先后与重开。仅验证关系分类，不代替业务承诺变更、交付或必记，不释放收件名额。

### 2026-12-21 实施与验收

环境：Linux x86_64、GCC 13.3、CMake 3.28.3、Kairo 0.7.4、SQLite 3.53.4；`build/debug` 开启测试、示例、OpenSSL 和 mbedTLS，关闭 PNG 和 sanitizer。临时私有目录、脚本模型，未调用真实模型或渠道。

- **职责与成本**：经[唯一入口](../api/managed-conversation.md#输入关系判断)的工作由原读取者（`0cb17c0:src/host/host_work.cpp`）处理。`Infer` 之外另有 `CompareInputs` 且存在候选才增加至多一次无工具判断，复用同一循环实现、模型来源和本件截止时间，单独计量。比较只给临时序号、引用提示和原文，不给旧件工作号；普通请求不拼入旧文或分类。无比较许可时保留原有的保守暂缓行为。
- **行为核对**：公开用例（`0cb17c0:tests/m46/m46_public_relations_test.cpp`）覆盖有无引用、取件前和判断后撤权、不同目的地与来源、八件和 64 KiB 边界、五种标签、重复或错误键、不完整响应、混合拒答和普通答复冒充判断。仅 `unrelated` 解除对应的一条限制。第三件不能覆盖第二件的更正，较新件在比较期间抢先受理时不提交过时判断。先被挡住、从未交接的旧件解除限制后复核权限；能继续时只运行一次，撤权时不自旋。
- **存储与中断**：收件库（`0cb17c0:src/storage/sqlite_intake.cpp`）格式 `6.0`，拒绝 `5.0`，不迁移。关系随比较结算与普通推理准备共同提交并纳入绑定校验。进程测试（`0cb17c0:tests/m46/work_crash_test.py`）在两侧分别取件后强退，连续两次独立重开：前者未解除旧件，后者旧件只在第一次重开推进；两者均保留原未决号、不重复已交接的操作。篡改关系后重开拒绝。
- **查询核对**：链接本次构建的 SQLite 3.53.4，在空库用 `EXPLAIN QUERY PLAN` 对照。直接用 `OR` 回看暂缓件得到 `SCAN intake`；改为 `UNION ALL` 后，前向分支按 `rowid>?` 定位，回看分支只扫 `intake_waiting` 部分索引。此为查询计划证据，不代表大量暂缓件下的延迟保证。
- **复验**：`cmake --build build/debug -j9` 通过。`ctest --test-dir build/debug -R 'm46_(public|work_crash|basic_tools)' -j3 --output-on-failure --repeat until-fail:10` 六项各连续通过 10 次。`ctest --test-dir build/debug -j4 --output-on-failure` 全量 237/237 通过，62.01 秒。`python3 tools/check_docs.py .`、`python3 tools/check_architecture.py .`、`python3 tools/check_platform_boundary.py .`、变更 C++ 文件的 `clang-format --dry-run --Werror` 和 `git diff --cached --check` 通过，未刷新架构基线。

**限制与后续**：M46-04/B03 仍在进行。脚本判断只验证处理规则，不证明模型语义正确；缺许可、超出窗口、跨目的地或无法确定关系时，旧件可能长期被挡住。下一步区分外来意图与 Mira 的业务决定，由对应所有者处理更正，再接渠道交付防重、必记和名额释放。真实分类质量、成本、文件原子提交和命令执行待受限端点、对照语料与平台适配器就绪后由 Mira Maintainers 补验。真实 Qwen/vLLM（`MIRA-20261208-001` 仍 Open）、供应商查单与账单、渠道和 Mirage 联验待端点、凭据和宿主接线就绪后由 Mira Maintainers 与原报告宿主补跑。Android 非本批宿主。

## 18. M46-04 第十一切片：按需裁决更正与撤回（2026-12-21）

**实施前冻结**：[DEC-313](../decisions/DEC-313-input-decisions.md)。从唯一公开入口验证相同撤回提议可被接受、拒绝或要求澄清；只停止从未交接的原件，不能取消已交接事实、解除别件限制或把更正交给普通工具轮。核对临时位置、严格输出、撤权、较新件抢先、持久化原子性和进程重开。暂不承接长期意向、替代任务、交付、必记与名额释放。

### 2026-12-21 实施与验收

环境：Linux x86_64、GCC 13.3、CMake 3.28.3、Kairo 0.7.4、SQLite 3.53.4；`build/debug` 开启测试、示例、OpenSSL 和 mbedTLS，关闭 PNG 和 sanitizer。临时私有目录、脚本模型，未调用真实模型或渠道。

- **入口与职责**：内部工作（`0cb17c0:src/host/host_work.cpp`）沿用同一循环实现、任务号、网关、模型来源和截止时间。仅明确的补充、调整、撤回增加一次无工具决策，只带对应位置的旧文。全无关仍走普通工具路径；有相关或不明项时只用本件和处理结果起草，不下发工具。未增加宿主接口或调度器；[公开契约](../api/managed-conversation.md#输入关系判断)已同步，原示例不授推理和比较许可，无需改装。
- **预算修正**：首轮联验复现比较和决策已结清、第三笔草稿却被原单轮累计两笔上限拒绝。[有限循环](../../src/model/conversation_loop.cpp)允许按实际阶段设置任务累计上限：比较一笔，决策两笔，相关草稿按有无决策为三或两笔；每步至多请求一次，不清空账本。[零额度用例](../../tests/m3/m3_continuous_conversation_test.cpp)首次沿用连续模式的零轮配置而提前停下，改为允许一轮，核对构造请求时拒绝零额度且不调用供应商。
- **行为核对**：公开入口用例（`0cb17c0:tests/m46/m46_public_relations_test.cpp`）对同一撤回提议分别接受、拒绝、要求澄清：未交接的旧件分别取消、解除该项限制后只执行一次、继续暂缓。已交接的旧操作不撤销、不重做。另验选择性传文、授权变化、错误或重复位置、混合输出、第三件抢先和多项约束；不完整决定不会单独放行其中无关的一件。
- **持久化与重开**：收件库（`0cb17c0:src/storage/sqlite_intake.cpp`）使用 `7.0`，拒开 `6.0`，不迁移。单写者在准备草稿的事务中复核取消对象并保存关系、决定和取消结果。进程测试（`0cb17c0:tests/m46/work_crash_test.py`）分别在比较、普通草稿、决策和相关草稿取件后强退；核对独立请求号、未决原号和两次进程重开。比较或决策中断不发布结果，草稿中断不回滚已提交的解除或取消，篡改关系后拒开。
- **复验**：`cmake --build build/debug -j9` 通过。`ctest --test-dir build/debug -R 'm46_(public|work_crash|basic_tools)|m3_continuous_conversation' -j3 --output-on-failure --repeat until-fail:10` 七项各连续通过 10 次，37.09 秒。`ctest --test-dir build/debug -j4 --output-on-failure` 全量 237/237 通过，62.43 秒。`python3 tools/check_docs.py .`、`python3 tools/check_architecture.py .`、`python3 tools/check_platform_boundary.py .`、变更 C++ 文件的 `clang-format --dry-run --Werror` 和 `git diff --cached --check` 通过，未刷新架构基线。

**限制与后续**：M46-04/B03 仍在进行。接受补充或调整不执行替代计划；无关或拒绝只解除本件施加的限制。缺许可、窗口外或未决的限制可能长期阻塞旧件。下一步从公开入口验证渠道交付及按原操作防重，再接必记恢复和名额释放。脚本模型不证明真实语义质量；待有对照语料、受限端点和平台适配器，由 Mira Maintainers 补验判断质量、命令执行和文件原子提交。真实 Qwen/vLLM（`MIRA-20261208-001` 仍 Open）、供应商查单与账单、渠道和 Mirage 联验待端点、凭据及宿主接线就绪后由 Mira Maintainers 与原报告宿主补跑。Android 非本批宿主。

## 19. M46-04 第十二切片：对外答复交接与防重（2026-12-21）

**实施前冻结**：[DEC-314](../decisions/DEC-314-channel-handoff.md)。从 `open + receive` 经同一工作读取者验证：无发言许可不交付、授权内仅最终答复可一次取件、接手前后更正与关闭、已送达和确定未发、错号或错摘要、拒收、异常、期限、强退与重开独立授权查证。核对不重做模型、工具或渠道操作，私有草稿不补发。同步公开接口、示例和安装消费者，跑 Linux Debug 全量及文档、架构、平台边界、格式门禁。暂不接必记、名额释放、真实宿主或跨输入业务防重。

### 2026-12-21 实施与验收

环境：Linux x86_64、GCC 13.3、CMake 3.28.3、Kairo 0.7.4、SQLite 3.53.4；`build/debug` 开启测试、示例、OpenSSL 和 mbedTLS，关闭 PNG 和 sanitizer。临时私有目录、脚本模型和受控适配器，未调用真实模型或渠道。

- **交接**：[渠道接口](../api/managed-conversation.md#答复交接与查证)直接替换裸正文回调，宿主须重编。原工作读取者（`0cb17c0:src/host/host_work.cpp`）仅在本轮有 `Send` 授权时准备最终答复，沿用原写者交接点，在一次性取件时再核对推理、本轮实际使用的比较和工具许可、发送许可、期限、关闭与更正。未取件正常返回记为确定未发；接手后只用原号及绑定摘要匹配的明确回执结算。`progress` 只投影交付状态，不给正文。
- **行为**：公开用例（`0cb17c0:tests/m46/m46_public_delivery_test.cpp`）覆盖取件前后更正和关闭、重复提交、拒收、异常、错号、错摘要、撤权、超时、命令反馈与关系裁决。中间输出不交付，未授权草稿重开不补发。新增混合拒答用例初次误期望私有草稿；核实既有循环将正文夹带拒答判为失败后修正测试，仍断言渠道零调用。
- **中断与查证**：收件库（`0cb17c0:src/storage/sqlite_intake.cpp`）格式 `8.0`，拒绝 `7.0`，不迁移。在同一原件封存模型证据，持久保存答复、交付号和摘要。进程测试（`0cb17c0:tests/m46/work_crash_test.py`）在取件前后分别强退，重开不猜测未发、不重新推理或发送。每次重开仅有 `ReconcileDelivery` 才按原路由和原号查证一次；无权、失权、异常或失配仍未决。核对已送达和确定未发两种结算均保留原始证据。
- **复验**：`cmake --build build/debug -j9` 通过。`ctest --test-dir build/debug -j4 --output-on-failure` 全量 238/238 通过，60.92 秒，含安装消费者。`ctest --test-dir build/debug -R 'm46_(public|work_crash|basic_tools)' -j3 --output-on-failure --repeat until-fail:10` 七项各连续通过 10 次，37.26 秒。`python3 tools/check_docs.py .`、`python3 tools/check_architecture.py .`、`python3 tools/check_platform_boundary.py .`、变更 C++ 文件的 `clang-format --dry-run --Werror` 和 `git diff --cached --check` 通过，未刷新架构基线。

**限制与后续**：仅保证 Mira 对同一原件的答复至多交接一次，不证明外部恰好送达、不同输入间业务去重或任务成功。受信渠道缺证据时可能长期未决。M46-04/B03 仍在进行，下一步接社会副作用必记、重开只补记不重发和收件名额释放。真实 Qwen/vLLM（`MIRA-20261208-001` 仍 Open）、供应商查单与账单、平台命令执行、文件原子提交和真实渠道交接防重，待受限端点、凭据、平台适配器及 Mirage 接线就绪后由 Mira Maintainers 与原报告宿主补验。Android 非本批宿主。

## 20. M46-04 第十三切片：答复必记与收件名额释放（2026-12-21）

**实施前冻结**：[DEC-315](../decisions/DEC-315-reply-experience.md)。从唯一公开入口验证同步送达和查证送达按原操作只记一次；在真实私有库中断经历事务，无新消息重开只补记，不再查单、推理、调用工具或发送。对照未决、未发、草稿、损坏凭据与已结重开；核对单名额连续收件、失败与裁决取消的释放、重投和冲突。同步 API、设计、总计划；跑 Linux Debug 专项重复、全量及文档、架构、平台、格式门禁。六类记忆整理、评分和遗忘仍属 B05。

### 2026-12-21 实施与验收

环境：Linux x86_64、GCC 13.3、CMake 3.28.3、Kairo 0.7.4、SQLite 3.53.4；`build/debug` 开启测试、示例、OpenSSL 和 mbedTLS，关闭 PNG 和 sanitizer。使用临时私有库、脚本模型、受控平台与渠道。

- **交付和经历分开结算**：收件库（`0cb17c0:src/storage/sqlite_intake.cpp`）格式 `9.0`，拒绝 `8.0`，不迁移。同步或查证确认送达后先提交 `Remembering`，再按原操作写经历并同事务标记 `Delivered`。经历引用原件的对象和答复，重开核对绑定及记录时间。[进度](../api/managed-conversation.md#答复必记与收件名额)分别报告送达、待记或记成以及本次打开期间明确回滚的错误码。未发、未决和私有草稿不形成送达经历。
- **中断**：进程测试（`0cb17c0:tests/m46/work_crash_test.py`）从公开入口经两次推理、一次模拟 `exec` 和一次答复，用 SQLite 触发器让经历插入后的原件更新失败。回滚后可查已送达、待记和 `Unavailable`，单名额已满但原件重投仍可核对，随后强退。只授 `Inspect`、不收新件重开，故障未解除时仍有一件未结工作、零未决效果。解除后原工作读取者（`0cb17c0:src/host/host_work.cpp`）只补一条经历，不创建模型、不查单、不运行命令、不重发。再次重开记录时间不变；删除已记凭据后拒绝启动。此为事务故障注入与进程中断，不是物理掉电测试。
- **名额**：单名额用例（`0cb17c0:tests/m46/m46_public_delivery_test.cpp`）连续处理送达、确定未发、再次送达三件，保留同号同文重投与改文冲突判定。另核对失败与未决（`0cb17c0:tests/m46/m46_public_work_test.cpp`）、只读快照中断（`0cb17c0:tests/m46/m46_public_files_test.cpp`）和接受撤回（`0cb17c0:tests/m46/m46_public_relations_test.cpp`）的未结计数。释放不删除历史，也不回收字节。
- **复验**：`cmake --build build/debug -j9` 通过。`ctest --test-dir build/debug -R 'm46_(public|work_crash|basic_tools)' -j3 --output-on-failure --repeat until-fail:10` 七项各连续通过 10 次，38.98 秒。`ctest --test-dir build/debug -j4 --output-on-failure` 全量 238/238 通过，61.05 秒，含安装消费者（`0cb17c0:tests/consumer/main.cpp`）。`python3 tools/check_docs.py .`、`python3 tools/check_architecture.py .`、`python3 tools/check_platform_boundary.py .`、变更 C++ 文件的 `clang-format --dry-run --Werror` 和 `git diff --cached --check` 通过。架构检查沿用 16 条存量豁免，未刷新基线。

**限制与后续**：M46-04/B03 仍在进行。下一步从公开入口核对[受限场景](../design/implementation-sequence.md) S03、S11 和 S01/S04/S10 的单轮部分，优先补齐对外上下文（维护者已更正原分组方向，见 §21）。当前没有去重期限清理，未验证跨期补记；承诺登记属 B04，六类记忆整理、评分、检索与遗忘属 B05。真实 Qwen/vLLM（`MIRA-20261208-001` 仍 Open）、供应商查单与账单、命令执行、文件原子提交和渠道交接防重，待受限端点、凭据、平台适配器及 Mirage 接线就绪后由 Mira Maintainers 与原报告宿主补验。Android 非本批宿主。

## 21. M46-04 需求更正：对外智能体的统一时间序列（2026-12-21）

**本节记录确认需求时的状态，接线与验证见 §25。** [DEC-316](../decisions/DEC-316-external-timeline.md) 取代此前按交谈对象构建上下文的方向。对外智能体维护同一 Mira 的全部对外消息，外来消息只按进入时间排序。身份、环境和路由不划分上下文。

**代码核对（`25f5fc6`）**：写者（`0cb17c0:src/storage/sqlite_intake.cpp:265`）对新件统一分配受理序号，重投沿用原件。普通推理（`0cb17c0:src/host/host_work.cpp:756`）从本件正文开始；同路由近八件（`0cb17c0:src/storage/sqlite_intake.cpp:315`）只供关系判断，不是历史窗口。不可通过去掉这条查询的权限条件来实现统一上下文。经历时间（`0cb17c0:src/storage/sqlite_intake.cpp:549`）在写入时取得，可能晚于实际送达；它与受理序号不能直接还原全部收发顺序。

**时序验收（按 §22 修订）**：由唯一入口交错接收甲 A、乙 B、甲 C，跨渠道并更换环境。预算充足时，直接检查实际模型请求中三条来信按 A、B、C 出现，来源可辨，不先归并甲的两条。让 A 的答复在 B 到达之后才发出，核对关联不改变时序。重投、补记和重开不新增发言。实施前须明确交付和来信的共同排序依据及迟到回执的处理，不要求宿主传历史。

**本次验证**：仅修订文档，人工核对上述生产路径及产品基线、B03、M46-04 的一致性；`python3 tools/check_docs.py .` 和 `git diff --cached --check` 通过。未改可执行代码，未重跑 CTest；上述行为由 Mira Maintainers 在接入统一上下文后验证。

## 22. M46-04 需求更正：模型文本不触发对外行动（2026-12-21）

**需求已确认，发送路径已在 §23 切换。** [DEC-317](../decisions/DEC-317-role-context-and-action.md) 修订 §19–21。决策智能体给出行动范围，对外智能体自主决定并明确执行。`Infer`、`CompareInputs`、`Send` 是当前受限接线，不是 Mira 的行动决策。

**代码核对（`25f5fc6`）**：普通推理（`0cb17c0:src/host/host_work.cpp:801`）将完整答复作为草稿，非空即调用 deliver（`0cb17c0:src/host/host_work.cpp:419`），满足 `Send` 等条件就尝试原路发送。经历写入（`0cb17c0:src/storage/sqlite_intake.cpp:543`）仍关联原收件工作。既有测试证明了这条路径的交接和补记，不证明对外智能体选择了行动。

**下一步验收**：先替换自动发送，不保留双路径。渠道可用时，模型只输出“好”，渠道调用和已发言经历均为零。另让对外智能体明确向指定对象发送“好”，核对调用目标、真实回执和一次经历；重开只补缺项。再验证 §21 的时序。跨角色上下文用 [B04/S01](../design/implementation-sequence.md) 验证，不把全部来信和任务流水转给决策智能体。

**验证**：人工核对上述代码与设计，`python3 tools/check_docs.py .` 和 `git diff --cached --check` 通过。仅修订文档，未重跑 CTest；行为用例由 Mira Maintainers 在对应接线后执行。

## 23. M46-04 显式发送与不发言结案（2026-12-21）

**§22 的发送行为已切换，B03 仍在进行。** 本节记录 `0d56ac2`，固定工具已由 §24 撤销。 [DEC-318](../decisions/DEC-318-explicit-send.md) 取代自动原路答复，没有双路径。`Send` 描述渠道能力，不指示 Mira 应该发言。没有增加逐条决策、审批或宿主调度。

- 对外轮次（`0cb17c0:src/host/host_work.cpp:806`）将来信端点作为信息提供，当时依照同一目录暴露 `send_message`。关系比较和裁决仍只处理结构化判断，回到普通轮次可照常使用工具。助手正文不成为渠道输入。
- 循环（`0cb17c0:src/model/conversation_loop.cpp:1036`）在选中末笔发送后以 `ToolHandoff` 退出，不多跑一轮模型。它不是送达证明。实际交接（`0cb17c0:src/host/host_work.cpp:464`）沿用工具操作号，保存指定端点和正文，按回执结算。重开按所存目标查证（`0cb17c0:src/host/host_work.cpp:758`），不依赖来信人或当前端点顺序。
- 写者（`0cb17c0:src/storage/sqlite_intake.cpp:488`）让普通正文以 `Completed`、无 `delivery` 结案，不留待发草稿、立即释放名额。只有已确认送达（`0cb17c0:src/storage/sqlite_intake.cpp:541`）才补记经历。私有格式 `10.0` 拒旧，须用新目录。宿主接线和参数示例见[公开契约](../api/managed-conversation.md#答复交接与查证)。

**验收证据**：基于 `86d21f6` 的本节工作树，环境同 §20（Linux x86_64、GCC 13.3、CMake 3.28.3、Kairo 0.7.4、SQLite 3.53.4，Debug，测试、示例、OpenSSL、mbedTLS 开，PNG 与 sanitizer 关）。使用脚本 Provider、受控平台和渠道、真实临时私有库。

公开入口（`0cb17c0:tests/m46/m46_public_delivery_test.cpp:30`）验证可发送时仅写“好”零交付、零已发经历，重开仍可复用唯一名额；错误目标不退回来信人，发送非末项整批无副作用。另验命令反馈后显式发送、裁决后发送、拒收和回执错配。进程中断（`0cb17c0:tests/m46/work_crash_test.py:267`）验证甲来信、向乙发送，重排端点后仍查乙；经历事务回滚后无新输入重开只补一条，实际目标与正文不变。首跑关系用例仍按只起草的旧预算断言，改为计入普通轮次可用的命令反馈名额，实际调用数不变，复验通过。

- `cmake --build build/debug -j9` 通过；`ctest --test-dir build/debug -R 'm46_(public|work_crash|basic_tools)' -j3 --output-on-failure --repeat until-fail:10` 七项各十次通过（40.76 秒）。
- `ctest --test-dir build/debug -j4 --output-on-failure` 238/238 通过（62.30 秒）。
- `python3 tools/check_docs.py .`、`python3 tools/check_architecture.py .`（存量 16，不刷新）、`python3 tools/check_platform_boundary.py .`、`clang-format --dry-run --Werror $(git diff HEAD --name-only | grep -E '(cpp|hpp)$')` 和 `git diff --cached --check` 通过。

**边界与下一步**：当前每件仅有一个末笔发送位置，未验证多次行动或无输入主动发言。下一步按 §21 接入统一交往时序；四角色分开维护上下文及决策指导按 B04/S01 验证，六类记忆整理按 B05 验证。没有生产端点、凭据及已接线的真实适配器：Mira Maintainers 待 Mirage 接入后补验渠道交付与查单、供应商查证和文件提交原子性；与原报告宿主在 Qwen/vLLM 部署可用时复验 `MIRA-20261208-001`（仍 Open）。Android 不在本批范围，待 Mirage 成熟后由维护者另验。

## 24. M46-04 环境工具由宿主定义（2026-12-21）

**B03 仍在进行。** [DEC-319](../decisions/DEC-319-environment-tools.md) 修订 §23 的工具来源。渠道可发送不代表存在通信工具；普通正文仍不交付。Core 不新增工具，不规定动作名、参数或联系人列表。

- 宿主定义（`0cb17c0:include/mira/managed_conversation.hpp:144`）沿用 `ServiceConfig.tools`。本批仅接通受信宿主将参数映射为实际文本交付的路径。启动检查（`0cb17c0:src/host/host_service.cpp:288`）在开库前核对配置；只收件示例（`0cb17c0:examples/memory_chat.cpp`）不提供发送或查证回调。接口变化与接线示例见[公开契约](../api/managed-conversation.md#答复交接与查证)。
- 内部装配（`0cb17c0:src/host/host_work.cpp:194`）按注册 ID 识别末笔行动，与五项基础工具共用原有目录和循环。无工具及普通正文（`0cb17c0:tests/m46/m46_public_delivery_test.cpp:40`）验证不发送、不记为送达；共用目录（`0cb17c0:tests/m46/m46_public_delivery_test.cpp:67`）验证单槽保留 `exec`、多槽发现和加载宿主自定义工具。
- 中断查证（`0cb17c0:tests/m46/m46_public_delivery_test.cpp:532`）和经历补记（`0cb17c0:tests/m46/m46_public_delivery_test.cpp:447`）验证重开无需注册原工具，按已存操作和实际目标查证，不重发、不重复记为送达。

**验收证据**：基于 `0d56ac2` 的本节工作树，环境同 §23，使用脚本 Provider、受控宿主和真实临时私有库。

- `cmake --build build/debug -j9` 通过；`ctest --test-dir build/debug -R 'm46_(public|work_crash|basic_tools)' -j3 --output-on-failure --repeat until-fail:10` 七项各十次通过（38.84 秒）。
- `ctest --test-dir build/debug -j4 --output-on-failure` 238/238 通过（61.00 秒）。
- `python3 tools/check_docs.py .`、`python3 tools/check_architecture.py .`（存量 16，不刷新）、`python3 tools/check_platform_boundary.py .`、`clang-format --dry-run --Werror $(git diff HEAD --name-only | grep -E '(cpp|hpp)$')` 和 `git diff --cached --check` 通过。

**边界与下一步**：仍限每件一次末笔文本交付，不代表已支持任意环境工具、Mira 自建工具或第三方工具自主验证。下一步按 §21 接入统一交往时序，角色协作归 B04，六类记忆整理归 B05。缺少生产端点、凭据及真实适配器，Mira Maintainers 待 Mirage 接线后补验渠道交付与查证、平台和供应商行为；`MIRA-20261208-001` 仍 Open，待原报告宿主提供 Qwen/vLLM 部署复验。Android 不在本批范围。

## 25. M46-04 普通对外轮次接入统一交往时间线（2026-12-21）

**§21 的时序已接通，B03 仍在进行。** 按 [DEC-320](../decisions/DEC-320-external-order.md)，时间线来自同一 Mira 的受理和交付事实，不按来源、对象或环境划分。没有新增工具、宿主会话、第二份历史正文或后台调度器。

- 渠道取件（`0cb17c0:src/storage/sqlite_intake.cpp:322`）与来信受理共用一个写者、一个递增序号。先记位置再交正文；准备不占位，未确认送达不展示。重开恢复两类序号的高水位。查询（`0cb17c0:src/storage/sqlite_intake.cpp:359`）直接合并原件和已确认的交付，补记不会重复发言。私有格式 `11.0` 拒旧，使用新目录。
- 普通轮次（`0cb17c0:src/host/host_work.cpp:766`）在独立关系判断及按需裁决之后读取一次快照。`Infer` 允许启动当前轮次，不逐件划分历史。网关（`0cb17c0:src/model/model_context_admission.cpp:217`）保留当前件及原生工具往返，按预算优先选择最近的其他交往，再把当前件放回原位置。候选上限及可见性见[宿主契约](../api/managed-conversation.md#授权进度与重开)。
- 跨渠道交错（`0cb17c0:tests/m46/m46_public_delivery_test.cpp:40`）从公开入口收甲 A、乙 B、甲 C，分别在 B 后取件、C 后回执。直接检查 Provider 请求：确认后是 A、B、发言、C，未决或确定未发时是 A、B、C。重开查证迟到的送达时仍按取件位置，移除原工具、乙不能再启动推理也不割裂历史。另验重投和仅余一个历史输入位置。暂缓件恢复（`0cb17c0:tests/m46/m46_public_relations_test.cpp:30`）核对较早的 `Request` 仍排在新来信之前；模拟 HTTP（`0cb17c0:tests/m46/m46_public_work_test.cpp:48`）核对实际请求体。
- 故障注入（`0cb17c0:tests/m46/work_crash_test.py:282`）验证取件位置写入失败时不给正文、进度可见错误，取件前后中断的落库差异，以及损坏位置拒绝启动。经历补记（`0cb17c0:tests/m46/m46_public_delivery_test.cpp:560`）验证已确认但待记、重开记成两种状态都只展示一次发言，命令反馈仍在工具调用之后。

**验收证据**：基于 `900038e` 的本节工作树，环境同 §23，使用脚本 Provider、模拟 HTTP、受控适配器与真实临时私有库。编译期间修正迭代器偏移的有符号转换和测试变量遮蔽，未放宽告警。

- `cmake --build build/debug -j9` 通过；`ctest --test-dir build/debug -R 'm46_(public|work_crash|basic_tools)' -j3 --output-on-failure --repeat until-fail:10` 七项各十次通过（补充跨端点 `Infer` 断言后复跑 41.92 秒）。
- `ctest --test-dir build/debug -j4 --output-on-failure` 238/238 通过（61.24 秒）。
- `python3 tools/check_docs.py .`、`python3 tools/check_architecture.py .`（存量 16，不刷新）、`python3 tools/check_platform_boundary.py .`、`clang-format --dry-run --Werror $(git diff HEAD --name-only | grep -E '(cpp|hpp)$')` 和 `git diff --cached --check` 通过。

**边界与下一步**：按[分批验证](../design/implementation-sequence.md)逐项核对 B03 的 S03、S11 和 S01、S04、S10 单轮证据。完整角色协作归 B04，六类记忆归 B05。缺少生产端点、凭据及真实适配器，Mira Maintainers 待 Mirage 接入后补验实际交付、查证和平台操作。`MIRA-20261208-001` 仍 Open，待原报告宿主提供 Qwen/vLLM 部署后共同复验。Android 不在本批范围。

## 26. M46-04 公开入口退出核对（2026-12-21，退出认定已撤销）

按[分批验证 §2–3](../design/implementation-sequence.md)与[能力收敛 §5](../design/capability-convergence.md)核对 S03、S11 及 S01、S04、S10 单轮部分。补受理后首笔操作预留被拒、重启不重投，及真实方言截断与完整命令对照。同步与 SSE 共用首次有效选键和计量，不放宽 JSON、流事件或预览限制。仅复用既有公开入口、Kairo worker、临时库和模拟 HTTP，不增工具、调度或公开类型。

| 范围 | 验证结果 | 复核入口 |
| --- | --- | --- |
| S03 受理与恢复 | 阻塞模型、丢受理回执，同号同文仍是原受理号与工作号，改文报 `AlreadyExists`。Provider 拒取、取前异常或撤权均未发出推理。首笔预留拒写时 `progress` 报 `Unavailable`，库内原件仍为 `Idle`、无操作号和用量；关闭待办 1，模型调用 0。解除故障后新进程只查原件，不再 `receive`，原工作调用模型 1 次并完成 | 忙时重投与拒取（`0cb17c0:tests/m46/m46_public_work_test.cpp:154`）、进程探针（`0cb17c0:tests/m46/m46_public_work_test.cpp:917`）、库内核对（`0cb17c0:tests/m46/work_crash_test.py:16`） |
| S03 更正与交接 | 文本渠道携带不可变附件引用。更正为 v2 在先，旧 v1 取件 0 次；取件在先，回执不明只查原目标与操作，不重发。无关输入仍可推进 | 更正（`0cb17c0:tests/m46/m46_public_delivery_test.cpp:285`）、交错送达（`0cb17c0:tests/m46/m46_public_delivery_test.cpp:45`）、无关输入（`0cb17c0:tests/m46/m46_public_work_test.cpp:113`） |
| S11 协议 | 同步与流式互换首键，空值不锁键。跨块 A、镜像 AB、B 只预览并生成一份 AB。两种首键分别累计 512 × 8192 字节通过，再加镜像不扣量，选中键多 1 字节报 `ProtocolViolation`。另验 JSON 单串超限、整包 4 MiB 和多 1 字节、流事件及预览限制 | [共享选键](../../src/model/model_dialect.cpp#L684)、[同步](../../tests/m3/m3_dialect_test.cpp#L559)、[流式](../../tests/m3/m3_sse_test.cpp#L422)、[预览](../../tests/m3/m3_thinking_preview_test.cpp) |
| S11 执行与核算 | 公开服务走 Chat 方言与模拟 HTTP。完整 `exec` 取件 1 次，第二笔请求收到反馈；`length` 即使参数完整，或只有思考无正文，均 `Failed`、取件 0 次。参数残缺导致解码失败，模型尝试 `Recovering`、命令取件 0 次。四种情况重开均无新增请求。网关逐笔核算，不默认跨源重发，未决尝试按原号查证 | 命令对照（`0cb17c0:tests/m46/m46_public_work_test.cpp:723`）、尝试核对（`0cb17c0:tests/m46/m46_public_work_test.cpp:374`）、[网关](../../tests/m3/m3_gateway_test.cpp)、[结算](../../tests/m3/m3_gateway_settlement_test.cpp)、[预算](../../tests/m3/m3_supervisor_budget_test.cpp) |
| S01 单轮 | 普通消息无需强制裁决；有可用通信工具时纯文本仍发送 0 次。显式行动按实际目标交付，跨来源来信和已确认发言按时间排列。比较与按需裁决请求只带候选，不带窗口外旧文、命令和反馈流水 | 普通正文（`0cb17c0:tests/m46/m46_public_delivery_test.cpp:159`）、时间线（`0cb17c0:tests/m46/m46_public_delivery_test.cpp:45`）、候选窗口（`0cb17c0:tests/m46/m46_public_relations_test.cpp:243`） |
| S04 单轮 | 渠道取件前后中断，缺证据保持未决。送达后经历事务回滚，不暴露半条经历；去除故障后无输入重开只补原经历，最终 1 条，不重发 | 交付中断（`0cb17c0:tests/m46/work_crash_test.py:332`）、记忆回滚（`0cb17c0:tests/m46/work_crash_test.py:383`）、重开（`0cb17c0:tests/m46/m46_public_delivery_test.cpp:567`） |
| S10 单轮 | 平台有命令能力时默认提供 `exec`，不强制先用专用工具。`read`、`grep`、`edit`、`write` 区分同版完整观察与局部观察，搜索或局部编辑不扩大整写资格。核对交接前撤权及未验证工具拒绝 | 命令（`0cb17c0:tests/m46/m46_public_work_test.cpp:533`）、文件（`0cb17c0:tests/m46/m46_public_files_test.cpp:148`）、交接中断（`0cb17c0:tests/m46/m46_public_files_test.cpp:218`）、装配（`0cb17c0:tests/m46/m46_public_intake_test.cpp:55`） |

**故障点说明**：常驻 Kairo worker（`0cb17c0:src/host/host_work.cpp:945`）从库中取原件，受理后并无逐件 Executor 提交。S03 在实际的首次持久预留与 Provider 接手两处验证拒绝，不把 SQLite 拒写称为 Kairo 拒绝。S11 的 4 MiB 是选键层上限，不表示这么长的单串能通过终态解析。

**复现**：基于 `baaaa84` 的本节工作树，环境同 §23。首次故障探针持有 SQLite 连接导致子进程无法独占打开，已改为启动前关闭连接；修正 GCC 报告的测试变量遮蔽，未放宽告警。

- `cmake --build build/debug -j9` 通过。`ctest --test-dir build/debug -R 'm46_(public|work_crash|basic_tools)|m3_(dialect|sse|thinking_preview|gateway|supervisor_budget)' -j3 --output-on-failure --repeat until-fail:10` 13 项各十次通过（46.56 秒）。
- `ctest --test-dir build/debug -j4 --output-on-failure` 238/238 通过（61.00 秒）。
- `python3 tools/check_docs.py .`、`python3 tools/check_architecture.py .`（存量 16，未刷新）、`python3 tools/check_platform_boundary.py .`、`clang-format --dry-run --Werror $(git diff HEAD --name-only | grep -E '(cpp|hpp)$')`、`git diff --cached --check` 通过。

**复核**：上述数据仅证明当时的实现通过所列测试。正式角色、任务与记忆并未在这条路径协作，故撤销 M46-04 和 B03 的退出认定，独立协议验证仍有效。

**未验证**：附件为文本引用，不含真实文件传输。缺少 Mirage 适配器和生产环境，Mirage 集成者与 Mira Maintainers 待 B08 接线后联测渠道交付、回执、命令及文件提交原子性。Android 不在本批。`MIRA-20261208-001` 保持 Open：缺原报告部署及凭据，Mira Maintainers 与原报告宿主待 Qwen/vLLM 端点可用时，分别复验同步与 SSE、思考开关两态的预览、正文、用量与终态。

## 27. 清除与撤销清单（2026-12-21）

范围：`git log --reverse 74850a8..0cb17c0`，含穿插的 M47。共 30 笔：留 5、撤 17、拆 8。**撤**指撤该路径及专用测试装配，不是反向应用提交；**拆**指同笔有独立价值，按符号和调用方分离；**留**包含保留此前已经做出的删除。执行与验证见 §28。

`72c85a6` 是 M46-04 前的对照点，不是回滚目标。自该点至 `0cb17c0`，仅 `src/`、`include/` 就有 39 文件 +3,523/−811，含共享改动，不能当作删除量。`host_work` 与 `sqlite_intake` 的源和头共 1,937 行，另有 325 行 `host_service.cpp` 需收回至契约边界。测试夹具的六个源文件另计 2,411 行，含早于 M46 的代码。

| 提交 | 处置 | 核对位置与边界（相对该提交） |
| --- | --- | --- |
| `e428f66` | 留 | `model_dialect.cpp`、`model_chat_sse.cpp` 和 M3 思考别名测试；不依赖入口 |
| `66643ac` | 撤 | `m46_restricted_conversation_test.cpp` 及注册只验证旧轮次；移交行动与反馈反例 |
| `a33c1b8` | 撤 | `managed_conversation_memory.*` 与 `TurnEngine` 的送达补记分支；保留中断后不重发要求 |
| `b3e6729` | 留 | M47-01 已删 `GoalCommitmentClassifier`、轮询器、`DurableMemoryRecoveryHost`；不恢复事后猜测承诺 |
| `af9a5db` | 撤 | `managed_conversation_follow_up.cpp` 到 `run_admitted_task` 的转接；不恢复 `run_due_follow_up` |
| `ed71b5c` | 撤 | 旧到期工具投影及 `managed_tools_test.cpp` 对应装配；保留目录与工具行为测试 |
| `f88933a` | 撤 | `turn_engine.hpp` 的 `ManagedTaskResult`，不作为正式任务结果契约 |
| `cfbbb84` | 撤 | 旧受管轮次的准备失败结算；保留已领取工作不能悬空的反例 |
| `b6744ff` | 撤 | 旧到期轮次注入目标及 `memory_chat_process_test.py` 对应断言；正式任务仍须验证真实目标 |
| `573bebd` | 撤 | 旧 `Preparation` 分期与特有结果映射；不从头复刻状态枚举 |
| `72c85a6` | 拆 | 撤 `commitment_delivery_events.hpp` 旧判据及仅旧到期路径启用的 `require_durable_tool_intent` / `ToolEffectIntent` 分支；独立核对共享循环事件失败传播，移交 `m47_task_effect_test.cpp` 的不明效果反例 |
| `7dbd1e9` | 撤 | `SqliteIntake`、`host_service.cpp` 收件实现及专用消费断言；`StoreChannel::run/close` 依赖 `enqueue/close_until`，收回专用扩展时不能破坏普通存储 |
| `389d02e` | 撤 | `host_work.*` 读取与恢复、`allow_segmented_reading` 单次请求特例及 `m46_public_work`、崩溃探针的临时装配 |
| `720efdc` | 拆 | 保留网关、账本、监督器、Provider 和 `socket_transport.cpp` 的逐次预留、同源重试及写出证据，保留 M3/M36；去收件库与工作读取者的专用核算 |
| `7310825` | 撤 | `provider.hpp` 的 `lookup_attempt` / `ModelAttemptReceipt` 及未决扫描；调用方只有 `host_work.cpp:709`，不保留无消费者的协议 |
| `b7ac641` | 撤 | `ModelOffer`、`accept` 取件桥及按来源暂缓；不撤正常 `infer` 与实际传输证据 |
| `acc4c9a` | 拆 | 留工具目录、提案身份校验及 M3/M40、MCP 摘要测试；去临时 `HostTool` 准入接线 |
| `89e4422` | 留 | `src/tool/basic_tools.cpp`、共用发现加载和 `m46_basic_tools_test.cpp`。五项内部工具、直接使用 `exec` 不依赖临时入口 |
| `05f3128` | 撤 | `CommandOffer`、专库命令交接与单命令限制；不把临时次数上限下沉给 `exec` |
| `b529899` | 拆 | 撤公开快照和提交专用回调。保留完整观察、版本和条件提交；`FileRevision`、`TextSnapshot` 仍供内部工具使用，移回内部，核对 `FileProbe` 中仅交接用的字段 |
| `4764f29` | 撤 | `CompareInputs`、八件候选窗口、`held_by_newer_input` / `Waiting` 与关系专测；不按路由切分对外上下文 |
| `6705d1f` | 撤 | `host_work` 的额外裁决请求、`finite_task_requests` 特例和对应测试；更正是否采纳交给实际角色 |
| `f2aa14b` | 撤 | `HostChannel` 临时交接及回复查证路径；自动发送已被后续改动撤掉，不能因清除后续改动而复活 |
| `25f5fc6` | 撤 | `reply_experience`、`Remembering`、`ReplyMemoryState` 和专用名额释放；不另留一套经历库 |
| `e8d3f0c` | 留 | DEC-316：跨人、跨环境按时间维护全部对外消息 |
| `86d21f6` | 留 | DEC-317：区分角色上下文、行动由智能体决定，模型正文不等于对外行动 |
| `0d56ac2` | 拆 | 保留不自动发送与允许不行动；去固定发送工具的残余、终结调用特例，不反向恢复自动发送 |
| `900038e` | 拆 | 保留 DEC-319 的工具来源和已撤固定名称；去 `HostTool::prepare_delivery`、`terminal_tools` / `ToolHandoff` 与发现层特例 |
| `baaaa84` | 拆 | 留统一时序需求与常规上下文预算；去专库 `sent_sequence`、时间线拼装和仅 `host_work.cpp:795` 赋值的 `external_sequence` |
| `0cb17c0` | 拆 | 留 Chat 同步/SSE 共享选键、限额和 M3 反例；撤公开临时装配的专测与 §26 退出认定，保留原始运行记录 |

### M46-05 的执行与验收边界

- [x] **先收回公开运行线路**。保留 M44 唯一声明与 M45 独立运行协调能力。清掉生产构建中的工作读取者、收件专库及相关公开增量、循环特例和专用测试。以 `72c85a6:include/mira/managed_conversation.hpp` 区分原有 `HostChannel`、`HostTool` 声明与临时新增的取件、许可及进度字段，不反向恢复旧发送行为。核对 `memory_chat`、`tests/consumer/main.cpp` 和 `tests/contract/host_entry_test.py`：源码与安装消费均能链接，依赖未齐时启动明确失败且不产生任何工作。旧入口声明反例继续有效。
- [x] **再撤旧测试装配**。沿 `mira_turn_fixture`（`0cb17c0:tests/CMakeLists.txt:3`） 及间接 `mira_chat_fixture` 逐项分离 M30/M37/M40、内部组件、准入、旧整轮和 M46/M47 测试。独立可测的场景留给真实组件，需完整链路的反例归回 B03/B04/B05 待验；不复制夹具，不恢复旧派发器。不删目标记录、到期数据面或通用记忆能力。
- [x] **核对共享改动**。复查上表拆分项和无调用方声明，保留模型、预算、工具身份与五工具测试，不整删 `tests/m46/`。更新 API、示例、构建和历史源码引用，跑源码/安装消费、Debug 全量及架构、平台边界、文档检查。记录移交或撤销的测试，不按旧用例总数验收。

§27 清单审查本身未改运行代码，也未执行构建与 CTest。M46-05 完成仅证明清除，不解除 M46-04 阻塞。

**本次审查验证**（2026-12-21，`0cb17c0` 上的文档工作树，Linux x86_64，Git 2.43.0，Python 3.14.6）：逐行对照 `git log --reverse --format=%h 74850a8..0cb17c0`，30/30 顺序一致，无重复、遗漏；`git diff --numstat 72c85a6..0cb17c0 -- src include` 核对规模。`python3 tools/check_docs.py .`、`git diff --cached --check` 通过。此证据仅覆盖清单和文档，非清除验收。

## 28. M46-05 清除验收（2026-12-21）

**清除完成，B03 仍阻塞。** 以 `cb965ad` 为基准的工作树，按 §27 逐项拆分，未整体回滚。`git diff --shortstat cb965ad -- src include`：40 个文件，+82/−6,413，净减 6,331 行（含原来只进测试的宿主代码），其中 17 个文件删除。`tests/` 单列：25 个文件，+106/−7,345。规模不代表正式能力完成度。

- [服务目标](../../CMakeLists.txt#L317)只编译[契约实现](../../src/host/host_service.cpp)。删除 `host_work`、`SqliteIntake`、专用比较与裁决、交接与补记、模型取件与查证、终结工具和时间线特例。[公开头](../../include/mira/managed_conversation.hpp)只保留一套服务契约；未接回旧服务，也没有在示例里另跑循环。
- [测试构建](../../tests/CMakeLists.txt)删除 `mira_turn_fixture`、`mira_chat_fixture`、旧整轮与到期派发接线。移除夹具独占的友元、送达凭据注入、完成旁路及策略中的旧头归属。保留 M45 协调、目标和周期计划、到期读取、通用记忆与存储。旧文件位置按提交固定，可用 `git show 提交:路径` 核对。
- 保留 Chat 同步/SSE 思考归一、逐次预算与同源重试、目录身份校验、工具发现及[五项基础工具](../../tests/m46/m46_basic_tools_test.cpp)。`exec` 无强制选路；版本、局部观察和条件提交仍在内部。[目录](../../src/tool/tool_catalog.cpp)的名称防碰撞不是工具注册或执行入口。

### 测试去向

撤下 14 项临时 CTest：公开收件、工作、关系、交付、文件及崩溃探针 6 项；M30/M37 旧进程与整轮 3 项；M40 旧准入、工具与受管 HTTP 3 项；M46 受限轮次和 M47 旧任务效果各 1 项。只验证已撤协议的断言不再维护。可分离的验证仍在现有组件内：

- [内部组件](../../tests/contract/internal_components_test.cpp)直接链接实际组件；[HTTP 探针](../../tests/m40/mcp_http_test.cpp)在 OpenSSL 下验证目录签名、清单篡改与签名篡改。
- [共用循环](../../tests/m3/m3_conversation_loop_test.cpp)核对工具事件条数、参数脱敏、操作号、副作用标记，以及缓冲事件不能充当耐久结算回执。`ToolExecuted` 是执行后记录，不保证崩溃窗口防重。删除旧意图分支后不宣称具备这个保证。
- [目标存储](../../tests/m30/m30_recurring_commitment_test.cpp)拒绝错误结算引用，真实事件上的明确决定重复结算仍只有一项。它不证明渠道送达。

| 待复验 | 回到真实链路的反例（均未通过正式验收） |
| --- | --- |
| B03 | 受理、重复与冲突、更正和交接排序、跨对象时间线、纯文本不发送、显式行动与目标、工具反馈、模型用量、重开与崩溃窗口 |
| B04 | 当下与到期任务使用真实目标；已领取后准备失败不悬空，效果不明只查原操作，取消和重开不重复执行 |
| B05 | 送达后只补记不重发；输入去重到期后仍能续办；统一历史与社会对象偏好检索 |

### 验证证据

Linux x86_64，GCC 13.3.0，CMake 3.28.3，Kairo 0.7.4，Debug，Mira 告警视为错误，Mbed TLS 3.6.7、OpenSSL 3.5.7 开启，PNG 关闭。模型和渠道未接生产环境。

1. `cmake --build build/debug -j9`，`ctest --test-dir build/debug -j4 --output-on-failure`。首次仅文档测试因旧链接失败；改为带版本的历史位置并补组件断言后，全量 **224/224** 通过，无跳过。[终端测试](../../tests/contract/host_entry_test.py)验证两种输入格式均拒绝启动，目录为空、标准输出为空。
2. `python3 tests/consumer/check_contract.py build/m46-05-linux 5`（复跑使用新目录）。完整和最小配置的源码子项目、空前缀安装消费、独立头编译与旧接口不可见检查均通过。[消费者](../../tests/consumer/main.cpp)核对 `UnsupportedCapability` 和无回调。整理局部命名与注释后，两配置的源码和安装消费者均重新构建运行通过。
3. `python3 tools/check_architecture.py .`（16 项存量，未刷新基线）、`python3 tools/check_platform_boundary.py .`、`python3 tools/check_docs.py .`、`git diff --name-only --diff-filter=M cb965ad -- '*.hpp' '*.cpp' | xargs clang-format --dry-run --Werror`（18.1.8）、`git diff --cached --check` 通过。源码与构建目标未再引用旧引擎；消费脚本保留 `TurnEngine` 不可见反例。

**未执行**：真实角色、任务和记忆尚未接线，Mira Maintainers 在 §2 依赖具备后按上表联验，不据此切换 Mirage。此次仅验证 Linux，Windows/Android 由 Mira Maintainers 在对应平台构建环境补跑。原 vLLM/Qwen 部署未接入，`MIRA-20261208-001` 仍 Open，按 §26 补跑。

# M46：B03 受限对话与能力收敛

> 状态：In Progress · 更新日期：2026-12-21 · 负责人：Mira Maintainers
>
> 所属：[实施总计划](mira-implementation-plan.md) · 前置：[M45](m45-runtime-coordination.md) 已完成 · 批次：B03
>
> 设计依据：[能力收敛](../design/capability-convergence.md)、[运行收敛](../design/runtime-convergence.md)、
> [分批实施与受限验证](../design/implementation-sequence.md) 及 [DEC-305](../decisions/DEC-305-capability-convergence.md)。

## 1. 目标与边界

M46 开始 B03：在 Mira 自身的唯一 `open + receive` 服务内，逐步验证一次受限对话的模型输出、
工具反馈、对外效果核权、渠道回执、必记和重开语义。当前只推进不依赖 Mirage 的 Core/模型协议切片，
不接入 Mirage，不维护旧入口、双入口、兼容层或回退版本。

**接入状态（2026-12-21 核对）**：[生产目标](../../CMakeLists.txt) `mira_memory_host` 已将
[公开服务](../../src/host/host_service.cpp)接至 [state_store 持久收件](../../src/storage/sqlite_intake.cpp)。
除收件、查证、关闭与重开外，[内部工作](../../src/host/host_work.cpp)可在明确授权后从原件生成私有草稿并提供进度；不交付、不派发业务任务。
[测试目标](../../tests/CMakeLists.txt#L3) `mira_turn_fixture` 才编译下述 `TurnEngine`；M46-02/03 的完成仅指内部行为，
不表示 B03 已退出。不可将同步整轮返回包装成可靠受理回执。

本阶段不把模型思考当作答复，不把协议别名修复误报为真实部署已复验；`MIRA-20261208-001`
的生产部署验证仍需原报告宿主配合，直到同步、SSE、思考开关、预览、用量与终态均有证据前保持 Open。

## 2. 工作项与退出条件

| 工作项 | 状态 | 交付及最低门槛 | 依据 |
| --- | --- | --- | --- |
| `M46-01` | Completed | Chat Completions 同步与 SSE 同时接受 `reasoning`、`reasoning_content`；按对象/流中首次非空别名锁定，只生成一个 `ThinkingPart`，共享既有思考预算；增加协议单测、API 文档和验证证据 | 能力收敛 §5、DEC-305、MIRA-20261208-001 |
| `M46-02` | Completed | 以内部 `TurnEngine::open + receive` 跑受限模型轮次，验证上下文、工具反馈、对外核权、渠道回执与终态证据；不接 Mirage | B03、S01/S03/S04/S10/S11 |
| `M46-03` | Completed | 已送达回执追加记忆 pending/written/not-written/uncertain 状态；重开只补记忆、不重发、不重跑模型或工具 | B02/B03、DEC-302/304 |
| `M46-04` | In Progress | 从公开服务验证持久受理、重开与原操作防重，核对五项基础工具、模型核算及 B03 场景；不得以内部测试替代 | B03、DEC-301/302/305 |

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

- [公开服务测试](../../tests/m46/m46_public_intake_test.cpp)：并发同件只产生一个受理号；同号改文、改址、改引用拒绝，跨渠道不合并。满载仍可查重，降限重开不删原件。96 KiB 预算下大件未获受理，重开查无原件后提高预算才受理。
- 授权拒绝与异常、写入排队后停等再查、授权期间并发关闭及回调内关闭、重复关闭、目录独占、错误部署、执行器停止后拒绝启动通过。未开放接管、工作查询或外部效果；不把拒绝接管算作接管成功。
- [终端进程](../../tests/contract/host_entry_test.py)：收到回执后强杀，重开同号返回同一受理号，改文拒绝；篡改原件后启动失败。[安装消费者](../../tests/consumer/main.cpp)从公开头验证收件、查证和关闭，不调用模型。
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

- [公开工作测试](../../tests/m46/m46_public_work_test.cpp)只接生产服务和受控 Provider。Kairo 有限池仅一槽：调用者放弃回执后仍从原件推理；模型阻塞时第二件仍能受理。重投不增加调用；仅思考、截断、超期、关闭后迟到均不形成草稿。交接前撤权、重开撤路由、工厂异常均未把正文交给模型；未交接原件可在条件恢复后重开接续。回调内关闭先返回 `Draining`，外部所有者完成回收。接管仍明确拒绝，未验证实际资源接管。
- [中断探针](../../tests/m46/work_crash_test.py)在 Provider 接手后、响应写回前退出进程。重开显示 `Recovering`，关闭报告保留同一操作号；下一件独立生成草稿并写入用量。旧库版本拒绝且不改写，篡改在途阶段及操作号也拒绝启动。
- [收件与权限](../../tests/m46/m46_public_intake_test.cpp)、[安装消费者](../../tests/consumer/main.cpp)验证 `progress` 的工作身份、权限和路由隔离；[终端进程](../../tests/contract/host_entry_test.py)仍不授予 `Infer`。无工具或渠道交付。
- `cmake --build build/debug -j8`、`ctest --test-dir build/debug -j4 --output-on-failure`：234/234 通过。`ctest --test-dir build/debug -R 'm46_(public|work_crash)' --repeat until-fail:10 --output-on-failure -j3`：三项各连续通过 10 次。`python3 tools/check_docs.py .`、`python3 tools/check_architecture.py .`、`git diff --check` 通过，未刷新基线。

**未验与后续**：M46-04 与 B03 仍在进行。用量留存不等于成本已结清；Mira Maintainers 下一步从同一原件补齐模型逐笔核算、未决操作核对，再验证更正与当前授权约束下的工具和答复交接、必记恢复与受理名额释放。真实 Qwen/vLLM（`MIRA-20261208-001` 仍为 Open）、生产渠道与 Mirage 联验须待受限端点、渠道及宿主接线就绪后由 Mira Maintainers 与原报告宿主补跑。Android 非本批宿主，待 Mirage 成熟后另行适配验证。

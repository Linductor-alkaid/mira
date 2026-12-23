# 能力收敛：谁能执行，如何知道已经执行过

> 状态：Accepted · 版本：1.5 · 更新日期：2026-12-21 · 负责人：Mira Maintainers
>
> 工作项：[M43-05](../plans/m43-convergence-plan.md) · 决策：[DEC-305](../decisions/DEC-305-capability-convergence.md)（M43 规划；实施进度见 §6）
>
> 已确认依据：[基线 I-03、I-04、T-01 至 T-05](product-requirements.md)、[能力与效果 §2–7](capability-effects.md)、[运行](runtime-convergence.md)、[任务](task-convergence.md)、[记忆](memory-convergence.md)

**假设 Mira 已经点了“发送”，随后权限被撤销，工具只返回了“拒绝”。换用另一工具再发一次是否安全？**
仅看返回值不能决定。现有两条对话路径都能使用 `ToolCatalog`，但目录解决的是发现和绑定。它不能说明哪次发送已经被渠道接手，
也不能证明上一笔模型请求没有消耗预算。保留工具、渠道、模型各自的协议，撤掉它们对同一件事的重复裁决。

## 1. 静态事实：从提案到真实动作

Mira `99fea7e6`，Mirage `b160389f`（下文宿主路径相对该仓）。只查已提交代码，不推定启用率。Mira 完整入口和 Mirage 普通轮次目前不同，见[入口差异 §1](conversation-cutover.md)。

### A. 目录已经共享，权限依据没有统一

- **完整入口。** [普通轮次 920–935](../../src/host/managed_conversation.cpp#L920)先取工具视图，再另注册社会工具。
  [取视图 59–110](../../src/host/managed_conversation_open.cpp#L59)支持共享目录或工厂，组合路由与宿主授权；未配时返回空注册表，仍可加入内部工具。
  [目录构造 166–230](../../src/tool/tool_catalog.cpp#L166)用局部注册表校验、激活、封存，留下活动快照与绑定。
  [合并及投影 232–295](../../src/tool/tool_catalog.cpp#L232)拒绝同名，按环境产生新注册表；`generation` 取模块数量，不是跨目录唯一版本。
  [发现与加载 56–100](../../src/model/tool_discovery.cpp#L56)有自己的控制工具。不能把某一页的可见名称当完整授权表。
- **Mirage 普通轮次。** `integration/mira/src/model_layer.cpp:1014–1017,1057–1071,1134` 按桌面条件、会话和配置组装并选择 Continuous。
  `integration/mira/src/desktop_atom_toolset.cpp:1780–1839` 也用 `project_tools`，另判完整访问、只读名单和别名冲突。
  [保留名 17–50](../../src/tool/tool_catalog.cpp#L17)与[托管名 23–39](../../src/model/model_tool.cpp#L23)包含旧 `memory_propose_preference` 或 `shell` 等名，但五个新内建名尚未全部纳入。
  直接把五个名字加入保留表而继续从宿主模块注册它们，会被[现有目录拒绝](../../src/tool/tool_catalog.cpp#L193)。
- **独立任务。** [M43-03 §1C](task-convergence.md)已决定撤 `task.submit`。`runtime/service/src/task_driver.cpp:548–624` 在动作前请求许可，确认中检查取消；若准入失败后等到恢复，只重做 `begin_operation`，到 `execute_action` 之间未再次调用这段 `authorize`。不能据此否认底层还有其他限制。

### B. MCP 是条件接线，摘要程序不执行工具

1. Mirage `apps/service/host.cpp:153–154,378–402` 显式配置清单与可信本地进程路径；`runtime/service/src/runtime_service.cpp:4684–4704` 在启动时按配置打开或报告错误。
   `integration/mira/src/mcp_deployment.cpp:107–194,201–215` 按构建能力、路径选择标准输入输出或 HTTP，发现后做签名准入，按模块、名称和只读等级授权；对话另看会话，流程另取名单，断开可撤销。不是无条件开放任意 MCP。
2. [标准输入输出 51–71、263–294](../../adapters/net/mcp_stdio_session.cpp#L51)涉及实际启动进程、Kairo worker 和发现；[HTTP 140–156](../../adapters/net/mcp_http_session.cpp#L140)也先发现。
   [字段读取 57–80](../../adapters/net/mcp_client_session.cpp#L57)取服务端提示，[风险转换 100–162](../../src/tool/tool_module_mcp.cpp#L100)允许上调而不允许下调风险。
   [校验信任 86–160](../../src/tool/tool_module_registry.cpp#L86)与签名不能证明已观察到实际全部副作用。这里未见源码阅读或隔离执行结论。
3. mira_mcp_digest 构建目标（`99fea7e6:CMakeLists.txt:556`）的 [main 44–70](../../examples/mcp_digest.cpp#L44)读本地列表，转换清单并输出待签摘要，不连接服务器、不给任务授权、不调工具。它是离线部署辅助，既不是产品的统一入口，也不构成第三方效果审查。

### C. 三种“重复”不能混用

| 所在环节 | 实际比较的内容及有效范围 |
| --- | --- |
| 同一模型响应 | [Chat 解码 778–821](../../src/model/model_dialect.cpp#L778)逐项映射工具。[提案 71–130](../../src/model/model_tool.cpp#L71)先逐个核对暴露身份，再按供应方调用号查重；重复分支只比较参数摘要，没有比较前后两个工具 ID。若两个已暴露的不同工具带同号和相同参数到达该分支，后者会被当作前者的副本，而非报告冲突。 |
| 同一注册表 | [执行器 130–182](../../src/model/tool_executor.cpp#L130)核对名称、版本与效果标志，普通路径在参数校验和调用前便插入 `dispatched_`。[对话 977–986](../../src/model/conversation_loop.cpp#L977)的 Continuous 路径跳过插入，靠单向遍历消费提案；[环境循环](../../src/model/agent_loop.cpp#L786)和[流程](../../src/workflow/workflow_runtime.cpp#L2127)走普通执行。另有 [MCP 集合 532–549](../../src/tool/tool_module_mcp.cpp#L532)，只在没有会话指针时启用；[目录转发 123–124](../../src/tool/tool_catalog.cpp#L123)恰好传入该指针。不能把两套集合算成必经的两重保障。 |
| 同一工作换路 | [提案 ID 41–52](../../src/model/model_tool.cpp#L41)含请求号、调用号、工具及参数摘要；[每次模型尝试 416–417](../../src/model/model_gateway.cpp#L416)生成新请求号。[流程 2169–2178](../../src/workflow/workflow_runtime.cpp#L2169)另按运行、步骤和尝试构造调用号。这些标识能定位一次提案，不能单独关联同一期工作的原始交付。 |

[原生与远端调用 117–162](../../src/tool/tool_catalog.cpp#L117)都在真实调用后再检查取消、权限和结果。相反，[动作派发 90–151](../../src/model/action_dispatcher.cpp#L90)在调用前记开始，异常或效果不明留证并尝试释放输入。
[对话交付 406–444](../../src/host/managed_conversation.cpp#L406)持锁跨越记录、发送和回执，保留未决；渠道 90–99（`99fea7e6:include/mira/managed_conversation.hpp:90`）没有独立查原操作的接口。
Mirage `runtime/service/src/runtime_service.cpp:666–714` 只处理跟进：比对有限列表内 ID 与内容，持久化后更新列表并发布事件，列表满时可移出旧项。不能推论所有渠道都可事后查询。

### D. 五项内建工具的实际边界

Mirage `apps/service/host.cpp:223,745–753,805–816` 有平台与配置限制，`exec` 默认关闭且启用要有工作区。这是旧实现记录，不是新版默认值。
`integration/mira/src/model_layer.cpp:749–770` 按会话保留至多 32 组观察。以下路径均在 Mirage，不能推广为跨平台保证。

| 路径 | 实际行为 |
| --- | --- |
| `integration/mira/src/basic_agent_toolset.cpp:289–315,374,465–475,502,537–556,572,603–618` | `read` 分范围和全文；`edit` 成功且 `applied` 就把新版记为全文；`write` 按全文与摘要选替换或新建。`record_window` 在结果交出前已更新记录。 |
| `platform/linux/src/linux_file_actions.cpp:1076–1079,1132–1136,1207–1237` | 单次唯一匹配只需看过修改范围，全部替换要全文；整写另查全文与当前版本。因此局部改后可以进入整写分支，不等于所有替换都会成功。 |
| `platform/linux/src/linux_file_actions.cpp:414–434,463–487` | 先对打开的目标做 `fstat`，再写临时文件，取消检查后重命名。新建用 `RENAME_NOREPLACE`，替换用 `renameat`。旧描述符检查不能证明提交时路径仍指向同一对象。 |
| `integration/mira/src/basic_agent_toolset.cpp:629–699` | 注册第四个工具 `exec`。授权调用的资源参数是命令字符串，实际请求另带工作目录；有超时、输出预留和取消。该工具集没有 `grep` 注册，不能把运行任意 shell 命令当成已实现的受限检索。 |

## 2. 静态事实与推断：模型请求和回包

### A. 同一模型源，两种请求；一次预留，多次尝试

- **事实。** Mirage `integration/mira/src/model_layer.cpp:695–702` 给配置的推理端点开启私网访问；`integration/mira/src/model_catalog.cpp:125–150` 另建列表请求、禁止重定向，未设置该许可。[默认值](../../include/mira/model_transport.hpp#L49)为关，[推理映射](../../src/model/model_provider.cpp#L69)来自 profile。
  [传输 793–852](../../adapters/net/socket_transport.cpp#L793)检查主机与解析地址，[1042–1048、1166–1184](../../adapters/net/socket_transport.cpp#L1042)限制跨源认证并重新处理重定向。推断：同源推理成功不能证明列表也能连通，不能通过全局开放私网来合并两条路径。
- **事实。** [网关 299–369](../../src/model/model_gateway.cpp#L299)按注册顺序筛选候选，取最大输入估计、首选模型价格，在循环前预留一次；[469–509](../../src/model/model_gateway.cpp#L469)逐次调用，成功按返回模型或首选模型结算。
  [重试判断 127–155](../../src/model/model_supervisor.cpp#L127)拒绝不明重发；[网关 603–640](../../src/model/model_gateway.cpp#L603)在 `GiveUp` 后又按可重试标志、错误类别、候选和时间判断是否切换，明确排除 `AmbiguousCompletion`，未在此要求证明未发或同源。
  只有多候选等条件满足才可能换路，未证实 Mirage 正在跨供应商重发。
- **推断，有可复核的账务反例。** [任务预留 97–132](../../src/model/model_budget.cpp#L97)返回累计 `next`，不是此次增量；[失败释放 631–640](../../src/model/model_gateway.cpp#L631)把该值交给[扣减 221–236](../../src/model/model_budget.cpp#L221)。若同一 Task 先因[缺用量](../../src/model/model_budget.cpp#L151)留有 1 次预留，再获准预留 1 次，第二次明确失败、无切换并走普通释放，扣掉的是 2，第一笔也消失。
  另有[已花金额 193–217](../../src/model/model_budget.cpp#L193)单独累计，前述预留上限比较只看预留，不能证明累计支出受控。此反例针对 Task 账户；[Continuous 476–489](../../src/model/conversation_loop.cpp#L476)使用逐请求预算，不能将反例写成已发生的 Mirage 账单事故。

### B. `MIRA-20261208-001` 仍为 Open

宿主反馈基于 `3cfe2a2`；下表是对 `99fea7e6` 的静态复核，不是对原部署的复现。取其最小条件：合法单选择响应，`content:null`、`reasoning` 非空、`finish_reason:length`，无拒答及工具。反馈的 `reasoning_tokens:64` 是用量，不是正文。

| 路径 | 当前结果与证据 |
| --- | --- |
| 同步 | [728–774](../../src/model/model_dialect.cpp#L728)先标记输出截断，但 `null` 不生成正文，只找 `reasoning_content`。因此无输出时在 [825–829](../../src/model/model_dialect.cpp#L825)直接报 `ProtocolViolation`，尚未返回该响应及用量。不能把这条路径写成必然进入空答复恢复。 |
| 对应的合法 SSE（含结束标记） | [105–116](../../src/model/model_chat_sse.cpp#L105)丢失 `delta.reasoning`，独立预览也收不到它。[175–207](../../src/model/model_chat_sse.cpp#L175)重组时却给 `content` 写入空字符串，同步解码会产生空文本项。[决策解析 354–356](../../src/model/model_schema.cpp#L354)先判截断；若进入[对话 828–896](../../src/model/conversation_loop.cpp#L828)，走专用续写预算而非[普通空答复反馈 1113–1146](../../src/model/conversation_loop.cpp#L1113)。缺 `[DONE]` 另报完成不明。 |
| 限额 | [思考上限](../../src/model/model_dialect_internal.hpp#L14)和[默认流累积](../../src/internal/mira/model_sse.hpp#L78)为 4 MiB。但[同步 690](../../src/model/model_dialect.cpp#L690)和[流事件 52](../../src/model/model_chat_sse.cpp#L52)均用[默认 JSON 限制](../../include/mira/json.hpp#L159)：文档 4 MiB、单串 1 MiB；[字符串解析 185–195](../../src/support/json.cpp#L185)在识别结束引号前就查上限。流合并后还要再解析一次。不能承诺 4 MiB 思考可端到端通过。 |

**推断。** 只改同步解析无法找回已被流解析丢弃的字段；只改流也不能修同步。两者都修后，思考仍不是答案。原环境开关 `extra_body.chat_template_kwargs.enable_thinking=false` 只是临时规避，不是所有部署的前提。

## 3. 裁撤决定与影响

选取 Mira **21 个实现单元，9,344 物理行**（含空行和注释），见[去重清单](../plans/m43-convergence-plan.md)。不等于可删规模。前四组、流程、JSON 基础实现、示例和宿主只交叉引用，不累加。置信度指处置把握，风险指误改损害。

| 判断与依据 | 涉及行数 | 先决条件及可观察影响 | 置信度／风险 |
| --- | ---: | --- | --- |
| §1A MERGE 目录与授权投影，KEEP 绑定、冲突和按需加载 | 2,671；Mirage 视图片段 60 | 宿主只提供真实资源许可和限制，不再独立决定哪个角色能执行。保留跨页别名拒绝和变更失效；仅删除过滤会扩大权限 | 高／高 |
| §1B KEEP 两种传输和来源核验，DEFER 外部效果审查方式 | 1,595；离线示例另 70 | 取消会话名单作为充分准入条件。未知工具不可自动使用；签名和摘要仅证清单，不替代效果审查。离线辅助的安装范围交 M43-07 评议 | 高／高 |
| §1C SIMPLIFY 响应内去重，REMOVE 两套局部派发集合的防重职责 | 657；MCP 部分已计上行 | 只有完全相同的调用可折叠。原操作可查、单次交接、在途回收就绪后再撤旧集合；提前撤可能重复执行 | 中／高 |
| §1A、C MERGE 交接核权，KEEP 交付证据 | Mirage 驱动 77、跟进 49；Mira 入口已计 01 | 撤暂停前旧许可的复用和宿主列表作最终依据的做法。无可信交接则不开放对应副作用；无事后查证可能长期未决 | 高／高 |
| §1D REMOVE 宿主会话观察与四工具语义，KEEP 受限平台操作 | Mirage 工具集 749；Linux 提交片段 74 | 五项归 Mira，补受限 `grep`。不再靠局部改写获得整写资格；不能保证目标版本时不使用专用覆盖；命令选路独立 | 高／高 |
| §2A MERGE 同源许可，KEEP 独立请求协议 | 1,713 | 列表与推理不再各配权限；临时来源不继承许可或凭据。保留逐跳检查、可选加密传输和列表更严的限制 | 高／高 |
| §2A REMOVE 隐式候选切换，MERGE 逐次预留和实际消耗 | 1,110 | 失去仅凭注册顺序自动换模型的行为；保留明确用途选模及有依据的有限重试。避免失败释放其他尝试的预留 | 中／高 |
| §2B MERGE 两键选择，KEEP 协议与预览边界 | 1,598 | 同步及 SSE 不再静默丢失别名；不改变其他方言、正文语义或通用 JSON 限制。误合并会重复预览或误报成功 | 高／中 |

**UNKNOWN。** 上述范围内的外部工具真实行为、渠道查证期限、Linux 以外的条件提交能力、多候选部署和原反馈的完整线包均未知（低置信／高影响）。实施前由 Mira Maintainers 与 Mirage 集成者逐适配器核实；原报告宿主提供脱敏响应与配置。没有证据不声称旧路径已停用、新版已安全或原事故已复现。

## 4. 替代顺序与职责

1. **先保留操作事实。** 行动有关联任务时，由任务推进指出工作与期次。能力执行按[已冻结交接规则](capability-effects.md)保存原操作、目标、参数版本和额度，先可靠准备，再与运行协调的更正、撤权、接管排先后。适配器短时接手与消费资格同一步，不能持锁等网络。确定未发且尝试结束才可重判；未决阻止同一效果，不冻结无关工作。按 [DEC-317](../decisions/DEC-317-role-context-and-action.md)，对外行动由对外角色明确发起，模型文本不触发发送。实际行动按原操作必记，迟到结果只补证。
2. **统一工具与观察。** 能力执行核对工具来源、版本、资源和实际效果。可信内建与 Mirage 自研按上下文注册；转交的第三方仍需完整审查，记录可用、不可用、待核和依据。连接、进程启动先查资源许可。把五项名称和别名保留、内部注册及撤宿主注册放在同一新版中；按工作权限、对象、版本记录实际交付范围。跨页无缺口才能合并，改后不推定全文。按 [DEC-309](../decisions/DEC-309-basic-tool-choice.md) 默认提供可用的命令能力，不拦截等价操作，工作目录和真实资源仍由适配器核对。
3. **模型只保留一个重试决定。** 按用途选定获准来源，仅在确定未发且权限、预算允许时有限重试，不因尚有候选便重发。每次尝试分别记录预留增量、已知支出、估计和未知；核对实际来源价格及累计余量。失败只释放本次可证未用部分，无法确认额度时暂停新尝试，不另建宿主账本。
4. **协议只共享选键规则。** [对象保序](../../include/mira/json.hpp#L27)，[解析按收到顺序插入](../../src/support/json.cpp#L131)。同一响应首个非空字符串锁定键，流跨事件保持选择。镜像不再计入思考预算，但原始输入仍计传输和 JSON 限额。保留[独立预览](../../src/model/model_provider.cpp#L249)，不把思考当正文、可信历史或交付。实施时同步改[现行 API 说明](../api/model-agent-loop.md#L871)。

运行协调持有 Kairo 句柄，有限核验走 `submit_auto` 并消费结果，长期阻塞用可唤醒 worker，连续输入走实时或低延迟路径。背压、拒绝、超时、异常和取消按所处阶段报告；先停生产、协作取消、回收控制与 worker、结清有限任务，再由外部非 worker 所有者关闭。诊断不留凭据、原始思考、敏感参数或正文，回放不执行真实动作或计费请求。

## 5. 受限验收方案（M43 冻结）

获实施授权后，先在 `open` 前隔离对象、渠道、数据、工具和设备。Mira Maintainers 从 `open + receive` 接可控适配器验证，再与 Mirage 集成者联验新版。失败停相关操作、修新版并复跑，不接旧版。以下测试是阅读起点，不是通过证据。

| 参照与输入 | 核对标准 |
| --- | --- |
| [目录](../../tests/m40/tool_catalog_test.cpp)、[MCP](../../tests/m40/mcp_catalog_test.cpp)、[提案](../../tests/m3/m3_tool_test.cpp#L112)：跨页别名、同号不同工具同参、只读自述、重新连接 | 冲突整批拒绝，完全重复仅一次；同名不继承资格。无许可零进程启动，只有签名和自述零业务调用；HTTP 与获准标准输入输出分别测 |
| [受管工具](../../tests/m40/managed_tools_test.cpp)：确认或暂停中撤权，交接前后更正，已执行后拒绝返回，丢回执后由子任务或流程重提 | 先撤权零接手；后撤权不泄露正文、不丢实际效果。核对适配器实际接手次数、送达依据与必记事项，不数成功返回。未决不重发，重复回执只结算一次 |
| §1D 宿主路径：局部读改、同版分段有缺口、完整分段、换路径目标、并发改写、新建冲突、同命令换目录 | 局部改不能整写；仅完整同版且有许可才可能替换。目标无法保证不变时拒绝；`grep` 不授予全文，`exec` 默认可直接替代，换目录核对实际资源 |
| [网关](../../tests/m3/m3_gateway_test.cpp)、[预算](../../tests/m3/m3_supervisor_budget_test.cpp#L197)、[传输](../../tests/m3/m3_transport_test.cpp)：同源列表和推理、临时地址、跳转、第一笔未明第二笔失败、不同价候选 | 授权和凭据不扩散；不按注册顺序换源。若余量允许第二笔，失败后第一笔仍在；否则根本不发第二笔。已花与预留不能重复花用 |
| [同步](../../tests/m3/m3_dialect_test.cpp)、[SSE](../../tests/m3/m3_sse_test.cpp)、[预览](../../tests/m3/m3_thinking_preview_test.cpp)：两键单独、互换、空值先到；跨块 `reasoning:A`、镜像 `reasoning_content:AB`、`reasoning:B` | 结果只有一个 `ThinkingPart`，示例为 `AB`；独立预览无镜像。分别在选键累积层测 4 MiB 和多一字节（超限 `ProtocolViolation`），在线路层另测单串、整包、流事件与预览上限，不能放宽通用限制使测试通过 |
| [截断](../../tests/m3/m3_conversation_truncation_test.cpp)：反馈样本、空正文正常结束、合法工具调用、半包断流 | 原样本识别思考且报告截断无答复，非截断空答另报。完整提案按工具调用处理，残缺提案零执行。原报告宿主在对应部署分别复验同步与流式、开关两态，核对用量与状态后再评是否关闭台账 |

## 6. 实施边界（2026-12-21）

按 [DEC-321](../decisions/DEC-321-real-service-dependencies.md) 区分独立能力与临时装配：保留协议、逐次核算、工具身份校验和五项基础能力。以下涉及公开工作、专库和交接钩子的内容仅记录待撤实现，不能作为 B03 验收或后续接口依据。

§1–2 的行号与反例描述审查时的版本，不是现行网关行为。[M46](../plans/m46-conversation-capability.md) 中，
[同步解码](../../src/model/model_dialect.cpp#L684)与 [SSE](../../src/model/model_chat_sse.cpp#L112) 共用思考别名选择与计量，选键层和线路限制已分别离线验证；[网关](../../src/model/model_gateway.cpp)改为只用指定来源，按每次实际尝试向
[账本](../../src/model/model_budget.cpp)取增量和新请求号。只有本次未写出的肯定证据才可释放失败预留，
仅监督器能批准有限同源重试。写后无响应不与已响应但缺用量混为一类：前者还需要查证是否完成，后者只缺核算依据。

[公开工作](../../src/host/host_work.cpp)对每次推理只允许一次交接。实际操作、请求、来源摘要和预留与原件绑定，
不再用空追踪推定未发；未知金额保留空值。重开不重发未决操作，也不能借此确认供应商账单。
[第四切片](../plans/m46-conversation-capability.md)在重开扫描内按独立许可核对原操作，只认相同来源摘要和尝试号的终局凭据。已响应但没有用量的不是未决交接，不在扫描范围。来源目录联验、真实供应商查证、工具交接和渠道交付不在本切片，§5 不作为整体验收通过的声明。

[第五切片](../plans/m46-conversation-capability.md)把模型操作的最后交接定在受信适配器同步取件时。`Reasoning` 仅证明准备已持久化。写者在同范围新件写入前撤下资格，服务关闭也阻断后续取件；两者都与取件共用短锁，不在锁内调用授权、存储或模型。重开按受理顺序和范围恢复限制，不恢复可取资格。旧操作已交接则仍须保留实际结果或未决证据。只验证同认证来源、同渠道的未分类输入；不推断业务关联或对外发送资格。

[第六切片](../plans/m46-conversation-capability.md)只收紧工具身份。公开 `open` 在打开库前检查整批宿主声明，当时只允许空清单，现按 [DEC-319](../decisions/DEC-319-environment-tools.md) 接受宿主定义的通信工具。原生、MCP、合并目录和离线摘要在过滤或分页前核对保留名与别名；内部注册和模型请求也不能让两个工具共用一个展示名或 ID。返回时仍精确匹配原名和 ID，同一响应内同号跨工具整批拒绝。名称检查不代替效果审查、观察凭据或执行许可；五项能力仍须在同一新版内完成内部装配和宿主切换后再对外启用。

[第七切片](../plans/m46-conversation-capability.md)按 [DEC-309](../decisions/DEC-309-basic-tool-choice.md) 在内部对话循环验证了五项工具。例：平台能执行命令但不能提供文件快照时，Mira 仍可直接用 `exec` 改文件。平台同时提供快照和条件提交时，Mira 还可选用 `read`、`grep`、`edit` 和 `write`，无需用命令重写检索、分页和替换逻辑。

- [平台操作](../../src/internal/mira/basic_tools.hpp)在任务视图发布前一次装配。命令能力与文件能力独立；只有快照、没有条件提交时，文件工具仅提供读取与搜索。五项工具与已获准模块共享注册表。超出模型容量时，[发现与加载](../../src/model/tool_discovery.cpp)也适用于只有基础工具的目录。
- [文件操作](../../src/tool/basic_tools.cpp)首批只处理不超过 1 MiB 的 UTF-8 单文件快照。命令输出和单页读取最多 8192 字节，字面检索每页至多 32 个命中，每个预览至多 192 字节，未读完可按字节偏移继续。模型提交参数另受[工具桥](../../src/internal/mira/model_tool.hpp)的 256 KiB 上限约束，不能据快照上限推定一次可写入 1 MiB。这些是本次实现的反馈边界，不是跨平台性能承诺。
- [对话循环](../../src/model/conversation_loop.cpp)在获准的模型调用返回后，按工具身份、采样号和完整结果摘要核对原生读取结果。每个工作视图只保留至多 256 段已确认的对象、版本与范围，不留快照副本。范围被淘汰后可以重读。局部编辑不会扩展可写范围，命令改动由平台返回的新版本反映。平台在实际提交时须原子核对预期版本或确认目标仍不存在。

[第八切片](../decisions/DEC-310-command-handoff.md)将命令接入唯一公开服务。首笔推理可以直接答复，也可以经同一工具注册表提出一次 `exec`，然后把退出结果作为原生工具反馈交给同源模型。两笔推理各有独立操作号、请求号和用量。没有适配能力、路由授权或模型工具能力时，仍可单轮起草。

[收件写者](../../src/storage/sqlite_intake.cpp)在原件中只维护一笔当前操作。`Reasoning → Acting → Reasoning` 每次换号时，把前一笔操作号与结算证据追加到 `prior`，与新准备及校验值一起提交。第八切片的命令路径至多两条 `prior`，参与重开完整性检查。只有首次模型未接手才允许 `Paused`。每次准备核对新件，每次取件都与新件和关闭排序。平台未决保留为 `Acting`，对外显示 `Recovering`，不进入模型查证扫描。若命令已经返回而反馈尚未持久准备就掉电，仍按命令未决处理。服务不重发同件，不能由此推断跨输入业务防重或平台效果已验证。

[第九切片](../decisions/DEC-311-file-handoff.md)复用同一循环及收件库。以读后覆盖为例：`Reasoning → Observing → Reasoning → Observing → Acting → Reasoning`。第一次快照供模型阅读，第二次只核对当前对象和版本，并不增加模型已读范围。平台还必须在实际提交时原子比较。预检与提交分配不同操作号，通过提案号关联。提交前出现更正或关闭，仍能阻止交接。快照中断后原工作显示 `Failed`，不重读、不作为效果查单；提交不明与命令不明同样保留原号。

有文件工具时，受限工作至多九笔推理、八次工具（含发现及加载），其中至多一次命令。每次工具至多一笔快照和一笔提交，故至多 25 笔操作、24 条 `prior`。本地工具反馈可以直接从 `Reasoning` 进入下一笔 `Reasoning`；同批工具也可连续准备平台操作。每次反馈取件重验本件已使用的平台许可、推理许可和模型源，不能只验最后一个工具。

验证使用受控适配器，未启动真实命令，未确认真实文件系统的提交原子性或量得推理成本下降。

[环境工具](../decisions/DEC-319-environment-tools.md)由宿主按具体环境提供，或由 Mira 自建。一个渠道能执行动作，并不能推导出模型应看到什么工具。当前只接通受信宿主定义的文本交付：工具与五项基础工具共用注册表、发现、加载和提案校验，按本次注册身份交接，不按名称猜测行为。Mira 自建和第三方工具验证尚未接入。见[公开契约](../api/managed-conversation.md#答复交接与查证)。

[统一交往时序](../decisions/DEC-320-external-order.md)只接入普通对外轮次。收件库持有来信和已确认交付的原始事实，宿主不建会话，网关不保存第二份历史。关系判断和按需裁决只接收各自的候选与必要信息；此后每个普通轮次取一次有界快照。网关保留本件及原生工具往返，将其余交往作为可舍弃的历史数据按最近优先选择，再按原始次序装配。本件可以早于其他已受理的来信。见[公开契约](../api/managed-conversation.md#授权进度与重开)。

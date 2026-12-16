# M40 统一工具接入

> 状态：In Progress
> 负责人：Mira Maintainers
> 所属计划：[实施总计划](mira-implementation-plan.md)
> 更新日期：2026-12-16
> 依据：[DEC-293](../decisions/DEC-293-unified-tool-access.md)、[工具模块设计](../design/tool_module_design.md)

## 范围和退出条件

依赖 M7、M35、M37，先交付原生工具统一接入，随后交付跨 Loop 发现与 MCP 客户端。M38 消费工具引用。
平台驱动和远端服务实现不在范围内。重复授权、撤权竞态和工具覆盖是主要风险。各项矩阵通过且 Mirage 完成迁移后退出。

- [x] M40-01 确定工具来源与决策边界，校验索引和文档。
- [x] M40-02 原生模块从清单准入到可执行视图，验证信任、环境、身份、冲突、权限和预算。
- [x] M40-03 统一入口调用外部工具，验证内建能力共存、撤权、重投与关闭。
- [ ] M40-04 Mirage 隔离联验，迁移现有宿主工具并验证平台授权、观察和验证行为。
  - [x] M40-04c 受管任务按轮创建工具目录，验证重投、资源释放、授权、保留名和桌面观察隔离。
  - [x] M40-04d 组合已准入的共享目录和当轮目录，验证跨轮配额、连接撤销、冲突及观察隔离。
  - [x] M40-04e 流式协议恢复由 Mira 统一判断，验证预算、错误分类和工具防重放。
  - [x] M40-04f 受管单轮执行和工具投影接入 Mirage 生产任务，验证观察、授权、回执及历史。
  - [x] M40-04g 联验 Mirage 产品消息身份、回执查询和进程中断后的工具防重放。
  - [x] M40-04h 收回受管入口的会话身份，验证同一实例的多主体交替输入、重启、授权及隔离，联验 Mirage。
  - [x] M40-04i 单环境嵌入由 Runtime 绑定环境并分配执行会话，验证任务接纳、接管和 Mirage 生产调用。
  - [x] M40-04j 受管入口将已结算的单轮任务移出路由表，验证连续超过 64 轮、重启、去重和记忆隔离。
  - [x] M40-04k 由 Mira 为已授权的产品历史选择本轮相关上下文，联验 Mirage 跨话题与较早中文追问。
  - [x] M40-04l 联验默认输入下 stdio 工具在途关停、宿主异常退出、恢复回执与重投次数。
  - [ ] M40-04m 受管入口核对同一消息 ID 的原始正文，验证工具防重放、冲突、重启和旧记录。
- [x] M40-05 对话、环境、Workflow 和子任务按任务发现工具，验证大目录预算、主体隔离和恢复。
  - [x] M40-05a 全目录投影与原生、MCP 超过 64 项的实际调用。
  - [x] M40-05b 对话与环境 Loop 按模型预算分页发现、加载和重新授权。
  - [x] M40-05c 子任务独立授权与 Workflow 引用、恢复验证。
- [x] M40-06a 外部 MCP 会话经签名准入后与原生工具共同投影，验证授权、离线失效和调度。
- [x] M40-06 MCP 配置、实际传输与调度，验证 stdio、Streamable HTTP、服务离线、取消、重连和关闭。
  - [x] M40-06b 使用网络适配器与独立 MCP 服务进程验证初始化、分页、JSON 和有限 SSE 调用、撤权、断线、取消、重连及关闭。
  - [x] M40-06c 提供固定公钥的 Ed25519 清单验签，验证真实签名、清单篡改和受管 HTTP 调用。
  - [x] M40-06d 离线生成已审核工具清单的待签摘要，在 Mirage 真实服务验证签名与授权。
  - [x] M40-06e 提取公用协议，实现 Linux stdio 子进程传输并在 Mirage 验证独立启动许可及签名授权。
  - [x] M40-06f 有界续传已开始的 HTTP SSE 回复，验证原调用不重放、错代、游标与取消。
  - [x] M40-06g 自动监听声明清单变更的 HTTP 服务，验证空闲撤销、并发调用和关闭。
- [x] M40-07 工具经验及 Workflow 引用验证，覆盖版本变化、失败和替代工具。
  - [x] M40-07a Workflow 恢复和替代工具复核，验证换版、撤权、风险变化及补丁。
  - [x] M40-07b 使用 SQLite 重建运行时，验证跨次失败与替代工具恢复经验、脱敏和撤权。

## 验收记录

2026-12-15，M40-01。基线 `bbc0be5`，核对受管入口、M7 模块及 Mirage `94da138` 的实际注册点。
`python3 tools/check_docs.py .` 校验链接和索引。

2026-12-15，M40-02，Linux Debug，`ctest --test-dir build/debug -R 'mira_tool_catalog|mira_m3_tool_executor|mira_m7_tool_module_exposure'` 3/3 通过。
覆盖拒绝未信任来源、实现缺失、重复名称、缺失环境能力、保留投影身份、撤权、参数拒绝、取消、重复操作、异常、结果约束和释放调用额度。

2026-12-15，M40-03，Linux Debug，`ctest --test-dir build/debug -R 'mira_managed_(tools|conversation)_test'` 2/2 通过。
受管入口使用脚本模型及实际事件和存储服务。两次独立输入共四次生成，第一次工具成功并回传结果，重投不重做，第二次在模型响应期间撤权，未进入实现且下一次请求不暴露。覆盖启动冲突和关闭释放。

2026-12-15，M40-04 第一批，Mira `77e9e7a` Linux Debug 240/240 通过，架构、平台边界、SBOM 和文档检查通过。
Mirage `e47e2c6` 接入 `mirage.basic`，另用 `managed_desktop_tools_test` 从受管入口读取真实文件，标记出现在下次模型输入，重投未重复读取。只读视图拒绝完整权限轮的写提案，平台未收到调用。隔离系统 Portal 自动激活后，私有 Xvfb 和 D-Bus 全量 140/140 通过。剩余桌面原子工具和生产受管入口由 Mirage 维护者在 M15-29 生命周期接线后补验。

2026-12-15，M40-06a，Linux Debug，`ctest --test-dir build/debug -R 'mira_(mcp_catalog|managed_tools|tool_catalog|m7_tool_module_mcp|m3_tool_executor)_test'` 5/5 通过。
模拟验签器和传输覆盖缺少信任、拒签、名称冲突、跨视图并发限制和操作去重、提交前取消、断线及迟到结果丢弃。
受管入口三次输入共六次生成，撤销原生工具后仍能调用获授权的远端工具，重投不重复执行。未验证真实网络与进程，
由 Mira Maintainers 在 M40-06 完成客户端适配后补验 stdio 和 Streamable HTTP。

2026-12-15，Mira `9ecc7c8`，`cmake --build build/debug -j7`、`ctest --test-dir build/debug -j6 --output-on-failure` 全量 241/241 通过。架构、平台边界、SBOM、文档检查通过。
Mirage `1bfa7f3` 核对依赖锁和嵌套版本后，Linux Debug 私有桌面回归 140/140 通过，不含 native frontend。
Mirage `9a3955d` 的 `tests/manual/unified_conversation_acceptance.py` 使用真实服务和回环模型，在同一会话切换权限。
默认轮收到写入拒绝且文件未创建，只读轮模型收到临时文件内容，关闭桌面访问后无基础工具。该服务验证的是原生模块，
MCP 使用 Mira 内模拟传输验收。M40-04 的生产受管入口迁移和 M40-06 的客户端联验仍待完成。

2026-12-15，M40-05a Linux Debug。`mira_tool_catalog_test`、`mira_mcp_catalog_test`、`mira_m7_tool_module_exposure_test` 3/3 通过。原生和模拟 MCP 各以 65 项的单模块验证授权后调用、控制名冲突和断线，M7 单请求投影仍保留默认预算。

2026-12-15，M40-05b Linux Debug。`mira_loop_discovery_test`、`mira_m3_tool_selection_test`、`mira_m35_subagent_tools_test`、`mira_managed_tools_test` 4/4 通过。连续对话和模拟环境各六次生成，140 项目录、模型上限 4 项，覆盖保留内建、分页和查询、加载被拒绝、按名加载、撤权丢弃结果、后续请求移除及共享视图无控制项残留。

2026-12-15，M40-05c 子任务部分。Linux Debug 重跑 M40-05b 四项测试 4/4 通过。140 项目录的子任务实际加载和调用保留 ID、规格摘要，拒绝写工具、隐藏项和额外内建项，原有副作用验证仍通过。

2026-12-15，M40-05c Workflow 部分。Linux Debug `mira_workflow_catalog_test` 通过。140 项目录上，v1.1 `toolref:gate` 在已暂停的只读步骤恢复时重新解析，授权有效时重做并完成，撤权时失败且实现只进入过一次，拒绝新建运行。验证范围是进程内暂停恢复，未主张跨进程恢复加载状态。

2026-12-15，M40-05b 小预算补验。Mirage 受管入口的 7 个内建工具超过 4 个可用槽位。将内建工具纳入按需发现后，Linux Debug M40-05b 四项测试 4/4 通过。新增 3 槽测试按原始 ID 加载并调用 `wait`，同一 Loop 下一任务重新选择。

2026-12-15，M40-05 全量验收。Mira `136d5b3` Linux Debug 构建后 `ctest --test-dir build/debug -j6 --output-on-failure` 243/243 通过。文档、架构、平台边界、SBOM 检查通过。
Mirage `0968c39` 关闭依赖抓取并核验依赖锁，在隔离 HOME、XDG、Xvfb、Openbox 和 D-Bus 下 Linux Debug 140/140 通过。受管入口的 18 项检查覆盖 64、10、4 个工具槽位，每档重投后仅一次真实文件读取，观察和结果均回到会话。
`tests/manual/unified_conversation_acceptance.py` 使用真实 Mirage 服务与回环模型，三种权限下均完整接收 19 页长文，重启恢复、只读访问和拒绝写入通过。生产 ModelLayer 仍使用逐轮执行视图，Mirage 维护者在 M15-29 接线后补验桌面动作、观察与验证，Windows 和 native frontend 待对应环境补跑。MCP 仍由 Mira Maintainers 在 M40-06 接入真实传输后补验。

2026-12-15，M40-04 第二批，Mirage `ef4b3c7` 对接 Mira `136d5b3`，窗口、应用、视觉、OCR、受控输入和验证随基础工具一次准入。
只读视图拒绝带 `interaction` 的截图请求，未进入平台授权。Linux Debug 私有桌面 140/140 通过。真实服务和托盘配回环模型，三档权限、19 页长文、重启恢复、X11 客户端激活和动作回执与焦点复核通过。

2026-12-15，M40-04c，Linux Debug `mira_managed_tools_test` 与 `mira_managed_conversation_test` 2/2 通过。覆盖共享目录、按任务工厂、当轮状态释放、重投去重、路由撤权、工厂异常、空结果和保留名冲突。桌面跨轮观察待 Mirage M15-29c 联验。

2026-12-15，M40-04c `5b39186` 全量 Linux Debug 243/243，架构、平台边界、SBOM 和文档检查通过。Mirage `cea29f6` 按任务构造桌面目录，`managed_desktop_tools_test` 的 36 项检查通过。跨轮旧观察未进入平台授权和输入，新观察作用域更新，重投不重复创建资源。
Mirage 私有桌面 Linux Debug 140/140，真实服务三档权限 19 页长文与重启恢复、真实托盘权限与 X11 窗口激活验证通过。生产入口仍由 `ModelLayer` 装配 `ConversationLoop`。Mirage 维护者在 M15-29 迁移后补验受管生产生命周期，Windows、native frontend 和 AT-SPI 待对应环境补验。

2026-12-15，M40-06b 前置修复。HTTP 队列在两次加锁之间可能已经关闭或达到容量。将检查和入队合并到同一临界区，取消探针仍在锁外。Linux Debug `mira_m3_transport_test` 通过，新增准入中关闭的确定性回归，确认没有遗留请求。

2026-12-15，M40-06b 队列取消。单个 kairo I/O worker 占用期间，排队中的取消与超时请求均可在派发前退出，队列为空且未写出。worker 取出任务和 TLS 写入前也检查取消及期限。Linux Debug `mira_m3_transport_test` 通过。

2026-12-15，M40-06b。Linux Debug `ctest --test-dir build/debug -R 'mira_(mcp_http_process|mcp_catalog|managed_tools|m7_tool_module_mcp)_test'` 4/4 通过。独立 Python 回环服务确认初始化、两页发现、重新验签、按实参授权、JSON 和有限 SSE、敏感元数据过滤、两类远端错误、取消与超时、会话删除及无状态连接。断线、404、ID 错配、清单变化撤销旧视图，同端点重连分配新 ID，之前的工具请求只发送一次。另覆盖重定向拒绝、异常注解、重复游标、版本和令牌错误。使用模拟签名验证器，未验证生产凭据、真实第三方服务或跨平台互通。Mira Maintainers 在部署配置及目标环境到位后补验。独立 GET 订阅、续传和 stdio 未实现，M40-06 保持开放。

2026-12-15，首轮全量 243/244，`mira_m3_connection_policy_test` 检出同时关闭和取消时错误优先级倒置。保留锁外探针，锁内按停机、队列容量、取消顺序拒绝。未修改原断言，连接策略及 MCP 进程测试复跑 2/2 通过。

2026-12-15，Mira `b787f75` 全量 244/244 通过。补充 `mira_managed_mcp_http_test`，复用原受管入口和脚本模型，将模拟传输替换为回环 HTTP。原生工具成功及撤权后，第三次输入发起远端调用，第六次模型请求收到 `remote` 结果。重投未调用模型，独立服务只收到一次 `tools/call`，关闭收到一次 DELETE。受管工具、HTTP 传输和受管 HTTP 联验 3/3 通过。

2026-12-15，Mira `5edfc81` Linux Debug 构建和全量 245/245 通过，架构、平台边界、SBOM 与文档检查通过。Mirage `96ee71b` 锁定相同运行时代码 `b787f75`，后续 Mira 变更仅涉及测试和文档。私有桌面全量 140/140，真实服务三档权限各 19 页、托盘权限切换及窗口激活通过。宿主生产使用原生模块，未配置外部 MCP 服务。

2026-12-15，M40-04d Mira 侧。Linux Debug `mira_mcp_catalog_test`、`mira_managed_tools_test` 和 `mira_managed_mcp_http_test` 3/3 通过。不同组合顺序保持身份，拒绝名称和模块冲突，声明冲突按全集协商，视图授权独立。两份组合中的同一远端模块共享并发限制，撤销同时生效。受管入口三次独立装配只建立一次 HTTP 会话，重投不重复装配。

2026-12-15，M40-04d `f3214f7`。Linux Debug 245/245，架构、平台边界、SBOM、文档检查通过。Mirage `86b7eef` 组合会话文件目录和任务桌面目录，43 项检查通过。撤权后不再投影 `read`，窗口工具身份稳定，旧观察未进入平台授权。私有桌面 140/140，真实服务三档权限各 19 页、托盘权限及窗口激活通过。生产受管迁移仍由 Mirage 维护者在 M15-29 接线后补验。

2026-12-15，M40-06c 局部验收。Linux Debug OpenSSL 3.0.13，`mira_openssl_module_verifier_test`、`mira_managed_tools_test` 和 `mira_managed_mcp_http_test` 3/3 通过。独立离线签名覆盖两页工具，受管 HTTP 会话只使用固定公钥。描述变更、错误公钥、未知签名者、错误算法、签名和摘要篡改、非规范 Base64 均被拒绝。测试私钥未持久化。

2026-12-15，M40-06c `1568f7c`。Linux Debug 全量 246/246，格式（545 个文件）、架构、平台边界、SBOM 及文档检查通过。Mirage `0967f65`、`2eb13ad` 以 C++ 部署目录接入生产 `ModelLayer`，脚本模型与模拟桌面联验 47 项检查通过。独立 HTTP 服务返回两页签名覆盖的清单，只收到一次调用和一次会话删除。覆盖会话授权、撤权、断连、名称冒用及只读隔离。
Mirage Linux Debug 私有桌面全量 141/141 通过。真实服务三档权限各 19 页、真实托盘权限与窗口激活通过，使用原生工具和回环模型。Mirage 维护者待部署配置与实际凭据就绪后补验第三方服务，M40-04 生产受管迁移待 M15-29。Mira Maintainers 继续跟踪 M40-06 的 stdio、独立 GET 订阅与续传以及 M40-07 的 Workflow 版本变化和替代工具。

2026-12-15，M40-06 部署联验准备。独立回环夹具支持由 Mirage M15-29f 引入，避免复制协议和签名覆盖的两页内容。Linux Debug `mira_mcp_http_process_test` 和 `mira_managed_mcp_http_test` 2/2 通过。

2026-12-15，`affcd3c` 和 Mirage `f3e786a`，Linux Debug 全量 246/246 和 142/142。Mirage M15-29f 的 `--mcp-config` 在真实服务验证会话名单、验签、实参调用、回环模型结果、阻塞关停与取消经验恢复。未使用真实第三方服务或生产凭据，部署互通待对应环境可用后由维护者补验。

2026-12-15，M40-06d 局部验收。`mira_mcp_digest_test`、`mira_mcp_http_process_test`、`mira_managed_mcp_http_test` 3/3。离线摘要与已签名的两页固定清单一致，删除成员、变更描述或预算后不同。重复工具、无效注解、分页对象和错误并发值均拒绝。架构、平台边界、格式 546 文件、SBOM 及文档检查通过。

2026-12-15，M40-06d `4b25e9b`，Linux Debug 全量 247/247 通过。Mirage `e5851bb` 锁定该提交，私有桌面全量 143/143 通过。`mcp_offline_approval` 用临时 Ed25519 密钥签署 `mira_mcp_digest` 输出还原的 32 字节，真实服务通过 IPC 验证会话授权、回环工具结果、阻塞关停及重启后查询取消经验。改动签名、预算或未授权工具的描述均导致拒绝且没有远端工具调用。原生工具三档权限各 19 页、服务重启和托盘窗口激活通过。真实第三方服务与凭据、Windows、native frontend 由 Mirage 维护者在目标环境就绪后补验。M40-04 生产受管入口和 M40-06 的 stdio、独立 GET 订阅及续传仍开放。

2026-12-15，M40-07a `187176b`，Linux Debug。`mira_workflow_catalog_test` 联同 M7 接线、M9 执行与控制、M10 补丁测试 5/5 通过。初版用 Interactive 断言直接失败时进入求助，改为 Strict 检查终止，Interactive 检查显式补丁。140 项目录下覆盖等价替换、版本、描述、风险变化、撤权、移除、替代工具及写入中断。全量 247/247，架构、平台边界、格式、SBOM 及文档检查通过。Mirage `fc9b3f4` 私有桌面 143/143，真实服务和托盘三档权限、长文重启恢复和窗口激活复核通过，使用回环模型。

2026-12-15，M40-07b `4b86545`、`bf339fe`。在每次运行之间关闭并重建 Executor、运行时、文件事件存储、SQLite 和工具目录。首次 Strict 失败，第二次取回失败记录、用已授权替代工具完成并显式记录恢复经验。第三次匹配原失败和恢复运行，核对补丁 ID、摘要及目标类型，未出现原始工具名 `backup` 和错误消息。取回后撤销替代工具授权，同一视图拒绝相同内容的新补丁，保持等待状态直至取消。三次运行共调用主工具 3 次、替代工具 1 次。此验证只覆盖已有 Workflow 的经验复用，自动构建 Workflow 另属 M38。

初版全量 247/247 后架构检查提示测试文件 1272 行，超出 1200 行预算。提取 `tests/support/workflow_persistence.hpp` 并独立注册 `mira_workflow_catalog_learning_test`，未修改预算。Linux Debug Workflow 目录与 M13 学习测试 4/4，全量 248/248。架构、平台边界、格式、SBOM 和文档检查通过。仅调整测试，Mirage 保持已验证的运行时代码 `187176b`。

### 2026-12-16 受管单轮执行

M40-04e 在 Linux Debug 下通过 `mira_m3_{anthropic,sse,conversation_loop}_test` 3/3。解析次序错误返回专用码。测试覆盖单次降级、未开启流式、恢复额度为零、同文案其他错误和重复协议失败。工具派发后的生产联验随 M40-04f 记录。

M40-04f 的 Mira 侧通过 `mira_managed_{tools,mcp_http,conversation}_test` 3/3。已接纳任务在 worker 内运行，身份不匹配、取消和超时在观察前拒绝。校验部署冲突、缺失授权、保留名、工厂空返回、重投及实际 HTTP 工具。

Mira `f5f3281`、`1c48e1d` Linux Debug 全量 248/248 通过，架构、平台边界、格式、SBOM 和文档检查通过。Mirage `782a794`、`8c60c91` 锁定 `1c48e1d` 后，生产 `ModelLayer` 复用 `ManagedConversation::execute_turn` 和 `project_tools`。私有 X11 全量 144/144 通过。工具派发前恢复计入两个模型步骤，五次工具派发后遇流式错误按键只执行一次。真实服务三档权限均能逐字还原 19 页长输入，重启保留历史。托盘通过窗口激活和同轮 HTTP MCP、原生视觉及窗口观察联验。

Mirage `029ddc5` 补验启用持久化时的异常中断。在独立回环 MCP 服务收到调用后强制终止宿主，重启后保留同一会话、轮次 ID 和原输入，提示核实外部动作。原调用没有重放。测试使用回环模型，Windows、native frontend 和真实第三方服务由 Mirage 维护者在目标环境与授权就绪后补验。M40-04 继续跟踪 M15-29k 的收发和重投去重。Mira Maintainers 继续推进 M40-06 的 stdio、独立 GET 与续传。

2026-12-16，M40-04g。Mirage `2b82344`、`85de392`、`0fc2e71`、`cbd0bcc` 继续使用 Mira `1c48e1d`。宿主按产品会话和消息 ID 查回接纳轮次。运行中、已完成和强制退出后恢复失败的输入重投均取回原回执，独立 HTTP MCP 服务只收到一次中断轮次的工具调用。原生前端超时经第二条 IPC 连接只查询一次，无法确认时保留草稿。普通事件队列满时 16 条发送回执仍可优先交付。

隔离 Linux Debug 局部 9/9、全量 144/144，格式及公共头检查通过。真实服务连续 201 轮验证 200 轮保留边界，重启后仍可查保留回执，删除会话后不再可查。回执仅说明接纳，历史淘汰后不能据此推断外部动作是否发生。三档权限各 19 页、托盘窗口激活和同轮混合工具通过。Release 原生窗口在私有 X11 完成无推理启动、调整尺寸、恢复和退出。Mirage 维护者在目标平台、授权桌面和测试账户就绪后补验 Windows、真实发送及第三方云服务。M40-04 继续跟踪 M15-29k 的持久交付、记忆和关闭。M40-06 的 stdio、独立 GET 和续传仍开放。

2026-12-16，M40-04h，按 DEC-290 移除默认入口由宿主指定的会话、承诺绑定和终端新建会话开关。Linux Debug `mira_managed_conversation_test`、`mira_managed_tools_test`、`mira_managed_mcp_http_test` 及两个命令行进程测试 5/5 通过。两个用户复用消息 ID，重启后反转路由顺序，验证地址、重投和实际模型请求中的私聊隔离。首次测试发现到期恢复要求更换执行会话，改为内部独立分配后，中断恢复、擦除后自动重建及旧操作回查通过。Mirage `6557f5e` 验证两轮工具收到同一个运行时签发的会话和独立任务。Linux Debug 全量复验 248/248 通过。首轮文件记忆断言命中四位数字，原始记录未输出。修订后忽略完整 32 或 64 位十六进制标识内的偶合，仍检查文件大小与路径。动态多地址、普通消息续接任务及 Mirage 生产收件迁移仍开放。

2026-12-16，M40-04h 补验。Mirage `74e2163`、`b4a134c` 通过 Linux Debug 隔离全量 144/144 及真实服务、托盘和 MCP 启动器测试。无须先申请产品历史即可投递、查询和取消。旧数据保持原范围，重启恢复有唯一标记的默认历史，多个标记拒绝启动。产品历史与执行会话解耦。单环境宿主仍手动创建底层会话，转 M40-04i。

2026-12-16，M40-04i，Linux Debug `mira_m1_core_test`、`mira_minimal_consumer_test` 2/2 通过。覆盖空环境、无效等待、重复初始化、主体绑定、第二会话、接管、恢复、关闭和停机。Mira `fa2e520` 全量 248/248 通过，架构、平台边界、依赖锁与 SBOM、格式检查通过。

Mirage `87c5a78` 使用同一修订。桌面环境初始化后，三档聊天与显式任务只提交目标。Linux Debug 私有 X11 全量 144/144 通过，格式、公共头与依赖锁检查通过。真实服务与回环模型复验默认历史、重启重投、取消、旧历史隔离、回执淘汰与删除。托盘启动后省略历史 ID，同一轮调用获准的 MCP 与两项桌面观察工具，纯聊天无工具调用。生产仍在接纳后执行 `execute_turn`，持久收件、记忆和承诺接入继续由 M40-04 与 Mirage M15-29k 跟踪。Mirage 维护者待目标设备、授权和测试账户就绪后补验 Windows、真实桌面发送及第三方云服务。

2026-12-16，M40-04j。Linux Debug `mira_managed_conversation_test` 新增连续 66 轮、关闭重启、旧消息只读回执、旧话题召回及另一用户私聊隔离。先复现跟踪任务容量耗尽，修复后又复现记忆绑定容量耗尽。专用协调器归档已结算轮次并在下一轮回收已完成的记忆绑定后通过。默认协调器保留显式恢复语义。全量随 M40-04k 复验。

2026-12-16，M40-04k 首段。Linux Debug `mira_managed_tools_test` 和 `mira_managed_conversation_test` 通过。嵌入执行在 50 轮后找回中文话题，排除无关回复和带敏感标记的问答，已有供应器冲突时保留原绑定。加长回复使敏感标记落在裁剪范围外后重跑工具测试通过。架构检查通过，待 Mirage 联验。

2026-12-16，M40-04j/k 联验。Mira `6b21d7a` Linux Debug 全量 248/248 通过，架构、平台边界、依赖与 SBOM、格式及文档检查通过。Mirage `75a7f29` 与 `d41d74d` 删除宿主历史检索及中文投影，隔离全量 144/144 通过。回环模型在指定历史和省略历史 ID 的输入下分别经过 201 轮及重启，找回第 4 轮中文信息，排除已淘汰的同主题第 1 轮和另一话题。三档授权长输入各 19 页完整，托盘 MCP、桌面工具授权与激活通过。未测 Windows、真实授权桌面及云模型，维护者在目标平台及测试账号就绪后补验。Mirage 的产品留存为 200 轮，生产收件仍由宿主接纳。普通消息仍按轮创建任务，工作续接需另验权限、状态及环境。

2026-12-16，M40-06e 协议拆分。Linux Debug 的 `mira_mcp_digest_test`、`mira_mcp_http_process_test`、`mira_managed_tools_test`、`mira_managed_mcp_http_test` 4/4 通过。HTTP 和离线摘要已共用客户端协议，进程传输与宿主联验待补。

2026-12-16，M40-06e Linux Debug `ctest --test-dir build/debug -R 'mcp_|managed_tools'` 7/7 通过。真实 stdio 子进程覆盖空环境、关闭继承描述符、参数原样传递、分页、结果过滤、竞争拒绝、断线重连、错 ID、超大帧、空闲撤权、取消、超时、忽略终止信号、Executor 停止和进程回收。接管经同一撤销信号收敛。仅验证 Linux 本地夹具，Mirage 维护者待服务接线后补验签名与部署授权。

2026-12-16，M40-06e Mira `9ef1e9b` Linux Debug 全量 249/249，架构、平台边界、格式、SBOM 和文档通过。Mirage `f8915f1` 部署专项 5/5，私有 X11 真实托盘验证独立启动许可、清单验签、纯聊天隔离和同轮 stdio、桌面工具。生产服务和其他平台由维护者在目标环境与授权就绪后补验。

2026-12-16，M40-06f Linux Debug `mira_mcp_http_process_test` 通过。服务逐项计数，每个恢复场景恰好一次工具 POST。正常断流和 HTTP 正文提前结束可取回结果，拒绝不完整游标、错误请求或会话、再次中断、清单变化、超出剩余额度，恢复等待可取消。Mirage `f8915f1` 的 stdio 版本隔离全量 145/145、格式与头边界通过。

2026-12-16，M40-06g Linux Debug `mira_mcp_http_process_test` 连续三次通过。验证独立流先于分页建立、正常消息、空闲与在途清单撤销、非法回复、断流、超时、405 回退、单 worker 与重复订阅拒绝、回调异常、撤销后排空及传输关闭。接管沿用连接撤销路径。架构、平台边界、SBOM 和格式检查通过。Mira Maintainers 与 Mirage 维护者继续验证生产服务接线和全量回归。

2026-12-16，M40-06 联验。Mira `1f6dd59` Linux Debug 全量 249/249，架构、平台边界、SBOM、格式和文档检查通过。Mirage `ad180a0` 的部署专项 5/5，私有目录、D-Bus 与 X11 的 Linux Debug 全量 145/145，依赖锁、格式和公共头检查通过。真实启动器与托盘分别接入 HTTP 和 stdio。本地服务发出清单变化通知后，下一轮仅撤下对应远端工具，仍保留桌面工具。无托盘路径在 SSE 正文提前结束后只续取一次，工具 POST 共一次。限回环模型和测试服务。Mira 和 Mirage 维护者待目标平台、授权及测试凭据就绪后补验其他平台和第三方生产服务。M40-04 继续跟踪生产收件、记忆、承诺及关闭。

2026-12-16，M40-04l。Mirage `c46c4f5` 在真实 Linux 服务下省略历史 ID，复验本地 stdio 工具等待期间与重启后的重投。正常关停回收进程并保留取消经验，强制退出后恢复待核实的原轮次，每个场景只有一次工具调用。新增测试连续三次通过，部署专项 6/6，Linux Debug 隔离全量 146/146，格式、公共头和文档检查通过。强制退出后仅验证配合 EOF 退出的本地程序。第三方程序与其他目标环境由 Mirage 维护者在平台和授权就绪后补验。

2026-12-16，M40-04m。新增冲突用例在原版本失败，原消息与不同正文共用一个工具回执。修复后 Linux Debug `mira_managed_tools_test`、`mira_managed_mcp_http_test` 和 `mira_managed_conversation_test` 3/3 通过。覆盖原生和 MCP 调用次数、重启后空白差异、原地址优先和 v1 回执只读兼容。全量与 Mirage 联验另记。

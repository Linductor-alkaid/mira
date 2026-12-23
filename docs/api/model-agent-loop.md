# 模型层与 Agent Loop

> 头文件：`mira/model_contracts.hpp`、`model_profile.hpp`、`model_provider.hpp`、
> `model_gateway.hpp`、`model_supervisor.hpp`、`model_budget.hpp`、`model_schema.hpp`、
> `model_sse.hpp`、`model_dialect.hpp`、`model_transport.hpp`、`model_upload.hpp`、
> `embedding_provider.hpp`、
> `model_tool.hpp`、`model_digest.hpp`、`model_replay.hpp`、`mira/agent_loop.hpp`、
> `mira/conversation_loop.hpp`、`mira/action_dispatcher.hpp`、`mira/agent_persona.hpp`、
> `mira/agent_persona_suggestion.hpp`

模型层采用 API-first 设计：Core 依赖显式 HTTP 模型方言（OpenAI / Anthropic Messages），不依赖任何供应商
SDK；凭据经 `SecretRef`/`ISecretResolver` 解析，绝不进入事件或源码
（[DEC-007](../decisions/DEC-007-llm-api-protocol-strategy.md)）。

## 宿主管理的人格（DEC-120）

宿主验证并提交持久配置后，调用 `AgentPersonaCatalog::activate(key, revision)` 加载
生效人格。key 由租户和稳定 Agent ID 组成。版本为正整数，指令上限 8 KiB；目录默认
可存 64 个生效配置，宿主可在构造时指定容量。重复加载当前相同版本和正文幂等，当前
版本对应不同正文会拒绝。回滚使用宿主恢复的已提交版本。每次更换或撤销都使上一次
激活的快照永久失效。

配置 `ModelGateway::set_persona_supplier` 后，宿主从已认证的 Task/Session/epoch
绑定取得 key，再从目录读快照。探针绑定本次授权和任务归属的版本，替换或撤销后
旧探针始终返回 false。供应器和探针均只做有界内存读取。空绑定表示该任务有意使用
原始请求。对已绑定身份，生效版本
缺失、探针失效、供应失败或上下文预算不足都会阻止发送。

Gateway 按完整请求预算准入人格的 Internal System 项。当前人格接管 `ConversationLoop`
默认 System 提示；显式宿主 `system_prompt` 在前，随后是人格。未绑定人格时使用原请求。
原有工具与用户、历史角色保持原权限。每次 infer 使用同一激活版本，使用本地组装并
清除旧的远端续接状态。失效后停止转发新的预览，迟到完成只保留诊断和用量。已经发出
的请求及已经传给 UI 的预览由其外部生命周期管理。审计记录版本与提示摘要。

终端人格配置加载见[受管终端](../../examples/memory_chat.cpp)。

文件宿主可以将已定位的配置流交给 `read_agent_persona_config`，再用本地租户和返回的
Agent ID 在目录激活版本。配置格式见[命令行记忆宿主](durable-memory-host.md#运行命令行记忆宿主)。

### 从用户消息提交人格建议

宿主可在 Executor 作业中用 `submit_agent_persona_suggestion` 提交已有用户原文的摘录。
供应器按原任务的 `OperationContext` 关联当前授权的 Agent、人格版本与来源访问探针。

```cpp
const AgentPersonaSuggestionSource source{runtime_id, message.session_sequence, message.event_id};
auto receipt = submit_agent_persona_suggestion(*events, source, exact_quote, quote_offset,
                                               operation, bind_persona_for_review, stage_pending);
```

`quote_offset` 是原文 UTF-8 字节偏移，唯一摘录可省略。接收器得到稳定建议 ID、基准
版本和摘要，以及来源引用和摘录。宿主接收器按 ID 保存待审数据并返回一致的回执，审查
时复核来源、权限和基准版本。维护者通过已有配置提交和加载流程更新生效人格。
见 [DEC-167](../decisions/DEC-167-evidenced-agent-persona-suggestions.md)。

## 每请求工具选择（DEC-097）

`ConversationLoop::set_tool_choice_selector` 在本轮工具筛选后调用宿主选择器。对于工具即
发声通道的宿主，可在待执行轮设置 `Required` 或 `Named`，观察工具结果后再恢复 `Auto`。
选择器留空时默认 `Auto`。请求选择的工具必须可见，提供者返回不符合选择的响应进入既有
恢复路径，不据此执行工具或结算为已答复。Continuous 保留合法工具往返，任务完成仍由
宿主按实际结果验证。见 [DEC-168](../decisions/DEC-168-continuous-host-tool-and-persona-controls.md)。

M36/DEC-101 在工具选择后由 Gateway 对完整请求执行 Layer 0 准入。原始角色和协议
不重写，选中的工具不能被静默裁掉；可选记忆/摘要仅为低权限候选。按请求指定的
profile 准入，不自动换源，selection_digest 进入 provenance，codec 保持其 round-trip。
供给、版本、错误和预算估算边界见[记忆代理与最终准入](memory-agent.md)。

`AgentLoop` 与 `ConversationLoop` 共用 `ToolSelector` 和 `set_tool_selector()`。
注册表可保留完整目录，选择器只决定本次请求暴露哪些工具。先在注册阶段保存稳定
`ToolId`，在 `run()` 前接线，例如两类 loop 都适用的最小示例：

```cpp
loop.set_tool_selector(
    [lookup_id, send_id] (const mira::AgentLoopSpec &spec,
                         const mira::ModelRequest &request)
        -> mira::Result<std::vector<mira::ToolId>> {
        // request.input 含本次目标、跟进消息、历史结果及已供应的输入。
        // request.tools 是当前完整目录；宿主在此应用自己的选择策略。
        if (request.tools.empty()) {
            return std::vector<mira::ToolId>{};
        }
        if (spec.goal.find("发送") != std::string::npos) {
            return std::vector<mira::ToolId>{lookup_id, send_id};
        }
        return std::vector<mira::ToolId>{lookup_id};
    });
```

返回值顺序即请求工具顺序；ID 必须来自该次完整目录快照，工具 schema/版本/身份由
loop 映射，宿主不能通过回调重写。空向量表示零工具；不配置（或传空函数）保留
全量暴露，不自动截断。无注册表时回调仍会收到空目录，非空选择被拒绝。
回调同步运行在调用 `run()` 的 Executor worker，须有界且不阻塞，不得在运行中替换。
每次组装新请求（含 loop 恢复）调用一次；gateway/provider 重试复用选择结果。
回调看见的 request ID 是组装 ID，gateway 可以为实际 attempt 另生成 ID。

回调 Error、异常、未知/重复 ID、选择数量超过 canonical 上界都在 infer 前失败；
不退化为全量暴露，返回诊断不含回调错误/异常的原始文本。循环终止为 Failed。
启用选择器时输出 `ModelToolsSelected` 或 `ModelToolSelectionFailed` 事件，detail 为
`request_id`、`available_count`、`selected_count`（失败时为 0），使用既有 loop 事件
envelope。成功还包含 `selected_tool_ids` 与 `tool_snapshot_digest`，失败包含固定安全
`reason`。选择结果参与 canonical request digest；离线重建应使用已记录的请求快照，
不能把重新选择结果作为原请求的回放证据。
先前轮次的 tool call/result 仍参与历史回放，工具可以在下一轮退出暴露集；新调用
必须通过产生该调用的请求快照解析，未选中的工具即使在注册表中也不会执行。

`ProfileLimits::max_tools_per_request` 现在参与路由、provider 上传前和三个 mapper
的同步/SSE 编码校验。默认 64；允许 0..128（0 表示不暴露新工具），更大的 profile
配置无效。`kModelMaxToolsPerRequest` 是 canonical 安全上界 128。超限诊断带实际
数量与上限。`RouteQuery::required_tools` 为实际数量（直接使用 router 的宿主应填写），
gateway 自动设置；指定 profile 容量不足就拒绝。历史
tool call/result 仍要求 function_tools 协议能力，但不占当前请求的暴露数量。

迁移：原先默认 profile 下发送 65..128 个工具的宿主，需显式配置更大限额，或通过
选择器暴露子集。目录超过 128 时必须选择子集。公开类布局和 RouteQuery 增加成员，
C++ 二进制消费者需重新编译。真实服务的工具数量限制仍由宿主按端点验证。

## model_contracts.hpp：规范请求/响应

`TextPart::context_times` 允许宿主按字节位置标记已知时间。Gateway 对准入后的消息与记忆应用
[紧凑时间标注](../decisions/DEC-270-context-time-annotations.md)。`AgentLoop` 和 `ConversationLoop`
默认提供当前时间。自定义 Gateway 调用可设置 `InferOptions::include_current_time`。
`ModelContextAdmissionConfig::time_offset` 配置日历比较所用的固定 UTC 偏移。

- 输入是 `ModelInputItem` 列表，内容为 `TextPart` / `ImagePart`（`ImageDetail` 可选）/
  `FilePart`（引用 `ArtifactRef`）/ `ToolCallPart` / `ToolResultPart` 的 `variant`。
  后两者是工具往返的规范载体（[DEC-047](../decisions/DEC-047-conversational-loop-and-canonical-tool-parts.md)）：
  `ToolCallPart` 回显一次 assistant 工具调用（provider call id、wire name、arguments 及
  其 digest），`ToolResultPart` 携带一次已执行结果（镜像 `ToolExecutionRecord`，超限载荷
  以 `ArtifactRef` 引用）。工具 part 必须独占其输入项；校验对 call id、arguments 对象
  形状、digest 匹配与失败摘要上界 fail closed，并参与 canonical digest 与 JSON 往返。
  三个 dialect 把它们渲染为原生线格式（Responses：`function_call` / `function_call_output`
  顶层项；Chat Completions：assistant `tool_calls` / `role: tool` 消息）。
- `ModelRequest` 携带角色（`ModelRole`）、输出模式（`OutputMode`）、推理力度
  （`ReasoningEffort`）、服务层级（`ServiceTier`）、schema 绑定（`SchemaId`）与数据
  策略（`ModelDataPolicy`：payload 远端存储是显式决定，绝不依赖 provider 默认值）。
- `ModelResponse` 是规范化的终态响应；provider 方言差异在 Provider 内部消化，网关之后
  只有规范形态。
- `Hash`（SHA-256）贯穿全链路：wire 请求、prompt、决策、工具快本与数据策略均有独立
  digest（`model_digest.hpp`），并配套 `sanitize_wire_for_events()` /
  `redact_url_for_log()` 做事件脱敏。

## model_profile.hpp：ModelProfile 与 ModelRouter

- `ModelProfile`：一个已配置端点的完整描述——`ModelProfileId`、协议方言
  （`ProtocolDialect::OpenAIResponsesV1` / `ChatCompletionsV1`）、能力位
  （`ModelProfileCapabilities`，每个能力带 `CapabilityEvidence` 证据等级）、参数映射
  策略（`ParamMapping`）、限额（`ProfileLimits`）、传输 deadline（`TransportDeadlines`）、
  代理（`ModelProxyConfig`）与 `SecretRef`。能力声明与互操作证据的对应关系见
  [兼容性矩阵](../compatibility/openai-compatible-matrix.md)。
- `ModelRouter::route(RouteQuery)`：在字节出线之前完成能力、数据策略与预算匹配，
  不匹配直接拒绝（`RouteRejection`）；`register_profile()` 注册，`find()` 查询。

`ModelProfile::extra_body` 是宿主固定配置的 `JsonValue::Object`，目前仅用于
`OpenAIChatCompletionsV1`。以下示例在宿主创建 profile 时设置，调用 `validate()`
成功后再注册为固定快照（[DEC-090](../decisions/DEC-090-profile-extra-body.md)）：

```cpp
profile.dialect = mira::ProtocolDialect::OpenAIChatCompletionsV1;
profile.extra_body = {
    {"chat_template_kwargs", mira::JsonValue::Object{{"enable_thinking", false}}},
};
auto valid = profile.validate(); // 宿主必须处理错误，不能忽略。
```

标准采样键（`temperature`、`top_p`、`seed`）的宿主侧合法路径是
`ModelProfile::decoding`（[DEC-105](../decisions/DEC-105-profile-decoding-defaults.md)），
它们在 `extra_body` 中继续被拒绝：

```cpp
profile.decoding.temperature = 0.3; // 可选；同段还可设 top_p、seed。
```

语义为默认而非覆盖：请求未设置的采样字段套用 profile 默认，显式请求值优先；
`max_output_tokens`、`reasoning_effort`、`thinking`、`service_tier` 永不由
profile 默认。`validate()` 拒绝越界值（temperature 按方言上限 OpenAI 系 2.0、
Messages 1.0；top_p ∈ (0,1]）与 profile 自身 `GenerationParamPolicy` 声明
`Unsupported` 的参数；Messages 方言额外拒绝 `decoding.seed`。非空 decoding
参与 manifest 与 `profile_digest()`；空 decoding 省略 manifest 成员，线格式
不变。

这会在 wire root 直接产生 `"chat_template_kwargs":{"enable_thinking":false}`，
不发送名为 `extra_body` 的包装字段。扩展只来自宿主配置，不从模型输出、请求输入或
工具结果复制；配置必须排除凭据和敏感输入，因为 manifest 会保留完整值。
顶层值可为 JSON 标量（含 null）或对象，对象内部允许数组；采用默认 `JsonLimits`
限制，并拒绝非有限数、重复成员和无效 UTF-8。错误为 `CapabilityMismatch`，且不
回显配置键值。

标准请求控制字段（包括 `model`、`messages`、`tools`、`tool_choice`、
`response_format`、`max_tokens`、`max_completion_tokens`、generation/stream/data
policy 字段）与 canonical 保留字段不能通过扩展设置，即使本次请求没有输出该字段。
空键、重复键和非 Chat 方言的非空扩展同样被拒绝。canonical `generation.thinking`
仍仅支持 Messages；扩展不会授予能力或绕过校验。厂商字段的语义及实际效果由宿主
按部署端点验证，不因成功编码提升 capability 证据等级。

非空扩展参与 manifest、`profile_digest()` 与 `wire_request_digest()`；对象键顺序
不影响 digest，值变化会改变绑定。空扩展省略 manifest 成员；在其余配置相同时，
不额外改变 digest/线格式。
Provider 在上传前验证配置，且在传输前检查最终请求（含扩展）的 `max_request_bytes`；
总大小超限返回 `InvalidModelRequest`，不调用推理 transport。C++ 二进制消费者需
重新编译以适应公开结构体的新增成员。

`ModelProfile::allow_private_endpoint` 默认 `false`，由宿主显式开启后允许目标解析为
回环、私网或链路本地等受限地址。适用于 SSH 隧道、本地推理服务、mock 和集群内端点；
不从模型输出设置。模型推理及 `OpenAiRemoteFileStore` 上传/删除共用该授权。
每次重定向仍须命中 profile 的 endpoint host allowlist，代理自身
另由 `ModelProxyConfig::allow_private_endpoint` 授权；两个字段不互相替代。
例如宿主在注册 profile 前配置：

```cpp
profile.endpoint_origin = "http://127.0.0.1:8000";
profile.api_prefix = "/v1";
profile.allow_private_endpoint = true;
```

该字段始终进入 manifest 和 `profile_digest()`。升级后默认 profile 摘要也会变化，
消费者须重编译并重新生成 RouteDecision/continuation 绑定；详见
[DEC-094](../decisions/DEC-094-profile-private-endpoint-consent.md)。

## embedding_provider.hpp：OpenAI 兼容 `/v1/embeddings` 生产者

Core 协议适配器，实现记忆向量腿的 `IEmbeddingProvider`（DEC-111）。HTTP 栈经注入的
`IHttpTransport`，与 `OpenAiCompatibleProvider` 同一分工：协议适配在 Core，socket/TLS
在 `adapters/net`，凭据只传 `SecretRef`、仅在 transport 边界解析。

- `EmbeddingProfile`：endpoint_origin / api_prefix / model_selector / expected_dims
  （声明即断言）/ credential / `TransportDeadlines` / 批量上限；`validate()` 拒绝
  不完整配置。
- `OpenAiCompatibleEmbeddingProvider`：`embed()` 单文本一次 POST；`embed_batch()` 批量
  （超过 profile 上限自动拆分，按响应 `index` 保序；无 `index` 按位置序，混合态拒绝）。
  响应解析 fail-closed；非 2xx 走共享的 `map_http_error_status`。
- `embedding_identity_from_descriptor()`：producer 身份派生（canonical descriptor 的
  SHA-256 前 16 字节）——换模型或换 endpoint host 自动换身份。

## reranker_provider.hpp：OpenAI/Cohere 风格 `/v1/rerank` 适配器

实现 Layer 2 的 `IContextReranker`（DEC-112）。HTTP 栈经注入的 `IHttpTransport`，
与 `OpenAiCompatibleEmbeddingProvider` 同一分工；凭据只传 `SecretRef`。

- `RerankerProfile`：endpoint/prefix/model/credential/deadlines/批量上限
  （`max_candidates` ≤128）；`validate()` 拒绝不完整配置。
- `OpenAiCompatibleReranker`：契约语义逐条落实——只重排不增员、截断
  `max_output`、空输入返回空、超批次上限拒绝、任何传输/协议失败整批返回
  Error（宿主降级到检索序，无部分输出）。响应 `results[{index,
  relevance_score}]` fail-closed 解析（index 越界/重复/非有限分 →
  ProtocolViolation）；融合镜像参考实现（0.60·minmax(rerank) +
  0.40·minmax(retrieval)，全等集 0.5，稳定排序保检索序）。
- **语义边界**：reranker 只排主题相关，不裁决记忆冲突，无准入权
  （设计 Context Intelligence §5.6）。250ms 记忆代理路径不接远端 rerank。
- **默认接线**（DEC-113）：宿主可经 `hybrid_retrieval_wiring.hpp` 的
  `wire_hybrid_retrieval` 一次构建本适配器（与 embedding producer、投影
  indexer、store 侧 RRF+去重默认一起），也可如上手工装配；两条路径等价，
  接线器只做校验前置的组合。

## model_provider.hpp 与 model_transport.hpp

- `IModelProvider`：`profile()` + `infer(request, context, options)`；实现不拥有超出
  注入 transport 的生命周期，也从不推进任务状态。`ProviderInferOptions` 控制流式与
  原始响应捕获（写入受保护 Artifact 并挂引用）。
- [受管模型交接](#受管模型交接)走 `accept(offer, context, options)`，不向尚未接手的 Provider 暴露请求。
- `lookup_attempt(request_id, context)` 只核对曾交接的模型请求，默认未知。参见[模型尝试查证](#模型尝试查证)。
- `OpenAiCompatibleProvider`：三个固定方言（Responses / Chat Completions / Messages）的具体实现；
  一个实例服务一个 profile，方言回退从不发生在单次操作内。
- `IHttpTransport` + `HttpRequest`/`TransportLimits`/`TransportTrace`/`TlsOptions`：
  传输抽象。官方实现由 `Mira::net_transport`（`mira/adapters/net/socket_transport.hpp`，
  `SocketHttpTransport`，POSIX/Winsock，Executor blocking-I/O worker 承载）配合
  OpenSSL（`Mira::openssl_transport`，`mira/adapters/net/openssl_tls.hpp`）或 pinned
  Mbed TLS（`Mira::mbedtls_transport`，`mira/adapters/net/mbedtls_tls.hpp`）提供
  （[DEC-010](../decisions/DEC-010-cross-platform-tls-proxy-upload.md)）。三个头文件随
  安装包导出；消费者 `find_package(Mira)`（mbedtls 目标按构建条件存在）即可构造官方
  生产传输栈，无需自建（[DEC-013](../decisions/DEC-013-transport-export-and-image-media.md)）。
  `socket_transport.hpp` 的公共接口引用 Executor 类型，消费者需同时
  `find_package(executor)`。
  两个 TLS 工厂均先检查初始化，再拒绝 `verify_peer=false`；固定准入错误保留
  `mira.model.tls` 域、PermissionDenied、retryable=false。后端各自的证书、主机名、
  SNI 与 BIO 语义保持，局部复用边界见
  [DEC-082](../decisions/DEC-082-local-event-tls-reuse-and-public-retention.md)。
`HttpRequest::keep_alive` 默认 false，SocketHttpTransport 发送唯一的
`Connection: close`；设置 true 时发送唯一的 `Connection: keep-alive`。该字段不会
省略 Connection，也不是 TCP SO_KEEPALIVE 或连接复用开关。普通 headers 中的
Connection 仍是保留头，不分大小写均拒绝。模型 `ProviderInferOptions::stream=true`
自动使用 keep-alive（三方言共用）；普通非流式模型请求保持 close。

普通 SSE/事件流宿主使用以下配置，并按业务期限设置 `TransportLimits` 和可取消的
`OperationContext`，通过 `HttpChunkCallback` 增量输入 `SseFramingParser`：

```cpp
mira::HttpRequest request;
request.method = "GET";
request.url = "http://127.0.0.1:3000/_events";
request.headers.emplace_back("Accept", "text/event-stream");
request.keep_alive = true;
```

本地/私网端点仍需显式配置 `TransportLimits::allow_private_endpoints`/allowlist；字段
不改变 endpoint policy。每个 Exchange 在完整正文、错误、取消、超时或 shutdown 后
关闭自己的 socket，后续请求新建连接；调用者仍需处理结构化失败和字节上限。重定向、
正向 HTTP 代理及 TLS 隧道内最终请求保留策略；CONNECT 建隧道策略不变。真实长连接
的 owner、重连和事件游标由宿主负责，异步任务及 I/O 生命周期需继续受 Executor 管理。
关闭时先停止生产者、取消活动 context，再调用 transport shutdown 回收 worker，最后
由非 worker 关闭 Executor；transport shutdown 不是额外的请求取消源。公开结构体
增加成员，二进制消费者需重编译。依据与验证边界见
[DEC-091](../decisions/DEC-091-http-stream-connection-policy.md)。

- `ISecretResolver`：凭据解析边界。
- `model_replay.hpp` 的 `ReplayModelProvider` 回放录制的规范响应，供离线 Replay。

## model_gateway.hpp：ModelGateway

编排一次模型调用的全链路：

```
route -> provider -> retry/circuit 监督 -> 预算结算 -> 本地决策解析与工具解析
```

- 构造：`ModelGateway(executor, router, artifact_source, price_table, config)`；
  `register_provider()`、`set_event_store()`、`set_admission_gate()`。
- `infer()` 返回 `ModelCallOutcome`：`RouteDecision`、规范 `ModelResponse`、
  `DecisionParseResult`、可选 `ToolProposalBatch`、`BudgetReservation`/`BudgetSettlement`、
  wire digest、SSE 统计与 `admitted` 标志——三层成功（传输接受/规范响应/语义决策）
  严格分离，任何一层不能冒充下一层。
- `ModelCallOutcome::attempts` 与 `ModelResponseReceived.detail.attempts` 为一次
  infer 对指定来源实际调用的次数。熔断拦截不计调用。`ModelRequestPrepared` 的 `request_id` 是本次预留和
  Provider 的实际尝试号；`detail.logical_request_id` 关联原请求。重试重新预留并分配新尝试号。
- `TaskAdmissionGate`：epoch 与生命周期准入由协调者（而非 provider）决定；成功响应
  先按 usage 结算，再问 gate。迟到响应可有费用且 admitted=false，宿主不得继续消费
  其任务输出。测试与无协调者循环可用 `SimpleAdmissionGate`。

## 监督、预算、解析与流

- [DEC-305](../decisions/DEC-305-capability-convergence.md)：Gateway 只接纳请求指定且与 Provider 摘要相符的 profile；
  缺失、不合规、熔断或上下文放不下均不换源。`ProviderCircuit` 按来源计失败，冷却后一次只放一个探针。
- `classify_provider_stage()` 与 `ProviderSupervisor` 统一决定传输重试。失败须有本次 `TransportTrace` 的
  `request_id` 和 `confirmed_unwritten`，无矛盾证据且允许重试，次数、时间、熔断和当前授权均允许才重试同源。
  无追踪、等待结算超时、写后 429/5xx、断流或异常不重发。`Retry-After` 只作诊断。公开工作对每笔请求只允许一次交接。每轮[工具反馈](managed-conversation.md#文件快照与条件提交)使用新的模型请求，不是重试。
- `BudgetLedger` 在每次派发前按实际来源从 `PriceTable` 估价。`Task` 看已花、未结和本次增量；`Request` 仅限本次。
  `require_known_price` 默认 false，但有金额上限仍要求能估价。未知金额不是零；缺失用量保留本次预留，部分用量只抵本笔。
  估算不保证实际账单上限，见[网关结算测试](model-price-host.md)。
- `model_schema.hpp`：`gate_schema_subset()` 限制请求携带的 JSON Schema 子集；
  `parse_decision()` 把响应文本解析为 `DecisionCandidate`（`DecisionParseOutcome`），
  配合 `RepairPolicy`/`RepairBudget` 做有界修复。原始模型文本永远不能直接触发平台输入。
  `OutputMode::Text` 下携带工具调用的响应解析为 `ToolProposals`（评注文本不构成终态）；
  纯文本回答不产生 decision（[DEC-047](../decisions/DEC-047-conversational-loop-and-canonical-tool-parts.md)）。
- `model_sse.hpp`：`SseFramingParser`（带 `SseFramingLimits` 的帧解析）与
  `ResponsesSseParser`（Responses 流事件到规范响应），`SseStreamStats` 记录流质量。
- `model_dialect.hpp`：`IDialectMapper` 方言映射与 HTTP 错误码到稳定 `Error` 的转换。
- `model_upload.hpp`：`IRemoteFileStore` / `OpenAiRemoteFileStore` 受管远端文件生命周期
  与审计（`RemoteFileAudit`）。
- `model_tool.hpp`：provider 侧 hosted tool 的提案桥接（`ToolProposal`/`ToolProposalBatch`，
  `kDefaultToolBridgeLimits`）；`make_tool_call_item(proposal)` /
  `make_tool_result_item(record)` 把一次往返构造为可直接进入 `ModelRequest.input` 的
  规范输入项（[DEC-047](../decisions/DEC-047-conversational-loop-and-canonical-tool-parts.md)）；
  `build_tool_result_input(dialect, records)` 仍提供线格式 `JsonValue` 形态。
  工具执行模组化属后续范围（[DEC-009](../decisions/DEC-009-tool-module-boundary.md)）。

### 方言终态分类（DEC-067）

方言把供应商结果翻译成规范终态，映射由
[设计 §7.2](../design/llm-api-protocol-design.md) 冻结且**不区分方言**：

| 供应商结果 | 规范终态 | Chat Completions | Responses | Messages |
| --- | --- | --- | --- | --- |
| 明确 refusal | `Refused` | `finish_reason`/`message.refusal` | 拒绝内容 part 或拒绝输出项 | `stop_reason: "refusal"` |
| content filter | `ContentFiltered` | `finish_reason: "content_filter"` | `incomplete_details.reason: "content_filter"` | （无此信号） |
| 输出 token 上限 | `Incomplete(MaxOutputTokens)` | `finish_reason: "length"` | `incomplete_details.reason: "max_output_tokens"` | `stop_reason: "max_tokens"` |
| 其它 incomplete | `Incomplete` | — | `Incomplete(Other)` | — |

- **过滤与拒绝是终态，不是可恢复的回复**：两类信号都让循环 fail closed
  （`"model refused or was filtered; no policy bypass"`），**不发起恢复、不重试**——
  设计 §7.2 对 content filter 的要求是「不得换供应商绕过」。
- `Incomplete` 与过滤/拒绝互斥：`incomplete_reason` 只与 `Incomplete` 终态共存
  （`validate_model_response()` fail closed）。
- 供应商说「没说完」的响应保持 `Incomplete`：那是不完整输出，按
  [DEC-066](../decisions/DEC-066-conversation-incomplete-output-is-not-an-answer.md) 走
  恢复路径，片段不进答案。
- 拒绝的原因以**有界摘要**表达（Chat 与 Messages 用固定摘要），不回显供应商原文。

## agent_loop.hpp：离散闭环

`AgentLoop` 驱动 Observe -> Reason -> Plan -> Act -> Verify：

```cpp
mira::AgentLoop loop(environment, gateway, AgentLoopConfig{});
loop.set_event_store(events, runtime_id, session_id);
mira::ModelDoneVerifier verifier;   // 或自定义 ILoopVerifier
auto result = loop.run(AgentLoopSpec{task, session, epoch, goal, profile_id},
                       context, verifier);
```

- `AgentLoopConfig`：`max_steps`、每步恢复上限、模型调用 deadline、观察新鲜度期望、
  单次运行工具执行预算 `max_tool_executions`、用户消息队列上限
  `max_pending_user_messages`。
- 每次迭代是有界工作单元；取消、准入拒绝和终态在任何新动作派发前停止循环。
- `ILoopVerifier::verify(fresh_observation, decision)`：完成后必须对新观察验证，
  模型自称"done"永远不够（`Verdict::Satisfied/NotSatisfied/Invalid`）。
- `AgentLoopResult`：`LoopOutcome`（`Completed/Failed/Cancelled/MaxSteps`）+ 逐步
  `LoopStepRecord`（观察、请求、决策 digest、动作摘要、验证结果）。
- `compile_discrete_action(decision)`：把已验证决策编译为 `InputSequence`；坐标必须
  是规范 `[0, 1]`，越界 fail closed。`agent_decision_schema()` 是闭环标准决策 schema，
  其 digest 随每个请求记录。schema 不做动作参数条件必填（wire 关键字兼容边界，见
  [维护计划](../plans/maintenance-2026-09-decision-compile-repair.md)）：通过 schema 但
  缺参数的决策在 compile 失败，循环在 `max_recoveries_per_step` 预算内把编译诊断
  （静态安全字符串）作为下一轮请求 feedback 重试，预算耗尽才终态 `Failed`。
- 图像 wire 媒体类型（[DEC-013](../decisions/DEC-013-transport-export-and-image-media.md)）：
  `build_request` 的截图 `ArtifactRef`（media type / byte size）来自
  `ScreenFrameDescriptor.payload_*`（工件发布时的 store 记录），不假设原始帧布局——
  宿主在注入的 store 内转码（RGBA→PNG/JPEG）即可控制 wire 格式，内联 8 MiB 门槛按
  实际编码字节数判定。方言层对非 `image/*` 媒体类型（如未编码原始帧的
  `application/octet-stream`）在 fetch 前 fail closed（`UnsupportedCapability`）。

## action_dispatcher.hpp：输入派发与迁移（DEC-075）

输入场景必须在 `run` 前调用 `set_action_dispatcher`，未装配时遇到输入动作即
`Failed`，不会调用 Environment。`set_event_store` 仅装配 Loop 事件，不能替代此依赖。
纯 done/fail 与工具分支不要求输入派发器；可写工具的 journal 接线仍属后续范围。

装配片段（`acquire_lease` 为宿主实现的 `ActionLeaseAcquirer`，不是库默认授权策略）：

```cpp
auto dispatcher = std::make_shared<mira::JournaledActionDispatcher>(
    runtime_id, session_id, events, acquire_lease);
loop.set_event_store(events, runtime_id, session_id);
loop.set_action_dispatcher(dispatcher);
```

`IActionDispatchLease::validate` 在 durable start 后重新检查任务/环境 epoch、许可与
生命周期；lease 唯一所有权延续到结果记录结束，析构释放资源。宿主撤回时还必须取消
context 并 interrupt 环境，Adapter 最终输入仍须检查取消。主循环以 spec 绑定动作
session/task/epoch，保留 context 的 deadline 与取消探针；Dispatcher 本身不拥有 Executor。

Unknown/Dispatched/side-effect flag 写 uncertain，未知/执行异常或错误时在 lease 释放前
调用 interrupt 收敛输入，释放失败也显式返回。Verify 未证实目标时保留未决 pin 并结束
本轮，不自动重发。取消/到期后的迟到结果不能让本轮进入 Completed。关键日志写入错误
传播给调用方，主循环返回 Failed/Cancelled；普通 Observer/诊断 append 不承担提交门槛。

耐久派发的内部验证见[动作日志测试](../../tests/m1/m1_action_journal_test.cpp)，不证明真实平台
Takeover 或断电保证。完整职责与兼容性见
[DEC-075](../decisions/DEC-075-agent-loop-journaled-input-dispatch.md)。

## tool_executor.hpp：BuiltIn 工具执行边界

[DEC-015](../decisions/DEC-015-builtin-tool-execution-boundary.md) 定义的最小 BuiltIn 工具
边界（模组体系仍属 M7/[DEC-009](../decisions/DEC-009-tool-module-boundary.md)）。
`truncate_text()` 是工具面有界摘要文本（记录/错误详情截断加省略号）的唯一实现，
BuiltIn 执行记录、MCP 模组记录与 reference 投影共用：

```cpp
auto registry = std::make_shared<mira::BuiltinToolRegistry>();
auto wait = mira::make_wait_tool();
registry->register_tool(wait.spec, wait.handler);
loop.set_tool_registry(registry);
```

- `BuiltinToolSpec`：ToolId、版本、wire_name（不得与宿主供应商工具名冲突）、描述、
  参数 JSON Schema（须过 `gate_schema_subset`）、副作用声明。注册表按 wire_name 排序
  生成确定性 `ExposedToolSpec` 快照进入 `ModelRequest.tools`。内部注册和单次请求均要求 ToolId 和[名称碰撞键](#原生工具目录)分别唯一。
- 执行 fail closed：未注册工具、与暴露快照不一致的身份（运行中被篡改）、重复
  `OperationId`（至多一次派发）拒绝；参数经本地 schema 校验。模型可修复的失败
  （参数不合规、处理函数错误）以 `failed` 的 `ToolExecutionRecord` 回填下一轮请求；
  取消传播为 `Cancelled` 错误。
- 处理函数在循环占用的 Executor 任务内联执行：必须有界、轮询取消、不得抛出。
  `wait` 工具硬上限 10 秒，切片睡眠轮询取消。
- 事件：每次执行发 `ToolExecuted`（wire_name、operation_id、failed、参数摘要 digest），
  不携带原始参数或结果载荷。

## agent_loop.hpp：工具分支与用户消息

- 挂接注册表后，模型 ToolProposals 逐个执行、结果以
  `mira.agent-loop.tool-result.v1` 来源的输入项回填下一轮（每条 2 KiB、总量 8 KiB
  截断）；未挂接注册表时工具提案 fail closed，循环终态 `Failed`。单次运行执行数超过
  `max_tool_executions` 终态 `Failed`（RULE-08）。
- `enqueue_user_message(text)`（[DEC-016](../decisions/DEC-016-conversation-events-and-user-messages.md)）：
  线程安全、有界队列；消息在步边界取出、发 `UserMessageInjected` 事件（文本、字节数、
  digest），并作为常驻指令进入本轮及后续每轮请求（provenance
  `mira.agent-loop.context.v1`）。**脱敏责任在宿主**：入队文本原样进入事件存储
  与模型请求，凭据、输入法敏感内容必须在入队前移除。

## agent_loop.hpp：Working Context 快照供给缝（M25，DEC-045）

`AgentLoop` 的可选只读依赖：宿主注入「取当前会话已提交快照」回调后，
`build_request` 每步恰一次消费它，把已提交快照经 Layer 0 唯一转换
（`context_items_from_working_context`）渲染为带标签块（provenance
`mira.agent-loop.working-context.v1`，User 角色，UntrustedExternalData 纪律，
RULE-09）进入请求——置于用户上下文块之后、工具结果块之前。未注入回调时请求
装配与无缝形态逐字节一致（M3 契约的加法扩展）：

```cpp
loop.set_working_context_supplier(
    [&store, session_id] { return store.latest(session_id); },
    WorkingContextSeamOptions{});   // 渲染上界：32 条 / 8 KiB 文档化默认值
```

- **身份对齐门槛**：快照 `session_id`/`task_id`/`task_epoch` 与当前
  `AgentLoopSpec` 任务帧完全一致才注入；任一不一致本步跳过注入并计一次诊断
  事件（`WorkingContextSeamSkipped`）。环境纪元不比较——Loop 不持有该值、M3
  契约不为此扩面；需要环境纪元门控的宿主在**供给回调内闭合**（回调闭包当前
  环境纪元，失配返回空 optional 即正常空态），快照条目的 epoch 标注照常随
  渲染进入请求（可审计）。
- **有界渲染**（RULE-08）：超出 `max_items`/`max_chars` 按转换输出固定顺序
  （section 声明序 + 条目序）截断并追加 `[working context truncated]` 标注。
- **降级**：回调返回错误或抛出异常 → 本步请求不含快照条目 + 一次
  `WorkingContextSeamDegraded` 诊断事件（异常文本不进入事件面），循环继续，
  下一步恢复注入；空 store（空 optional）是正常空态，零条目零诊断。
- **零自动化**：Loop 不发 W3 信号、不触发晋升、不调用 fork/merge——W3/W4/W5
  需要显式编排（[Context 与 Memory API](context-memory.md) 对应节；
  [内部集成测试](../../tests/integration/working_context_host_test.cpp)）。

## conversation_loop.hpp：无观察对话循环（DEC-047）

`ConversationLoop` 是公开的无观察对话入口（mirage 反馈
[mira#73](https://github.com/Linductor-alkaid/mira/issues/73)）：model → tool proposal →
execute → result → model，纯文本回答即会话终态。不依赖 `IEnvironment`，没有截图、离散
输入或设备验证，也不强制 done/action JSON：

```cpp
mira::ConversationLoop loop(gateway, ConversationLoopConfig{});
loop.set_event_store(events, runtime_id, session_id);
loop.set_tool_registry(registry);          // 可选；无注册表时工具提案 fail closed
auto result = loop.run(AgentLoopSpec{task, session, epoch, goal, profile_id}, context);
// result.outcome == ConversationOutcome::Answered 时 result.answer 是终态文本
```

- 复用既有契约：`AgentLoopSpec` 任务帧、`ModelGateway` 的 admission/预算/监督、
  DEC-015 的 `BuiltinToolRegistry` 执行边界与 `IEventStore` 事件面
  （`ToolExecuted`、终态 `ConversationSettled`）。
- **AssistantSpeech 事件**（DEC-104）：每轮对模型实际产出的话语发射一条——
  工具轮提案批处理完毕后一条、终文本回答一条。载荷含 `turn`、
  `sensitivity: "Internal"`、可选 `text`（有界 4096 字符，截断置
  `text_truncated`）与可选 `tool_calls` 数组（每项 `wire_name`、
  `arguments` 有界 1024 字符、`arguments_digest`、`status` ∈
  `executed`/`failed`/`skipped`/`not_executed`）。rejected/ambiguous/截断
  丢弃等未实际发声的输出不记录。宿主回放与视图消费见
  [conversation_log.hpp](#conversation_loghpp会话对话投影)。
- 工具往返以规范 `ToolCallPart`/`ToolResultPart` 进入后续每轮请求（call 回显 + 结果
  成对追加），供应商侧保持原生 function_call/function_call_output 语义。
- 默认 `ConversationLimitMode::Finite` 保留 `max_turns`（耗尽为 `MaxTurns`）、
  `max_tool_executions`、恢复/续写次数和原整环预算包络；有限配置的 0 不表示不限。
  每轮生成限额与实际 profile 输出限额匹配，整环预算算术溢出在请求派发前拒绝。
  显式持续模式见下节；取消、准入拒绝和终态回答阻止新工具派发。
- 无注册表时工具提案 fail closed（`Failed`："tool proposals require a tool registry"）；
  桥接拒绝（调用未暴露的工具、重复 call id 冲突）时整批不派发，并透传诊断。
  同一响应内，只有调用号、工具 ID、原名、版本与参数摘要相同才折叠。相同参数换工具但沿用调用号报 `ProtocolViolation`；不同调用号保留独立提案。这不是跨请求的效果防重。
- `enqueue_user_message(text)`（M28/DEC-068 §4.4）：与
  `AgentLoop::enqueue_user_message` **对称**的有界入队通道——同样的有界队列、同样
  的 `ResourceExhausted` 溢出语义、同样的线程安全纪律。消息在**轮边界**抽取，
  记录 `UserMessageInjected` 事件并作为常驻指令进入本轮及后续每轮请求。容量由
  `ConversationLoopConfig::max_pending_user_messages`（默认 16）界定。该通道是
  [交互协调层](interaction-coordinator.md)的 Loop 输入缝之一：协调层把输入投递给
  已在运行的 Loop，**不**创建也不运行 Loop。
- `Answered` 只代表模型给出了终态文本；它不做也不需要设备验证。需要环境副作用验证的
  设备任务仍由 `AgentLoop` 承载。

### 宿主完整 system 模板（DEC-098）

子代理委派使用 [SubagentCoordinator](subagents.md) 与显式 continuation source。
它能在子结果到达后继续当前 active run；默认 ConversationLoop 文本终态不变。

`ConversationLoopConfig::system_prompt` 可替换整个内建 System 文本，适用于「一切
发声经工具，文本仅为内部终态」的宿主。未配置时使用
[DEC-195](../decisions/DEC-195-autonomous-memory-and-data-erasure.md) 的内建 v2 模板和摘要。

```cpp
mira::ConversationLoopConfig config;
config.system_prompt = mira::ConversationSystemPrompt{
    "Replying with text does not reach anyone. Speech happens only through send tools. "
    "Tool results arrive on your next turn. Terminal text must be exactly 无事.",
    "bridge.speech.system.v1"
};
// 可选：声明模板资源摘要；不设置则使用完整 text 的 SHA-256。
config.system_prompt->template_digest = mira::digest_string("bridge.speech.template.v1");
mira::ConversationLoop loop(gateway, config);
loop.set_tool_registry(registry);
loop.set_tool_selector(
    [send_id] (const mira::AgentLoopSpec &, const mira::ModelRequest &request)
        -> mira::Result<std::vector<mira::ToolId>> {
        // 每轮读取完整请求与工具历史，也可查询有界宿主状态来调整子集。
        // 此处仅示范：发声工具执行前暴露，收到结果后本轮不再暴露。
        for (const auto &item : request.input) {
            for (const auto &part : item.content) {
                if (std::holds_alternative<mira::ToolResultPart>(part)) {
                    return std::vector<mira::ToolId>{};
                }
            }
        }
        return std::vector<mira::ToolId>{send_id};
    });
```

配置在构造时复制，运行中不替换。`text` 逐字成为唯一 System 项，不附加任何内建
作答/工具句子；`template_id` 成为该项 `provenance.source`，authority 与 TextPart
sensitivity 均固定为 Internal。只接受可信宿主配置；goal、用户队列、供应输入与
工具结果仍按原有角色和权限处理，不能经这些路径升级为 System。

`text`/`template_id` 为空或仅含 ASCII 空白，或显式 digest 全零时，`run()` 在请求
组装及宿主回调前返回 `InvalidArgument`，无 infer/工具执行，不回退内建模板。
`prompt_provenance.system_template_digest` 取宿主摘要或自动计算值；显式摘要代表
模板身份，不要求等于渲染文本的摘要。现有模板版本字段保持默认，身份的版本由宿主
`template_id` 与摘要表达。每次成功组装自定义请求产生
`ConversationSystemPromptSelected`：detail 包含组装 `request_id`、
`system_template_digest` 与 `rendered_system_digest`（实际文本 SHA-256），不含
文本或模板 ID 原文。事件沿用 best-effort 语义，组装事件不代表 infer 已派发。

动态暴露复用 [DEC-097](../decisions/DEC-097-per-request-tool-selection.md)：选择器
看见完整自定义 system 与目录，返回本轮有序子集，历史继续保留；空集、未知/重复 ID、
回调失败、重试复用及未选工具拒绝语义不变。无需在运行中替换回调或修改注册表。
覆盖提示不强制模型遵从，也不改变无工具文本结束为 `Answered` 的解析规则。
`answer` 是否外发由宿主决定，工具送达/副作用仍须宿主验证。C++ 消费者须重编译。

### 终态截断原因（DEC-065 / DEC-066，mira#100）

终态失败若由**不完整输出**造成，携带结构化的终态原因，宿主不必解析 `safe_summary`
文案（[DEC-065](../decisions/DEC-065-conversation-terminal-truncation-reason.md)、
[DEC-066](../decisions/DEC-066-conversation-incomplete-output-is-not-an-answer.md)）：

```cpp
// 续写预算耗尽（被容忍的 max_tokens 截断用尽续写额度）：
// result.terminal_incomplete_reason == mira::IncompleteReason::MaxOutputTokens
// 恢复预算耗尽（供应商报告的不完整输出）：
//   == mira::IncompleteReason::ContextWindow / Other（供应商报告什么就是什么）
// 供应商未报告原因 / 其余终态（Answered / MaxTurns / Cancelled / 其它 Failed）：
//   为空。
if (result.terminal_incomplete_reason == mira::IncompleteReason::MaxOutputTokens) {
    // 本次以「输出上限耗尽」结束
}
```

- **置位口径**：终态失败由不完整输出造成时，字段携带**供应商为该不完整输出报告的
  原因**——续写预算耗尽是 `MaxOutputTokens`，恢复预算耗尽是供应商报告的
  `ContextWindow`/`Other`；供应商**没有**报告原因时留空（不臆造）。工具预算、拒绝、
  准入拒绝、请求装配失败、取消与 deadline 等其它 `Failed` 终态**一律为空**，不误报。
- **不完整输出不是答案**（DEC-066）：供应商声明「没有说完」的响应（`status ==
  "incomplete"`）永远不作为终态答案——它携带的部分文本不进入 `result.answer`，也不
  进入 tool-history 回放。循环改走既有恢复路径（带显式反馈重试），恢复预算耗尽后
  fail closed 并带上原因。
- **与 `output_continuations` 的口径差**：计数是**过程中**被容忍的截断次数（截断后续写
  成功并答出的运行计数同样为正）；`terminal_incomplete_reason` 是**终态**原因。判终态看
  字段，看过程看计数。
- **事件面**：`ConversationSettled` 载荷带两个增量键，事件订阅方不持有 loop 结果也能
  读到终态语义——
  - `output_continuations`（int64，**始终存在**）：整 run 累计的被容忍截断次数；
  - `incomplete_reason`（string，**仅终态截断时存在**）：`incomplete_reason_name()` 的
    稳定名（如 `max_output_tokens`、`context_window`）。**键缺省**表示本次终态不是
    不完整输出造成的，消费方按键存在判定。
- **两种 limit mode 一致**：Continuous 的续写额度按连续截断段计算（完整工具轮后重置），
  终态字段与累计计数的口径不变。
- 事件 schema 本轮只做增量键扩展，未新增事件类型。

### 逐轮多模态输入供给缝（DEC-053，mira#85）

宿主工具产出的图片（截图等）经 `set_model_input_supplier` 进入下一次模型请求，
以规范 `ImagePart` 随主 User 条目发送（[DEC-053](../decisions/DEC-053-conversation-image-supply-seam.md)）：

```cpp
// 宿主侧实现：身份/纪元门控在回调内闭合；空向量是正常空态。
// 是否跨轮重放同一 ArtifactRef 由宿主在回调内决定。
mira::Result<std::vector<mira::ModelInputItem>>
supply_latest_screenshot(const mira::AgentLoopSpec &spec) {
    if (state.artifact.has_value()) {
        mira::ModelInputItem item;
        item.role = mira::ModelRole::User;
        item.content.emplace_back(*state.artifact);  // ImagePart{ArtifactRef, detail, media_type}
        state.artifact.reset();
        return std::vector<mira::ModelInputItem>{std::move(item)};
    }
    return {};
}

loop.set_model_input_supplier(supply_latest_screenshot);  // run() 前接线一次
```

- **解析时机**：每轮 `build_request` 前恰一次（工具往返完成之后、模型调用之前，
  恢复重试轮同样重新解析）；回调在 run() 调用者 worker 上同步执行，须有界、
  不阻塞，纪律与 WorkingContext 供给缝一致。
- **非可信纪律**：条目 role 必须为 `User`；内容词表限 `TextPart`/`ImagePart`/
  `FilePart`（携带工具往返/思考 part 的条目整条丢弃）；`ImagePart` 校验
  artifact 引用、`image/*` media type 与非 `Secret`。存活内容并入循环自有
  User 条目信封（Internal authority），宿主输入永不获得 System/Developer 权限。
- **有界与淘汰**（RULE-08）：`ModelInputSupplyOptions{max_items=8,
  max_image_bytes=8MiB}` 为每请求上界，超界条目按供给顺序整条丢弃并计数；
  供给内容只进入当轮请求、不进入 tool-history 回放，旧截图不跨轮累积。
- **可观察结果**：接线后每轮发 `ModelInputSupplied` 状态事件（offered/accepted/
  dropped/image_bytes/drop_reasons）；回调 Error 或异常降级为一次
  `ModelInputSupplyDegraded` 诊断（`supplier-error`/`supplier-exception`/
  `invalid-supply-options`），本轮请求不含供给内容、循环继续不阻塞。
  `ConversationLoopResult` 以 `supplied_input_items` / `supplied_input_dropped` /
  `supply_degradations` 累计全程。
- **方言**：图片字节按既有契约留在 artifact store，请求只携带 ArtifactRef；
  Chat/Responses/Messages 三方言图片线格式为既有能力，路由按
  `capabilities.image_input` 门禁（无识图能力显式失败）；Messages 方言只接受
  `ImageDetail::Auto`（默认值），其他 detail 显式 `CapabilityMismatch`。
  未接线时请求装配与既有行为逐字节一致。

### 输入复用身份标注（DEC-088）

DEC-053 契约下宿主逐轮重发同一截图是正常行为，但循环逐 run 重建，无法得知"第 N 次
看到同一内容"。`set_model_input_identity` 补一条可选的宿主身份缝：宿主自持跨轮
连续复用计数（digest / `reuse_count` / `semantic_label`），循环只负责在受控信封内
渲染标注。

```cpp
// 宿主侧实现：跨轮计数与摘要由宿主自持，返回 nullopt 表示本轮无身份。
std::optional<mira::InputReuseMeta> supply_input_identity(const mira::AgentLoopSpec &) {
    if (!state.artifact.has_value()) {
        return std::nullopt;
    }
    mira::InputReuseMeta meta;
    meta.content_digest = state.artifact_digest;   // 本轮供给内容的宿主摘要
    meta.reuse_count = state.consecutive_reuses;   // 连续相同重发次数（0=首次）
    meta.semantic_label = "screenshot";            // 原样进入提示文本
    return meta;
}

loop.set_model_input_identity(supply_input_identity);  // run() 前接线一次
```

- **解析时机与纪律**：与供给缝同拍——每轮恰一次、有界、不阻塞；异常降级为一次
  `ModelInputSupplyDegraded`（`identity-exception`），本轮不渲染标注、循环继续。
- **渲染条件**：`reuse_count >= 2`（第三次连续相同供给）且本轮存活供给含
  `ImagePart`；文本类重发不标注。满足时在循环自有 User 信封末尾追加一条
  Internal 权限的 System note 文本（永不进入 System role，宿主计数按宿主状态
  信任，循环不跨 run 观测）。
- **可观察结果**：`ModelInputSupplied` 事件附加 `content_digest`（截断至 128 字节）、
  `reuse_count`、`reuse_annotated`；`ConversationLoopResult` 以
  `supplied_input_reuse_annotations` 累计全程。未接线时请求装配逐字节不变。

### 持续模式（DEC-056，MIRA-20261015-002）

```cpp
mira::ConversationLoopConfig config;
config.limit_mode = mira::ConversationLimitMode::Continuous;
config.max_history_items = 128;
config.max_history_bytes = 2 * 1024 * 1024;
config.max_retained_turns = 64;
config.max_tools_per_turn = 32;
mira::ConversationLoop loop(gateway, config);
// 在 run 前接入宿主 compactor；必须保留最近完整轮与任务进度。
loop.set_history_transformer(compact_history);
```

持续模式忽略累计 max_turns/max_tool_executions，仍保留单次模型 deadline、每批
工具容量、恢复与输出续写上限。Continuous 的恢复/续写额度按连续失败/截断段
计算，完整工具轮后重置；累计 recoveries/output_continuations 仅作饱和 uint64
统计，Finite 仍按整任务额度。没有 compactor 时可运行短任务，历史满后明确
Failed（`history capacity exhausted after compaction`）；不静默删除事实或重启任务。

内置 System 提示由 Mira 自行决定接下哪些请求。接下目标后，只要工作可以推进，就继续行动、
复核工具结果并在重复动作前检查其是否已生效。拒绝新请求、完成已接目标或遇到具体阻塞时
使用纯文本终答。绑定人格或显式宿主 System
提示可以提供相应通道的终答约定，见 [DEC-168](../decisions/DEC-168-continuous-host-tool-and-persona-controls.md)。

每请求 budget scope=Request、max_requests=1、max_output_tokens=每轮输出上限，
不再乘累计轮次。Request scope 属 **model contract 2.0**，旧 reader 拒绝该 major，
新 reader 接受 1.x/2.x；有限模式仍发 1.0 且默认 scope 不序列化，canonical digest
保持兼容。显式 Request 准入比较本次估计，Task（默认）比较任务未结算预约。
未知 usage/价格保留账面残余与既有诊断；请求模式不提供整任务花费上限，宿主须
明确选择并管理产品策略。关闭账本仍拒绝请求；累计账目饱和而不回绕。

成功压缩提交到 loop-owned history，下一轮不会重建旧历史。连续模式额外校验
User/Assistant、call/result 完整配对和最近原始轮逐字段不变（包括签名 thinking）；
失败仍发 HistoryTransformDegraded 并回退，之后检查容量。宿主负责摘要质量、
目标/约束和已执行事实归档。`max_history_items` 为 1～254（保留两个请求条目），
`max_history_bytes` 为 canonical input 数组的序列化字节，不含像素，不等于 RSS。
检查点是压缩之后、下一次派发之前；一轮新增最多 max_tools_per_turn（1～32）
个工具，临时响应/回调分配继续由其输入边界管理。

`total_turns` 与 tool/supply/history 累计计数为饱和 uint64；`turns` 仅存最近
max_retained_turns 个记录，旧记录计入 turn_records_dropped，每轮先发
ConversationTurnRecorded。宿主仍须为事件存储制定保留策略；事件写入保持既有
best-effort 契约。retained_history_items/bytes 是最近一次请求前的 retained
history 状态，便于检测存量；终态 answer 和失败原因单独返回。

持续路径不向工具注册表永久登记 operation 墓碑：其私有入口仅允许同步向前的
ConversationLoop 消费新 gateway 请求的桥接结果，没有外部/恢复提案入口，桥接
去重和每轮一次遍历共同保证不重复派发。公开 execute 保留原 operation 去重，
retained_dispatch_count 可核对其存量。未来持久恢复或异步续派不能复用私有入口。
loop 不拥有 worker；宿主通过 kairo 启动/取消并消费 future，最终由外部 owner
shutdown。取消/期限在回调之后、响应之后和每个工具前复核。

### 工具历史压缩缝（DEC-088 后续）

ConversationLoop 持有规范化工具往返历史（ToolCallPart/ToolResultPart 条目）并逐轮
原样回放；上下文管理是宿主职责（`StandardContextManager` 只对"持有全部候选内容的
一方"可用），而宿主读不到该回放。`set_history_transformer` 补一条可选的宿主压缩缝：
每轮装配时把完整 history 交给宿主变换，以返回列表替代本轮回放。

```cpp
// 宿主侧实现示例：只压缩工具往返段，assistant 文本原样保留（角色保真）。
mira::Result<std::vector<mira::ModelInputItem>>
compact_history(const std::vector<mira::ModelInputItem> &history) {
    // 工具条目映射为 ContextItem（P5、consumed、配对键）提交
    // IContextManager::prepare，取其 item_audit 决策后按原顺序重组；
    // 配对被拆散时整对收缩。assistant 文本条目逐字透传。
}

loop.set_history_transformer(compact_history);  // run() 前接线一次
```

- **解析时机与纪律**：与供给缝同拍——每轮 `build_request` 前恰一次（history 非空
  才调用）、有界、不阻塞、run() 调用者 worker 上同步执行；返回值只替代本轮请求的
  回放。Finite 模式不改写 loop 自有 history；Continuous 按上节提交有效结果，
  并保护最近完整轮。
- **协议契约**：返回条目 role 仅限 `User`/`Assistant`，且工具调用仍须与其结果按
  执行顺序配对——供应商侧多轮工具语义依赖它。宿主须自行保证：被压缩决策拆散的
  调用/结果对要整对收缩（Layer 0 的 checkpoint 水位按单条丢弃 P5 条目，不保配对）。
- **降级与可观察结果**：Error（`transformer-error`，附 code）、异常
  （`transformer-exception`）、空结果（`empty-result`——往返历史是模型对已执行工作
  的唯一记忆，清空属静默剥离，降级处理）或结构非法条目（`invalid-item`：System
  role 或空内容）一律降级为一次 `HistoryTransformDegraded` 状态事件并回退原始
  回放，循环继续不阻塞。应用成功发 `HistoryTransformApplied`（items_in/items_out）；
  `ConversationLoopResult` 以 `history_transforms` /
  `history_transform_degradations` 累计全程。未接线或 history 为空（首个模型轮）
  时请求装配逐字节不变。

## conversation_log.hpp：会话对话投影

[DEC-016](../decisions/DEC-016-conversation-events-and-user-messages.md) 的投影 API：

```cpp
auto view = mira::build_conversation_view(event_store, session_id);
// std::vector<ConversationEntry{kind: UserMessage|AssistantSpeech|LoopOutcome,
//                               recorded_at, text, origin}>
```

EventStore 是唯一事实源（RULE-07）；投影从 `UserMessageInjected`、
`AssistantSpeech`（两者 ConversationLoop）、AgentLoop 的 `LoopSettled` 与
ConversationLoop 的 `ConversationSettled` 按会话顺序重建。
两种终态均映射为 `LoopOutcome`，保留源 EventId、时间戳与 session_sequence。
旧事件仍展示 steps；ConversationSettled 展示存在的数值字段 turns、total_turns、
recoveries、tool_executions（turns 为保留记录数，total_turns 为累计推进尝试数）。
终答取得耐久追加回执时，`ConversationSettled` 的 detail 还带 `answer_event` 和
`answer_sequence`，供[承诺记录](durable-memory-host.md#从已结算终答记录承诺)精确取证。
`ConversationLoopResult::settlement_receipt` 返回存储确认的耐久结算回执，供同步宿主定位
该事件。调用方仍须校验成功结算和关联终答。
`outcome == "Answered"` 的条目按 `tool_executions` 区分措辞：
`(terminal text + N tool call(s))` 或 `(terminal text only)`（DEC-104）。
AssistantSpeech 条目渲染 `assistant said: <text>` 与逐调用
`assistant tool call <name> <arguments> (<status>)` 行；宿主可按 Kind 映射
assistant 角色，不必全部折叠进 User。
可选计数缺失或非数值时省略；已识别事件的 detail、用户 text、发言内容或终态
outcome 不可读时返回 `mira.conversation` / `DataLoss`；其他事件不解析载荷、
继续跳过。
这是运行摘要，不是模型答案。升级后可直接重建旧日志视图，无事件迁移；缓存视图和
下游分段等派生资产由宿主按需重建。完整对话 patch、暂停/恢复语义由 M8-04 冻结，
本投影不承载它们。修复依据及证据见
[DEC-016 补充](../decisions/DEC-016-conversation-events-and-user-messages.md)、
[DEC-104](../decisions/DEC-104-assistant-speech-events.md) 与
[维护计划](../plans/maintenance-2026-11-bridge-host-feedback.md)。

## 相关文档

- [LLM API 协议设计](../design/llm-api-protocol-design.md)、
  [模型 Provider 与工具设计](../design/model_provider_and_tool_design.md)
- [Agent loop alpha 发布说明](../releases/agent-loop-alpha.md)

## 会话流式预览（DEC-049）

`InferOptions::preview_sink` / `ProviderInferOptions::preview_sink` 配合 `stream=true` 使用。
`ModelPreviewSink(request_id, UnvalidatedModelPreview)`在传输执行上下文提供至多16KiB的
**完整快照**；空快照表示新请求/尝试。调用者只校验并投递至Executor通信原语，不阻塞或运行
业务handler。回调异常计入drop，不使规范推理结果失败。取消后停止预览；终态规范响应覆盖预览。
预览没有usage权威，不能进入Memory/历史、执行工具或成为成功依据。溢出以truncated/drop表示。

两种OpenAI兼容协议均支持SSE。`ChatCompletionsSseParser`复用分帧与同步mapper，要求单choice、
稳定身份、有界文本/工具片段、有效finish_reason及[DONE]；断流失败。工具参数只在终态归约后
执行，未验证的片段不向UI投递。`ConversationLoopConfig::inference`透传请求选项，
`reasoning_effort`进入generation；结果新增`last_usage`（最后模型请求）和`tool_executions`。
`delta.reasoning` 与 `delta.reasoning_content` 共用选键与思考预算，不进入正文预览，终态经共享非流式解码
产出ThinkingPart（DEC-052）。

## Anthropic Messages增量（DEC-050 / M3-21）

`AnthropicMessagesV1Mapper`及`ProtocolDialect::AnthropicMessagesV1`使用`anthropic.messages.v1`，`request_path()`将`/messages`追加到api_prefix；官方API设`/v1`，MiniMax兼容API设`/anthropic/v1`。Provider仍为`OpenAiCompatibleProvider`（保留原公开类名），实例内无方言回退。`HttpRequest::credential_scheme`默认Bearer；Messages选择ApiKey，经SecretRef在transport内生成x-api-key，另加anthropic-version:2023-06-01。应用不得把Key放入普通headers；transport拒绝x-api-key/authorization与换行注入，跨origin重定向剥离凭据。

文本、Auto细节内联图片、普通client工具、工具结果可表达；`max_output_tokens`必须明确且非零。seed、service_tier、continuation、store=true、非Text输出/文件和未知内容显式拒绝。M3-21 初版不支持 reasoning_effort / thinking；DEC-051 增量的当前契约见下节。`AnthropicMessagesSseParser`复用有界framer/preview，要求message_start、block start/delta/stop、message_delta及唯一message_stop；EOF无终态为AmbiguousCompletion，工具JSON在block stop时完整解析。usage的已知计数须非负且不回退，额外metadata保留兼容性；input_tokens加上cache read/creation后进入上下文用量。

测试`mira_m3_anthropic_test`包括所有双片切点、逐字节工具、错误/越界/EOF、真实socket认证及注入拒绝。`mira_m3_messages_probe`仅在显式私有环境变量MIRA_MESSAGES_PROBE=1时发起一次付费请求，Key经环境引用读取，图片仅用公开合成夹具；默认不属于ctest且拒绝运行。

## Messages 自适应思考（DEC-051）

宿主通过 profile.capabilities.generation.thinking / reasoning_effort 声明能力，设置
ModelGenerationOptions::thinking（Disabled / Adaptive），或 ConversationLoopConfig::thinking。
Messages 输出 thinking.type 与 output_config.effort；Minimal 没有映射，明确拒绝。
ReasoningEffort 新增 XHigh / Max。模型是否接受档位是宿主能力声明，不是协议自动发现。
ThinkingPart 保留正文、签名或 redacted data，规范 JSON kind/type=thinking。
SSE 思考不进入文本预览，仍受累积文本预算和终态验证；完整 assistant 回填发生在同一
harness 内的工具循环，不会将思考作为答案或动作执行。legacy enabled/budget_tokens 与
between_tools 暂不提供。其他方言显式拒绝 thinking；旧契约读取器遇到新内容应失败闭合。

## 方言思考输出（DEC-052）

Chat Completions 与 Responses 把模型思考输出映射为与 Messages 同语义的有界
ThinkingPart，消除"开启思考无效果"的静默降级：

- Chat Completions 非流式：`message.reasoning` 或 `message.reasoning_content` 的首个非空
  字符串 → `ThinkingPart`（signature 恒为空、redacted=false），位于 MessageOutput 之前；
  JSON 成员顺序决定“先到”字段，镜像字段只保留一个输出。越界思考文本按
  `ProtocolViolation` 返回，不静默截断。
- Chat Completions 流式：`delta.reasoning` 与 `delta.reasoning_content` 均可用；首个非空
  别名锁定后，后续镜像字段不重复计量或预览。思考不进入正文预览、不计入 `text_deltas`。
- 两条路径的思考选键层上限为 4 MiB，流式还受 `max_accumulated_text_bytes` 的较低配置约束。
  这不是可通过的单串长度：同步响应、单个流事件和流合并后的终态仍须通过 JSON 解析
  （单串上限 1 MiB、整包上限 4 MiB），流事件和预览另有各自限制。
- Responses 终态（同步与 SSE 共用）：`reasoning` item 的 `content[]` 中
  `reasoning_text` → `ThinkingPart{redacted=false}`；无原始内容时 `summary[]` 中
  `summary_text` 按 redacted 语义保留摘要（`redacted=true`）；两者皆无（如仅
  encrypted_content）保留 UnknownOutput 摘要回退。malformed 数组/分片失败闭合。
- Responses 流式：接受 `reasoning_summary_part.added/done`、
  `reasoning_summary_text.delta/done`、`reasoning_text.delta/done`，只做 item 身份
  校验与共享 reasoning 字节预算 enforcement；权威思考内容一律来自终态 body。
- 回放门控：工具循环按 `dialect_accepts_thinking_replay(profile.dialect)`（仅
  Messages 为 true）决定是否回填完整 assistant 内容；两方言思考输出仅作可观测
  输出，不做权威历史输入，工具轮沿用 ToolCallPart + tool result 回放。

## 可选实时思考预览（DEC-055）

设置 `InferOptions::thinking_preview_sink` 或
`ProviderInferOptions::thinking_preview_sink`，同时开启 `stream=true`。回调接收
`ModelRequestId` 与 `UnvalidatedModelThinkingPreview{text, dropped_updates, truncated}`。
它是供应商公开思考文本的完整最新快照，最多 16KiB，UTF-8 字符边界裁掉旧内容。
每次请求/尝试空快照清除旧内容，取消后不再调用；消费方只做有界校验与 Executor
通信投递。异常计入 `last_sse_stats().thinking_preview_drops`，不改变规范推理结果。

与上文仅正文的 `preview_sink` 独立：旧调用方不接收思考或新的正文回调。Chat
`reasoning_content`、Messages `thinking_delta`、Responses reasoning item 的
`reasoning_text.delta` 可预览；signature/redacted/encrypted 数据与 Responses
summary-only redacted 内容不提供。没有公开思考时只有清空，不制造内容。

解析器 `take_thinking_preview()` 返回待消费片段（消费后清空），由 Provider 归并为
完整快照；该片段 API 与 sink 快照语义不同。丢弃旧内容是呈现预算，不改变规范
ThinkingPart、usage、终态验证或工具执行。ConversationLoop 通过现有
`config.inference` 透传此回调。预览不持久化，不进入 Memory，不具备决策权威。

## 原生工具目录

以下为内部组件，不是[公开服务](managed-conversation.md)的另一种装配方式。`ToolCatalog::create` 和 `combine` 在过滤或分页前检查原生及 MCP 的全部成员。`exec/read/write/edit/grep`、等待、发现、子任务、记忆、受管对话、Workflow、人工输入和供应商托管名均保留。离线 `mira_mcp_digest` 遇到保留名或清单内碰撞时失败且不输出摘要。

名称碰撞键保留大小写，将点号和连字符换成下划线，非空且不以 ASCII 字母开头时加 `tool_`。例如 `decide.follow-up` 与控制名 `decide_follow_up` 冲突，`1.status` 与 `tool_1_status` 也不能共存。碰撞键只用于拒绝歧义，不改签名或派发目标；返回的工具名仍须精确匹配请求原名。

`<mira/tool_catalog.hpp>` 提供 `ToolCatalog::create(trust, modules)`。部署时在 `ModuleTrustConfig::host_provided_allowlist`
明确授权模块 ID。每个 `HostToolModule` 提供 `HostProvided` 清单及成员名到 `BuiltinToolHandler` 的一一映射。
传入 `view(environment.capabilities(), grant)` 获取任务专用注册表，供 `set_tool_registry` 使用。
`grant(module_id, member, args)` 的空指针表示可见性检查，非空表示实际参数，执行前及交回结果前复核。
回调需有界、线程安全，宿主负责资源隔离和实际副作用验证。视图共享模块并发额度，单个结果同时受模块字节上限和桥接上限约束。
样例见 [目录测试](../../tests/m40/tool_catalog_test.cpp) 和 [模块构造](../../tests/m40/host_tool_fixture.hpp)。

## 接入已有 MCP 会话

宿主已建立 MCP 连接时，将该连接的 `McpServerListing`、带签名和资源限额的 `McpAdmissionOptions`、
`IMcpToolTransport` 实现及撤销令牌传给同一个目录。凭据留在传输适配器。以下变量由连接所有者持有。

```cpp
kairo::StopSource generation;
trust.trusted_out_of_process_signers = {trusted_signer};
trust.verifier = &verifier;
mira::McpToolSource source{listing, options, executor, transport, generation.get_token()};
auto catalog = mira::ToolCatalog::create(std::move(trust), std::move(modules), {source});
if (!catalog)
    return catalog.error();
config.tools = mira::ManagedToolBinding{catalog.value(), authorize_tool};
```

签名者白名单从部署配置读取。`verifier` 必须对清单摘要验证签名，调用 `create` 时保持有效。
`generation` 随连接保存。断线、清单变化或关闭时调用 `generation.request_stop()`，旧视图停止暴露该连接，
拒绝新调用并丢弃迟到结果。重连需新令牌和重新准入。撤销不回滚已发送的请求。

传输须检查 `McpInvocationProbe`，能解除阻塞并在发送前复核平台授权。若共用 Executor，需为传输预留可运行的 worker。
关闭时先停止接收和撤销连接，关闭会话并释放视图与目录，由外部所有者在 worker 之外执行 `executor.shutdown(true)`，
之后再销毁传输。
可运行示例见[模拟传输](../../tests/m40/mcp_fixture.hpp)和[混合目录测试](../../tests/m40/mcp_catalog_test.cpp)。

### 由 Mira 建立 MCP HTTP 会话

链接 `Mira::net_transport` 并包含 `mira/adapters/net/mcp_http_session.hpp`。外部 owner 建立并启动
`SocketHttpTransport`，提供 TLS 工厂和凭据解析器。以下片段在部署阶段运行，`session` 是 owner 的成员，
`trust` 和 `options` 来自同一份可信部署配置。不要使用服务自报的签名者或让模型修改端点。

```cpp
mira::adapters::net::McpHttpConfig endpoint;
endpoint.endpoint = "https://tools.example.org/mcp";
endpoint.authorization = mira::SecretRef{"tools-credential"};
endpoint.limits.allowed_hosts = {"tools.example.org"};
auto opened = mira::adapters::net::McpHttpSession::connect(http, endpoint, context);
if (!opened)
    return opened.error();
session = std::move(opened).value();
auto catalog = mira::ToolCatalog::create(trust, modules, {session->source(executor, options)});
if (!catalog) {
    auto cleanup = session->close(context);
    if (!cleanup)
        return cleanup.error();
    return catalog.error();
}
config.tools = mira::ManagedToolBinding{catalog.value(), authorize_tool};
```

每个连接建立一次共享目录。关闭时先停止新请求，调用 `session->revoke()`，收拢回合、执行视图和目录，
再用有效的控制上下文调用 `session->close(context)` 并处理失败，最后关闭 HTTP 和 Executor。
析构只做本地撤销。断线或服务端清单改变后重新执行以上部署步骤，用新会话重新准入，不复用旧视图或自动重做工具。

当前支持 2025-11-25 的 POST JSON 和有限 SSE 响应，处理分页、会话 ID 和 DELETE。
工具描述须符合 M7 子集。优先返回 `structuredContent` 对象，缺省时仅保留文本块的 `type`、`text`。
初始化之后，若 SSE 回复在结果到达前中断，且最后一个完整事件提供可用游标，Mira 只通过带 `Last-Event-ID` 的 GET 续取一次。沿用原调用的会话、截止时间和剩余字节预算，不重发工具 POST。游标限 1 到 1024 字节的可见 ASCII。无有效游标、第二次中断或回复不匹配时撤销该代。
服务声明 `capabilities.tools.listChanged` 为真时，Mira 在列举前建立独立 GET。每个监听占一个阻塞 I/O worker，须另留至少一个给业务请求，例如 `SocketTransportConfig{"mcp-io", 2}`。容量不足时拒绝连接。服务返回 405 时仅处理带内通知。其他情况下监听断线、空闲超时、超出响应或事件预算、清单变化和未经请求的回复均撤销旧目录。监听建立后按 `idle_read` 限制相邻数据间隔，服务需要及时发送心跳。关闭会排空监听再删除会话。
不接收服务器主动请求。部署方发现变化也应主动撤销。取消不会回滚已经发出的调用。禁用重定向，明文仅供显式允许私有地址、无代理和无凭据的 `127.0.0.1` 测试。
参见[独立进程联验](../../tests/m40/mcp_http_test.cpp)。其中的模拟验签器仅用于测试。

### 固定公钥验证进程外清单

当链接 `Mira::openssl_transport` 且定义了 `MIRA_HAS_ED25519_VERIFIER` 时，可以包含
`mira/adapters/net/openssl_module_verifier.hpp` 并使用 `OpenSslModuleVerifier`。
部署方从可信来源获得签名者、公钥、经审核的端点和离线签名。公钥为原始 32 字节，签名为 64 字节，均用带填充的标准 Base64。

```cpp
using Verifier = mira::adapters::net::OpenSslModuleVerifier;
Verifier verifier(Verifier::PublicKeys{{signer, public_key_base64}});
trust.trusted_out_of_process_signers = {signer};
trust.verifier = &verifier;
options.signer = signer;
options.signature_algorithm = "ed25519";
options.signature = signature_base64;
auto catalog = mira::ToolCatalog::create(trust, modules, {session->source(executor, options)});
```

离线审批时先用 `convert_mcp_listing_to_module` 转换审核过的清单和准入选项。转换要求签名字段非空，计算待签消息时可填占位文本。
对 `tool_module_unsigned_manifest_digest(manifest).bytes` 的 32 字节用 Ed25519 一次签名，勿转成十六进制文本或再次哈希。
签名者、算法、工具描述和资源预算都参与摘要，实际签名字段排除在外。端点及凭据由部署方单独绑定。
保持验证器存活到准入结束。没有该适配器时需提供部署方自己的验证器。
[受管调用示例](../../tests/m40/managed_tools_test.cpp)使用离线签名联验整个发现和调用过程。

### 在命令行准备离线签名

`mira_mcp_digest` 复用 HTTP 适配器的 `parse_mcp_tool_descriptor` 和 M7 转换器。将审核过的各页 `result.tools` 数组按发现顺序拼成一个 JSON 数组，保存为 `tools.json`。命令不访问服务器，无法判断是否遗漏分页。实际发现的清单必须与离线审批内容匹配。

```json
[
  {"name":"remote_read","description":"Read status",
   "inputSchema":{"type":"object","additionalProperties":false},
   "annotations":{"readOnlyHint":true}}
]
```

依次指定模块 ID、签名者、并发上限、结果字节上限和文件路径。命令使用模块版本 `1.0.0`。以下 Linux 示例使用 OpenSSL 3、`xxd` 和已有的 Ed25519 私钥 `signer.pem`。先将命令输出还原为 32 字节再签名。私钥留在离线审批环境。

```bash
set -euo pipefail
cmake --build build/debug --target mira_mcp_digest
build/debug/mira_mcp_digest office.status office 1 4096 tools.json | xxd -r -p > digest.bin
test "$(wc -c < digest.bin)" -eq 32
openssl pkeyutl -sign -rawin -inkey signer.pem -in digest.bin | openssl base64 -A
echo
openssl pkey -in signer.pem -pubout -outform DER | tail -c 32 | openssl base64 -A
echo
```

第一行 Base64 是签名，第二行是 Ed25519 原始公钥。仅对确认类型为 Ed25519 的密钥使用上述原始公钥提取方式。部署者应独立核对公钥和端点。签名只覆盖转换器使用的内容，包括工具名、描述、输入规格、风险映射和模块预算。服务器其他字段不会因此获得信任。

### 按请求发现工具

将 `catalog->view(environment, grant)` 返回的视图交给 `ConversationLoop` 或 `AgentLoop` 的 `set_tool_registry`，
也可以通过 `ManagedConversationConfig.tools` 绑定。默认使用当前模型档案的工具数和上下文估算，预留当轮输出。
能容纳时直接发送全部可见规格。超出时优先保留内建工具，加入 `discover_tools` 和 `load_tools`。
前者可用 `query` 对名称和描述做子串匹配，分页按返回的 `next_offset` 继续。后者接受 `{"names":["read_status"]}`，
替换下一轮的外部工具集合，空数组卸载。模型至少要能容纳两个控制工具和一项加载工具。槽位紧张时内建工具也通过同一目录按需加载。
显式 `set_tool_selector` 全权选择本轮工具，选择失败时禁止回退。示例见[两种 Loop 的集成测试](../../tests/m40/loop_discovery_test.cpp)。

子任务在 `SubagentToolAccess::Discover` 下可由 `create_resources` 为当前子任务创建独立的 `catalog->view`，
放入 `SubagentResources.tools`。子任务保留当前授权的只读模块条目，排除委派工具和宿主附加的内建工具。
该用法不能与 `tool_catalog`、`authorize_tool` 或 `search_tools` 混用。需要副作用的子任务仍通过 `SubagentTool` 绑定验证器。
示例见[子任务调用测试](../../tests/m35/m35_subagent_tools_test.cpp)。

`WorkflowRuntime::set_tool_registry` 接收同样的任务视图。Workflow 通过 v1.1 `toolref:名称` 直接解析工具，
无需预先调用发现工具。授权变化时应保留实时检查。参见[暂停和恢复测试](../../tests/m40/workflow_catalog_test.cpp)。

### 在 Workflow 恢复时更换工具

`set_tool_registry` 可以换入等价的任务视图。运行在派发前复核步骤绑定的 ID、版本、规格摘要和副作用标记。撤权、移除视图或换版会触发步骤失败和已有恢复策略。需要使用同名新版本时重新创建运行，让定义的引用兼容性检查重新生效。中断的写操作仍须先检查结果。

需要在交互式运行中改用其他工具时，按 [DEC-024](../decisions/DEC-024-conversation-patch-execution.md) 使用 `patch_run`，`StepArguments` 的 `Set` 值包含替代工具的裸名称和完整实参。工具必须存在于当前授权视图，写操作要求步骤已声明验证谓词。原步骤没有验证谓词时可以选择只读工具。参见[目录恢复测试](../../tests/m40/workflow_catalog_test.cpp)。

### 对话流式失败（M46-04）

Messages 流生命周期或累积解析超限仍返回 `ModelDomainCode::StreamLifecycleViolation`（`DataLoss`）。
循环不再把流式失败改为非流式重发，也不在网关放弃后自行重试。已获得匹配响应后的语义修复、续写属新请求，另受各自预算限制。

### 由 Mira 建立 MCP stdio 会话

链接 `Mira::net_transport`，包含 `<mira/adapters/net/mcp_stdio_session.hpp>`。Linux 构建检测到可关闭继承描述符的进程启动接口时公开 `MIRA_HAS_MCP_STDIO`。仅传入由部署者独立批准的可信程序与非敏感参数。程序以宿主的系统权限运行，继承工作目录，使用空环境，标准错误定向到空设备。进程许可独立于发现后核对的签名。

```cpp
#ifdef MIRA_HAS_MCP_STDIO
using namespace mira::adapters::net;
McpStdioConfig server{"/opt/example/bin/status-mcp", {"--stdio"}};
auto opened = McpStdioSession::connect(executor, server, context);
if (!opened) return opened.error();
auto &connection = *opened.value();
// 与 HTTP 相同，交给 ToolCatalog::create 进行验签。
auto source = connection.source(executor, admission);
#endif
```

每代一个 kairo I/O worker，每次只接受一个交换，建议清单声明 `max_concurrent=1`。逐行读取 JSON，单帧受 `JsonLimits` 文档预算约束。初始化和每次调用默认分别有 30 秒总预算，调用方可设置更短期限。断线、清单变化、在途取消或超时会停用整个连接。由外部 owner 调用 `revoke()`，排空视图和目录，再 `close(context)`，最后关闭 Executor。关闭会回收进程，即使调用上下文已取消。重连需创建新会话并重新验签。避免循环重连，已停止 worker 的注册信息保留到 Executor 关闭。

## 受管模型交接

[唯一宿主服务](managed-conversation.md)不直接把正文传给自定义 Provider 的 `infer`。适配器须重编并显式覆写 [IModelProvider::accept](../../include/mira/provider.hpp)，否则默认拒收，不回落到 `infer`。下面适用于能同步承担一次确定请求的实现，如[内置适配器](../../src/model/model_provider.cpp)。

```cpp
mira::Result<mira::ModelResponse> accept(mira::ModelOffer &offer,
                                        const mira::OperationContext &context,
                                        const mira::ProviderInferOptions &options) override {
    if (const auto *request = offer.take())
        return infer(*request, context, options);
    mira::Error error;
    error.code = mira::ErrorCode::Cancelled;
    error.safe_message = "model request withheld";
    return error;
}
```

只在 `accept` 的调用线程和调用期内借用 `offer` 和请求。准备就绪才取件；第一次尝试即耗尽，空指针表示未交接，不能发送。不得缓存、排队后另取或异步持有。成功取件即承担原操作，不能重试、改用另一来源或声称尚未交接。此时还不证明网络已写出；异常或超时未获确证时保留原号核对。普通内部网关直接使用 `infer` 不构成宿主对话入口。

## 模型尝试查证

[M46-04](../plans/m46-conversation-capability.md) 的只读查证路径已列入清除清单，不作为适配要求。现存临时实现使用 [IModelProvider](../../include/mira/provider.hpp) 的 `lookup_attempt`，不是另一种 `infer`。仅当受信适配器能从原操作、实际请求和来源快照定位可靠的终局证据时才覆写。以下 `read_receipt` 代表适配器已有的只读凭据来源，**不是** Mira 内置函数或供应商通用协议。

```cpp
mira::ModelAttemptReceipt lookup_attempt(mira::ModelRequestId request,
                                        const mira::OperationContext &ctx) override {
    if (ctx.cancelled_or_expired(mira::Timestamp::now())) return {};
    auto receipt = read_receipt(ctx.operation, request, ctx);
    return receipt.value_or(mira::ModelAttemptReceipt{});
}
```

查询须服从协作取消和期限，不得上传、发起新推理、重试原调用或凭查询参数伪造回执。回执中的 `operation_id`、`request_id` 和 `profile_digest` 应来自原尝试。`Unsent` 要求肯定未发且不可能稍后发出，不得附带用量或实际模型。`Responded` 代表有终局响应，可附 `usage` 和 `resolved_model`，不是答复或费用承诺。仅知排队、已发送、查无记录或无法证明均返回 `Unknown`。默认实现及 `make_chat_provider` 不做网络查询。新增虚方法后需重编所有适配器。见[受理与授权](managed-conversation.md)及[受控 Provider 示例](../../tests/m46/m46_public_work_test.cpp)。

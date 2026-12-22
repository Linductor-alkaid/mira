# DEC-267 对话对象的偏好归属社交记忆

> 状态：Accepted
> 日期：2026-12-09
> 负责人：Mira Maintainers
> 工作项：M30-05、M30-38
> 依据：[DEC-140](DEC-140-source-account-identity.md)、[DEC-185](DEC-185-advisory-preference-recall.md)、[DEC-266](DEC-266-autonomous-agent-decisions.md)

**2026-12-21 新阶段适用范围**（[DEC-294](DEC-294-product-baseline.md)）：
`M-01`、`M-05` 延续发言者偏好归属社交画像。
旧 `User` 数据的审核与擦除责任不构成并行写入或召回路径，存量处置需另行确认。

## 决策

外部消息中发言者陈述的偏好属于该发言者的社交画像。宿主从受信入口取得环境和来源账号，
通过 Social Directory 解析稳定对象。Mira 自行选择保留或略过证据，在与该对象互动时自行
权衡证据、当轮请求和自己接下的目标。画像以低优先级 `RetrievedMemory` 进入 Gateway，
标注 `applies_to=current-speaker` 和 `use=advisory`。宿主人格和任务目标走各自的准入路径。

Linux `mira_memory_chat` 是单一受信本地入口。它使用状态目录中现有的稳定本地账号和宿主环境。
首批画像字段为交流语言和回答风格。解析器从第一人称自述、前后变化自述或带受支持键的直接
偏好陈述提取原文值。约定键兼容 `answer.language` 和 `answer.style`。模型通过
`retain_preference` 选择当前输入的候选，答复成功后按已登记的发言者证据写入画像。
后续按当前对象和字段取回最新有效自述。显式擦除按当前对象和精确字段处理。

既有 User 偏好保留精确审核和擦除能力。自动社交召回只读取 SocialObject 证据。账号绑定
必须来自受信入口，消息正文中的账号、昵称和第三人称描述不能建立发言者绑定。其他宿主
需要从自己的入口提供同样的来源证明。旧版本用 User 范围取得的验证结果单独保留。

Mirage 隔离服务在同用户本地 IPC 入口验证同一契约。普通对话结算后发起有界记忆判断，
下次普通对话可读取该本地发言者的画像。产品合并和其他消息入口的账号绑定仍待交付。

## 普通对话中的自然表达

CLI 普通对话遇到固定句式之外的表达时，Mira 可用 `retain_social_preference` 选择一个支持的
字段，并引用当前发言中的原文。当前限于交流语言和回答风格。Mira 判断发言是否表达此人的
长期偏好，并自行选择是否记住。宿主验证字段、原文和当轮结算，再交给既有社交属性写入入口。
按固定句式解析的自述沿用 `SelfReported`。自然表达保留原句及 `Inferred`、`Unverified`
标记，让后续交流可以判断证据强弱。CLI 从同一对象的精确字段查询结果中选取最新断言，作为可选参考。

Mirage 隔离服务复用既有普通对话结算的 Kairo driver。对成功且仍有效的当轮输入，用同一
Gateway 调用让 Mira 返回 `skip` 或一个字段与引文。固定句式继续使用 `retain` 或 `skip`。
两个宿主复用 `ground_social_preference` 核对自然表达的字段和当前消息的逐字引文。持久化
通过同一社交目录完成，按当前发言者和字段选取最新自述或推断，向普通对话提供来源、验证等级
和实际准入回执。Session Episode 的结算独立于画像选择。

## CLI 普通消息的发言者证据

M30-36 将发言者登记扩展到 CLI 已投递的普通消息。`ConversationLoop` 持久写入
`UserMessageInjected` 后，宿主从当前 Session 和 Task 读取唯一匹配的事件，核对正文
与受信入口投递的文本，再沿 DEC-142 为该账号登记发言者。登记涵盖已投递但模型未能
作答的轮次。它只建立来源归因。画像写入仍由 Mira 的选择和答复成功触发，并复用同一
消息位置。配对目录也支持读取此前写入的 `mira.social.message.received.v1` 原文事件。
CLI 处理 4096 字节以内的消息作为社交证据。正文由原对话事件持有。

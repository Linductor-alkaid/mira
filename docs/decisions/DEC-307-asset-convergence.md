# DEC-307：收窄宿主契约，保留平台能力，撤独立装配与时序规则引擎

> 状态：Accepted · 日期：2026-12-21 · 负责人：Mira Maintainers
>
> 冻结里程碑：[M43-07](../plans/m43-convergence-plan.md) · 替代 [DEC-037](DEC-037-temporal-policy.md) 及 [DEC-046](DEC-046-entity-vocabulary-alignment.md) 的独立规则事件与后续 `entity_key` 映射计划

## 背景与问题

[DEC-301](DEC-301-conversation-cutover.md) 已确定唯一服务和旧版退出。现行服务头（`99fea7e6:include/mira/managed_conversation.hpp:4`）仍引入可直接调用的循环，安装测试（`99fea7e6:tests/consumer/CMakeLists.txt:25`）还要求三种独立装配。Mirage 直接使用源码。另有两套编入 Core 的运行时并非完整服务所必需，证据及判断边界见[资产收敛 §1–3](../design/asset-convergence.md)。

## 决策

1. **只支持同一套宿主契约，不提供独立编排 SDK。** 源码和安装包均只向宿主提供完整服务、控制查询和必要适配契约。保留分库及链接所需依赖，不把实现目标作为宿主装配接口。示例只保留完整接线、离线 MCP 摘要两种用途；撤其余 17 个独立示例目标及 RuntimeBaseline，必要的行为验证转到新版。
2. **撤独立时序规则引擎，包括规则执行与归纳晋升。** 暂不另建替代引擎。保留现场投影、Mirador 连续观察、环境图、Workflow 验证及必要的低延迟控制。按 [P-04](../design/product-requirements.md) 保留模拟器和跨平台验证，撤旧 Android 桥与 ABI；后者是既定范围，不以无人使用为理由。

## 备选方案

- 只改安装清单或只撤七个操作：源码消费仍能拿到内部类型，且正向消费可能缺头。强行合成单库也不解决公开声明泄漏。
- 示范程序全部保留但默认不构建：仍要维护已弃用的装配契约。只保留独立时序推断、不做学习：依旧需要单独维护规则来源、实体历史和动作解释，目前没有找到相应产品调用。

## 影响与风险

不再支持宿主自行拼装和基线命令演示，失去独立的通用规则计算能力。不能声称 Workflow 能等价替代规则引擎。收窄过度会破坏静态链接、平台接入或取消验证，须分别核对实现依赖、公开调用和实际行为。原有版本管理与[视觉集成边界](DEC-291-agent-perception.md)仍适用；实施时另评具体公开契约和策略差异。

## 验证方式与关联工作项

[M43-07](../plans/m43-convergence-plan.md) 按[资产收敛 §5](../design/asset-convergence.md)验证正反向消费、模拟器、场景证据和平台构建。仅确认规划，未授权实施，未完成运行验证。

2026-12-21：[M44-01](../plans/m44-public-contract-and-retirement.md) 获授权实施第 2 条。破坏性删除 `temporal_policy.hpp` 全部声明及 `mira.policy.*.v1` 规则与事件，不提供替代入口，不重用 schema 名。保留 Workflow 事件族和观察输入校验，不改变其版本。

2026-12-21：[M44-02](../plans/m44-public-contract-and-retirement.md) 实施第 1 条中的基线裁撤。破坏性删除 `runtime_baseline.hpp` 的 `RuntimeBaseline` 及全部 `Baseline*` 声明、实现和最小示例；不提供别名或基线命令转换。没有持久化格式变更。`MiraRuntime`、Kairo 和模拟器留作内部实现与行为验证，非新增宿主入口。

2026-12-21：[M44-03](../plans/m44-public-contract-and-retirement.md) 实施第 1 条的示例裁撤。移除其余 16 个独立目标和安装三例，终端不再提供 `--inspect-file`、两种手动遗忘命令或 `--serve-commitments`；保持标准输入打开即可无入站履约。原目录身份不完整不再以人的 UUID 补 Agent ID。仅保留 `--message-ids` 输入格式选项。`mcp_digest` 是离线清单工具，不赋予调用资格。

2026-12-21：[M44-04](../plans/m44-public-contract-and-retirement.md) 实施旧 Android 桥裁撤，替代 [DEC-005](DEC-005-observation-coordinate-host-boundary.md)、[DEC-012](DEC-012-host-adapter-feedback-round1.md)、[DEC-013](DEC-013-transport-export-and-image-media.md) 中旧桥专属条款，不撤通用输入时长、帧元数据或传输能力。撤 Host ABI v1、适配器、分发器、安装导出、专用假宿主及测试；按 [DEC-043](DEC-043-architecture-policy-and-baseline.md) 同步撤 `android_adapter` 登记与 tests 依赖边，不刷新基线。保留通用环境和派发行为验证、NDK 两架构交叉构建与安装消费，不以旧 Miracle 兼容或实机运行作为本批交付。

2026-12-21：[M44-05](../plans/m44-public-contract-and-retirement.md) 将共享内部头收至 `src/internal/mira`，仅仓内实现和测试加私有搜索路径。按原有模块归属登记其中的网络和宿主头，检查器按实际搜索路径和最长前缀识别单文件归属，避免将宿主头误判为 Core；不添加依赖边、不刷新基线。旧整轮装配仅作非安装的行为验证夹具，不链接到新服务。保留静态分库；公开摘要、敏感度、模型适配、人工 Workflow 定义，不公开可写库、路由装配或运行器。安装和源码共用 `include/mira`，不依赖隐藏宏。

2026-12-21：[M44-06](../plans/m44-public-contract-and-retirement.md) 落实保留分库与必要依赖。按实际静态 OpenSSL 目标补齐安装包的 `LINK_ONLY` 依赖，不按请求开关强制所有平台查找。消费者直接使用已提供的可选适配器；不新增公共头、旧名兼容、运行入口或依赖版本。声明边界与运行能力分开验收。

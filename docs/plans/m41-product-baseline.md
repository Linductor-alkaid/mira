# M41：产品需求重新固化

> 状态：Completed
>
> 负责人：Mira Maintainers
>
> 所属计划：[Mira 实施总计划](mira-implementation-plan.md) · 架构收敛与产品重构阶段
>
> 更新日期：2026-12-21
>
> 前置：四阶段审计已获维护者确认；Mira 基点 `99fea7e6`，审计宿主 Mirage `b160389f`。
>
> 交付：产品需求基线 1.0，不发布二进制或宿主版本。

## 目标、范围与非目标

交付一份无需阅读旧审计即可判断产品行为的[需求基线](../design/product-requirements.md)，
保留各次修订与仓内旧契约的区别。依据 [DEC-294](../decisions/DEC-294-product-baseline.md)
和维护者审计确认。本轮不定类图、接口签名、表结构、性能数值、迁移脚本或具体裁撤批次；
不改源码、测试、历史数据、依赖或宿主。

## 工作项

- [x] `M41-01`：基线第 1–3 节定义个体、唯一入口、任务负责人、交付、承诺及自主边界。
- [x] `M41-02`：第 4–7 节定义六类记忆、工具、模型、Workflow 与运行保障，第 8 节给出跨域反例与未定项。
- [x] `M41-03`：核对 25 组及 4 份补审与需求编号，明确历史差异，完成文档检查。
- [x] `M41-04`：维护者评议合并后的基线与 DEC-294，记录修订、决策状态及受影响文档的同步结果。

## 审计到需求的对照

组号保留审计次序，不是 25 个新模块或实施批次。第二列指向仓内可查的历史依据或实现位置，
第三列引用[产品需求基线](../design/product-requirements.md)。末列是面向新阶段的取舍，不是
对旧版本已完成工作的否定。标有「补审」的四行同时纳入附件。后续修订优先于早期候选方案。

| 组 | 旧依据或核对点 | 需求 | 沿用与变化 |
| --- | --- | --- | --- |
| 01 | [任务选路](../decisions/DEC-288-task-execution-strategy.md)、[独立恢复](../decisions/DEC-031-agent-recovery-orchestration.md) | I-03、G-05、W-06 | 保留任务身份、动作校验与换路；不再要求宿主启动独立恢复推理 |
| 02 | [M33](m33-autonomy-and-interruption-budget.md)、[M37](m37-independent-agent-and-delegation.md) | G-01、G-02、G-03 | 自主意向与履约分开；自维持状态仍待设计，不另设空闲循环 |
| 03 | [个体与委托](../decisions/DEC-196-agent-owned-decisions-and-social-participation.md) | P-01、P-02、I-04 | 部署责任、社会身份、披露和主动联系权限分开 |
| 04 | [M30](m30-long-term-memory-integration.md)、[M31](m31-capacity-admission-and-archival-recovery.md)、[期限表](../../src/context/memory_contracts.cpp#L372) | M-01、M-02、M-04、M-06、M-07 | 补审：检索返回即续期，按文件字节和重要性清理；情绪归经历当时的 Mira |
| 05 | [M40](m40-unified-tool-access.md)、[统一工具](../decisions/DEC-293-unified-tool-access.md) | T-01、T-02 | 补审：五项基础工具归 Mira，含旧宿主缺少的 `grep`；局部编辑不扩大权限 |
| 06 | [M38](m38-incremental-workflow-learning.md)、[增量学习](../decisions/DEC-289-incremental-workflow-learning.md) | W-01、W-02、W-03 | 补审：环境用有向图；保留已核验转移，不默认每次尝试建持久流程草稿 |
| 07 | [M39](m39-agent-perception.md)、[感知归属](../decisions/DEC-291-agent-perception.md) | W-05、P-03 | 保留来源隔离与连续感知；有效样本可复用，空列表不单独证明消失 |
| 08 | [M6](m6-realtime-control-takeover.md) | R-01、G-05 | 保留可取消控制；按相关资源接管，先重观察再恢复 |
| 09 | [事件和工件](../design/event_artifact_crash_consistency.md) | I-04、M-05、R-03 | 保留最少效果凭据和隔离回放，不借恢复复活已忘内容 |
| 10 | [工作上下文](../design/context_curator_design.md)、[使用回执](../decisions/DEC-209-authorized-memory-use-recording.md) | I-05、M-04 | 区分检索、入模、交付和披露，回执不替代检索续期 |
| 11 | [思考输出](../decisions/DEC-052-dialect-thinking-output.md)、[厂商配置](../decisions/DEC-090-profile-extra-body.md) | T-04、T-05 | 补审：保留独立预览与预算；双字段兼容仍开放，不把思考当正文 |
| 12 | [私有模型端点](maintenance-2026-11-private-model-endpoints.md) | T-04 | 按获准模型源共享许可；保留 Mbed TLS 可选适配，Mirage 目前用 OpenSSL |
| 13 | [安全契约](../../src/internal/mira/security.hpp#L74) | T-01、T-02、P-03 | 权限管理归 Mira，设备限制留平台；未接通用策略与独立确认器不作为保留目标 |
| 14 | [编码与数值](../../include/mira/json.hpp) | R-03、I-05 | 统一编码、版本和摘要语义，原操作身份不得漂移 |
| 15 | [记忆存储](../../src/storage/sqlite_memory_store.cpp) | R-02、R-03、M-06 | 保留事务、单写与背压；不把超时解释为未写，不延续生产测试开关 |
| 16 | [M2](m2-observation-simulator-android-host.md)、Android 旧接口（`99fea7e6:include/mira/adapters/android/host_abi.h`） | P-04 | 按修订整体退役专用桥，保留通用平台边界、模拟器和跨平台验证 |
| 17 | [MCP 接纳](../decisions/DEC-039-mcp-tool-module-admission.md) | T-01、T-03 | 保留两种传输，发现不等于审查；不维持独立注册表事件入口 |
| 18 | [对话偏好](../decisions/DEC-267-admit-host-dialog-preference-evidence.md) | P-02、M-01、M-03 | 延续社交画像归属，按有效时间、来源和纠错区分当前值 |
| 19 | [世界状态](../design/world_state_projection_design.md)、[导航](../../src/workflow/workflow_navigation.cpp#L755) | W-01、W-02、W-05 | 长期环境图不代替现场证据，不依赖宿主独立扫描 |
| 20 | [默认装配](../decisions/DEC-287-managed-conversation-open.md)、[后续修订](../decisions/DEC-290-unified-agent-host.md) | P-03、I-01、I-02 | 沿用 2026-12-16 的内部会话归属；从默认装配收窄为唯一装配，忙时仍可收件 |
| 21 | [运行时](../../src/runtime/runtime.cpp#L1050) | G-05、R-01、R-02 | 区分运行对象与可追溯证据；不以长期驻留完整对象防重 |
| 22 | [单层委派](../decisions/DEC-099-managed-subagent-delegation.md)、[工具扩展](../decisions/DEC-100-subagent-semantic-tools.md) | G-04、I-03、T-01 | 保留有界委派；社会副作用只由对外角色执行，必要结果必须参与判断 |
| 23 | [版本化委托](../decisions/DEC-292-versioned-delegation.md)、[统一外发](../decisions/DEC-283-shared-conversation-egress.md) | G-01、G-02、M-01 | 人格连续，改约按效果分流；固定间隔与当地日历并列 |
| 24 | [自主记忆与擦除](../decisions/DEC-195-autonomous-memory-and-data-erasure.md)、[补记](../../src/context/memory_agent_record.cpp#L129) | M-01、M-02、M-05 | 不保留并行 User 偏好路径，旧来源不能重建已忘记录，独立新证据可再学 |
| 25 | [运行时导航](../../src/workflow/workflow_runtime.cpp#L2530)、[学习设计](../design/incremental-workflow-learning.md) | W-03、W-04、W-05、W-06 | 直接嵌套，逐边核验，演练不算执行；不把发布、预演和技能包装作为调用前提 |

### 容易误读的历史条款

- **默认已经不等于并列，但仍不等于唯一。** DEC-290 在 2026-12-16 已修订 DEC-287 的会话选择权。
  公开声明（`99fea7e6:include/mira/managed_conversation.hpp:235`）仍有 `start`、`open_follow_ups`、
  `admit_turn`、`execute_turn`。目标是收回职责，不是让两个服务同时推进同一件事。
  旧装配（`99fea7e6:src/host/managed_conversation.cpp:825`）和持久路径（`99fea7e6:src/host/managed_conversation.cpp:890`）
  已能共用对话循环；仅共用这个类不构成完整验收。
- **六类记忆不等于六份历史。** 延续 [DEC-119](../decisions/DEC-119-six-memory-systems.md) 的分类和
  DEC-267 的归属。旧 `User` 记录的审核与擦除责任不意味着继续为它建立产品写入、召回或迁移通道。
  [DEC-069](../decisions/DEC-069-bounded-capacity-and-forgetting-lifecycle.md) 仍为 `Proposed`，
  不能把旧容量方案或旧实现的条数上限当作已冻结的字节预算。
- **流程可调用不等于效果已证实。** DEC-288 的步骤选路和 DEC-289 的部分学习继续有价值；
  [独立恢复请求](../../src/workflow/workflow_recovery.cpp#L1030)、每次自动建草稿和发布门禁不再是
  普遍前提。不能据此移除参数、权限、动作和结果检查。
- **台账不随需求合并关闭。** `99fea7e6` 的[同步](../../src/model/model_dialect.cpp#L764)和
  [流式](../../src/model/model_chat_sse.cpp#L111)仍取 `reasoning_content`。`T-05` 需后续实现和
  原部署复验；识别别名不能解决输出额度被思考耗尽的问题。

## 风险、后续顺序与评议门槛

没有运行时变更，不引入可变状态、公共接口、事件、执行器任务或依赖边。需求第 7 节是后续约束，
不是已完成的执行器设计。误把历史接口删掉可能中断履约，误把未决当失败可能重复交付，推测迁移
可能泄露或复活记忆。未决值和解除条件见需求第 8 节，均不得在评议时静默补默认值。

1. 产品需求基线已通过。下一阶段评议目标架构、职责、状态的唯一所有者、状态转换和最小公共契约。
2. 设计评议后再逐项提出保留、合并、退役和数据处置方案，先定行为验收与回退条件。按
   [阶段冻结协议](../project/stage_freeze_protocol.md)核对时序、权限、Kairo 路由及依赖。
3. 分批实施须另行授权。先证明 Mira 单入口可独立工作，再切换 Mirage，不能并行派发同一承诺。
   Miracle 不在本轮实施范围内。旧计划和验收记录保留，不自动续排或改为完成。

## 测试矩阵与退出条件

| 工作项 | 本轮验收方式 | 退出条件 |
| --- | --- | --- |
| M41-01 | 走读报表例子，分别在受理、改约、送达、补记时中断 | 能指出谁有权做决定、还有什么未完成、哪些行为不能重做 |
| M41-02 | 交叉核对需求第 8 节的正反例 | 能区分检索与使用、原来源与新证据、可信与获准、图与程序、演练与实效 |
| M41-03 | 核对组号、需求引用、仓内链接、标题和围栏 | 25 组与 4 份补审均有落点，所有编号可反查，文档检查通过 |
| M41-04 | 维护者评议基线、历史冲突与未定项 | 记录确认或修订，更新受影响决策及计划；未解决的产品分歧不得视为冻结 |

## 验证记录

### 2026-12-21 · M41-01 至 M41-03 文档核对

- 环境：Mira `99fea7e6` 上的 `refactor/architecture-convergence` 文档工作树，Linux x86_64，
  Python 3.14.6。未改变构建选项、依赖或模型配置。
- 走读：同一报表在可靠受理后由 Mira 续接（`I-01`），更正先拦旧动作（`I-02`），结果不明先查证
  （`G-02`），明确送达后只补登记和记忆（`I-04`、`M-02`）。对照第 8 节，演练、检索命中与领取
  子结果分别不等于执行、已入模和已用于判断。此为文本一致性检查，不是运行结果。
- 仓库根目录执行 `python3 tools/check_docs.py .` 和 `git diff --check` 通过。另按下列命令检查
  文档标题、编号与覆盖关系：35 条唯一需求，25 组、4 份补审、15 个场景；两张表分别覆盖全部需求。
- 维护者对送审稿的确认见 `M41-04`。本轮不运行产品测试、性能基准或联机验证，因范围仅为需求；
  Mira Maintainers 在后续实现获准后按第 8 节用受控故障、Mirage 设备和原模型端点分别取证。

```bash
python3 - <<'PY'
from pathlib import Path
import re
paths = [Path('docs', name + '.md') for name in (
    'design/product-requirements', 'plans/m41-product-baseline', 'decisions/DEC-294-product-baseline',
    'plans/mira-implementation-plan', 'project/glossary')]
b, m, d, *_ = texts = [p.read_text(encoding='utf-8') for p in paths]
for text in texts:
    plain = re.sub(r'(?ms)^```.*?^```[^\n]*', '', text)
    levels = list(map(len, re.findall(r'^(#+) ', plain, re.M)))
    assert levels[0] == levels.count(1) == 1 and all(y <= x+1 for x,y in zip(levels, levels[1:]))
ids = re.findall(r'^\*\*([PIGMTWR]-\d\d)　', b, re.M)
refs = lambda s: set(re.findall(r'\b[PIGMTWR]-\d\d\b', s))
groups = re.findall(r'^\| (\d\d) \| (.*)', m, re.M)
cases = [r for r in b.split('## 8.')[1].splitlines() if r.startswith('|') and refs(r)]
assert [int(n) for n,_ in groups] == list(range(1,26)) and sum('补审' in r for _,r in groups) == 4
assert len(ids) == len(set(ids)) == 35 and len(cases) == 15 and all(refs(r) for _,r in groups)
assert refs(b+m+d) == set(ids) == refs('\n'.join(r for _,r in groups)) == refs('\n'.join(cases))
PY
```

### 2026-12-21 · M41-04 维护者审查通过

- 维护者确认「对于产品需求基线审查通过」。0.1 送审稿按原文冻结为 1.0，[DEC-294](../decisions/DEC-294-product-baseline.md)
  转为 `Accepted`。第 8 节未定项仍开放，未作默认选择。M41 的四项退出条件均已满足。
- 已同步总计划和术语表，在 DEC-031、267、287、288、289 及 M37、M38 和增量学习设计中标明新阶段
  的适用范围。旧版本的验收记录和决策状态保留，未将旧工作项转为完成。
- 同上工作树及环境复跑 `python3 tools/check_docs.py .`、`git diff --check` 和上方覆盖检查，均通过。
  35 条需求均可从审计表和 15 个场景分别追溯。`tail -n +9 docs/design/product-requirements.md | sha256sum`
  核对送审与冻结正文一致：`f8a9186f6db394189de6c3816118b29e6d1937f9f3a69ff4491f1d9626e52ae8`。
- 仅验收产品定义，未运行产品测试或端点联验；补验责任及条件同上。下一阶段交付架构设计供评议，
  本次通过不授权接口裁撤、数据迁移或宿主切换。

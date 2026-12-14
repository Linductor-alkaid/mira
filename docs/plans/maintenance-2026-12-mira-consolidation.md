# 维护计划：Mira 重复实现复审与接线收束

> 状态：In Progress
> 负责人：Mira Maintainers
> 所属计划：[Mira 实施总计划](mira-implementation-plan.md)
> 更新日期：2026-12-11
> 审计基线：`857da73`（`feat/m30-memory-systems`）

## 范围与方法

盘点仓内自研的公开头、实现、平台适配和示例，再沿候选的调用链核对公开契约、测试和宿主入口。
对 349 个纳入 Git 的 C/C++ 文件做了文本扫描，去掉空行、前导注释行、预处理行和空白后，得到
44 对至少 12 行的相同片段。数字仅用于定位候选，包含惯用样板和重叠片段。对相近能力另外检查
所有权、授权、取消、恢复和可替代性。

## 工作项与验收

| 工作项 | 状态 | 发现、收束方向与验收 |
| --- | --- | --- |
| `MNT-202612-CONS-01` Embedding/Reranker HTTP | Completed | 两个 provider 重复实现 JSON POST、传输限制、trace 保存及 HTTP 错误映射。共用一处 Model 内部实现，各自解析向量和排序分数，沿 [DEC-111](../decisions/DEC-111-memory-embedding-producer-and-vector-identity.md) 与 [DEC-113](../decisions/DEC-113-hybrid-retrieval-default-wiring.md) 保持请求、批处理和返回语义。跑两个 provider 测试及混合接线回归。 |
| `MNT-202612-CONS-02` 双 Loop 输入队列 | Completed | 两个 Loop 重复实现空输入拒绝、容量判断、收件时间、队列取出和 `UserMessageInjected` 构造。沿 [DEC-016](../decisions/DEC-016-conversation-events-and-user-messages.md)、[DEC-068](../decisions/DEC-068-interaction-coordinator-and-principal-input-entry.md) 共用队列操作，保持错误域、各自的消费边界和队列所有权。跑两个 Loop 的输入回归、路由、投影及重放。 |
| `MNT-202612-CONS-03` 宿主记忆装配 | In Progress | CLI 和宿主验收程序共用单次 Loop 的有界回执收集，随后按原工作授权登记。普通 CLI 的历史、社交及交付由受管入口装配，文件技能示例继续显式接线。仓内回归覆盖重启、撤权、擦除和输入出处。外部消费者采用情况待核对。 |
| `MNT-202612-CONS-04` 混合检索示例 | Completed | 退役独立 `mira_embedding_recall_host_consumer` 构建目标及重复示例。`mira_hybrid_retrieval_host_consumer` 核对修复、改述召回的首条记录、重排和失败降级。保留 provider、投影与安装消费者回归。 |
| `MNT-202612-CONS-05` 对外会话接线 | In Progress | [DEC-282](../decisions/DEC-282-managed-text-message-delivery.md) 已接通受管文本入口及终端参考适配器。[DEC-283](../decisions/DEC-283-shared-conversation-egress.md) 让到期承诺与回复共用外发。[DEC-284](../decisions/DEC-284-managed-conversation-owns-commitment-dispatch.md) 将调度与恢复接线迁入受管入口。[DEC-285](../decisions/DEC-285-managed-conversation-memory.md) 接入记忆召回、使用记录和结算写回。[DEC-286](../decisions/DEC-286-managed-dialog-turn.md) 将默认文本轮次切为受管入口，接通历史、社交和新承诺。[DEC-287](../decisions/DEC-287-managed-conversation-open.md) 将默认持久会话的启动和资源关闭纳入 `open`。按 [M37-08](m37-independent-agent-and-delegation.md) 继续验收两个真实渠道、并行任务状态查询、耐久唤醒和渠道对账。 |
| `MNT-202612-CONS-06` 委派示例共用父会话 | Completed | 两个示例共用 profile 初始化、父会话工具注册、Gateway、准入和 Executor 关闭。保留 [M34 只读委派](../decisions/DEC-099-managed-subagent-delegation.md) 与 [M35 带副作用的自主工具](../decisions/DEC-100-subagent-semantic-tools.md) 的现有构建目标及行为验收。 |
| `MNT-202612-CONS-07` 示例构建入口 | Proposed | 评估库消费者是否需要显式关闭示例目标，核对现有构建脚本、已公布 CMake 入口和安装消费者。 |

复审中确认需要各自保留的实现边界：设备动作循环、对话循环和 Workflow 的终止条件及副作用
验证不同；会话索引引用原始消息，记忆库保存独立记录版本；固定周期恢复已复用
`PeriodicRecoveryTimer`，目标派发还管理自己的游标、再唤醒和送达对账。继续推进这些区域前按
具体重复行为评估，移除一个公开入口须有已迁移的消费者和相应验收证据。

本轮按 [DEC-209](../decisions/DEC-209-authorized-memory-use-recording.md) 统一两个仓内宿主的
回执收集。单次 Loop 结束后，宿主以原工作上下文在 Executor 中登记回执。CLI 按原有归属
规则处理社交和技能来源。按 [DEC-111](../decisions/DEC-111-memory-embedding-producer-and-vector-identity.md)
与 [DEC-113](../decisions/DEC-113-hybrid-retrieval-default-wiring.md) 合并 Embedding 与 Hybrid 示例，
验收覆盖修复、目标陈述召回、重排和降级。直接 provider、投影、准入和安装仍由独立测试覆盖。

## 验证记录

- `857da73` 上 Linux Debug 构建和全量 CTest 通过 233/233，文档检查、架构检查通过。
- `CONS-01`、`CONS-02`、`CONS-06` 实施后，`cmake --build build/debug -j 8` 与
  `ctest --test-dir build/debug -j 8 --output-on-failure` 通过，测试 233/233。两个 Loop 增加了空输入与
  队列溢出错误域校验。两种委派仍各自通过原 consumer 测试，覆盖只读结果与需要独立核验的文件发布。
- `format-check`、`docs-check`、`sbom-check`、`platform-boundary-check`、`architecture-check`
  与 `git diff --check` 通过。此轮生产实现及示例净减 56 行，保留公开头文件与原示例构建目标。
- 本轮 C++ 示例及 CMake 净减 328 行。相关回归 9/9 通过，Linux Debug 全量回归 232/232 通过。
  移除的单项 CTest 由保留的 Hybrid 消费者覆盖。安装到临时前缀后，`tests/consumer` 的四个独立
  消费者均通过配置、编译和执行。格式、文档、架构、平台边界和依赖检查均通过。
- `CONS-04` 按召回结果中首条记忆的 ID 验证排序。Linux Debug 下运行
  `ctest --test-dir build/debug -R '^mira_hybrid_retrieval_host_consumer_test$' --output-on-failure`
  通过。在临时副本中把改述查询映射到无关记录的向量后，示例在召回排序断言处以退出码 `8` 失败。
  混合检索示例、混合接线、Embedding、Reranker、记忆代理及分组召回回归共 6/6 通过。
- `CONS-03` 的外部消费者核对、`CONS-05` 和 `CONS-07` 仍待推进。Mira Maintainers 在外部宿主
  接线、QQ 测试账号及模型配置就绪后验证重启、收件去重和渠道回执，在目标平台 runner 就绪后
  复跑对应消费者。

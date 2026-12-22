# Workflow、Context 与 Recovery 的内部验证

> 状态：Active · 更新日期：2026-12-21 · 负责人：Mira Maintainers
>
> [M44-03](../plans/m44-public-contract-and-retirement.md) 撤销 [DEC-086](../decisions/DEC-086-offline-composition-hosts.md) 和 [DEC-106](../decisions/DEC-106-interaction-durable-recovery.md) 的独立装配示例及相关安装程序。

产品接线见[受管对话](managed-conversation.md)。下列测试只验证对应模块，不是可供宿主分别调用的服务。

| 行为 | 内部证据 |
| --- | --- |
| 流程动作、验证与终态 | [M9 执行](../../tests/m9/m9_execution_test.cpp)、[控制](../../tests/m9/m9_control_test.cpp) |
| 上下文构建、检索与准入 | [M4 上下文](../../tests/m4/m4_context_manager_test.cpp)、[M17 检索](../../tests/m17/m17_context_retrieval_test.cpp)、[M36 准入](../../tests/m36/m36_context_admission_test.cpp) |
| 恢复规划与动作防重 | [M4 恢复](../../tests/m4/m4_recovery_test.cpp)、[M1 派发](../../tests/m1/m1_action_journal_test.cpp) |
| 交互重启与复核 | [M29 重启](../../tests/m29/m29_restart_replay_test.cpp)、[恢复验证](../../tests/m29/m29_recovery_verification_test.cpp) |

构建和验收命令见 [M44 §7](../plans/m44-public-contract-and-retirement.md#7-m44-03-冻结只保留完整服务接线与离线摘要)。安装测试不再启动这几种装配。

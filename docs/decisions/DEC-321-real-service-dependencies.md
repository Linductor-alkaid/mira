# DEC-321：入口等待真实智能体接线，撤销临时线路的验收认定

> 状态：Accepted · 日期：2026-12-21 · 负责人：Mira Maintainers
>
> 依据：维护者复核 [M46](../plans/m46-conversation-capability.md) 后确认。关联 [M47](../plans/m47-task-convergence.md) 和[实施顺序 §2](../design/implementation-sequence.md)。

## 问题

`0cb17c0` 中，公开工作（`0cb17c0:src/host/host_work.cpp:805`）自行组装循环、决定工具和轮次，
收件库（`0cb17c0:src/storage/sqlite_intake.cpp`）另管输入关系、送达和答复经历。到期工作却接在
仅测试构建的 `TurnEngine`（`0cb17c0:tests/CMakeLists.txt:3`）。即使两边都能跑模型，也没证明同一角色、任务和记忆链路能处理来信与到期工作。

## 决定与替代范围

1. 修订 [DEC-308](DEC-308-implementation-sequence.md) 第 1 条的先后顺序。先在 B02 基础上实现共用 AgentLoop 的角色协作、任务推进和统一记忆中入口所需的部分，再装配一次 `open + receive`。B04/B05 内部工作不等 B03 验收，B03 也不等两批全部验收。保留第 2 条的全服务复验和 Mirage 切换条件。
2. 撤销 M46 §26 的退出结论及旧 `TurnEngine` 切片的交付认定。M46-05 已清除两条临时装配；当时依赖未齐，`open` 返回 `UnsupportedCapability`。现行[正式服务](../../src/host/host_service.cpp)已按 [DEC-328](DEC-328-managed-conversation-assembly-gate.md) 装配，不恢复旧线路。
3. 替代 DEC-310～315、318、320 的具体实现决定和 DEC-301、302、305 的 M46-04 附记中的临时装配。撤专用收件、按路由比较和裁决、终结工具、回复补记等机制，不撤可靠受理、更正与交接排序、原操作防重、结果不明只查证、送达后只补记的需求。保留 [DEC-303](DEC-303-task-convergence.md) 的任务目标，不指定旧执行器或事件格式。
4. [DEC-309](DEC-309-basic-tool-choice.md)、[DEC-316](DEC-316-external-timeline.md)、[DEC-317](DEC-317-role-context-and-action.md)、[DEC-319](DEC-319-environment-tools.md) 的产品决定继续有效。角色分上下文，对外消息只有一条时间线。行动范围由决策智能体决定，正文不外发；环境工具由宿主提供或 Mira 自建，不固化 `prepare_delivery`。五工具不强制选路。

## 备选、代价与验证

不把 `host_work` 改名为正式编排器，也不把旧测试引擎接回公开服务：两者都让临时状态先于真实所有者定型。整段回滚则会丢失独立的模型、工具修正，甚至复活已撤的旧逻辑。接受重构期间入口不能运行的代价，不维护双轨。

按 [M46 §27–28、§2.16](../plans/m46-conversation-capability.md) 分别核对清除与正式接线。允许替换模型、时钟、渠道等外部依赖做隔离验证；不能用另一套业务实现代替被验的智能体、任务或记忆。历史测试留作反例来源，不抵扣新验收。

## M46-05 执行边界（2026-12-21）

移除 `TurnEngine` 后，架构策略 `memory_host.roots` 同步去掉其已删除的内部头，保留 `src/host` 和公开契约的归属。不新增允许依赖、不改预算或基线。专用的友元访问、直接注入送达凭据和旧任务完成旁路随夹具撤销；保留以事件为依据的明确决定结算、通用终态与迟到操作检查。组件验证直接使用原来的工具目录、HTTP 和循环，不新建整轮夹具。

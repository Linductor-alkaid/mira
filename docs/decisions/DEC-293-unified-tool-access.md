# DEC-293 由 Mira 统一接纳外部工具并按任务授权

> 状态：Accepted  
> 日期：2026-12-15  
> 负责人：Mira Maintainers  
> 工作项：[M40](../plans/m40-unified-tool-access.md)

[DEC-290](DEC-290-unified-agent-host.md) 的统一入口自行装配内建能力。宿主需要提供平台实现和当前授权，
过去只能自行装配 Loop。允许宿主整体替换工具表会丢失 Mira 的记忆和履约能力，各 Loop 独立注册又会造成身份和权限漂移。

复用 [DEC-009](DEC-009-tool-module-boundary.md) 的清单、信任配置、Registry 和工具投影。
部署时形成可共享的目录，运行时从目录为任务创建隔离的执行视图，与当次内建工具合并。
保留模块派生 ID、版本、规格摘要和风险。冲突拒绝，禁止覆盖内建能力。会话的实时授权与模块信任分离，
向模型展示和执行前均复核授权，执行还要检查实参。重投、恢复、分段阅读与到期跟进不因目录存在而扩大授权。

首批接入 HostProvided。后续 MCP 使用 [DEC-039](DEC-039-mcp-tool-module-admission.md) 的进程外身份和调度器，
通用传输放在 Mira Adapter，宿主仍掌握凭据和进程许可。禁止通过原生回调伪装出已准入的 MCP 身份。
跨任务发现、工具经验和 Workflow 引用均以当前可用性及授权为准。按 M40 逐项验证。

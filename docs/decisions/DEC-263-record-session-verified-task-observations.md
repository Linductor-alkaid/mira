# DEC-263 将已验证任务观测写入所属会话

> 状态：Accepted
> 日期：2026-12-08
> 负责人：Mira Maintainers
> 所属工作项：M30-38、M30-04、M30-07
> 依据：[DEC-083](DEC-083-explicit-verified-fact-publication.md)、[DEC-156](DEC-156-m30-implementation-freeze.md)

协调层在任务结算后自动写入原 Session。宿主需要给真实任务的原生观测发布同范围的事实，
才能在后续任务中通过现有 Recall 和 Gateway 消费它，并登记实际使用版本。

`VerifiedFactPublisher` 与 v1 读取器新增 Session scope。其 tenant 和所属 Session ID
必须推导出与 `memory_session_scope` 相同的范围。宿主 lease 继续核验归属、当前任务与
环境世代，并验证原始 `ObservationRecorded` 是否支持该命题。有效期和事件持久化要求沿用
DEC-083。验证事件与观测事件共同作为来源，默认 Record 将匹配工作范围的 Session 事实
归类为 `EnvironmentFact`。世界事实来源目录仍由 Environment 与 Application 发布路径使用。
旧读取器会拒绝此前未支持的 Session scope，生产者和读取器须采用支持该范围的版本。

Linux 命令行宿主以显式选定的普通文件大小检查验证链路。工具参数为空，只返回一次实际
读取的字节数。宿主发布有时效的历史观测，等待任务结算后的 Record，再通过同会话的后续
问题验收 Recall 和 Gateway 的实际使用回执。用跨会话拒绝和缺失文件检查核对范围及失败行为。

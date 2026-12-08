# DEC-264 接入宿主已结算的对话

> 状态：Accepted
> 日期：2026-12-08
> 负责人：Mira Maintainers
> 工作项：M30-38、M30-04
> 依据：[DEC-070](DEC-070-long-term-memory-behavior-contract.md)、[DEC-156](DEC-156-m30-implementation-freeze.md)

宿主自有对话执行路径可以在成功结算后提交标准 `ConversationSettled` 事件。宿主提供已授权的
会话和任务上下文以及稳定结算事件 ID。事件只包含归属与结算结果。开发者通过现有 Memory Agent
Record 将其转换为来源可追溯的 Episode，按 Session 范围写入。宿主原有对话历史继续管理正文、
编辑和重试。Episode 表示曾经完成一次对话，不用作原文索引。

工具对话通过 Mira 的公开请求判定识别内置 ConversationLoop 模板。由 Mira 维护模板版本集合，
宿主仍需核对任务身份。候选仍通过 Gateway 准入。

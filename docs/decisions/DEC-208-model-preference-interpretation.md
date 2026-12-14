# DEC-208：用隔离模型解释当前发言的偏好

> 状态：Accepted
> 日期：2026-12-02
> 负责人：Mira Maintainers
> 所属工作项：M30-05
> 依据：[DEC-185](DEC-185-advisory-preference-recall.md)、[DEC-197](DEC-197-prepared-preference-evidence.md)、[DEC-207](DEC-207-evidenced-preference-interpretation.md)

## 决策

宿主可通过 Executor 调用 `prepare_memory_intent_with_model`，阻塞式 provider 由宿主管理的
I/O worker 承载。内置解析的结果和错误优先返回，空结果进入模型回退。调用前复核当前工作、
已接纳原文和 User 范围授权。
模型调用复用 Memory Agent 的隔离 Gateway、配置档位和专用 provider。请求携带一条作为
敏感数据处理的当前发言，使用独立身份、严格 JSON 契约和关闭远端存储的配置。

模型返回回答风格、交流语言或空候选。候选值和可选旧值以逐字引句给出。Mira 在原文中
查找唯一位置，把区间交给 DEC-207；找不到引句或有多处匹配时返回模型输出错误。模型上下文
独立于主会话，完成后协调层重新核对原输入。已替换的输入失去准入资格。

输出沿既有准备、提交和审批流程成为对话对象的可选偏好证据。宿主显式提供模型配置。
固定输出测试验证模型接线、证据及错误路径；真实模型对多方转述、歧义和释义的判断质量
继续由 M30-05 联验。

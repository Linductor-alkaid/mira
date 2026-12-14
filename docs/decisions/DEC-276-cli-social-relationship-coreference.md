# DEC-276 普通对话中的跨轮关系指代

> 状态：Accepted
> 日期：2026-12-11
> 负责人：Mira Maintainers
> 冻结里程碑：M30
> 依据：[DEC-161](DEC-161-social-relationship-reference-evidence.md)、[DEC-273](DEC-273-cli-social-relationship-memory.md)、[DEC-275](DEC-275-social-relationship-neighbor-recall.md)

CLI 复用当轮有预算的会话历史。Mira 可以根据前文中的姓名发起现有的关系查询。查询结果仍由
Gateway 按需准入。模型无法确定指代时可向发言者澄清。

写入时，模型提供本轮原文及其中的指称。对来自前文的端点，另提供姓名和一段含该姓名的前序
发言原文。一次断言可引用同一条较早的用户发言，为一端或两端提供身份线索。CLI 先在当轮
检索出的同会话用户发言中核对摘录，再在回合成功后复核已索引的发言者和原事件。
关系记录依次保留主张事件和前序事件。两端经现有别名目录归一化，断言继续保留未经证实状态。

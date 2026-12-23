# 模型价格与预算的内部验证

> 状态：Active · 更新日期：2026-12-21 · 负责人：Mira Maintainers
>
> [M44-03](../plans/m44-public-contract-and-retirement.md) 撤销 [DEC-084](../decisions/DEC-084-model-price-reference-host.md) 中的独立示例目标，保留网关结算验证。

## 构建与消费

[M3 网关结算测试](../../tests/m3/m3_gateway_settlement_test.cpp)使用本地 Provider 夹具，
不访问网络、不加载凭据、不操作设备。以下命令使用已开启测试的 Debug 构建目录。

```bash
cmake --build build/debug --target mira_m3_gateway_settlement_test -j 4
ctest --test-dir build/debug -R '^mira_m3_gateway_settlement_test$' --no-tests=error --output-on-failure
```

人工 model `fixture-priced-model`、USD、
entry version=7、epoch 生效时间和 fixture source 只是测试数据，不是任何真实模型
价格。PriceEntry 单位是 **每百万 token 的 micro currency units**；本例 input 为
1,000,000、output 为 2,000,000，即每个 input/output token 分别为 1/2 micro USD。
输入 `fixture` 在当前估算器下为 3 token，generation 上限为 4，预留费用 11。
Provider fixture 返回相同的 3/4 usage，已知价格场景最终核算 11、余额为零。

## 显式策略

```cpp
mira::ModelGatewayConfig policy;
policy.require_known_price = true; // 测试选择；库默认值仍是 false。
policy.retry_budget.max_attempts = 1;
mira::ModelGateway gateway(executor, router, nullptr, prices, policy);
```

严格场景缺价或金额上限为 10 时，provider 调用次数为零。允许未知场景显式设置
false **且不设金额上限**，保留 max_input_tokens、max_output_tokens、max_requests 和 generation 上限；
只要设了金额上限，缺价即拒绝。金额零只有在明确完整核算时才能作为金额
展示，不能把空 PriceTable 当作免费配置。

PriceTable lookup 匹配 model、currency、effective_from；当前仅内部装配传入价格表，
别名与 resolved revision 需要各自可用条目。require_known_price 检查发送前 selector，
响应 resolved model 缺价仍可能返回 UnknownPrice；本例也断言这一结果并保留预留。
库不会从网络自动更新价格，也不推导两个 model 名称的账单等价关系。

## 单次调用场景

| 场景 | 内部断言 |
| --- | --- |
| known | Reconciled；spent=11，实际 reservation 余额归零 |
| unknown rejected | ResourceExhausted；零 provider 调用 |
| unknown allowed | UnknownPrice；cost=unknown，报告的 token 和次数计入已用，金额未知，审计不能仅检查金额余额 |
| cost rejected | 已知估算 11 超过上限 10；零 provider 调用 |
| resolved unknown | selector 已定价但 resolved model 无条目；UnknownPrice，保留金额预留 |
| missing usage | MissingUsage；预留不释放，未知费用等待审计 |
| partial usage | PartialUsage；已知 input 计费 3，保留 output=4 和金额 8 |
| admission rejected | 已撤回的任务准入在 dispatch 前拒绝，零 provider 调用 |
| cancel before write | 在网关派发前发现取消，不调用 Provider |
| cancel late success | 返回完整 usage 后仍核算费用；admitted=false，不消费其任务输出 |
| cancel late missing | admitted=false 且 MissingUsage；不能因为任务取消而清空预留 |
| cancel ambiguous | 写后取消无终态，由 provider 报 AmbiguousCompletion；不重试，保留金额待审计 |

成功响应还读取 ModelRequestPrepared.detail.priced 与
ModelResponseReceived.detail.settlement_quality，断言事件和结果一致；这些元数据
不包含提示词、凭据或模型正文。事件为进程内 MemoryEventStore，费用账本也未持久化。

## 同一任务的多次尝试

同一测试还注册两个不同价来源。指定第二个时，预估 83 超过上限 20，两个 Provider 均未调用；
不能按第一个来源的 11 放行。随后指定第一个，第一笔缺少用量，第二笔在写前失败且撤权，
不再重试。账面仍保留第一笔输入 3、输出 4、次数 1、金额 11；将上限设为 21 后连下一笔也不准发。

[账本测试](../../tests/m3/m3_supervisor_budget_test.cpp)还覆盖重复核销、超出估算、部分用量和溢出。
每笔以实际请求号标识，只能从活动预留中消费一次。确认未发才释放；已写或不明且没有用量则转未结。
完整且有价的用量按实核销，低于估计不再占用差额。输入和输出各自按最高适用费率估计，
核算时分别对普通与缓存、普通与思考加权后向上取整。`reserved_remainder` 表示本次未完全核清，
不是账户余额；`reserved(task)` 包含活动与未结预留，`close` 只禁止新预留。

## 所有权与实际限制

Gateway 串行推进；测试通过外部 Kairo 提交、消费 future 再读余额，由外部所有者关闭。
`Task` 对已用、未结和新增量合计准入；`Request` 只约束本次。Task 已有未定价支出时不能再按金额上限准入。
估算、实际超用、供应商返回不同版本或缺失的报价都可能影响最终账单，不承诺供应商计费上限。

内存账本和事件不是持久账单。[公开服务](managed-conversation.md)的临时装配（待撤）按原件逐次保存推理预留与用量，命令、文件或目录操作后的反馈请求独立核算；
获准时可通过 Provider 查证原尝试并补用量，但无价格表和账单查询，不能把缺价记作免费，也不能以关闭或重开推断退款。真实供应商、Windows 和 Android 未由本夹具验证。

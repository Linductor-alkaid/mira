# Mira 宿主接口清单

> 状态：Active · 版本：1.0.0 开发契约 · 更新日期：2026-12-21 · 负责人：Mira Maintainers
>
> 工作项：[M44-05、06](../plans/m44-public-contract-and-retirement.md)、[M46-04](../plans/m46-conversation-capability.md) · 决策：[DEC-301](../decisions/DEC-301-conversation-cutover.md)、[DEC-307](../decisions/DEC-307-asset-convergence.md)

宿主只从[唯一服务](managed-conversation.md)接入。**B03 阻塞，未发布 SDK。** 下表的运行接口包含[待撤的临时装配](../plans/m46-conversation-capability.md)，不作为正式宿主集成依据。 版本 1.0.0 标识破坏性替换，不承诺旧 API、ABI 或数据兼容。安装到空前缀，不要覆盖旧包而留下已撤头文件。

```cmake
find_package(Mira 1.0.0 EXACT CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE Mira::memory_host)
```

[构建规则](../../CMakeLists.txt)让源码子项目和安装消费者共用 `include/mira/`。以下路径相对该目录；由[清单测试](../../tests/headers/CMakeLists.txt)枚举并逐头独立编译。M44-04 的 127 个头收窄为 20 个，数量衡量宿主接触面，不是删除的实现数。

| 职责 | 头文件 | 宿主可做什么 |
| --- | --- | --- |
| 完整服务（1） | `managed_conversation.hpp` | `open + receive`；可授权 `CompareInputs`，提供命令、文件快照与条件提交适配器，按环境定义[通信工具](managed-conversation.md#答复交接与查证)；核对收件、查询进度和历史、控制、提交人工流程定义、关闭 |
| 公共值（6） | `core_contracts.hpp`、`version.hpp`、`digest.hpp`、`sensitivity.hpp`、`json.hpp`、`coordinates.hpp` | ID、错误、时间、状态值、摘要、敏感度、数据和坐标。能识别状态不代表能驱动对应运行时 |
| 平台与观察（3） | `environment.hpp`、`observation.hpp`、`adapters/simulator/simulator_environment.hpp` | 提供环境、观察、最终动作与模拟器，不负责派发任务 |
| 模型（5） | `provider.hpp`、`model_contracts.hpp`、`model_profile.hpp`、`model_preview.hpp`、`model_transport.hpp` | 注入模型、配置、传输和预览；不组装推理循环，预览不能触发动作 |
| 传输、图片与离线摘要（5） | `adapters/net/socket_transport.hpp`、`adapters/net/openssl_tls.hpp`、`adapters/net/mbedtls_tls.hpp`、`adapters/image/png.hpp`、`adapters/net/mcp_digest.hpp` | 按构建选项链接对应适配器。`mcp_manifest_digest` 只处理本地清单，不联网、不签名、不授予工具执行权 |

## 分库不代表另一个宿主入口

- `Mira::memory_host` 是服务目标。`Mira::core`、`Mira::state_store`、`Mira::workflow` 等保留链接关系，不是可另装的循环、可写库或流程运行 SDK。`Mira::perception_mirador` 为构建树视觉桥。
- 按需链接 `Mira::simulator_adapter`、`Mira::net_transport`，以及启用时的 `Mira::openssl_transport`、`Mira::mbedtls_transport`、`Mira::png_adapter`。宿主显式使用 Kairo 时链接 `kairo::kairo`。协议与凭据留在适配器。
- `src/internal/mira/` 只在仓内实现与测试私有路径可见。宿主不添加该路径。旧整轮装配仅在[测试构建](../../tests/CMakeLists.txt)生成夹具，既不安装也不链接进服务与示例。不能用夹具进程通过证明新版已能收件。
- [消费工程](../../tests/consumer/)验证无效配置拒绝、持久受理、查证、关闭和适配器；旧消费者中的内部行为由[组件回归](../../tests/contract/internal_components_test.cpp)承接。[终端](../../examples/memory_chat.cpp)和[离线摘要](../../examples/mcp_digest.cpp)均不依赖私有头。[独立消费矩阵](../../tests/consumer/check_contract.py)在 Linux 用源码子项目和空安装前缀分别编译链接，随后逐项检查旧声明不可见。

## 安装依赖

安装包按实际构建的目标解析链接依赖。导出静态 `Mira::openssl_transport` 时，消费环境必须可找到 OpenSSL 的 SSL 和 Crypto 开发组件，`MiraConfig.cmake` 负责查找；即使构建开关打开，平台跳过或未发现 OpenSSL 时也不会要求该依赖。启用 PNG 时需 libpng 1.6。使用 `Mira::mbedtls_transport` 时需随应用部署对应动态库。可选头存在不意味着实现已构建，以 `if(TARGET Mira::...)` 判断。

历史安装面可从 `git show b94b27f:docs/api/host-api-surface.md` 查阅。架构依据见[资产收敛 §4–5](../design/asset-convergence.md)。

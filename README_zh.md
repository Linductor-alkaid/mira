<div align="center">
  <img src="docs/mira.png" alt="Mira" width="160" />

  # Mira

  **使用现代 C++ 构建的跨平台原生 AI Agent Runtime**

  [![CI](https://github.com/Linductor-alkaid/mira/actions/workflows/ci.yml/badge.svg)](https://github.com/Linductor-alkaid/mira/actions/workflows/ci.yml)
  [![License: AGPL v3](https://img.shields.io/badge/License-AGPL_v3-blue.svg)](LICENSE)
  ![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C.svg)
  ![Platforms](https://img.shields.io/badge/platform-Linux%20%7C%20Windows%20%7C%20Android-lightgrey)

  [English](README.md) · [简体中文](README_zh.md)
</div>

---

> **M46-04：受限收件与答复交付验证，未发布 SDK。** [新版服务](docs/api/managed-conversation.md)只有 `open + receive` 一个对话入口。
> 原件和受理号可跨重启核对。`Infer` 允许模型处理来信，普通正文不会自动发送。另授 `CompareInputs` 后可判断同路由近期输入的关系，并按需决定是否接受更正或撤回，判断与裁决均不调用工具。受信平台提供相应能力并授权后，Mira 可直接用 `exec`，也可选用 `read`、`grep`、`edit` 和 `write`。通信工具由宿主按环境定义，`Send` 不会生成工具。Mira 显式调用工具后才向选定目标交付，目标可以不是来信人。重开时 `ReconcileDelivery` 只允许查原操作，不重发。确认送达后，Mira 记下答复经历才释放收件名额。重开时只补缺失的经历，不再联系渠道。`progress` 分别显示送达和记录状态，不返回正文。仅用新的私有测试目录，不接旧循环、不迁移旧数据。

Mira 是一个用于构建自主 Agent 的运行时：感知环境、用 LLM/VLM 推理、执行动作并
通过环境适配器验证结果。运行闭环是显式的：

```
Observe -> Reason -> Plan -> Act -> Verify
```

- **核心与平台解耦。** 宿主能力（Android、Windows、Linux、模拟器、机器人）只通过
  Platform Adapter 接入，核心层不触碰任何平台 SDK。
- **并发由 kairo 统一承载。**（上游库 v0.6.0 前名为 Executor） 所有异步任务、定时任务、阻塞 I/O worker 与关闭
  路径都由内置的 [kairo](third_party/kairo) 管理，Mira 自研代码不创建私有线程。
- **API-first 模型层。** 通过 `IModelProvider` 接入 OpenAI-compatible 服务；模型输出
  先解析、验证为结构化决策，才会触达环境。
- **统一工具目录。** [原生工具](docs/api/model-agent-loop.md#原生工具目录)、
  [HTTP MCP](docs/api/model-agent-loop.md#由-mira-建立-mcp-http-会话) 和
  [Linux stdio MCP](docs/api/model-agent-loop.md#由-mira-建立-mcp-stdio-会话)
  共用工具发现和任务授权。启动本地程序需另行批准。

## 架构

宿主提供环境、模型、工具和渠道；Mira 负责调度与状态。下图展示内部模块依赖，
不要求宿主自行装配闭环。见[宿主接口清单](docs/api/host-api-surface.md)。

```mermaid
flowchart TB
    app["宿主应用"]

    subgraph core["Mira 核心 — 与平台无关"]
        direction LR
        loop["Agent 运行时<br/>状态机 · 事件 · 恢复"]
        model["模型网关<br/>OpenAI-compatible"]
        wf["Workflow 运行时"]
        ctx["Context Intelligence<br/>与 Memory"]
        ws["World State"]
    end

    subgraph adapters["Platform Adapter"]
        sim["Simulator"]
    end

    subgraph transports["传输层"]
        net["net_transport"]
        tls["openssl / mbedtls"]
    end

    store["state_store<br/>SQLite/WAL Checkpoint 与 Memory"]
    exec["kairo<br/>异步 · 定时 · I/O · 生命周期"]

    app --> service["Mira::memory_host"]
    service --> core
    core -->|"契约"| adapters
    model --> transports
    core --> store
    core -.->|"承载全部并发"| exec
```

宿主目标和适配器（`find_package(Mira 1.0.0 EXACT CONFIG REQUIRED)`）：

| 目标 | 职责 |
| --- | --- |
| `Mira::memory_host` | 唯一服务契约：收件、核对、查询、控制、提交人工流程定义、关闭 |
| `Mira::simulator_adapter` | `IEnvironment` 参考实现（模拟设备） |
| `Mira::net_transport` | 可移植 socket HTTP/SSE 传输（POSIX + Winsock，支持代理） |
| `Mira::openssl_transport` | 可选 OpenSSL TLS 通道（Unix、找到 OpenSSL 时构建） |
| `Mira::mbedtls_transport` | 固定版本 Mbed TLS 跨平台 TLS 通道 |

`Mira::core`、`Mira::state_store` 和 `Mira::workflow` 是链接依赖，不是独立 SDK。
视觉桥仅供构建树使用，感知历史是内部实现。

## 内部能力（非新版服务验收）

- **显式 Agent 状态机** —— 闭环每一步都是有界、可观测、可中断的工作单元。每个
  Task 记录有序、可版本化的事件；终态幂等，迟到的模型响应无法让已取消的任务复活。
- **结构化模型决策** —— 原始模型文本永远不直接驱动平台输入。决策与动作先经过
  验证与类型化，再映射为离散或连续动作，共享同一套可取消、可观测的结果语义。
- **Workflow 运行时** —— 声明式契约加执行引擎：介入 patch、从演示轨迹编译、
  App Model 导航、从失败学习、`WaitingAgent` 恢复编排。
- **Context Intelligence** —— 检索、重排、语义固化三层；Working Context 快照带
  watermark/事件数双轴自动 curation；Memory Promotion 遵循"仅已验证内容"纪律；
  Subagent fork/merge 带 schema 级溯源。
- **World State** —— 有界环境投影（`Believed` / `Stale` / `Unknown` 三态假设），支持重放重建。
- **安全与可复现** —— 权限门禁、日志脱敏、Observer 回调与关键路径隔离、Replay
  区分已记录结果与真实副作用。

## 项目状态

当前进度见[实施总计划](docs/plans/mira-implementation-plan.md)。以下为重构前的历史记录。

[实施总计划](docs/plans/mira-implementation-plan.md)的全部实现里程碑
**M0–M27 已交付**，CI 全矩阵通过（Linux GCC/Clang、Windows MSVC、Android NDK
arm64/x86_64 交叉构建、ASAN/UBSAN/TSAN、clang-tidy/format 与架构门禁）。
主体级交互层的首阶段 **M28** 已交付：本地全绿（119/119、TSAN 118/118），
CI 全矩阵 **24/24 全绿**。

尚未完成、也不宣称完成的部分：Android 真机运行证据、真实 Provider 评估轮
（DEC-032 Stage E）、统一行为迹首阶段（DEC-038）。Mira 只交付运行时与安装包，
刻意不包含产品 UI 或面向终端用户的应用。

**M28 已交付**：一个主体级统一输入入口——自己决定一条消息属于哪个内部会话或任务，
带耐久幂等台账、确定性路由与自然语言澄清路径
（[DEC-068](docs/decisions/DEC-068-interaction-coordinator-and-principal-input-entry.md)、
[API 手册](docs/api/interaction-coordinator.md)）。**尚未实现**：M29–M31 的执行中
插话、并发归属与重启恢复，以及容量预算、分层遗忘与会话归档
（[DEC-069](docs/decisions/DEC-069-bounded-capacity-and-forgetting-lifecycle.md)）。
路由准确率与容量数值**尚未测量**。

## 快速开始

要求：C++20 编译器、CMake ≥ 3.20、Ninja。kairo、Mirador、Mbed TLS 与 SQLite 以 pinned
submodule/vendored 方式提供，无需系统安装。

```bash
git submodule update --init --recursive
cmake --preset debug          # 或 release / asan / ubsan / tsan
cmake --build --preset debug
ctest --test-dir build/debug --output-on-failure
```

Windows 使用 `windows-debug` / `windows-release` preset；Android 交叉构建使用
`android-arm64-release` / `android-x86_64-release`（仅验证构建与链接）。
[M44-04](docs/plans/m44-public-contract-and-retirement.md) 已移除旧 Android 宿主桥和 C ABI。常用 CMake 选项：
`MIRA_BUILD_EXAMPLES`、`MIRA_BUILD_TESTS`、`MIRA_WITH_OPENSSL`、`MIRA_WITH_MBEDTLS`、`MIRA_WITH_PNG`、`MIRA_ENABLE_CLANG_TIDY`。

### 安装与外部消费

使用空安装前缀。OpenSSL、PNG 与 Mbed TLS 的构建和运行依赖见[宿主接口清单](docs/api/host-api-surface.md)。

```bash
cmake --preset release
cmake --build --preset release
cmake --install build/release --prefix /path/to/install
```

```cmake
find_package(Mira 1.0.0 EXACT CONFIG REQUIRED)
add_executable(my_app main.cpp)
target_link_libraries(my_app PRIVATE Mira::memory_host Mira::simulator_adapter)
```

## 示例

| 示例 | 演示内容 |
| --- | --- |
| [`memory_chat.cpp`](examples/memory_chat.cpp) | 唯一入口持久收件与核对，不生成答复（需 Mbed TLS；[接入手册](docs/api/managed-conversation.md)） |
| [`mcp_digest.cpp`](examples/mcp_digest.cpp) | 从本地工具清单计算未签名摘要，不连接服务或批准工具 |

## 平台支持

| 平台 | 编译器 | 等级 |
| --- | --- | --- |
| Linux x86_64 | GCC 13、Clang 18 | 构建 + 运行时已验证（core、传输层、state store） |
| Windows x64 | MSVC（VS 2022） | 构建 + 运行时已验证（core、传输层、state store） |
| Android arm64-v8a / x86_64 | NDK 26.3（API 24） | 交叉构建已验证；真机运行证据待补 |

细节与传输/Provider 互操作性：
[平台矩阵](docs/compatibility/platform-matrix.md) ·
[OpenAI-compatible 互操作矩阵](docs/compatibility/openai-compatible-matrix.md)

## 文档

- [API 手册](docs/api/index.md) —— 公开契约与历史模块资料
- [运行时设计](docs/design/mira_runtime_design.md) —— 架构、状态机、Context/Memory、协议
- [实施总计划](docs/plans/mira-implementation-plan.md) —— 里程碑、状态与验证证据
- [决策记录](docs/decisions/DEC-001-runtime-executor-ownership.md) —— 从 DEC-001 到 DEC-046
- [评估基线](docs/benchmarks/) —— 九份 recorded 基线报告
- [安全](docs/security/threat_model_and_confirmation.md) ·
  [供应链](docs/supply-chain/direct-dependencies.md) ·
  [Executor 反馈台账](docs/executor_feedback/ledger.md)
- [协作约定](AGENTS.md) ·
  [项目管理与文档规范](docs/project/project_management_and_documentation.md)

## 第三方依赖

| 库 | 版本 | 许可证 | 提供方式 |
| --- | --- | --- | --- |
| [Mirador](third_party/mirador) | `2a9f483` | MIT | git submodule |
| [kairo](third_party/kairo) | 0.7.4 | MIT | git submodule |
| [Mbed TLS](third_party/mbedtls) | 3.6.7（3.6 LTS） | Apache-2.0（选用） | git submodule |
| [SQLite](third_party/sqlite) | 3.53.4 | Public Domain | vendored amalgamation |

SBOM 维护在
[`docs/supply-chain/sbom.cdx.json`](docs/supply-chain/sbom.cdx.json)，由 CI 门禁强制。

## 许可证

Mira 以 [GNU Affero General Public License v3.0](LICENSE) 发布。

`third_party/` 下的第三方依赖保留其自身许可证（见上表），不受本仓库许可证约束。

## 历史接线记录（不适用于 1.0.0）

显式事实宿主迁移：VerifiedFactPublisher 要求原生证据与受信宿主 lease；Checkpoint
文档升级为含事实有效区间的 2.0。启用前升级读取器并重编译 C++ 消费者，详见
[迁移说明](docs/compatibility/verified-fact-v1-and-checkpoint-v2.md) 与
[事实契约测试](tests/contract/verified_fact_test.cpp)。

[离线价格宿主](docs/api/model-price-host.md) 演示 fixture 价格注入、未知费用策略与
取消后的预算结算；人工数字不代表供应商报价。

[调度诊断宿主](docs/api/runtime-scheduling-host.md) 同时消费 Runtime 路由累计值、
命令拒绝与当前未决数，覆盖过载、异常和关闭。

[三个离线组合宿主](docs/api/offline-composition-hosts.md) 演示 Workflow 终态、
有界上下文请求与保守恢复，包含安装后编译运行门禁。

[文件日志 v2](docs/compatibility/file-event-log-v2.md) 持久化原始 wall 时间，旧日志
明确标识时间缺失；EventEnvelope 增加来源字段，C++ 消费者须与库一起重编译。

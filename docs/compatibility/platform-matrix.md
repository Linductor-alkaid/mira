# Mira 平台构建与 Adapter 兼容性矩阵

> 状态：Active
> 版本：0.10
> 更新日期：2026-12-21
> 适用范围：Mira Core、构建组合和 Platform Adapter 发布门禁

## 1. 证据等级

| 状态 | 含义 |
| --- | --- |
| `Boundary checked` | Core 平台边界检查通过；不代表目标平台可运行 |
| `Configured` | 仓库提供可复现的 CMake/toolchain/CI 入口；尚未有本次验收的目标环境结果 |
| `Build verified` | 指定工具链完成 configure/build |
| `Runtime verified` | 指定设备或操作系统完成适用运行/contract tests |
| `Planned` | 设计和目录边界已确定，尚未交付实现 |

## 2. 当前矩阵

| 目标 | 编译组合 | 通用库构建证据 | 真实平台能力 | 运行门禁 |
| --- | --- | --- | --- | --- |
| Linux x86_64 | GCC 13、Clang 18；`debug`/`release`/sanitizer | `Build verified`（M0，Ubuntu 24.04） | `Planned`（`adapters/linux`，M7） | Linux GCC/Clang CI |
| Windows x64 | MSVC、Visual Studio 17 2022；`windows-debug`/`windows-release` | `Build verified`（CI run [`33578613423`](https://github.com/Linductor-alkaid/mira/actions/runs/33578613423)，Debug/Release） | `Planned`（`adapters/windows`，M7） | Windows configure/build/test CI |
| Android arm64-v8a | NDK 26.3.11579264，API 24；`android-arm64-release` | `Build verified`（[M44-06](../plans/m44-public-contract-and-retirement.md) 新契约交叉构建与安装链接） | 未验证设备运行 | NDK 构建、安装、链接 |
| Android x86_64 | NDK 26.3.11579264，API 24；`android-x86_64-release` | `Build verified`（[M44-06](../plans/m44-public-contract-and-retirement.md) 新契约交叉构建与安装链接） | 未验证设备运行 | NDK 构建、安装、链接 |

[M44-06 §14](../plans/m44-public-contract-and-retirement.md) 在 Ubuntu 24.04 x86_64、GCC 13.3 Debug 验证了 1.0.0 开发契约：PNG、OpenSSL、Mbed TLS 全开与全关的源码和安装消费者均通过。Android 两架构只验交叉链接；未以历史 Windows 或 Workflow 证据认定新服务可以运行。

旧 Android 桥已撤。[arm64 旧桥 CI](https://github.com/Linductor-alkaid/mira/actions/runs/33322113637)、
[x86_64 旧组合 CI](https://github.com/Linductor-alkaid/mira/actions/runs/34014586674) 和
[原 Miracle 截屏证据](android-host-abi.md) 均不适用于当前设备接入。

### M3 传输 Adapter

| 目标 | `mira_net_transport`（HTTP/SSE/proxy） | `mira_mbedtls_transport` | OpenSSL 参考通道 | 证据 |
| --- | --- | --- | --- | --- |
| Linux x86_64 | Runtime verified（direct + HTTP proxy + HTTPS CONNECT） | Runtime verified（direct/CONNECT handshake、错误 CA） | Runtime verified | 本地 `mira_m3_transport_test`、`mira_m3_mbedtls_test`、`mira_m3_mbedtls_portable_test`、`mira_m3_tls_test`（2026-09-02）；既有 socket CI run [`33332557571`](https://github.com/Linductor-alkaid/mira/actions/runs/33332557571) |
| Windows x64 | Runtime verified（Winsock） | Runtime verified（direct/CONNECT handshake、proxy credential、错误 CA） | 不构建 | CI run [`33578613423`](https://github.com/Linductor-alkaid/mira/actions/runs/33578613423)：Debug/Release 各 28/28，`mira_m3_mbedtls_portable_test` 通过 |
| Android arm64-v8a | Build verified | Build verified（NDK 26.3/API 24 arm64） | 不构建 | CI run [`33578613423`](https://github.com/Linductor-alkaid/mira/actions/runs/33578613423) 显式构建两个 transport；设备 runtime 由后续平台里程碑验证 |

### M4 Durable State 后端（`mira_state_store`，SQLite 3.53.4 amalgamation）

| 目标 | `mira_state_store`（Checkpoint/Memory/WAL/FTS5） | 证据 |
| --- | --- | --- |
| Linux x86_64 | Runtime verified（GCC/Clang Debug；`mira_m4_sqlite_*`、`mira_m4_memory_retrieval`、`mira_m4_stateful_replay`、benchmark 与 example 全绿） | 本地 2026-09-03；CI linux matrix 每次 pipeline 复跑 |
| Windows x64 | Runtime verified（MSVC Debug/Release；同一测试集） | CI（M4 PR pipeline；见 [M4 计划验证记录](../plans/m4-context-memory-recovery.md)） |
| Android arm64-v8a | Build verified（NDK 26.3/API 24 arm64；`mira_state_store` 显式构建目标） | CI android job；真机/模拟器 runtime 属 M7 |

SQLite 以 vendored amalgamation 分发（Public Domain），无动态加载
（`SQLITE_OMIT_LOAD_EXTENSION`），自身不创建线程；全部访问经由单个 Executor
blocking-I/O worker 的唯一连接（单 writer、有界请求通道、WAL）。依赖锁定与审计见
[direct-dependencies.md](../supply-chain/direct-dependencies.md)。

网络传输头文件（`mira/adapters/net/{socket_transport,mbedtls_tls,openssl_tls}.hpp`）
自 2026-09-06（DEC-013/GitHub #14）随 `include/` 安装导出；安装消费者测试
（`mira_installed_consumer_test`）以 `find_package(Mira)` 构造 `SocketHttpTransport`
（start/shutdown）；目标存在时再验证 `MbedTlsChannelFactory` 和 `OpenSslTlsChannelFactory` 对错误 CA 路径的拒绝。

跨平台 TLS、proxy、CA bundle 和 fail-closed 语义见
[DEC-010](../decisions/DEC-010-cross-platform-tls-proxy-upload.md)。未配置 TLS 工厂时 https 端点在
model request 字节写出前以 `CapabilityMismatch` 拒绝。Windows 已具备构建与适用 runtime contract
证据；Android 已具备 NDK arm64 构建证据。Android runtime 支持声明仍需后续设备/模拟器证据，M3
只以其 NDK 构建作为门禁，不把 `Build verified` 外推为真机网络、CA store 或代理支持。

所有目标共享同一套平台无关 `mira_core` 公共头和 `IEnvironment` 边界。平台 SDK、JNI、权限、
生命周期和线程亲和逻辑只能进入对应 Host/Adapter；没有真实 Adapter 或目标环境运行证据时，
不能把 `Configured` 或 `Build verified` 表述为平台运行支持。

### Workflow 模块证据复核（2026-09-09）

`Mira::workflow` 是独立 CMake 目标，M8–M13 的实现不被 Core/Stateful Consumer 的
Android 构建传递覆盖。`BUG-20260909-001`：原 `.github/workflows/ci.yml` 的 Android
显式构建列表遗漏 `mira_workflow`，因此旧 Android job 成功仅适用于实际列出的目标，
不能外推到 Workflow。同日 `MNT-202609-22` 修复（PR #35，合并提交 `8a5bd53`）：
目标列表补入 `mira_workflow`，并新增 `tests/cmake/RunAndroidConsumerLink.cmake`
安装包 consumer 交叉链接门禁。Linux/Windows 的功能测试证据见相应里程碑。

| 模块 / 环境 | 当前证据等级 | 证据 |
| --- | --- | --- |
| Workflow / Android arm64-v8a | `Build verified`（编译 + 安装闭包链接） | [run 34353919141](https://github.com/Linductor-alkaid/mira/actions/runs/34353919141/job/102473681503)：全部 9 个 Workflow 源文件编译（NDK 26.3.11579264、API 24、clang 17/libc++、warnings-as-errors）+ installed consumer 链接 |
| Workflow / Android x86_64 | `Build verified`（编译 + 安装闭包链接） | [run 34353919141](https://github.com/Linductor-alkaid/mira/actions/runs/34353919141/job/102473681333)：同上 |
| Workflow / Android 设备运行 | 未验证 | 宿主消费与 A–F 组合任务的目标设备记录，`MNT-202609-27` |

`Build verified` 仅覆盖交叉编译与链接闭包，不代表设备运行支持。本机以同一 pinned
NDK 复现两 ABI 链接并验证负向用例（缺失 `libmira_workflow.a` 时门禁失败），细节见
M8 同日验证记录。负责人 Mira Maintainers；`BUG-20260909-001` 与后续跟踪见
[阶段 F 后续计划](../plans/maintenance-2026-09-post-stage-f.md) `MNT-202609-22/27`。
现有 ABI 截图运行证据不因此撤销，也不代表 Workflow 已通过设备运行。

## 3. 可复现入口

Linux：

```sh
cmake --preset debug
cmake --build --preset debug
ctest --preset debug --output-on-failure
```

Windows PowerShell：

```powershell
cmake --preset windows-debug
cmake --build --preset windows-debug
ctest --preset windows-debug --output-on-failure
```

Android（设置 `ANDROID_NDK_HOME` 或 `ANDROID_NDK_ROOT`；脚本会重建各 preset 对应的 `-install` 和 `-consumer` 目录）：

```sh
set -e
for arch in arm64 x86_64; do
  p=android-$arch-release
  cmake --preset "$p"
  cmake --build --preset "$p" --target mira_core mira_workflow mira_memory_host mira_simulator_adapter \
    mira_net_transport mira_mbedtls_transport mira_state_store
  cmake -DSOURCE_DIR="$PWD" -DPROJECT_BUILD_DIR="$PWD/build/$p" \
    -DTOOLCHAIN_FILE="$PWD/cmake/toolchains/android-$arch.cmake" -P tests/cmake/RunAndroidConsumerLink.cmake
done
```

Android toolchain 不把 SDK/NDK 路径写入仓库；CI 使用 `ANDROID_NDK_VERSION=26.3.11579264`，
本地可以使用兼容的已安装 NDK 并保留 API/ABI 配置。

## 4. 相关门禁

- `platform-boundary-check` 扫描 `include/mira` 和 `src`，拒绝 Android、Windows、Linux 平台
  SDK 头文件及平台宏。
- `mira_platform_boundary_test` 在测试构建中执行同一检查。
- `.github/workflows/ci.yml` 的 `linux`、`windows` 和 `android` job 分别负责目标组合；android job
  自 2026-09-06 起为 arm64+x86_64 matrix；未运行或失败的目标必须保留其状态和补跑条件。
- Android CI run 33303882772 的 Android、Windows、Linux、sanitizer 和 quality jobs 全部成功；该
  run 验证 Android arm64-v8a Core/Simulator 构建。此前 runs 33301936164、33303233207、33303509993
  的兼容性失败及修复记录保留在 M0 验证记录中。
- 真实输入、截图、权限和生命周期 contract tests 在 Adapter 交付后加入 M2/M7，不能由 Simulator
  结果替代。

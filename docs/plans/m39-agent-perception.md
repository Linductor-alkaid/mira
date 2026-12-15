# M39 统一感知与视觉工作记忆

> 状态：In Progress  
> 负责人：Mira Maintainers  
> 所属计划：[实施总计划](mira-implementation-plan.md)  
> 更新日期：2026-12-15  
> 依据：[DEC-291](../decisions/DEC-291-agent-perception.md)。依赖 M27 和 M37 受管宿主边界，向 M38 交付观察证据。

## 范围与验收

目标是让探索、验证和学习共用有来源的视觉证据。首个交付点是 Mirage 消费同一版本的 Mira 感知实现。通用模型训练、平台驱动与 M38 的发布流程不在本计划内。

- [x] `M39-01` 冻结装配、证据和权限边界，检查决策索引和文档链接。
- [x] `M39-02` 在独立集成目标锁定 Mirador 并管理计算会话。验证单帧、连续、重置、无效配置和依赖边界。
- [x] `M39-03` Mirage 改用 Mira 的版本与会话，移除直接 pin 和重复构造。验证嵌套锁、桌面感知和停止路径。
- [x] `M39-04` 迁移事件与关键帧保留，桌面采集和模型交付共用。验证过滤、容量、过期、ACK、代次和断档。
- [ ] `M39-05` 迁移常驻调度和注意力，统一 Observation、WorldState、对话、AgentLoop 和 Workflow 的查询与验证。覆盖撤权、接管、恢复、动作后新鲜度和多消费者隔离。
  - [x] `M39-05a` 迁移单消费者注意力、交付游标、事件过滤与唤醒调度，在 Mirage 常驻租约验证隔离。
  - [x] `M39-05b` 统一近期场景查询和动作后新鲜度，接入授权环境观察并验证撤权。
  - [x] `M39-05b.1` 从已验证观察生成请求内 WorldState，接入 AgentLoop 模型输入。
  - [x] `M39-05c` 在同一模拟源联验只读对话租约、WorldState、AgentLoop 与 Workflow，另验接管恢复，核查常驻生产调度。
  - [ ] `M39-05d` 在一次受管对话任务中联验模型调度两类执行与视觉回流，核查剩余选帧和区域策略归属。
- [ ] `M39-06` 分级感知联验。相同任务对比采集、OCR、模型请求、视觉 Token、耗时及常驻资源，验证降级和误用过期证据。
  - [x] `M39-06a` 使用本地识别权重验证自动确认、整帧验证和静态抑制，按同一画面对照短时资源。
- [ ] `M39-07` 配合 M38 验证失败证据固化、过期后跨重启指导、再探索和工作流复用。复查宿主残留及跨主体擦除。

## 风险与退出条件

同源异步结果可能迟到，必须按原采集顺序与代次判定。不能因模型读取而将历史事件当成新观察。退出要求上述矩阵和两仓回归通过，真实设备和成本结论另附环境与样本。

## 验证记录

2026-12-15，M39-01，基于 `9ca116b` 核对 Mirage 正式服务装配和 Mirador `2a9f483` 的公开契约。文档检查使用 `python3 tools/check_docs.py .`。

2026-12-15，M39-02，Linux Debug，`7598021` 后工作树。`Mira::perception_mirador` 提供构建树专用 `VisualSession::create({"screen"}, mirador::ContinuousPerceptionOptions{})`，串行 owner 使用 `compute()`、`continuous()`，换源调用 `reset_source()`。`mira_visual_session_test` 1/1，SBOM、架构与文档检查通过。安装包 Core 不要求 Mirador ABI。

2026-12-15，M39-03，Mirage `d9dd305` 开发工作树消费 Mira `e26face`。离线嵌套锁正例和错误 pin 拒绝通过，Linux native-release 分层感知、连续采集、识别和消费 4/4 通过。

2026-12-15，M39-04 库侧，Linux Debug `ctest --test-dir build/debug -L m39` 2/2 通过。含历史过滤、帧去重、弱引用释放、容量、迟到代次、断档及读取期限。Mirage `8c5632d` 已通过 8 项关联测试及 2 项隔离夹具。

### 2026-12-15 首批验收（M39-01～04）

- Linux Mira `afef5eb`，`cmake --build build/debug -j7`，`ctest --test-dir build/debug -j5 --output-on-failure` 236/236 通过，含安装包消费。架构、文档与 SBOM 检查通过。
- Linux Mirage `8c5632d` 开发工作树，含原有未提交调整。`cmake --build build/native-release -j7`，`ctest --test-dir build/native-release -j5 --output-on-failure` 149/149 通过。独立状态目录和本地模型的服务测试通过，三种权限配置均完整读取 19 页。另用已提交源码单独配置，关闭 PP-OCR、YOLO 与模型打包后编译视觉会话、连续采集和媒体测试对象通过。
- 现阶段会话和事件保留由 Mira 实现，桌面采集 worker 仍由 Mirage 驱动。M39-05 由 Mira 与 Mirage 维护者在同源查询接通后验证多消费者和动作新鲜度。真实设备成本与跨重启学习尚无本批证据，分别待 M39-06 的受控样本和 M39-07 的 M38 接线后联验。

2026-12-15，M39-05a 库侧，Linux Debug `ctest --test-dir build/debug -L m39` 3/3 通过，覆盖双任务投影、预览确认、游标倒退、断档及停源。架构检查通过。

2026-12-15，M39-05a，Mirage `3454b04` 开发工作树的任务感知、连续消费、图像供给和隔离夹具 5/5 通过。M39-05b 库侧，Linux Debug 近期场景、M2 观察与管线、M3 AgentLoop 4/4 通过。AgentLoop 每次观察刷新操作起点。

2026-12-15，M39-05b/c，Mirage `87c4598` 开发工作树通过同步场景查询和租约撤销验证，含夹具 4/4。Mira Debug 近期场景、M3 AgentLoop 2/2 通过。无截图时模型收到识别结果，旧帧无法使完成声明通过。工作流恢复和分层识别待验证。

2026-12-15，M39-05c，M9 执行和运行控制 2/2 通过。副作用后、重试和恢复共用验证请求，保留父取消与较早的截止时间。仅有感知源时使用与 AgentLoop 相同的逐项检查。对照测试中工具只执行一次，旧帧使工作流失败，新帧允许继续求值。

2026-12-15，M39-05b，Mirage `d7732fb` 与 `89f9cdc` 各通过 4 项局部验证，覆盖等待新采集、取消、短截止、分层静态画面复用和轻微变化拒绝。Mira Linux Debug 常驻场景、AgentLoop、WorldState 和工作流 4/4 通过，覆盖同一输入的确定性、重复 ID、混源和采集区间冲突拒绝，序列化不含识别原文。详见[场景投影](../api/world-state.md)。

2026-12-15，M39-05c，Linux Debug 常驻观察、AgentLoop、M9 执行与控制 4/4 通过。AgentLoop 验证同代次、同来源，换源和空响应均不能确认完成。工作流从创建或副作用前发现视觉能力起保留视觉验证要求，失去授权时拒绝退回空观察。模拟工具执行中撤权后仅执行一次，未通过验证。

2026-12-15，M39-05c，Linux Debug M9 执行和控制 2/2 通过。接管释放后先重新观察。新帧允许恢复，旧帧经合法转换收敛至 Failed，`resume_run` 和 `wait_run` 结果一致，后续步骤未派发，再次恢复被拒绝。

2026-12-15，M39-05c，Mirage `75bfc6e` 在同一模拟常驻源联验只读对话租约、WorldState、AgentLoop 和工作流。Linux Mira `de579d8` 全量 238/238，Mirage 工作树全量 149/149，独立状态服务三组权限均读取 19 页。核查发现 5 秒识别周期可能超过 3 秒动作验证预算。`mira/recognition_schedule.hpp` 提供 `schedule_recognition`，统一首帧、过期、跟踪、媒体抑制、区域候选和新鲜整帧请求。`ctest --test-dir build/debug -L m39` 4/4 通过。

2026-12-15，M39-06，Mirage `be221a8` 记录了真实权重回放失败。已知身份的文字变化在第一帧尚未达到确认窗口，分层识别等待下次定时刷新，错过中间状态。`needs_confirmation` 依据完整结果中的待确认对象、新出现事件和非媒体区域变化决定是否追加确认。未完成投影、媒体关键帧及无对象的纯区域变化不触发该补充策略。Linux Debug `ctest --test-dir build/debug -L m39` 4/4 通过。待联验相同权重和时序。

### 2026-12-15 同源消费与识别调度验收

- Mira `3f81fb6` Linux Debug `cmake --build build/debug -j7`、`ctest --test-dir build/debug -j5 --output-on-failure` 238/238 通过。Mirage `7bf2859` Linux native-release 开发工作树含既有未提交变更，构建和 CTest 149/149 通过。隔离服务本地模型三组权限各完整读取 19 页。另导出已提交源码，关闭 PP-OCR、YOLO 和打包后编译服务、环境绑定、常驻源、分层识别和两个集成测试共七个对象通过。
- M39-05c 在模拟常驻源上共享只读对话租约与环境绑定。工作流接管恢复在 M9 单独验证。分层识别间隔为 5 秒时，轻微变化和相同像素两次验证各在 2 秒截止前获得新采集。普通查询复用静态画面时保留原始时间。事件和识别缓存不提供输入授权。
- M39-06a 复现见 Mirage `docs/compatibility/m39-recognition-20261215.md`。真实 PP-OCRv5 和 YOLO、合成图片两档各 15/15。修复前 640 宽分层回放遗漏 SAVED，修复后同参数通过 8/8。自动确认与动作后强制整帧各自触发。短时对照分层组 CPU 与识别调用更多，尚无端到端成本降低的结论。
- Mira 和 Mirage 维护者在受管对话能够调度双循环的隔离模型夹具就绪后补跑 M39-05d、M39-06，记录模型请求、视觉 Token 和持续负载。桌面采集 worker、时序选帧和区域几何仍在 Mirage。WorldState 为请求内投影。M39-07 由 Mira 维护者在 M38 持久化草稿和指导重开接通后补跑，覆盖视觉缓存过期、失败证据重开和跨主体擦除。

2026-12-15，PR #134 的 Linux Clang 构建拒绝视觉区域边界从 int64 隐式转换为 double。
经校验的区域上界不超过 1000000，改在事件坐标精度下计算右、下边界。新增次要对象仅贴边与
半像素相交的唤醒对照。Clang 17 本地复现后，以仓库编译选项对本分支 14 个测试和示例编译单元
执行语法检查通过，Linux Debug `mira_perception_consumer_test` 通过。

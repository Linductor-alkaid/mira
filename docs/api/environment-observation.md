# 环境与 Observation

> 头文件：`mira/environment.hpp`、`mira/observation.hpp`、`mira/coordinates.hpp`、
> `mira/observation_pipeline.hpp`、`mira/adapters/`

`FileRevision` 和 `TextSnapshot` 属于[内部基础工具](../../src/internal/mira/basic_tools.hpp)，不是 `environment.hpp` 或宿主服务的公开接口。

## environment.hpp：IEnvironment

聚合环境观察与最终输入派发的平台中立契约，是 Core 与宿主之间最重要的边界：

```cpp
class IEnvironment {
  public:
    [[nodiscard]] virtual EnvironmentCapabilities capabilities() const = 0;
    virtual Result<Observation> observe(const ObservationRequest &request,
                                        const OperationContext &context) = 0;
    virtual Result<ExecutionReceipt> execute(const InputSequence &input,
                                             const OperationContext &context) = 0;
    virtual Result<void> interrupt(const OperationContext &context) = 0;
};
```

### 输入契约

- `InputEvent{kind, payload, duration_ms}`：一个离散平台输入事件（`"tap"`、`"long_press"`、
  `"swipe"`、`"type"`、`"back"` 等）；payload 是已脱敏的规范坐标/文本，环境将其视为
  不可信文本，不得原样入日志。`duration_ms`（默认 0）为 `long_press`/`swipe` 等定时手势
  的可选时长（毫秒）：0 保持宿主默认时长。具体上限由平台适配器校验，模拟器不模拟设备上限。
- `InputSequence`：面向单 display 的已编译序列；nil display 选择主 display，动作不假设
  全局共享坐标空间。Mira 的日志派发器写入 `action_id`（原操作号）和 `observed_epoch`（产生该输入的观察纪元），不从模型获取。适配器在最终输入处核对纪元，不匹配时不能执行旧坐标。动作号用于关联，不能单独证明效果。
- `ExecutionStatus`：`Dispatched`（平台已接受，完成未知）/ `Completed` / `Rejected`
  （副作用前拒绝）/ `Unknown`（无法确认，副作用可能已发生）。
- `ExecutionReceipt.side_effect_may_have_occurred`：平台不能排除输入已达设备时为真；
  不确定结果必须重新 Observe/Verify，不得重发。
- `interrupt()`：尽力释放 in-flight 输入与平台等待；幂等，迟到完成不得复活已结算操作。

例如，适配器在与实际输入相同的临界区内核对当前纪元，见[模拟器](../../adapters/simulator/simulator_environment.cpp)：

```cpp
if (input.observed_epoch && *input.observed_epoch != current_epoch) {
    return mira::ExecutionReceipt{mira::ExecutionStatus::Rejected, false, current_epoch,
                                  "input observation epoch is stale"};
}
```

### 能力声明

`EnvironmentCapabilities` 逐字段声明环境能诚实交付的能力（`screen_capture`、`ui_tree`、
`atomic_observation`、`max_component_skew`、`discrete_input`、`input_release`、
`epoch_invalidation` 等）。Adapter 不得声明无法兑现的能力；Core 不从平台名猜测能力。
`unsupported_required_components(capabilities, request)` 列出请求中能力无法满足的组件，
环境据此 fail closed 而不是返回静默不完整的观察。

### OperationContext

携带一次有界操作的身份与协作取消状态：`session/task/step/operation` ID、`task_epoch`、
`started_at`、steady clock 绝对 `deadline`、`cancellation_requested` 探针。长捕获在
阻塞步骤间轮询 `cancelled_or_expired()`。控制面调用可用 `make_control_context()`。

## observation.hpp：Observation

可扩展环境快照。`Observation` 聚合：

- `screen`（`ScreenFrameDescriptor`）、`structure`（`UiTreeSnapshot`）、
  `perception`（若干 `PerceptionEvidence`）、`foreground`（`AppContext`）、`device`
  （`DeviceState`），每个组件是 `ObservationComponent<T>`，独立携带 provenance、捕获
  时间窗与质量。`ScreenFrameDescriptor.payload_artifact/payload_media_type/
  payload_byte_size/payload_digest` 是已发布载荷的完整 store 记录引用（DEC-013）：
  模型层 wire 图像元数据取自这里，而不是假设原始帧布局。
- `topology`（display 拓扑）、`atomicity`（组件是否单事务捕获）、`aggregate_span`、
  `quality`（`ClockSyncQuality`、`ComponentQuality` 分项）。
- `environment_epoch`：快照对应的坐标纪元。

`ObservationRequest` 以 `required`（必备组件集合）与 `max_age` 表达需求；
`validate_observation_request()` 预校验请求，`evaluate_observation()`（返回
`ObservationEvaluation`）在 Verify 时判定观察是否满足请求、足够新鲜、组件偏差是否在
声明范围内。`observation_component_skew()` 计算组件起始时间的最大成对差。

大体积截图等载荷以 `ArtifactRef` 引用 + 摘要进入事件流，不在事件间复制。

`apply_aggregate_span(Observation&, const Timestamp& fallback)` 是聚合时间窗的唯一
实现（pipeline 与 simulator adapter 共用）：取现有组件捕获窗的最早开始/最晚结束，
无组件携带窗口时回退到 `fallback`；`sync_quality` 由捕获方自证（pipeline 恒为
`Unknown`，单时钟模拟器为 `SameClock`）。

## coordinates.hpp：坐标

- `PointF`/`RectF`：规范坐标空间中的归一化值（`[0, 1]`），动作编译输出必须落在此域。
- `CoordinateSpace`（`CoordinateSpaceKind` + display/纪元锚定）、`CoordinateTransform`、
  `Matrix3x3`、`TransformChain`、`Rotation`、`TransformQuality`：跨空间变换与质量衰减
  （`worse_transform_quality()`）；`validate_coordinate_transform()` 拒绝非法变换。
- 环境任何不连续（旋转、拓扑、权限）通过 `EnvironmentEpoch` 递增使旧变换失效。

## observation_pipeline.hpp：ObservationPipeline

在 Executor 上组装多源 Observation 的管线：注入 `TopologySource` 与各类
`ObservationComponentSource<T>`（screen/structure/foreground 等），按请求聚合组件并
产出质量与偏差元数据；配置（`ObservationPipelineConfig`）与统计
（`ObservationPipelineStats`）可观测。

## Adapters

### PNG（`mira/adapters/image/png.hpp`）

宿主可使用 `-DMIRA_WITH_PNG=ON` 构建并链接 `Mira::png_adapter`。目标环境提供
libpng ≥ 1.6。同步 `encode_rgba8_png` 接受从顶行开始的 straight-alpha RGBA8、
宽高和按字节计的行 stride。适配器限制像素数并执行宿主指定的输出字节上限；超限在返回任何 PNG 之前
报错。宿主负责预先脱敏和选择 sRGB 输入，并可把结果作为 `image/png` 工件保存。

### Simulator（`mira/adapters/simulator/simulator_environment.hpp`）

参考环境 `SimulatorEnvironment`：`SimulatorSetup::single_display()` 等脚本化场景，
生成确定性帧与 UI 树，用于离线测试与契约验证（`Mira::simulator_adapter`）。

### Android 交叉构建

[M44-04](../plans/m44-public-contract-and-retirement.md) 已移除 Android Host ABI v1、适配器和分发器。
[旧 ABI 记录](../compatibility/android-host-abi.md) 只供查阅。保留的 [NDK 验证](../compatibility/platform-matrix.md)
仅覆盖通用库与安装消费，不提供设备截图、无障碍或手势实现。

### Replay（`mira/replay.hpp`）

`OfflineReplayEnvironment`：以录制观察与回执逐条回放，`observe()` 返回下一条记录原文，
不执行任何真实捕获或输入副作用。

## 相关文档

- [Observation、坐标与 Android Host ABI 设计](../design/observation_coordinate_android_host.md)
- [DEC-005 Observation 坐标与宿主边界](../decisions/DEC-005-observation-coordinate-host-boundary.md)

## 视觉工作记忆（DEC-291）

`<mira/perception_history.hpp>` 的 `mira::perception::History<Event, Preview>` 由同一授权源的串行 owner 持有。适配器事件包含 `sequence`、`source_epoch`、`observed_at`、`kind`、`text`、`frame_id` 和矩形 `x/y/width/height`。不可变预览提供 `id` 和 `observed_at`，时间均为 `steady_clock`。不需要 Mirador 类型。

```cpp
mira::perception::History<Event, Preview> history;
auto status = history.begin_sample(epoch, cumulative_drops, resync);
if (status.accepted) {
    history.append(std::move(events), preview, pixel_capacity, now);
    auto view = history.snapshot();
    // 仅在交付成功后确认实际送达的游标。多消费者先在上层汇总。
    if (delivered(view)) history.acknowledge(view.newest, now);
}
```

代次从 1 单调推进。换源清理旧记录，拒绝代次倒退。已确认同代的补充帧可直接 `append`。`focus` 过滤区域外一般事件，源重置及出现、消失等仍记录。事件预算为 256 条和 256 KiB，未读 120 秒或读取后 60 秒淘汰。最多保留 8 张各 1 MiB 的预览，另有采集后 120 秒硬上限。空闲期由 owner 调 `collect(now)`，`acknowledge_frame(id)` 提前释放预览。快照只提供弱引用。撤权时 `clear()` 并停止生产，既有副本由接收方负责撤销。历史内容不能作为当前输入目标或动作验证。

### 常驻源的多个消费者

`<mira/perception_consumer.hpp>` 的 `Consumer<Adapter>` 由单个任务串行持有。`Adapter` 提供 `View`、`Target`、`State` 值类型及 `gap(view)` 和 `unavailable(view)`。场景、对象和事件的最小适配示例见 [双消费者测试](../../tests/m39/perception_consumer_test.cpp)。

```cpp
mira::perception::Consumer<Adapter> task(initial);
auto current = read_authorized_snapshot();
task.project(current);
if (task.needs_sync(current)) request_resync();
if (auto reason = task.attention.poll(initial, current, task.start())) wake(reason);
```

每次只投影来源快照的副本。`attention.region/object/objects` 调整任务关注范围，断档、换源或目标版本变化使关注失效。绑定的模型来源由调用者鉴权。`acknowledge(current, cursor, offered_newest, epoch, gap)` 在交付成功后使用实际发送的水位和代次，`acknowledge_frame(projected, id)` 仅隐藏本消费者已读预览。撤权时停止租约，恢复后从新授权的快照重新附着。

### 近期场景与动作后观察

`<mira/resident_observation.hpp>` 提供 `perception::can_reuse(sample, live, request, started, now)`。在有效授权内投影场景，交付前再次从同一租约读取 `SceneStamp`。两次均须具备完整识别覆盖，来源、代次、原始帧序号、断档代次和原采集时刻一致。`started` 是本次观察起点，验证和零年龄请求只接受此后开始采集的帧。差分和局部请求需另行解析。`evaluate_observation` 同时检查聚合与各分量的原始时间，未来时间和倒置区间均失败。使用示例见[时间边界测试](../../tests/m39/resident_observation_test.cpp)。

仅有感知源的环境可用 `perception::observe_scene`。AgentLoop 在无截图能力时使用这一接口，将识别标签与观察内几何作为不可信数据交给模型。返回值须通过会话、来源、代次、分量质量、时效和取消检查。零年龄表示在本次操作开始后采集，允许传输耗时。正年龄验证同时检查原采集起点和返回时年龄。见[无截图环境模拟](../../tests/support/scene_environment.hpp)。

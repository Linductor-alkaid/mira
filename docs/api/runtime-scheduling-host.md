# Runtime 调度与生命周期的内部验证

> 状态：Active · 更新日期：2026-12-21 · 负责人：Mira Maintainers
>
> [M44-03](../plans/m44-public-contract-and-retirement.md) 撤销 [DEC-085](../decisions/DEC-085-runtime-scheduling-diagnostic-host.md) 中的独立诊断宿主，不再维护宿主侧的统计副本。

## 必须分开解释的观测面

Executor 路由累计值不是当前队列深度。命令入口可立即拒绝；取得 handle 表示已接纳，
不代表业务完成。等待超时不撤销该命令，调用方仍须核对执行结果和最终关闭报告。

[生命周期测试](../../tests/contract/runtime_lifecycle_test.cpp)用受控阻塞固定队列状态，
检查普通命令和关闭命令的容量拒绝、等待超时、解除阻塞后的回收和终态。
测试不测量真实设备中断耗时，也不是周期遥测服务。在已开启测试的 Debug 构建目录运行：

```bash
cmake --build build/debug --target mira_runtime_lifecycle_test -j 4
ctest --test-dir build/debug -R '^mira_runtime_lifecycle_test$' --no-tests=error --output-on-failure
```

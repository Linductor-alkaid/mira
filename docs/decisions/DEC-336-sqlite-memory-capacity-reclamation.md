# DEC-336：SQLite 记忆文件预算与内部容量回收

> 状态：Accepted · 日期：2026-12-21 · 负责人：Mira Maintainers · 冻结里程碑：B05
>
> 扩展：[DEC-116：SQLite Memory 文件总量边界](DEC-116-bounded-sqlite-memory-files.md)
> · 工作项：[B05-06](../plans/b05-memory.md)

## 背景

DEC-116 先建立了按 SQLite 文件字节限制写入的 VFS 边界，但没有定义满额后的内部记忆回收，
也没有证明低重要性优先、回收目标和 SQLite 文件收缩行为。若继续只在硬限额拒绝写入，宿主
就必须另行编排清理，违背记忆容量由 Mira 内部统一管理的要求。

## 决定

1. 容量预算只按该 memory store 的 SQLite 主库、WAL、SHM 和 rollback journal 实际文件字节总和
   计算。事件库、工件库、社会目录、目录项、文件系统块/目录开销和仓外副本不被伪装成已纳入该预算。
2. `SqliteMemoryStore::apply()` 在新 mutation 入账前自动尝试容量回收，不新增宿主清理入口。达到回收水位
   后，按已持久化的重要性升序、记录时间升序、ID 升序选择可淘汰记录；缺失或非法重要性按中性值处理，
   不能当作低重要性盲删。目标是预算的 70%，每批删除后 checkpoint 并重新测量四类文件。
3. 容量回收复用既有 `purge_record()`，并清理记录的版本、FTS、embedding、artifact 引用和在没有其他
   live memory provenance 引用时的事件 payload。`memory_scope_holds`、`memory_pending_guarded_erasures`
   和必要补记依据保护的记录不得直接进入候选。
4. 新建容量受限数据库使用 `PRAGMA auto_vacuum=FULL`。已经存在且不是 `FULL` 的数据库不进行盲删，
   容量回收报告 `blocked` 并保持原记录；`apply()` 对无法安全接纳的新 mutation 返回 `ResourceExhausted`。
5. `MemoryCompactionResult` 报告是否触发、是否阻塞、回收记录数、回收前后字节数和目标字节数。删除
   失败、无安全候选或回收无进展必须可见并可由下一次内部维护重试。

## 影响与边界

该决策把容量治理放回 Mira memory store 内部，避免宿主维护第二套清理编排。70% 是回收目标，不是
保证所有数据库都能达到的承诺；必要记录受保护、旧库不能收缩或文件系统本身拒绝操作时，系统必须
报告阻塞而不是删除有效记忆后假装达标。ArtifactStore/EventStore 的独立容量仍需各自的产品决策，
本决策不扩大 SQLite 预算的覆盖范围。

## 验证

`mira_m31_memory_capacity_test` 覆盖低重要性优先、高重要性保留、四类文件字节求和、回收至 70%、
重启读取、独占 owner、超限旧库不截断、scope hold 全保护阻塞和旧非 FULL auto-vacuum 阻塞。
B05-07 仍负责正式服务联合验收、真实 Mirage 部署和未覆盖存储边界。

# REFRESH-COALESCE-01 · 后台刷新合并

候选分支为 `refresh-coalesce-01`，直接继承 `quota-data-01-fix-01` @ `af7fb5a`。原调度以距上次释放 5 秒限流，无法等待一轮 BLE 投影收尾。Calendar 范围、连接变化和 RTC 触发的 Quota 倒计时还有独立的版本更新路径，同一轮数据到达时可能在不同时间引发呈现。

## 调度

- `sync_refresh.h::PageChanges` 复用页面位图，按批次记录首次及最后一次变更的单调毫秒。静默满 850 ms 或首次变更已满 5000 ms 时，一次取走并清空位图。无数据时不周期刷新，同步循环中没有新增定时器或等待，也没有逐包保留 UI 副本。
- `bridge_client.cpp` 中，Quota（含 RTC 推进的倒计时）、Usage、Usage Observation、Feed、Music、Weather、GitHub、Calendar、NEWS 的投影先更新数据，再合并页面。普通 Bridge 链路状态和 Calendar Range 回复也由同一应用层状态机处理。明确的拒绝或故障状态，需要时直接更新 Connections 或 Calendar。初始化的缓存首屏仍走原路径。
- `main.cpp` 在 Bridge 数据和 Calendar 投影处理之后集中释放该批，每个命中页面只递增一次版本。用户触控、切页及 Focus 的直接更新继续沿用现有刷新门限。若当前页通过这些路径已绘制最新状态，则清除它在尚未释放批次中的标记，其他页面的待更新保留。
- 屏幕路径按可见像素选择刷新。Overview 的两个 Quota 窗沿用 `af7fb5a` 的稀疏局刷，两个窗口变化时仍共享一次呈现。窗外像素变化时直接用同一最新帧完整刷新。若像素相同则跳过。一次后台批次最多请求一次当前页呈现，其他页随导航显示。
- BLE 接收、验证、缓存投影和 ACK/应用确认的时序继续独立于批次。既有物理刷新仍在应用任务同步执行，物理输出期间到达的新数据依旧需要等应用任务恢复调度。没有为消除该既有限制改动显示驱动或无线传输。

## 验证

定向调度测试覆盖静默窗口、持续输入的 5 秒上限、毫秒回绕、重复取批和交互抢先完成。主机模拟覆盖 Quota 与窗外 Music 同批时仅一次全刷、双窗局刷与全屏回退、导航直接消费及现有 Focus 计时和 13 页路径。完整接收器回归使用已有隔离协议夹具，55 个协议样本及 R01–R20 通过。

与 `af7fb5a` 的 58 份同名主机渲染结果逐文件一致。5 秒是后台批次释放上限，随后物理呈现仍受原 330 ms 刷新门限和同步面板输出约束。

Xtensa `-fstack-usage` 报告显示 `present()` 仍为 80 B，`BridgeClient::poll()` 仍为 3184 B，新增的 `flushPageChanges()` 为 32 B。这些是单函数栈帧，刷新 scratch 仍使用既有静态存储。

主机、接收器和构建日志位于工作区 `outputs/REFRESH-COALESCE-01/`。候选为软件验证版本。

H716 独立构建 PASS。应用 BIN 为 3381328 B，SHA-256 为 `86a1ecb134201900f68d118337aa45abc9de6bc61cf17796c7df21e8bc08240c`。PlatformIO 报告静态 RAM 56,372 B，Flash 3,380,969 / 6,553,600 B。镜像在输出目录的 `h716/build/nivea-h716/firmware.bin`。

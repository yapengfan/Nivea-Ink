# V0.40 工程增量 · REFRESH-COALESCE-01

本增量记录 `refresh-coalesce-01` 候选，产品基线仍继承 V0.40。固件血缘为 `af7fb5a` → REFRESH-COALESCE-01，保留前序刷新计时、Quota 双窗局刷和 loopTask 栈修复。

- 普通后台数据统一走应用任务的页面变化位图，静默 850 ms 或累计 5 秒时集中释放。用户导航、Focus 和需立即显示的故障保持直接路径。
- Overview 继续按双窗及窗外实际像素变化决定局刷、全刷或跳过。一次呈现使用该时刻的最新投影。
- 协议与 Bridge 发送策略沿用本地基线。候选主机回归和接收器测试通过，当前正式固件状态沿用既有记录。

[刷新调度说明](../REFRESH-COALESCE-01.md)

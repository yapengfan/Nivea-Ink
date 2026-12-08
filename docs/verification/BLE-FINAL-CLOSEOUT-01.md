# BLE-FINAL-CLOSEOUT-01 收尾记录

日期：2026-12-08（Asia/Shanghai）
设备：H716 / BLE-FIX-01；正式 BLE Bridge 由 **NiveaInk BLE Bridge** 计划任务运行
生产分支：`ble-production-01`（GitHub 修复 fast-forward 合并 `bbbb568`；本轮收尾提交见 Git 记录）

## 1. GitHub 修复合并

- `github-restore-01` @ `bbbb568` 仅包含 `Start-NiveaBridge.ps1` 的 GitHub 配置路径修复（+5 行）。
- `ble-production-01` @ `8e05130` 执行 `git merge --ff-only github-restore-01`，更新为 `bbbb568`。
- 已推送 `origin/ble-production-01`；未 force push，未覆盖其他提交。
- 生产启动器现在显式传递：
  `--github-config "C:\Users\menji\AppData\Local\NiveaInk\Bridge\github.json"`
- 临时硬链接 `C:\Users\menji\NiveaInk\Bridge\github.json` 已删除；canonical `%LOCALAPPDATA%\NiveaInk\Bridge\github.json` 保留，SHA-256 `e79485d8…726e1`。GitHub 仍为 `state=ready`、3 个真实仓库。

## 2. Windows 自动启动任务

任务名：**NiveaInk BLE Bridge**（与旧 Wi-Fi 任务分离）

| 项目 | 配置 |
| --- | --- |
| Principal | 当前用户，`InteractiveToken`，最低权限（不要求管理员） |
| 触发 1 | 当前用户登录后延迟 30 秒（等待用户会话/蓝牙适配器稳定） |
| 触发 2 | 每 5 分钟 liveness 触发 |
| 动作 | 仓库 `.venv\Scripts\pythonw.exe -I -B background.py <settings.json>` |
| 工作目录 | `C:\Users\menji\.gemini\antigravity\scratch\Nivea-Ink\bridge\Bridge` |
| 配置 | `%LOCALAPPDATA%\NiveaInk\Bridge\settings.json`（`transportMode=ble`，无 demo） |
| 单实例 | `MultipleInstancesPolicy=IgnoreNew` + 启动器 mutex + 8765 端口 |
| 恢复 | `RestartOnFailure` 10 次 / 1 分钟；加 5 分钟 liveness |
| 电源 | 允许电池启动、不因切电池停止、`StartWhenAvailable` |
| 日志 | `%LOCALAPPDATA%\NiveaInk\Bridge\logs\background.log` 与 `bridge.log`（轮转） |
| 状态 | Running，实例 1 |

手动入口：

```powershell
cd bridge\Bridge
.\Manage-NiveaBleBridge.ps1 Install|Start|Stop|Status|Restart
.\Manage-NiveaBleBridge.cmd Status
```

任务定义的 XML 归档在 `outputs/BLE-FINAL-CLOSEOUT-01/NiveaInk-BLE-Bridge.task.xml`。

## 3. 收尾测试

| 测试 | 结果 |
| --- | --- |
| 合并后 `-CheckOnly` | PASS |
| 合并启动器显式 GitHub 参数 | 子进程命令行确认包含 canonical `--github-config` |
| 删除硬链接后 GitHub | `state=ready`，3 仓库，仍 live |
| 任务启动 | Task Running，实例 1；PID 38816/28104（首次任务启动） |
| 任务日志 | `background.log` 记录 launcher-start/child-started；`bridge.log` 记录 BLE/ACK/发送 |
| 手动 Stop | Task Disabled、实例 0、8765 空闲、无 Bridge 子进程 |
| 手动 Start | Task Running、新 PID、单实例、GitHub/七类恢复 |
| 异常退出恢复 | 终止 Bridge 子进程 29988 后记录 `child-exited`/`launcher-exit code=1`；13:00:28 自动恢复新 PID 38212/30648 |
| 重复实例 | 恢复后仅一个 Bridge 子进程、一个 8765 owner |
| BLE | `BLE connected: pairing=paired mtu=517`；发送成功日志（含 ACK） |
| GitHub | `github.repositories live, state=ready, owned=3` |
| 七类 | Codex quota/usage/feed、Music、Weather、News、Calendar 均 live，`errors={}` |
| 实屏 | 操作者确认任务版屏幕正常，GitHub 3 仓库，其他六类正常 |

## 4. 回退

1. 停止并禁用新任务：

```powershell
cd bridge\Bridge
.\Manage-NiveaBleBridge.ps1 Stop
# 如需移除任务定义（保留配置/日志）：.\Manage-NiveaBleBridge.ps1 Uninstall
```

2. 恢复切换前配置（备份位于 `outputs/BLE-PRODUCTION-01/deploy/backup-20261208-115858/config/settings.json`，无 `transportMode`）。
3. 从旧 CAL-EVENT-01 release 重新启动旧 Wi-Fi 任务：

```cmd
C:\Users\menji\AppData\Local\NiveaInk\Releases\CAL-EVENT-01\Bridge\Manage-NiveaBridge.cmd Start
```

4. 旧 Wi-Fi 任务当前保持 Disabled、旧 release 完整保留；不要删除。保留 `background.log`/`bridge.log` 与新任务 XML。

## 5. 尚未完成

- **实际 Windows 重启/重新登录验收**：按任务要求未重启或注销电脑。登录触发（Delay 30s）已写入任务定义，但真实登录自启需项目负责人安排重启后确认。
- 屏幕照片未提供；以操作者目视确认和任务/BLE 日志为准。

## 6. 约束

未烧录/擦除 H716；未修改固件、UI、字体、JSON Schema；未修改七类数据采集逻辑；未删除旧 Wi-Fi Bridge；未提交账号凭据或个人敏感配置；未进行无关重构。

---

## Addendum（2026-12-08 文档同步）

以上第 5 节“实际 Windows 重启/重新登录验收仍为 PENDING”是本文生成时的状态，保留为历史记录。

后续 2026-12-08 已完成实际 Windows 重启验收：`NiveaInk BLE Bridge` 登录后自动启动，BLE 自动重连并恢复数据同步，用户确认通过。证据见 `docs/baselines/Nivea-Ink-Project-Baseline-v0.40.md` 第 4.6、14.2 节。

本 Addendum 不新增屏幕照片或未经记录的测试数据；原始收尾测试记录继续有效。

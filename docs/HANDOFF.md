# Nivea Ink 工程交接

> 本文保留 2026-12-08 的历史交接内容。现行版本见 [V0.48 基线](baselines/Nivea-Ink-Project-Baseline-v0.48.md) 与[发布索引](RELEASES.md)。

日期：2026-12-08

适用对象：新加入的 Codex、DSH 或其他协作者。开始任何修改前，请先读 [V0.40 基线](baselines/Nivea-Ink-Project-Baseline-v0.40.md)、本页和对应专项验收报告。

## 1. 项目用途与架构

Nivea Ink 是一台运行在 LILYGO T5-4.7-S3 H716 上的个人信息终端：

- **H716：** ESP32-S3、16 MiB Flash、8 MiB PSRAM、960×540 四位灰阶电子纸、GT911 触控、PCF8563 RTC。负责 BLE 接收、校验、缓存、导航和显示。
- **Windows Bridge：** 负责 Codex、Windows 媒体、天气、GitHub、RSS、Calendar 等本机/互联网采集、缓存、鉴权和 V1.0 快照构建，再通过加密 BLE GATT 发送给 H716。
- **不要求 H716 连接手机热点。** 电脑负责互联网访问；H716 通过 BLE 与电脑同步。
- **公共数据协议：** JSON Schema V1.0，保持稳定；BLE 只替换传输路径，不重新设计业务数据结构。
- **本机 HTTP：** 仅 `127.0.0.1:8765`，用于 Simulator、Snapshot 和诊断，不是 H716 的生产同步通道。

## 2. 当前生产身份

| 对象 | 当前值 |
| --- | --- |
| 仓库 | `yapengfan/Nivea-Ink` |
| BLE 生产分支 | `ble-production-01` |
| 生产代码基线 | `0f53050ff3d81d74bf407be001ebad5bf4f4ec6b`；本轮文档同步提交在其后 |
| 默认分支 | `ble-production-01`（2026-12-08 切换；`cal-event-01` 为历史分支） |
| H716 固件 | BLE-FIX-01；app0 `0x10000`；3,377,968 B；SHA-256 `2fa28e73c256d0c1a2f69ac7405d79b150b1e1840f40449cdb91214f519697a6` |
| BLE MAC | `a4:cb:8f:ef:cf:dc` |
| BLE 链路 | LE Secure Connections、Bonding、加密 GATT；`pairing=paired`、MTU 517 |
| 自动启动任务 | `NiveaInk BLE Bridge`（当前用户、InteractiveToken、最低权限） |
| 旧 Wi-Fi Bridge | CAL-EVENT-01 旧任务 Disabled；旧 release 保留，作为回退；不与 BLE Publisher 并行 |
| GitHub 数据 | 自动发现 `Nivea-Ink`、`Nivea-3D`、`ai-discussion-room`；Snapshot `ready` |
| UI/字体 | Open Sans 已集成；UI-TYPOGRAPHY-01、UI-BEAUTY-05 五页完成并实机确认 |

**身份区分：** `0f53050` 是 Windows Bridge 的 Git 提交，不是 BLE-FIX-01 固件构建提交。BLE-FIX-01 的候选 BIN SHA 不等于完整 app0 读回 SHA；当前未形成完整槽读回逐字节比较。

## 3. BLE 数据同步流程

```text
Windows 采集器 → Store 快照 → ble_publisher → BLE 分包/CRC32/ACK
  → H716 NimBLE Server → Receiver/cache → 既有投影 → 电子纸页面
```

- `transportMode=ble` 是当前生产模式；`http` 仅保留为旧 Wi-Fi/HTTP 回退。
- BLE 模式拒绝 `--lan` 和非 loopback bind，避免同一批数据经 LAN HTTP 和 BLE 双发。
- Publisher 只读 Store，不重复启动采集器。
- 正常只发送内容变化的 payload；断线重连或连接代次 `generation` 变化时，强制补发最新快照。
- 每次发送等待 ACK；失败不标记为成功，后续轮次重试。
- Calendar Range 通过设备请求特征读取 `first/day/offset`，由真实 `store.calendar_range` 投影；空范围也可以发送。
- Bridge 进程 Running 不等于每个上游模块每一轮都 `live`；必须看各模块 `status` 和 `updatedAt`。

## 4. 数据来源

七类主数据：

1. Codex quota（账户额度）。
2. Codex usage（账户 Usage / 本机今日补证）。
3. Codex feed（本地 Codex 会话事件）。
4. Music current（Windows GSMTC）。
5. Weather current（Windows 定位 + Open-Meteo；五日预报为可选）。
6. News RSS（RSS/RDF/Atom；默认六源）。
7. Calendar today / range（本地 ICS，`Asia/Shanghai` 划日）。

另有 GitHub 自动仓库发现：`Nivea-Ink`、`Nivea-3D`、`ai-discussion-room`；`repositories=[]` 为自动发现，无需 Token。

- News 状态区分尝试时间、成功验证时间和内容更新时间；304 保留内容时间；挑战页/部分失败保留有效缓存并标记状态。
- Weather 使用真实 Open-Meteo，不使用不匹配的合成 Provider。
- Music 无活动曲目时 `state=stopped` 是正常状态，不代表通道故障。
- Demo 数据仅用于显式 `--demo` 测试；正式任务不得使用 Demo。

## 5. H716 页面与固件背景

当前 13 页结构：

| 区域 | 页面 |
| --- | --- |
| WORK | OVERVIEW、CODEX FEED、MUSIC、GITHUB |
| LIFE | TODAY、CALENDAR、FOCUS、NEWS |
| SYSTEM | Device、Connections、Hardware、Display、Maintenance |

已保留/完成的核心功能：

- WORK/LIFE/SYSTEM 页面体系、触控导航、灰阶显示和刷新。
- Calendar 月历、42 格网格、日期选择、日程列表、范围缓存；CAL-EVENT-01 已实机验收。
- FOCUS 专注计时、短休/长休、手动确认、NVS 恢复；FOCUS-01B 已实机验收。
- NEWS 页面、缓存和分页；M8.7-01 补齐指定繁体字。
- NIVEA-02 静态立绘方向；四张立绘资源继续用于 OVERVIEW。
- Open Sans UI 字体和五页美化（Overview、Music、Today、Calendar、Focus）。
- BLE-FIX-01 修复 Calendar Request 尾部 NUL；加密配对、重连、Calendar Range 和七类同步实机验收通过。

历史版本（NIVEA-02、FOCUS-01B、CAL-EVENT-01、UI 候选）仍保留其报告和发布身份；不要用当前 BLE-FIX-01 状态覆盖旧报告。

## 6. Windows 自动启动与运行入口

任务：**NiveaInk BLE Bridge**

- 当前用户登录后延迟 30 秒启动；每 5 分钟 liveness；`IgnoreNew` 单实例。
- 失败后 1 分钟重试，最多 10 次；允许电池启动、切换电池不停止、`StartWhenAvailable`。
- 动作：仓库 `.venv\Scripts\pythonw.exe -I -B background.py <settings.json>`。
- 工作目录：`<仓库路径>\bridge\Bridge`（按实际部署位置调整）。
- 配置：`%LOCALAPPDATA%\NiveaInk\Bridge\settings.json`，必须 `transportMode=ble`。
- 日志：`%LOCALAPPDATA%\NiveaInk\Bridge\logs\background.log`（launcher 事件）和 `bridge.log`（BLE/采集详细日志，均轮转）。

手动入口：

```powershell
cd bridge\Bridge
.\Manage-NiveaBleBridge.ps1 Install|Start|Stop|Status|Restart
.\Manage-NiveaBleBridge.cmd Status
```

手动前台排障可使用 `Start-NiveaBridge.cmd`；同一时间只能运行一个 Bridge。

## 7. 本机配置与秘密

真实配置位于 `%LOCALAPPDATA%\NiveaInk\Bridge\`：

- `settings.json`、`github.json`、`news.json`、`news-cache.json`、`calendar.json`、`calendar.ics`、`weather/`。
- 配对 DPAPI 文件位于原配对运行时目录，由 `Start-NiveaBridge.ps1` 读取；不要移动、删除或重建。
- 账号 Token、Bearer、DPAPI 和任何秘密不得写入基线、交接、日志摘录、Git 或发布 ZIP。
- GitHub 配置路径由启动器显式传入 canonical `%LOCALAPPDATA%\NiveaInk\Bridge\github.json`，不依赖子进程 `LOCALAPPDATA`。

## 8. 回退

1. 停止并禁用新任务：`Manage-NiveaBleBridge.ps1 Stop`（必要时 Uninstall 任务定义，保留配置/日志）。
2. 恢复切换前 `settings.json`（备份位于 `outputs/BLE-PRODUCTION-01/deploy/backup-20261208-115858/config/settings.json`，无 `transportMode`）。
3. 从旧 CAL-EVENT-01 release 启动旧 Wi-Fi 任务：

```cmd
%LOCALAPPDATA%\NiveaInk\Releases\CAL-EVENT-01\Bridge\Manage-NiveaBridge.cmd Start
```

4. 旧 Wi-Fi 任务保持 Disabled、旧 release 完整保留；不要删除。保留 `background.log`、`bridge.log` 和任务 XML。

## 9. 协作来源

BLE 不是单一 Agent 完成：

- **AGY / Antigravity：** `ble-poc` `7106921`（BLE-POC-01）与 `ble-host-01` `dddba94`（BLE-HOST-01）早期原型；独立历史，不是生产祖先，不得 merge/cherry-pick。
- **朋友协作：** `0o7race/Nivea-Ink` / `ble-migration-01` / `ab53ded`；BLE Publisher、H716 BLE Server、Receiver/cache、Calendar Range 请求、WLAN 无关启动/传输、ACK 修复。已是生产祖先，不得重复合并。
- **DSH：** 加密/Bonding、NUL 修复、生产传输、启动器、generation 补发、GitHub 路径、自动启动等收尾提交；均进入生产分支。
- **UI：** `30df59d` 是独立 UI 提交，不属于 BLE 迁移。

完整 SHA、分支和核验命令见 [BLE 多 Agent 协作来源](verification/BLE-COLLABORATION-PROVENANCE-01.md)。

## 10. 已完成与遗留

已完成：

- H716 BLE-FIX-01 实机刷写、启动、加密配对、Calendar NUL 修复、断线重连和七类数据同步。
- Windows BLE 生产 Bridge、自动启动任务、单实例、异常恢复和重启后自动启动验收。
- GitHub 路径修复和三个公开仓库显示。
- UI-TYPOGRAPHY-01、UI-BEAUTY-05 五页美化。

仍需后续：

- BLE 长期稳定性、日志轮转和资源观察。
- 功耗/电池、HW-01 外壳与机械设计。
- SYSTEM 页面版本标签、灰阶条和逐字段实屏证据。
- 真实内容中的 Open Sans 缺字/繁体字样本确认。
- Simulator 与 13 页固件/数据状态对齐。
- 完整 app0 读回逐字节比较、长期运行和上游每轮 live 不作为已保证事实。

## 11. 高风险操作与授权

以下操作必须单独说明影响、备份、目标和回退方案，并等待用户明确批准：

- H716 固件刷写、Flash 擦除、Bootloader/分区表/OTA 元数据修改、NVS 清理。
- Bridge 正式版本切换、生产配置覆盖、计划任务修改。
- 驱动/刷新波形/USB 串口驱动变更。
- 合并 AGY 独立分支、重复合并朋友 Fork、改写历史或 force push。

本轮只做文档同步；未修改固件、Bridge 源码、BLE 协议、UI/字体、生产配置或计划任务，未停止/重启 Bridge，未烧录 H716。

## 12. 新协作者建议阅读顺序

1. [V0.40 基线](baselines/Nivea-Ink-Project-Baseline-v0.40.md)。
2. 本页与 [发布索引](RELEASES.md)。
3. [BLE 协作来源](verification/BLE-COLLABORATION-PROVENANCE-01.md)。
4. 对应专项报告：BLE-FIX-01、BLE-PRODUCTION-01、BLE-FINAL-CLOSEOUT-01、UI-BEAUTY-01-05。
5. `firmware/nivea/assets/README.md`、`bridge/Bridge/README.md` 和实际工作副本。

不要只读摘要或按文件名推断当前状态；当前生产分支是 `ble-production-01`，GitHub 默认分支也已于 2026-12-08 切换为 `ble-production-01`；`cal-event-01` 是历史分支。

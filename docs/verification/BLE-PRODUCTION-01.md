# BLE-PRODUCTION-01 正式 BLE 数据链路

分支：`ble-production-01`，基于 `fix/ble-calendar-nul` @ `41dd7ca`。
范围：把 Windows Bridge 的真实采集 Store 接入 BLE Publisher，并增加清晰的 BLE / HTTP 传输模式选择。不修改 JSON Schema V1.0、H716 固件、页面、字体和 UI。

## 1. 传输架构

| 模式 | 数据发布 | HTTP 服务 | 适用 |
| --- | --- | --- | --- |
| `ble`（默认，目标生产） | `ble_publisher` 通过 BLE 发送真实 Store 快照 | 绑定 `127.0.0.1`，仅供 Simulator/诊断 | 当前 H716（BLE-FIX-01） |
| `http`（回退） | 不启动 BLE Publisher | 可按旧配置绑定可信私有 LAN | 旧 Wi-Fi/HTTP 固件 |

- `bridge.py --transport {ble,http}`；`Start-NiveaBridge.ps1` 读取 `settings.json` 的 `transportMode`，缺省为 `ble`。
- BLE 模式拒绝 `--lan` 和非 loopback `--bind`，避免同一批数据同时经 LAN HTTP 与 BLE 发布。
- HTTP 模式不导入/启动 Bleak Publisher；Bleak 依赖缺失不影响旧 HTTP 回退。
- 两种模式不会同时启动。正式切换时必须先正常停止旧 Wi-Fi Bridge，再启动 BLE Bridge。
- 数据采集线程与模式无关，只在启动时各创建一次；Publisher 只读 Store，不启动采集器。
- Simulator、`/api/v1/snapshot`（loopback）和调试能力保留。

## 2. 真实数据源

Publisher 直接消费现有 `Store`，不复制、不改写数据包：

| 类别 | 采集路径 | 说明 |
| --- | --- | --- |
| Codex quota | `bridge.collect_once` → `scan_local` / account quota | 原有采集与校验 |
| Codex usage | `read_account_usage` / WHAM 补证 | 原有采集与校验 |
| Codex feed | `scan_local` 会话事件 | 原有采集与校验 |
| Music current | `sources.collect_once` → Windows GSMTC | 原有采集 |
| Weather current | `weather.run` → Open-Meteo + Windows 定位 | 原有采集与缓存 |
| News RSS | `news_source.run` → 真实 RSS 配置 | 原有采集与缓存 |
| Calendar today / range | `calendar_source.run` → 本地 ICS | `store.calendar_range` 由现有 Collector 更新 |

- 不使用 `bridge.demo` 作为生产数据；仅在显式 `--demo` 时发送演示数据，启动日志会标记 `DEMO DATA`。
- 数据包保留原有 `source`、`updatedAt` 和 V1.0 `data`；`Store.snapshot()` 的 `status`（live/cached/stale/no_data）在 Publisher 日志中记录为 `BLE sent type=... status=... updatedAt=...`。
- 不伪造时间戳、不把缺失数据填充成实时值；H716 仍按原有 `updatedAt`/TTL 规则判断失效。

## 3. Publisher 行为

- 自动发现 H716、使用现有 Windows Bond，检查 `pairing` 状态（`paired`/`unpaired`）。
- 断线自动重连；重连成功后**强制补发当前全部最新快照**，包括自动重连在两次发布轮询之间完成的情况（传输层连接代次 `generation` 变化会触发补发）。
- 连接期间只发送内容发生变化的 payload（按类型 + JSON 摘要）；无变化不重复发送。
- 每次发送使用现有 BLE Transport：分包、CRC32、ACK、超时；失败不标记为已发送，下一轮重试。
- 日志包含连接状态、pairing/MTU、每个发送包的类型/状态/`updatedAt`，以及连接、发送、日历范围错误。
- Calendar Range 继续读取设备请求特征，使用真实 `store.calendar_range` 投影；空的真实范围也正常发送 `state=empty`。

## 4. 真实数据源验证

只读验证脚本：`bridge/Bridge/verify_live_sources.py`。它读取现有生产配置和真实 Windows/Codex 数据，构建 Store，再用录制型 Transport 跑真实 Publisher；不启动 HTTP/BLE，不写生产配置，不使用 Demo 数据。

执行：`python -B verify_live_sources.py`

| 类别 | 状态 | updatedAt (UTC) | 发送 |
| --- | --- | --- | --- |
| codex.quota | live | 2026-12-08T03:51:39.252 | 283 B ✅ |
| codex.usage | live | 2026-12-08T03:51:43.333 | 567 B ✅ |
| codex.feed | live | 2026-12-08T03:51:35.322 | 2,984 B ✅ |
| music.current | live | 2026-12-08T03:51:46.244 | 195 B ✅（Windows GSMTC 当前 state=stopped，无活动曲目） |
| weather.current | live | 2026-12-08T03:45:00.000 | 1,153 B ✅（provider=Open-Meteo） |
| news.rss | partial_failure | 2026-12-08T03:51:52Z | 12,342 B ✅（一个 RSS 源失败，仍发送真实缓存/部分结果，状态保留） |
| calendar.today | live | 2026-12-08T03:51:35.293 | 189 B ✅ |
| nivea.calendar.range | ready | 2026-12-08T03:51:35.293 | 508 B ✅（真实 ICS 事件 total=1, events=1） |

结果：`PASS: all required categories reached the BLE publisher`。

- 设备侧 `weather.get` 实测为 `mode=follow_bridge, provider=Open-Meteo`，与真实验证包匹配，未使用不匹配的合成 Provider。
- News 在最终轮次有一个 RSS 源失败，envelope 标记为 `partial_failure` 并保留真实 `updatedAt`/缓存；没有用演示数据替换，也没有伪造成功状态。
- News 12,342 B < H716 `NewsMaxBytes` 32,768 B；Codex feed 等均在现有 BLE payload 限制内。
- 真实 Calendar Range 使用包含真实 ICS 事件的合法 42 天网格；生产时设备提供实际 `first/day/offset`。

## 5. 测试结果

| 套件 | 结果 |
| --- | --- |
| `test_ble_transport` | 16/16 通过 |
| `test_ble_publisher` | 8/8 通过（七类发布、去重、变更发送、断线/代次重发、失败重试） |
| `test_ble_production` | 5/5 通过（BLE loopback、拒绝 LAN、HTTP 回退、非法模式） |
| Bridge 完整 Python | 147 项：145 通过、1 跳过、1 个既有外部依赖错误（`NIVEA_LEGACY_RECEIVER_EXE` 未提供） |
| 真实数据源验证 | 七类全部到达 Publisher；PASS |

未发现重复发布或重复采集：Publisher 每轮按类型去重，采集线程只在启动时各创建一次。

## 6. Windows 启动与回退

正式 BLE：

```powershell
# settings.json 中设置 "transportMode": "ble"（缺省即 ble）
powershell -NoProfile -File .\Start-NiveaBridge.ps1 -CheckOnly
Start-NiveaBridge.cmd
```

或前台：

```powershell
python -B bridge.py --transport ble --account --timezone UTC --port 8765 ...
```

回退 HTTP/Wi-Fi：

```json
{ "transportMode": "http" }
```

```powershell
python -B bridge.py --transport http --account --timezone UTC --lan --bind 192.168.1.10 --port 8765 ...
```

切换步骤：

1. 正常停止当前 Bridge（旧 Wi-Fi 或 BLE），确认端口空闲。
2. 修改 `transportMode`，运行 `-CheckOnly`。
3. 启动新实例；不要在旧 Wi-Fi Bridge 未停止时启动 BLE Bridge。
4. BLE 模式若 Windows 保留过期 Bond，先在“设置 → 蓝牙和其他设备”移除 `Nivea-Ink`，再重新配对。
5. `NIVEA_BLE_PAIR=0` 仅用于旧原型设备；当前 H716 要求加密链路。

## 7. 安全与未完成项

- 未烧录 H716、未修改固件、未修改 UI/字体/JSON Schema。
- 未停止现有正式 Wi-Fi Bridge，未启动新的正式 BLE 发布服务；本任务仅做代码与只读真实数据验证。
- 真实数据源七类均可用；Music 当前无活动曲目（state=stopped），不是缺失。
- GitHub 不在本轮七类清单，Publisher 仍会发送已采集的 GitHub 快照；未改动其采集逻辑。
- BLE 实机部署与长时间运行验收待下一阶段。

---

## Addendum（2026-12-08 文档同步）

以上第 7 节“未停止现有正式 Wi-Fi Bridge、未启动新的正式 BLE 发布服务、BLE 实机部署与长时间运行验收待下一阶段”是本文生成时的任务状态，保留为历史记录。

后续已由 `BLE-FINAL-CLOSEOUT-01` 完成正式切换和 BLE 生产部署：

- 旧 Wi-Fi Bridge 正常停止，旧任务保持 Disabled、旧 release 保留；
- 正式 BLE Bridge 由 `NiveaInk BLE Bridge` 计划任务运行，加密 BLE、单实例、异常恢复和登录启动已配置并验收；
- 七类数据、GitHub 三仓库、ACK 和 H716 实屏已验收；
- Windows 实际重启后的自动启动、BLE 重连和数据恢复已完成后续验收。

证据见 `docs/verification/BLE-FINAL-CLOSEOUT-01.md`、`docs/baselines/Nivea-Ink-Project-Baseline-v0.40.md` 第 4.6、14.2 节。原文保留，不回写成后续状态。

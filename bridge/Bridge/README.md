# Nivea Bridge 0.1.10 · M8.6-03 H716 配套候选

M8.6-03 继承 M8.6-02。由 M8.6-01 人工升级时，沿用原 `settings.json`、NEWS 配置及缓存、可信网络与配对目录。用发布 ZIP 名和 SHA-256 区分修订，`health` 继续返回 `0.1.10`。在独立目录运行 `setup.bat`，从 M8.6-01 原目录卸载旧后台任务，再从候选目录预检、安装并启动。回退时卸载候选任务，再从 M8.6-01 原目录安装并启动。首次 NEWS 来源迁移步骤应跳过。

新闻源配置、数据接口、部署和回退见 [NEWS RSS 指南](README-NEWS.md)。

本地 ICS 配置、部署与回退见 [Calendar C1 指南](README-CALENDAR.md)。

Windows 定位、手动备用、天气缓存以及授权和回退操作见 [W1 天气指南](README-WEATHER.md)。

账户 Usage 首选 App Server。遇到已结束统计日缺桶时，在同一个补证用 App Server 会话中复读账户统计并获取临时请求凭据，向固定的 WHAM HTTPS 接口读取累计日曲线。Bridge 核对日桶、账户累计、统计日期和曲线约束，只有能够唯一确定缺桶才发布完整 V1.0 包。证据不足时保留此前有效包，冷启动显示 no_data。统计时区继续使用原配置，默认 UTC。今日缺桶继续传 null。补证要求 generated_at 落在本统计日，stats_as_of 至少覆盖昨日，日桶和累计锚点不得越过截止日。

复读比较按经过校验的日期键对齐 Token 和附加日桶元数据，并保留摘要一致性检查。同账号、当前统计日、内容相同的较早 WHAM 证据只推进 Bridge 内部核验时间并清除采集错误。返回包、`updatedAt` 及基于内容时间的过期规则保持原值。

NEWS 来源配置及历史迁移参考见 [NEWS RSS 指南](README-NEWS.md)。从 M8.6-01 升级及回退按本页步骤执行。

日常启停、日志、故障恢复与回退步骤见 [Windows 后台运行指南](README-BACKGROUND.md)。

GitHub 模块配置见 [GitHub 配置](README-GITHUB.md)。日常入口与严格 Usage 口径见 [M5.3 启动指南](README-M5.3.md)。

## 传输模式：BLE（生产）与 HTTP（回退）

当前 H716 使用 BLE 生产模式。Windows 继续负责 Codex、Music、Weather、News、Calendar 的全部互联网/本机采集；H716 只通过 BLE 接收现有 V1.0 快照。

- `settings.json` 新增 `"transportMode": "ble"`（缺省即 `ble`）。`Start-NiveaBridge.cmd` 会把它传给 `bridge.py --transport ble`。
- 启动器显式传递 `--github-config "<settings目录>\github.json"`，GitHub 配置不依赖子进程 `LOCALAPPDATA`；canonical 配置仍为 `%LOCALAPPDATA%\NiveaInk\Bridge\github.json`。
- BLE 模式的 HTTP 服务仅绑定 `127.0.0.1`，供 Simulator 和诊断使用；不接受 `--lan` 或非 loopback `--bind`，避免同一批数据同时走 LAN HTTP 与 BLE。
- BLE Publisher 复用现有 Store 与采集线程，支持现有 Bond/加密、自动重连、ACK/CRC32/超时、重连后最新快照补发；只发送发生变化的 payload。
- 日志会记录 `BLE connected: pairing=... mtu=...`、`BLE sent type=... status=... updatedAt=...` 及连接/发送错误。
- 回退旧 Wi-Fi/HTTP 固件时设置 `"transportMode": "http"` 或使用 `--transport http`；该模式启用 LAN HTTP，不启动 BLE Publisher。不要同时运行旧 Wi-Fi Bridge 和新 BLE Bridge。
- 真实数据源到 Publisher 的只读验证：在当前目录运行 `python -B verify_live_sources.py`；它读取现有生产配置和真实 Windows/Codex 数据，不使用 Demo 数据。
- 切换前先正常停止当前 Bridge 并确认端口空闲；BLE 模式若 Windows 保留过期 Bond，先在“设置 → 蓝牙和其他设备”移除 `Nivea-Ink` 后重新配对。

完整记录见 [BLE-PRODUCTION-01 验证文档](../../../docs/verification/BLE-PRODUCTION-01.md)。

## Windows 登录自启（NiveaInk BLE Bridge）

正式 BLE Bridge 使用独立计划任务 **NiveaInk BLE Bridge**；旧 Wi-Fi 任务保持 Disabled，旧 release 保留。任务使用当前 Windows 用户、交互式登录令牌、最低权限，不要求管理员权限。

```powershell
cd bridge\Bridge
powershell -NoProfile -File .\Manage-NiveaBleBridge.ps1 Install
powershell -NoProfile -File .\Manage-NiveaBleBridge.ps1 Start
powershell -NoProfile -File .\Manage-NiveaBleBridge.ps1 Status
powershell -NoProfile -File .\Manage-NiveaBleBridge.ps1 Stop
powershell -NoProfile -File .\Manage-NiveaBleBridge.ps1 Restart
```

也可使用 `.cmd` 包装入口：`Manage-NiveaBleBridge.cmd Status` 等。

- 触发：当前用户登录后延迟 30 秒启动；另有每 5 分钟 liveness 触发。
- 单实例：`MultipleInstances=IgnoreNew`，启动器 mutex 和 8765 端口共同防止重复 Publisher。
- 恢复：失败后 1 分钟重启，最多 10 次；`background.py` 持续记录并保留日志。
- 运行：仓库 `.venv\Scripts\pythonw.exe -I -B background.py <settings.json>`，工作目录为 `bridge\Bridge`；`settings.json` 必须是 `"transportMode": "ble"`，不使用 `--demo`。
- 日志：`%LOCALAPPDATA%\NiveaInk\Bridge\logs\background.log`（启动器事件）和 `bridge.log`（BLE/采集详细日志，轮转保留）。
- `Start-NiveaBridge.cmd` 仍可用于手动前台排障；同一时间只能运行一个 Bridge。
- 回退：`Manage-NiveaBleBridge.ps1 Stop` 后，将切换前备份的 `settings.json`（无 `transportMode` 或为 `http`）恢复到 `%LOCALAPPDATA%\NiveaInk\Bridge\settings.json`，再按 [Windows 后台运行指南](README-BACKGROUND.md) 从 CAL-EVENT-01 原目录启动旧 Wi-Fi 任务；不要删除旧 release。

收尾与任务配置记录见 [BLE-FINAL-CLOSEOUT-01 验证文档](../../../docs/verification/BLE-FINAL-CLOSEOUT-01.md)。

## 手动前台运行与依赖

1. 解包到新目录，在其中的 Bridge 文件夹内运行 `setup.bat`，确认显示 `Setup complete.`。安装器创建本版本的 .venv，安装固定版本的 truststore 和 Windows 媒体依赖，并试运行程序入口。
2. 在计划切换时从旧启动器所在目录正常停止旧服务。保留用户 settings.json、github.json 和 runtimeDirectory 指向的原配对目录。
3. 在新 Bridge 目录运行 `powershell -NoProfile -File .\Start-NiveaBridge.ps1 -CheckOnly`。预检通过后双击 `Start-NiveaBridge.cmd`。启动器优先使用新目录的 .venv，并从原配对目录读取既有 DPAPI 文件。原目录和新目录的停止命令分别管理各自的实例。
4. 确认已鉴权的 health 报告 0.1.10，检查 Bridge 网页的今日 Token 与已有 Usage 数据。回退时正常停止新实例。后台模式先从新目录卸载任务，再从 M8.6-01 原目录重新安装并启动。

Windows 上 GitHub HTTPS 使用系统证书存储并验证主机名，代理沿用 urllib 的系统及环境配置。证书链验证失败时可在 Snapshot 的 errors 中查看脱敏原因。应用入口的初始化时机遵循 [truststore 使用说明](https://truststore.readthedocs.io/en/stable/#user-guide)。

## M5 历史配置参考

本版本用于 Windows 本机采集与 H716 主动拉取。完整配对、接口、数据来源、来源绑定及缓存说明见 [M5 配置与接口](M5-配置与接口.md)。

## 启动

1. 在 Windows 桌面用户会话中运行 setup.bat。
2. 仅首次配对时，在本地密码管理器中生成并保存 24–128 位 URL 安全随机配对密钥。在隐藏提示中输入，或通过秘密存储注入 NIVEA_BRIDGE_PAIRING_KEY。
3. start-live.bat 使用回环地址，传入 --account --timezone UTC，采用严格 Usage 模式。若本机命令包装器不可用，可在同一命令中通过 --codex-exe 指定已安装的 codex.cmd 或 codex.exe。start-demo.bat 仅用于演示；产品会拒收 demo。
4. 用户确认电脑和 H716 同处个人热点后，才使用 --bind 指定该接口的私有 IPv4。设备端仍检查 RFC1918 范围。无须停止防火墙或配置公网转发。

## Usage 统计

严格模式要求七个已完成自然日齐全。显式兼容模式仅在确有缺日、覆盖起点且同一账户所有已知桶之和等于 lifetimeTokens 时按选择的语义补零。有完整七日的包按正常规则验证；缺失今日仍为 null，真实 0 保留为 0。校验失败保留缓存及原时间。后台缺日语义及日桶边界尚待确认。UTC 是本轮采集配置；板上 RTC 当地日期及其 UTC 偏移独立。局部 JSONL 统计仅用于诊断。

### 今日 Token 的本机观测

Bridge 网页有一个「今日 Token（UTC）」显示项。当天账户值有效时优先显示账户值，包括显式的 `0`。账户值缺失时显示当日有效本机观测，并标注「本机」。本机观测须具有 UTC 当日日期、可校验的来源和时间戳，且观测时间距当前不足 30 分钟。北京时间 08:00 切换 UTC 统计日。账户值的缓存或过期状态继续由原 Usage 模块状态呈现。

Bearer `GET /api/v1/snapshot` 可通过请求头 `X-Nivea-Usage-Today: display-v1` 请求可选的 `usageTodayDisplay` 展示对象，其中 `tokens` 为数值或 `null`，`source` 为 `account`、`local` 或 `null`，另含 `date` 和 `timezone`。默认 Snapshot 和 `/api/v1/codex/usage` 保持原响应。

H716 M8.6-03 通过独立 Bearer `GET /api/v1/codex/usage-today` 读取本机观测。有效时返回 HTTP 200 和不超过 512 字节的 JSON，包含 `tokens`、`source: "local"`、UTC `date`、`timezone: "UTC"` 和 `observedAt`。无观测、过期或演示模式返回 204。C1 旧固件继续使用原账户端点，新固件接旧 Bridge 的 404 时回到原账户显示。H716 用有效 RTC 检查 UTC 日期及 30 分钟期限，并要求当天账户包显式 `today: null` 才显示「本机」。

定向运行 `python -B -m unittest -v test_device_today test_usage_today`。联调前用 H716 源码包的 `nivea\checks\usage_today.cmd` 编译主机检查，并将 `NIVEA_USAGE_TODAY_HOST` 设为生成的 `usage_today.exe` 的绝对路径，以运行真实 Bearer 回环和设备数据投影。独立 Bridge 环境可单独运行 Python 检查。

`localDiagnostic` 的原字段继续单独提供本机 Session 观测。

| 字段 | 口径 |
| --- | --- |
| `observedTodayTokens` | 可从 Windows 本机近期 Codex 会话确认的正增量之和。无充分记录时为 `null`。 |
| `observedTodayScope` | `local_recent_observed_sessions`，表示本机有限扫描范围。 |
| `observedTodayDate` | 本次观测的 UTC 日期，独立于账户 `--timezone`。 |
| `observedTodayUpdatedAt` | 产生有效观测的扫描完成时间，使用 UTC。无有效观测时为 `null`。 |

扫描 `<CODEX_HOME>/sessions`（默认 `~/.codex/sessions`），按文件修改时间取最多 200 个 `.jsonl` 文件。每个文件读取元数据首行（最多 1 MiB）和尾部最多 2 MiB，只有完整换行结束的事件参与计算。`files`、`truncated` 和 `parseErrors` 描述一次扫描的覆盖情况。午夜过后，如果当天扫描尚未产生观测，Snapshot 返回 `null`。

同一会话按事件 UTC 时间处理累计计数，仅纳入首次观察到的增长。轮转或副本保留原会话 ID 时合并，同一时间和累计值的共享历史只计一次。首个累计值只有在同一 UTC 日存在可靠会话起点且等于单次增量时才可计入。跨 UTC 日的累积差分最多计入事件报告的单次增量。无法定位的初始累计、重置导致的不确定区间、超出扫描范围的历史及其他电脑或云端活动可能使观测偏低。此前的 `observedDailyDeltas` 继续按配置时区提供最多八个观测日期。两组本机数据均独立于账户 `today`、七日图和累计总量。

## 自动化回归

先在 VS x64 Native Tools 提示符运行固件子工程的 checks/receiver.cmd，传入测试输出目录和原协议根目录。设置 NIVEA_RECEIVER_TEST_EXE 为生成的 receiver.exe 绝对路径。然后在 Bridge 目录用安装的虚拟环境执行 python -m unittest -v。缺少接收器会使集成验收失败。

smoke_local.py 的 --receiver、--codex-exe 和 --timezone UTC 用于真实来源的脱敏回环检查；输出兼容性、状态和错误类别。它使用临时回环端口，业务正文只存在于测试进程内存。

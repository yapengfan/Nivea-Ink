# Unreleased

- Retry transient GitHub inventory failures during startup after 15, 30, 60, 120 and 300 seconds. Resume the configured interval (default 15 minutes) after recovery. Preserve rate limits and cached data.

# Bridge 0.1.14 · POWER-OPT-ADVANCED-01 candidate

- Skip only the duplicate Calendar companion for an acknowledged, identical live computer packet with a newer timestamp, no errors and no next event. Still send calendar.today with every new timestamp. Always resend after link changes, delivery failures and next-event or state transitions.
- Upgrade only ble_publisher.py over POWER-OPT-FINAL. Use the included updater to restore POWER-OPT-FINAL.

# Bridge 0.1.14 · POWER-OPT-FINAL candidate

- Defer only a newer sample time for an already acknowledged, unchanged local UTC Usage observation. Renew on samples 240 s apart, or at age 300 s issue the latest real sample on the next publisher round. Retain instant changed-value delivery, reconnection replay and failure retries.
- Upgrade only ble_publisher.py over POWER-OPT-05. Use this package's updater for rollback to POWER-OPT-05, then the original POWER-OPT-05 updater for rollback to V0.45.

# Bridge 0.1.14 · POWER-OPT-05 candidate

- Coalesce timestamp-only samples on same-minute single-source live music and visible Calendar queries. Preserve all timeline, playback, health and selection changes, first transmission and generation replay.
- Limit calendar snapshot errors to Calendar. Remote ACKs, deadlines, security, V1 payloads and collector cadence are unchanged.
- The updater now targets e3b1ac8. Only ble_publisher.py is replaced, with its own verified pre-update backup. See README-UPDATE.md and verify file hashes.

# Bridge 0.1.14 · PERF-11–13 candidate

- PERF-12 reuses bounded, per-file session summaries and short-lived App Server reads within a single collection. Fresh identity checks, UTC aggregation and WHAM confirmation still apply.
- Avoid re-encoding unchanged acknowledged BLE snapshots and duplicate Publisher reconnects during transport recovery. Keep connection-generation replay, calendar requests and per-module acknowledgements.
- See README-UPDATE.md for the verified in-place Update-Bridge.cmd workflow and rollback. Identify this candidate by its manifest. The runtime version is unchanged.

# Bridge 0.1.10 · BRIDGE-USAGE-02

- 恢复 `assumeMissingZero` / `--assume-missing-zero` 对账户 Usage 采集的作用。在统计起点已覆盖且可见日桶合计等于账户累计时，按现有稀疏日桶规则将缺失的已完成日期补为 0。
- 累计有差额或覆盖不足时沿用 WHAM 补证。无法唯一确认的用量仍保留未知状态。今日缺桶继续为 `null`，关闭选项时沿用严格模式。

# Bridge 0.1.10 · M8.6-03 H716 本机今日 Token

- 增加 Bearer 只读接口 `/api/v1/codex/usage-today`，为 H716 单独提供有效的 UTC 当日本机观测及观测时刻。
- 保留 M8.6-02 网页投影、默认 Snapshot 以及 V1.0 `codex.usage` 账户字段。

# Bridge 0.1.10 · M8.6-02 今日 Token 展示

- Bridge 网页优先显示当前 UTC 日的账户今日值，缺失时使用同日、未超时且来源有效的本机观测。显示项标注「账户」或「本机」。
- 通过可选 Snapshot 视图提供展示所需字段。默认 Snapshot、V1.0 账户 Usage、历史汇总及现有 H716 固件继续沿用原行为。

# Bridge 0.1.10 · M8.6-01 Codex Usage 数据一致性

- 账户 Usage 补证按已验证日期比较 RPC 日桶，继续核对账户摘要、同账号、同日快照和 WHAM 累计锚点。
- 同账号、同统计日、内容相同的较早 WHAM 补证可记录成功核验，保留原数据包、内容更新时间及过期行为。

# Bridge 0.1.10 · M8.5-02 NEWS 可靠性

- 识别 HTTP 200 的 RSS Client Challenge 页面，沿用该源最近有效缓存，并让其他来源继续采集。
- 兼容旧 Nature 缓存中的出版日，在验证通过后补内部排序字段，保留公开文章字段、原内容更新时间和 `publishedAt: null`。
- 分开记录抓取尝试、成功验证和内容变化时间。按真实验证时间判断过期，沿用原 V1.0 和旧 NEWS 接收器协议。

# Bridge 0.1.10 · M8.5-01 NEWS 来源升级

- 默认采用 BBC World、BBC 中文、BBC Technology、The Guardian World、Associated Press 和 Nature。按实际列表执行出版方 40% 上限并交错展示。BBC 三路共享配额。
- 完善 BBC 链接跨源去重，识别 Nature 的仅日期字段。真实时间缺失时继续提供 `publishedAt: null`。
- 提供 NEWS 配置与缓存备份迁移入口。继续沿用 Bearer、NEWS 响应结构、V1.0 和原有固件接收器。

# Bridge 0.1.10 · M8.4-00 候选修订

- GitHub 超时退避重试一次，提交与 Release 失败时保留仓库清单。列表失败沿用最近成功快照的原始时间，按有效期显示缓存或过期。
- Bridge 网页与 Snapshot 诊断新增 UTC 今日本机 Token 观测。会话累计去重，扫描覆盖范围有界。账户 Usage、V1.0 数据结构及现有固件继续沿用原接口。

# Bridge 0.1.10 · M8.3-01 NEWS RSS

增加独立 RSS 采集、持久缓存和 Bearer 只读端点。

# Bridge 0.1.9 · Calendar C1

接入只读本地 ICS。使用现有 calendar.today 发布并在 Snapshot 提供下一条定时事件。

# Bridge 0.1.8 · W2/W3

离线中文城市名与五日预报。新版请求协商 forecast 字段，当前天气及预报共用快照与缓存。

# Bridge 0.1.7 · W1 候选版

新增 Windows 系统定位、离线城市匹配和 Open-Meteo 采集。现有启动器按设置目录隔离天气缓存，沿用 V1.0 weather.current 与原配对。

# Bridge 0.1.6 · 候选版

- 完整账户周沿用原 RPC；严格校验发现缺桶时比较同会话复读结果、WHAM 全部显式日值与 lifetime。WHAM 使用现有 Windows TLS 信任、固定 HTTPS 目的地、禁止重定向、8 秒网络超时及 2 MiB 响应上限。
- 每个累计锚点区间扣除显式日桶后，零余量可分配给区间内全部未知日，正余量仅可分配给唯一个未知日。无锚点、歧义、冲突或过期均拒绝发布。补证包使用服务器 generated_at。
- 协议、固件、用户配置、缓存策略及额度口径沿用既有版本。

# Bridge 0.1.5 · 登录启动与后台恢复

- 新增当前用户的 Task Scheduler 管理入口，支持登录启动、隐藏运行、查询、暂停、恢复、重启和卸载。
- 同一任务使用登录触发、失败重试和两分钟补启动。已运行时忽略额外触发。后台等待可信 WLAN，每次绑定前执行原 GUID、配置文件、私有地址和端口检查；运行中定期复查绑定。
- 复用原 DPAPI、启动互斥和标准输入退出机制。无窗口动作仅记录固定生命周期事件，日志按大小轮转。线上数据模块、认证与证书依赖沿用 0.1.4。

# Bridge 0.1.4 · Windows GitHub TLS

- Windows 应用入口在导入采集器和 HTTP 客户端之前启用 truststore 0.10.5。urllib 沿用既有代理配置。
- setup.bat 安装 Windows 正式依赖并检查程序能否加载。一键启动优先选择当前发布目录的虚拟环境；配对材料仍从原运行目录读取。
- Snapshot 中的脱敏诊断区分证书验证、其他 TLS 握手、超时、传输和限流。模块继续沿用 V1 数据与已有接收路径。
- 新增 Windows 初始化顺序、代理保留、直接与包装异常、缓存回退测试。公开仓库检查从正式采集线程入口覆盖 Snapshot、模块端点和固件主机接收器。

# Bridge 0.1.2 Windows 启动器修订

- 将保存的 WLAN GUID 与 Windows 返回的网卡 GUID 分别解析为 System.Guid。无效或空 GUID 拒绝，继续校验物理 WLAN、启用状态、配置文件及接口上的私有 IPv4。
- Windows 启动器依次寻找 PATH 上的 codex.cmd、用户 npm 全局目录的 codex.cmd、PATH 上的 codex.exe。批处理使用 Windows 命令解释器及固定 App Server 参数，原生程序直接启动。
- App Server 启动失败、提前退出和超时显示不同错误。结束时关闭标准输入；Windows 批处理进程树超时后执行清理。App Server 子进程环境剔除 Bridge 配对密钥。
- 配置模板、直接回环入口与真实数据诊断采用严格 Usage 默认值。显式兼容选项仍可由操作员选择。无有效快照显示 no_data，未知今日值为 null。
- Windows 5.1 测试使用合成 DPAPI 材料，覆盖真实 WLAN 预检、回环、鉴权、Snapshot、重复启动、端口冲突及停止。Python 测试覆盖 .cmd 调用、环境隔离和子进程超时。

# Nivea Ink 项目基线 V0.40

**基线日期：** 2026-12-08（北京时间）

**直接继承：** V0.39

**项目阶段：** Nivea Ink 1.0 核心系统与 BLE 正式部署验收完成；进入长期稳定性、能源与外壳完善阶段

**当前 H716 正式运行固件：** BLE-FIX-01

**当前 Windows Bridge 生产分支：** `ble-production-01`，HEAD `0f53050ff3d81d74bf407be001ebad5bf4f4ec6b`

**公共数据协议：** V1.0（保持不变）

**本版性质：** 完整状态快照。V0.39 及更早基线、源码、发布包、验收报告、日志和回退材料全部保留，不覆盖历史。

> **重要状态声明**
>
> V0.39 的当前设备状态（FOCUS-01B）和 Bridge 状态（UNKNOWN）均已被 2026-12-07 至 2026-12-08 的后续实机工作取代。当前 H716 运行 BLE-FIX-01；Windows 端运行 BLE 生产模式 Bridge，使用加密 BLE GATT 与 H716 同步。
>
> 2026-12-07 完成 UI-TYPOGRAPHY-01、UI-BEAUTY-05；2026-12-08 完成 BLE-FIX-01 实机修复验收、Bridge 正式 BLE 部署、GitHub 配置恢复、自动启动任务及后续 Windows 重启验收。当前生产代码身份以 `yapengfan/Nivea-Ink` 的 `ble-production-01` 分支为准。
>
> 本版区分固件 BIN 身份、Bridge Git 提交身份、候选构建、esptool 写入校验和完整 Flash 读回。**BLE-FIX-01 的候选 BIN SHA-256 不得写成完整 app0 读回哈希；当前 Windows Bridge commit 不得误写成 H716 固件构建 commit。**

---

## 0. 基线用途、状态术语与维护规则

本文件是 Nivea Ink 的长期项目事实与当前状态快照，供新的 GPT、Codex 或其他协作者直接恢复上下文。它不是开发日志，也不是测试报告。

### 0.1 证据层级

必须分别记录：

1. **源码实现：** 当前被审计源码中存在对应实现。
2. **软件验收：** 单元测试、主机回环、协议测试、渲染或回归通过。
3. **构建验收：** 指定源码 clean build 通过并生成候选镜像。
4. **发布完整性：** 发布 BIN、源码 ZIP、清单和 SHA-256 已核验。
5. **刷写验收：** 目标地址写入完成，必要的读回与候选镜像一致。
6. **启动验收：** 设备正常启动，串口及关键服务状态符合预期。
7. **实屏功能验收：** 用户在 H716 上实际操作并确认对应行为。
8. **长期运行验收：** 有足够运行周期、故障恢复和资源观察证据；不能由单次启动替代。

### 0.2 状态术语

- `DONE`：指定功能已实现。
- `PASS`：指定范围的验收通过。
- `PARTIAL`：部分实现或部分证据通过。
- `PENDING`：等待验证。
- `TODO`：尚未实现。
- `DEFERRED`：主动暂缓。
- `UNKNOWN`：当前证据不足，不能确认。

### 0.3 基线维护规则

- 基线保留长期有效的产品目标、架构、功能规格、已确定决策、当前运行身份和遗留事项。
- 已完成的功能不能因结项而从后续基线删除；历史决策及其边界也必须保留。
- 详细测试步骤、原始日志、截图、刷写记录和哈希清单独立归档。基线只记录结论、适用范围和证据入口。
- 新基线只新增版本，不覆盖旧基线。
- 历史证据在对应文件和功能未变化时继续有效，不为形式上的全绿重复执行无关测试。
- 新证据与旧基线冲突时，记录变更原因、来源和时间点，不静默改写历史。
- 不得把候选 BIN 哈希写成实机读回哈希；不得把软件 PASS 写成实屏 PASS；不得把单次实屏 PASS 写成长期运行 PASS。

---

## 1. 当前项目状态总览

### 1.1 当前运行与部署状态

| 对象 | 当前身份 | 状态 |
|---|---|---|
| H716 正式运行应用 | BLE-FIX-01，app0 `0x10000` | 已在 COM4 实机刷写；esptool 写入校验、启动、BLE 加密配对及 Calendar NUL 修复实测 PASS |
| H716 当前设备 | LILYGO T5-4.7-S3 H716；BLE MAC `a4:cb:8f:ef:cf:dc` | BLE `encrypted=1`、`bonded=1`、MTU 517；Calendar Range 和七类业务数据可经 BLE 同步 |
| BLE-FIX-01 镜像 | 3,377,968 B；SHA-256 `2fa28e73c256d0c1a2f69ac7405d79b150b1e1840f40449cdb91214f519697a6` | app0 `0x10000` 写入及 esptool `--verify` PASS；未形成完整 app0 读回逐字节比较 |
| Windows Bridge | `yapengfan/Nivea-Ink`，`ble-production-01`，HEAD `0f53050ff3d81d74bf407be001ebad5bf4f4ec6b` | BLE 正式生产分支已推送；真实 Store → BLE Publisher 链路运行 |
| Windows 自动启动 | 任务 `NiveaInk BLE Bridge` | 登录触发、异常恢复、单实例及 Windows 重启后自动启动验收 PASS |
| 旧 Wi-Fi Bridge | CAL-EVENT-01 旧任务 | Disabled；旧 release 保留，作为回退路径，不与 BLE Publisher 并行运行 |
| GitHub 数据 | `yapengfan`，自动发现三个公开仓库 | Snapshot `ready`；H716 收到并显示三个仓库 |
| 公共数据协议 | JSON Schema V1.0 | 保持不变；BLE 仅替换传输路径，不重设计业务数据结构 |
| UI / 字体 | UI-TYPOGRAPHY-01、UI-BEAUTY-05 | Open Sans 已集成；Overview、Music、Today、Calendar、Focus 五页美化完成并实机确认 |
| 产品阶段 | Nivea Ink 1.0 核心系统 | 核心部署验收完成；长期运行、功耗/电池、外壳及部分 SYSTEM 字段仍需后续工作 |

### 1.2 第一阶段已经完成并保留的核心能力

- WORK、LIFE、SYSTEM 页面体系及其既有业务；当前固件为 13 页结构。
- Windows Bridge 与 H716 之间的 JSON Schema V1.0 数据协议、设备配对、模块同步和缓存。
- Codex Quota / Usage、Codex Feed、Windows Music、GitHub、Weather、NEWS。
- 公历核心、Calendar 月历、ICS 日期范围联动和 TODAY 下一项日程。
- FOCUS 专注计时、短休/长休、手动阶段确认、今日统计和 NVS 恢复策略。
- BLE LE Secure Connections、Bonding、加密 GATT、分包、CRC32、ACK、自动重连和重连后最新快照补发。
- Windows BLE Bridge 正式后台任务、日志、单实例、异常退出恢复及登录启动。
- Open Sans UI 字体与五页 UI 美化；四张静态 NIVEA 立绘资源继续作为 OVERVIEW 的视觉资源。

“Nivea Ink 1.0 核心系统验收通过”不等于长期无故障运行、功耗/电池续航、最终外壳、所有 SYSTEM 字段逐项验收或所有繁体字目标样本实屏验收均已完成。

## 2. 硬件与分区

### 2.1 目标设备

| 项目 | 当前确认值 |
|---|---|
| 开发板 | LILYGO T5-4.7-S3 H716 |
| PCB | V2.4 |
| 主控 | ESP32-S3 |
| Flash | 16 MiB |
| PSRAM | 8 MiB |
| 屏幕 | 4.7 英寸电子纸，ED047TC1 |
| 分辨率 | 960 × 540 |
| 灰阶 | 4-bit |
| 触控 | GT911 |
| RTC | PCF8563 |
| 40-pin GPIO 排针 | 当前未安装 |

官方标称外形尺寸、CAD 尺寸和实物测量尺寸必须分别标注；外壳设计不得把官方标称值当成 PCB 精确尺寸。

### 2.2 分区布局

| 分区 | 起始地址 | 大小 |
|---|---:|---:|
| NVS | `0x9000` | `0x5000` |
| otadata | `0xE000` | `0x2000` |
| app0 | `0x10000` | `0x640000`（6,553,600 B） |
| app1 | `0x650000` | `0x640000`（6,553,600 B） |
| SPIFFS | `0xC90000` | `0x360000` |
| coredump | `0xFF0000` | `0x10000` |

普通应用更新只允许写入经预检确认的目标应用槽。不得为了普通固件更新整片擦除 Flash、擅自修改 Bootloader/分区表/OTA 元数据、覆盖 NVS 或重建配对。

---

## 3. 固件版本血缘与发布身份

### 3.1 固件与 UI 迭代主线

```text
W2/W3 C1
  └─ M8.1-01 / M8.2-01 / M8.2-02 / M8.3-02
       └─ M8.6-04：统一固件
            └─ M8.7-01：NEWS 繁体字形补充
                 └─ CAL-EVENT-01：Calendar 日期范围联动
                      └─ FOCUS-01B：专注计时系统
                           └─ NIVEA-02：13 页结构与静态立绘方向
                                └─ UI-TYPOGRAPHY-01：Open Sans UI 字体
                                     └─ UI-BEAUTY-01–05：五页视觉收尾
                                          └─ BLE-FINALIZATION-01：BLE 安全链路
                                               └─ BLE-FIX-01：Calendar Request NUL 修复
```

以上表示项目功能迭代与交付顺序，不等同于每一个本机临时工作树都拥有独立、完整的 Git release commit。当前 GitHub 集成分支 `ble-production-01` 包含 UI 提交 `30df59d54e519a0d114abae64685681eee85db0e` 的祖先历史；其后继续整合 BLE 固件与 Bridge 工作。当前 Bridge HEAD `0f53050...` 是 Bridge 生产代码提交，不是 BLE-FIX-01 固件构建提交。

中间分支：
- M8.6-03 固件曾基于 C1 增加 Usage 今日 Token 本机兜底，但缺少完整 NEWS 页面实现。
- Usage 实现后来合入 M8.6-04；M8.6-03 不作为当前产品固件主线。
- M8.6-04 以 M8.3-02 的完整 NEWS 为基础，合入 M8.6-03 的 Usage 本机兜底。

### 3.2 当前 H716 正式运行固件：BLE-FIX-01

| 项目 | 值 |
|---|---|
| 固件标识 | `BLE-FIX-01` |
| 应用文件 | `H716-BLE-FIX-01-app.bin` |
| 应用大小 | 3,377,968 B |
| SHA-256 | `2fa28e73c256d0c1a2f69ac7405d79b150b1e1840f40449cdb91214f519697a6` |
| 写入地址 | app0 `0x10000` |
| 设备 | LILYGO T5-4.7-S3 H716 |
| 实机串口 | COM4 |
| BLE MAC | `a4:cb:8f:ef:cf:dc` |
| 写入验证 | esptool `--verify` PASS，设备正常启动 |
| 完整 app0 读回 | 未执行完整槽读回与 BIN 逐字节比较；不得把候选 BIN SHA 写成完整 Flash 读回 SHA |

BLE-FIX-01 修复 H716 Calendar Request 特征值尾部 NUL：NimBLE `setValue(const T&)` 对 `char[]` 使用 `sizeof(T)`，会把终止 NUL 和未初始化尾部写入特征值。固件改用显式长度的 `setValue(uint8_t*, size_t)`；Bridge 只剥离末尾连续 NUL，正文内 NUL、非法 UTF-8/JSON 和非对象根值仍拒绝。

实机验收（2026-12-08）：
- BLE 加密配对正常：`bonded=1`、`encrypted=1`、MTU 517。
- 空请求实际读取 2 字节 `{}`；非空 Calendar Request 实际读取 38 字节，末尾为 `}`，无 NUL。
- 断线重连后空请求和非空请求均能正确读取。
- Calendar Range 空范围与 4 条日程均成功下发并 ACK；断线后补发正常。
- 用户目视确认 Calendar 实屏显示正常。
- 正式 Bridge 首轮强制补发 7 条；H716 复位后自动重连识别 `generation=2` 并补发 9 条，全部 ACK。
- Codex、Music、Weather、News、Calendar、GitHub 真实数据到达并刷新；用户目视确认相关页面正常。

BLE-FIX-01 候选构建报告：`docs/verification/BLE-FIX-01.md`。该报告原始版本记录的是“候选、尚未刷写”的阶段状态；本节记录其后的 2026-12-08 实机刷写和验收结果，二者时间点不同，不应混为一谈。

### 3.3 历史固件与候选身份

**FOCUS-01B** 是 BLE-FIX-01 之前的正式验收版本，保留其历史发布身份：

| 项目 | 值 |
|---|---|
| 应用文件 | `H716-FOCUS-01B-app.bin` |
| 应用大小 | 3,106,096 B |
| SHA-256 | `edc002cee79b68f6bcbcc383254114afbebfd5716c49a1aca1e2349082ee96ab` |
| app0 地址 | `0x10000` |
| Git 发布提交 | `d4c94564e72d8baf52312c5b95fd86ef92d10d07` |
| 父提交 | `71373cf74399a42edd650bd290febcef2068075a` |

FOCUS-01B 详细证据：
- `outputs/FOCUS-01B/FOCUS-01B-Verification.md`
- `outputs/FOCUS-01B/FOCUS-01B-NVS-Recovery.md`
- `outputs/FOCUS-01B-Acceptance/FOCUS-01B-H716-ACCEPTANCE.md`

**NIVEA-02** 是 FOCUS-01B 之后的历史候选阶段，不再是当前待刷写候选：
- 候选应用 SHA-256：`07a974a850e96574408f84a59971d5cff5b902d460e877979ff3c379aa6fa925`。
- 软件回归与独立解包 clean build：PASS。
- 其 13 页信息架构和静态立绘方向被后续 UI 及 BLE 固件迭代继承。
- NIVEA-02 原候选的四图轮换专项实屏验收记录仍按其原报告状态管理；不得用 BLE-FIX-01 的 BLE 验收替代四图轮换专项验收。
- 原候选 SHA 仅标识该候选文件，不代表当前 H716 Flash 内容。

### 3.4 当前集成分支与提交身份

- GitHub 仓库：`yapengfan/Nivea-Ink`。
- 当前 BLE 生产分支：`ble-production-01`。
- 2026-12-08 核验 HEAD：`0f53050ff3d81d74bf407be001ebad5bf4f4ec6b`。
- 该分支当前仓库默认分支仍为 `cal-event-01`；**生产 BLE 工作必须明确使用 `ble-production-01`，不能因默认分支名称而误切分支。**
- `30df59d54e519a0d114abae64685681eee85db0e`：`feat(ui): add typography and beauty pass for core pages`，UI 字体与五页美化提交；当前 BLE 生产分支包含该提交祖先历史。
- `99a3e8f6b41a014200c21c529971d5d7810c28ac`：BRIDGE-USAGE-02 部署提交，当前 BLE 生产分支继承该提交。
- `0f53050...` 是 Windows BLE Bridge 自动启动、管理脚本和日志提交；不能当作 H716 固件 release commit。

---

## 4. Bridge、BLE 数据协议与部署边界

### 4.1 系统职责与数据路径

Windows Bridge 是本地数据采集与互联网连接主体，负责读取 Windows/Codex 数据源、适配、缓存、鉴权、构建现有 V1.0 快照，并通过 BLE GATT 发送到 H716。H716 主要负责接收、校验、缓存、导航与电子纸显示。

生产数据来源包括：
- Codex 账户 Quota / Usage。
- 本地 Codex Feed。
- Windows 媒体会话 Music（GSMTC）。
- Windows 定位与 Open-Meteo Weather。
- GitHub 官方 REST API。
- RSS / RDF / Atom NEWS。
- 本地 ICS Calendar Today / Range。

H716 不需要连接手机热点才能从 Windows Bridge 收到数据。电脑负责互联网/本机数据采集，H716 通过 BLE 与电脑同步；电脑可用任意正常互联网连接。当前 BLE 生产模式下，H716 不依赖 Wi-Fi HTTP 作为同步通道。

### 4.2 公共协议与传输模式

- 公共数据协议继续为 JSON Schema V1.0；本轮 BLE 迁移没有重新设计业务数据结构。
- `transportMode=ble` 是当前生产模式。
- BLE 模式由 `ble_publisher` 读取既有 Store 快照，不复制或改写业务 payload。
- BLE 模式的本机 HTTP 诊断服务仅绑定 `127.0.0.1:8765`，供 Simulator、localhost Snapshot 和诊断使用；不允许 `--lan` 或非 loopback bind，避免同一批数据同时通过 LAN HTTP 和 BLE 发布。
- `transportMode=http` 保留为旧 Wi-Fi/HTTP 固件的回退模式；BLE 与 HTTP 两种 Publisher 不同时运行。
- 正式切换时先正常停止旧 Wi-Fi Bridge，再启动 BLE Bridge。
- 旧 Wi-Fi Bridge 计划任务当前 Disabled，旧 CAL-EVENT-01 release 保留，不删除。

### 4.3 BLE 安全与 GATT 传输

**H716：**
- NimBLE GATT Server。
- LE Secure Connections、Bonding、NoInputNoOutput（Just Works）。H716 无可用的配对输入界面，因此不启用 MITM；链路仍使用 LE SC 加密。
- Bond 由 NimBLE 保存在 NVS，重连可恢复加密。
- 应用数据写入特征要求 `WRITE_ENC`；ACK 与 Calendar Request 读取要求 `READ_ENC`。
- 连接后对未加密链路发起安全请求；认证完成但链路仍未加密时，设备端断开连接。

**Windows Bridge：**
- 使用 Bleak 系统配对后建立 GATT 会话。
- 当前 H716 正常状态为 `pairing=paired`、`encrypted=1`、`bonded=1`、MTU 517。
- 配对失败时 Bridge 可记录 `unpaired` 并提供 Bond 恢复指引；当前 H716 固件要求加密链路，未加密写入会被拒绝。
- `NIVEA_BLE_PAIR=0` 仅为旧原型兼容开关，不用于当前 H716 正式运行。

**传输可靠性：**
- JSON 数据按 BLE MTU 分包与重组。
- 每个 payload 使用 CRC32、ACK 和超时控制；失败不标记为已发送，下一轮重试。
- 正常情况下按类型和 JSON 摘要去重，只发送发生变化的 payload。
- 断线自动重连；重连后强制补发当前全部最新快照。
- `ConnectionStatus` 提供单调递增连接代次 `generation`。若设备重启后自动重连恰好发生在两次 15 秒发布轮询之间，Publisher 仍能检测 generation 变化并触发全量补发，避免不变 payload 留在设备端缺失。
- Calendar Range 通过设备请求特征读取 `first/day/offset`，由真实 `store.calendar_range` 投影；空范围也可发送 `state=empty`。

### 4.4 Windows Bridge 生产代码身份

- 仓库：`yapengfan/Nivea-Ink`。
- 生产分支：`ble-production-01`。
- 当前 HEAD：`0f53050ff3d81d74bf407be001ebad5bf4f4ec6b`。
- Bridge 对外程序版本历史仍为 `0.1.10`；当前实际代码修订以 Git 分支和 commit 为准，不只看版本字符串。

2026-12-08 生产分支关键提交：

| Commit | 内容 |
|---|---|
| `23b16b38ffb24e595cda53c6bbac01c55309a430` | 初始化 Windows PowerShell 5.1 `ProcessStartInfo.EnvironmentVariables`，避免首次访问为空导致正式启动器在配对密钥注入前退出 |
| `8e051307e0cd0d3f2dcab7fff233cb78944673ee` | 连接代次变化检测；修复自动重连发生在发布轮询之间时未补发最新快照的问题 |
| `bbbb5680e2b5208039f34fd189c537c9b0d0b7f8` | 显式传递 `--github-config`，修复子进程缺少 `LOCALAPPDATA` 时错误解析 GitHub 配置路径 |
| `0f53050ff3d81d74bf407be001ebad5bf4f4ec6b` | Windows 登录自动启动计划任务、管理脚本、异常恢复和独立 Bridge 日志 |

`github-restore-01` 的 `bbbb568` 通过 fast-forward 合并到 `ble-production-01`，没有 force push。临时 NTFS 硬链接已删除，canonical 配置保留。

### 4.5 GitHub 配置与真实数据发现

- canonical 配置：`%LOCALAPPDATA%\NiveaInk\Bridge\github.json`。
- Bridge 启动器显式把该配置路径传给子进程，不依赖子进程环境中的 `LOCALAPPDATA` 默认解析。
- GitHub 用户：`yapengfan`。
- 仓库列表保持自动发现（`repositories=[]`），轮询间隔 900 秒。
- 不需要 GitHub Token 即可发现当前三个公开仓库：`Nivea-Ink`、`Nivea-3D`、`ai-discussion-room`。
- 最终实机检查 `state=ready`，三个仓库由 BLE 发送并 ACK，H716 实屏显示正常。
- 配置文件 SHA-256 在部署记录中以 `e79485d8…726e1` 标识；不要把任何 token、DPAPI 密钥或账户秘密写入基线。

### 4.6 Windows 后台任务与自动恢复

任务名称：**NiveaInk BLE Bridge**，与旧 Wi-Fi Bridge 任务分离。

| 项目 | 配置 |
|---|---|
| Principal | 当前 Windows 用户，`InteractiveToken`，最低权限，不要求管理员 |
| 登录触发 | 当前用户登录后延迟 30 秒 |
| liveness 触发 | 每 5 分钟 |
| 执行程序 | 仓库 `.venv\Scripts\pythonw.exe -I -B background.py <settings.json>` |
| 运行模式 | `transportMode=ble`，不使用 `--demo` |
| 单实例 | Task Scheduler `IgnoreNew` + 启动器 mutex + TCP 8765 单端口 owner |
| 异常恢复 | 失败后 1 分钟重启，最多 10 次；另有 5 分钟 liveness |
| 电源 | 允许电池启动，不因切换到电池而停止，`StartWhenAvailable` |
| 日志 | `%LOCALAPPDATA%\NiveaInk\Bridge\logs\background.log` 与 `bridge.log`，均轮转 |
| 管理入口 | `Manage-NiveaBleBridge.ps1/.cmd`：Install / Uninstall / Status / Start / Stop / Restart |
| 最终验收状态 | Windows 重启后任务自动运行，单实例；BLE 自动重连并恢复数据同步 |
| 任务 XML | `outputs/BLE-FINAL-CLOSEOUT-01/NiveaInk-BLE-Bridge.task.xml` |
| 观测工作目录 | `C:\Users\menji\.gemini\antigravity\scratch\Nivea-Ink\bridge\Bridge`（本机部署路径，非跨机器固定路径） |

`background.py` 除记录 launcher 事件外，也把 Bridge 子进程 stdout/stderr 写入轮转 `bridge.log`，便于诊断 BLE 配对、MTU、发送、ACK 和采集器状态。

**Windows 重启验收：** `BLE-FINAL-CLOSEOUT-01.md` 初始版本写入时，真实重启/重新登录仍为 PENDING。随后 2026-12-08 的实际 Windows 重启验收已完成：登录后 Bridge 自动启动、BLE 自动重连、数据同步恢复，用户确认通过。V0.40 以这项后续实机验收更新当前状态；原报告保留其生成时的历史状态，不回写改造。

### 4.7 2026-12-08 测试数据来源事件

曾发现 H716 在未连接热点时仍刷新，但屏幕内容不是用户真实数据。后续定位确认：测试环境通过 `bridge.py --demo` 把测试 JSON 经正式 BLE 路径发送到了设备；这不是 BLE 将缓存误认为实时个人数据，也不是正式生产数据源。

处理结果：停止 Demo 发送，切回真实 Windows BLE Bridge；旧 Wi-Fi Bridge 停止，正式 Bridge 从真实 Store 采集并发送 live 数据。H716 随后显示真实 Codex、Music、Weather、News、Calendar、GitHub 数据。该事件已定位并处理。

生产约束：
- 正式任务必须使用 `transportMode=ble`，且不得带 `--demo`。
- Publisher 只能消费真实 Store 快照；测试注入和 Demo 数据必须与生产配置隔离。
- 诊断数据来源时检查 `source`、`updatedAt`、`status` 和 ACK，不可仅凭“屏幕刷新了”判断真实数据链路。
- 电脑负责网络采集，H716 不需要手机热点；这不代表测试数据或缓存自动等于真实实时数据。

### 4.8 关键本机诊断接口

BLE 模式下本机 HTTP 仅供 localhost 诊断，绑定 `127.0.0.1:8765`。以下旧接口继续服务于本地 Snapshot/Simulator 和数据诊断，不是 H716 的生产同步传输：

| 接口 | 用途 |
|---|---|
| `GET /api/v1/codex/usage` | 账户 Usage |
| `GET /api/v1/codex/usage-today` | 本机当日 Usage 兜底 |
| `GET /api/v1/news/rss` | NEWS |
| `GET /api/v1/calendar/range` | Calendar 日期范围、事件计数和选中日列表 |
| `GET /api/v1/github/repositories` | GitHub 仓库列表 |

模块状态继续区分 `unconfigured / error / empty / ready / cached / live / partial_failure`。Bridge 进程存活不代表每个上游源每一轮都为 live。

### 4.9 测试结果与回退边界

- `test_ble_transport`：16/16 PASS。
- `test_ble_publisher`：8/8 PASS（包含断线、连接代次变化全量补发和失败重试）。
- `test_ble_production`：5/5 PASS（BLE loopback、拒绝 LAN、HTTP 回退、非法模式）。
- Bridge 完整 Python 套件：147 项，145 PASS、1 SKIP、1 个既有外部接收器依赖错误（`NIVEA_LEGACY_RECEIVER_EXE` 未提供）；该错误不应被改写成全套 147 PASS。
- 真实数据源验证：七类主业务数据到达 BLE Publisher；后续实机验证确认配对、发送和 ACK。
- BLE 生产切换保留旧 Wi-Fi release 与回退配置；回退必须先停止并禁用 BLE 任务，再恢复旧配置并启动旧 Wi-Fi 任务。不得让两个 Publisher 并行。

DPAPI 配对密钥、Bearer token、账户令牌和其他秘密不得写入基线、日志摘录、Git 或发布 ZIP。不得因发布目录变化而删除、移动或重建原配对运行时。

---

## 5. 页面信息架构

### 5.1 当前 BLE-FIX-01 / Nivea Ink 1.0 页面结构

当前 H716 使用 13 页结构：

| 一级区域 | 页面 | 数量 |
|---|---|---:|
| WORK | OVERVIEW、CODEX FEED、MUSIC、GITHUB | 4 |
| LIFE | TODAY、CALENDAR、FOCUS、NEWS | 4 |
| SYSTEM | Device、Connections、Hardware、Display、Maintenance | 5 |
| **合计** |  | **13** |

NIVEA 独立 LIFE 页面已移除；角色静态立绘资源整合在 WORK / OVERVIEW。COLLECTION 当前没有正式路由，继续 `DEFERRED`。

### 5.2 历史 FOCUS-01B 页面结构

FOCUS-01B 曾沿用 CAL-EVENT-01 之后的 14 页结构：

| 一级区域 | 页面 | 数量 |
|---|---|---:|
| WORK | OVERVIEW、CODEX FEED、MUSIC、GITHUB | 4 |
| LIFE | TODAY、CALENDAR、NIVEA、FOCUS、NEWS | 5 |
| SYSTEM | Device、Connections、Hardware、Display、Maintenance | 5 |
| **合计** |  | **14** |

该表保留历史，不代表当前 BLE-FIX-01 仍有独立 NIVEA 路由。

### 5.3 UI 美化范围

2026-12-07 的 UI-BEAUTY-05 对以下五页完成视觉调整：

1. **Overview / 工作概览：** 三栏网格；Quota 数字使用 70px Open Sans；进度百分比使用 60px 栅格化数字；调整 Usage/Quota 层级与底部信息区。
2. **Music / 音乐：** 静态灰阶黑胶唱片视觉；曲目信息、播放状态和来源分层；曲名最多两行。
3. **Today / 天气：** 70px 时间/温度；124px 几何天气图标；五列天气预报及日程摘要。
4. **Calendar / 万年历：** 周一开头、七列六行网格；76px 月份数字、91px 选中日期；实心/空心圆和灰阶日期状态；右侧日程详情。
5. **Focus / 专注：** 166px 原生 Open Sans 分钟数字、进度环、今日统计、下划线预设和黑底白字按钮；空日程不再显示独立的 `00`，改为“当日暂无日程”。

其余八个信息密集页面保持原布局和信息结构，不在 UI-BEAUTY-05 中继续调整；非目标页面回归按专项报告记录保持字节一致。字体层级与 UI 字体接入属于全局文字系统变更，不等于这八页也进行了版式重做。

UI-BEAUTY-05 实机状态：用户确认正式固件已恢复并刷入 H716 COM4；构建输出目录 `outputs/restore-ui-beauty-05`，向 app0 `0x10000` 写入 3,532,912 B，esptool 写入哈希校验通过。Focus 实屏确认 166px 数字清晰、进度环随一分钟消耗变化、累计专注时间更新为 1 MIN；Focus 与 Calendar 改动正常。该构建大小属于 UI-BEAUTY-05 阶段，不是当前 BLE-FIX-01 BIN 大小。

---

## 6. NIVEA 静态立绘方向与历史候选（NIVEA-02）

### 6.1 产品决策

NIVEA-02 使用四张经批准的静态立绘：

1. 日常待机。
2. 温柔招呼。
3. 展翼。
4. 回首摆尾。

设备行为：

- 开机固定显示日常待机。
- 重新进入 OVERVIEW 时轮换。
- OVERVIEW 中正常可见数据发生变化并引起既有页面刷新时轮换。
- 轮换索引仅保存在 RAM。
- 轮换必须完全附随正常页面刷新，不额外制造一次物理刷新。
- 不增加独立定时调度，不因空闲时间主动刷新。
- 不增加动画播放、逐帧播放器或配置存储。
- 使用现有灰阶映射与整页刷新机制。

资源规格：
- 单张图像 288 × 384。
- 4-bit G4。
- 沿用既有灰阶映射。
- 四张原始母版一并归档。

### 6.2 NIVEA-02 历史候选状态

NIVEA-02 不再是当前待刷写候选；后续 UI-TYPOGRAPHY-01、UI-BEAUTY-05 和 BLE-FIX-01 已继续推进当前固件。NIVEA-02 的静态立绘产品方向与资源规格仍然有效，保留其历史候选 SHA 和验收报告。

| 验收项 | 历史状态 |
|---|---|
| 四张批准立绘与候选资源 | 已进入候选并被后续 UI 资源继承 |
| 软件回归 | PASS |
| 独立解包 clean build | PASS |
| 候选应用 SHA-256 | `07a974a850e96574408f84a59971d5cff5b902d460e877979ff3c379aa6fa925` |
| NIVEA-02 原候选刷写/实屏状态 | 以当时专项报告为准；不代表当前 BLE-FIX-01 状态 |
| 四图轮换专项长期/独立实屏验收 | 如需单独证明，仍应引用对应实机记录，不以 BLE 链路验收代替 |

当前 UI 资源树包含四张静态 NIVEA 立绘及 288 × 384、4-bit G4 资源。Overview 使用静态角色资源；不得把网页模拟器动画能力当作 H716 固件动画能力。

### 6.3 01C 局部灰阶刷新实验：判定 C

01C 比较两种实测方法：
- 固定人物窗清白后灰阶重绘。
- 变化矩形清白后灰阶重绘。

两种模式均出现明显闪烁。两种模式各执行一轮后按阈值停止，保留原有完整实验数据及回退材料。

**判定 C 仅适用于本次实测的区域清白加灰阶重绘路径。** 不得扩大解释为所有局部刷新技术、所有波形或所有未来硬件方案都不可行。

当前产品决策：
- 采用静态立绘轮换。
- 主动局部灰阶动画暂缓。
- 不把网页模拟器动画能力当作 H716 固件能力。
- 若未来重新评估动画，必须有新的驱动/波形依据和独立 H716 验收，不得仅靠缩小更新矩形宣称低闪烁。

证据入口：
- `outputs/NIVEA-GREETING-01C/hardware-run-01/NIVEA-GREETING-01C-H716-RESULT.md`
- `outputs/NIVEA-02/archives/NIVEA-GREETING-01C-C-archive.zip`

### 6.4 二维美术资源规则

当前角色美术参考来自桌面「水墨屏开发」文件夹：

| 参考文件 | 尺寸 | 用途 |
|---|---:|---|
| `ChatGPT_图像_2026年11月28日_12_59_50-3.webp` | 1086×1448 | 首要全身主参考，确定比例、线稿、服装、角翼尾剪影和整体灰阶 |
| `ChatGPT_图像_2026年11月28日_12_59_48-1.webp` | 1086×1448 | 全身构图及外轮廓辅助参考 |
| `ChatGPT_图像_2026年11月28日_12_59_49-2.webp` | 1086×1448 | 全身细节与较柔和线条辅助参考 |
| `微信图片_20261201175751_2553_69.jpg` | 1254×1254 | 面容、发型、龙角、上身服装及 GPT 发饰参考 |

美术交接原则：
- 桌面参考图集合是角色美术依据；3.webp 为首要全身主参考。
- 用户与 GPT 共同制作二维原稿；Codex 负责批准资源的工程接入。
- 固定画布、人物比例、地面锚点、背景、线宽和明暗层次。
- 原始母版、批准稿和派生设备资源分开保存。
- Codex 统一完成缩放、量化、打包、尺寸/stride/格式校验、SHA-256 和页面预览。
- 若未来制作逐帧原稿，必须逐帧检查面容、发型、服装、龙角、龙翼、龙尾和 GPT 发饰的一致性。

《NIVEA-2D-Art-Plan.md》早期还提出以抬手招呼为首个逐帧动作，并先制作抬手过渡与招呼峰值候选帧；该逐帧方案不是 NIVEA-02 当前交付范围。文件中“优先研究人物区域低闪烁刷新”的工程优先级已被后续 01C 实机结果更新：当前不继续把局部灰阶动画列为正在推进的工程目标。二维原稿制作方法和美术参考规则仍保留。

---

## 7. LIFE / Calendar 与 CAL-EVENT-01

### 7.1 已完成能力

- 公历闰年、日期合法性、日序、星期、跨年月计算。
- 42 格月历网格。
- 固件 Calendar 页面按周一开头绘制。
- 月份浏览、日期选择、相邻月格跳转、回到今天。
- 跨页面保留选中日期。
- RTC 日期有效性检查；RTC 无效时提示时钟不可用，不误标今天。
- Bridge 从本地 ICS 读取事件，支持既有 C1 解析边界内的带时区、浮动时间、全天和跨日区间。
- 按 `Asia/Shanghai` 划定日程日期并排序。
- 独立 Bearer `GET /api/v1/calendar/range`。
- 接口返回 42 格事件计数、选中日事件总数和当前列表页。
- 全天 `DTEND` 与定时午夜结束按排他边界处理。
- 月历有事件的日期显示标记；选中日期后显示日程列表。
- 列表显示起止、全天/跨日信息、当前范围与总数，并支持翻页。
- 状态区分 `unconfigured / error / empty / ready / cached`。
- 设备运行期在 PSRAM 保留最近四份范围和列表页，最长 24 小时。
- 离线时可查看已访问范围；未访问日期提示数据不可用。
- 设备重启后需要重新获取范围数据。
- TODAY 继续使用原 `calendar.today` / `calendarNext` 路径，不被日期范围接口替换。

### 7.2 验收与边界

CAL-EVENT-01 软件专项 PASS，H716 实机功能验收 PASS。用户确认：
- 月份切换与月格标记。
- 日期选择与选中日事件列表。
- 列表翻页。
- 全天与跨日事件。
- 运行期间离线缓存显示。
- 网络恢复后的重新同步。
- 返回 TODAY 后数据一致性。

边界：
- 取消事件和复杂重复规则沿用 C1 解析器既有支持边界，不得描述为完整支持。
- 离线范围缓存保存在 PSRAM，最长 24 小时；不等于重启后持久缓存。
- 本次实机功能 PASS 不等于长期运行、峰值内存或持续稳定性 PASS。
- CAL-EVENT-01 候选部署身份曾存在缺口；当前设备运行 FOCUS-01B，不得把 CAL-EVENT-01 候选 BIN 哈希误记为当前实机镜像指纹。

验收补充记录：
- `CAL-EVENT-01-H716-Acceptance-Addendum.md`
- `outputs/CAL-EVENT-01/` 下对应软件验收与发布材料。

---

## 8. LIFE / FOCUS-01B

### 8.1 功能规格

- 预设专注时长：25、45、60、90 分钟；默认 45 分钟。
- 支持开始、暂停、继续、提前结束。
- 每第四个自然完成的专注轮进入 15 分钟长休；其余完成轮进入 5 分钟短休。
- 休息阶段支持开始、暂停、继续和跳过。
- 阶段结束后等待用户手动确认。
- 下一阶段必须由用户手动启动。
- 提前结束的已用时间计入当日有效专注时间，但不增加完成轮数。
- 专注轮次周期跨日期连续。
- 今日累计专注时间与完成轮数按 PCF8563 本地午夜切换。

### 8.2 计时与持久化策略

- 会话状态由应用持有，页面切换期间继续计时。
- 运行期使用单调时钟计算剩余时间，不依赖 RTC 逐秒计时。
- 显示整分钟；状态转换或阶段到时立即请求现有刷新路径。
- 普通秒级变化不触发每秒刷屏。
- 使用独立 NVS 命名空间 `nivea-focus`，键 `state1`。
- 单条版本化 CRC32 记录，V1 数据 40 B，保存阶段、状态、预设、剩余量、轮次周期、当日统计和时间检查点。
- 仅在有意义的状态转换时写入，不逐秒写 Flash。
- 启动时只读加载记录。
- RTC 有效且未早于检查点时，按墙上时间差恢复运行中会话，并限制到本阶段结束。
- RTC 无效、保存时 RTC 无效或当前 RTC 早于检查点时，进入「计时中断」手动恢复状态。
- 记录长度、版本、CRC 或内容非法时回到待开始并报告存储错误。
- 保存失败时保留操作前状态，避免把未成功持久化的操作显示为成功。
- NVS 数据与 Bridge 凭据、天气、Calendar、同步缓存相互独立。

### 8.3 验收状态

- 状态机、存储适配器、时间边界、异常路径及渲染专项软件测试 PASS。
- H716 clean build PASS。
- 刷写、逐字节读回、复位启动及用户实屏验收 PASS。
- 当前 H716 已恢复并运行 FOCUS-01B。
- 实体 Flash 断电故障注入、长期运行和资源峰值仍以专项证据为准，不由一般实屏验收自动推定。

---

## 9. WORK 与数据服务

### 9.1 OVERVIEW / Quota / Usage

- Quota 展示当前额度窗口和真实重置时刻。
- Quota 读取账户速率限制数据。
- 账户 Usage 读取账户统计，统计口径为 UTC。
- 当日账户 `today` 为正数或显式 `0` 时，账户值优先。
- 只有账户 `today: null` 时，才允许有效且未满 30 分钟的本机观测作为今日字段兜底。
- 本机观测无效、过期、未获取或时间在 RTC 未来时显示 `—`。
- 本机观测只用于今日字段，不进入昨日、近七日、柱状图或账户累计。
- 独立 Bearer 接口 `GET /api/v1/codex/usage-today`；有效观测返回独立投影，无有效观测时可返回 204。
- PCF8563 RTC 使用配对偏移换算 UTC；北京时间 08:00 对应 UTC 统计日切换。
- 账户当天缺桶时不能凭空推算为零。
- 2026-12-07 的 BRIDGE-USAGE-02 部署提交为 `99a3e8f6b41a014200c21c529971d5d7810c28ac`，配置 `assumeMissingZero=true`；当时 `/api/v1/codex/usage` 与 `/api/v1/codex/usage-today` 均返回 HTTP 200 / `live`。
- 该次观测快照：昨日账户值 0；今日账户值 `null`；今日本机观测 11,408,761；近七日账户值 496,948,245。该组数值是 2026-12-07 当次观察，不是当前固定预期值，也不能把本机观测当作账户统计。

### 9.2 CODEX FEED

- 来源为本地 Codex 会话活动，与公共 NEWS 分离。
- 展示任务事件、状态、列表和详情。
- 本地任务数据不等同于 GitHub 提交或公共 RSS 新闻。

### 9.3 MUSIC

- Windows 媒体会话读取歌曲、艺术家、播放状态和来源，经 `music.current` 发布。
- 分别处理无活动、未接入、缓存和新鲜数据状态。
- Windows Music 有实机联动及多语言抽测证据。
- 最终 BLE 实机检查中 Music 数据源为 live；若 Windows GSMTC 当前 `state=stopped`，表示没有活动播放曲目，不代表 Music 通道故障。
- 手机直连音乐仍未形成同等级验收，按可选扩展处理。

### 9.4 Weather

- Windows 定位与地点名匹配，使用 Open-Meteo 获取天气。
- 地点与天气内容随同一数据包更新。
- 支持当前天气和五日预报，五日预报按地点当地日期。
- 中文地点解析及 H716 实屏有历史验收。
- 旧客户端未声明 `X-Nivea-Weather: forecast-v1` 时，Bridge 移除可选预报字段。

### 9.5 GitHub

- 使用 GitHub 官方 REST API。
- 接口：`GET /api/v1/github/repositories`。
- 支持仓库列表、详情、条件请求、限流状态和瞬时超时的一次短退避重试。
- 列表与提交、Release 子请求分开处理；最近有效缓存保留。
- 公开仓库在线及持久化缓存有历史实屏证据；私有账号与私有仓库现场覆盖未知。
- 2026-12-08 修复子进程 GitHub 配置路径解析后，Snapshot `ready`，自动发现 `Nivea-Ink`、`Nivea-3D`、`ai-discussion-room` 三个公开仓库，并通过 BLE 发送及 ACK；H716 实屏显示三个仓库。
- GitHub 配置必须由启动器显式传入 canonical `%LOCALAPPDATA%\NiveaInk\Bridge\github.json`，不能依赖子进程 `LOCALAPPDATA` 环境变量。

### 9.6 NEWS

- Bridge 支持 RSS、RDF、Atom。
- 已确认默认六源：BBC World、BBC 中文、BBC Technology、Guardian World、AP（经 Flipboard 分发）、Nature。
- 历史默认刷新间隔 45 分钟，最多 20 条。
- 分别记录尝试时间、成功验证时间和内容变化时间；304 保留内容时间；挑战页和部分失败保留有效缓存。
- 设备通过独立 Bearer `GET /api/v1/news/rss` 获取新闻，响应上限 32 KiB，每页四条。
- SPIFFS 双副本缓存最多 65,560 B，写入节流五分钟；NVS 回退路径下 NEWS 仅保留运行期 RAM 缓存。
- 新闻列表、来源、摘要、更新时间和分页有实屏通过证据；单源挑战或部分失败时应明确降级，不得写成全部来源实时成功。
- 2026-12-08 最终 BLE 验收时，六个 NEWS 来源均报告 live，NEWS payload 发送并收到 H716 ACK；该结论对应当次验收快照，不保证每一轮上游永远全部 live。
- `BLE-PRODUCTION-01` 较早只读真实数据验证曾记录一个 RSS 源 `partial_failure`，仍保留真实缓存/部分结果并正确标记状态。两条记录对应不同时间点，不能互相覆盖。
- NEWS 英文标题和摘要中文翻译继续 `DEFERRED`。

### 9.7 采集、BLE 发布与同步

- Windows Bridge 的 Collector 负责采集并更新 Store；BLE Publisher 只读 Store，不重复启动采集器。
- Publisher 以约 15 秒节奏检查快照变化；News 上游采集仍按原有刷新节奏执行。
- 常态只发送变化 payload；断线重连或 connection generation 改变时，强制补发当前所有最新快照。
- 每条发送都等待 BLE ACK；失败不标记为已发送，后续重试。
- 断线时设备保留既有数据/缓存；重连后补发最新快照。用户已确认设备复位、BLE 重连和数据恢复实机通过。
- Bridge 进程 Running 不代表每个上游模块每一轮都处于 `live`；必须读取各自 `status`、`updatedAt` 和错误状态。

---

## 10. 字体、字库与多语言

### 10.1 已完成的 NEWS 字形增补

M8.7-01 使用现有 Source Han Sans CN 补齐 11 个目标繁体字：

`來 勳 會 歷 稱 經 總 聽 處 證 變`

- 软件目标覆盖由 99/110 提升到 110/110。
- 原有 7,191 个字形的位图与度量保持一致。
- 指定 UTF-8 字节与 Unicode 码点链路测试通过。
- 繁体混排、截断边界、NEWS 缓存与翻页及 Usage 定向回归通过。

**110/110 是指定目标字的软件覆盖结果，不代表所有繁体字均有字形。** 11 个目标字逐字实屏验收在历史基线中仍为 PENDING，因为当时实际新闻没有出现目标字符样本。

### 10.2 当前 Open Sans UI 字体与混排策略

Open Sans 已从“仅上传字体文件”推进为实际固件资源：

- 源文件：`firmware/nivea/assets/font-source/Open-Sans-2.ttf`，114,520 B。
- 字体身份：Open Sans Regular 1.10；883 个 Unicode 映射、939 个 glyph。
- 源字体 SHA-256：`7b8694e0a2e18b559a06001ab79e41f2deae410eb96a5e7027213820aa6a5559`。
- 许可证：Apache License 2.0；源文件、版权说明与许可证随项目保存。该字体文件自身标注 Apache 2.0，不应误写为新版 Open Sans 的 OFL 1.1。
- 通用 24px EM atlas：104,775 B；metrics：13,696 B；合计新增资源 118,471 B。派生 atlas 为 4-bit alpha 灰阶资源，按固件字形格式打包。
- 生成脚本：`firmware/nivea/tools/prepare_open_sans.py`；参考环境 Python 3.12、Pillow 11.3.0、fonttools 4.59.2、FreeType 2.13.3。
- 特大数字另有专用 rasterized atlas：Overview 29/37/60/70px，Today 56/70px，Calendar 76/91px，Focus 166px；对应资源和 coverage manifest 位于 `firmware/nivea/assets/`。

字体职责：
- **Open Sans：** 产品标识、WORK/LIFE/SYSTEM 区域导航、页面/模块标题、状态标签、重点数字，以及 Music、NEWS、Codex、GitHub、Calendar 等标题型 UI 文本。
- **ProductFont：** 正文、歌手名、NEWS 摘要、仓库描述、长文本等内容文本；中日韩正文继续使用现有区域字库/产品字库。
- **缺字回退：** Open Sans 无对应 glyph 时回退到既有 ProductFont；日文继续使用日文区域 lookup。不要因为标题使用 Open Sans 就把中日韩正文整体替换为 Open Sans。

UI-TYPOGRAPHY-01：
- H716 clean build、13 页主机渲染、字体回归通过。
- 法语字符、等宽数字、混排、标题截断及日文字形回退通过。
- 字体资源新增 118,471 B；该阶段候选 BIN 3,390,048 B，app0 剩余 3,163,552 B，静态 RAM 65,028 B。这些数字属于 UI-TYPOGRAPHY-01 候选构建，不代表 BLE-FIX-01 当前镜像。
- 用户确认字体问题已解决，并实际刷写/验收后继续进入 UI-BEAUTY-05。

后续缺字检查仍需关注未覆盖繁体字样本和实际新闻内容。不得把浏览器字体渲染能力当作 H716 字库能力。

## 11. SYSTEM 页面

SYSTEM 保留五页：

- **Device：** RTC、Heap、PSRAM、缓存后端、挂载诊断。
- **Connections：** 当前连接重点为 Windows Bridge BLE 配对/连接状态；Wi-Fi 与手机来源字段保留其历史/兼容语义，不代表当前 H716 生产同步仍走 Wi-Fi。
- **Hardware：** 板型能力、触控、RTC、I²C 状态。
- **Display：** 分辨率、灰阶、帧缓冲、刷新策略和灰阶条。
- **Maintenance：** 事件日志、刷新及故障计数、日志详情。

历史验收边界：
- Device 的设备信息、内存和 SPIFFS 读数有实屏证据。
- Connections 的 BLE 配对与连接状态已有实机证据；页面每个诊断字段的逐项实屏验收仍未全部闭环。
- Hardware 器件有实测，整页逐字段验收不完整。
- Display 物理刷新已验，16 级灰阶条独立判读记录待补。
- Maintenance 历史导航有证据，详情及计数逐项实屏待补。

### 11.1 版本标签技术债务

V0.35 记录 Device 和 Maintenance 页面仍硬编码 `M7 W2/W3`，与后续 M8.x 版本不一致。后续应核对当前固件是否仍存在该标签；如仍存在，统一由单一构建定义提供版本号，避免多处手工维护。

---

## 12. Simulator 与固件边界

历史网页模拟器：
- `Nivea-Ink-Simulator-V0.14.html`：十二页视觉与交互参考。
- 历史 `V0.15-M6.1`：曾加入 GitHub、NEWS 入口。

模拟器和固件是独立实现：
- 模拟器中的 Canvas 动作、精灵图播放、暂停、调速、逐帧预览和演示控件，不代表 H716 固件已实现相同能力。
- 模拟器的浏览器状态和演示数据不能验证真实 RTC、五日预报、ICS、Usage 本机标签、RSS 缓存或物理刷新。
- 当前正式运行 FOCUS-01B 与 NIVEA-02 候选的页面结构不同；模拟器应单独记录版本，并与实际固件逐页映射。
- 后续如同步模拟器，必须标明“固件已实现 / 模拟器独有 / 两端待同步”，不得自动把模拟器能力计入固件完成度。
- 当前 BLE Bridge 仍保留本机 `127.0.0.1:8765` HTTP Snapshot/诊断接口；该接口仅供 Simulator 和本机排障，不是 H716 的生产同步路径。

---

## 13. 外壳与机械设计工作流

HW-01 外壳设计前期调查已启动，目标设备为 LILYGO T5-4.7-S3 H716。

已确定的外观方向：
- 轻薄、便携。
- 简洁、克制，具有科技感和高级感。
- 避免粗糙的开发板外壳风格。
- 暖白、米白或浅灰白优先。
- 尽量隐藏螺丝和结构件。

结构方向：
- 优先研究前框、中框、后盖结构，但可根据实际机械结构调整。
- 后盖必须便于拆卸，便于更换电池和维护内部元件。
- 不依赖容易损坏的塑料卡扣。
- 当前不安装 40-pin GPIO 排针，不为其预留大块空间。
- 保留未来扩展接口可访问性。
- 保留 USB-C、TF 卡槽、必要按键及维护接口。

厚度目标：
- 优先研究 14–16 mm 整机厚度。
- 如真实元件、电池和装配空间不允许，应说明原因，不得强行压缩。

必须进一步确认并区分：
- PCB 实际长宽及厚度。
- 屏幕玻璃与 PCB 的相对位置。
- 安装孔位置、孔径和间距。
- USB-C、TF 卡槽、按键位置。
- 板载元件最高点。
- 触控排线走向和弯折空间。
- 电池接口位置及电池仓可用空间。

官方标称尺寸、CAD 测量尺寸和实物测量尺寸分别记录，不得互相替代。外壳当前属于前期调查与设计准备，不代表最终 CAD 或外壳已经完成。

---

## 14. 已知问题与遗留事项

### 14.1 当前优先事项

1. **BLE 长期稳定性：** 核心链路、断线重连、generation 补发和 Windows 重启自动启动已通过当前专项验收；仍需在正常使用中观察较长周期的连接保持、异常恢复、缓存一致性、日志轮转和资源占用，不能由单次重启测试推断长期无故障。
2. **SYSTEM 收尾：** 核对 Device/Maintenance 的版本标签；按需补齐 Display 灰阶条及 Connections、Hardware、Maintenance 的逐字段实屏证据。
3. **功耗与电池：** 独立评估 BLE 常驻连接、Windows 端采集/发送、电子纸刷新与电池续航。
4. **外壳 HW-01：** 继续 PCB/玻璃/电池/排线的实物尺寸核对、CAD 和可维护结构设计。
5. **字形边界：** Open Sans 已集成；现有 CJK 字库继续使用。M8.7-01 的 11 个指定繁体字仍缺少逐字实屏样本，后续在真实内容出现时确认，不要为了验收制造无关刷新。
6. **模拟器对齐：** 将 Simulator 当前实现与 BLE-FIX-01 的 13 页结构、数据源和本机诊断路径保持映射。

### 14.2 已完成或已解决的事项

- NIVEA-02 不再是当前待刷写候选；其页面结构和静态立绘方向已由后续 UI/BLE 迭代继承。
- UI-TYPOGRAPHY-01 字体接入与 UI-BEAUTY-05 五页视觉调整已完成；不再列为当前待办。
- 2026-12-08 H716 Calendar Request 尾部 NUL 问题已由 BLE-FIX-01 修复并实机验证。
- 2026-12-08 Bridge 自动重连发生在发布轮询之间时的最新快照补发问题已修复。
- GitHub 子进程配置路径问题已修复；三个公开仓库恢复 ready。
- Demo 数据误发事件已定位为测试启动 `bridge.py --demo`，已停止 Demo 并切回真实 Windows BLE Bridge。
- Windows 重启后 BLE Bridge 自动启动、BLE 重连和数据恢复已通过后续实机验收。

### 14.3 继续暂缓

- COLLECTION：`DEFERRED`，当前没有正式路由。
- 手机直连 Calendar：`DEFERRED`。
- 手机音乐来源：尚未形成与 Windows Music 同等级验收，按可选扩展处理。
- NEWS 英文标题和摘要中文翻译：`DEFERRED`。
- NIVEA 主动局部灰阶动画：01C 判定 C 后暂缓；静态立绘为当前方向，不因空闲时间主动刷新。
- 不新增独立 LIFE / NIVEA 页面。

### 14.4 COM4 历史异常

曾出现 PySerial 3.5 在 `miniterm.reader()` 查询 `in_waiting` 时，底层 `ClearCommError()` 返回 Win32 `ERROR_BAD_COMMAND (22)`，PySerial 包装为 `PermissionError(13)`。

受控 Win32 探针曾在同一句柄执行多组 `ClearCommError` / `ReadFile` 并成功接收串口数据；未捕获 USB 接口移除或到达。esptool 复位后的对照也成功，但首组调用曾有明显延迟，无法确定延迟发生在哪个 API。

**根因仍 UNKNOWN。** 当前 BLE-FIX-01 刷写与串口验收已成功，但这不能自动解释旧异常的根因。若再次出现，先关闭占用 COM4 的串口监视器，再由单一进程进行只读探针，记录原生错误码和 USB PnP 事件。打开串口可能改变 DTR/RTS 并触发 ESP32-S3 复位；不得并行打开多个串口程序或猜测性修改驱动。

## 15. 下一阶段建议顺序

以下为建议，不代表已批准执行：

1. **BLE 长期运行观察。** 在正常使用中观察登录启动、连接代次、断线重连、ACK、快照恢复、日志轮转和异常退出恢复；不为形式上的全绿重复执行无关压力测试。
2. **HW-01 外壳与能源预算。** 以真实 PCB、玻璃、电池、排线和 USB/TF 位置为依据推进可拆维护结构；不为满足目标厚度牺牲维护性。
3. **功耗与电池。** 测量不同 BLE/刷新/同步负载下的耗电和续航，形成独立证据。
4. **SYSTEM 收尾。** 按需补齐逐字段实屏证据、版本标签和灰阶条判读。
5. **字形覆盖与真实内容抽查。** 保留 Open Sans / ProductFont / CJK 分工；在真实新闻或文本出现时确认尚缺的繁体字样本。
6. **Simulator 对齐。** 让 Simulator 的 13 页、数据状态与当前 BLE 生产架构保持可追踪，但不得把模拟器能力计入固件验收。

Nivea Ink 1.0 核心功能和 BLE 正式部署已完成当前阶段验收；后续工作以稳定性、机械、能源和必要的收尾为主，不默认重新启动大规模 UI 或协议重构。

## 16. 工程协作与交付规则

### 16.1 分工

- **用户：** 产品方向、优先级、审美判断、硬件操作、最终验收和高风险操作授权。
- **GPT：** 需求梳理、规格设计、架构讨论、方案审查、任务拆解、证据审查和跨阶段上下文整理。
- **Codex：** 本机源码审计、编码、测试、构建、打包、哈希、刷写预检和经授权的设备操作。
- **DSH：** 在明确指定分支、文件范围、验收条件和最新基线后，执行有边界的代码/文档操作；不得自行推测项目当前状态或重写长期基线。
- **Mote：** 持续性资料调查、外部信息整理、机械/硬件前期研究和阶段性交接。

不得把建议或计划写成已执行事实。工具执行结果、用户实机确认和设计讨论应分别标注来源。

### 16.2 Codex / DSH 标准工作流程

1. 读取最新完整基线、对应模块验收报告和实际工作副本；不得只读摘要或只按文件名推断状态。
2. 确认仓库、分支、Git HEAD、工作区状态和发布父版。当前 BLE 生产代码分支为 `ble-production-01`；仓库默认分支 `cal-event-01` 不等于 BLE 生产分支。
3. 明确本轮目标、非目标、禁止修改范围和验收条件。
4. 只修改必要文件，复用既有已通过实现。
5. 先做定向单测和主机回归，再做 clean build。
6. 对修改范围外的页面做必要回归，不重复无关测试。
7. 输出候选 BIN、完整源码 ZIP、SHA-256 清单、验收报告和独立日志。
8. 刷写前核对设备、活动槽、回退件、目标地址、大小和哈希。
9. 刷写需用户明确批准；刷写后按计划完成读回、哈希核对、启动和实屏验收。
10. 更新基线时写长期有效状态与决策，详细过程独立归档。基线由掌握完整项目上下文的项目协作者维护；执行代理只按明确任务更新 GitHub，不自行删改历史事实。

### 16.3 高风险操作

以下操作必须单独说明影响、备份、目标和回退方案，并等待用户明确批准：
- 正式固件刷写。
- Flash 擦除或写入。
- Bootloader、分区表、OTA 元数据修改。
- NVS 清理或重建。
- Bridge 正式版本切换。
- 覆盖共享配置、删除缓存或修改计划任务。
- 驱动、刷新波形和 USB 串口驱动变更。

### 16.4 证据与资源管理

- 历史证据在文件未变化且适用范围不变时继承。
- 原始日志、截图、构建报告、刷写记录、哈希清单独立保存。
- 不把大量无关检查步骤和重复测试结果堆入基线。
- 重大架构问题、跨模块故障或发布风险再提高模型和推理强度；常规维护优先采用足够完成任务的低成本配置。
- DPAPI、Bearer 和账户秘密只在本机安全使用。

---

## 17. 主要资料与证据入口

### 17.1 基线继承顺序

- `Nivea-Ink-Project-Baseline-v0.39.md`：本版直接前序基线，保留 V0.39 当时 FOCUS-01B / NIVEA-02 / Bridge UNKNOWN 的历史快照；不得把其旧状态当作当前状态。
- `Nivea-Ink-Project-Baseline-v0.38.md`：FOCUS-01B 当前设备身份与 NIVEA-02 候选状态的前序依据。
- `Nivea-Ink-Project-Baseline-v0.37.md`：FOCUS-01B 实机结项及发布身份。
- `Nivea-Ink-Project-Baseline-v0.36.md`：FOCUS 功能规格与持久化策略。
- `Nivea-Ink-Project-Baseline-v0.35.md`：CAL-EVENT-01、数据模块和完整系统架构的增量基线。
- `Nivea-Ink-Project-Baseline-v0.34.md` 及更早可信版本：历史架构、Bridge、NEWS 和硬件证据。
- V0.33 为用户主动弃用的错误中间版本，不作为继承来源。

### 17.2 当前 UI / 字体资料

- GitHub `docs/UI-BEAUTY-01-05.md`：UI-TYPOGRAPHY-01 与 UI-BEAUTY-01–05 的代码变更摘要；该文档原始版本写作时仍称实机验收待进行，后续 2026-12-07 用户已确认实际刷写和 Focus/Calendar 实屏正常，V0.40 记录后续状态。
- GitHub `firmware/nivea/assets/font-source/Open-Sans-2.ttf`、`Open-Sans-README.md`、`Open-Sans-APACHE-2.0.txt`：Open Sans 1.10 源文件、身份、生成说明和许可证。
- GitHub `firmware/nivea/tools/prepare_open_sans.py`：可重复生成脚本。
- GitHub `firmware/nivea/assets/open-sans-*.inc` 与 `open-sans-*-coverage.json`：固件实际使用的 Open Sans atlas、metrics 和覆盖清单。
- 注意：当前 `firmware/nivea/assets/README.md` 仍保留较早的“未提供 Open Sans / Open Sans 不在固件资源中”说明，与当前 `font-source/Open-Sans-2.ttf` 和 `open-sans-*.inc` 实际资产冲突；下一轮 GitHub 文档同步必须修正该 README。
- 本机 `outputs/UI-BEAUTY-05/Verification.md`：UI-BEAUTY-05 软件/构建验收报告。
- 本机 `outputs/restore-ui-beauty-05/`：2026-12-07 实机恢复构建输出；3,532,912 B 写入 app0 `0x10000`，esptool 写入哈希校验通过。

### 17.3 BLE / Bridge 验收资料

- `docs/verification/BLE-MIGRATION-01.md`：BLE 迁移阶段记录。
- `docs/verification/BLE-FINALIZATION-01.md`：LE Secure Connections、Bonding、加密特征、Bridge 配对和早期候选构建记录。
- `docs/verification/BLE-FIX-01.md`：Calendar Request NUL 根因、固件/Bridge 修复、测试和候选 BIN SHA。其原始文档是刷写前候选状态；后续实际刷写及 2026-12-08 实机验收以 V0.40 及后续验收补充为准。
- `docs/verification/BLE-PRODUCTION-01.md`：真实 Store 到 BLE Publisher 的生产链路代码与只读真实数据验证；文档中的“未正式部署”是该报告生成时的阶段状态。
- `docs/verification/BLE-FINAL-CLOSEOUT-01.md`：GitHub 修复、计划任务、单实例、异常恢复和数据发送收尾记录。该文档原始版本的 Windows 重启验收为 PENDING；随后 2026-12-08 实际 Windows 重启验收通过，V0.40 记录后续状态。
- GitHub 当前生产分支：`yapengfan/Nivea-Ink` / `ble-production-01` / HEAD `0f53050ff3d81d74bf407be001ebad5bf4f4ec6b`。
- 关键本机路径：`%LOCALAPPDATA%\NiveaInk\Bridge\settings.json`、`github.json`、`logs\background.log`、`logs\bridge.log`。配置秘密不得进入基线。
- 当前 `docs/README.md`、`docs/HANDOFF.md`、`docs/RELEASES.md` 仍保留 V0.39 / NIVEA-02 / 旧 Bridge 状态；下一轮 GitHub 文档同步应更新索引、交接和发布入口，不能让它们与 V0.40 冲突。旧专项报告的阶段性状态则通过 addendum 更新，不覆盖原始记录。

### 17.4 继承模块验收材料

- FOCUS：`outputs/FOCUS-01B/FOCUS-01B-Verification.md`、`FOCUS-01B-NVS-Recovery.md`、`outputs/FOCUS-01B-Acceptance/FOCUS-01B-H716-ACCEPTANCE.md`。
- Calendar：`CAL-EVENT-01-H716-Acceptance-Addendum.md` 及 `outputs/CAL-EVENT-01/` 下的验收材料。
- NIVEA-02：`outputs/NIVEA-02/NIVEA-02-Verification.md`、`outputs/NIVEA-02/NIVEA-02-PREFLIGHT.md`。
- 01C：`outputs/NIVEA-GREETING-01C/hardware-run-01/NIVEA-GREETING-01C-H716-RESULT.md` 和 `outputs/NIVEA-02/archives/NIVEA-GREETING-01C-C-archive.zip`。
- NIVEA 二维美术：`NIVEA-2D-Art-Plan.md`、`NIVEA-2D-References-SHA256SUMS.txt`。
- Simulator：`Nivea-Ink-Simulator-V0.14.html` 及对应历史模拟器版本。

本基线记录长期有效的结论，不复制上述材料中的原始测试日志和逐步操作过程。需要复核具体数值时，回到对应报告或归档。

### 17.5 资料冲突处理优先级

1. 当前设备状态以最新一次有明确时间点的实机刷写、写入校验、启动和用户验收记录为准；完整 Flash 读回必须单独证明。
2. 候选软件状态以对应版本验收报告、发布清单和候选源码为准；候选文件不自动等于当前实机镜像。
3. 模块验收补充记录可更新旧报告中的 `PENDING`，但只更新其明确覆盖的验收范围；旧报告保留生成时状态。
4. 最新基线负责汇总当前状态；旧基线保留其当时的历史状态，不回写改造。
5. 若资料不足或相互冲突，标记 `UNKNOWN / PENDING` 并列出待核验项，不根据文件名、候选版本号或推测补齐。

## 18. V0.40 变更摘要与最终状态

相对 V0.39，本版完成当前状态更新并补齐 2026-12-07 至 2026-12-08 的项目事实：

1. 将 H716 当前正式运行固件更新为 BLE-FIX-01，记录 BIN 大小、SHA-256、app0 写入地址、COM4、BLE MAC 和写入校验边界。
2. 记录 BLE-FIX-01 的 Calendar Request NUL 根因与修复，以及空请求 2 B、非空请求 38 B、Calendar Range ACK、断线重连实机结果。
3. 将 Windows Bridge 当前生产身份更新为 `yapengfan/Nivea-Ink` 的 `ble-production-01`，HEAD `0f53050ff3d81d74bf407be001ebad5bf4f4ec6b`。
4. 补充 Windows PowerShell 环境初始化、BLE connection generation 补发、GitHub 显式配置路径和 `NiveaInk BLE Bridge` 自动启动任务的关键提交。
5. 将 JSON Schema V1.0 标记为保持不变；明确当前 H716 同步使用加密 BLE GATT，本机 HTTP 只用于 localhost 诊断，旧 Wi-Fi 任务 Disabled 且保留回退。
6. 记录 LE Secure Connections、Bonding、加密读写、MTU 517、CRC32、分包、ACK、自动重连和重连后最新快照补发。
7. 记录 Windows 重启后自动启动、BLE 重连和数据恢复通过；说明 GitHub `BLE-FINAL-CLOSEOUT-01.md` 的早期 PENDING 是其生成时状态。
8. 记录测试环境曾通过 `bridge.py --demo` 发送测试 JSON，后续已切回真实 Windows BLE Bridge；明确生产任务不得使用 Demo 数据。
9. 将 UI-TYPOGRAPHY-01 和 UI-BEAUTY-05 纳入当前正式状态：Open Sans 已集成；Overview、Music、Today、Calendar、Focus 五页美化并实屏确认；其余八个信息密集页保持原布局。
10. 补充 Open Sans 1.10 字体来源、Apache 2.0 许可、883 Unicode mappings、939 glyphs、118,471 B atlas/metrics 预算、专用大字号资源和 ProductFont/CJK 回退分工。
11. 将当前页面结构更新为 13 页；保留 FOCUS-01B 14 页结构与 NIVEA-02 候选状态作为历史，不覆盖旧事实。
12. 将核心项目阶段更新为 Nivea Ink 1.0 核心系统与 BLE 正式部署验收完成；长期稳定性、功耗/电池、外壳和部分 SYSTEM 逐字段证据仍列为后续工作。

**当前最终状态：H716 运行 BLE-FIX-01；Windows Bridge 运行 `ble-production-01` 的 BLE 生产实现；Windows 登录自动启动、BLE 加密连接、重连补发、七类业务数据与 GitHub 三仓库已通过当前实机验收；JSON Schema V1.0 保持不变。**

当前状态不代表长期无故障运行、所有上游每一轮都 live、完整 app0 读回比对、功耗续航或最终外壳已通过。

---

## 19. 多 Agent 协作来源、提交血缘与证据入口（2026-12-08 文档同步补充）

> 本节由 2026-12-08 文档同步补充。第 0–18 节保留 V0.40 原件的事实、章节、历史状态和技术边界，不回写改造。源附件 SHA-256 为 `79c5dd9a0bd9c3ae49ab6aa3b4d06eb65b1aacda4914a48777fc3df325b747ed`；本文件在其后追加本节及证据入口。

### 19.1 三阶段协作

1. **AGY / Antigravity：早期原型与传输层探索。**
   - BLE-POC-01：`710692101fe2a4bfd3b091b9ed938c85bc26a007`，分支 `ble-poc` / `origin/ble-poc`，父提交 `30df59d`。
   - BLE-HOST-01：`dddba94e2939c693f53c29f201800389ee9e9194`，分支 `ble-host-01` / `origin/ble-host-01`，父提交 `30df59d`。
   - 成果：H716 NimBLE 与 Windows Bleak 原型、可复用 Windows BLE Transport、早期分包/CRC32/ACK/通知读取和日历请求通道技术验证。
   - 两条提交均为独立原型历史，**不是当前生产 HEAD 的祖先**。保留其分支和历史，不 cherry-pick、不 merge 到生产分支。

2. **朋友协作：BLE 迁移集成。**
   - Fork：`0o7race/Nivea-Ink`；分支：`ble-migration-01`；提交：`ab53dedd0926351b5577c18916e0f102a47a1dfe`。
   - 成果：BLE Publisher 集成、H716 BLE Server、Receiver/cache、Calendar Range BLE 请求、WLAN 无关的启动/传输集成、启动恢复与短 ACK 通知修复。
   - 核验：`ab53ded` 是生产 HEAD 的**祖先**；生产分支相对它 `ahead 9 / behind 0`，merge base 为 `ab53ded`。不得重复合并该 Fork 或 cherry-pick `ab53ded`。

3. **DSH：安全化、生产化与部署收尾。**
   - 关键提交：`4db249b`（LE SC/Bonding/加密）、`2c29f85`（BLE-FINALIZATION-01 文档/候选）、`5773f53`（H716 Host Regression）、`41dd7ca`（Calendar NUL）、`64aeeed`（BLE Production Transport）、`23b16b3`（PowerShell 启动器环境）、`8e05130`（generation 重连补发）、`bbbb568`（GitHub 配置路径）、`0f53050`（Windows 自动启动/收尾）。
   - 以上均经核验为生产 HEAD 的祖先；提交作者字段不等于实际协作角色。

### 19.2 Git 血缘结论

```text
30df59d  UI-TYPOGRAPHY-01 / UI-BEAUTY 提交（生产祖先）
├── 7106921  ble-poc  (独立原型，不是生产祖先)
├── dddba94  ble-host-01  (独立原型，不是生产祖先)
└── ... → ab53ded  (朋友 ble-migration-01，生产祖先)
          └── 4db249b → 2c29f85 → 5773f53 → 41dd7ca
                → 64aeeed → 23b16b3 → 8e05130 → bbbb568 → 0f53050
```

- 当前 BLE 生产分支：`ble-production-01`，2026-12-08 核验 HEAD `0f53050ff3d81d74bf407be001ebad5bf4f4ec6b`。
- 仓库默认分支仍为 `cal-event-01`；它不是 BLE 生产分支。生产工作必须显式使用 `ble-production-01`。
- UI 提交 `30df59d` 是独立 UI 历史，不属于 BLE 迁移；不要把 UI-TYPOGRAPHY-01 / UI-BEAUTY-05 归入 BLE 贡献。
- `agy-ble-finalization` 分支指针 `5773f53` 属于生产祖先历史，不是上述 `ble-poc`/`ble-host-01` 早期原型。

### 19.3 不应再次合并的原因

- 朋友提交已经是生产祖先，重复合并会产生重复历史/冲突。
- AGY 两个提交是并行原型，功能已由后续生产实现独立吸收；直接合并会重复实现并可能覆盖生产修复（加密、NUL、generation、GitHub 路径、自动启动）。
- 历史分支、提交 SHA 和原始报告是审计与回退证据；不删除、不改写、不 force push。

### 19.4 证据入口

完整核验命令、提交表、作者字段说明和分支关系见：

- `docs/verification/BLE-COLLABORATION-PROVENANCE-01.md`
- `docs/verification/BLE-MIGRATION-01.md`
- `docs/verification/BLE-FINALIZATION-01.md`
- `docs/verification/BLE-FIX-01.md`
- `docs/verification/BLE-PRODUCTION-01.md`
- `docs/verification/BLE-FINAL-CLOSEOUT-01.md`
- `docs/UI-BEAUTY-01-05.md`
- `docs/RELEASES.md`

### 19.5 本次文档同步说明

V0.40 原件第 17.2 节记录“`firmware/nivea/assets/README.md` 仍保留旧说明”、第 17.3 节记录“`docs/README.md`、`HANDOFF.md`、`RELEASES.md` 仍保留 V0.39 状态”，这些是 V0.40 生成时的事实。2026-12-08 文档同步已修正字体 README，并更新入口、交接、发布索引和协作来源文档；原始 V0.40 正文保留，不回写。相关验收报告以带日期的 Addendum 更新，旧报告原文保留。

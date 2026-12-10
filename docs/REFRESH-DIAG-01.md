# REFRESH-DIAG-01 · H716 显示刷新诊断

诊断分支 `refresh-diag-01` 基于生产分支 `ble-production-01` 的 `19ee679`。现场基线按已有验收记录为 BLE-FIX-01，构建源为 `41dd7ca`，Bridge 生产代码为 `0f53050`。沿用 PROJECT-HANDOFF-01 和 AUDIT-01 的工程身份与现场证据。

## 1. 调用链与触发

1. `ble_server.cpp` 收到 GATT 分片，组包并校验 CRC 和 JSON，经 `BridgeClient::receiveBle()` 投递。主循环调用 `BridgeClient::poll()` 处理报文、更新接收器、缓存及页面投影。
2. 常规数据与部分状态变化经 `Sync::PageChanges::touch()/take()` 累积页面掩码，再递增相关页版本。`take()` 从上次释放起至少间隔 5000 ms，属于限频合并。同一轮传输若横跨释放边界，可能产生两个可见更新。
3. `main.cpp::present()` 检查当前页版本及 `RefreshGate`；距上次完成至少 330 ms（首帧例外）。绘制整帧并比较 FNV-1a 指纹。指纹相同跳过物理刷新。Overview 确认已有画面变化后才轮换立绘，必要时重画内存帧，物理提交仍只有一次。
4. `Display::refresh()` 依次开启面板电源、全屏清白、全屏灰阶绘制、关闭面板电源。成功后递增既有的 `state.refreshes`。灰阶任务故障沿用既有停止保护。

| 来源 | 页与触发边界 |
| --- | --- |
| 冷启动与缓存投影 | 首帧强制呈现；缓存初始化可同时留下同步来源 |
| IO21、GT911 | 一级导航、横向切页、页内操作直接请求；Calendar 选择/翻页随本地交互先显示，后续范围结果可能再更新 |
| RTC | Today/Device 分钟变化，Hardware 有效性变化，Calendar/Focus 日期变化，直接递增版本 |
| Focus | 可见计时状态或用户命令经 `publishFocus()` 更新，只在可见帧实际变化时刷屏 |
| BLE 同步批次 | WORK 数据、NEWS、天气、日程等普通投影经 5 秒合并。接收、缓存状态与可见结果不必然对应一次刷屏 |
| 链路、Calendar Range、额度重置投影 | Connections 状态、Calendar 范围更新、Overview 重置分钟或缓存标记均有直接递增版本的路径，可与同步批次相邻 |
| Maintenance | `ProductData::record()` 更新页面版本，可与导航同轮发生 |

目前可确认的问题是，极小的可见变化也进入全屏物理路径。例如页脚更新时间、Focus 数字、Today 时钟和 Overview 倒计时。日志和屏幕还未在现场对时，连续刷新出现的频率与具体触发组合仍待确认。

## 2. 串口诊断与计时

USB CDC 115200。既有 `[SYNC]` 保持原样，可关联数据 ID 与页面位图。新增及扩展的 `[PAGE]` 行如下。

- `begin attempt=N sources=0x...` 记录当前页、递增的尝试编号和合并来源。若显示调用卡住，可看到这行缺少结尾。
- `refresh S attempt=N clear_ms=C gray_ms=G total_ms=T` 中，`S` 是既有成功计数。一次成功包含清白与灰阶两个阶段。
- `failed attempt=N successes=S started=0|1 ...` 区分面板调用前拒绝与已进入电源/驱动序列的失败。原有故障日志保留。
- `skip=unchanged ... attempts=N successes=S skips=K` 记录整帧去重。跳过不增加尝试或成功数。

来源掩码可相加（按位或）。

| 掩码 | 来源 | 掩码 | 来源 |
| --- | --- | --- | --- |
| 0x001 | 启动 | 0x002 | IO21 |
| 0x004 | 触摸切页 | 0x008 | 页内触控 |
| 0x010 | RTC | 0x020 | Focus 计时/恢复 |
| 0x040 | Focus 命令 | 0x080 | 同步合并/初始化 |
| 0x100 | 链路状态 | 0x200 | Calendar 范围 |
| 0x400 | Quota 重置投影 | 0x800 | Maintenance 事件 |
| 0x1000 | 其他版本更新 | | |

同一次呈现可能有多个来源。离页期间的版本变化按页累积，直到该页再次呈现，所以返回页面时的掩码可包含之前的后台变化。掩码表示参与呈现的事件，无法单凭其中一位证明具体像素由它改变。

毫秒计时在驱动调用边界采集。清屏是 `epd_clear()` 耗时，灰阶是 `epd_draw_grayscale_image()` 耗时，总计覆盖从 `epd_poweron()` 前到 `epd_poweroff()` 返回，含上下电，排除页面排版、指纹计算、日志输出及首次堆统计。主机可控时钟结果为清屏 7 ms、灰阶 11 ms、总计 23 ms，覆盖 32 位回绕、预检拒绝和绘制失败断电。上述时间是测试输入，实机三个阶段耗时均待测。

实测时同步记录屏幕与串口时间，依次观察固定 Overview、Today 的分钟变化、Focus 运行与暂停、Calendar 选日，以及 BLE 重连后的数据补发。按 attempt 统计同一观察间隔内的刷屏次数和耗时分布，再对照画面闪烁。若同时调查发热，用外部电流测量分开稳定空闲、收包和刷屏。

## 3. 驱动能力与边界

- `firmware/src/epd_driver.c` 的 `epd_clear()` 调用全屏区域清除；`epd_clear_area()` 默认四周期。灰阶包装调用 `epd_draw_image(area, data, BLACK_ON_WHITE)`，`epd_frame_pair.inc` 逐级处理最多 15 灰阶驱动帧。因此单个 attempt 内就可能有多次可见闪烁。
- 底层有 `epd_clear_area()`、矩形灰阶绘制和 `epd_draw_frame_1bit()`，后者可在区域外跳过行。矩形或跳行说明可限制驱动范围，不能据此判定面板支持低闪烁局部灰阶波形。既有 01C 试验的固定窗口和差异矩形均明显闪烁。
- 应用只保留待绘制帧和上次指纹，没有可供逐像素比较的旧灰阶帧。1-bit 和区域操作提供试验入口；实际差分仍需维护旧像素、分离两个变化方向并实测残影、时延及恢复。现有黑写白底灰阶路径依赖预清白，不宜直接删除清屏。

## 4. 验证及下一步

- 主机现有渲染和导航回归通过，覆盖 13 页、RTC/数据失效、显示节流、面板调用顺序与故障保护；新增阶段耗时断言通过。
- H716 独立构建 PASS。PlatformIO 静态 RAM 50,172 / 327,680 B，Flash 3,378,837 / 6,553,600 B。应用 BIN 为 3,379,200 B，SHA-256 为 `833725562a2f41c3daff89c0881d0d044c34f290d3029befdae8f1940c00ef3b`。候选文件位于工作区 `outputs/REFRESH-DIAG-01/h716/build/nivea-h716/firmware.bin`，同一输出根目录包含 `host.log` 与 `h716-build.log`。实机验证 PENDING。
- 新增内容集中于 `main.cpp`、`display.h/.cpp`、产品数据版本来源及其调用点，底层波形、刷新门限、BLE 协议和功能逻辑沿用生产实现。
- 先用诊断固件实测。若单次刷新内的闪烁占主导，先试验少量纯黑白内容；若多次 attempt 占主导，优先梳理同页相邻更新。候选局部试点是 Today 时钟、Focus 数字、Overview 倒计时或页脚状态。全页导航、立绘和灰阶图形保留原路径作为对照。

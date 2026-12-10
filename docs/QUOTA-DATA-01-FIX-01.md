# QUOTA-DATA-01-FIX-01 · H716 loopTask 栈溢出

独立分支 `quota-data-01-fix-01` 基于故障版本 `17dd339`，对照实屏已验证的 QUOTA-REFRESH-02 `3858194`。故障实机记录为 BLE Advertising started 后重启，FreeRTOS 明确报告 loopTask 栈溢出。

## 定位

本机 Arduino ESP32-S3 的 SDK 配置及核心任务创建源码给出 loopTask 栈为 8192 B。Arduino 在同一个 loopTask 内先运行 `setup()`，再运行 `loop()`。应用在 `BridgeClient::begin()` 返回后、第一轮 `loop()` 之前就调用了 `present()`。因此串口只看到 BLE 广播，并不代表已进入第一轮 loop。

使用同版 Xtensa 工具链和 `PLATFORMIO_BUILD_SRC_FLAGS=-fstack-usage` 分别构建参考、故障及修复版。下表为编译器单函数栈帧（B），不包含被调用函数。

| 函数 | 3858194 参考 | 17dd339 故障 | 修复候选 |
| --- | ---: | ---: | ---: |
| `setup()` / `loop()`（各自） | 80 | 80 | 80 |
| `BridgeClient::begin()` | 1184 | 1184 | 1184 |
| `BridgeClient::poll()` | 3184 | 3184 | 3184 |
| `present()` | 1664 | 4240 | 80 |
| `renderFrame()` | 608 | 96 | 112 |
| `drawPage()` | 1632 | 1632 | 1632 |
| `Display::refreshQuota()` | 2096 | 2112 | 32 |
| `refreshQuota` 的编码/提交 lambda | 48 | 64 | 80 |

故障对象的 Xtensa 反汇编显示 `present()` 入口为 `entry a1, 0x1090`，即 4240 B，预留发生在判断是否执行局刷之前。双窗口版本的值返回画面对象、可能的第二次渲染赋值和两个差分对象放大了这块栈帧。首刷虽走全屏路径，仍需承担该开销。三层刷新栈帧 `present → renderFrame → drawPage` 的局部合计从参考 3904 B 增至 5968 B，修复后降为 1824 B；还需计入调用者、页面文字与驱动等更深调用。局刷时原先还会嵌套 2048 B 的稀疏像素编码数组。未发现这一调用链有递归。BLE 的相关函数栈帧不变，并且初始化调用与首刷依序返回，不能把二者直接相加。

证据确认了渲染栈回归及其与故障时序的吻合。旧实机缺少符号化回溯和栈水位，无法确定最终触发溢出的最深调用点。各 `.su` 原始文件见输出目录下 `reference/`、`before/`、`fixed/` 的 `build/nivea-h716/src/`。

## 修复

- `main.cpp` 复用单个静态候选帧和两个静态差分对象，页面重画时就地覆盖候选帧。上一张成功呈现的两个掩码仍使用独立存储，只有驱动成功才提交候选。
- `quota_mono.h` 接收输出引用，避免返回大对象；每次清空目标掩码并重置差分计数。`display.cpp` 的稀疏编码数组迁至静态存储。应用循环单线程使用这些缓冲区，BLE 回调通过已有队列交接。显示驱动在返回前等待生产和输出 worker 停止访问数据，所以两窗可以安全顺序复用编码缓冲。未增加堆分配或调高任务栈。
- `main.cpp` 在 setup 入口、BLE 初始化前后、首刷进入驱动前和完成后、setup 完成、首次 loop 入口和呈现前后，以及首次成功局刷记录 `[STACK]`。ESP-IDF 的 `uxTaskGetStackHighWaterMark(nullptr)` 返回该任务自开始以来的最小剩余栈字节数。这是历史低点，后续读数保持或降低属于预期。首轮中 BLE 收到的数据量可能有限，完整同步仍需检查。

## 回归与实机复测

主机回归 PASS，覆盖 13 页、模拟首次完整显示、单窗口和双窗口差分、全刷回退、整帧一致性与模拟面板故障保护。与父版本的 58 份同名 PGM 全部逐文件一致。主机无法测量 Xtensa 实际任务水位或验证 BLE 无线流程。

三版独立构建均 PASS。修复候选静态 RAM 为 56,364 / 327,680 B，比故障版本增加 5152 B，正好对应候选帧、两个差分对象及编码缓冲。Flash 为 3,380,845 / 6,553,600 B。应用 BIN 为 3,381,216 B，SHA-256 为 `163de70c1c53753e3543e7fa9bf0ab76fa22ad951560d5a2347bc4360587f50f`。BIN 路径为 `outputs/QUOTA-DATA-01-FIX-01/fixed/build/nivea-h716/firmware.bin`，主机和构建日志同输出根目录。

1. 复测前以已验收的 `3858194` BIN 为回退镜像。按 H716 应用槽正常预检，保留现有配对。候选刷写另行审批。
2. 连续冷启动至少三次，保存完整 USB CDC 115200 日志，记录每次是否经过 `before_ble_init`、`after_ble_init`、`first_refresh_complete`、`setup_complete` 和 `first_loop_complete`。确认首屏完整、无栈溢出或持续重启。
3. 观察 BLE 广播、已有配对重连和 Bridge 全量日志，核对 Overview、Calendar 等页面能用。记录所有 `[STACK]` 行及首次完整同步的对应时刻。
4. 分别复测只有倒计时或采集时间变化，以及两个窗口同轮变化。验证 `mode=quota_sparse`、窗外稳定、数值正确，并等待累计上限或窗外变化触发全屏回退。需要分别记录两种局刷的首次栈水位时，可在独立启动周期安排不同的首个局刷场景。

冷启动、实际任务栈余量、BLE 配对及全量同步、实屏单窗/双窗和回退均为 PENDING。

# POWER-OPT-03 · H716 实验构建

单独编译原 H716 应用及匹配的 ESP-IDF 库。常规 PlatformIO 仍使用 Arduino-ESP32 2.0.17 预编译库，PM 与蓝牙控制器休眠均关闭。只给应用传递编译宏无法改变这些库。这里单独使用上游 ESP-IDF v4.4.7 的 CMake 工程，在同一配置下编译应用、原 Arduino 核心与所用库、EPD 和原 NimBLE-Arduino host，不重打包或替换全局 Arduino SDK。

## 复现

Windows、Git、Python 3.11、现有 PlatformIO 包（Arduino `3.20017.241212+sha.dcc1105b`、Xtensa ESP32-S3 `8.4.0+2021r2-patch5`）及独立复制的 NimBLE-Arduino 1.4.3 源目录。建议使用短英文绝对路径。以下以当前脚本所在目录为工作目录，先设置实际的 `$fw` 与 `$nimble` 目录。全新环境仅需准备 SDK 一次。若已有匹配的 `idf/` 及 `py/`，直接使用构建命令。命令不会刷写设备。

```powershell
$kit = 'D:\nink-sdk'
$python = "$HOME\.platformio\penv\Scripts\python.exe"
& $python -B .\prepare.py --sdk $kit
& "$kit\py\Scripts\python.exe" -B .\build.py --sdk $kit --firmware $fw --nimble $nimble --output 'D:\nink-out'
```

`--firmware` 指仓库 `firmware/`，`--nimble` 指匹配的 NimBLE-Arduino 根目录（含 library.properties 与 src/），可直接取自同版常规构建的 `libraries/nivea-h716/NimBLE-Arduino/`。`--output` 必须是不存在的新目录。普通 PlatformIO 位于非默认目录时增传 `--platformio` 指定根目录。构建结果为 `build/nivea_pm.bin`、同名 ELF、MAP 以及 `project/sdkconfig`。只将应用文件纳入独立候选。不能混用常规版 ELF 或向其他分区写入本目录的中间产物。

## 构建边界

- IDF 锁定 `38eeba213aa695aabfd6d89aa9f5078dbe5a94c3`，与 Arduino 预构建库标注版本相同。`prepare.py` 仅拉取需要的子模块并在本地 venv 中安装工具。构建前按 Git 子模块记录校验版本。构建以 Arduino SDK 通用 sdkconfig 为底，再用 pm.config 匹配本板的 16 MiB QIO、80 MHz Octal PSRAM 和 `default_16MB.csv`。保留主程序 CPU1、8192 B loopTask、1 kHz、双核、USB Serial/JTAG、BLE 既有业务。
- PM profiling、Tickless Idle 和蓝牙控制器 Modem Sleep 模式 1 仅在本实验启用。主晶振保持供电，未假设有外部 32 kHz 低速晶体。S3 在 `components/bt/controller/esp32s3/Kconfig.in` 引用 esp32c3 控制器。`components/bt/controller/esp32c3/bt.c` 的主晶振路径检查 `CONFIG_BT_CTRL_MAIN_XTAL_PU_DURING_LIGHT_SLEEP`，否则持有 `btLS` 锁。保留活动事务的 APB 锁。禁用不使用的原生 IDF 蓝牙 host、BLE Mesh 及 USB OTG。应用仍用 NimBLE-Arduino 1.4.3 连接 VHCI。
- `components/esp_pm/pm_impl.c` 由每核 RTOS 锁、外设锁、下一个任务和 esp_timer 到期点共同决定能否休眠，门限 3 ticks。关闭全局 GPIO 禁用及 CPU 掉电选项。`components/esp_hw_support/sleep_modes.c` 在 ESP32-S3 轻睡时临时断开 USB Serial/JTAG 焊盘。USB Host 连接与纯电池测试须分别记录，USB 日志可能改变测试条件。
- 构建脚本检查最终 sdkconfig 与 PM 链接符号。`--wrap=esp_light_sleep_start` 仅用于独立统计已获准的自动休眠调用。PM 锁时间与进入休眠函数的时长都无法替代整板电流测量。软件构建不证明硬件实际休眠、无掉线、唤醒可靠性、能耗及续航。须保留常规版作为回退路径。

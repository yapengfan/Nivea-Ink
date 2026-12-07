# BLE-FINALIZATION-01 收尾记录

本分支从 `BLE-MIGRATION-01`（`ab53ded`）继续，不修改 JSON Schema V1.0、UI、字体和现有数据采集逻辑；固件仍不启动 Wi-Fi HTTP 同步任务，BLE 是 H716 的唯一同步数据通道，本机 HTTP 仅用于管理和诊断。

## 配对与加密

- 固件 GATT 启用 LE Secure Connections、Bonding 和 NoInputNoOutput IO 能力（Just Works）。H716 没有可用的 BLE 配对输入界面，因此不启用 MITM；链路仍由 LE SC 加密，bond 由 NimBLE 保存在 NVS，重连可直接恢复加密。
- 写入特征要求 `WRITE_ENC`，ACK 读取和日历请求读取要求 `READ_ENC`。连接建立时对未加密链路主动发起安全请求；认证完成但链路仍未加密时，由主循环断开该连接。
- Windows Bridge 在建立 GATT 会话前调用 Bleak 系统配对（`BleakClient(..., pair=True)`，Bleak 1.0+，已在 3.1 验证）。配对成功时状态为 `pairing=paired`；系统拒绝配对时只回退一次非加密连接并记录 `pairing=unpaired`；写入或读取被安全策略拒绝时，错误信息会提示移除 Windows 中的过期配对后重试。
- 设置 `NIVEA_BLE_PAIR=0` 可显式关闭 Bridge 的系统配对，仅用于兼容旧原型设备。正式 H716 固件要求加密链路，关闭配对后写入会被拒绝。

## 代码整合

- 补全 BLE 传输的日历请求特征 UUID 配置，不再在传输层硬编码。
- 保持 Bridge Publisher 的现有发送顺序与数据集合：日历快照、用量观察、日历范围、现有 V1 快照和新闻；H716 Receiver 继续复用原有投影和缓存路径。
- 未改动 `cal-event-01`、Bridge HTTP 服务、页面、字体和资源文件。

## 软件验证

- BLE 专项：`python -m unittest test_ble_transport test_ble_publisher`，12 项通过，覆盖配对成功、配对失败回退、关闭配对、Bleak 不支持配对、未加密链路拒绝、短 MTU 分包、短 ACK 通知恢复和安全错误提示。
- Bridge 全量：`python -m unittest discover -p "test_*.py"`（设置 `NIVEA_RECEIVER_TEST_EXE` 为本轮构建的 `receiver.exe`），130 项中 128 项通过、1 项跳过；`test_github.test_wire_projection_old_and_new` 需要仓库未包含的 `NIVEA_LEGACY_RECEIVER_EXE`，保持原状。
- H716 构建：`./firmware/Build-H716.ps1 -Output ./outputs/BLE-FINALIZATION-01` 成功，PlatformIO `espressif32@6.12.0`、`nivea-h716`。
- H716 主机回归：`firmware/nivea/checks/host.cmd outputs/host-check` 通过，覆盖 13 条路由/帧、手势与触摸、图像与字体、RTC 和数据失效路径，确认 UI、字体与采集投影未被 BLE 改动影响。

## 候选 BIN

| 项目 | 值 |
| --- | --- |
| 文件 | `outputs/BLE-FINALIZATION-01/H716-BLE-FINALIZATION-01-app.bin` |
| 大小 | 3,378,256 B |
| SHA-256 | `f451a15dba9c2074f06c8f1a06f12e752f85b37c0799009231e38684e1aebdbc` |
| 构建占用 | RAM 50,140 / 327,680 B（15.3%）；Flash 3,377,893 / 6,553,600 B（51.5%） |
| 写入位置 | app0 `0x10000`（仅记录，未执行烧录） |

## 待实机验收

- 同一台 Windows 电脑与一台 H716：首次系统配对、断线自动重连、bond 恢复、日历请求、屏幕刷新和缓存持久化。
- 本次未烧录、未擦除 Flash、未连接开发板，H716 当前运行状态未改变。

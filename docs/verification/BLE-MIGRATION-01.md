# BLE-MIGRATION-01 本地迁移记录

本分支以 `cal-event-01` 为基线，复用 `ble-poc` 的 NimBLE 分包、CRC32 与 ACK，以及 `ble-host-01` 的 Windows Transport。Bridge 默认通过 BLE 推送现有 V1 数据，保留本地 HTTP 服务供管理和诊断；固件不再启动 Wi-Fi HTTP 同步任务。

日历范围由固件的 BLE 请求特征提供当前查询，Bridge 读取查询并通过原有分包通道返回投影。日历摘要和本地用量观察通过内部传输消息交给现有投影逻辑，常规 V1 快照仍交给 Receiver 和原有缓存路径。

安装 Windows Bridge 依赖：`python -m pip install -r bridge/Bridge/requirements-windows.txt`。固件使用 `pio run -d firmware/nivea -e nivea-h716` 构建；此命令不执行烧录。

本次本地检查：H716 编译成功；模拟 BLE 分包、ACK、日历请求和 Bridge 回归测试通过。完整 Bridge 测试集中的旧版兼容性用例需要另行提供 M5.3 Receiver 可执行文件；原有 Receiver 独立测试还需要仓库未包含的完整协议样例。真实 BLE 连接、重连、数据展示和持久化由后续硬件测试验证。


## H716 展示候选

Windows Bridge 和候选固件请使用同一迁移分支。正式广播名为 `Nivea-Ink`。Bridge 同时匹配广播名和服务 UUID，原型广播 `Nivea-Ink-POC` 不参与正式同步。设备通知放不下完整 ACK 时，Bridge 读取 ACK 特征的完整 JSON，并核对消息 ID、长度和 CRC32。

使用现有配置从 `bridge/Bridge/Start-NiveaBridge.cmd` 启动。原 LAN 配置默认走本地诊断端口，旧版可信 WLAN 监听只在显式设置 `lanDiagnostics: true` 时启用。依赖安装完成后可用 `Start-NiveaBridge.cmd -CheckOnly` 核对启动配置和 Python BLE 依赖。

现场首轮用单台 H716 和演示样例验证。候选固件已通过本地编译，真实蓝牙连接、屏幕刷新和断线重连仍需要同一台 Windows 电脑与 H716 联调确认。GATT 的配对与加密已在 [BLE-FINALIZATION-01](BLE-FINALIZATION-01.md) 中补齐。

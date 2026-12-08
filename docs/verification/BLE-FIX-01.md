# BLE-FIX-01 日历请求尾部 NUL 修复

分支：`fix/ble-calendar-nul`，基于 `agy-ble-finalization` @ `5773f53`。
范围：仅修复 H716 日历请求特征的 NUL 填充与 Bridge 解析防御；不改 JSON Schema V1.0、UI、字体、页面布局和其他 BLE 消息格式。

## 根因

H716 使用 NimBLE-Arduino 1.4.3。`NimBLECharacteristic::setValue(const T &s)` 的模板实现调用 `NimBLEAttValue::setValue<T>(s)`；对于没有 `c_str()` 的 `char*`/`char[]`，该模板按 **`sizeof(T)`** 写入，而不是 `strlen`：

- `g_requestChar->setValue("{}")`：`T = char[3]`，特征值长度 3，内容 `{}\x00`。
- `g_requestChar->setValue(out)`，`out` 为 `char[128]`：长度 128，内容为 JSON、NUL 和未初始化的栈字节。
- 同样问题也存在于 `g_ackChar->setValue("{\"status\":\"ready\"}")` 的启动占位值。

NimBLE 另有正确的 `setValue(const uint8_t*, size_t)` 重载；此前未使用。实机读取到 `b'{}\x00'` 与上述行为一致，NUL 由 H716 固件写入特征值时引入，不是 Windows/Bleak 添加的。

## 修复

固件（`firmware/nivea/src/ble_server.cpp`）：

```cpp
void setJsonValue(NimBLECharacteristic *characteristic, const char *json) {
    characteristic->setValue(reinterpret_cast<const uint8_t *>(json),
                             static_cast<size_t>(strlen(json)));
}
```

- ACK 启动占位值、日历请求空值 `"{}"`、`BleServer::setRequest` 的 JSON 全部改为显式长度写入，长度与实际 JSON 字节数一致。
- 不再发布 NUL 终止符；`char[128]` 也不会再暴露未初始化尾部。
- 链接产物反汇编确认：`BleServer::setRequest` 调用 `setJsonValue`，后者先调用 `strlen`，再调用 `NimBLECharacteristic::setValue(uint8_t const*, unsigned int)`，不再走 `sizeof(T)` 模板。

Bridge（`bridge/Bridge/ble_transport/protocol.py`）：

- 新增 `parse_calendar_request`：只剥离 **末尾连续的 NUL 填充**，再按 UTF-8/JSON 解析。
- 空数据、非法 UTF-8、非法 JSON、非对象根值均抛出 `BleProtocolError`；正文中的 NUL 不会被删除，仍按非法 JSON 拒绝。
- `BleTransport._read_calendar_request` 使用该函数；Publisher 原有的异常处理继续保证日历读取失败不影响常规快照。

## 测试

新增/覆盖：

1. 正常空日历响应 `{}` 与 `{}\x00`。
2. 有日程的正常对象，无 NUL、单 NUL、连续多 NUL。
3. 空数据（`""`、仅 NUL、仅空白）拒绝。
4. 非法 JSON、正文内 NUL、非对象根值、非法 UTF-8 拒绝。
5. BLE 断线后重连，再次读取并解析日历请求。

结果：`test_ble_transport` 16/16 通过（含 6 个新增日历解析/重连用例）；`test_ble_publisher` 2/2 通过；Bridge 全量 136 项中 134 通过、1 跳过、1 个既有外部依赖错误（`NIVEA_LEGACY_RECEIVER_EXE` 未提供）；`host.cmd` 主机回归 PASS。

## H716 构建与候选

- 构建命令：`./firmware/Build-H716.ps1 -Output ./outputs/BLE-FIX-01`
- 平台：PlatformIO `espressif32@6.12.0`，`env:nivea-h716`，`board=T5-ePaper-S3`
- 结果：SUCCESS（77.91 s）；RAM 50,140 / 327,680 B（15.3%）；Flash 3,377,597 / 6,553,600 B（51.5%）
- 候选：`outputs/BLE-FIX-01/H716-BLE-FIX-01-app.bin`
- 大小：3,377,968 B
- SHA-256：`2fa28e73c256d0c1a2f69ac7405d79b150b1e1840f40449cdb91214f519697a6`
- 镜像校验：ESP32-S3 应用镜像，Checksum `b5 (valid)`，Validation Hash `ec7f0ebc… (valid)`

本次未烧录、未擦除 Flash；H716 当前仍运行 BLE-FINALIZATION-01，修复待实机验收。Windows 运行中的正式 Wi-Fi Bridge 未启动 BLE 发布，未形成双重数据发布。

# Windows BLE Transport (`ble_transport`)

面向 Nivea Ink Windows Bridge 的独立 BLE 传输模块，沿用 `BLE-POC-01` 协议规范（Service UUID `4e495645-4100-4000-8000-000000000001`、16 字节分包头、CRC32、ACK Notify），不修改现有 Bridge 调度与 V1.0 数据协议。

## 依赖安装

```powershell
python -m pip install -r bridge/Bridge/ble_transport/requirements.txt
```

## 快速使用

```python
from ble_transport import BleTransport, TransportConfig

tx = BleTransport(TransportConfig(auto_reconnect=True))
status = tx.connect()
print(status)

ack = tx.send({
    "type": "codex.quota",
    "schemaVersion": 1,
    "source": "computer",
    "updatedAt": "2026-12-07T15:00:00Z",
    "data": {
        "fiveHour": {"remainingPercent": 80, "resetAt": "2026-12-07T18:00:00Z"},
        "weekly": {"remainingPercent": 60, "resetAt": "2026-12-10T09:00:00Z"},
    },
})
print(ack)

# 查询状态 / 主动重连 / 主动断开
print(tx.connection_status)
tx.reconnect()
tx.disconnect()
tx.close()
```

## 主要接口

- `connect(timeout=None) -> ConnectionStatus`：按 Service UUID 扫描 H716、建立加密链路并订阅 ACK Notify。
- `disconnect() -> None`：主动断开并暂停自动重连。
- `reconnect(timeout=None) -> ConnectionStatus`：强制重新建立 BLE 连接。
- `send(payload, timeout=None) -> AckResult`：线程安全发送 `dict` / `list` / JSON `str` / `bytes`，按 MTU 分包并等待对应 `msgId` 的 ACK（含 CRC32 与超时校验）。
- `connection_status -> ConnectionStatus`：只读连接状态快照（`state`、`connected`、`device_name`、`device_address`、`mtu_size`、`pairing`、`last_error`、`reconnect_attempts`、`messages_sent` 等）。
- `close() -> None`：断开连接并停止后台 `asyncio` 事件循环线程，适合长期驻留进程退出清理。

## Windows 配对与加密

H716 固件要求加密链路：写入特征带 `WRITE_ENC`，ACK 与日历请求特征带 `READ_ENC`。Windows 侧默认在建立 GATT 会话前调用 Bleak 1.0+（已在 3.1 验证）的系统配对（`BleakClient(..., pair=True)`），使用 LE Secure Connections Just Works 并保存 bond。`ConnectionStatus.pairing` 取值：

| 值 | 含义 |
| --- | --- |
| `paired` | 系统配对成功，链路按 bond 加密 |
| `unpaired` | 配对被拒绝后仅回退一次非加密连接；正式固件会拒绝数据写入 |
| `disabled` | `TransportConfig(pair=False)`，用于旧原型设备 |
| `unsupported` | 当前 Bleak 版本不支持构造参数配对 |
| `unknown` | 尚未完成一次连接 |

Bridge 启动时可用环境变量 `NIVEA_BLE_PAIR=0` 关闭系统配对，仅用于兼容旧原型设备。若固件重刷或擦除后 Windows 保留过期 bond，请在“设置 → 蓝牙和其他设备”中移除 `Nivea-Ink` 后重试，Bridge 会重新配对。配对失败时 `send()` 会给出同一条恢复提示。

## 正式 Bridge 集成

Bridge 启动后由 `ble_publisher.py` 连接设备并发送现有真实采集 Store 的快照（Codex、Music、Weather、News、Calendar）。正式模式使用 `--transport ble`；HTTP/LAN 仅作为旧固件回退，BLE 模式的本机 HTTP 只用于 Simulator/诊断。固件广播名称为 `Nivea-Ink`；服务和分包 UUID 保持 BLE-POC-01 的定义。设备额外提供只读的日历请求特征 `4e495645-4100-4000-8000-000000000004`，Bridge 读取请求后发送对应真实范围结果。

Publisher 只发送内容变化的 payload，断线重连后强制补发全部最新快照；连接、pairing/MTU、发送状态/时间和错误均写入日志。生产启动不使用 Demo 数据；`verify_live_sources.py` 可在不连接 H716 的情况下用真实数据源验证七类数据是否到达 Publisher。

日历请求特征读取会容忍旧固件写入的尾部 NUL 填充（仅剥离末尾连续 NUL），但空数据、正文内 NUL、非法 JSON 和非对象根值仍会被拒绝。BLE-FIX-01 已在固件端改为按 `strlen` 写入，Bridge 的剥离仅作为兼容旧固件的防御措施。

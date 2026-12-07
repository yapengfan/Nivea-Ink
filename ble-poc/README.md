# BLE-POC-01 — Nivea Ink 蓝牙通信原型

独立于正式固件（`firmware/nivea`）与正式 Bridge（`bridge/Bridge`）的最小可运行 BLE 通信原型（分支：`ble-poc`）。

## 目录结构

- `ble-poc/firmware/`：H716（ESP32-S3）NimBLE GATT Server 原型固件
  - `src/ble_protocol.h`：自定义 GATT UUID 与 16 字节应用层分包头定义
  - `src/main.cpp`：BLE 广播、分包重组、CRC32 校验、RapidJSON 解析、串口输出与 ACK 通知
- `ble-poc/client/`：Windows Python Bleak 测试客户端
  - `ble_poc_client.py`：设备扫描、连接、分包发送、ACK 接收及断线重连测试
  - `requirements.txt`：Python 依赖（`bleak`、`pyserial`）

## 通信协议摘要

- 设备名称：`Nivea-Ink-POC`
- Service UUID：`4e495645-4100-4000-8000-000000000001`
- RX Characteristic（Write / Write Without Response）：`4e495645-4100-4000-8000-000000000002`
- ACK Characteristic（Notify / Read）：`4e495645-4100-4000-8000-000000000003`
- 分包帧格式（小端 16 字节头 + UTF-8 JSON 分片）：
  - `magic` (2B): `"NI"`
  - `msg_id` (uint16)
  - `chunk_idx` (uint16, 0-based)
  - `chunk_total` (uint16)
  - `total_len` (uint32)
  - `crc32` (uint32, 完整 JSON 字节的 IEEE CRC32)

## 运行步骤

### 1. 编译并烧录 H716 固件

```powershell
pio run -d ble-poc/firmware -e ble-poc-h716 -t upload --upload-port COM4
pio device monitor -d ble-poc/firmware -p COM4 -b 115200
```

（若 `pio` 不在 PATH，可使用 `$env:USERPROFILE\.platformio\penv\Scripts\pio.exe`。）

### 2. 安装 Windows 客户端依赖

```powershell
python -m pip install -r ble-poc/client/requirements.txt
```

### 3. 运行测试客户端

运行完整原型验收流程（单包 JSON + 多包分片 JSON + 断线重连后发送）：

```powershell
python ble-poc/client/ble_poc_client.py
```

发送指定 JSON 文件或自定义分片大小：

```powershell
python ble-poc/client/ble_poc_client.py --file bridge/Bridge/protocol/examples/codex.feed.json --chunk-size 160
```

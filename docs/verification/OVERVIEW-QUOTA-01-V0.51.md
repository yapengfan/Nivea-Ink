# OVERVIEW-QUOTA-01 · V0.51 周额度实机验收

2026-12-27 · H716 V2.4 · [完整基线](../baselines/Nivea-Ink-Project-Baseline-v0.51.md) · [V0.50 原记录](UI-CLEAN-01-DEVICE-01.md)

**验收通过。** 用户在已刷写的 H716 上确认「周额度和倒计时显示正常」。以下记录汇总已完成的主机检查、设备刷写、重连观察和用户反馈。合并归档阶段未重复构建、刷写或测试。

## 版本与范围

| 项目 | 标识 |
| --- | --- |
| 起点 | V0.50 `dbca4fd813fa90279a0e526a03454ac315630918` |
| 实际固件 | [overview-quota-01 · c85755d](https://github.com/yapengfan/Nivea-Ink/commit/c85755d9c19302e522f5b40fc62557bba917219d)，固件目录树 `19b85401aee23e9c3255cfebe271a2cbf3a11d64` |
| 合并 | [main · 7a3b594](https://github.com/yapengfan/Nivea-Ink/commit/7a3b59460ddfd693a3765e914e11d61109a350ff)，合并时的代码树与候选一致 |
| 设备标识 | 源码沿用 `UI-CLEAN-01`。区分两版时核对应用和读回摘要 |
| 其他组件 | Windows BLE Bridge 0.1.14、Android 0.2.1、V1.0 数据协议及原配对保持不变 |

## 额度判断

[Projection::updateReset](../../firmware/nivea/src/sync_view.cpp) 根据报文中的两个窗口选择数据，[overview 与 resetPanel](../../firmware/nivea/src/pages.cpp) 绘制结果。五小时余额和重置时间都为空，且周余额是数字时，放大周余额，使用周重置的 UTC+8 月日、时分和剩余时间。该规则不依赖订阅名称。

收到五小时窗口后自动恢复双窗口。五小时余额为零仍然有效，仅缺重置时间时不会借用另一个窗口。时钟不可信、数据已过期或当前窗口缺少重置时间时保持不可用。倒计时结束等待新的同步数据。额度与 Token 用量各自独立。

## 已有证据

| 证据 | 已确认范围 |
| --- | --- |
| 主机渲染 | 五组通过，10 张 960 × 540 灰阶预览。覆盖双窗口与周窗口切换、0% 与 100%、时区跨年、24 小时边界、过期、缺失重置、无效 RTC 和到期等待。额度区及重置区外图像保持一致。局部重绘与全帧目标一致。 |
| 镜像 | 采用自动电源管理构建。app0 为 `0x10000` 起的 `0x640000` 字节，应用较 V0.50 增加 560 B，按应用长度余 711,152 B。 |
| 现场写入 | 初次串口无下载响应，未写入。重接后确认活动槽并备份。仅写入 `0x10000–0x5A2FFF`。写前与写后首次启动前核对 Bootloader、分区表、NVS、OTA 元数据摘要一致。 |
| 完整读回 | 5,842,448 B 应用与原 BIN 相同，另有 2,544 B 对齐填充和 708,608 B 保留尾部。6,553,600 B 整槽与预期逐字节相同。 |
| 启动与通信 | Overview 首屏完成，BLE 使用原绑定加密重连，MTU 517，电脑补发 10 条消息。`codex.quota` 为 `live`。同期 NEWS 的部分来源失败按原记录保留。 |
| 实屏 | 用户确认工作概览的周额度与倒计时显示正常。未读取用户账户原始额度。日志可见局刷，但未独立归因到周倒计时。 |

原始主机记录止于软件检查，设备记录止于用户确认之前。以上实屏反馈补足最后一步，未将所有边界样例视为实屏逐项验收。手机普通版保留既有配置和授权，分身内重复安装的应用已单独移除。

## 本机归档与回退

归档根为 `D:/Codex/Nivea-Ink/archive/outputs/Nivea-Ink-V0.51/`。`archive/outputs/OVERVIEW-QUOTA-01/` 保存主机报告、日志和预览。下表文件位于 `archive/outputs/OVERVIEW-QUOTA-01-DEVICE-01/`，ELF 与 MAP 位于子目录 `symbols/`。`archive/source/Nivea-Ink-V0.51-source.zip` 另存包含本版文档的主线源码。

| 文件 | 字节 | SHA-256 |
| --- | ---: | --- |
| `H716-OVERVIEW-QUOTA-01-app.bin` | 5,842,448 | `6fff66f2c217ffb0a2b76970dbfb4c2dd013bd133653ad0e61fe35f9f6bd96ce` |
| `OVERVIEW-QUOTA-01-firmware-source.zip` | 24,726,106 | `0b0547075205247d6e3f916b4861d6287781486c1437bdfcf1e92c1eee8274de` |
| `nivea_pm.elf` | 28,143,672 | `bb5aa240268c009438ad53804463cdcd3958d77b4fba93a85995d19cccb51396` |
| `nivea_pm.map` | 11,737,903 | `07b964e356d764a46df62b9367326b9f2a96e965eb4e7ca19529ebd38908bbd5` |
| `final-app0.bin` | 6,553,600 | `7dbd8dd8d2dc3eb1fd4da3868c734f1a30da84269d3acf223b3ac8c29483667f` |
| `original-app.bin` | 5,841,888 | `00723d29c32e86c2b6b75e0bcea4150f3598cf1ed85dfbc660ea58648d0fdf0c` |
| `original-app0.bin` | 6,553,600 | `3f4f25e17b50780ad06d812434d137ccaf5b4993459b05f0245c744436629555` |

刷前 `original-app0.bin` 与 V0.50 原始验收整槽读回相同，`original-app.bin` 与 V0.50 应用相同。回退前另行获准，按设备目录 `ROLLBACK.md` 复核设备、映像、活动槽和现状备份，仅允许恢复对应的 app0 范围。分区表和 OTA 副本仅用于身份核对。本次未执行回退。

保留 V0.50 及更早基线和归档。GitHub 仅保存工程源码、文档和验收摘要。固件、原始日志和读回材料保留在本机。

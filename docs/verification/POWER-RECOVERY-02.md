# POWER-RECOVERY-02 · 低电保护复检间隔

2026-12-26 · H716 V2.4 · [固件 74e6ef9](https://github.com/yapengfan/Nivea-Ink/commit/74e6ef903a965b295267afe5e099bd788806ae4a) · 基于 [V0.47](../baselines/Nivea-Ink-Project-Baseline-v0.47.md) 的 `c050a49`

用户观察到屏幕停在 5%，接上 USB 后按 RST 恢复。RST 后启动电压为 3670 mV，复位前是否已到复检时间未知。不能由留屏和灯色判定已经完全失电或停止充电。

## 唤醒时序

| 条件 | V0.47 原版 | POWER-RECOVERY-02 |
| --- | --- | --- |
| 手动关机 | 不设定时器 | 不变，GPIO21 唤醒 |
| 常规低压保护首次复检 | 2 分钟 | 2 分钟 |
| 后续复检 | 5、15、30 分钟，此后每 30 分钟 | 每 5 分钟 |
| ≤ 3200 mV 或保护中无效读数进入末级退避 | 30 分钟 | 5 分钟 |

[仅调整复检时间](../../firmware/nivea/src/power_recovery.h)。连续三组有效读数 ≤ 3450 mV 进入保护，低压恢复时连续三组 ≥ 3600 mV 才放行。按键提前复检、手动关机、正常采样与显示、BLE 和 Bridge 均沿用原机制。

**5 分钟是低电深睡定时器的最长设定间隔。** 插线本身没有新增唤醒信号。电压不足时仍会再次入睡，完全断电时定时器无法工作。未接电时，持续保护阶段的定时检查会比前版更频繁，额外耗电尚未测量。

## 本次证据

- `energy`、`pm_mock`、`sleep_guard` 三组定向主机检查通过。覆盖复检时间上限、无效采样、原阈值和回弹、手动关机定时器清理、GPIO21 消抖与唤醒保护。
- H716 独立 Auto-PM 构建通过，沿用前版 SDK 配置及分区表。应用 5,834,464 B，app0 余 719,136 B。构建归档与源码提交的复检文件一致。
- 刷写前新备份与上一版实机整槽逐字节一致。仅编程 app0 的 `0x10000–0x5A0FFF`，完整读回 6,553,600 B 与预期一致。核对 Bootloader、分区表、NVS 和 OTA 元数据，写入前后摘要一致。
- 刷写后启动采样 3856 mV，GT911 就绪，RTC 有效，Overview 完成刷新。原 Bridge 自动回连，沿用配对，MTU 517，补发 10 条消息。仅做启动观察，无新增目视验收。
- **真实低电量耗尽后接电恢复仍待自然场景验证。** 未重做 [POWER-RECOVERY-01 的受控低压实验](POWER-RECOVERY-01.md)，也未人为耗尽电池。

## 本机维护材料

| 文件 | SHA-256 |
| --- | --- |
| `firmware/H716-POWER-RECOVERY-02.bin` | `e63df67a948772c06262915cc6693cbcf158ce601de562fc694188caead42c2e` |
| `device/final-app0.bin` | `a0a4439ca5fc51cfbff0512c86c409bccb6792cc3ed7c20e7132d09b4159ce08` |
| `device/original-app0.bin` | `789395e9593e73f5aefea6940e49304d0db35ef85c917bcc3d9ca74342b5a718` |

本次归档为 `PR02/artifacts/`，原版回退目标为 `8bde784`。恢复前按本次归档中的 `ROLLBACK.md` 核对设备、活动槽及备份。保留 PR01 的原始回退链。

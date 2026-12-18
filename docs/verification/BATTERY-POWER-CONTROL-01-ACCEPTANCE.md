# BATTERY-01 与 POWER-CONTROL-01 实机验收

V0.44 归档日期 2026-12-18。H716 V2.4，分支 battery-power-control-01，固件源码 832db56d07df755dc3ee9511f96d82f8c4d10d60。

用户确认通过 COM4 写入 app0（0x10000），写入和读回均为 5,863,536 B。完整应用读回与候选 SHA-256 一致。本次仅复核归档文件及原清单，未重新读板、刷写或测试。

```text
98e3b6f3e10ca7a35f6dc0e4d4c10caa5645ecc45e2f1edb6b57a2b779d665f5  H716-BATTERY-POWER-CONTROL-01-app.bin
```

| 验收项 | 用户实机结论 |
|---|---|
| BATTERY-01 电量显示、电池独立供电、Hardware 详情 | PASS |
| POWER-CONTROL-01 短按切换、长按关机、屏幕保持、按键唤醒 | PASS |
| BLE 重连、重复开关机、睡眠期间充电功能 | PASS |

本机归档位于 outputs/BATTERY-POWER-CONTROL-01-accepted/。Verification.md 为原候选记录，SHA256SUMS.txt 对应应用镜像。镜像不含其他分区。

电压精度、实际充电电流、整板各模式功耗、续航及外壳组装待完成。睡眠期间充电功能正常不能推算充电电流或续航。

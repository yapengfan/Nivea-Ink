# BATTERY-01 / POWER-CONTROL-01

开发基线为 V0.43，main 32e3eb5。候选仅针对 T5-4.7-S3 H716，用户提供的电池标称 3.7 V / 1000 mAh。采用电压估算，容量信息只用于展示。

## 电路及实现

- [LILYGO T5-4.7-Plus 原理图](https://github.com/Xinyuan-LilyGO/LilyGo-EPD47/blob/master/schematic/T5-4.7-Plus.pdf) 的 U7 将 BAT_ADC 接到 IO14。ADC 图块中 VBAT 经两只等值 100 kΩ 电阻分压，软件按 2 倍还原。U9 HX6610S 由 VBUS 供电，BAT 接 VBAT，充电路径独立于 CPU。图中未能单独核定用户 V2.4 批次的所有元件与料号。
- [厂商 demo](https://github.com/Xinyuan-LilyGO/LilyGo-EPD47/blob/master/examples/demo/demo.ino) 的 S3 分支使用 ADC2、12 bit、旧称 11 dB 的最大衰减档和 2 倍分压；示例在绘图前用 epd_poweron 开电。上图 ADC 分压直接接 VBAT，本实现让屏幕保持静止，以板上实测确认此工作条件。当前 SDK 的 ADC_ATTEN_DB_12 与已弃用的 ADC_ATTEN_DB_11 同值。采用 ADC2 通道 3、eFuse TP_FIT 校准、舍弃首读、11 次去两端各 2 次再求均值。缺校准、ADC 失败、饱和、剩余样本跨度超过 40 mV 或还原值超出 2.50–4.35 V 时标为不可用。
- 开机采样，此后默认 60 秒。同步刷新结束后避开 1.5 秒。单节 4.2 V 锂聚合物近似静置曲线分段插值，3.20/3.45/3.70/4.20 V 分别对应 0/5/20/100%。USB 供电、负载、温度及电芯差异会引入偏差。无法仅凭电压判定充电状态、电芯是否存在或续航。
- 相对上次呈现值变化至少 2 个百分点、有效性或告警档位改变时发起请求。20% 及以下显示 !，5% 及以下显示 !!。无自动关机。13 页共享黑白状态栏，Hardware 下滚可看估算、电压、标称参数和状态。保留原局刷预算、故障恢复及必要全刷。

## 按键和休眠

IO21 低有效。中断记录边沿，用静态队列跨越同步屏幕刷新。35 ms 消抖，短按松手切栏目，约 2 秒长按请求关机。刷屏中的按键在当前波形完成后处理。开机和唤醒均等稳定释放后接受下一次按键。关机前配置 EXT0 低电平唤醒，保存 Focus 检查点，停止 NimBLE，保持绑定，关闭面板电源，稳定释放 80 ms 后进入 Deep Sleep。唤醒源或必要检查点保存失败则取消关机。屏幕保留最后一帧，睡眠期间不主动重绘。

[ESP-IDF 深睡与 EXT0](https://docs.espressif.com/projects/esp-idf/en/v4.4.7/esp32s3/api-reference/system/sleep_modes.html) 唤醒走正常启动，释放 RTC GPIO 复用，读取缓存和 RTC，恢复 Focus，采样电池并重新广播。运行中的 Focus 按既有掉电规则计入有效 RTC 经过时间，暂停保持暂停；RTC 无效或倒退走 Recovery。睡眠期间没有计时提醒唤醒。Deep Sleep 仍有整板静态耗电。

## 验证边界

主机检查使用 checks/host.cmd 和 checks/focus.cmd。覆盖曲线、异常、阈值和时间回绕，按键消抖、长短按、按住唤醒与稳定释放，13 页黑白差分与 Hardware 滚动详情，Focus 检查点恢复与写入失败。相关检查不代表硬件通过。

以下为候选阶段的原计划，实际完成范围以[正式验收记录](verification/BATTERY-POWER-CONTROL-01-ACCEPTANCE.md)为准。

原计划包括用万用表比对电池端电压与 GPIO14 还原值，在 USB 连接和断开时检查采样及低电量显示，验证 IO21 深睡进入与再次唤醒、整屏保持、BLE 回连、Focus 恢复和局刷残影。用电流表在电池侧、USB 断开时分别测 ACTIVE、CONNECTED_IDLE、Deep Sleep 和刷新电流；接回 USB 后核实睡眠中是否有实际充电电流。外壳散热与长期续航待实测。

# Nivea 音乐直连 · ANDROID-MUSIC-01

在 Android 12 及以上的手机上把当前曲名、歌手、播放器和播放状态发给 H716。音乐仍由手机播放。手机通过蓝牙低功耗连接直接写入设备，电脑关机时也可发起连接。应用不连接 Windows 服务，也不需要互联网。

配套 H716 接收端已存在于 V0.48。可以先用现有固件，UI-BEAUTY-06 仅改善页面显示。[V0.49 实机记录](../docs/verification/UI-NAV-ANDROID-V0.49.md)确认 Galaxy S23 Ultra 与 NAV-LOOP-01 固件配对、切歌、暂停恢复、短时锁屏及交回电脑成功。长期后台同步仍待观察。

## 首次连接

1. 保持板子开启、手机蓝牙打开，让电脑先与 H716 断开，例如在电脑关机后操作。不要删除原有配对。当前固件一次服务一个中心设备。
2. 在手机上打开本地试用版，允许「附近的设备」。按应用指引进入「通知使用权」，仅在确认来源可信后授权「Nivea 音乐直连 · 媒体会话」。[Android 系统限制说明](https://support.google.com/android/answer/12623953?hl=zh-Hans)
3. 点「查找 H716」，从列表中选自己的设备，核对地址末四位，完成系统配对。周围有多个同名设备且无法确认时先取消。应用不会自动与信号最强的设备配对。
4. 点「开始同步」，再用播放器播放音乐。Android 13 起可选择是否允许应用显示前台通知，此项与读取媒体会话的授权分开。连接在实际有播放时建立，无需保持应用界面可见。
5. 手机出现「H716 已回执」表示接收端已校验并入队。请到 WORK → Music 看曲名和播放状态。旧版 Connections 的手机栏不能用来判断连接是否成功。UI-BEAUTY-06 的手机快照也不表示连接仍在持续。
6. 让电脑重新接管时，从应用或常驻通知点「停止同步」。切回电脑不需要解除手机或电脑配对。手机应用不主动断开 Windows 连接，电脑尚在连接时两端不会同时同步。

## 使用边界与隐私

- [Android 媒体会话](https://developer.android.com/reference/android/media/session/MediaSessionManager)依赖系统授予通知监听资格。这是范围较大的系统权限。此应用的 [MediaAccess](app/src/main/java/ink/nivea/music/MediaAccess.java) 只用于取得资格，不枚举通知、不处理通知正文，清单排除了各类通知。可在系统设置里撤回授权。[系统接口说明](https://developer.android.com/reference/android/service/notification/NotificationListenerService)
- 仅接收播放器通过系统提供的标题、艺人、播放状态等元数据。没有录音、文件浏览、网络权限，不控制播放，不转发封面、音频、播放进度或歌词。视频、播客也可能提供符合条件的活跃会话。没有可用标题时不推送虚构曲目，歌手缺失显示「—」，无法识别播放器时显示 Android。
- 本应用只保存目标蓝牙地址和通知请求标记。不会在本地文件或日志中保存播放历史。Android 系统单独管理配对和授权，偏好不参与备份或换机迁移。设备侧沿用原有缓存。停止同步后若链路已断，上一首可能留在墨水屏上，直到缓存状态更新。
- 应用以已配对的 H716 和现有加密特征为前提。固件采用 LE Secure Connections、Bonding 和 Just Works，没有数字核对式身份认证，首次配对应在可信环境下完成。系统后台限制、休眠及应用被终止可能中断同步。未注册开机自启动，进程结束后需重新点「开始同步」。[Android 后台蓝牙指引](https://developer.android.com/develop/connectivity/bluetooth/ble/background)
- 若收到回执却没有当前曲名，核对两端的时钟和播放器系统媒体栏。H716 不接受比自身时间超前超过两分钟的数据，也会拒绝同来源的旧包。电脑和手机保留独立快照，活动且正在播放的来源优先，同级时较新的优先。

## 数据路径

- `DevicePicker` 只在用户发起时扫描 12 秒。候选取广播服务 UUID、名称 Nivea-Ink 或已配对同名设备。保存的是用户所选设备。配对后还须核对 GATT 服务、写特征、回执读与通知、请求读特征，并成功读取固件的加密回执特征。
- `Playback` 监听系统活动会话，优先正在播放的会话，同状态按系统优先级。220 ms 合并短时变化。只处理有标题的播放、暂停及无有效会话时的停止。不把逐秒进度作为变化。
- `Outbox` 仅保留正在发送的消息和最新状态。播放时约每 35 秒刷新一次，早于固件音乐 60 秒的时效门限。暂停后约 45 秒、停止播放后约 5 秒释放，重新播放时接回。手动停止尽力发送停止状态，最多等 2.5 秒。异常重连采用 4 至 60 秒退避，重建连接不复用上一次的回执。
- `MusicPacket` 输出 V1 的 `music.current`、`source=phone`、UTC 时间戳和标准数据字段。停止时 `track=null`。NI 帧头 16 B、小端、整条消息 CRC32。MTU 至少 128，单片正文上限为 `min(MTU-3, 512)-16`。分片串行有响应写入，消息 ID、类型、片数、总长度和 CRC 必须匹配。漏掉回执通知时再主动读一次。[BluetoothGatt 说明](https://developer.android.com/reference/android/bluetooth/BluetoothGatt)
- 固件路径在 `firmware/nivea/src` 的 `ble_protocol.h`、`ble_server.cpp`、`bridge_client.cpp::receiveBle`、`receiver.cpp::accept/music`、`sync_view.cpp` 和 `pages.cpp`。本应用不发送 Windows 的其他数据。其他来源将来可复用蓝牙连接与分片机制，但需要先核对相应模块的权限、来源白名单、时效和冲突规则。

## 构建与回归

使用 Android SDK 36、JDK 21、Android Gradle Plugin 8.13.2 和 Gradle 8.13。SDK 由 ANDROID_HOME 或本机 local.properties 指定。Wrapper 已固定 [Gradle 发行包校验值](https://gradle.org/release-checksums/)。在 android 目录运行以下命令。

```powershell
.\gradlew.bat --no-daemon :app:assemblePilot :app:testPilotUnitTest :app:lintPilot
```

试用包位于 `app/build/outputs/apk/pilot/app-pilot.apk`，关闭调试，使用本地测试签名。没有附带私钥，不可作正式商店分发签名。自己重新构建后的签名可能不同。应用运行时仅使用 Android SDK，JUnit 与 org.json 为测试依赖。

需要复核固件兼容性时，将同版本的 firmware 与 android 放在同一目录之下。在已配置 MSVC 的 x64 开发人员终端运行下列命令。命令只在输出目录生成主机测试程序和 960 × 540 PGM。

```bat
checks\h716.cmd "%TEMP%\nivea-music-interop"
```

Android 单元测试写出分片样本。C++ 程序校验分片、CRC、真实固件协议校验器、音乐接收、来源选择、时间边界和页面绘制。还可用 `h716-music.exe --captured <样本目录> <消息ID> ...` 回放已记录的合成样本。每个 test-ID.bin 包含多组大端两字节长度和原始 NI 写入数据。测试不访问电脑蓝牙、生产配置或真实日常媒体记录。

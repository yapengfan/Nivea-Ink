# Nivea Ink 直连 · Android 0.2.1

在 Android 12 或更高版本上，把自己选择的数据直接发给 H716。手机作为蓝牙发送端，可以在电脑关机时工作。公开数据需要手机联网。只提供音乐、天气、新闻、GitHub 和日程五项独立来源。Codex 额度仍由电脑 Bridge 提供，手机没有导入、转发或更新额度的入口。

[原音乐版实机记录](../docs/verification/UI-NAV-ANDROID-V0.49.md) · [0.2.0 历史验证](../docs/verification/ANDROID-DATA-01.md) · [0.2.1 集成实机记录](../docs/verification/UI-CLEAN-01-DEVICE-01.md)

## 开始使用

1. 原音乐版与本候选包同包名、同本机试用签名，使用覆盖安装。保留原蓝牙目标和系统授权。更新后默认只开启音乐，其它来源逐项选择。
2. 点数据行可配置、预览或停用。只有音乐需要通知使用权。只想同步天气或日程，可以停用音乐。日程还需授予日历读取权限并选定一个可见日历。
3. 连接前让电脑释放 H716。点「查找 H716」，核对设备和系统配对提示后点「开始同步」。已配对时可直接开始。不要选择不认识的同名设备。
4. 同步时可点开各行查看数据和最近回执。回执指校验通过并排入设备接收队列，数据仍要经过设备来源、时效和页面规则检查。要变更来源或把连接交还电脑，请先在应用或通知里点「停止同步」。

## 来源及使用边界

| 来源 | 正常间隔 | 手机可提供的内容 |
|---|---|---|
| 音乐 | 20 秒采样，15 秒发布检查 | 系统媒体会话中的曲名、艺人、来源和播放状态。手机本身可以立即显示新的播放器信息，屏幕等待采样及发布。 |
| 天气 | 15 分钟 | 使用 [Open-Meteo 城市查询](https://open-meteo.com/en/docs/geocoding-api) 手动选城市，读取[实况与五日预报](https://open-meteo.com/en/docs)。设备设为固定城市时需与设备的地点名称一致。 |
| 新闻 | 45 分钟 | 可选 BBC World、BBC 中文、BBC Technology、Guardian、AP 经 Flipboard、Nature。也可手动指定公开 RSS 文件作为缓存。新闻最多 20 条、32 KiB，同一出版方最多 8 条。来源有网络限制时保留失败提示。 |
| GitHub | 15 分钟 | 按[公开用户名](https://docs.github.com/en/rest/repos/repos#list-repositories-for-a-user)读取最近推送的公开仓库，最多一个 100 项响应，显示 8 项。满页时不冒充完整汇总。未请求私有仓库、提交和 Release 详情。 |
| 日程 | 今日 5 分钟，月历可见时按需 | 按 [CalendarContract.Instances](https://developer.android.com/identity/providers/calendar-provider) 展开已选日历。按北京时间投影今日、下一项和 42 格日历。所选日期每次最多返回 3 项，可翻页。全天按日期、结束日排他。 |

GitHub 和日程直连需配套候选固件。设备原有日历功能应已启用。旧版未声明相应能力时，手机显示「仅预览」，不会抢占电脑来源。新固件会将手机 GitHub 和日程暂存在 RAM，连接结束后恢复电脑视图。气象与新闻继续使用设备已有的来源校验、缓存和过期策略。手机不会更改电脑配置。

## 在手机上更换来源

停止同步，点对应行，再点「更换」。天气支持按城市名或拼音搜索并选择城市，无需手机定位权限。GitHub 支持输入任意公开用户名，显示该用户最近更新的公开仓库，不支持单独勾选仓库或访问私有仓库。新闻可增减内置来源。日程只读一个由你选择的可见日历。变更后点「开始同步」。

## 传输和权限

- 音乐仅取媒体会话元数据，不录音或发送歌词、封面、进度及通知正文。视频和播客也可能发布媒体会话。没有可用曲名时不虚构曲目。
- 网络只用于选定的公开接口，使用 HTTPS，限制请求域名、大小和超时。日程和音乐不会发往这些网站。只读取已选择的可见日历，不写入日程。同步会把标题与时间显示在墨水屏上，断开连接也不能立即抹去已显示的画面。
- 同一时间只执行一个蓝牙操作。保留加密读、系统绑定、MTU 分片、CRC、回执、4～60 秒退避及连接恢复补发。周期采用 Android 普通后台调度，系统休眠可能延后。没有常驻唤醒锁。
- 仅选音乐时，暂停或停止后为正常发送留出一个窗口，约 45 秒后释放连接。选了其它来源时，停止播放不会中断这些来源。明确停止同步时尽力发送结束状态，最多等 2.5 秒。握手和结束连接不受正常采样周期限制。
- 同一首歌的同一份样本只发送一次。新样本同一分钟且距已确认样本不足 35 秒时抑制心跳。过分钟保留保鲜机会。电子纸仍按原有合并窗口和最终像素决定是否物理刷新。

## 构建和复核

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

在仓库根目录运行 `py -3.12 -B android/checks/desktop_parity.py`，核对 Windows 发布器与手机发包时间轴和月历请求读取。为测试提供 `INK_PUBLIC_FIXTURES` 时，从该目录读取公开响应 weather.dat、github.dat、guardian-world.dat 及 ap-top.dat。使用 `h716-music.exe --mobile-capture <目录> <消息ID> ...` 可回放兼容本版的受控样本及分页数据。回放使用虚拟接收端记录的 NI 帧，不需要接入用户手机。

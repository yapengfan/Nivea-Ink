# 发布件与交付身份索引

## V0.51 · 2026-12-27 · Overview 周额度自动适配

[合并点 7a3b594](https://github.com/yapengfan/Nivea-Ink/commit/7a3b59460ddfd693a3765e914e11d61109a350ff) · [完整基线](baselines/Nivea-Ink-Project-Baseline-v0.51.md) · [实机验收与回退](verification/OVERVIEW-QUOTA-01-V0.51.md)

`overview-quota-01` 的 `c85755d` 已部署。用户确认周额度与倒计时正常。五小时窗口有数据时保持双窗口布局。设备文字仍为 `UI-CLEAN-01`，请按下列镜像摘要区分版本。Android 0.2.1、Windows BLE Bridge 0.1.14 和 V1.0 协议保持不变。

| 原始交付件 | 字节 | SHA-256 |
| --- | ---: | --- |
| `H716-OVERVIEW-QUOTA-01-app.bin` | 5,842,448 | `6fff66f2c217ffb0a2b76970dbfb4c2dd013bd133653ad0e61fe35f9f6bd96ce` |
| `OVERVIEW-QUOTA-01-firmware-source.zip` | 24,726,106 | `0b0547075205247d6e3f916b4861d6287781486c1437bdfcf1e92c1eee8274de` |

本机 `Nivea-Ink-V0.51` 归档包含已部署固件及构建源码、主线源码快照、完整 app0 读回、V0.50 回退副本及校验清单。沿用既有测试和刷写记录。本次未新建公开二进制 Release。

## V0.50 · 2026-12-27 · UI 精简与 Android 五项独立直连

[合并点 ba9bb6c](https://github.com/yapengfan/Nivea-Ink/commit/ba9bb6ca34cb0f405f8a02c6d6fb2104f31f0531) · [完整基线](baselines/Nivea-Ink-Project-Baseline-v0.50.md) · [设备验收与回退](verification/UI-CLEAN-01-DEVICE-01.md) · [Android 说明](../android/README.md)

H716 使用 `63eddfc`，Android 0.2.1 使用 `7e715df`，实机记录为 `49e457d`。0.2.0 六来源试验包未部署。保留 V0.49 的 Windows Bridge 0.1.14、原配对和登录任务。GitHub 主线包含源码及验收摘要，本机另存镜像、试用 APK、读回、原始记录和源码快照。此次不另发公开二进制 Release。

| 原始交付件 | 字节 | SHA-256 |
| --- | ---: | --- |
| `H716-UI-CLEAN-01-app.bin` | 5,841,888 | `00723d29c32e86c2b6b75e0bcea4150f3598cf1ed85dfbc660ea58648d0fdf0c` |
| `Nivea-Ink-Android-0.2.1.apk` | 148,376 | `8becc9aa47c729703bef392f43d14736785484d8605e8868093474c3822de02c` |
| `Nivea-Ink-UI-CLEAN-01-source.zip` | 26,410,622 | `7bf829147bc931f162ba3bd1af53c8a03bc265ff84e49d32add7820fb47591ff` |
| `Nivea-Ink-Android-0.2.1-H716-source.zip` | 26,426,909 | `74a41be3a88a7bdfcd265d826fce7b547eecaf2728a838f43d18e0e6c57ef3de` |

前一份源码包用于追溯固件。后一份为集成验收时的完整源码。`Nivea-Ink-V0.50-source.zip` 另含正式基线和索引，其摘要随本地归档保存。

## V0.49 · 2026-12-27 · 13 页视觉、循环导航与手机音乐直连

[集成代码 de5029b](https://github.com/yapengfan/Nivea-Ink/commit/de5029b5666942df2e68ee0f87c2231dfc31fca3) · [完整基线](baselines/Nivea-Ink-Project-Baseline-v0.49.md) · [实机验收与回退](verification/UI-NAV-ANDROID-V0.49.md) · [Android 0.1.0 说明](https://github.com/yapengfan/Nivea-Ink/blob/3c9840046c70633993d828a25708f1395df78cd6/android/README.md)

H716 已部署 `1df4f14`，包含 `15d06b7` 的八页排版更新。Android `e8a4186` 已在 Galaxy S23 Ultra 上试用。Windows Bridge 0.1.14 沿用原部署。下列为原始交付件的身份清单，试用包、镜像、设备备份和原始日志仅在本机归档。本次不另建公开二进制 Release。

| 本地归档文件 | 字节 | SHA-256 |
| --- | ---: | --- |
| `H716-NAV-LOOP-01.bin` | 5,839,472 | `fc7721b2bc169ce27cadc8e4b33dff62097c37fd3462424b952789cfbba95d75` |
| `Nivea-Ink-Android-Music-01.apk` | 69,444 | `2366da5bb808f9ca050fed650f8d5405078e683f8927b38e4f9c99e2a9ff1520` |
| `H716-UI-BEAUTY-06.bin` | 5,839,408 | `eb2305eaf26c899a78932752ebb6225f7f640755f90fdc9fb4fcf335c2b8feeb` |
| `H716-NAV-LOOP-01-source.zip` | 24,719,091 | `ac8100ed33ad6a6759de4641eb45dafb1e2458a94a58a31946ac8b7bc86c8454` |
| `H716-UI-BEAUTY-06-source.zip` | 24,718,605 | `f43244aec453328f808193b9fe85ef8be19fa93c4d6b2b3511c209d686ac8728` |
| `Android-Music-01-source.zip` | 82,020 | `27e727b53cbfb7e65ec45dbfb21c2e10b4173ac4da54bd72517040a1f1b0a44d` |

## V0.48 · 2026-12-26 · 低电保护复检间隔

[代码合并点 16265f3](https://github.com/yapengfan/Nivea-Ink/commit/16265f34dce17fa7e4b31e6b72cdc54c324534e4) · [完整基线](baselines/Nivea-Ink-Project-Baseline-v0.48.md) · [验收范围与回退](verification/POWER-RECOVERY-02.md)

H716 应用对应 `74e6ef9`。低电保护首次常规复检仍为 2 分钟，后续每 5 分钟复检。保留原保护阈值、手动关机和按键唤醒。本版沿用原 Bridge。三组定向回归、构建、整槽读回和启动观察通过。真实低电量耗尽后的充电恢复待验证。

以下摘要来自本机 `PR02/artifacts/SHA256SUMS.txt`。本次只更新主线文档，没有另发 GitHub Release。

| 文件 | 用途 | SHA-256 |
| --- | --- | --- |
| `H716-POWER-RECOVERY-02-source.zip` | `74e6ef9` 的固件源码 | `b8194e26713fcaeddd524ff320c9c3f46d15ec4a1f1bde9dd63bc8aa3eebe2d8` |
| `firmware/H716-POWER-RECOVERY-02.bin` | 5,834,464 B 已部署应用 | `e63df67a948772c06262915cc6693cbcf158ce601de562fc694188caead42c2e` |
| `device/final-app0.bin` | 6,553,600 B 最终整槽读回 | `a0a4439ca5fc51cfbff0512c86c409bccb6792cc3ed7c20e7132d09b4159ce08` |
| `device/original-app0.bin` | 6,553,600 B 直接回退至 V0.47 的 `8bde784` | `789395e9593e73f5aefea6940e49304d0db35ef85c917bcc3d9ca74342b5a718` |

---

## V0.47 · 2026-12-25 · 低电保护与恢复

[代码合并点 76cb033](https://github.com/yapengfan/Nivea-Ink/commit/76cb0331d59752d56774220018e611aa06580088) · [完整基线](baselines/Nivea-Ink-Project-Baseline-v0.47.md) · [验收范围与回退](verification/POWER-RECOVERY-01.md)

H716 应用对应 `8bde784`。Bridge 主线保留 `c144b2f` 的 GitHub 首次采集重试，本次未更换 Bridge。受控低压恢复通过，真实低电量耗尽后的充电恢复待验证。以下为原专项的本机维护材料，本次没有另发 GitHub Release。

| 文件 | 用途 | SHA-256 |
| --- | --- | --- |
| `H716-POWER-RECOVERY-01-source.zip` | `8bde784` 的固件源码 | `81f9223650a73a3c5a90a239cc934df698e0723bf1206405b67f5437b1f01654` |
| `H716-POWER-RECOVERY-01.bin` | 5,834,496 B 已部署应用 | `e1cd656e462515d13313561655da7408096324c2424603a40b1f261e1713fa70` |
| `device/final-app0.bin` | 6,553,600 B 最终整槽读回 | `789395e9593e73f5aefea6940e49304d0db35ef85c917bcc3d9ca74342b5a718` |
| `device/original-app0.bin` | 6,553,600 B 直接回退至 V0.46 的 `bf83984` | `9b18d3ccf4c6c6de92ee1066c535d54f0fd76846863b49e0c7bbd1b266e7138b` |

---

## V0.46 · 2026-12-19 · 主线基线归档

[代码合并点 587af16](https://github.com/yapengfan/Nivea-Ink/commit/587af161a4ae81a6f71856f1116c085c533b9195) · [完整基线](baselines/Nivea-Ink-Project-Baseline-v0.46.md) · [实机验收、证据与回退链](verification/POWER-OPT-V0.46.md)

H716 应用对应 `bf83984`，Windows BLE Bridge 0.1.14 对应 `9bef7b0`。本次只更新 Git 主线文档和本机维护档案，未另发 GitHub Release。下表为本机归档摘要。源码 ZIP 导出自合并提交，之后提交的基线文档另存。

| 文件 | 用途 | SHA-256 |
| --- | --- | --- |
| `Nivea-Ink-V0.46-587af16-source.zip` | 功能源码快照 | `1e1c2bced05bfe4d23bbcee5ef4ac7a6bae91984bbf09ebb386d325d4fa79099` |
| `Nivea-Ink-Bridge-0.1.14-POWER-OPT-ADVANCED-01.zip` | 原 Bridge 更新包 | `f85ac81a4fe3343b2e27b00bfc81de09b4251a663da1f71aa5be53d0d7074df3` |
| `H716-BATTERY-HEADER-01.bin` | 5,833,472 B 应用 | `0c97a94353e6031544f87a6871162710b5a41f0ca0e8ddc9e73f604667cf42e8` |
| `bf83984-app0.bin` | 6,553,600 B 实机整槽读回 | `9b18d3ccf4c6c6de92ee1066c535d54f0fd76846863b49e0c7bbd1b266e7138b` |

用户确认指示电量 4 小时下降 18 个百分点。完整续航、实际整板功耗仍待测量。直接回退固件为 `9241b44`，共用当前 Bridge。本机归档目录 `outputs/Nivea-Ink-V0.46/` 保留带 SHA-256 清单的应用、读回、源码、ELF、MAP、桥接程序、原始记录和各级回退副本。

---

## V0.45 · 2026-12-18

[GitHub Release](https://github.com/yapengfan/Nivea-Ink/releases/tag/nivea-ink-v0.45) · [完整基线](baselines/Nivea-Ink-Project-Baseline-v0.45.md) · [性能及验收](verification/PERF-01-13-V0.45.md)

正式分支 `main`。标签 `nivea-ink-v0.45` 包含发布文档。该版设备运行 `9f312c7`，Windows BLE Bridge 0.1.14 运行 `e3b1ac8`。已验收版本以提交及摘要为准。

| 文件 | 用途 | SHA-256 |
| --- | --- | --- |
| `Nivea-Ink-V0.45-source.zip` | 公开，验收构建源码快照 | `18d7295c274a1bf053e06fb4734a9369b989709a018299f961fc08363cb9c885` |
| `Nivea-Ink-Windows-Bridge.zip` | 公开，原部署包 | `a9cc548369055217d25617289c6b386fd204a678f625dfc2e4aa4922ec7c11e4` |
| `H716-PERF-FINAL-FIX-01.bin` | 本机维护，5,846,704 B 应用 | `ad91e8f104a420385edf19cb9dc30919e408e5004b16d4ce20cca0c9149addb9` |
| `9f312c7-app0.bin` | 本机维护，6,553,600 B 已验收整槽 | `77e256db73592a8c09730ff275209ba72bfce3af980f341e009a17380d1c1154` |

`SHA256SUMS.txt` 覆盖两个指定 ZIP。GitHub 自动生成的标签源码包含更新后的文档，文件摘要不同。验收源码快照中的旧下载说明以标签对应的[安装文档](INSTALLATION.md)为准。原 BIN 内嵌本机编译路径，连同 ELF、MAP、回退镜像和现场日志在本地独立归档。V0.44 原基线[保留在此](baselines/Nivea-Ink-Project-Baseline-v0.44.md)。

---

## 历史记录 · V0.40 系列

以下版本和“当前”均指记录当日。

日期：2026-12-08

仓库：`yapengfan/Nivea-Ink`，BLE 生产分支 `ble-production-01`。

**必须区分两类发布对象：**

1. **H716 固件 BIN**：固件标识、BIN 大小、SHA-256、app0 写入身份。
2. **Windows Bridge**：Git 提交和分支；Bridge 没有“固件 BIN”。

`0f53050` 是 Windows Bridge 自动启动/管理脚本提交，**不是 BLE-FIX-01 固件构建提交**。BLE-FIX-01 的候选 BIN SHA 也不能写成完整 app0 读回 SHA。

## 1. 当前 H716 固件

| 标识 | 文件/大小 | SHA-256 | 地址/状态 |
| --- | --- | --- | --- |
| **BLE-FIX-01（当前正式运行）** | `H716-BLE-FIX-01-app.bin`，3,377,968 B | `2fa28e73c256d0c1a2f69ac7405d79b150b1e1840f40449cdb91214f519697a6` | app0 `0x10000`；H716 USB 串口实机写入、esptool `--verify` PASS；未形成完整槽读回逐字节比较 |
| BLE-FINALIZATION-01（历史候选） | `H716-BLE-FINALIZATION-01-app.bin`，3,378,256 B | `f451a15dba9c2074f06c8f1a06f12e752f85b37c0799009231e38684e1aebdbc` | app0 `0x10000`；候选记录，后续由 BLE-FIX-01 接替 |
| UI-TYPOGRAPHY-01（历史 UI 候选） | 候选 BIN 3,390,048 B | 本机 `outputs/UI-TYPOGRAPHY-01/` 清单；Git 文档未固化 SHA | UI 字体阶段候选；不是 BLE-FIX-01 |
| UI-BEAUTY-05（历史实机恢复构建） | 3,532,912 B | 本机 `outputs/restore-ui-beauty-05/` 清单；Git 文档未固化 SHA | app0 `0x10000` 写入，esptool 写入哈希校验通过；UI 实机确认 |
| FOCUS-01B（历史正式回退） | `H716-FOCUS-01B-app.bin`，3,106,096 B | `edc002cee79b68f6bcbcc383254114afbebfd5716c49a1aca1e2349082ee96ab` | app0 `0x10000`；历史已验收回退版本 |
| NIVEA-02（历史候选） | `H716-NIVEA-02-app.bin` | `07a974a850e96574408f84a59971d5cff5b902d460e877979ff3c379aa6fa925` | 历史候选；不是当前镜像 |

证据：`docs/verification/BLE-FIX-01.md`、`docs/verification/BLE-FINALIZATION-01.md`、`docs/UI-BEAUTY-01-05.md`、V0.40 基线第 3、5、10 节。BLE-FIX-01 的候选报告原文记录“未烧录”阶段，后续实机刷写和验收以 V0.40 为准。

## 2. Windows Bridge Git 身份

| 阶段 | Commit / 分支 | 说明 |
| --- | --- | --- |
| BLE 迁移集成 | `ab53dedd0926351b5577c18916e0f102a47a1dfe`（朋友 Fork `0o7race/Nivea-Ink` / `ble-migration-01`） | BLE Publisher、H716 BLE Server、Receiver/cache、Calendar Range 请求、WLAN 无关启动/传输；已是生产祖先 |
| BLE-FINALIZATION-01 | `4db249b88fc65eb9ef32d7b207451a766cd3feaf`（加密/Bonding）<br>`2c29f859fcda8d0f04c96cdc4e6c038d6724bd6d`（文档/候选）<br>`5773f5346ddb588c9fbad478ac78469baa113138`（H716 Host Regression） | LE Secure Connections、加密 GATT、候选与主机回归；历史分支指针 `agy-ble-finalization` @5773f53 |
| BLE-FIX-01 | `41dd7ca299fef92cae3f1a661de71addce521a0a`（`fix/ble-calendar-nul`） | Calendar Request 尾部 NUL 修复；固件身份见上表 BLE-FIX-01 |
| BLE-PRODUCTION-01 | `64aeeed501d9f5e81477080278b6f6b26ce669a4`（BLE Production Transport）<br>`23b16b38ffb24e595cda53c6bbac01c55309a430`（PowerShell 启动器环境）<br>`8e051307e0cd0d3f2dcab7fff233cb78944673ee`（generation 重连补发） | 真实 Store → BLE Publisher、传输模式、启动器与重连补发 |
| GitHub 配置恢复 | `bbbb5680e2b5208039f34fd189c537c9b0d0b7f8` | 启动器显式 `--github-config`；合并到生产分支 |
| BLE-FINAL-CLOSEOUT-01 | `0f53050ff3d81d74bf407be001ebad5bf4f4ec6b` | Windows 登录自动启动任务、单实例、异常恢复和日志；**Bridge 提交，不是固件** |
| UI-TYPOGRAPHY-01 / UI-BEAUTY-05 | `30df59d54e519a0d114abae64685681eee85db0e` | Open Sans 与五页美化；独立 UI 历史，不属于 BLE 迁移 |

当前生产代码基线：`ble-production-01` @ `0f53050`；文档提交在其后，不改变生产代码。GitHub 默认分支已于 2026-12-08 切换为 `ble-production-01`。

## 3. V0.40.1 公共发布包

| 项目 | 值 |
| --- | --- |
| 版本/标签 | `nivea-ink-v0.40.1` |
| 标签目标 | MIT 许可证/公开文档提交（见 Git 标签） |
| Release 状态 | **Published / Latest**；MIT 项目许可证，第三方/GPLv3 条款保留 |
| `Nivea-Ink-H716-Firmware.bin` | 3,377,968 B；`2fa28e73c256d0c1a2f69ac7405d79b150b1e1840f40449cdb91214f519697a6` |
| `Nivea-Ink-Windows-Bridge.zip` | 826,268 B；`c386377828f7009b40978078438eee2ed31e31119742419522e5572417466e81` |
| `SHA256SUMS.txt` | 两个二进制附件的校验清单 |

发布包内容：BLE-FIX-01 应用镜像（app0 `0x10000`）；Bridge 源码、requirements、setup/start/stop/status 脚本、配置示例和用户文档。不包含 `.venv`、真实配置、日志、DPAPI 文件或私有数据。

版本关系：早期公开标签 `nivea-ink-v0.40` 指向 `3092abd`（MIT 前的文档提交），保持不动；V0.40.1 使用同一批未重建的 V0.40 附件，并在最终 MIT/文档提交上发布。许可证与发布状态见 [LICENSE-STATUS.md](LICENSE-STATUS.md)。

## 4. 历史产物（保留）

从项目工作区查找 `outputs/NIVEA-02/`；该路径相对于本 Git 仓库为 `../../outputs/NIVEA-02/`。大型发布件单独保存，Git 历史保留源码、构建资源和文档。

| 文件 | SHA-256 |
| --- | --- |
| H716-NIVEA-02-app.bin | `07a974a850e96574408f84a59971d5cff5b902d460e877979ff3c379aa6fa925` |
| H716-NIVEA-02-source.zip | `e478faae520712a59a7dc74cca4b7699e4d686674230031dda90272daf77cc50` |
| archives/NIVEA-GREETING-01C-C-archive.zip | `e78b6a34632ecde38d906fc739051a556f10469b9bf4709bebeff2e85021d84a` |
| outputs/FOCUS-01B/H716-FOCUS-01B-app.bin | `edc002cee79b68f6bcbcc383254114afbebfd5716c49a1aca1e2349082ee96ab` |

历史候选的四张母版、G4 和预览按 `masters/`、`portraits/`、`renders/` 保存；母版同时收入源码 ZIP。固件构建需要的 G4 C++ 资源保留在源码树。回退整槽备份和现场日志保持本地。

## 4. 发布与校验规则

- 发布 BIN、源码 ZIP、清单和 SHA-256 分开记录；不得用候选 BIN 哈希替代实机读回。
- Bridge 正式发布以 Git 分支/commit 和实际部署配置为准，不只看 `0.1.10` 版本字符串。
- 当前没有把二进制、日志或本机配置提交进 Git；需要复核时回到对应本机 `outputs/`、任务 XML 或验收报告。
- DPAPI、Bearer token、账号凭据和个人敏感配置不得进入发布件或 Git。
- 历史 BIN、源码 ZIP、日志、旧 release 和回退材料继续保留，不因文档同步删除或覆盖。

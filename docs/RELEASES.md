# 发布件与交付身份索引

## V0.45 · 2026-12-18

[GitHub Release](https://github.com/yapengfan/Nivea-Ink/releases/tag/nivea-ink-v0.45) · [完整基线](baselines/Nivea-Ink-Project-Baseline-v0.45.md) · [性能及验收](verification/PERF-01-13-V0.45.md)

正式分支 `main`。标签 `nivea-ink-v0.45` 包含发布文档。设备运行 `9f312c7`，Windows BLE Bridge 0.1.14 运行 `e3b1ac8`。已验收版本以提交及摘要为准。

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

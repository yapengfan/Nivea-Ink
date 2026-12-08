# Nivea Ink 文档索引

当前阶段：**Nivea Ink 1.0 核心系统与 BLE 正式部署验收完成**；后续以长期稳定性、功耗/电池、外壳和 SYSTEM 收尾为主。

当前 H716 固件：**BLE-FIX-01**（app0 `0x10000`）。

当前 Windows BLE 生产分支：**`ble-production-01`**，生产代码基线 `0f53050ff3d81d74bf407be001ebad5bf4f4ec6b`；本轮文档同步提交位于该代码基线之后。

仓库默认分支 `cal-event-01` **不是** BLE 生产分支，不得因默认分支名称误切分支。

## 最新基线

- [V0.40 正式基线](baselines/Nivea-Ink-Project-Baseline-v0.40.md)：当前项目事实、固件/Bridge 身份、BLE 部署状态、七类数据、UI/字体、协作来源与证据入口。
- [V0.40 SHA-256](baselines/Nivea-Ink-Project-Baseline-v0.40-SHA256.txt)。
- [V0.39 正式基线原件](baselines/Nivea-Ink-Project-Baseline-v0.39.md)：保留其签收时内容及哈希。V0.33 已弃用。
- [历史基线目录](baselines/)：保留全部历史版本；新版本只新增，不覆盖旧版本。

## 当前状态摘要

| 对象 | 当前身份 |
| --- | --- |
| H716 | LILYGO T5-4.7-S3；BLE-FIX-01；app0 `0x10000`；3,377,968 B；SHA-256 `2fa28e73…519697a6` |
| H716 同步 | 加密 BLE GATT；LE Secure Connections、Bonding；MTU 517；JSON Schema V1.0 不变 |
| Windows Bridge | `ble-production-01`；真实 Store → BLE Publisher；本机 HTTP 仅 `127.0.0.1:8765` 诊断/Simulator |
| 自动启动 | 任务 `NiveaInk BLE Bridge`；当前用户登录 30 秒后启动；单实例、失败重试、5 分钟 liveness |
| 旧 Wi-Fi Bridge | CAL-EVENT-01 旧任务 Disabled；旧 release 保留作为回退；不与 BLE Publisher 并行 |
| 七类数据 | Codex quota/usage/feed、Music、Weather、News、Calendar today/range |
| GitHub | 自动发现 `Nivea-Ink`、`Nivea-3D`、`ai-discussion-room`；Snapshot `ready` |
| UI/字体 | Open Sans 已集成；Overview、Music、Today、Calendar、Focus 五页已完成 UI-BEAUTY-05 并实机确认 |

## 入口

- [工程交接](HANDOFF.md)：面向新 Codex/DSH/协作者的架构、职责、配置、运行、回退和授权边界。
- [发布索引](RELEASES.md)：H716 固件身份与 Windows Bridge Git 提交分开记录。
- [BLE 多 Agent 协作来源](verification/BLE-COLLABORATION-PROVENANCE-01.md)：AGY、朋友协作、DSH 的真实提交与血缘。
- [验收报告目录](verification/)：BLE、UI、Calendar、FOCUS、NIVEA 等专项记录。原始报告保留生成时状态；后续验收通过 Addendum 更新。

## 关键验收报告

- BLE 固件身份：[BLE-FIX-01](verification/BLE-FIX-01.md)（原始候选记录；后续实机刷写/验收见 V0.40）。
- BLE 安全与候选：[BLE-FINALIZATION-01](verification/BLE-FINALIZATION-01.md)。
- BLE 生产链路：[BLE-PRODUCTION-01](verification/BLE-PRODUCTION-01.md)（“未正式部署”是该报告生成时状态，后续见 Addendum 与 V0.40）。
- BLE 收尾与自动启动：[BLE-FINAL-CLOSEOUT-01](verification/BLE-FINAL-CLOSEOUT-01.md)（Windows 重启 PENDING 已由后续实机验收更新，见 Addendum 与 V0.40）。
- UI 字体与五页美化：[UI-BEAUTY-01-05](UI-BEAUTY-01-05.md)（原始报告保留待验状态，后续实机确认见 Addendum 与 V0.40）。
- 字体资源说明：[firmware/nivea/assets/README.md](../firmware/nivea/assets/README.md)。
- 历史：Calendar `CAL-EVENT-01`、FOCUS `FOCUS-01B`、NIVEA-02、01C 等报告仍保留在 `verification/` 与项目工作区。

## 后续工作方向

1. BLE 长期连接保持、重连、缓存一致性、日志轮转和资源占用观察。
2. 功耗/电池续航评估；HW-01 外壳与可维护结构设计。
3. SYSTEM 页面版本标签、灰阶条及逐字段实屏证据收尾。
4. 真实内容中的 Open Sans 缺字/繁体字样本确认；保持 ProductFont/CJK 回退。
5. Simulator 与 13 页固件、数据状态和诊断路径对齐。

## 使用规则

- 先读 V0.40、本索引和 HANDOFF，再查对应专项报告；不要只凭文件名或旧摘要判断当前状态。
- 生产分支是 `ble-production-01`；默认分支 `cal-event-01` 仅供历史参考。
- 不覆盖历史基线、验收报告、日志、旧 release 或回退材料。
- 不把候选 BIN 哈希写成当前实机读回哈希；不把 Bridge commit 写成固件构建提交；不把单次实屏 PASS 写成长期运行 PASS。
- 固件刷写、Bridge 正式切换、计划任务修改、配置覆盖等高风险操作需用户明确授权。
- 账号凭据、DPAPI 密钥、Bearer token 不进入文档、日志摘录或 Git。

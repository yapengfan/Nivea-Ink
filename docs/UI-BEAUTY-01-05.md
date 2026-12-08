# UI-TYPOGRAPHY-01 / UI-BEAUTY-01–05

本次提交整理今日完成的 H716 UI 与字体增量，基于 `cal-event-01` 主线，不改变 Bridge、V1.0 协议或显示刷新机制。

## 内容

- 接入 Open Sans UI 字体及可重复生成脚本；保留 ProductFont、中日韩区域字库和既有回退逻辑。
- Overview：统一瑞士网格、原生大号数字、Usage/Quota 层级和底部信息区。
- Music：黑胶唱片视觉、曲目信息层级、播放状态和来源显示。
- Today：大号时间/温度、统一天气图标、五日预报和日程摘要。
- Calendar：七列月历、月份标题、日期状态和右侧日程详情。
- Focus：166px 原生数字、进度环、状态和今日统计；保留原有状态机、NVS 恢复和刷新节流。

## 验证

- 主机页面渲染及定向 Focus/Calendar 测试已通过。
- 非目标页面回归保持字节一致（详见本机 `outputs/UI-BEAUTY-05/Verification.md`）。
- H716 独立构建已通过；候选 BIN 与 SHA-256 位于本机 `outputs/UI-BEAUTY-05/`，发布目录不纳入 Git 历史。

实机刷写与屏幕验收仍按候选发布流程单独进行。

---

## Addendum（2026-12-08 文档同步）

以上“实机刷写与屏幕验收仍按候选发布流程单独进行”是本文生成时的状态，保留为历史记录。

后续 2026-12-07 已完成 UI-TYPOGRAPHY-01 与 UI-BEAUTY-05 的实际刷写和实屏验收：用户确认 Open Sans 字体效果，以及 Focus、Calendar 等目标页面正常。证据见：

- `docs/baselines/Nivea-Ink-Project-Baseline-v0.40.md` 第 5.3、10 节；
- 本机 `outputs/UI-BEAUTY-05/Verification.md`；
- 本机 `outputs/restore-ui-beauty-05/`（3,532,912 B 写入 app0 `0x10000`，esptool 写入哈希校验通过）。

本 Addendum 只更新后续实机验收状态，不覆盖原文，也不新增未经记录的测试数据或屏幕照片。

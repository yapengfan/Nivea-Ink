# BLE 多 Agent 协作来源与提交血缘

日期：2026-12-08（Asia/Shanghai）
仓库：`yapengfan/Nivea-Ink`
当前生产分支：`ble-production-01`
核验时生产 HEAD：`0f53050ff3d81d74bf407be001ebad5bf4f4ec6b`
仓库默认分支：`cal-event-01`（不是 BLE 生产分支；本轮未切换、未修改）

本文记录 BLE 迁移的真实协作来源、分支、提交和 Git 血缘。**Git 提交作者字段不等于实际协作角色**：本项目的阶段归属以项目历史、任务记录和实际工作内容为准，不能把全部 BLE 工作归到最后一个执行 Agent 名下。

## 1. 核验方法

使用只读 Git 命令核验本地对象、远端引用和祖先关系：

```bash
git cat-file -t <sha>
git show -s --format='%H%n%P%n%an <%ae>%n%ad%n%s' --date=iso <sha>
git merge-base --is-ancestor <sha> HEAD   # exit 0 = ancestor
git rev-list --left-right --count <sha>...HEAD
git branch -a --contains <sha>
git ls-remote --heads origin
git ls-remote --heads friend
```

核验时工作区 clean，本地与 `origin/ble-production-01` 均为 `0f53050ff3d81d74bf407be001ebad5bf4f4ec6b`。本轮只做文档同步，未 merge、cherry-pick、rebase 或 force push 任何历史分支。

## 2. 三段协作历史

### 2.1 AGY / Antigravity：早期原型和传输层探索

| 项目 | BLE-POC-01 | BLE-HOST-01 |
| --- | --- | --- |
| Commit | `710692101fe2a4bfd3b091b9ed938c85bc26a007` | `dddba94e2939c693f53c29f201800389ee9e9194` |
| Subject | `feat(ble-poc): add BLE-POC-01 H716 NimBLE and Windows Bleak prototype` | `feat(bridge): add reusable Windows BLE transport module (BLE-HOST-01)` |
| 父提交 | `30df59d54e519a0d114abae64685681eee85db0e` | `30df59d54e519a0d114abae64685681eee85db0e` |
| 分支 | `ble-poc` / `origin/ble-poc` | `ble-host-01` / `origin/ble-host-01` |
| 是否为生产 HEAD 祖先 | **否** | **否** |
| 远端引用 | `refs/heads/ble-poc` = `7106921…` | `refs/heads/ble-host-01` = `dddba94…` |

主要成果：

- H716 NimBLE GATT 原型与 Windows Bleak 连接原型。
- 可复用的 Windows BLE Transport 模块。
- 早期分包、CRC32、ACK、通知读取和日历请求通道技术验证。

这两条提交是共享同一 UI 父提交的独立原型历史，不是当前 `ble-production-01` 的祖先。后续生产实现独立完成了正式传输层集成，因此**不得把两个原型提交 cherry-pick 或 merge 到生产分支**来“补历史”；这样做会重复实现并引入冲突。

补充说明：`agy-ble-finalization` 分支指向 `5773f53…`，属于后续生产祖先历史，不是上述两个早期 AGY 原型提交；不要把分支名和早期原型混淆。

### 2.2 朋友协作：BLE 迁移集成

| 项目 | 值 |
| --- | --- |
| Fork | `0o7race/Nivea-Ink` |
| 分支 | `ble-migration-01` |
| 远端引用 | `friend/ble-migration-01` = `ab53dedd0926351b5577c18916e0f102a47a1dfe` |
| 提交 | `ab53dedd0926351b5577c18916e0f102a47a1dfe` |
| Subject | `fix(ble): verify startup and recover short ACK notifications` |
| 父提交 | `3215d54d7dd67257a9eac0f971ca36627ecaf0a7` |
| 相对生产分支 | `git rev-list --left-right --count ab53ded...HEAD` = **0 ahead / 9 behind** |
| Merge base | **`ab53dedd0926351b5577c18916e0f102a47a1dfe`** |
| 是否为生产 HEAD 祖先 | **是** |

主要成果（已进入生产祖先历史）：

- BLE Publisher 集成。
- H716 BLE Server。
- Receiver/cache 接收路径。
- Calendar Range 的 BLE 请求通道。
- WLAN 无关的启动和传输集成。
- 启动恢复及 ACK 通知问题修复。

朋友完成的是 BLE 迁移集成，不能把这部分全部归为 DSH 的原创工作。由于 `ab53ded` 已经是生产分支祖先，**不得再次合并该 Fork，也不得重复 cherry-pick `ab53ded`**。

### 2.3 DSH：安全化、生产化与部署收尾

以下提交均经核验为生产 HEAD 的祖先：

| Commit | Subject | 工作内容 |
| --- | --- | --- |
| `4db249b88fc65eb9ef32d7b207451a766cd3feaf` | `feat(ble): require paired encryption for Bridge and H716` | LE Secure Connections、Bonding、加密 GATT |
| `2c29f859fcda8d0f04c96cdc4e6c038d6724bd6d` | `docs(ble): record BLE-FINALIZATION-01 verification and candidate BIN` | BLE-FINALIZATION-01 文档与候选验收 |
| `5773f5346ddb588c9fbad478ac78469baa113138` | `docs(ble): record passing H716 host regression` | H716 Host Regression 验收 |
| `41dd7ca299fef92cae3f1a661de71addce521a0a` | `fix(ble): publish calendar request JSON without NUL padding` | Calendar Request 尾部 NUL 修复 |
| `64aeeed501d9f5e81477080278b6f6b26ce669a4` | `feat(bridge): add production BLE transport mode` | BLE Production Transport |
| `23b16b38ffb24e595cda53c6bbac01c55309a430` | `fix(bridge): initialize ProcessStartInfo environment before pairing key` | PowerShell 5.1 启动器环境修复 |
| `8e051307e0cd0d3f2dcab7fff233cb78944673ee` | `fix(ble): resend after reconnect completes between publish polls` | Connection generation 与断线重连补发 |
| `bbbb5680e2b5208039f34fd189c537c9b0d0b7f8` | `fix(bridge): pass explicit GitHub config path to the Bridge child` | GitHub 配置路径修复 |
| `0f53050ff3d81d74bf407be001ebad5bf4f4ec6b` | `feat(bridge): add per-user Windows autostart for BLE Bridge` | Windows 自动启动、管理脚本、最终收尾 |

DSH 的工作是安全化、生产化、验证和部署收尾；其提交进入生产分支，但这不改变朋友完成 BLE 迁移集成、AGY 完成早期原型的事实。

### 2.4 UI 工作的独立来源

| 项目 | 值 |
| --- | --- |
| Commit | `30df59d54e519a0d114abae64685681eee85db0e` |
| Subject | `feat(ui): add typography and beauty pass for core pages` |
| 父提交 | `99a3e8f6b41a014200c21c529971d5d7810c28ac` |
| 是否为生产 HEAD 祖先 | **是** |
| 关联范围 | UI-TYPOGRAPHY-01、UI-BEAUTY-01–05（Open Sans 与五页美化） |

UI 工作独立于 BLE 迁移。不得把 UI-TYPOGRAPHY-01 / UI-BEAUTY-05 归入 BLE 迁移贡献；也不得把 BLE-FIX-01 当作 UI 提交。

## 3. 生产分支血缘结论

```text
30df59d  feat(ui): add typography and beauty pass for core pages
├── 7106921  ble-poc  (BLE-POC-01; 独立，不是生产祖先)
├── dddba94  ble-host-01  (BLE-HOST-01; 独立，不是生产祖先)
└── ... → ab53ded  (朋友 ble-migration-01; 已是生产祖先)
          └── 4db249b → 2c29f85 → 5773f53 → 41dd7ca
                → 64aeeed → 23b16b3 → 8e05130 → bbbb568 → 0f53050
                  (DSH 生产化与部署收尾；ble-production-01 HEAD)
```

| 历史 | 是否进入生产分支 | 处理方式 |
| --- | --- | --- |
| AGY `7106921`（BLE-POC-01） | **否** | 保留在 `ble-poc`，不 merge/cherry-pick |
| AGY `dddba94`（BLE-HOST-01） | **否** | 保留在 `ble-host-01`，不 merge/cherry-pick |
| 朋友 `ab53ded`（ble-migration-01） | **是（祖先）** | 已完成集成，不重复合并 |
| UI `30df59d` | **是（祖先）** | 独立 UI 历史，不与 BLE 混算 |
| DSH 九项提交 | **是（祖先）** | 生产分支正式历史 |
| `agy-ble-finalization` 分支指针 `5773f53` | **是（祖先）** | 历史分支指针，不是 AGY 早期原型 |

生产分支相对朋友提交：**ahead 9 / behind 0**，merge base 为 `ab53ded`。这证明朋友集成已进入生产祖先历史，而不是旁支候选。

## 4. 作者字段与协作角色

- `7106921`、`dddba94` 的 Git 作者字段为 `Yapeng Fan <yapengfan2005@gmail.com>`。
- 朋友 `ab53ded` 的 Git 作者字段为 `Codex <codex@localhost>`。
- DSH 提交的作者字段为 `Yapeng Fan` 或 `Codex`，按提交而定；UI `30df59d` 作者为 `Codex`。
- 上述作者字段是提交工具/本机配置产生的元数据，**不能据此重写协作归属**。AGY 的早期原型、朋友的迁移集成、DSH 的生产化收尾按本项目的实际协作历史记录。

## 5. 为什么不应再次合并历史分支

1. 朋友 `ab53ded` 已经是生产祖先；再次合并会产生重复历史或冲突，且不增加代码。
2. AGY `7106921`/`dddba94` 是并行原型，功能已被后续生产实现独立吸收；直接 merge/cherry-pick 会重复传输/协议实现，并可能覆盖生产修复（NUL、加密、generation、GitHub 路径、自动启动）。
3. 保留独立分支和提交 SHA 是历史证据；清理或改写会破坏审计与回退能力。
4. 本轮仅文档同步，不执行任何历史分支合并。

## 6. 证据入口

- 基线：`docs/baselines/Nivea-Ink-Project-Baseline-v0.40.md`，尤其第 3、4、16、17、19 节。
- BLE 迁移：`docs/verification/BLE-MIGRATION-01.md`。
- BLE 安全与候选：`docs/verification/BLE-FINALIZATION-01.md`。
- Calendar NUL 修复：`docs/verification/BLE-FIX-01.md`。
- 生产链路：`docs/verification/BLE-PRODUCTION-01.md`。
- 收尾与自动启动：`docs/verification/BLE-FINAL-CLOSEOUT-01.md`。
- UI：`docs/UI-BEAUTY-01-05.md`、`firmware/nivea/assets/README.md`。
- 发布身份：`docs/RELEASES.md`。

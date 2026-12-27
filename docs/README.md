# Nivea Ink documentation

Start here if you want to **use** Nivea Ink. Developer and maintainer material is linked separately at the bottom.

## Users

| Guide | Contents |
| --- | --- |
| [Getting started](GETTING_STARTED.md) | First-run path from a bare H716 to live data |
| [Hardware](HARDWARE.md) | Supported H716, compatibility boundary and power notes |
| [Installation](INSTALLATION.md) | Firmware flash, Bridge setup, BLE pairing, first start |
| [Configuration](CONFIGURATION.md) | `settings.json`, examples, DPAPI key, privacy |
| [Android direct sync](../android/README.md) | Five optional phone sources, permissions and returning to Windows |
| [Data sources](DATA_SOURCES.md) | Codex, Music, Weather, News, Calendar, GitHub behavior |
| [Troubleshooting](TROUBLESHOOTING.md) | No boot, no pairing, no data, ports, logs, recovery |
| [FAQ](FAQ.md) | Common questions and current limitations |
| [Screenshots](images/README.md) | Required real photos/screenshots and capture checklist |

## Download status

The public package below predates the V0.51 source baseline. Use the [automatic PM build](../firmware/auto-pm/README.md) for the current firmware.

[Nivea Ink V0.45](https://github.com/yapengfan/Nivea-Ink/releases/tag/nivea-ink-v0.45) provides the source snapshot, Windows BLE Bridge ZIP and SHA-256 manifest. The validated H716 BIN contains local build paths and is archived privately. [Build instructions](BUILD_FROM_SOURCE.md) and [release identities](RELEASES.md) describe the application image.

## Project status

- [V0.51](baselines/Nivea-Ink-Project-Baseline-v0.51.md) adapts Overview to weekly-only quota data. See [H716 acceptance, image hashes and V0.50 rollback](verification/OVERVIEW-QUOTA-01-V0.51.md).
- [V0.50](baselines/Nivea-Ink-Project-Baseline-v0.50.md) covers [simplified footers](verification/UI-CLEAN-01.md), [five-source Android sync](../android/README.md) and [device verification and rollback](verification/UI-CLEAN-01-DEVICE-01.md). The six-source 0.2.0 prototype was superseded before installation.
- [V0.49](baselines/Nivea-Ink-Project-Baseline-v0.49.md) covers all 13 pages, wraparound navigation and the original Android music companion. See [acceptance and rollback](verification/UI-NAV-ANDROID-V0.49.md).
- [V0.48](baselines/Nivea-Ink-Project-Baseline-v0.48.md) tracks H716 `74e6ef9` on `main` at `16265f3`. Windows BLE Bridge 0.1.14 retains the GitHub startup retry change from `c144b2f`.
- [POWER-RECOVERY-02](verification/POWER-RECOVERY-02.md) caps the low-voltage recheck interval at five minutes. Recovery after actual depletion is pending. The direct rollback target is [V0.47](baselines/Nivea-Ink-Project-Baseline-v0.47.md) firmware `8bde784`.
- [Low-voltage recovery checks](verification/POWER-RECOVERY-01.md) cover the V0.47 controlled sleep and restart checks. The rollback target for POWER-RECOVERY-01 is [V0.46](baselines/Nivea-Ink-Project-Baseline-v0.46.md) firmware `bf83984`.
- [V0.46 power and acceptance records](verification/POWER-OPT-V0.46.md) cover the H716 power changes, the four-hour observation, pending full runtime and rollback options.
- [V0.45 functional acceptance and performance evidence](verification/PERF-01-13-V0.45.md) separate host measurements, on-device observations and remaining hardware work.
- The launcher requires the Codex CLI. The [current Bridge updater](../bridge/Bridge/README-UPDATE.md) accepts POWER-OPT-FINAL installations only.

## Developers

| Guide | Contents |
| --- | --- |
| [Architecture](ARCHITECTURE.md) | System components, data flow and source layout |
| [Protocol](PROTOCOL.md) | JSON V1.0 payload and BLE transport concepts |
| [Build from source](BUILD_FROM_SOURCE.md) | Firmware/Bridge build, host checks, tests and release conventions |
| [Project README](../README.md) | Product overview and repository layout |
| [Bridge technical README](../bridge/Bridge/README.md) | Bridge operation, transport and advanced configuration |

## Maintainers and historical material

These materials are for maintainers and project history. They are not required for normal installation.

- [Historical engineering handoff](HANDOFF.md) — architecture, runtime identity, operational boundaries and authorization rules.
- [Project baseline V0.44](baselines/Nivea-Ink-Project-Baseline-v0.44.md) — previous baseline preserved for comparison.
- [Release identity index](RELEASES.md) — firmware/Bridge release identities and historical artifacts.
- [Verification reports](verification/) — BLE, UI, Calendar, FOCUS, NIVEA and related acceptance records.
- [BLE collaboration provenance](verification/BLE-COLLABORATION-PROVENANCE-01.md) — verified historical Git provenance for maintainers.
- [Older baselines](baselines/) — preserved, never overwritten.

Historical reports keep their original generation-time status. Later acceptance is recorded as dated addenda, not by silently rewriting the old report.

## License

Nivea Ink's original code and documentation are MIT-licensed (Copyright 2026 Yapeng Fan). Third-party components keep their own licenses, including GPLv3 material in `firmware/LICENSE`; see [LICENSE-STATUS.md](LICENSE-STATUS.md).

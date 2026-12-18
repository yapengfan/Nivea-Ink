# Nivea Ink documentation

Start here if you want to **use** Nivea Ink. Developer and maintainer material is linked separately at the bottom.

## Users

| Guide | Contents |
| --- | --- |
| [Getting started](GETTING_STARTED.md) | First-run path from a bare H716 to live data |
| [Hardware](HARDWARE.md) | Supported H716, compatibility boundary and power notes |
| [Installation](INSTALLATION.md) | Firmware flash, Bridge setup, BLE pairing, first start |
| [Configuration](CONFIGURATION.md) | `settings.json`, examples, DPAPI key, privacy |
| [Data sources](DATA_SOURCES.md) | Codex, Music, Weather, News, Calendar, GitHub behavior |
| [Troubleshooting](TROUBLESHOOTING.md) | No boot, no pairing, no data, ports, logs, recovery |
| [FAQ](FAQ.md) | Common questions and current limitations |
| [Screenshots](images/README.md) | Required real photos/screenshots and capture checklist |

## Download status

[Nivea Ink V0.45](https://github.com/yapengfan/Nivea-Ink/releases/tag/nivea-ink-v0.45) provides the source snapshot, Windows BLE Bridge ZIP and SHA-256 manifest. The validated H716 BIN contains local build paths and is archived privately. [Build instructions](BUILD_FROM_SOURCE.md) and [release identities](RELEASES.md) describe the application image.

## Project status

- The H716 runs `9f312c7` with Windows BLE Bridge 0.1.14 (`e3b1ac8`).
- The [V0.45 baseline](baselines/Nivea-Ink-Project-Baseline-v0.45.md) covers all 13 pages, BLE, partial refresh, power and battery controls.
- [Functional acceptance and performance evidence](verification/PERF-01-13-V0.45.md) separate host measurements, on-device observations and remaining hardware work.
- The launcher requires the Codex CLI. Existing PERF-01～04 installations should check [updater compatibility](../bridge/Bridge/README-UPDATE.md) before changing files.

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

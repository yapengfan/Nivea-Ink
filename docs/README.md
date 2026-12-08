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

Nivea Ink V0.40.1 is published as the current public release: [Nivea Ink V0.40.1](https://github.com/yapengfan/Nivea-Ink/releases/tag/nivea-ink-v0.40.1).

- `Nivea-Ink-H716-Firmware.bin` — BLE-FIX-01 application image for app0 `0x10000`;
- `Nivea-Ink-Windows-Bridge.zip` — Bridge source, scripts, requirements and examples;
- `SHA256SUMS.txt` — checksums for both binary assets.

The historical V0.39 release is preserved but is not the current package. See [Release identity](RELEASES.md).

## Project status

- H716 firmware: **BLE-FIX-01** application image.
- Windows Bridge: BLE production stack with background task and recovery.
- Validated data: Codex quota/usage/feed, Windows Music, Open-Meteo Weather, RSS News, ICS Calendar, GitHub public repositories.
- Hardware: **H716 only**; other boards are not claimed compatible.
- The release firmware asset is app-only; a blank board needs a full source build/flash.
- The current launcher requires Codex CLI to be installed.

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

- [Engineering handoff](HANDOFF.md) — architecture, runtime identity, operational boundaries and authorization rules.
- [Project baseline V0.40](baselines/Nivea-Ink-Project-Baseline-v0.40.md) — long-form current-state snapshot.
- [Release identity index](RELEASES.md) — firmware/Bridge release identities and historical artifacts.
- [Verification reports](verification/) — BLE, UI, Calendar, FOCUS, NIVEA and related acceptance records.
- [BLE collaboration provenance](verification/BLE-COLLABORATION-PROVENANCE-01.md) — verified historical Git provenance for maintainers.
- [Older baselines](baselines/) — preserved, never overwritten.

Historical reports keep their original generation-time status. Later acceptance is recorded as dated addenda, not by silently rewriting the old report.

## License

Nivea Ink's original code and documentation are MIT-licensed (Copyright 2026 Yapeng Fan). Third-party components keep their own licenses, including GPLv3 material in `firmware/LICENSE`; see [LICENSE-STATUS.md](LICENSE-STATUS.md).

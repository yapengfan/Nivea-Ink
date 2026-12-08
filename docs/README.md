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

## Downloads

The intended release assets are:

- `Nivea-Ink-H716-Firmware.bin` — BLE-FIX-01 application image for app0 `0x10000`;
- `Nivea-Ink-Windows-Bridge.zip` — Bridge source, scripts, requirements and examples;
- `SHA256SUMS.txt` — hashes for both.

See [GitHub Releases](https://github.com/yapengfan/Nivea-Ink/releases).

The V0.40 assets are prepared and hash-verified, but **public publication is pending the project license decision**. Until published, use [Build from source](BUILD_FROM_SOURCE.md). The current project license status is documented in [LICENSE-STATUS.md](LICENSE-STATUS.md).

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

No project-wide license has been declared. The repository is public but is not currently an open-source release; third-party components keep their own licenses. See [LICENSE-STATUS.md](LICENSE-STATUS.md).

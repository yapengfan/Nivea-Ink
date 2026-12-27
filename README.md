# Nivea Ink

**A personal e-paper information terminal for the LILYGO T5-4.7-S3 H716.**

Nivea Ink turns a 4.7-inch electronic-paper display into a quiet, always-visible desktop companion. A Windows Bridge collects data from your computer and the internet, then sends it to the H716 over encrypted Bluetooth Low Energy. The H716 draws the data on its e-paper screen and keeps working without Wi-Fi or a phone.

This repository contains the H716 firmware, the Windows Bridge, an optional [Android companion](android/README.md), the JSON V1.0 data protocol, hardware assets, and user/developer documentation.

> **[V0.51 baseline](docs/baselines/Nivea-Ink-Project-Baseline-v0.51.md)** · H716 `c85755d` shows the weekly quota and reset countdown when the five-hour window is absent. See [device acceptance and rollback](docs/verification/OVERVIEW-QUOTA-01-V0.51.md) and [Android 0.2.1 five-source sync](docs/verification/UI-CLEAN-01-DEVICE-01.md). Recovery after actual battery depletion remains unverified.

> **License:** Nivea Ink's original code and documentation are released under the MIT License (Copyright 2026 Yapeng Fan). Third-party components keep their own licenses; `firmware/LICENSE` (GPLv3) and third-party font/library terms are not relicensed by MIT. See [License status](docs/LICENSE-STATUS.md).

## What it does

| Feature | What you see on the H716 |
| --- | --- |
| Codex quota and usage | Current quota window, usage totals and recent activity |
| Codex feed | Recent Codex session events and task status |
| Music | Windows or Android media session, track and playback state |
| Weather | Current weather and five-day forecast for the Windows location or a city selected on Android |
| News | Headlines from configurable RSS / RDF / Atom feeds |
| Calendar | Today's agenda and month grid from Windows ICS or a calendar selected on Android |
| GitHub | Public repositories from Windows or Android, with commit and release details from Windows |
| SYSTEM pages | Device, connection, hardware, display and maintenance diagnostics |

Everything is rendered on a 960 × 540 4-bit grayscale e-paper panel. The connected sender handles internet access. The H716 receives the data over BLE.

## Design principles

- **Quiet by default:** information stays visible without a glowing screen or constant notifications.
- **Local first:** your computer or phone collects the data you enable. No Nivea Ink cloud account is required.
- **Connectivity** · Use USB-C for flashing and encrypted BLE for daily use. A paired Android phone can send music, weather, news, public GitHub repositories and calendar events while Windows is disconnected. Only one central connects at a time.
- **Open protocol, stable payloads:** the Bridge and firmware exchange JSON Schema V1.0; BLE is a transport change, not a data redesign.
- **Small, inspectable parts:** firmware, Bridge, configuration examples and build scripts are all in this repository.

## Architecture

```text
Windows PC
  Codex / Windows media / location / RSS / ICS / GitHub
                         │
                  Windows Bridge
        collect → validate → cache → JSON V1.0
                         │
             Bleak + encrypted BLE GATT
                         │
                    H716 firmware
        receive → verify → cache → render
                   4.7" e-paper
```

The Bridge exposes a local diagnostic HTTP endpoint on `127.0.0.1:8765`; it is not the device sync channel. The H716 receives GATT writes and sends acknowledgements. No hotspot and no H716 internet connection are required.

## Hardware

Validated target:

| Item | Value |
| --- | --- |
| Board | LILYGO T5-4.7-S3 **H716** |
| MCU | ESP32-S3 |
| Flash / PSRAM | 16 MiB / 8 MiB |
| Display | 4.7-inch e-paper, 960 × 540, 4-bit grayscale |
| Touch | GT911 |
| RTC | PCF8563 |
| PC connection | USB-C data cable + Bluetooth LE |

Only the H716 is validated. Other ESP32 boards, other e-paper panels, and other T5 revisions are **not claimed to be compatible**. See [Hardware](docs/HARDWARE.md).

## Quick start

Before you start, prepare a Windows 10/11 PC with Bluetooth LE, Python 3.11+ (3.12 recommended), and the official Codex CLI discoverable as `codex.cmd`/`codex.exe`. The current launcher requires the CLI even if you do not use every Codex page.

1. **Get the hardware:** a LILYGO T5-4.7-S3 H716 and a USB-C **data** cable.
2. **Install the firmware:** [build from source](docs/BUILD_FROM_SOURCE.md) and check the [H716 flash layout](docs/INSTALLATION.md#firmware-flash). Existing installations should preserve pairing and configuration.
3. **First-time Bridge installation:** download and extract `Nivea-Ink-Windows-Bridge.zip`, then run its setup script. Python 3.11+ is required; 64-bit Python 3.12 is recommended.
4. **Pair the device:** in Windows Bluetooth settings, add **Nivea-Ink**.
5. **First installation only:** copy the provided examples into `%LOCALAPPDATA%\NiveaInk\Bridge`, create the local pairing key, and start the Bridge task.
6. **Enjoy:** the H716 switches from the boot screen to live data after the first BLE sync.

Detailed instructions: [Getting started](docs/GETTING_STARTED.md) · [Installation](docs/INSTALLATION.md) · [Configuration](docs/CONFIGURATION.md).

## Downloads

V0.51 is the current source baseline. See the [H716 automatic power management build](firmware/auto-pm/README.md). The public downloads below correspond to V0.45.

[Nivea Ink V0.45](https://github.com/yapengfan/Nivea-Ink/releases/tag/nivea-ink-v0.45) includes the accepted source snapshot (`Nivea-Ink-V0.45-source.zip`), the Windows deployment package (`Nivea-Ink-Windows-Bridge.zip`) and `SHA256SUMS.txt`. The original H716 binary contains local compiler paths and stays in the maintenance archive. [Release identities](docs/RELEASES.md) include the accepted image digest.

The [current Bridge updater](bridge/Bridge/README-UPDATE.md) requires POWER-OPT-FINAL. Use the instructions packaged with each revision and preserve pairing, settings and the scheduled task.

## Screenshots

Real device and UI screenshots are not yet checked into this repository. The existing desktop photo contains personal usage data and is intentionally not published. We do **not** generate fake device photos.

A capture list and image specifications are in [docs/images/README.md](docs/images/README.md). Contributions of real, privacy-redacted photos are welcome after that checklist is met.

## Documentation

| Audience | Start here |
| --- | --- |
| First-time user | [Getting started](docs/GETTING_STARTED.md) |
| Hardware buyer | [Hardware](docs/HARDWARE.md) |
| Installer | [Installation](docs/INSTALLATION.md) |
| Configuration | [Configuration](docs/CONFIGURATION.md) |
| Data sources | [Data sources](docs/DATA_SOURCES.md) |
| Problem solving | [Troubleshooting](docs/TROUBLESHOOTING.md) |
| Architecture | [Architecture](docs/ARCHITECTURE.md) |
| Data protocol | [Protocol](docs/PROTOCOL.md) |
| Developer | [Build from source](docs/BUILD_FROM_SOURCE.md) |
| FAQ | [FAQ](docs/FAQ.md) |
| License and third-party components | [License status](docs/LICENSE-STATUS.md) |

Maintainers can find the project baseline, handoff and historical verification records under [docs/README.md](docs/README.md#maintainer-and-historical-material).

## Project layout

```text
android/                 Optional Android 12+ companion and interoperability checks
firmware/nivea/          H716 application, UI, drivers, assets and host checks
firmware/                board support, repro libraries and build scripts
bridge/Bridge/           Windows Bridge, BLE publisher, protocol and tests
docs/                    user guides, developer docs, images and maintainer records
```

## Status and limitations

Validated:

- H716 boot, encrypted BLE pairing, reconnect and data sync, partial display updates, GPIO21 shutdown and wake, battery display and SYSTEM pages.
- Windows Bridge BLE production mode, single-instance background task, recovery and login startup.
- Codex quota/usage/feed, Windows Music, Open-Meteo weather, RSS news, ICS calendar and GitHub public repository discovery.
- Open Sans UI and the 13-page layout pass, section-local swipe loops, dot footers and five Android sources on one Galaxy S23 Ultra.

Not yet claimed:

- Recovery after complete battery depletion, long-term RTC stability, battery calibration, board current, runtime and enclosed thermal performance.
- Compatibility with boards other than the H716.
- A full factory-image flash path for a completely blank board; the validated build is an **application image**. See [Installation](docs/INSTALLATION.md#firmware-flash).

## Contributing

- Use the issue tracker for reproducible bugs and hardware/configuration details.
- Keep changes scoped; firmware, Bridge and protocol changes require maintainer review.
- Never commit tokens, DPAPI keys, personal calendar URLs, location files or private configuration.
- Read [Build from source](docs/BUILD_FROM_SOURCE.md) and [License status](docs/LICENSE-STATUS.md) before redistributing binaries.

## License

Nivea Ink's original code and documentation are released under the **MIT License**; see [LICENSE](LICENSE). Copyright 2026 Yapeng Fan.

Third-party components are **not** relicensed by MIT and keep their own terms. In particular, `firmware/LICENSE` contains GPLv3 material, and the font/board/Python dependencies carry their own licenses. The corresponding firmware source is retained in this repository. See [License status](docs/LICENSE-STATUS.md) for the component inventory and scope boundaries.

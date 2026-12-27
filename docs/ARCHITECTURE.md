# Architecture

This page explains how Nivea Ink is put together for developers. For installation, use the user guides; this is not a step-by-step deployment manual.

## System overview

```text
┌──────────────────────────── Windows PC ────────────────────────────┐
│                                                                    │
│  Codex CLI / account     Windows media (GSMTC)     Windows location │
│  RSS / Atom feeds        Local ICS calendar        GitHub REST API  │
│          │                       │                       │         │
│          └───────────────┬───────┴───────────┬───────────┘         │
│                          ▼                   ▼                     │
│                  collectors (Python)  →  Store (V1.0 snapshots)    │
│                                            │                       │
│                        local HTTP 127.0.0.1:8765 (diagnostics)     │
│                                            │                       │
│                                   ble_publisher                    │
│                          change detection / retries / ACK          │
│                                            │                       │
│                              ble_transport (Bleak)                 │
└────────────────────────────────────────────┼───────────────────────┘
                                             │ BLE GATT, encrypted
                                             ▼
┌──────────────────────────── LILYGO H716 ───────────────────────────┐
│  NimBLE server → receiver → cache/projection → pages → e-paper     │
│  GT911 touch / PCF8563 RTC / 960×540 4-bit panel                   │
└────────────────────────────────────────────────────────────────────┘
```

The diagram shows the Windows path. Windows handles Codex account access. The [Android sender](../android/README.md) can take over the single BLE connection while Windows is disconnected. It collects media sessions and events from the phone and uses its own network for weather, feeds and public repositories. The device keeps desktop and mobile music separate. Temporary calendar and repository views revert on disconnect. Weather and news retain their freshness checks.

The H716 does not need Wi-Fi, a hotspot or an internet account. The local HTTP endpoint serves diagnostics and the simulator. The H716 uses BLE.

## Windows Bridge

| Component | Responsibility |
| --- | --- |
| `bridge/Bridge/bridge.py` | HTTP diagnostic server, Store, collectors, V1.0 packet validation, transport selection |
| `bridge/Bridge/sources.py` | Windows GSMTC music session |
| `android/app/` | Five-source Android sender using the same encrypted BLE connection after Windows disconnects |
| `bridge/Bridge/weather.py` | Windows location + Open-Meteo weather and cache |
| `bridge/Bridge/news_source.py` | RSS/RDF/Atom collection, validation and cache |
| `bridge/Bridge/calendar_source.py` | Local ICS calendar today/range data |
| `bridge/Bridge/github_source.py` | GitHub public REST API and repository discovery |
| `bridge/Bridge/ble_publisher.py` | Reads Store snapshots, compares payload hashes, sends changed messages, resends after reconnect |
| `bridge/Bridge/ble_transport/` | Bleak device discovery, pairing, chunking, CRC32, ACK, timeouts and connection status |
| `bridge/Bridge/background.py` | Task Scheduler supervisor and launcher logs |
| `bridge/Bridge/Start-NiveaBridge.ps1` | Reads local settings/key, validates dependencies, starts the Python Bridge |
| `bridge/Bridge/Manage-NiveaBleBridge.ps1` | Install/Start/Stop/Status/Restart for the per-user task |

### Collector and publish lifecycle

1. Collectors run independently and write validated snapshots into the Store.
2. `Store.snapshot()` exposes the current modules and status.
3. `ble_publisher` builds the current message set. It reads the Store, not a second copy of the collectors.
4. Each message is hashed. Unchanged payloads are skipped; changed payloads are sent and recorded.
5. The transport splits each JSON payload into BLE chunks, appends framing metadata/CRC32, and waits for the H716 ACK.
6. A failed send is not marked sent; the next round retries.
7. A disconnect forces a resend of all latest snapshots after reconnection. A monotonic connection generation also covers a reconnect that completes between publish polls.
8. Collection and publish threads are started once per Bridge process; mode selection does not create duplicate publishers.

### Transport modes

- `ble`: production path. HTTP binds only to `127.0.0.1` for diagnostics/simulator.
- `http`: legacy Wi-Fi/HTTP fallback only. It does not start the BLE publisher.
- Only one Bridge/Publisher should run at a time. The scheduled task, launcher mutex and port check enforce this.

## H716 firmware

| Area | Location |
| --- | --- |
| Application, pages, navigation | `firmware/nivea/src/` |
| Display and refresh | `firmware/nivea/src/` display modules |
| BLE server/receiver/cache | `firmware/nivea/src/` BLE/sync modules |
| Fonts, portraits and generated assets | `firmware/nivea/assets/` |
| Board support and driver libraries | `firmware/boards/`, `firmware/nivea/lib/` |
| Build entry | `firmware/Build-H716.ps1`, `firmware/nivea/platformio.ini` |

The current UI has 13 pages across WORK, LIFE and SYSTEM. The firmware receives GATT writes, validates frames and CRC, acknowledges queue admission and applies source and timestamp checks before updating a page. E-paper refresh is intentionally not a high-frequency animation loop.

## Source layout

```text
firmware/nivea/          H716 application, UI, BLE server, assets
firmware/boards/         board definitions
firmware/repro-libdeps/  reproducible third-party libraries
bridge/Bridge/           Windows Bridge, BLE transport, protocol, tests
docs/                    user guides, developer docs, historical evidence
```

## Design boundaries

- **Target hardware:** LILYGO T5-4.7-S3 H716 only. The display timing, pin mapping, touch, RTC and power behavior are board-specific.
- **PC platform:** Windows Bridge uses Windows media, location, WinRT, DPAPI and Task Scheduler. There is no macOS/Linux Bridge in this project.
- **Protocol:** public JSON Schema V1.0 payloads stay stable; BLE is a transport, not a schema redesign.
- **Data sources:** the PC owns network/account access. The H716 is a display/cache client.
- **UI/fonts:** Open Sans is used for title/navigation/key-number text; ProductFont/CJK remains for body and Asian text, with fallback.
- **No cloud account:** the project has no Nivea Ink cloud service.

## Developer next steps

- [Protocol](PROTOCOL.md): payload and transport concepts.
- [Build from source](BUILD_FROM_SOURCE.md): firmware/Bridge build, checks and tests.
- [Bridge technical README](../bridge/Bridge/README.md): runtime configuration/operation.
- [License status](LICENSE-STATUS.md): third-party and project licensing boundary.

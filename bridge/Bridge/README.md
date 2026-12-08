# Nivea Bridge

The Windows Bridge collects data from your PC and the internet, validates it against the stable JSON V1.0 schema, and sends it to the H716 over encrypted BLE.

For normal installation, start with the repository [Getting started](../../docs/GETTING_STARTED.md) and [Installation](../../docs/INSTALLATION.md). This page covers Bridge operation and development.

## Requirements

- Windows 10/11, 64-bit.
- Bluetooth LE adapter and working Windows Bluetooth.
- Python 3.11+ (64-bit 3.12 recommended).
- Official Codex CLI discoverable as `codex.cmd` or `codex.exe` (current launcher requirement).
- The H716 running compatible Nivea Ink firmware.

## Quick start

```powershell
cd bridge\Bridge
setup.bat

# configure %LOCALAPPDATA%\NiveaInk\Bridge\settings.json
# create .pairing-key.dpapi and data-source examples as documented
powershell -NoProfile -File .\Start-NiveaBridge.ps1 -CheckOnly
powershell -NoProfile -File .\Start-NiveaBridge.ps1
```

For login startup and background recovery:

```powershell
powershell -NoProfile -File .\Manage-NiveaBleBridge.ps1 Install
powershell -NoProfile -File .\Manage-NiveaBleBridge.ps1 Start
powershell -NoProfile -File .\Manage-NiveaBleBridge.ps1 Status
powershell -NoProfile -File .\Manage-NiveaBleBridge.ps1 Stop
powershell -NoProfile -File .\Manage-NiveaBleBridge.ps1 Restart
```

Do not run a foreground Bridge and the scheduled task simultaneously.

## Transport

- `settings.json` `transportMode` = `ble` for production.
- The BLE Publisher consumes the existing Store snapshot; it does not start a second collector set.
- Local HTTP binds `127.0.0.1:8765` for diagnostics/Simulator only.
- BLE mode rejects LAN publishing to prevent duplicate HTTP/BLE publication.
- `transportMode=http` is the legacy Wi-Fi/HTTP fallback only.
- Messages are chunked with CRC32 and ACK; failed sends are retried.
- Reconnect forces a resend of the latest snapshots.

## Configuration examples

The package contains:

```text
settings.example.json
github.example.json
news.example.json
calendar.example.json
calendar.example.ics
weather.example.json
```

Copy examples to `%LOCALAPPDATA%\NiveaInk\Bridge` (weather example to `weather\manual.json`). See [Configuration](../../docs/CONFIGURATION.md) and [Data sources](../../docs/DATA_SOURCES.md).

Never commit or share `.pairing-key.dpapi`, filled settings, tokens, calendar/location data or logs.

## Logs

```text
%LOCALAPPDATA%\NiveaInk\Bridge\logs\background.log
%LOCALAPPDATA%\NiveaInk\Bridge\logs\bridge.log
```

`background.log` records launcher/event state; `bridge.log` records BLE connection/send/ACK and collector status. Both rotate.

## Tests

```powershell
python -m unittest discover -p "test_*.py"
python -m unittest test_ble_transport test_ble_publisher test_ble_production
```

Some tests need optional local receiver/device fixtures. A missing fixture is reported honestly; do not rewrite it as a full pass.

Read-only real-source verification (does not start BLE/HTTP, does not write production config):

```powershell
python -B verify_live_sources.py
```

See [Build from source](../../docs/BUILD_FROM_SOURCE.md) for prerequisites and release packaging.

## Advanced module guides

- [News](README-NEWS.md)
- [Calendar](README-CALENDAR.md), [Calendar range](README-CALENDAR-RANGE.md)
- [Weather](README-WEATHER.md)
- [GitHub](README-GITHUB.md)
- [Legacy background/WLAN guide](README-BACKGROUND.md) (historical fallback material)
- [M5.3 startup guide](README-M5.3.md) (historical detail)

The primary public documentation is in the repository `docs/` directory. Historical module guides retain their original scope and are not a substitute for the current user guides.

# Build from source

The [V0.51 baseline](baselines/Nivea-Ink-Project-Baseline-v0.51.md) uses the [H716 automatic PM build](../firmware/auto-pm/README.md) at `c85755d`. Its isolated ESP-IDF 4.4.7 build includes the Arduino core, NimBLE-Arduino 1.4.3, tickless idle and BLE modem sleep. The accepted artifact is `nivea_pm.bin`, archived as `H716-OVERVIEW-QUOTA-01-app.bin`. The runtime label still reads `UI-CLEAN-01`. Use the [accepted image hashes](verification/OVERVIEW-QUOTA-01-V0.51.md) to identify the installed application. The build checks that `CONFIG_ESP_PHY_MAC_BB_PD` stays disabled.

For the optional Android 0.2.1 application, use the [Android build, permissions and signing notes](../android/README.md). Retain the installed signing identity for an in-place upgrade.

The conventional PlatformIO recipe below uses precompiled SDK libraries without the automatic PM configuration. For the V0.45 release, use the [matching tagged instructions](https://github.com/yapengfan/Nivea-Ink/blob/nivea-ink-v0.45/docs/BUILD_FROM_SOURCE.md).

## Requirements

### Firmware

- Windows PowerShell 5.1+ (or PowerShell 7).
- Python 3.12 with PlatformIO Core 6.12.0 available as `pio` or in `%USERPROFILE%\.platformio\penv\Scripts\pio.exe`.
- ESP32-S3 USB drivers/serial access.
- The repository's `firmware/repro-libdeps` libraries and the board definitions in `firmware/boards`.

### Windows Bridge

- Windows 10/11 64-bit.
- Python 3.11+ (3.12 recommended).
- Official Codex CLI installed for the current launcher.
- The repository Bridge source and requirements.

## Firmware build

For the conventional PlatformIO variant only, follow these steps. Use the separate automatic PM instructions above for V0.51.

From the repository root:

```powershell
./firmware/Build-H716.ps1 -Output ./outputs/my-h716-build
```

The build script copies the reproducible libraries, invokes PlatformIO for `env:nivea-h716`, and writes build output to the new directory. It requires the output path to be new/empty.

Direct PlatformIO build:

```powershell
pio run -d firmware/nivea -e nivea-h716
```

The application image is produced under the PlatformIO build directory as `firmware.bin` (or the release-copy name used by the build script). Do not confuse this application image with a full factory image.

### Upload / flash from source

For a board with an already-compatible bootloader/partition table, uploading the PlatformIO target is the normal developer path:

```powershell
pio run -d firmware/nivea -e nivea-h716 -t upload --upload-port <PORT>
```

For a manual application update, use the application image at app0 `0x10000`:

```powershell
python -m esptool --chip esp32s3 -p <PORT> write_flash 0x10000 <application.bin>
```

Do not add `--erase-all`. A completely blank/factory board needs a full bootloader/partition/app flash; verify the board revision and partition layout before erasing anything.

### Host checks

```powershell
./firmware/nivea/checks/host.cmd ./outputs/host-check
```

The host check covers routes/frames, touch/gesture handling, image/font behavior, RTC and data-invalidation paths. It is a host-side regression, not a substitute for H716 hardware acceptance.

## Bridge setup from source

```powershell
cd bridge/Bridge
setup.bat
```

Then create configuration and the DPAPI key as described in [Installation](INSTALLATION.md), pair the H716, run `Start-NiveaBridge.ps1 -CheckOnly`, and start.

## Bridge tests

From `bridge/Bridge`:

```powershell
python -m unittest discover -p "test_*.py"
```

Some suites need optional local fixtures:

- `test_github.test_wire_projection_old_and_new` needs a legacy receiver executable supplied by the developer.
- `test_device_today` may need an external host check when testing the real Bearer/device path.

A missing optional fixture is reported as an error/skip; do not rewrite failures into “all PASS”.

BLE-focused tests:

```powershell
python -m unittest test_ble_transport test_ble_publisher test_ble_production
```

Real-source read-only verification (does not start BLE/HTTP or write production config):

```powershell
python -B verify_live_sources.py
```

It reads the local production config and may query network sources; inspect it before running on a machine with private configuration.

## Release packaging conventions

- V0.45 ships firmware source publicly. The private archive contains the accepted application image, ELF, MAP and SHA-256 manifest.
- Bridge release: source, requirements, setup/start/manage scripts, examples and user docs; **never** include `.venv`, real configuration, logs, DPAPI files or output folders.
- Generate a `SHA256SUMS.txt` from the actual files after packaging.
- Keep firmware source commit and Bridge commit separate in release notes.

## Code areas

| Path | Purpose |
| --- | --- |
| `firmware/nivea/src/` | H716 application, UI, pages, display, input, BLE server |
| `firmware/nivea/assets/` | Fonts, portraits and generated UI resources |
| `firmware/nivea/lib/` | Vendored headers/libraries with their licenses |
| `bridge/Bridge/ble_transport/` | BLE transport, chunking, CRC32, ACK |
| `bridge/Bridge/protocol/` | JSON V1.0 validation |
| `bridge/Bridge/ble_publisher.py` | Store → BLE publishing |
| `docs/` | User and maintainer documentation |

## Contribution rules

- Do not change the accepted firmware/Bridge behavior for documentation-only work.
- Keep JSON V1.0 payloads stable unless the protocol version is deliberately changed.
- Do not commit personal configuration, tokens, DPAPI keys, calendar/location data or logs.
- Respect third-party licenses; see [LICENSE-STATUS.md](LICENSE-STATUS.md).
- Hardware behavior changes need a fresh H716 acceptance record.

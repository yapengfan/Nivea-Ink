# Hardware

## Validated device

Nivea Ink is developed and validated for **one** board:

| Item | Value |
| --- | --- |
| Board | LILYGO **T5-4.7-S3 H716** |
| MCU | ESP32-S3R8 |
| Flash | 16 MiB |
| PSRAM | 8 MiB (OPI) |
| Display | 4.7-inch e-paper, 960 × 540, 4-level grayscale |
| Touch | GT911 capacitive touch |
| RTC | PCF8563 |
| PC link | USB-C data + Bluetooth LE |
| Power | USB-C 5 V or 3.7–4.2 V battery input on the board |

The H716 has a 40-pin GPIO header footprint, but the current build does not require external wiring. Do not add a display, touch controller or RTC module to another board and assume compatibility.

## What the H716 needs

- The correct H716 board with the panel and touch/RTC populated.
- A **USB-C data cable**. Some charge-only cables do not expose the ESP32 serial/JTAG interface.
- A Windows PC with Bluetooth LE in the same room.
- The firmware application image (`0x10000`) or a source build for the H716.

No phone hotspot, no Wi-Fi router and no H716 internet account are required. The PC must have internet access for News, Weather, GitHub and Codex account data.

## What the Windows PC needs

- Windows 10 or 11, 64-bit.
- Bluetooth LE adapter and working Windows Bluetooth stack.
- Python 3.11+ (64-bit Python 3.12 recommended).
- **Codex CLI** available as `codex.cmd` or `codex.exe` for the current Bridge launcher. This is a current launcher requirement even if you do not plan to use every Codex page.
- Internet access for the data sources you enable.
- Optional: Windows location permission for automatic weather.

## Compatibility boundary

| Hardware | Status |
| --- | --- |
| LILYGO T5-4.7-S3 H716 | **Validated** |
| LILYGO T5-4.7 e-paper board revisions other than H716 | **Not validated** |
| Generic ESP32-S3 + separate e-paper/touch/RTC modules | **Not supported** |
| Other screen sizes/resolutions | **Not supported** by the current UI |
| USB Bluetooth 4.0/5.x adapters supported by Windows | Generally usable; not individually certified |
| USB-C charge-only cable | **Not sufficient** for flashing |

The firmware is board-specific: display timing, pin mapping, touch controller, RTC and power behavior are compiled for the H716. “ESP32-S3” alone is not a compatibility statement.

## First-time setup

1. Connect the H716 with a USB-C **data** cable. Windows should see a serial/JTAG device.
2. Put the H716 into download mode if the serial port is not detected: hold **BOOT**, tap **RESET**, release **RESET**, then release **BOOT**.
3. Flash the application image or build/upload from source. See [Installation](INSTALLATION.md).
4. After boot, the H716 advertises as **Nivea-Ink**.
5. Pair it in Windows Bluetooth settings.

The exact serial port name is machine-specific (for example a `COM` number); never hardcode another user's port. `esptool` and PlatformIO both provide port discovery commands.

## Power and enclosure notes

- The H716 is designed for a thin e-paper terminal; the current project does not provide a final enclosure/CAD.
- Battery connector polarity and board revisions must be verified before connecting a battery.
- The 40-pin GPIO header is not installed on the validated unit; do not plan an enclosure around an unpopulated header.
- E-paper refresh and BLE connection power/energy are still being evaluated; long-term battery life is not a finished guarantee.

## Getting help

If your board is not an H716, do not flash this release. Open an issue with the board revision and panel part number; compatibility requires a separate validation effort.

# Installation

Use the [V0.45 release](https://github.com/yapengfan/Nivea-Ink/releases/tag/nivea-ink-v0.45) with the [validated firmware and Bridge identities](RELEASES.md).

The asset list here applies to V0.45. See the [V0.47 baseline](baselines/Nivea-Ink-Project-Baseline-v0.47.md) for the current source, automatic PM build and compatible Bridge.

## 1. Release assets

| File | Contents |
| --- | --- |
| `Nivea-Ink-V0.45-source.zip` | Accepted application and Bridge sources at `9f312c7`, including the Bridge code from `e3b1ac8` |
| `Nivea-Ink-Windows-Bridge.zip` | Deployable Windows Bridge, setup, migration and management scripts |
| `SHA256SUMS.txt` | SHA-256 hashes of the two named ZIPs |

Compare both files with the manifest before extraction.

```powershell
Get-FileHash .\Nivea-Ink-V0.45-source.zip -Algorithm SHA256
Get-FileHash .\Nivea-Ink-Windows-Bridge.zip -Algorithm SHA256
```

The original H716 application has embedded local paths and stays in the private maintenance archive. [Build from source](BUILD_FROM_SOURCE.md) for a new board. A local build can have a different hash.

## Firmware flash

### Scope

The validated build produces an **application-only image** for app0 at `0x10000`. The validated use case is an H716 that already has a compatible Nivea Ink bootloader and partition layout.

A completely blank or factory H716 may not boot from the application image alone. For a first-time blank board, build the firmware from source and upload/flash the full PlatformIO target; see [BUILD_FROM_SOURCE.md](BUILD_FROM_SOURCE.md). Do not assume that the app-only image is a full factory image.

### Tools

Install `esptool` in a Python environment:

```powershell
python -m pip install --upgrade esptool
```

Connect the H716 with a USB-C **data** cable. If no serial port appears, put the board into download mode: hold **BOOT**, tap **RESET**, release **RESET**, then release **BOOT**.

List serial ports in Windows (the actual port is machine-specific; a USB JTAG/serial port may be listed under `Get-PnpDevice` instead of `Win32_SerialPort`):

```powershell
Get-CimInstance Win32_SerialPort | Select-Object DeviceID,Description
Get-PnpDevice -PresentOnly | Where-Object { $_.Class -in 'Ports','USB' } | Select-Object Status,FriendlyName,InstanceId
```

### Write the application

Verify that app0 is the selected slot, starts at `0x10000` and can hold your image. Back up the current application. Replace `<PORT>` and `<application.bin>` with your actual port and local build path.

```powershell
python -m esptool --chip esp32s3 -p <PORT> write_flash 0x10000 <application.bin>
```

- **Do not** add `--erase-all` for a normal application update.
- **Do not** write the application at `0x0`; the intended application offset is `0x10000`.
- Do not interrupt power during the write.
- The app update does not intentionally erase NVS or the BLE pairing database.

If `esptool` cannot connect, repeat the BOOT/RESET download-mode sequence and try a different USB data cable/port. Never guess a port from another computer's instructions.

### After flashing

The H716 boots and advertises as **Nivea-Ink**. If the screen stays blank or boot-loops, see [TROUBLESHOOTING.md](TROUBLESHOOTING.md) and the full-build path.

## Windows Bridge installation

### Prerequisites

- Windows 10/11 64-bit.
- Bluetooth LE enabled.
- Python 3.11+ (64-bit Python 3.12 recommended). The installer creates an isolated `.venv`; do not reuse a `.venv` from another computer.
- **Codex CLI** installed and discoverable as `codex.cmd` or `codex.exe`. The current launcher resolves it during startup; install the official Codex CLI even if you do not plan to use all Codex pages.

### Existing installation

Use the [V0.45 updater](https://github.com/yapengfan/Nivea-Ink/blob/nivea-ink-v0.45/bridge/Bridge/README-UPDATE.md) only with the matching PERF-01～04 installation. The [updater on main](../bridge/Bridge/README-UPDATE.md) requires POWER-OPT-FINAL. Follow the instructions shipped with the intended package. Extract to a separate directory and run `.\Update-Bridge.cmd -CheckOnly` inside `Bridge`. Stop on an identity mismatch. Skip first-time setup and key creation for an existing installation.

### Extract and set up for a new installation

1. Extract `Nivea-Ink-Windows-Bridge.zip`.
2. Open `Bridge` in the deployment ZIP or `bridge\Bridge` in the full source tree.
3. Run:

```bat
setup.bat
```

The script creates `.venv` and installs `requirements-windows.txt`. It does not install Codex CLI, Python, or Bluetooth drivers.

If setup reports a failure:

- Confirm `python --version` or `py -3 --version` works.
- Confirm internet access to PyPI.
- Re-run `setup.bat`; do not copy a virtual environment from another machine.

### Configure the local runtime

Create the local configuration directory and a DPAPI-protected local pairing key:

```powershell
$runtime = Join-Path $env:LOCALAPPDATA 'NiveaInk\Bridge'
New-Item -ItemType Directory -Force -Path $runtime | Out-Null

$rng = [Security.Cryptography.RandomNumberGenerator]::Create()
$bytes = New-Object byte[] 32
$rng.GetBytes($bytes)
$rng.Dispose()
$key = [Convert]::ToBase64String($bytes).TrimEnd('=').Replace('+','-').Replace('/','_')
$secure = ConvertTo-SecureString $key -AsPlainText -Force
$secure | ConvertFrom-SecureString | Set-Content -LiteralPath (Join-Path $runtime '.pairing-key.dpapi')
Remove-Variable rng,bytes,key,secure
```

This file is tied to the current Windows user; keep it local.

Copy the examples:

```powershell
Copy-Item .\settings.example.json (Join-Path $runtime 'settings.json')
Copy-Item .\github.example.json (Join-Path $runtime 'github.json')
Copy-Item .\news.example.json (Join-Path $runtime 'news.json')
Copy-Item .\calendar.example.json (Join-Path $runtime 'calendar.json')
```

Edit `settings.json` and set `runtimeDirectory` to the same directory, for example:

```json
{
  "mode": "loopback",
  "transportMode": "ble",
  "runtimeDirectory": "C:\\Users\\<you>\\AppData\\Local\\NiveaInk\\Bridge",
  "profileName": "",
  "interfaceGuid": "",
  "port": 8765,
  "assumeMissingZero": false
}
```

`runtimeDirectory` must be an absolute local path. See [CONFIGURATION.md](CONFIGURATION.md) for data-source files.

### Pair the H716

1. Power the H716.
2. Windows **Settings → Bluetooth & devices → Add device → Bluetooth**.
3. Select **Nivea-Ink** and confirm.
4. If an old pairing exists, remove it in Windows and pair again.

No COM port is used for daily BLE communication. The USB serial port is only for flashing/diagnostics.

### Preflight and start

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\Start-NiveaBridge.ps1 -CheckOnly
```

Expected final line:

```text
PASS: configuration, local key, port and Python ble dependencies.
```

Manual foreground start:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\Start-NiveaBridge.ps1
```

For login startup and recovery, use the background task:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\Manage-NiveaBleBridge.ps1 Install
powershell -NoProfile -ExecutionPolicy Bypass -File .\Manage-NiveaBleBridge.ps1 Start
powershell -NoProfile -ExecutionPolicy Bypass -File .\Manage-NiveaBleBridge.ps1 Status
```

Do not run foreground and background Bridge instances at the same time. The task uses the current Windows user and does not require administrator permissions.

### Logs

```text
%LOCALAPPDATA%\NiveaInk\Bridge\logs\background.log
%LOCALAPPDATA%\NiveaInk\Bridge\logs\bridge.log
```

`bridge.log` contains BLE connection/send/ACK and collector status. Never paste a full log publicly without checking for personal data.

## Uninstall / rollback

```powershell
.\Manage-NiveaBleBridge.ps1 Stop
# Optional: remove the task but keep configuration/logs
.\Manage-NiveaBleBridge.ps1 Uninstall
```

Configuration, logs, DPAPI key and firmware are not removed by uninstalling the task. To remove them, delete the files intentionally after you no longer need the device.

## Important limitations

- The application image covers one slot only. A blank board needs the full source build/flash path.
- The current launcher requires Codex CLI to be installed; this is a launcher dependency, not only a Codex-page feature.
- The project is MIT-licensed for original code; third-party/GPLv3 material retains its own terms. See [LICENSE-STATUS.md](LICENSE-STATUS.md).

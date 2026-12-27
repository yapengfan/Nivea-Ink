# Getting started

This guide gets a supported H716 and a Windows PC from “nothing installed” to a working Nivea Ink screen. The current public release is [Nivea Ink V0.45](https://github.com/yapengfan/Nivea-Ink/releases/tag/nivea-ink-v0.45).

## 1. What you need

- **LILYGO T5-4.7-S3 H716** with the 4.7-inch e-paper panel, GT911 touch and PCF8563 RTC.
- **Windows 10/11 PC** with Bluetooth LE. A desktop USB Bluetooth adapter is fine if Windows supports BLE.
- **USB-C data cable** (charge-only cables may not create a serial port).
- **Python 3.11 or newer** on Windows; 64-bit Python 3.12 is recommended.
- **Official Codex CLI** installed and signed in; the current Bridge launcher resolves `codex.cmd`/`codex.exe` at startup even if you do not use every Codex page.
- Internet access on the PC. The H716 does not need Wi-Fi or internet.

Only the H716 is validated. See [Hardware](HARDWARE.md) for the compatibility boundary.

## 2. Install the H716 firmware

Use the V0.45 [source build instructions](BUILD_FROM_SOURCE.md). The original accepted BIN is retained privately because it embeds local compiler paths. See [release identities](RELEASES.md) for the deployed image hash. Local rebuilds may differ.

Verify the active slot and partition boundaries before any write.

The image is an **application image** and is written to app0 at `0x10000`. It is intended for an H716 that already has a compatible Nivea Ink bootloader/partition layout. A completely blank or factory board may need a full build/flash first; see [Installation](INSTALLATION.md#firmware-flash).

Keep the firmware and Bridge versions paired. After flashing, the H716 advertises as **Nivea-Ink** and waits for a BLE connection.

## 3. Install the Windows Bridge

For a supported PERF-01～04 installation upgrading to V0.45, follow the [V0.45 update guide](https://github.com/yapengfan/Nivea-Ink/blob/nivea-ink-v0.45/bridge/Bridge/README-UPDATE.md). The [current updater](../bridge/Bridge/README-UPDATE.md) requires POWER-OPT-FINAL. Skip first-time pairing for existing installations.

1. Download and extract `Nivea-Ink-Windows-Bridge.zip` from the current release.
2. Open `Bridge` in the deployment ZIP. The full source tree uses `bridge\Bridge`.
3. Run `setup.bat`. It creates a local `.venv` and installs the pinned Windows requirements.
   - If setup fails, install Python 3.11/3.12 and run `setup.bat` again.
   - Do not use an existing `.venv` copied from another computer.
4. Open PowerShell in the same directory.

Create the local configuration directory and a DPAPI-protected pairing key:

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

This key stays on this Windows account. Do not share it, commit it, or copy the `.dpapi` file to another user.

Copy the examples:

```powershell
Copy-Item .\settings.example.json (Join-Path $runtime 'settings.json')
Copy-Item .\github.example.json (Join-Path $runtime 'github.json') -ErrorAction SilentlyContinue
Copy-Item .\news.example.json (Join-Path $runtime 'news.json') -ErrorAction SilentlyContinue
Copy-Item .\calendar.example.json (Join-Path $runtime 'calendar.json') -ErrorAction SilentlyContinue
```

Edit `settings.json` with a text editor:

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

Set `runtimeDirectory` to the same `%LOCALAPPDATA%\NiveaInk\Bridge` directory where you created `.pairing-key.dpapi`.

Run the preflight:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\Start-NiveaBridge.ps1 -CheckOnly
```

A successful result ends with `PASS: configuration, local key, port and Python ble dependencies.`

Do not start the Bridge yet; pair the device first.

## 4. Pair the H716

1. Power the H716 with the USB-C data cable.
2. In Windows: **Settings → Bluetooth & devices → Add device → Bluetooth**.
3. Select **Nivea-Ink**.
4. Accept the pairing. The H716 has no PIN screen; Windows may show a Just Works confirmation.
5. The device should report a paired/connected state.

If Windows remembers an old pairing from another computer, remove **Nivea-Ink** from Windows and pair again. Do not erase the H716 NVS unless you intentionally want to reset the device.

## 5. Start the Bridge

Manual foreground start (useful for first-run diagnosis):

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\Start-NiveaBridge.ps1
```

The launcher prints the diagnostic URL and the BLE connection state. A healthy first run includes:

```text
Nivea Bridge ... | live | transport=ble | http://127.0.0.1:8765/
BLE connected: pairing=paired mtu=...
```

For login autostart and recovery, install the background task:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\Manage-NiveaBleBridge.ps1 Install
powershell -NoProfile -ExecutionPolicy Bypass -File .\Manage-NiveaBleBridge.ps1 Start
powershell -NoProfile -ExecutionPolicy Bypass -File .\Manage-NiveaBleBridge.ps1 Status
```

Do not run the foreground launcher and the background task at the same time. Only one Bridge may run per PC.

## 6. First data

- The H716 starts on the boot/Overview page and updates after the first BLE sync.
- Swipe left for the next page or right for the previous page. Each section wraps at both ends. Briefly press GPIO21 to change sections. The filled dot at the bottom marks the current page within that section.
- Check the Bridge logs if a module stays empty:

```text
%LOCALAPPDATA%\NiveaInk\Bridge\logs\bridge.log
%LOCALAPPDATA%\NiveaInk\Bridge\logs\background.log
```

See [Data sources](DATA_SOURCES.md) for what each module needs, and [Troubleshooting](TROUBLESHOOTING.md) if no data appears.

## 7. Daily use

- Keep Windows logged in for Codex and other PC sources. For phone-only data, follow the [Android setup guide](../android/README.md) after the PC releases the BLE connection. Stop mobile sync before returning to Windows.
- The H716 can stay on the BLE connection; disconnect/reconnect is automatic.
- If you log out/reboot Windows, the `NiveaInk BLE Bridge` task starts after login (when installed).
- Do not run the old Wi-Fi/HTTP Bridge alongside the BLE Bridge.

Stop/status/restart:

```powershell
.\Manage-NiveaBleBridge.ps1 Status
.\Manage-NiveaBleBridge.ps1 Stop
.\Manage-NiveaBleBridge.ps1 Restart
```

Next: [Hardware](HARDWARE.md) · [Installation](INSTALLATION.md) · [Configuration](CONFIGURATION.md).

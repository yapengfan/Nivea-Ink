# Troubleshooting

Start with the Bridge's own checks before changing firmware or configuration.

## Bridge does not start

Run the preflight in the Bridge directory:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\Start-NiveaBridge.ps1 -CheckOnly
```

### `Python ... not found` / `setup.bat` fails

- Install 64-bit Python 3.11+ (3.12 recommended).
- Confirm `python --version` or `py -3 --version`.
- Run `setup.bat` again with internet access.
- Do not copy a `.venv` from another computer.

### `Runtime or existing DPAPI pairing file missing`

- Check `settings.json` `runtimeDirectory` points to `%LOCALAPPDATA%\NiveaInk\Bridge`.
- Create `.pairing-key.dpapi` using the PowerShell snippet in [Getting started](GETTING_STARTED.md).
- Do not copy a `.dpapi` file between Windows users/machines.

### `Codex CLI not found`

The current launcher requires Codex CLI even if you do not use all Codex pages. Install the official Codex CLI so `codex.cmd`/`codex.exe` is available on `PATH` or in the standard `%APPDATA%\npm` location. Alternatively, use the `--codex-exe <path>` option when starting `bridge.py` directly for development.

### `Port unavailable`

Another Bridge instance or application owns TCP 8765.

```powershell
Get-NetTCPConnection -LocalPort 8765 -State Listen
Get-Process -Id <PID>
```

Stop the other Bridge first. Do not run foreground and background Bridge instances at the same time. Do not kill unrelated Python processes.

### `Bridge launcher already running`

A Bridge launcher is already active for this installation. Use:

```powershell
.\Manage-NiveaBleBridge.ps1 Status
```

Do not start a second instance.

## H716 not found or not pair-able

- Confirm the H716 has the BLE-FIX-01 (or later compatible) firmware and is powered on.
- Confirm the H716 advertises as **Nivea-Ink**.
- In Windows Bluetooth settings, remove an old **Nivea-Ink** pairing, restart Bluetooth, then pair again.
- Keep the PC within BLE range and make sure the Bluetooth adapter is enabled.
- Do not flash a different board or an app image intended for another model.
- If the H716 does not boot after an app-only flash, see the next section.

## H716 does not boot after flashing

The public firmware asset is an **application image at `0x10000`**, not a full factory image. If the board is blank or has an incompatible bootloader/partition table, the app image alone may not boot.

- Verify the SHA-256 of the downloaded image.
- Verify you wrote at `0x10000` and did not erase the whole flash.
- Re-enter download mode (hold BOOT, tap RESET, release both in the documented order) and retry with a data cable.
- For a blank board, build/upload the full source target; see [Build from source](BUILD_FROM_SOURCE.md). Do not blindly erase NVS or the bootloader.
- If unsure, stop and ask for help with the exact board revision and flash command.

## No data on the H716

Check the Bridge logs:

```text
%LOCALAPPDATA%\NiveaInk\Bridge\logs\bridge.log
%LOCALAPPDATA%\NiveaInk\Bridge\logs\background.log
```

Look for:

```text
BLE connected: pairing=paired mtu=...
BLE sent type=... status=... updatedAt=...
```

Then check each module's status in the authenticated local Snapshot or the device page:

- **Codex:** CLI/account signed in, correct Windows user.
- **Android handover** · One central can hold the link. Stop phone sync before returning to Windows. On phones with multiple profiles, open the same profile that owns the Bluetooth and calendar permissions. If the weather label still shows the phone city, check again after the next new observation. Matching timestamps with differing payloads do not overwrite the existing reading.
- **Music** · Check for an active media session. For [Android](../android/README.md), verify media access and release the PC connection first. Stop mobile sync to return to Windows.
- **Weather:** Windows location permission; PC online; optional manual location.
- **News:** public feeds reachable; partial failures are valid statuses.
- **Calendar:** `calendar.json` points to an existing ICS file.
- **GitHub:** `github.json` has a non-empty username; public account/repos.

A module showing `cached`/`stale`/`partial_failure` is not the same as “Bridge process down”. Do not factory-reset the device for a single source failure.

## GitHub page is empty

- Confirm `github.json` contains your public username, not an empty string.
- Keep `repositories: []` for automatic discovery.
- No token is required for public repositories; a token is not the default fix.
- Confirm the account has public repositories and the PC can reach `api.github.com`.
- Check the Bridge log for `github.repositories` status.

## News shows old or partial content

- A feed may return 304 (unchanged), fail temporarily, or return a challenge page.
- `partial_failure` means valid content was preserved while one or more feeds failed.
- Wait for the next refresh; do not delete the cache for a single feed failure.
- Check feed URLs are public and reachable from the PC.

## Weather is empty or stale

- Run `Authorize-Weather.cmd` and enable Windows location for desktop apps.
- Check the PC is online; Open-Meteo may be temporarily unreachable.
- If location is unavailable, create `weather\manual.json` from `weather.example.json` with your own fallback location.
- Do not share your location files in public issues.

## Calendar is empty

- Confirm `calendar.json` points to the correct local ICS path.
- Confirm the ICS is a valid calendar export and not an HTML page.
- “Today” can legitimately be empty; open a date with an event.
- Recurring/cancelled events are supported only within the existing parser limits.

## Background task will not start

```powershell
.\Manage-NiveaBleBridge.ps1 Status
```

- The task uses the current user's interactive session and does not require administrator rights.
- A manual foreground Bridge may still own the port; stop it first.
- Check `background.log` for launcher events and `bridge.log` for Bridge details.
- Do not run the old Wi-Fi Bridge and the BLE Bridge together.

## Logs are too large

Log files rotate automatically. If a log is needed for a bug report:

1. Stop the Bridge (or copy the files while it is running).
2. Remove personal data: tokens, account names, calendar events, coordinates, local paths, Windows user names.
3. Attach only the relevant excerpt, not an entire disk/log directory.

## Reset vs. recovery

- **Do not** erase the H716 flash or NVS just because one data module is stale.
- **Do not** remove the Windows DPAPI key unless you intentionally want to reconfigure the Bridge.
- For a firmware recovery, keep a known-good application image and use only the documented offset/command.
- If you are unsure, open an issue with board revision, firmware hash, Bridge commit/version, and redacted logs.

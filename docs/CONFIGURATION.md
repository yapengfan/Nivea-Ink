# Configuration

All user configuration lives under:

```text
%LOCALAPPDATA%\NiveaInk\Bridge\
```

The repository and release package contain **example** files only. Do not commit or upload your filled configuration, pairing key, calendar URL, location data or logs.

## settings.json

Copy `settings.example.json` from the Bridge package to `%LOCALAPPDATA%\NiveaInk\Bridge\settings.json`.

| Field | Meaning |
| --- | --- |
| `mode` | `loopback` for normal BLE mode. `lan` is only for the legacy HTTP fallback. |
| `transportMode` | Use `"ble"`. The Bridge rejects LAN publishing in BLE mode. |
| `runtimeDirectory` | Absolute path containing the user's `.pairing-key.dpapi`. Use the same `%LOCALAPPDATA%\NiveaInk\Bridge` directory. |
| `profileName` | Empty for BLE. Legacy trusted-WLAN name only. |
| `interfaceGuid` | Empty for BLE. Legacy WLAN adapter GUID only. |
| `port` | Local diagnostic HTTP port; default `8765`. |
| `assumeMissingZero` | Usage compatibility option. Keep `false` unless you understand the account-usage semantics. |

Normal BLE configuration:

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

The Bridge refuses to start if `runtimeDirectory` or the DPAPI key is missing. Create the key with the PowerShell snippet in [GETTING_STARTED.md](GETTING_STARTED.md).

## Data source files

| File | Required | Purpose |
| --- | --- | --- |
| `settings.json` | Yes | Runtime/transport configuration |
| `.pairing-key.dpapi` | Yes | DPAPI-protected local Bridge key; never share |
| `github.json` | Optional | Public GitHub account auto-discovery |
| `news.json` | Optional | RSS/RDF/Atom feed list |
| `calendar.json` | Optional | Path to the local ICS file |
| `calendar.ics` | Optional | Your calendar export; do not commit it |
| `weather/manual.json` | Optional | Manual fallback location if Windows location is unavailable |
| `weather/` | Optional | Weather/location cache, managed by the Bridge |
| `logs/` | Generated | Rotating launcher/Bridge logs |

Copy example files first, then edit your local copies:

```powershell
$runtime = Join-Path $env:LOCALAPPDATA 'NiveaInk\Bridge'
Copy-Item .\github.example.json (Join-Path $runtime 'github.json')
Copy-Item .\news.example.json (Join-Path $runtime 'news.json')
Copy-Item .\calendar.example.json (Join-Path $runtime 'calendar.json')
```

### GitHub

`github.json`:

```json
{
  "username": "your-github-username",
  "repositories": [],
  "intervalSeconds": 900
}
```

- `username` is required for discovery.
- `repositories: []` enables automatic discovery of up to eight public repositories.
- No GitHub token is needed for public data. If you add a token, keep it in a local secret store and never commit it.
- Private repositories are not part of the validated public-data flow.

### News

`news.json` contains public feed URLs. The example includes BBC World, BBC 中文, BBC Technology, The Guardian World, Associated Press (via Flipboard) and Nature. You can add/remove feeds within the schema limits.

- A failing feed marks the result `partial_failure` or cached; it does not crash the Bridge.
- News is not a guarantee that every upstream feed is live on every refresh.
- Keep feed URLs public; do not put authenticated/personal feed URLs in a public configuration.

### Calendar

`calendar.json` points at a local ICS file:

```json
{"path":"calendar.ics"}
```

Export your calendar to `calendar.ics` in the same directory, or use an absolute local path. Do not publish a private ICS URL or calendar file. The ICS is parsed locally; no calendar cloud account is required.

### Weather

Windows location is preferred:

1. Run `Authorize-Weather.cmd` in the Bridge directory.
2. Allow location access for desktop apps in Windows privacy settings.
3. Keep the PC online.

If automatic location is unavailable, create `weather\manual.json` from `weather.example.json` (public Berlin example) and replace it with your own non-private fallback location:

```json
{"lat":52.52,"lon":13.405,"name":"Berlin"}
```

The Bridge uses Open-Meteo and the public GeoNames-derived city table. Weather data is not private account data, but the `weather/` directory can contain your location; do not upload it to a public issue.

### Music

No configuration file. Windows Global System Media Transport Controls (GSMTC) must expose a current media session. If no media is playing, `state=stopped` is valid.

### Codex

The Bridge reads local/account Codex data. Install the official Codex CLI and sign in on the Windows account that runs the Bridge. The current launcher resolves `codex.cmd` or `codex.exe` during startup; ensure it is on `PATH` or in the standard `%APPDATA%\npm` location.

Do not copy another user's Codex home or credentials. The Bridge does not require an H716-side login.

## Privacy and secrets

Never commit, upload or attach:

- `.pairing-key.dpapi` or decrypted pairing keys;
- Bearer tokens, GitHub tokens, cookies or account sessions;
- personal ICS files or private calendar URLs;
- `weather/position.json` / location cache;
- `settings.json`, `github.json`, `news.json` filled with personal values;
- logs containing personal data.

The repository `.gitignore` excludes common secret/config files, but **you** must still check before publishing logs or config.

## Changing configuration

The Bridge re-reads some source files at runtime (for example GitHub and news), but startup settings and the DPAPI key should be changed with a controlled restart:

```powershell
.\Manage-NiveaBleBridge.ps1 Stop
# edit configuration
.\Manage-NiveaBleBridge.ps1 Start
.\Manage-NiveaBleBridge.ps1 Status
```

Do not restart the production Bridge while another Bridge/task is running. Only one BLE Publisher may be active.

# Data sources

Nivea Ink displays data collected by the Windows Bridge. The H716 never calls these services directly.

| Module | Source | H716 data |
| --- | --- | --- |
| Codex quota | Codex account data via the Bridge | Quota window, reset time, usage |
| Codex usage | Account usage and local observation evidence | Today, recent days, totals |
| Codex feed | Local Codex session activity | Recent task events/status |
| Music | Windows GSMTC or Android MediaSession | Track, artist, playback state, source |
| Weather | Windows location or Android city selection + Open-Meteo | Current conditions and five-day forecast |
| News | Public RSS/RDF/Atom feeds | Headlines, summaries, source and time |
| Calendar | Windows ICS or a user-selected Android calendar | Today's agenda, 42-day month grid, selected-date events |
| GitHub | GitHub public REST API | Public repositories, plus recent commit and release details on Windows |

## Required and optional sources

| Source | Needed for | Requirement |
| --- | --- | --- |
| Codex CLI/account | Codex quota, usage, feed | Official CLI installed and signed in; current launcher requires the CLI |
| Windows media session | Music | A media app exposing GSMTC; no config |
| Windows location | Automatic weather | Location permission for desktop apps |
| Internet | Weather, News, GitHub, account Codex | PC internet; H716 does not need internet |
| RSS feeds | News | `news.json` with public feed URLs |
| ICS file | Calendar | `calendar.json` + local `calendar.ics` |
| GitHub username | GitHub | `github.json`; public data, no token required |

## Status labels

The Bridge reports per-module state, and the device uses `updatedAt`/TTL plus its own cache. Common labels:

- `live` — current data from the source.
- `cached` — last valid data reused after a temporary source failure.
- `stale` — data older than the freshness window.
- `partial_failure` — some sources succeeded and some failed; valid content is preserved.
- `empty` — the source responded successfully but has no content (for example no today events).
- `no_data` — no usable data has been collected.
- `unconfigured` — required local configuration is absent.
- `error` — the collector reported an unrecoverable configuration/response error.

A running Bridge process does **not** mean every source is live. Check the module status and `updatedAt`, not only the process state.

## Codex

The Bridge reads Codex account/usage data and local Codex session activity. Install the official Codex CLI on the same Windows user, sign in, and verify `codex` is discoverable (`codex.cmd`/`codex.exe`). The current `Start-NiveaBridge.ps1` resolves the CLI during startup.

- Account quota/usage can be unavailable when the account API has no current data; the Bridge keeps cached data and marks it.
- Local “today” observation is a fallback only; it is not an account total.
- Never share Codex account tokens, session files or another user's Codex home.

## Android direct sync

The [optional companion](../android/README.md) sends music, weather, news, GitHub and calendar data directly to a paired H716. Choose a city manually, select news sources, enter a public GitHub username and grant access to one selected calendar as needed. Media session access is needed only for music. The app does not receive desktop credentials or import a quota snapshot. Stop mobile sync to let Windows reconnect.

## Music

The phone and the default Windows publisher sample music every 20 seconds and check publication every 15 seconds. A repeated sample can refresh the internal timestamp without causing a screen update.

Windows GSMTC exposes the current media session. There is no separate music account or API key. If nothing is playing, the device shows the stopped/no-track state; that is not necessarily a Bridge failure.

## Weather

- Preferred: Windows location → nearest public city → Open-Meteo forecast.
- Manual fallback: `weather\manual.json` with latitude, longitude and a display name.
- Weather is for the PC's location; the H716 does not have a GPS.
- Weather data is attributed to [Open-Meteo](https://open-meteo.com/) (CC BY 4.0 for the data; public API subject to Open-Meteo terms).
- Offline city data is derived from [GeoNames cities15000](https://download.geonames.org/export/dump/) (CC BY 4.0).

Do not publish your `weather/` directory or exact coordinates in issue reports; redact them.

## News

Nivea Ink supports public RSS, RDF and Atom feeds. The example configuration includes six public feeds. Each feed is fetched independently; 304/conditional responses preserve content time, and a challenge/failure can mark a partial result.

News content belongs to its publishers. Nivea Ink does not redistribute full articles; headlines/summaries/links are shown according to the feeds. Respect each publisher's terms and do not add authenticated/private feeds to a public configuration.

## Calendar

The Bridge reads a local ICS file. It supports the existing C1 parser's timezone, floating, all-day and multi-day event boundaries. “Today” and date-range views use the configured `Asia/Shanghai` calendar day boundary in the current build.

- Calendar is local; no Google/Microsoft account connection is required.
- Cancelled events and complex recurrence rules remain within the parser's existing limits.
- The device caches recently viewed ranges; a device reboot requires fetching again.
- Do not publish a private ICS file or calendar URL.

## GitHub

`github.json` with a public username and `repositories: []` discovers up to eight public repositories by recent activity. No token is required for public data. A username on a private account can be used for public repositories, but private repository visibility is not part of the validated flow.

GitHub API rate limits and outages are handled with cached last-good data where possible; a failed refresh is not silently presented as live.

## BLE and local network

The H716 receives data over encrypted BLE GATT. The PC's local HTTP listener on `127.0.0.1:8765` is for diagnostics/Simulator only and is **not** the device sync path. Do not expose that port to the internet.

The H716 does not need a hotspot or Wi-Fi router. The PC can use any working internet connection.

## Data retention and privacy

- Most source data is collected transiently by the Bridge and cached locally for display.
- Configuration, DPAPI keys, location, calendar and logs are user-local files.
- The project has no cloud service and no Nivea Ink account.
- Before sharing logs or screenshots, remove personal usage numbers, calendar events, location names, tokens and repository/account details.

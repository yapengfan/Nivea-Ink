# FAQ

## What is Nivea Ink?

A personal e-paper information terminal: an ESP32-S3 H716 displays Codex data, music, weather, news, calendar and GitHub activity. A Windows Bridge collects the data and sends it over encrypted BLE. It is not a general-purpose tablet or a cloud service.

## Which hardware is supported?

Only the **LILYGO T5-4.7-S3 H716** is validated. Other ESP32 boards, other e-paper panels and other board revisions are not claimed compatible. See [Hardware](HARDWARE.md).

## Does the H716 need Wi-Fi or internet?

No. The Windows PC owns the internet connection and collects data. The H716 receives BLE notifications. No phone hotspot is required.

## Does it work without a phone?

Yes. The normal setup is H716 + Windows PC. A phone is not part of the validated data path.

## Can I use a Mac or Linux PC?

The current Bridge is Windows-only (Windows media APIs, location, WinRT, DPAPI, Task Scheduler). The firmware is platform-specific; no macOS/Linux Bridge is part of this release.

## Do I need a GitHub token?

No for public repositories. Set `github.json` `username` and leave `repositories: []` for automatic public-repository discovery. Never commit a token.

## Do I need Codex installed?

Yes for the Codex pages, and the **current launcher also requires the Codex CLI to be discoverable** (`codex.cmd`/`codex.exe`) even if you do not use all Codex pages. This is a current limitation, documented in [Installation](INSTALLATION.md).

## Is this open source?

**No project-wide license has been declared yet.** The repository is public, but that alone does not grant open-source rights. Third-party components keep their own licenses. See [License status](LICENSE-STATUS.md). Do not redistribute binaries beyond the applicable third-party terms until the owner declares a project license.

## Where are the downloads?

Nivea Ink currently has **no public binary release**. The V0.40 artifacts are retained as an internal Draft Release for maintainers, and the historical V0.39 release is not the current package. Build from [source](BUILD_FROM_SOURCE.md), or use a compatible BLE-FIX-01 image/Bridge package supplied by the maintainers. See [Release status](README.md#release-status) and [License status](LICENSE-STATUS.md).

## Is the firmware asset a full factory image?

No. It is an application image for app0 `0x10000`. It is intended for an H716 with a compatible Nivea Ink bootloader/partition layout. A blank/factory board needs a full source build/flash; see [Installation](INSTALLATION.md#firmware-flash).

## Do I need to erase the whole flash to update?

No for a normal app update. Use the application image at `0x10000` and do not add `--erase-all`. Do not erase NVS/bootloader unless you have a verified full recovery image and a specific reason.

## Why does a data page show `cached` or `partial_failure`?

The Bridge preserves the last valid data when an upstream source is temporarily unavailable. `partial_failure` means some sources failed while valid content remains. A single source failure does not mean the whole Bridge is down; see [Data sources](DATA_SOURCES.md) and [Troubleshooting](TROUBLESHOOTING.md).

## Why is Music empty?

Windows has no active media session, or the media app does not expose GSMTC. `state=stopped` is a valid no-media state, not necessarily a bug.

## Why is GitHub empty?

`github.json` likely has an empty username, or the account has no public repositories, or the API is unreachable. Public data does not require a token. Check the Bridge log for `github.repositories`.

## Can I use a private GitHub account?

Public repositories of a public account are the validated flow. Private repositories/private account coverage is not part of the validated public release.

## Can I use an external calendar subscription URL?

The current validated path is a local ICS file via `calendar.json`. Private subscription URLs should not be pasted into public configs/issues. Complex recurrence/cancelled-event semantics follow the existing parser limits.

## Does it upload my data anywhere?

No Nivea Ink cloud service. The Bridge requests the configured public sources (Codex account, Open-Meteo, RSS feeds, GitHub, etc.) and keeps caches locally. Location/calendar/config/log files are local; check before sharing them.

## Can I use another e-paper or ESP32-S3 board?

Not without a separate port and validation. Display timing, pins, touch, RTC, power and enclosure assumptions are board-specific.

## Why are there no device photos in the README?

The one available real photo contains personal usage data and an older UI. We do not generate fake device or screen images. See [docs/images/README.md](images/README.md) for the required real-photo checklist.

## How do I report a bug safely?

Include:

- board revision / firmware version and hash;
- Bridge version/commit;
- whether BLE pairing completes;
- a **redacted** relevant log excerpt;
- steps to reproduce.

Remove tokens, account names, calendar events, locations, personal paths and usage numbers first.

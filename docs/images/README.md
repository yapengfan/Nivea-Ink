# Screenshots and device photos

The public README does **not** contain fake device photos or generated UI mockups. Real images should be added here when available.

## Status

- No current, privacy-clean H716 photos or page screenshots are checked into this repository.
- A real H716 photo exists in the maintainer's local archive, but it shows personal usage data and an older UI. It is intentionally not published.
- The README gallery is therefore text-only until the images below are captured and reviewed.

## Required images

Use descriptive filenames and keep the files reasonably sized (JPEG/WebP, long edge 1600–2400 px, under ~1.5 MB each when possible).

| Filename | Content | Notes |
| --- | --- | --- |
| `h716-device.jpg` | H716 on a desk, powered on, screen legible | Hardware shot; no personal data on screen |
| `overview.jpg` | Overview page with real or sanitized data | Crop screen closely; remove names/usernames if present |
| `music.jpg` | Music page with a public/generic track | Use a non-private track/artist if possible |
| `today-weather.jpg` | Today page with weather/forecast | Redact exact private location if needed |
| `calendar.jpg` | Calendar month + agenda | Use a demo/public calendar, not personal events |
| `focus.jpg` | Focus timer page | Public/neutral timer state |
| `news.jpg` | News page with public headlines | Public feed content only |
| `github.jpg` | GitHub repository page | Public repositories only |
| `ble-pairing.jpg` | Windows Bluetooth pairing screen | Redact device/personal data if needed |
| `bridge-status.jpg` | Bridge status/log excerpt | Redact local paths, account names and tokens |

## Capture rules

1. Flash the current released firmware and confirm the real page behavior first.
2. Take a real photo/screenshot; do not generate, composite or simulate the device screen.
3. Remove or redact:
   - personal usage numbers, quotas and token counts;
   - account names, repository owners if private;
   - calendar events, locations and exact coordinates;
   - Windows user names, local paths, tokens and serial-port names.
4. Keep the screen content recognizable as Nivea Ink; do not replace the UI with a mockup.
5. Add a short caption with firmware version and date in the README when publishing.

## Licensing of screenshots

Do not upload third-party news article screenshots, private calendar content, copyrighted artwork beyond what the repository already licenses, or an image of another person's screen without permission. The project has no project-wide license yet; screenshot contributions must be clearly authorized by their owner. See [LICENSE-STATUS.md](../LICENSE-STATUS.md).

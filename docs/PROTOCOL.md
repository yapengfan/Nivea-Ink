# Protocol

Nivea Ink uses **JSON Schema V1.0** for public data packets and BLE GATT as the transport. This page is a conceptual overview for developers; the authoritative validation code is in `bridge/Bridge/protocol/` and the firmware receiver.

## Envelope

A public V1.0 module packet follows this shape:

```json
{
  "type": "music.current",
  "schemaVersion": 1,
  "source": "computer",
  "updatedAt": "2026-12-08T05:06:32.392+00:00",
  "data": { }
}
```

| Field | Meaning |
| --- | --- |
| `type` | Module/message type |
| `schemaVersion` | Must be `1` for this protocol version |
| `source` | Origin marker (for example `computer`) |
| `updatedAt` | ISO-8601 timestamp used by the device for freshness/TTL |
| `data` | Type-specific payload |

The Bridge validates JSON before publishing:

- UTF-8 JSON object, maximum 65536 bytes;
- no duplicate keys;
- finite numbers;
- required fields and type-specific constraints;
- `schemaVersion == 1`;
- type-specific cross-field checks (for example seven completed Usage days, newest-first feed order, music position, weather low/high).

Validation uses JSON Schema Draft 2020-12 plus explicit checks in `protocol/validate.py`.

## Public module types

The current public schema defines:

| Type | Data |
| --- | --- |
| `codex.quota` | Quota window, reset time and usage state |
| `codex.usage` | Account usage, today, recent days and totals |
| `codex.feed` | Recent local Codex session events |
| `music.current` | Windows or Android media session state and track (`computer` or `phone`) |
| `weather.current` | Current weather and optional five-day forecast |
| `calendar.today` | Today's events and next item |
| `github.repositories` | Public repository list, activity, commit/release metadata |

The Bridge also handles:

- **NEWS:** a `news.rss` envelope/view with feeds, items, freshness and source validation. NEWS is separate from the seven public-schema branches above.
- **Calendar range:** a device-specific `nivea.calendar.range` projection requested by the H716.
- **Calendar snapshot:** `nivea.calendar.snapshot` for the device calendar page/module context.
- **Usage observation:** `nivea.usage.observation` for the local today-token fallback.

Treat `nivea.*` device messages as internal transport contracts, not an invitation to change the public module payloads. Firmware and Bridge must be changed together for any protocol change.

## Android companion in V0.50

Android reuses `music.current`, `weather.current` and `news.rss`. The encrypted request characteristic advertises `mobile: 1` for the optional phone extensions. The app checks device support before sending `nivea.phone.github`, `nivea.phone.calendar` or `nivea.phone.range`. Calendar range replies follow the active request. Phone calendar and GitHub views stay in RAM and release their slots on disconnect. Windows continues to use its original payloads. The public schema is unchanged.

An ACK confirms admission to the device queue. A conflicting weather packet with the same observation time leaves the current data intact until a newer valid observation arrives. See [device handover](verification/UI-CLEAN-01-DEVICE-01.md).

## Status and freshness

Bridge module status values include:

- `live` — current data from the source;
- `cached` — last valid data reused;
- `stale` — data older than the freshness window;
- `partial_failure` — some sources failed, valid content retained;
- `empty` — source responded but has no items;
- `no_data` — no usable data;
- `unconfigured` — configuration absent;
- `error` — unrecoverable source/response error.

The device uses `updatedAt` and its own TTL/cache rules. A running Bridge does not imply that every module is live.

## BLE transport

```text
Bridge payload JSON
   → transport chunks + message id + length + CRC32
   → encrypted BLE GATT write/notification
   → H716 reassembles, verifies CRC, ACKs
   → receiver/cache/projection → page render
```

- The transport splits payloads according to the negotiated MTU.
- Each message has an ID/length/CRC32/chunk count.
- The H716 sends an ACK with status, message ID, length and CRC32.
- The Bridge treats a message as sent only after ACK; failed sends are retried.
- The device de-duplicates on message identity/CRC.
- A disconnect forces a later resend of the latest snapshots; a connection generation covers reconnects that complete between publisher polls.
- BLE security is LE Secure Connections + Bonding; application writes/ACK reads use encrypted characteristics. The H716 has no pairing PIN UI, so the bond uses Just Works; the link is encrypted but not MITM-authenticated.

## Calendar request

The H716 exposes a request characteristic containing a JSON object with `first`, `day` and `offset`. The Bridge reads it, strips only trailing NUL padding (firmware compatibility), validates UTF-8/JSON/object shape, and returns `nivea.calendar.range`. Invalid/body NUL data is rejected. The range projection preserves the real calendar state (`ready`, `empty`, `cached`, etc.).

## Diagnostic HTTP

The local listener is `127.0.0.1:8765` only. It serves simulator/diagnostic endpoints such as:

- `/api/v1/snapshot`
- `/api/v1/codex/usage`
- `/api/v1/codex/usage-today`
- `/api/v1/news/rss`
- `/api/v1/calendar/range`
- `/api/v1/github/repositories`

It is not exposed to the internet and is not the H716 production sync path. Do not publish request logs or bearer material.

## Compatibility rules

- Do not change public V1.0 payload semantics without a coordinated firmware/Bridge version change.
- Do not add private tokens, calendar URLs or credentials to packets, examples or logs.
- Keep `updatedAt` truthful; cached/partial data must retain its real timestamp and status.
- Do not fabricate a live packet to make a page look current.

See `bridge/Bridge/protocol/nivea-ink.schema.json`, `protocol/validate.py`, `bridge/Bridge/ble_transport/` and [Architecture](ARCHITECTURE.md).

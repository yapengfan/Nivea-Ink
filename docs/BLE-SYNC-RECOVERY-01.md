# BLE-SYNC-RECOVERY-01

Based on SYSTEM-01 (7674349). Fixes the four reproduced synchronization and diagnostics defects from SYSTEM-AUDIT-01.

- Publisher acknowledgements are scoped to the current transport connection generation. Failed modules are independently retried; a generation change during a send discards the old ledger.
- Computer and phone music share the V1 wire type music.current, but have independent publisher identities.
- A transport-only nivea.quota.snapshot envelope carries cached/stale status and the unchanged V1 quota packet. Live quota packets retain their existing wire format. The receiver unwraps the packet and uses the existing online/sourceStale flags and V1 validation. No public JSON Schema changes.
- The firmware updates the queue high-water mark after successful BLE enqueue on the existing application task.

Deployment: install the matching firmware before starting Bridge 0.1.12 so the receiver understands quota freshness envelopes. The new firmware continues to accept legacy live packets. Preserve all production configuration and bonds. Do not change the display pipeline, power policy or device-discovery behavior in this change.

Regression cases are included in test_ble_publisher.py. Build and deployment are separate from this source commit.

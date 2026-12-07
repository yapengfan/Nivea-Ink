"""Windows BLE Central / GATT Client PoC for Nivea Ink H716."""
import argparse
import asyncio
import json
import pathlib
import struct
import sys
import zlib
from bleak import BleakClient, BleakScanner

DEVICE_NAME = "Nivea-Ink-POC"
SERVICE_UUID = "4e495645-4100-4000-8000-000000000001"
RX_CHAR_UUID = "4e495645-4100-4000-8000-000000000002"
ACK_CHAR_UUID = "4e495645-4100-4000-8000-000000000003"

HEADER_STRUCT = struct.Struct("<2sHHHII")  # magic, msg_id, chunk_idx, chunk_total, total_len, crc32
MAGIC = b"NI"

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
EXAMPLES_DIR = REPO_ROOT / "bridge" / "Bridge" / "protocol" / "examples"


def pack_chunks(msg_id: int, payload: bytes, chunk_payload_size: int) -> tuple[list[bytes], int]:
    total_len = len(payload)
    if total_len == 0:
        raise ValueError("Payload must not be empty")
    crc32 = zlib.crc32(payload) & 0xFFFFFFFF
    slices = [
        payload[i : i + chunk_payload_size]
        for i in range(0, total_len, chunk_payload_size)
    ]
    chunk_total = len(slices)
    frames = [
        HEADER_STRUCT.pack(MAGIC, msg_id, idx, chunk_total, total_len, crc32) + chunk
        for idx, chunk in enumerate(slices)
    ]
    return frames, crc32


async def find_device(name: str, service_uuid: str, timeout: float):
    print(f"[BLE] Scanning for '{name}' (service={service_uuid}, timeout={timeout:.1f}s)...")
    target_uuid = service_uuid.lower()

    def matches(device, adv_data):
        dev_name = device.name or adv_data.local_name or ""
        uuids = [u.lower() for u in (adv_data.service_uuids or [])]
        return dev_name == name or target_uuid in uuids

    device = await BleakScanner.find_device_by_filter(matches, timeout=timeout)
    if device is None:
        raise RuntimeError(f"Device '{name}' not found within {timeout:.1f}s")
    print(f"[BLE] Found device: name={device.name!r} address={device.address}")
    return device


async def send_json_and_wait_ack(
    client: BleakClient,
    msg_id: int,
    payload: bytes,
    chunk_payload_size: int,
    ack_timeout: float,
) -> dict:
    ack_queue: asyncio.Queue[bytes] = asyncio.Queue()

    def on_ack(_sender, data: bytearray):
        ack_queue.put_nowait(bytes(data))

    await client.start_notify(ACK_CHAR_UUID, on_ack)
    try:
        effective_mtu = getattr(client, "mtu_size", 23) or 23
        max_chunk = max(16, min(chunk_payload_size, effective_mtu - 3 - HEADER_STRUCT.size))
        frames, crc32 = pack_chunks(msg_id, payload, max_chunk)
        print(
            f"[TX] msgId={msg_id} bytes={len(payload)} crc32=0x{crc32:08x} "
            f"chunks={len(frames)} chunkPayloadMax={max_chunk} (mtu={effective_mtu})"
        )
        for idx, frame in enumerate(frames):
            await client.write_gatt_char(RX_CHAR_UUID, frame, response=True)
            print(
                f"  -> sent chunk {idx + 1}/{len(frames)} "
                f"(frame={len(frame)}B, payload={len(frame) - HEADER_STRUCT.size}B)"
            )

        raw_ack = await asyncio.wait_for(ack_queue.get(), timeout=ack_timeout)
        ack_text = raw_ack.decode("utf-8", errors="replace")
        print(f"[ACK] Received: {ack_text}")
        ack = json.loads(ack_text)
        if ack.get("status") != "ok":
            raise RuntimeError(f"Device returned error ACK: {ack}")
        if ack.get("msgId") != msg_id or ack.get("len") != len(payload):
            raise RuntimeError(f"ACK mismatch: expected msgId={msg_id}, len={len(payload)}, got {ack}")
        return ack
    finally:
        await client.stop_notify(ACK_CHAR_UUID)


def load_json_bytes(path: pathlib.Path) -> bytes:
    obj = json.loads(path.read_text(encoding="utf-8"))
    # Compact UTF-8 JSON for compact transfer; H716 parses and prints full JSON.
    return json.dumps(obj, ensure_ascii=False, separators=(",", ":")).encode("utf-8")


async def run_suite(args: argparse.Namespace) -> int:
    if args.file:
        payloads = [(args.file.name, load_json_bytes(args.file))]
    elif args.json:
        obj = json.loads(args.json)
        payloads = [("inline", json.dumps(obj, ensure_ascii=False, separators=(",", ":")).encode("utf-8"))]
    else:
        small_path = EXAMPLES_DIR / "calendar.empty.json"
        large_path = EXAMPLES_DIR / "codex.feed.json"
        reconnect_path = EXAMPLES_DIR / "weather.current.json"
        payloads = [
            ("calendar.empty.json (single-packet)", load_json_bytes(small_path)),
            ("codex.feed.json (multi-chunk > MTU)", load_json_bytes(large_path)),
            ("weather.current.json (after-reconnect)", load_json_bytes(reconnect_path)),
        ]

    device = await find_device(args.name, SERVICE_UUID, args.scan_timeout)
    msg_id = args.start_msg_id

    if args.file or args.json:
        async with BleakClient(device, timeout=args.connect_timeout) as client:
            print(f"[BLE] Connected: {client.is_connected} (mtu={client.mtu_size})")
            await send_json_and_wait_ack(client, msg_id, payloads[0][1], args.chunk_size, args.ack_timeout)
        print("[BLE] Disconnected cleanly.")
        return 0

    # Full PoC acceptance sequence:
    # 1. Connect, send single/small JSON + large chunked JSON
    # 2. Disconnect
    # 3. Re-discover & reconnect, send another JSON
    print("\n=== Phase 1: Connect + Single & Multi-Chunk JSON ===")
    async with BleakClient(device, timeout=args.connect_timeout) as client:
        print(f"[BLE] Connected: {client.is_connected} (mtu={client.mtu_size})")
        for label, data in payloads[:2]:
            print(f"\n--- Sending {label} ---")
            await send_json_and_wait_ack(client, msg_id, data, args.chunk_size, args.ack_timeout)
            msg_id += 1
    print("[BLE] Phase 1 disconnected cleanly.")

    if not args.skip_reconnect:
        await asyncio.sleep(1.0)
        print("\n=== Phase 2: Reconnect Test ===")
        device2 = await find_device(args.name, SERVICE_UUID, args.scan_timeout)
        async with BleakClient(device2, timeout=args.connect_timeout) as client2:
            print(f"[BLE] Reconnected: {client2.is_connected} (mtu={client2.mtu_size})")
            label, data = payloads[2]
            print(f"\n--- Sending {label} ---")
            await send_json_and_wait_ack(client2, msg_id, data, args.chunk_size, args.ack_timeout)
        print("[BLE] Phase 2 disconnected cleanly.")

    print("\n[PASS] All BLE-POC-01 tests passed.")
    return 0


def parse_args() -> argparse.Namespace:
    p = argparse.ArgumentParser(description="Nivea Ink BLE-POC-01 Windows Test Client")
    p.add_argument("--name", default=DEVICE_NAME, help="Target BLE device name")
    p.add_argument("--file", type=pathlib.Path, help="Send a single JSON file")
    p.add_argument("--json", help="Send an inline JSON string")
    p.add_argument("--chunk-size", type=int, default=200, help="Max JSON bytes per BLE chunk")
    p.add_argument("--start-msg-id", type=int, default=1, help="Starting uint16 msgId")
    p.add_argument("--scan-timeout", type=float, default=10.0, help="BLE scan timeout (s)")
    p.add_argument("--connect-timeout", type=float, default=15.0, help="BLE connect timeout (s)")
    p.add_argument("--ack-timeout", type=float, default=10.0, help="ACK wait timeout (s)")
    p.add_argument("--skip-reconnect", action="store_true", help="Skip Phase 2 reconnect test")
    return p.parse_args()


if __name__ == "__main__":
    try:
        raise SystemExit(asyncio.run(run_suite(parse_args())))
    except KeyboardInterrupt:
        print("\n[BLE] Interrupted.")
        raise SystemExit(130)
    except Exception as exc:
        print(f"\n[FAIL] {exc}", file=sys.stderr)
        raise SystemExit(1)

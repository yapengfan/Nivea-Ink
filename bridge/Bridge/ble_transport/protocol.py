"""BLE-POC-01 wire framing, CRC32, and ACK parsing for Nivea Ink."""
from __future__ import annotations

from dataclasses import dataclass
import json
import struct
import threading
from typing import Any
import zlib

DEFAULT_DEVICE_NAME = "Nivea-Ink"
SERVICE_UUID = "4e495645-4100-4000-8000-000000000001"
RX_CHAR_UUID = "4e495645-4100-4000-8000-000000000002"
ACK_CHAR_UUID = "4e495645-4100-4000-8000-000000000003"
REQUEST_CHAR_UUID = "4e495645-4100-4000-8000-000000000004"

HEADER_STRUCT = struct.Struct("<2sHHHII")  # magic, msg_id, chunk_idx, chunk_total, total_len, crc32
HEADER_SIZE = HEADER_STRUCT.size
MAGIC = b"NI"
MAX_PAYLOAD_BYTES = 65536


class BleTransportError(RuntimeError):
    """Base error for Nivea Ink BLE transport operations."""


class BleConnectionError(BleTransportError):
    """Raised when BLE discovery, connection, or link state fails."""


class BleAckTimeoutError(BleTransportError, TimeoutError):
    """Raised when sending chunks or waiting for device ACK times out."""


class BleProtocolError(BleTransportError, ValueError):
    """Raised on invalid payload, framing, or device error ACK."""


@dataclass(frozen=True, slots=True)
class AckResult:
    """Parsed ACK notification returned by H716."""

    status: str
    msg_id: int
    length: int | None = None
    crc32: str | None = None
    chunks: int | None = None
    msg_type: str | None = None
    reason: str | None = None
    raw_text: str = ""


class MsgIdGenerator:
    """Thread-safe uint16 message ID sequence (1..65535)."""

    def __init__(self, start: int = 1) -> None:
        if not 1 <= start <= 0xFFFF:
            raise ValueError("start msg_id must be in 1..65535")
        self._lock = threading.Lock()
        self._next = start

    def next_id(self) -> int:
        with self._lock:
            current = self._next
            self._next = 1 if current >= 0xFFFF else current + 1
            return current


def encode_json_payload(payload: dict[str, Any] | list[Any] | str | bytes) -> bytes:
    """Encode JSON object/string/bytes into bounded UTF-8 bytes."""
    if isinstance(payload, (dict, list)):
        raw = json.dumps(
            payload,
            ensure_ascii=False,
            allow_nan=False,
            separators=(",", ":"),
        ).encode("utf-8")
    elif isinstance(payload, str):
        # Validate JSON syntax and normalize to UTF-8 bytes without altering semantics.
        parsed = json.loads(payload)
        if not isinstance(parsed, (dict, list)):
            raise BleProtocolError("Root JSON value must be an object or array")
        raw = payload.encode("utf-8")
    elif isinstance(payload, (bytes, bytearray)):
        raw = bytes(payload)
        parsed = json.loads(raw.decode("utf-8"))
        if not isinstance(parsed, (dict, list)):
            raise BleProtocolError("Root JSON value must be an object or array")
    else:
        raise BleProtocolError(f"Unsupported payload type: {type(payload).__name__}")

    if not raw:
        raise BleProtocolError("Payload must not be empty")
    if len(raw) > MAX_PAYLOAD_BYTES:
        raise BleProtocolError(
            f"Payload size {len(raw)} exceeds maximum {MAX_PAYLOAD_BYTES} bytes"
        )
    return raw


def pack_chunks(msg_id: int, payload: bytes, chunk_payload_size: int) -> tuple[list[bytes], int]:
    """Split UTF-8 payload into BLE frames prefixed with the 16-byte PoC header."""
    if not 1 <= msg_id <= 0xFFFF:
        raise BleProtocolError(f"msg_id out of uint16 range: {msg_id}")
    if not payload or len(payload) > MAX_PAYLOAD_BYTES:
        raise BleProtocolError(f"Invalid payload length: {len(payload)}")
    if chunk_payload_size < 1:
        raise BleProtocolError(f"chunk_payload_size must be >= 1, got {chunk_payload_size}")

    total_len = len(payload)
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


def parse_ack(raw_data: bytes) -> AckResult:
    """Decode an ACK/NACK JSON notification emitted by H716."""
    text = raw_data.decode("utf-8", errors="replace")
    try:
        obj = json.loads(text)
    except ValueError as exc:
        raise BleProtocolError(f"Invalid ACK JSON from device: {text!r}") from exc
    if not isinstance(obj, dict) or "status" not in obj or "msgId" not in obj:
        raise BleProtocolError(f"Malformed ACK envelope: {text!r}")

    return AckResult(
        status=str(obj["status"]),
        msg_id=int(obj["msgId"]),
        length=int(obj["len"]) if "len" in obj and obj["len"] is not None else None,
        crc32=str(obj["crc32"]) if "crc32" in obj and obj["crc32"] is not None else None,
        chunks=int(obj["chunks"]) if "chunks" in obj and obj["chunks"] is not None else None,
        msg_type=str(obj["type"]) if "type" in obj and obj["type"] is not None else None,
        reason=str(obj["reason"]) if "reason" in obj and obj["reason"] is not None else None,
        raw_text=text,
    )


def parse_calendar_request(raw_data: bytes) -> dict[str, Any]:
    """Decode the read-only H716 calendar request characteristic.

    BLE-FIX-01: older firmware wrote this JSON through a char-array template
    whose length included the terminating NUL. Only trailing NUL padding is
    removed here; embedded NUL bytes or any other trailing data still fail as
    invalid JSON. The request itself remains a JSON object.
    """
    try:
        text = bytes(raw_data).decode("utf-8")
    except UnicodeDecodeError as exc:
        raise BleProtocolError(f"Calendar request is not valid UTF-8: {raw_data!r}") from exc

    text = text.rstrip("\x00")
    if not text.strip():
        raise BleProtocolError("Calendar request is empty")

    try:
        value = json.loads(text)
    except ValueError as exc:
        raise BleProtocolError(f"Invalid calendar request JSON: {text!r}") from exc
    if not isinstance(value, dict):
        raise BleProtocolError(f"Calendar request must be a JSON object: {text!r}")
    return value

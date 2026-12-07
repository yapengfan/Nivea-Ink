"""Reusable Windows BLE transport for Nivea Ink Bridge."""
from __future__ import annotations

import asyncio
from dataclasses import dataclass
from enum import Enum
import logging
import threading
import time
from typing import Any, Callable

from bleak import BleakClient, BleakScanner

from .protocol import (
    ACK_CHAR_UUID,
    DEFAULT_DEVICE_NAME,
    HEADER_SIZE,
    RX_CHAR_UUID,
    SERVICE_UUID,
    AckResult,
    BleAckTimeoutError,
    BleConnectionError,
    BleProtocolError,
    BleTransportError,
    MsgIdGenerator,
    encode_json_payload,
    pack_chunks,
    parse_ack,
)

logger = logging.getLogger(__name__)


class ConnectionState(str, Enum):
    DISCONNECTED = "disconnected"
    SCANNING = "scanning"
    CONNECTING = "connecting"
    CONNECTED = "connected"
    RECONNECTING = "reconnecting"
    CLOSING = "closing"


@dataclass(frozen=True, slots=True)
class TransportConfig:
    service_uuid: str = SERVICE_UUID
    rx_char_uuid: str = RX_CHAR_UUID
    ack_char_uuid: str = ACK_CHAR_UUID
    device_name: str | None = DEFAULT_DEVICE_NAME
    device_address: str | None = None
    scan_timeout: float = 10.0
    connect_timeout: float = 15.0
    write_timeout: float = 5.0
    ack_timeout: float = 10.0
    chunk_size: int = 200
    auto_reconnect: bool = True
    reconnect_backoff_initial: float = 1.0
    reconnect_backoff_max: float = 30.0
    start_msg_id: int = 1


@dataclass(frozen=True, slots=True)
class ConnectionStatus:
    state: ConnectionState
    connected: bool
    device_name: str | None
    device_address: str | None
    mtu_size: int
    last_error: str | None
    last_connected_at: float | None
    last_ack_at: float | None
    reconnect_attempts: int
    messages_sent: int


class BleTransport:
    """Thread-safe synchronous facade over a dedicated Bleak asyncio loop."""

    def __init__(
        self,
        config: TransportConfig | None = None,
        *,
        on_status_change: Callable[[ConnectionStatus], None] | None = None,
    ) -> None:
        self.config = config or TransportConfig()
        self._on_status_change = on_status_change
        self._msg_ids = MsgIdGenerator(self.config.start_msg_id)

        self._status_lock = threading.Lock()
        self._status = ConnectionStatus(
            state=ConnectionState.DISCONNECTED,
            connected=False,
            device_name=None,
            device_address=self.config.device_address,
            mtu_size=23,
            last_error=None,
            last_connected_at=None,
            last_ack_at=None,
            reconnect_attempts=0,
            messages_sent=0,
        )

        self._loop_lock = threading.Lock()
        self._loop: asyncio.AbstractEventLoop | None = None
        self._loop_thread: threading.Thread | None = None

        # Owned exclusively by self._loop:
        self._client: BleakClient | None = None
        self._op_lock: asyncio.Lock | None = None
        self._tx_lock: asyncio.Lock | None = None
        self._reconnect_task: asyncio.Task[None] | None = None
        self._pending_acks: dict[int, asyncio.Future[AckResult]] = {}
        self._active_msg_id: int | None = None
        self._manual_disconnect = False
        self._closed = False

    @property
    def connection_status(self) -> ConnectionStatus:
        with self._status_lock:
            return self._status

    @property
    def is_connected(self) -> bool:
        with self._status_lock:
            return self._status.connected

    def connect(self, timeout: float | None = None) -> ConnectionStatus:
        """Scan for H716 (by Service UUID), establish connection, and subscribe to ACK."""
        self._ensure_not_closed()
        wait = timeout if timeout is not None else (
            self.config.scan_timeout + self.config.connect_timeout + 5.0
        )
        return self._run(self._connect_public(timeout), timeout=wait)

    def disconnect(self) -> None:
        """Actively disconnect and suppress automatic reconnect until connect()/reconnect()."""
        if not self._loop_started():
            self._update_status(state=ConnectionState.DISCONNECTED, connected=False)
            return
        self._run(self._disconnect_public(), timeout=15.0)

    def reconnect(self, timeout: float | None = None) -> ConnectionStatus:
        """Drop any existing link and establish a fresh BLE connection."""
        self._ensure_not_closed()
        wait = timeout if timeout is not None else (
            self.config.scan_timeout + self.config.connect_timeout + 10.0
        )
        return self._run(self._reconnect_public(timeout), timeout=wait)

    def send(
        self,
        payload: dict[str, Any] | list[Any] | str | bytes,
        *,
        timeout: float | None = None,
    ) -> AckResult:
        """Send a UTF-8 JSON payload using BLE-POC-01 framing and wait for H716 ACK."""
        self._ensure_not_closed()
        raw_bytes = encode_json_payload(payload)
        ack_timeout = timeout if timeout is not None else self.config.ack_timeout
        overall_timeout = (
            self.config.scan_timeout
            + self.config.connect_timeout
            + ack_timeout
            + 15.0
        )
        return self._run(self._send_async(raw_bytes, ack_timeout), timeout=overall_timeout)

    def close(self) -> None:
        """Disconnect cleanly and shut down the background Bleak event loop thread."""
        if self._closed:
            return
        self._closed = True
        if self._loop_started():
            try:
                self._run(self._close_async(), timeout=15.0)
            except Exception:
                logger.debug("Ignoring error during BleTransport.close()", exc_info=True)
            with self._loop_lock:
                loop = self._loop
                thread = self._loop_thread
                if loop is not None and not loop.is_closed():
                    loop.call_soon_threadsafe(loop.stop)
                if thread is not None and thread.is_alive() and thread is not threading.current_thread():
                    thread.join(timeout=5.0)
                self._loop = None
                self._loop_thread = None
        self._update_status(state=ConnectionState.DISCONNECTED, connected=False)

    def __enter__(self) -> BleTransport:
        self.connect()
        return self

    def __exit__(self, _exc_type, _exc, _tb) -> None:
        self.close()

    def _ensure_not_closed(self) -> None:
        if self._closed:
            raise BleConnectionError("BleTransport has been closed")

    def _loop_started(self) -> bool:
        with self._loop_lock:
            return self._loop is not None and self._loop_thread is not None and self._loop_thread.is_alive()

    def _ensure_loop(self) -> asyncio.AbstractEventLoop:
        with self._loop_lock:
            if self._loop is not None and self._loop_thread is not None and self._loop_thread.is_alive():
                return self._loop

            ready = threading.Event()
            loop_holder: list[asyncio.AbstractEventLoop] = []

            def run_loop() -> None:
                loop = asyncio.new_event_loop()
                asyncio.set_event_loop(loop)
                self._op_lock = asyncio.Lock()
                self._tx_lock = asyncio.Lock()
                loop_holder.append(loop)
                ready.set()
                try:
                    loop.run_forever()
                finally:
                    pending = asyncio.all_tasks(loop)
                    for task in pending:
                        task.cancel()
                    if pending:
                        loop.run_until_complete(asyncio.gather(*pending, return_exceptions=True))
                    loop.close()

            thread = threading.Thread(target=run_loop, name="nivea-ble-transport", daemon=True)
            thread.start()
            ready.wait()
            self._loop = loop_holder[0]
            self._loop_thread = thread
            return self._loop

    def _run(self, coro: Any, *, timeout: float) -> Any:
        loop = self._ensure_loop()
        if threading.current_thread() is self._loop_thread:
            raise BleTransportError("Synchronous BleTransport methods must not be called from the BLE loop thread")
        future = asyncio.run_coroutine_threadsafe(coro, loop)
        try:
            return future.result(timeout=timeout)
        except TimeoutError as exc:
            future.cancel()
            raise BleAckTimeoutError(f"BLE operation timed out after {timeout:.1f}s") from exc

    def _update_status(self, **changes: Any) -> ConnectionStatus:
        callback = self._on_status_change
        with self._status_lock:
            current = self._status
            updated = ConnectionStatus(
                state=changes.get("state", current.state),
                connected=changes.get("connected", current.connected),
                device_name=changes.get("device_name", current.device_name),
                device_address=changes.get("device_address", current.device_address),
                mtu_size=changes.get("mtu_size", current.mtu_size),
                last_error=changes.get("last_error", current.last_error),
                last_connected_at=changes.get("last_connected_at", current.last_connected_at),
                last_ack_at=changes.get("last_ack_at", current.last_ack_at),
                reconnect_attempts=changes.get("reconnect_attempts", current.reconnect_attempts),
                messages_sent=changes.get("messages_sent", current.messages_sent),
            )
            self._status = updated
        if callback is not None:
            try:
                callback(updated)
            except Exception:
                logger.exception("on_status_change callback failed")
        return updated

    async def _cancel_reconnect_task(self) -> None:
        task = self._reconnect_task
        if task is not None and not task.done() and task is not asyncio.current_task():
            task.cancel()
            try:
                await task
            except asyncio.CancelledError:
                pass
        if task is not asyncio.current_task():
            self._reconnect_task = None

    async def _connect_public(self, timeout: float | None) -> ConnectionStatus:
        self._manual_disconnect = False
        await self._cancel_reconnect_task()
        assert self._op_lock is not None
        async with self._op_lock:
            return await self._connect_locked(timeout=timeout)

    async def _disconnect_public(self) -> None:
        self._manual_disconnect = True
        await self._cancel_reconnect_task()
        assert self._op_lock is not None
        async with self._op_lock:
            await self._disconnect_locked(state=ConnectionState.DISCONNECTED, error=None)

    async def _reconnect_public(self, timeout: float | None) -> ConnectionStatus:
        self._manual_disconnect = False
        await self._cancel_reconnect_task()
        assert self._op_lock is not None
        async with self._op_lock:
            await self._disconnect_locked(state=ConnectionState.RECONNECTING, error=None)
            return await self._connect_locked(timeout=timeout)

    async def _close_async(self) -> None:
        self._manual_disconnect = True
        self._update_status(state=ConnectionState.CLOSING)
        await self._cancel_reconnect_task()
        assert self._op_lock is not None
        async with self._op_lock:
            await self._disconnect_locked(state=ConnectionState.DISCONNECTED, error=None)

    async def _find_target_device(self, scan_timeout: float):
        target_uuid = self.config.service_uuid.lower()
        target_addr = self.config.device_address.lower() if self.config.device_address else None
        target_name = self.config.device_name

        def matches(device, adv_data) -> bool:
            if target_addr is not None:
                return (device.address or "").lower() == target_addr
            uuids = [u.lower() for u in (adv_data.service_uuids or [])]
            if target_uuid in uuids:
                return True
            if target_name:
                dev_name = device.name or adv_data.local_name or ""
                return dev_name == target_name
            return False

        device = await BleakScanner.find_device_by_filter(matches, timeout=scan_timeout)
        if device is None:
            raise BleConnectionError(
                f"H716 BLE device not found (service={self.config.service_uuid}, timeout={scan_timeout:.1f}s)"
            )
        return device

    async def _connect_locked(self, timeout: float | None = None) -> ConnectionStatus:
        if self._client is not None and self._client.is_connected:
            return self.connection_status

        scan_timeout = self.config.scan_timeout if timeout is None else min(timeout, self.config.scan_timeout)
        conn_timeout = self.config.connect_timeout if timeout is None else timeout

        self._update_status(state=ConnectionState.SCANNING, connected=False, last_error=None)
        try:
            device = await self._find_target_device(scan_timeout)
            self._update_status(
                state=ConnectionState.CONNECTING,
                device_name=device.name or self.config.device_name,
                device_address=device.address,
            )

            client = BleakClient(
                device,
                disconnected_callback=self._on_ble_disconnected,
                timeout=conn_timeout,
            )
            await client.connect()
            await client.start_notify(self.config.ack_char_uuid, self._on_ack_notification)
        except Exception as exc:
            await self._safe_cleanup_client(locals().get("client"))
            self._update_status(
                state=ConnectionState.DISCONNECTED,
                connected=False,
                last_error=str(exc),
            )
            if isinstance(exc, BleTransportError):
                raise
            raise BleConnectionError(f"BLE connect failed: {exc}") from exc

        self._client = client
        mtu = int(getattr(client, "mtu_size", 23) or 23)
        return self._update_status(
            state=ConnectionState.CONNECTED,
            connected=True,
            device_name=device.name or self.config.device_name,
            device_address=device.address,
            mtu_size=mtu,
            last_error=None,
            last_connected_at=time.time(),
            reconnect_attempts=0,
        )

    async def _safe_cleanup_client(self, client: BleakClient | None) -> None:
        if client is None:
            return
        try:
            if client.is_connected:
                try:
                    await client.stop_notify(self.config.ack_char_uuid)
                except Exception:
                    pass
                await client.disconnect()
        except Exception:
            pass

    async def _disconnect_locked(self, *, state: ConnectionState, error: str | None) -> None:
        client = self._client
        self._client = None
        self._fail_pending_acks(BleConnectionError("BLE disconnected"))
        await self._safe_cleanup_client(client)
        self._update_status(state=state, connected=False, last_error=error)

    def _on_ble_disconnected(self, client: BleakClient) -> None:
        if self._loop is None or self._loop.is_closed():
            return

        def handle() -> None:
            if self._client is not client:
                return
            self._client = None
            self._fail_pending_acks(BleConnectionError("BLE connection lost"))
            if self._closed or self._manual_disconnect:
                self._update_status(state=ConnectionState.DISCONNECTED, connected=False)
                return
            if self.config.auto_reconnect:
                self._update_status(
                    state=ConnectionState.RECONNECTING,
                    connected=False,
                    last_error="BLE link disconnected",
                )
                if self._reconnect_task is None or self._reconnect_task.done():
                    self._reconnect_task = asyncio.create_task(self._reconnect_loop())
            else:
                self._update_status(
                    state=ConnectionState.DISCONNECTED,
                    connected=False,
                    last_error="BLE link disconnected",
                )

        self._loop.call_soon_threadsafe(handle)

    async def _reconnect_loop(self) -> None:
        delay = self.config.reconnect_backoff_initial
        attempts = 0
        try:
            while not self._closed and not self._manual_disconnect and self.config.auto_reconnect:
                attempts += 1
                self._update_status(
                    state=ConnectionState.RECONNECTING,
                    connected=False,
                    reconnect_attempts=attempts,
                )
                try:
                    assert self._op_lock is not None
                    async with self._op_lock:
                        if self._closed or self._manual_disconnect:
                            return
                        await self._connect_locked()
                        return
                except Exception as exc:
                    self._update_status(
                        state=ConnectionState.RECONNECTING,
                        connected=False,
                        reconnect_attempts=attempts,
                        last_error=str(exc),
                    )
                    await asyncio.sleep(delay)
                    delay = min(self.config.reconnect_backoff_max, delay * 2.0)
        except asyncio.CancelledError:
            raise

    def _on_ack_notification(self, _sender: Any, data: bytearray) -> None:
        try:
            ack = parse_ack(bytes(data))
        except BleProtocolError as exc:
            logger.warning("Failed to parse ACK notification: %s", exc)
            return

        fut = self._pending_acks.get(ack.msg_id)
        if fut is None and ack.msg_id == 0 and self._active_msg_id is not None:
            fut = self._pending_acks.get(self._active_msg_id)
        if fut is None or fut.done():
            logger.debug("Ignoring unsolicited ACK: %s", ack.raw_text)
            return

        if ack.status != "ok":
            fut.set_exception(
                BleProtocolError(
                    f"Device rejected msgId={ack.msg_id}: reason={ack.reason or 'unknown'}"
                )
            )
            return
        fut.set_result(ack)

    def _fail_pending_acks(self, exc: Exception) -> None:
        for fut in list(self._pending_acks.values()):
            if not fut.done():
                fut.set_exception(exc)
        self._pending_acks.clear()
        self._active_msg_id = None

    async def _send_async(self, payload: bytes, ack_timeout: float) -> AckResult:
        assert self._op_lock is not None and self._tx_lock is not None
        async with self._tx_lock:
            async with self._op_lock:
                if self._client is None or not self._client.is_connected:
                    if not self.config.auto_reconnect or self._manual_disconnect:
                        raise BleConnectionError("BLE transport is not connected")
                    await self._connect_locked()
                client = self._client
                if client is None or not client.is_connected:
                    raise BleConnectionError("BLE transport is not connected")

            msg_id = self._msg_ids.next_id()
            effective_mtu = int(getattr(client, "mtu_size", 23) or 23)
            max_chunk = max(16, min(self.config.chunk_size, effective_mtu - 3 - HEADER_SIZE))
            frames, crc32 = pack_chunks(msg_id, payload, max_chunk)

            loop = asyncio.get_running_loop()
            ack_future: asyncio.Future[AckResult] = loop.create_future()
            self._pending_acks[msg_id] = ack_future
            self._active_msg_id = msg_id
            try:
                for frame in frames:
                    try:
                        await asyncio.wait_for(
                            client.write_gatt_char(self.config.rx_char_uuid, frame, response=True),
                            timeout=self.config.write_timeout,
                        )
                    except TimeoutError as exc:
                        raise BleAckTimeoutError(
                            f"BLE write timed out for msgId={msg_id} after {self.config.write_timeout:.1f}s"
                        ) from exc
                    except Exception as exc:
                        raise BleConnectionError(f"BLE write failed for msgId={msg_id}: {exc}") from exc

                try:
                    ack = await asyncio.wait_for(ack_future, timeout=ack_timeout)
                except TimeoutError as exc:
                    raise BleAckTimeoutError(
                        f"Timed out waiting for H716 ACK (msgId={msg_id}, timeout={ack_timeout:.1f}s)"
                    ) from exc

                if ack.msg_id != msg_id or ack.length != len(payload):
                    raise BleProtocolError(
                        f"ACK mismatch: expected msgId={msg_id} len={len(payload)}, got {ack.raw_text}"
                    )
                if ack.crc32 is not None and ack.crc32.lower() != f"{crc32:08x}":
                    raise BleProtocolError(
                        f"ACK CRC32 mismatch: expected {crc32:08x}, got {ack.crc32}"
                    )

                current = self.connection_status
                self._update_status(
                    last_ack_at=time.time(),
                    messages_sent=current.messages_sent + 1,
                )
                return ack
            finally:
                self._pending_acks.pop(msg_id, None)
                if self._active_msg_id == msg_id:
                    self._active_msg_id = None

"""Reusable Windows BLE transport for Nivea Ink Bridge."""
from __future__ import annotations

import asyncio
from dataclasses import dataclass
from enum import Enum
import inspect
import logging
import sys
import threading
import time
from typing import Any, Callable

from bleak import BleakClient, BleakScanner

from .protocol import (
    ACK_CHAR_UUID,
    DEFAULT_DEVICE_NAME,
    HEADER_SIZE,
    REQUEST_CHAR_UUID,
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
    parse_calendar_request,
)

logger = logging.getLogger(__name__)

PAIRING_KEYS = ("pair", "auth", "encrypt", "insufficient", "protect")


def _bleak_supports_pairing() -> bool:
    """Bleak 1.0+ pairs through the BleakClient constructor argument."""
    try:
        parameters = inspect.signature(BleakClient.__init__).parameters
    except (TypeError, ValueError):
        return False
    return "pair" in parameters


def _is_security_error(exc: BaseException) -> bool:
    text = f"{type(exc).__name__}: {exc}".lower()
    return any(key in text for key in PAIRING_KEYS)


def _security_hint(exc: BaseException) -> str:
    return (
        f"{exc}. The H716 requires an encrypted bonded link. Remove any stale "
        "Nivea-Ink entry in Windows Bluetooth settings, then retry so the Bridge "
        "can pair again."
    )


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
    request_char_uuid: str = REQUEST_CHAR_UUID
    device_name: str | None = DEFAULT_DEVICE_NAME
    device_address: str | None = None
    scan_timeout: float = 10.0
    connect_timeout: float = 15.0
    write_timeout: float = 5.0
    ack_timeout: float = 10.0
    chunk_size: int = 512 - HEADER_SIZE  # GATT attribute limit, including our header
    auto_reconnect: bool = True
    # Pair through Windows before the GATT session. The H716 requires an
    # encrypted link, so pairing is on by default.
    pair: bool = True
    allow_unpaired_fallback: bool = True
    encryption_timeout: float = 3.0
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
    # paired / unpaired / disabled / unsupported / unknown
    pairing: str = "unknown"
    # Incremented after every successful connection; lets publishers notice an
    # auto-reconnect that completed between two publish polls.
    generation: int = 0


async def _windows_connected_peer(name: str, address: str | None):
    """Return a unique already-connected bonded peer. Never start a new pairing here."""
    from bleak.backends.device import BLEDevice
    from winrt.windows.devices.bluetooth import BluetoothConnectionStatus, BluetoothLEDevice
    from winrt.windows.devices.enumeration import DeviceInformation

    connected = BluetoothConnectionStatus.CONNECTED
    selector = BluetoothLEDevice.get_device_selector_from_connection_status(connected)
    candidates = {}
    for item in await DeviceInformation.find_all_async(selector, []):
        if item.name != name or not item.pairing.is_paired:
            continue
        peer = await BluetoothLEDevice.from_id_async(item.id)
        if peer is None:
            continue
        try:
            if peer.connection_status != connected or peer.name != name:
                continue
            mac = int(peer.bluetooth_address).to_bytes(6, "big").hex(":")
            if address and mac != address:
                continue
            # WinRT Bleak uses a BLEDevice's address without starting another scan.
            candidates[mac] = BLEDevice(mac.upper(), name, None)
        finally:
            peer.close()
    return next(iter(candidates.values())) if len(candidates) == 1 else None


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
        self._pair_supported = _bleak_supports_pairing()
        self._connection_generation = 0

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
            pairing="unknown",
            generation=0,
        )

        self._loop_lock = threading.Lock()
        self._loop: asyncio.AbstractEventLoop | None = None
        self._loop_thread: threading.Thread | None = None

        # Owned exclusively by self._loop:
        self._client: BleakClient | None = None
        self._legacy_chunks = False
        self._last_connected_address: str | None = None
        self._verified_peer = None
        self._direct_peer = None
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

    @property
    def recovery_active(self) -> bool:
        # Publisher hint only. Explicit connect calls still serialize on _op_lock.
        task = self._reconnect_task
        return task is not None and not task.done()

    def connect(self, timeout: float | None = None) -> ConnectionStatus:
        """Scan for H716 (by Service UUID), establish connection, and subscribe to ACK."""
        self._ensure_not_closed()
        wait = timeout if timeout is not None else (
            self.config.scan_timeout + self.config.connect_timeout + 5.0
        )
        return self._run(self._connect_public(timeout), timeout=wait)

    def read_calendar_request(self):
        return self._run(self._read_calendar_request(), timeout=10.0)

    async def _read_calendar_request(self):
        if self._client is None or not self._client.is_connected:
            raise BleConnectionError("BLE transport is not connected")
        raw = await self._client.read_gatt_char(self.config.request_char_uuid)
        return parse_calendar_request(bytes(raw))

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
            # Windows may report MTU 23; in that case each frame carries four bytes.
            + ((len(raw_bytes) + 3) // 4) * self.config.write_timeout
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
                pairing=changes.get("pairing", current.pairing),
                generation=changes.get("generation", current.generation),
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
        # The publisher may call connect while auto-reconnect owns this lock.
        # Let the existing scan/GATT setup finish and reuse its connection.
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
        saw_service = False
        self._direct_peer = None

        def matches(device, adv_data) -> bool:
            nonlocal saw_service
            address = (device.address or "").lower()
            if target_addr and address != target_addr:
                return False
            if target_uuid not in {uuid.lower() for uuid in (adv_data.service_uuids or [])}:
                return False
            saw_service = True
            name = adv_data.local_name or device.name
            if target_name is None or name == target_name:
                return True
            # The prototype shares this UUID. Only an address that already
            # passed the GATT handshake may reconnect without a scan-response name.
            return not name and address == self._last_connected_address

        device = await BleakScanner.find_device_by_filter(matches, timeout=scan_timeout)
        # Windows can restore a bonded link before our scanner sees a packet.
        # The H716 then stops advertising. Still require the GATT service, the
        # encrypted ACK read and a fresh subscription before publishing anything.
        if (device is None and not saw_service and sys.platform == "win32"
                and target_name and self.config.pair and self._pair_supported):
            address = target_addr or self._last_connected_address
            known = self._verified_peer
            if known is not None and known.address.lower() == address:
                device = known
            else:
                try:
                    device = await asyncio.wait_for(
                        _windows_connected_peer(target_name, address), timeout=2.0)
                except Exception as exc:
                    logger.debug("Connected Windows peer lookup unavailable: %s", exc)
            if device is not None:
                self._direct_peer = device
                logger.info("H716 not advertising; opening known Windows GATT peer")
        if device is None:
            detail = "service seen; no matching device name" if saw_service else "no matching service advertisement"
            raise BleConnectionError(
                f"H716 BLE device not found (service={self.config.service_uuid}, "
                f"timeout={scan_timeout:.1f}s): {detail}"
            )
        return device

    async def _connect_locked(self, timeout: float | None = None) -> ConnectionStatus:
        if self._client is not None and self._client.is_connected:
            return self.connection_status

        scan_timeout = self.config.scan_timeout if timeout is None else min(timeout, self.config.scan_timeout)
        conn_timeout = self.config.connect_timeout if timeout is None else timeout

        self._update_status(state=ConnectionState.SCANNING, connected=False, last_error=None)
        client = None
        pairing = self._initial_pairing_state()
        try:
            device = await self._find_target_device(scan_timeout)
            self._update_status(
                state=ConnectionState.CONNECTING,
                device_name=device.name or self.config.device_name,
                device_address=device.address,
            )
            client, pairing = await self._open_client(device, conn_timeout)
        except Exception as exc:
            await self._safe_cleanup_client(client)
            if pairing == "unknown":
                pairing = self.connection_status.pairing
            self._update_status(
                state=ConnectionState.DISCONNECTED,
                connected=False,
                pairing=pairing,
                last_error=str(exc),
            )
            if isinstance(exc, BleTransportError):
                raise
            raise BleConnectionError(f"BLE connect failed: {exc}") from exc

        self._client = client
        self._legacy_chunks = False
        self._last_connected_address = device.address.lower() if device.address else None
        self._verified_peer = device if pairing == "paired" else None
        mtu = int(getattr(client, "mtu_size", 23) or 23)
        self._connection_generation += 1
        return self._update_status(
            state=ConnectionState.CONNECTED,
            connected=True,
            device_name=device.name or self.config.device_name,
            device_address=device.address,
            mtu_size=mtu,
            last_error=None,
            last_connected_at=time.time(),
            reconnect_attempts=0,
            pairing=pairing,
            generation=self._connection_generation,
        )

    def _initial_pairing_state(self) -> str:
        if not self.config.pair:
            return "disabled"
        if not self._pair_supported:
            return "unsupported"
        return "unknown"

    async def _open_client(self, device, conn_timeout: float) -> tuple[BleakClient, str]:
        """Connect with Windows pairing first, then fall back once if pairing fails."""
        want_pair = self.config.pair and self._pair_supported
        pairing = "paired" if want_pair else self._initial_pairing_state()
        try:
            return await self._connect_client(device, conn_timeout, pair=want_pair), pairing
        except Exception as exc:
            if not want_pair or not self.config.allow_unpaired_fallback:
                raise
            if not _is_security_error(exc):
                raise
            logger.warning(
                "BLE pairing with %s failed (%s); retrying without pairing",
                getattr(device, "address", "?"),
                exc,
            )
            self._update_status(pairing="unpaired", last_error=str(exc))
            try:
                client = await self._connect_client(device, conn_timeout, pair=False)
            except Exception as fallback:
                raise BleConnectionError(
                    f"BLE pairing failed ({exc}); the unpaired fallback also failed ({fallback}). "
                    "Check the H716 bond and remove a stale Nivea-Ink entry in Windows Bluetooth settings."
                ) from fallback
            return client, "unpaired"

    async def _connect_client(self, device, conn_timeout: float, *, pair: bool) -> BleakClient:
        kwargs: dict[str, Any] = {
            "disconnected_callback": self._on_ble_disconnected,
            "timeout": conn_timeout,
        }
        if pair:
            kwargs["pair"] = True
        client = BleakClient(device, **kwargs)
        try:
            await client.connect()
            if device is self._direct_peer:
                service = client.services.get_service(self.config.service_uuid)
                if service is None or not all(service.get_characteristic(uuid) is not None for uuid in
                                              (self.config.rx_char_uuid, self.config.ack_char_uuid)):
                    raise BleConnectionError("Known peer does not provide the H716 GATT service")
            await client.start_notify(self.config.ack_char_uuid, self._on_ack_notification)
            if self.config.pair:
                await self._await_encrypted_link(client)
            if not client.is_connected:
                raise BleConnectionError("BLE link disconnected during GATT setup")
        except (Exception, asyncio.CancelledError):
            await self._safe_cleanup_client(client)
            raise
        return client

    async def _await_encrypted_link(self, client: BleakClient) -> None:
        """Probe a READ_ENC characteristic so the first send sees an encrypted link."""
        loop = asyncio.get_running_loop()
        deadline = loop.time() + self.config.encryption_timeout
        last: Exception | None = None
        while True:
            remaining = max(0.2, min(2.0, deadline - loop.time()))
            try:
                await asyncio.wait_for(
                    client.read_gatt_char(self.config.ack_char_uuid), timeout=remaining
                )
                return
            except Exception as exc:
                last = exc
                if loop.time() >= deadline:
                    break
                await asyncio.sleep(0.1)
        if last is not None and _is_security_error(last):
            raise BleConnectionError(_security_hint(last)) from last
        raise BleConnectionError(f"BLE link is not encrypted: {last}") from last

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
                try:
                    assert self._op_lock is not None
                    async with self._op_lock:
                        if self._closed or self._manual_disconnect:
                            return
                        # A publisher may have connected while we were in backoff.
                        if self._client is not None and self._client.is_connected:
                            return
                        attempts += 1
                        self._update_status(
                            state=ConnectionState.RECONNECTING,
                            connected=False,
                            reconnect_attempts=attempts,
                        )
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
        except (ValueError, TypeError, OverflowError):
            # A notification may be shortened to the negotiated ATT MTU.
            # The full JSON remains available as the characteristic's read value.
            logger.debug("Incomplete or invalid ACK notification")
            return
        self._resolve_ack(ack)

    def _resolve_ack(self, ack: AckResult) -> None:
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

    async def _wait_for_ack(self, client, msg_id, ack_future, timeout) -> AckResult:
        loop = asyncio.get_running_loop()
        deadline = loop.time() + timeout
        while True:
            remaining = deadline - loop.time()
            if remaining <= 0:
                raise BleAckTimeoutError(
                    f"Timed out waiting for H716 ACK (msgId={msg_id}, timeout={timeout:.1f}s)"
                )
            done, _ = await asyncio.wait({ack_future}, timeout=min(0.25, remaining))
            if done:
                return ack_future.result()
            remaining = deadline - loop.time()
            if remaining <= 0:
                continue
            try:
                raw = await asyncio.wait_for(
                    client.read_gatt_char(self.config.ack_char_uuid), timeout=remaining
                )
            except TimeoutError:
                continue
            except Exception as exc:
                if not client.is_connected:
                    raise BleConnectionError("BLE disconnected while waiting for ACK") from exc
                if _is_security_error(exc):
                    raise BleConnectionError(_security_hint(exc)) from exc
                logger.debug("GATT ACK read failed", exc_info=True)
                continue
            try:
                ack = parse_ack(bytes(raw))
            except (ValueError, TypeError, OverflowError):
                continue
            # Read may still return the previous message or the boot marker.
            if ack.msg_id == msg_id:
                self._resolve_ack(ack)
            if ack_future.done():
                return ack_future.result()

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
            try:
                mtu = client.mtu_size
            except Exception:
                # Backend may not expose negotiated MTU yet.
                mtu = None
            if not isinstance(mtu, int) or not 23 <= mtu <= 517:
                mtu = 23
            cap = 200 if self._legacy_chunks else 512 - HEADER_SIZE
            max_chunk = max(1, min(self.config.chunk_size, cap, mtu - 3 - HEADER_SIZE))
            started = time.perf_counter()
            frames, crc32 = pack_chunks(msg_id, payload, max_chunk)

            loop = asyncio.get_running_loop()
            ack_future: asyncio.Future[AckResult] = loop.create_future()
            self._pending_acks[msg_id] = ack_future
            self._active_msg_id = msg_id
            try:
                index = 0
                while index < len(frames):
                    frame = frames[index]
                    try:
                        await asyncio.wait_for(
                            client.write_gatt_char(self.config.rx_char_uuid, frame, response=True),
                            timeout=self.config.write_timeout,
                        )
                        index += 1
                    except TimeoutError as exc:
                        raise BleAckTimeoutError(
                            f"BLE write timed out for msgId={msg_id} after {self.config.write_timeout:.1f}s"
                        ) from exc
                    except Exception as exc:
                        if _is_security_error(exc):
                            raise BleConnectionError(
                                f"BLE write failed for msgId={msg_id}: {_security_hint(exc)}"
                            ) from exc
                        # Retry only an explicitly rejected first write, never an ambiguous timeout.
                        reason = str(exc).lower()
                        if index == 0 and len(frame) > HEADER_SIZE + 200 and any(
                            marker in reason for marker in ("invalid attribute value length",
                                                           "invalid attribute length", "0x0d:", "data too long")
                        ):
                            self._legacy_chunks = True
                            max_chunk = 200
                            frames, crc32 = pack_chunks(msg_id, payload, max_chunk)
                            logger.warning("First BLE frame rejected for length; using 200 B for this connection")
                            continue
                        raise BleConnectionError(f"BLE write failed for msgId={msg_id}: {exc}") from exc

                written = time.perf_counter()
                ack = await self._wait_for_ack(client, msg_id, ack_future, ack_timeout)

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
                logger.debug("BLE perf bytes=%d frames=%d chunk=%d pack_write_ms=%.2f ack_wait_ms=%.2f",
                             len(payload), len(frames), max_chunk, (written - started) * 1000,
                             (time.perf_counter() - written) * 1000)
                return ack
            finally:
                self._pending_acks.pop(msg_id, None)
                if not ack_future.done():
                    ack_future.cancel()
                elif not ack_future.cancelled():
                    ack_future.exception()
                if self._active_msg_id == msg_id:
                    self._active_msg_id = None

import asyncio
import json
import unittest
import zlib
from types import SimpleNamespace
from unittest.mock import AsyncMock, patch
from ble_transport.transport import BleTransport, ConnectionState, TransportConfig
from ble_transport.protocol import (
    BleConnectionError,
    BleProtocolError,
    HEADER_STRUCT,
    REQUEST_CHAR_UUID,
    SERVICE_UUID,
    parse_calendar_request,
)

class FakeClient:
    is_connected = True
    mtu_size = 23
    def __init__(self, transport, truncate_ack=False):
        self.transport = transport
        self.truncate_ack = truncate_ack
        self.frames = []
        self.read_count = 0
        self.ack = None
    async def write_gatt_char(self, char, data, response):
        self.frames.append(data)
        magic, msg, index, total, length, crc = HEADER_STRUCT.unpack_from(data)
        if index + 1 == total:
            ack = {'status':'ok', 'msgId':msg, 'len':length, 'crc32':f'{crc:08x}', 'chunks':total}
            self.ack = json.dumps(ack).encode()
            notification = self.ack[:self.mtu_size - 3] if self.truncate_ack else self.ack
            self.transport._on_ack_notification(None, bytearray(notification))

    async def read_gatt_char(self, char):
        self.read_count += 1
        if self.read_count == 1:
            return json.dumps(dict(json.loads(self.ack), msgId=99)).encode()
        return self.ack


class FakeDevice:
    name = 'Nivea-Ink'
    address = 'AA:BB:CC:DD:EE:FF'


class PairingClient:
    """Minimal BleakClient double that records the requested pairing mode."""

    instances = []
    fail_pair = False
    deny_read = False
    request_value = b'{}\x00'

    def __init__(self, device, *, pair=False, disconnected_callback=None, timeout=None):
        self.device = device
        self.pair_requested = pair
        self.disconnected_callback = disconnected_callback
        self.timeout = timeout
        self.is_connected = False
        self.mtu_size = 23
        PairingClient.instances.append(self)

    async def connect(self):
        if self.pair_requested and PairingClient.fail_pair:
            raise RuntimeError('Failure trying to pair with device!')
        self.is_connected = True

    async def start_notify(self, char, callback):
        self.notify = (char, callback)

    async def read_gatt_char(self, char):
        if PairingClient.deny_read:
            raise PermissionError('Insufficient Authentication')
        if char == REQUEST_CHAR_UUID:
            return PairingClient.request_value
        return b'{"status":"ready"}'

    async def stop_notify(self, char):
        pass

    async def disconnect(self):
        self.is_connected = False


def _transport(config=None):
    tx = BleTransport(config)
    tx._op_lock = asyncio.Lock()
    tx._tx_lock = asyncio.Lock()
    return tx


class TransportTest(unittest.IsolatedAsyncioTestCase):
    def setUp(self):
        PairingClient.instances = []
        PairingClient.fail_pair = False
        PairingClient.deny_read = False
        PairingClient.request_value = b'{}\x00'

    async def test_negotiated_write_sizes(self):
        for mtu, size in [(None, 4), (0, 4), (23, 4), (185, 166), (247, 228), (517, 496)]:
            tx = _transport()
            client = tx._client = FakeClient(tx)
            client.mtu_size = mtu
            payload = bytes(range(256)) * (128 if mtu == 517 else 2)
            await tx._send_async(payload, 2)
            self.assertEqual(len(client.frames), (len(payload) + size - 1) // size)
            self.assertEqual(max(map(len, client.frames)), size + HEADER_STRUCT.size)
            self.assertEqual(b''.join(f[HEADER_STRUCT.size:] for f in client.frames), payload)

    async def test_first_length_rejection_downgrades_connection(self):
        class Limited(FakeClient):
            mtu_size = 517
            rejected = 0

            async def write_gatt_char(self, char, data, response):
                if len(data) > 216:
                    self.rejected += 1
                    raise ValueError("Invalid Attribute Value Length")
                await super().write_gatt_char(char, data, response)

        tx = _transport()
        client = tx._client = Limited(tx)
        for _ in range(2):
            await tx._send_async(bytes(601), 2)
        self.assertEqual(client.rejected, 1)
        self.assertEqual(len(client.frames), 8)

    async def test_small_mtu_frames_and_ack(self):
        payload = b'{"type":"test","data":"hello"}'
        tx = _transport()
        client = FakeClient(tx)
        tx._client = client
        result = await tx._send_async(payload, 2)
        self.assertEqual(result.length, len(payload))
        self.assertEqual(result.crc32, f'{zlib.crc32(payload):08x}')
        self.assertTrue(all(len(frame) <= 20 for frame in client.frames))
        self.assertEqual(b''.join(frame[HEADER_STRUCT.size:] for frame in client.frames), payload)

    async def test_short_notification_recovers_full_ack_and_ignores_stale_value(self):
        tx = _transport()
        client = FakeClient(tx, truncate_ack=True)
        tx._client = client
        payload = b'{"type":"test"}'

        result = await tx._send_async(payload, 2)

        self.assertEqual(result.length, len(payload))
        self.assertEqual(result.crc32, f'{zlib.crc32(payload):08x}')
        self.assertEqual(client.read_count, 2)

    async def test_discovers_only_formal_device(self):
        async def find_device(matches, **kwargs):
            service = SimpleNamespace(service_uuids=[SERVICE_UUID], local_name=None)
            formal = SimpleNamespace(name=None, address='A1')
            prototype = SimpleNamespace(name='Nivea-Ink-POC', address='A2')
            self.assertFalse(matches(prototype, service))
            self.assertFalse(matches(formal, service))
            service.local_name = 'Nivea-Ink'
            self.assertTrue(matches(formal, service))
            return formal

        with patch('ble_transport.transport.BleakScanner.find_device_by_filter', find_device):
            self.assertEqual((await BleTransport()._find_target_device(1)).address, 'A1')

    async def test_reconnect_accepts_missing_name_only_from_previous_gatt_peer(self):
        tx = _transport()
        device = FakeDevice()
        with patch.object(tx, '_find_target_device', AsyncMock(return_value=device)), \
             patch('ble_transport.transport.BleakClient', PairingClient):
            await tx._connect_locked()
            await tx._disconnect_locked(state=ConnectionState.DISCONNECTED, error=None)

        async def find_device(matches, **kwargs):
            nameless = SimpleNamespace(name=None, address=device.address.lower())
            other = SimpleNamespace(name=None, address='AA:BB:CC:DD:EE:00')
            service = SimpleNamespace(service_uuids=[SERVICE_UUID], local_name=None)
            self.assertFalse(matches(other, service))
            self.assertFalse(matches(nameless, SimpleNamespace(service_uuids=[], local_name=None)))
            prototype = SimpleNamespace(service_uuids=[SERVICE_UUID], local_name='Nivea-Ink-POC')
            self.assertFalse(matches(nameless, prototype))
            self.assertTrue(matches(nameless, service))
            return nameless

        with patch('ble_transport.transport.BleakScanner.find_device_by_filter', find_device), \
             patch('ble_transport.transport.BleakClient', PairingClient):
            status = await tx._connect_locked()
        self.assertTrue(status.connected)
        self.assertEqual(status.generation, 2)
        self.assertTrue(PairingClient.instances[-1].pair_requested)

    @patch('ble_transport.transport.sys.platform', 'win32')
    async def test_reopen_verified_device_without_advertisements(self):
        device = FakeDevice()
        tx = _transport()
        tx._pair_supported = True
        class DirectClient(PairingClient):
            services = SimpleNamespace(get_service=lambda uuid: SimpleNamespace(
                get_characteristic=lambda char: object()) if uuid == SERVICE_UUID else None)
        with patch('ble_transport.transport.BleakScanner.find_device_by_filter',
                   AsyncMock(side_effect=[device, None])), \
             patch('ble_transport.transport.BleakClient', DirectClient), \
             patch('ble_transport.transport._windows_connected_peer') as lookup:
            await tx._connect_locked()
            await tx._disconnect_locked(state=ConnectionState.DISCONNECTED, error=None)
            status = await tx._connect_locked()
            self.assertEqual((status.generation, status.pairing), (2, "paired"))
            self.assertIs(PairingClient.instances[-1].device, device)
            lookup.assert_not_called()

    @patch('ble_transport.transport.sys.platform', 'win32')
    async def test_cold_start_connected_peer_requires_correct_service(self):
        tx = _transport()
        tx._pair_supported = True
        class WrongClient(PairingClient):
            services = SimpleNamespace(get_service=lambda uuid: None)
        with patch('ble_transport.transport.BleakScanner.find_device_by_filter',
                   AsyncMock(return_value=None)), \
             patch('ble_transport.transport._windows_connected_peer',
                   AsyncMock(return_value=FakeDevice())), \
             patch('ble_transport.transport.BleakClient', WrongClient):
            with self.assertRaisesRegex(BleConnectionError, "H716 GATT service"):
                await tx._connect_locked()
        self.assertFalse(PairingClient.instances[-1].is_connected)
        self.assertIsNone(tx._verified_peer)
        self.assertEqual(tx.connection_status.generation, 0)

    @patch('ble_transport.transport.sys.platform', 'win32')
    async def test_no_direct_connection_for_conflicting_name_or_unpaired_config(self):
        async def rejected(matches, **kwargs):
            self.assertFalse(matches(FakeDevice(), SimpleNamespace(
                service_uuids=[SERVICE_UUID], local_name='Nivea-Ink-POC')))
        with patch('ble_transport.transport._windows_connected_peer') as lookup:
            for tx, scan in [(_transport(), rejected),
                             (_transport(TransportConfig(pair=False)), AsyncMock(return_value=None))]:
                tx._pair_supported = True
                with patch('ble_transport.transport.BleakScanner.find_device_by_filter', scan):
                    with self.assertRaises(BleConnectionError):
                        await tx._find_target_device(1)
            lookup.assert_not_called()

    async def test_publisher_connect_joins_in_progress_auto_reconnect(self):
        tx = _transport()
        scan_started = asyncio.Event()
        finish_scan = asyncio.Event()

        async def find_device(_timeout):
            scan_started.set()
            await finish_scan.wait()
            return FakeDevice()

        with patch.object(tx, '_find_target_device', AsyncMock(side_effect=find_device)) as scan, \
             patch('ble_transport.transport.BleakClient', PairingClient):
            reconnect = asyncio.create_task(tx._reconnect_loop())
            tx._reconnect_task = reconnect
            await scan_started.wait()
            publisher = asyncio.create_task(tx._connect_public(None))
            await asyncio.sleep(0)
            finish_scan.set()
            status = await publisher
            await reconnect

        self.assertTrue(status.connected)
        self.assertEqual(status.generation, 1)
        scan.assert_awaited_once()
        self.assertEqual(len(PairingClient.instances), 1)

    async def test_cancelled_gatt_setup_disconnects_unpublished_client(self):
        tx = _transport()
        setup_started = asyncio.Event()

        class BlockingClient(PairingClient):
            async def start_notify(self, char, callback):
                setup_started.set()
                await asyncio.Future()

        with patch.object(tx, '_find_target_device', AsyncMock(return_value=FakeDevice())), \
             patch('ble_transport.transport.BleakClient', BlockingClient):
            task = asyncio.create_task(tx._connect_locked())
            await setup_started.wait()
            task.cancel()
            with self.assertRaises(asyncio.CancelledError):
                await task

        self.assertFalse(PairingClient.instances[0].is_connected)
        self.assertIsNone(tx._client)

    async def test_auto_reconnect_preserves_a_publisher_connection_made_during_backoff(self):
        tx = _transport(TransportConfig(reconnect_backoff_initial=0.05))
        backing_off = asyncio.Event()

        def on_status(status):
            if status.state == ConnectionState.RECONNECTING and status.last_error:
                backing_off.set()

        tx._on_status_change = on_status
        devices = [BleConnectionError("scan timed out"), FakeDevice()]
        with patch.object(tx, '_find_target_device', AsyncMock(side_effect=devices)) as scan, \
             patch('ble_transport.transport.BleakClient', PairingClient):
            reconnect = asyncio.create_task(tx._reconnect_loop())
            tx._reconnect_task = reconnect
            await asyncio.wait_for(backing_off.wait(), 1)
            status = await tx._connect_public(None)
            await asyncio.wait_for(reconnect, 1)

        self.assertTrue(status.connected)
        self.assertEqual(tx.connection_status, status)
        self.assertEqual(scan.await_count, 2)

    async def test_connect_pairs_and_reports_encrypted_link(self):
        tx = _transport()
        with patch.object(tx, '_find_target_device', AsyncMock(return_value=FakeDevice())), \
             patch('ble_transport.transport.BleakClient', PairingClient):
            status = await tx._connect_locked()

        self.assertTrue(status.connected)
        self.assertEqual(status.pairing, 'paired')
        self.assertEqual(len(PairingClient.instances), 1)
        self.assertTrue(PairingClient.instances[0].pair_requested)
        self.assertEqual(PairingClient.instances[0].notify[0], tx.config.ack_char_uuid)

    async def test_pairing_failure_falls_back_to_unpaired_once(self):
        PairingClient.fail_pair = True
        tx = _transport()
        with patch.object(tx, '_find_target_device', AsyncMock(return_value=FakeDevice())), \
             patch('ble_transport.transport.BleakClient', PairingClient):
            with self.assertLogs('ble_transport.transport', level='WARNING'):
                status = await tx._connect_locked()

        self.assertTrue(status.connected)
        self.assertEqual(status.pairing, 'unpaired')
        self.assertEqual([c.pair_requested for c in PairingClient.instances], [True, False])

    async def test_pairing_can_be_disabled_for_legacy_devices(self):
        tx = _transport(TransportConfig(pair=False))
        with patch.object(tx, '_find_target_device', AsyncMock(return_value=FakeDevice())), \
             patch('ble_transport.transport.BleakClient', PairingClient):
            status = await tx._connect_locked()

        self.assertEqual(status.pairing, 'disabled')
        self.assertFalse(PairingClient.instances[0].pair_requested)

    async def test_bleak_without_pairing_support_is_reported_not_fatal(self):
        with patch('ble_transport.transport._bleak_supports_pairing', return_value=False):
            tx = _transport()
        with patch.object(tx, '_find_target_device', AsyncMock(return_value=FakeDevice())), \
             patch('ble_transport.transport.BleakClient', PairingClient):
            status = await tx._connect_locked()

        self.assertTrue(status.connected)
        self.assertEqual(status.pairing, 'unsupported')
        self.assertFalse(PairingClient.instances[0].pair_requested)

    async def test_security_error_on_write_explains_required_pairing(self):
        class RejectingClient(FakeClient):
            async def write_gatt_char(self, char, data, response):
                raise PermissionError('Insufficient Authentication')

        tx = _transport()
        tx._client = RejectingClient(tx)
        with self.assertRaises(BleConnectionError) as raised:
            await tx._send_async(b'{"type":"test"}', 1)
        message = str(raised.exception)
        self.assertIn('encrypted bonded link', message)
        self.assertIn('Windows Bluetooth settings', message)

    async def test_unpaired_link_is_rejected_before_first_send(self):
        PairingClient.deny_read = True
        tx = _transport(TransportConfig(encryption_timeout=0.2, allow_unpaired_fallback=False))
        with patch.object(tx, '_find_target_device', AsyncMock(return_value=FakeDevice())), \
             patch('ble_transport.transport.BleakClient', PairingClient):
            with self.assertRaises(BleConnectionError) as raised:
                await tx._connect_locked()

        self.assertIn('encrypted bonded link', str(raised.exception))

    async def test_failed_unpaired_fallback_reports_bond_guidance(self):
        PairingClient.deny_read = True
        tx = _transport(TransportConfig(encryption_timeout=0.2))
        with patch.object(tx, '_find_target_device', AsyncMock(return_value=FakeDevice())), \
             patch('ble_transport.transport.BleakClient', PairingClient):
            with self.assertLogs('ble_transport.transport', level='WARNING'):
                with self.assertRaises(BleConnectionError) as raised:
                    await tx._connect_locked()

        message = str(raised.exception)
        self.assertIn('unpaired fallback also failed', message)
        self.assertIn('Windows Bluetooth settings', message)

    async def test_calendar_request_survives_disconnect_and_reconnect(self):
        PairingClient.request_value = b'{"first":20000,"day":20001,"offset":0}\x00\x00'
        tx = _transport(TransportConfig(encryption_timeout=0.2))
        with patch.object(tx, '_find_target_device', AsyncMock(return_value=FakeDevice())), \
             patch('ble_transport.transport.BleakClient', PairingClient):
            first_status = await tx._connect_locked()
            first = await tx._read_calendar_request()
            await tx._disconnect_locked(state=ConnectionState.DISCONNECTED, error=None)
            self.assertFalse(tx.is_connected)
            second_status = await tx._connect_locked()
            second = await tx._read_calendar_request()

        self.assertTrue(first_status.connected)
        self.assertTrue(second_status.connected)
        self.assertEqual(first_status.generation, 1)
        self.assertEqual(second_status.generation, 2)
        self.assertEqual(first, {'first': 20000, 'day': 20001, 'offset': 0})
        self.assertEqual(second, first)
        self.assertEqual(len(PairingClient.instances), 2)


class CalendarRequestParsingTest(unittest.TestCase):
    def test_empty_object_and_single_trailing_nul(self):
        self.assertEqual(parse_calendar_request(b'{}'), {})
        self.assertEqual(parse_calendar_request(b'{}\x00'), {})

    def test_normal_object_with_trailing_nuls(self):
        raw = b'{"first":20000,"day":20001,"offset":0}'
        expected = {'first': 20000, 'day': 20001, 'offset': 0}
        self.assertEqual(parse_calendar_request(raw), expected)
        self.assertEqual(parse_calendar_request(raw + b'\x00'), expected)
        self.assertEqual(parse_calendar_request(raw + b'\x00\x00\x00'), expected)

    def test_empty_payload_rejected(self):
        for raw in (b'', b'\x00', b'\x00\x00', b'   '):
            with self.subTest(raw=raw):
                with self.assertRaises(BleProtocolError):
                    parse_calendar_request(raw)

    def test_invalid_json_rejected(self):
        for raw in (b'{', b'not-json', b'[]', b'123', b'null', b'{"a":1}\x00garbage'):
            with self.subTest(raw=raw):
                with self.assertRaises(BleProtocolError):
                    parse_calendar_request(raw)

    def test_invalid_utf8_rejected(self):
        with self.assertRaises(BleProtocolError):
            parse_calendar_request(b'\xff\x00')


if __name__ == '__main__':
    unittest.main()

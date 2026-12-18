import asyncio
import unittest
from unittest.mock import AsyncMock, patch
import ble_publisher as pub
import test_ble_publisher as fixtures
from ble_transport.transport import BleTransport


class PublisherEfficiency(unittest.TestCase):
    def make(self):
        store = fixtures.ProductionStore()
        tx = fixtures.ProductionTransport()
        sender = pub.Publisher(store, lambda: fixtures.NOW, lambda *args: None, tx)
        return sender, tx, store

    def test_idle_still_polls_calendar_and_detects_in_place_edits(self):
        sender, tx, store = self.make()
        self.assertGreater(sender.publish_once(), 0)
        with patch.object(pub, '_digest', wraps=pub._digest) as digest, \
                patch.object(tx, 'read_calendar_request', wraps=tx.read_calendar_request) as read:
            self.assertEqual(sender.publish_once(), 0)
            read.assert_called_once()
            digest.assert_not_called()
            store.modules['codex.feed']['snapshot']['data']['kind'] = 'different'
            self.assertEqual(sender.publish_once(), 1)
            self.assertTrue(digest.called)

    def test_auto_recovery_owns_connection_then_full_replay(self):
        sender, tx, store = self.make()
        n = sender.publish_once()
        tx.is_connected = False
        tx.recovery_active = True
        for _ in range(5):
            self.assertEqual(sender.publish_once(), 0)
        self.assertEqual(tx.connects, 1)
        tx.connect()
        self.assertEqual(sender.publish_once(), n)
        self.assertEqual(sender.publish_once(), 0)

    def test_cold_start_bounded_backoff(self):
        sender, tx, _ = self.make()
        waits = []
        class Stop:
            def is_set(self): return len(waits) == 5
            def wait(self, seconds): waits.append(seconds)
        with patch.object(tx, 'connect', side_effect=OSError('offline')), self.assertLogs(pub.log):
            sender.run(Stop())
        self.assertEqual(waits, [15, 30, 60, 60, 60])


class TransportOwnership(unittest.IsolatedAsyncioTestCase):
    async def test_recovery_is_only_a_publisher_hint(self):
        tx = BleTransport()
        tx._op_lock = asyncio.Lock()
        tx._reconnect_task = asyncio.create_task(asyncio.sleep(0))
        with patch.object(tx, '_connect_locked', new_callable=AsyncMock) as scan:
            self.assertTrue(tx.recovery_active)
            await tx._connect_public(None)
            scan.assert_awaited_once()
            await tx._reconnect_task
            self.assertFalse(tx.recovery_active)

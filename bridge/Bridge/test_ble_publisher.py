import unittest
from unittest.mock import patch
from datetime import datetime, timezone
from threading import RLock
from types import SimpleNamespace
import ble_publisher

NOW = datetime(2026, 12, 8, 4, 0, tzinfo=timezone.utc)
SEVEN = ('codex.quota', 'codex.usage', 'codex.feed', 'music.current',
         'weather.current', 'calendar.today')

class Stop:
    def __init__(self): self.done = False
    def is_set(self): return self.done
    def wait(self, interval): self.done = True

class Store:
    lock = RLock()
    mode = 'live'
    diagnostic = {}
    calendar_range = ('unconfigured', '0' * 32, None, ())
    news = ble_publisher.news_source.envelope()
    def snapshot(self):
        return {'mode':'live', 'calendarNext':None, 'errors':{}, 'modules': {
            'calendar.today': {'snapshot': {'type':'calendar.today'}, 'status':'live'},
            'codex.quota': {'snapshot': {'type':'codex.quota'}, 'status':'live'}}}

class Transport:
    def __init__(self): self.is_connected = False; self.sent = []; self.closed = False
    def connect(self): self.is_connected = True
    def read_calendar_request(self): return {'first': 20000, 'day':20001, 'offset':0}
    def send(self, p): self.sent.append(p)
    def close(self): self.closed = True

class PublisherTest(unittest.TestCase):
    def test_sends_range_and_existing_snapshots_and_closes(self):
        tx=Transport(); stop=Stop()
        ble_publisher.run(Store(), stop, lambda: datetime.now(timezone.utc), lambda d, n: None,
                          transport_factory=lambda: tx, interval=1)
        self.assertTrue(tx.closed)
        kinds=[p['type'] for p in tx.sent]
        self.assertIn('nivea.calendar.range', kinds)
        self.assertIn('nivea.calendar.snapshot', kinds)
        self.assertIn('codex.quota', kinds)
        self.assertIn('news.rss', kinds)
        self.assertEqual(next(p for p in tx.sent if p['type']=='nivea.calendar.range')['payload']['day'], 20001)

    def test_failed_calendar_read_does_not_block_regular_snapshots(self):
        tx = Transport()
        with patch.object(tx, 'read_calendar_request', side_effect=RuntimeError('unavailable')):
            with self.assertLogs(ble_publisher.log, level='WARNING'):
                ble_publisher.run(
                    Store(), Stop(), lambda: datetime.now(timezone.utc), lambda d, n: None,
                    transport_factory=lambda: tx, interval=1,
                )
        self.assertIn('codex.quota', [packet['type'] for packet in tx.sent])
        self.assertTrue(tx.closed)


def packet(kind):
    return {'type': kind, 'schemaVersion': 1, 'source': 'computer',
            'updatedAt': NOW.isoformat(timespec='milliseconds'), 'data': {'kind': kind}}


class ProductionStore:
    def __init__(self):
        self.lock = RLock()
        self.mode = 'live'
        self.diagnostic = {}
        self.news = ble_publisher.news_source.envelope()
        self.calendar_range = ('ready', '0' * 32, NOW, ())
        self.modules = {kind: {'status': 'live', 'snapshot': packet(kind)} for kind in SEVEN}

    def snapshot(self):
        return {'mode': self.mode, 'calendarNext': None, 'errors': {},
                'modules': {kind: dict(entry) for kind, entry in self.modules.items()}}


class ProductionTransport:
    def __init__(self):
        self.is_connected = False
        self.sent = []
        self.closed = False
        self.generation = 1
        self.connection_status = SimpleNamespace(pairing='paired', mtu_size=517,
                                                generation=self.generation)
        self.fail_types = set()
        self.connects = 0

    def connect(self):
        self.connects += 1
        self.generation += 1
        self.is_connected = True
        self.connection_status = SimpleNamespace(pairing='paired', mtu_size=517,
                                                generation=self.generation)

    def read_calendar_request(self):
        return {'first': 20000, 'day': 20001, 'offset': 0}

    def send(self, message):
        if message['type'] in self.fail_types:
            raise RuntimeError('injected send failure')
        self.sent.append(message)
        return SimpleNamespace(msg_id=len(self.sent), length=1, crc32='0' * 8)

    def close(self):
        self.closed = True
        self.is_connected = False


class ProductionPublisherTest(unittest.TestCase):
    def make(self):
        store = ProductionStore()
        tx = ProductionTransport()
        publisher = ble_publisher.Publisher(store, lambda: NOW, lambda d, n: None, tx)
        return store, tx, publisher

    def test_all_seven_categories_are_published_once(self):
        store, tx, publisher = self.make()
        publisher.publish_once()
        kinds = [message['type'] for message in tx.sent]
        for kind in SEVEN + ('news.rss', 'nivea.calendar.snapshot', 'nivea.calendar.range'):
            self.assertIn(kind, kinds)
        self.assertEqual(len(kinds), len(set(kinds)))
        self.assertEqual(len(kinds), 9)

    def test_unchanged_snapshots_are_not_republished(self):
        store, tx, publisher = self.make()
        publisher.publish_once()
        first = len(tx.sent)
        publisher.publish_once()
        self.assertEqual(first, 9)
        self.assertEqual(len(tx.sent), first)

    def test_changed_snapshot_is_published_alone(self):
        store, tx, publisher = self.make()
        publisher.publish_once()
        tx.sent.clear()
        store.modules['codex.quota']['snapshot']['data']['kind'] = 'changed'
        publisher.publish_once()
        self.assertEqual([message['type'] for message in tx.sent], ['codex.quota'])

    def test_reconnect_forces_latest_resend(self):
        store, tx, publisher = self.make()
        publisher.publish_once()
        tx.sent.clear()
        tx.is_connected = False
        with self.assertLogs(ble_publisher.log, level='WARNING'):
            publisher.publish_once()
        kinds = [message['type'] for message in tx.sent]
        self.assertEqual(len(kinds), 9)
        self.assertEqual(tx.connects, 2)

    def test_generation_change_forces_resend_without_disconnect(self):
        store, tx, publisher = self.make()
        publisher.publish_once()
        tx.sent.clear()
        tx.connection_status = SimpleNamespace(pairing='paired', mtu_size=517,
                                               generation=tx.connection_status.generation + 1)
        publisher.publish_once()
        self.assertEqual(len(tx.sent), 9)
        self.assertEqual(tx.connects, 1)

    def test_failed_send_is_retried_next_round(self):
        store, tx, publisher = self.make()
        tx.fail_types = {'codex.quota'}
        with self.assertLogs(ble_publisher.log, level='WARNING'):
            publisher.publish_once()
        self.assertNotIn('codex.quota', [message['type'] for message in tx.sent])
        tx.fail_types.clear()
        tx.sent.clear()
        publisher.publish_once()
        self.assertEqual([message['type'] for message in tx.sent], ['codex.quota'])

    def test_reconnect_partial_failure_retries_only_unacknowledged_module(self):
        store, tx, publisher = self.make()
        self.assertEqual(publisher.publish_once(), 9)
        tx.is_connected = False
        tx.sent.clear()
        tx.fail_types = {'codex.quota'}
        with self.assertLogs(ble_publisher.log, level='WARNING'):
            self.assertEqual(publisher.publish_once(), 8)
        tx.fail_types.clear()
        tx.sent.clear()
        self.assertEqual(publisher.publish_once(), 1)
        self.assertEqual([p['type'] for p in tx.sent], ['codex.quota'])
        self.assertEqual(publisher.publish_once(), 0)

    def test_generation_change_during_send_discards_old_ledger(self):
        store, tx, publisher = self.make()
        publisher.publish_once()
        store.modules['codex.quota']['snapshot']['data']['kind'] = 'changed'
        original = tx.send
        def reconnect_in_send(message):
            ack = original(message)
            tx.connection_status = SimpleNamespace(pairing='paired', mtu_size=517,
                                                   generation=tx.connection_status.generation + 1)
            return ack
        with patch.object(tx, 'send', side_effect=reconnect_in_send):
            self.assertEqual(publisher.publish_once(), 0)
        tx.sent.clear()
        self.assertEqual(publisher.publish_once(), 9)
        self.assertEqual(publisher.publish_once(), 0)

    def test_music_sources_are_independent(self):
        store, tx, publisher = self.make()
        phone = packet('music.current')
        phone['source'] = 'phone'
        store.modules['music.phone'] = {'status': 'live', 'snapshot': phone}
        self.assertEqual(publisher.publish_once(), 10)
        music = [p for p in tx.sent if p['type'] == 'music.current']
        self.assertEqual({p['source'] for p in music}, {'computer', 'phone'})
        tx.sent.clear()
        phone['data']['kind'] = 'changed phone'
        self.assertEqual(publisher.publish_once(), 1)
        self.assertEqual(tx.sent[0]['source'], 'phone')
        tx.is_connected = False
        tx.sent.clear()
        self.assertEqual(publisher.publish_once(), 10)

    def test_quota_status_only_changes_are_transmitted(self):
        store, tx, publisher = self.make()
        publisher.publish_once()
        entry = store.modules['codex.quota']
        tx.sent.clear()
        for status in ('cached', 'stale'):
            entry['status'] = status
            self.assertEqual(publisher.publish_once(), 1)
            self.assertEqual(tx.sent[-1], {'type': ble_publisher.QUOTA_SNAPSHOT,
                             'payload': {'status': status, 'snapshot': entry['snapshot']}})
            self.assertEqual(publisher.publish_once(), 0)
        entry['status'] = 'live'
        self.assertEqual(publisher.publish_once(), 1)
        self.assertEqual(tx.sent[-1], entry['snapshot'])
        self.assertEqual(publisher.publish_once(), 0)


if __name__ == '__main__':
    unittest.main()

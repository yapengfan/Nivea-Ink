"""POWER-OPT-05: ACK-safe coalescing with deterministic UTC and encrypted-link stubs."""
from datetime import date, timedelta
from unittest import TestCase
from unittest.mock import patch

import ble_publisher as pub
from test_ble_publisher import NOW, ProductionStore, ProductionTransport


def at(seconds):
    return NOW + timedelta(seconds=seconds)


class PowerPublisher(TestCase):
    def setUp(self):
        self.store = ProductionStore()
        self.tx = ProductionTransport()
        self.clock = NOW
        self.publisher = pub.Publisher(self.store, lambda: self.clock, lambda *a: None, self.tx)
        self.music = self.store.modules['music.current']['snapshot']
        self.music['data'] = dict(playbackState='stopped', track=None)
        self.assertEqual(self.publisher.publish_once(), 9)
        self.tx.sent.clear()

    def tick(self, second, *expected):
        self.clock = at(second)
        self.assertEqual(self.publisher.publish_once(), len(expected))
        self.assertEqual([pub._message_key(m) for m in self.tx.sent], list(expected))
        self.tx.sent.clear()

    def observe(self, second):
        self.music['updatedAt'] = at(second).isoformat(timespec='milliseconds')

    def calendar(self, second, scope='0' * 32, rows=()):
        self.store.calendar_range = ('ready', scope, at(second), rows)

    def test_music_deferred_until_due_even_if_source_stops(self):
        self.observe(20)
        self.tick(30)
        self.tick(34)
        self.tick(35, 'music.current')
        self.assertEqual(self.publisher._sent['music.current'], pub._digest(self.music))
        self.tick(38)
        self.tick(90, pub.CALENDAR_RANGE)  # the range expires, no music restamp

    def test_changes_and_minute_rollover_bypass_hold(self):
        self.observe(20)
        self.tick(30)
        for second, state in ((32, 'playing'), (34, 'paused'), (40, 'playing')):
            self.music['data'].update(playbackState=state, track={'title': 'song'})
            self.observe(second)
            self.tick(second, 'music.current')
        self.music['data']['track']['title'] = 'new title'
        self.observe(42)
        self.tick(42, 'music.current')
        self.observe(59)
        self.tick(59)
        self.observe(60)
        self.tick(60, 'music.current')

    def test_phone_arrival_flushes_pending_sample_and_disables_music_hold(self):
        self.observe(20)
        self.tick(22)
        phone = dict(self.music, source='phone')
        self.store.modules['music.phone'] = dict(status='live', snapshot=phone)
        self.tick(23, 'music.current', 'music.phone')
        self.observe(26)
        self.tick(28, 'music.current')
        del self.store.modules['music.phone']
        self.observe(30)
        self.tick(32, 'music.current')

    def test_error_long_interval_and_clock_regression_do_not_suppress(self):
        self.observe(20)
        self.tick(22)
        self.store.modules['music.current']['status'] = 'cached'
        self.tick(23, 'music.current')
        self.store.modules['music.current']['status'] = 'live'
        self.observe(26)
        self.tick(27, 'music.current')
        self.observe(25)
        self.tick(28, 'music.current')
        self.publisher.interval = 30
        self.observe(29)
        self.tick(29, 'music.current')

    def test_new_generation_and_lost_ack_cannot_suppress(self):
        self.observe(20)
        self.calendar(20)
        self.tick(30)
        self.tx.connection_status.generation += 1
        self.clock = at(31)
        self.assertEqual(self.publisher.publish_once(), 9)
        self.tx.sent.clear()
        self.music['data']['playbackState'] = 'paused'
        self.observe(34)
        self.tx.fail_types.add('music.current')
        with self.assertLogs(pub.log):
            self.tick(34)
        self.music['data']['playbackState'] = 'stopped'
        self.observe(36)
        self.tx.fail_types.clear()
        self.tick(36, 'music.current')

    def test_range_heartbeat_and_expiry(self):
        self.calendar(20)
        self.tick(30)
        self.calendar(40)
        self.tick(45)
        self.tick(59)
        self.tick(60, pub.CALENDAR_RANGE)
        self.tick(129)
        self.tick(130, pub.CALENDAR_RANGE)
        self.calendar(132)
        self.tick(132, pub.CALENDAR_RANGE)

    def test_range_query_scope_list_and_reopen(self):
        request = self.tx.read_calendar_request()
        self.tx.read_calendar_request = lambda: request
        self.calendar(20)
        self.tick(25)
        request['day'] += 1
        self.tick(26, pub.CALENDAR_RANGE)
        request['offset'] = 3
        self.tick(28, pub.CALENDAR_RANGE)
        request['offset'] = -1
        self.tick(30)
        request['offset'] = 3
        self.tick(32, pub.CALENDAR_RANGE)
        self.calendar(33, 'b' * 32)
        self.tick(33, pub.CALENDAR_RANGE)
        self.calendar(34, 'b' * 32, [(at(0), at(60), dict(allDay=False, title='demo'))])
        request['first'] = (NOW.date() - date(1970, 1, 1)).days
        request['day'] = request['first']
        request['offset'] = 0
        self.tick(34, pub.CALENDAR_RANGE)
        self.calendar(35, 'b' * 32, [(at(0), at(60), dict(allDay=False, title='edited'))])
        self.tick(35, pub.CALENDAR_RANGE)

    def test_other_errors_do_not_reissue_calendar(self):
        snapshot = self.store.snapshot()
        with patch.object(self.store, 'snapshot', return_value=snapshot):
            snapshot['errors']['github.repositories'] = 'request failure'
            self.tick(1)
            snapshot['errors']['calendar.today'] = 'Calendar file unreadable or invalid'
            self.tick(2, pub.CALENDAR_SNAPSHOT)
            snapshot['errors'].pop('calendar.today')
            self.tick(3, pub.CALENDAR_SNAPSHOT)
            snapshot['calendarNext'] = dict(title='Next meeting')
            self.tick(4, pub.CALENDAR_SNAPSHOT)
            self.assertIn('github.repositories', snapshot['errors'])

    def local(self, second, tokens=42):
        self.tx.read_calendar_request = lambda: None
        sample = dict(source='local', timezone='UTC', tokens=tokens,
                      date=at(second).date().isoformat(), observedAt=at(second).isoformat())
        self.publisher.usage_observation = lambda *args: sample
        return sample

    def test_local_unchanged_limited_by_ack_age_and_preserves_sample_time(self):
        key = pub.USAGE_OBSERVATION
        self.local(0)
        self.tick(0, key)
        self.local(120)
        self.tick(120)
        self.local(240)
        self.tick(240, key)
        latest = self.local(360)
        self.tick(360)
        self.tick(539)
        self.tick(540, key)
        self.assertEqual(self.publisher._sent[key], pub._digest(dict(type=key, payload=latest)))
        self.tick(550)
        self.local(555, tokens=0)
        self.tick(555, key)
        self.local(556, tokens=1)
        self.tick(556, key)

    def test_local_utc_rollover_unavailability_clock_and_slow_poll(self):
        key = pub.USAGE_OBSERVATION
        day = 20 * 3600  # NOW is 04:00 UTC
        self.local(day - 10)
        self.tick(day - 10, key)
        self.local(day)
        self.tick(day, key)
        self.local(day + 5)
        self.tick(day + 5)
        self.publisher.usage_observation = lambda *args: None
        self.tick(day + 7)
        self.local(day + 5)
        self.tick(day + 9, key)
        self.local(day + 3)
        self.tick(day + 10, key)
        self.publisher.interval = 30
        self.local(day + 11)
        self.tick(day + 11, key)

    def test_local_failed_acks_and_new_generation_never_suppress(self):
        key = pub.USAGE_OBSERVATION
        self.local(1)
        self.tick(1, key)
        self.tx.fail_types.add(key)
        self.local(2, tokens=43)
        with self.assertLogs(pub.log):
            self.tick(2)
        self.tx.fail_types.clear()
        self.local(3)
        self.tick(3, key)
        self.local(4)
        self.tick(4)
        self.tx.connection_status.generation += 1
        self.clock = at(5)
        self.assertEqual(self.publisher.publish_once(), 9)
        self.assertIn(key, [pub._message_key(m) for m in self.tx.sent])

    def today(self, second, events=None, day='2026-12-08'):
        entry = self.store.modules['calendar.today']
        entry['snapshot'].update(updatedAt=at(second).isoformat(timespec='milliseconds'),
                                 data=dict(date=day, timezone='Asia/Shanghai', events=events or []))
        return entry

    def test_today_primary_always_renews_and_metadata_only_skips_empty_next(self):
        key = pub.CALENDAR_SNAPSHOT
        self.tx.read_calendar_request = lambda: None
        self.today(1)
        self.tick(1, key, 'calendar.today')
        self.today(301)
        self.tick(301, 'calendar.today')
        self.tick(302)
        self.today(302, [dict(title='Full day', allDay=True)])
        self.tick(303, key, 'calendar.today')
        self.today(304, day='2026-12-09')
        self.tick(304, key, 'calendar.today')
        snapshot = self.store.snapshot()
        with patch.object(self.store, 'snapshot', return_value=snapshot):
            snapshot['calendarNext'] = dict(title='Next meeting')
            self.tick(305, key)
            self.today(306)
            self.tick(306, key, 'calendar.today')
            self.today(307)
            self.tick(307, key, 'calendar.today')
            snapshot['calendarNext'] = None
            self.tick(308, key)
            self.today(309)
            self.tick(309, 'calendar.today')
            snapshot['errors']['calendar.today'] = 'Calendar unavailable'
            self.tick(310, key)
            snapshot['errors'].clear()
            self.tick(311, key)

    def test_today_status_retry_regression_and_new_generation(self):
        key = pub.CALENDAR_SNAPSHOT
        entry = self.today(4)
        self.tick(4, key, 'calendar.today')
        self.today(3)
        self.tick(5, key, 'calendar.today')
        for second, status in enumerate(('cached', 'stale', 'live'), 6):
            entry['status'] = status
            self.tick(second, key)
        self.tx.fail_types.add(key)
        self.today(9, [dict(title='All day', allDay=True)])
        with self.assertLogs(pub.log):
            self.tick(9, 'calendar.today')
        self.tx.fail_types.clear()
        self.today(10)
        self.tick(10, key, 'calendar.today')
        self.today(11)
        self.tick(11, 'calendar.today')
        self.tx.connection_status.generation += 1
        self.assertEqual(self.publisher.publish_once(), 9)
        self.assertIn(key, [pub._message_key(m) for m in self.tx.sent])

"""PERF-12: local projection cache and short-lived App Server reuse."""
import datetime as dt
import json
import os
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

import bridge
from test_local_usage import event, write, AT, UTC


class SessionIndex(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.cache = {}
        self.path = self.root / 'a.jsonl'
        self.initial = event('2026-12-04T18:00:00Z', 20, 20)
        self.initial['payload']['rate_limits'] = {'primary': {'window_minutes': 300, 'used_percent': 20}}
        self.message = {'timestamp': '2026-12-04T19:01:00Z', 'type': 'event_msg',
                        'payload': {'type': 'agent_message', 'message': 'not cached text'}}
        write(self.path, 'a', self.initial, self.message)
        clock = patch.object(bridge, 'now', return_value=AT)
        self.now = clock.start()
        self.addCleanup(clock.stop)

    def scan(self):
        actual = bridge.scan_local(self.root, UTC, self.cache)
        self.assertEqual(bridge.scan_local(self.root, UTC), actual)
        return actual

    def test_cache_hit_preserves_event_dates_without_caching_message_text(self):
        original = self.scan()
        self.assertNotIn('not cached text', repr(self.cache))
        self.now.return_value += dt.timedelta(seconds=120)
        with patch.object(bridge, '_read_tail', side_effect=AssertionError('should reuse')):
            latest = bridge.scan_local(self.root, UTC, self.cache)
        self.assertEqual(original[0], latest[0])
        self.assertEqual(original[1]['data'], latest[1]['data'])
        self.assertNotEqual(original[1]['updatedAt'], latest[1]['updatedAt'])

    def test_append_partial_complete_midnight_and_overlapping_copies(self):
        self.scan()
        payload = json.dumps(event('2026-12-04T20:00:00Z', 25, 5)).encode()
        with self.path.open('ab') as f:
            f.write(payload)
        self.assertIsNone(self.scan()[2]['observedTodayTokens'])
        with self.path.open('ab') as f:
            f.write(b'\n')
        self.assertEqual(self.scan()[2]['observedTodayTokens'], 5)
        other = self.root / 'b.jsonl'
        other.write_bytes(self.path.read_bytes())
        self.assertEqual(self.scan()[2]['observedTodayTokens'], 5)
        self.now.return_value += dt.timedelta(hours=1)
        self.assertIsNone(self.scan()[2]['observedTodayTokens'])
        other.unlink()
        self.scan()
        self.assertNotIn(other, self.cache)

    def test_replace_same_size_mtime_truncate_and_tail_limit(self):
        self.scan()
        old = self.path.stat().st_mtime_ns
        new = self.root / 'tmp'
        new.write_bytes(self.path.read_bytes().replace(b'used_percent": 20', b'used_percent": 25'))
        os.utime(new, ns=(old, old))
        new.replace(self.path)
        self.assertEqual(self.scan()[0]['data']['fiveHour']['remainingPercent'], 75)
        with patch.object(bridge, 'SESSION_TAIL_BYTES', 10):
            self.assertTrue(self.scan()[2]['truncated'])
            self.assertIsNone(self.scan()[0])
        self.path.write_bytes(b'{bad}\n')
        self.assertEqual(self.scan()[2]['parseErrors'], 1)
        self.assertFalse(self.cache)
        self.path.write_bytes(b'')
        self.assertIsNone(self.scan()[1])

    def test_revalidate_unreadable_unstable_future_and_budget(self):
        self.scan()
        with patch.object(Path, 'open', side_effect=PermissionError):
            self.assertEqual(self.scan()[2]['parseErrors'], 1)
        self.assertFalse(self.cache)
        with patch.object(bridge, 'SESSION_CACHE_ROWS', 1):
            self.scan()
        self.assertFalse(self.cache)
        with patch.object(bridge, 'SESSION_CACHE_SECONDS', 0):
            self.scan()
        with patch.object(bridge, '_read_tail', wraps=bridge._read_tail) as read:
            bridge.scan_local(self.root, UTC, self.cache)
            read.assert_called_once()
        self.message['timestamp'] = '2026-12-04T23:10:00Z'
        write(self.path, 'a', self.message)
        self.assertIsNone(self.scan()[1])
        self.assertFalse(self.cache)
        self.now.return_value += dt.timedelta(minutes=10)
        self.assertIsNotNone(self.scan()[1])

    def test_concurrent_write_retries_once_and_rejects_unstable_results(self):
        read = bridge._read_tail
        def append():
            with self.path.open('ab') as f:
                f.write(json.dumps(self.message).encode() + b'\n')
        def during_read(*args):
            tail = read(*args)
            append()
            return tail
        with patch.object(bridge, '_read_tail', side_effect=during_read) as reader:
            _, feed, diagnostic = bridge.scan_local(self.root, UTC, self.cache)
            self.assertEqual(reader.call_count, 2)
            self.assertEqual(diagnostic['parseErrors'], 1)
            self.assertIsNone(feed)
        self.assertFalse(self.cache)
        self.assertIsNotNone(self.scan()[1])

    def test_only_changed_file_is_reparsed(self):
        other = self.root / 'b.jsonl'
        write(other, 'b', self.initial)
        self.scan()
        write(other, 'b', self.initial, self.message)
        with patch.object(bridge, '_read_tail', wraps=bridge._read_tail) as read:
            bridge.scan_local(self.root, UTC, self.cache)
            read.assert_called_once()
            self.assertEqual(read.call_args.args[1], 'b.jsonl')


# Synthetic subprocess with a per-child identity. Never launches Codex or fetches credentials.
FIXTURE = """import json, os, pathlib, sys
root = pathlib.Path(__file__).parent
assert 'NIVEA_BRIDGE_PAIRING_KEY' not in os.environ and 'NIVEA_GITHUB_TOKEN' not in os.environ
launches = root / 'starts'
with launches.open('a') as out:
    out.write('x')
number = len(launches.read_text())
mode = (root / 'mode').read_text()
last = 0
for line in sys.stdin:
    request = json.loads(line)
    if 'id' not in request:
        continue
    assert request['id'] > last
    last = request['id']
    method = request['method']
    if method == 'initialize':
        data = {}
    elif method == 'account/read':
        data = {'account': {'accountId': 'new' if mode == 'switch' and number > 1 else 'original'}}
    elif method == 'account/rateLimits/read':
        if mode == 'exit':
            sys.exit()
        data = {'rateLimits': {'primary': {'window_minutes': 300, 'used_percent': 20}}}
    elif method == 'account/usage/read':
        data = {'summary': {'lifetimeTokens': 7}, 'dailyUsageBuckets':
                [{'startDate': '2026-11-' + str(i), 'tokens': 1} for i in range(27,31)] +
                [{'startDate': '2026-12-0' + str(i), 'tokens': 1} for i in range(1,4)]}
    else:
        raise ValueError(method)
    print(json.dumps({'id': last, 'result': data}), flush=True)
"""


def prepare_cli(root, mode):
    (root / 'mode').write_text(mode)
    (root / 'fixture.py').write_text(FIXTURE, encoding='utf-8')
    cli = root / 'fixture.cmd'
    cli.write_text(f'@echo off\n"{sys.executable}" "%~dp0fixture.py" %*\n', encoding='utf-8')
    return SimpleNamespace(codex_home=root, codex_exe=str(cli), account=True)


@unittest.skipUnless(os.name == 'nt', 'Windows batch invocation')
class RpcLifetime(unittest.TestCase):
    def run_fixture(self, mode):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            args = prepare_cli(root, mode)
            store = bridge.Store()
            with patch.object(bridge, 'now', return_value=AT):
                bridge.collect_once(store, args, UTC)
            self.assertEqual((root / 'starts').read_text(), 'xx' if mode == 'switch' else 'xxx')
            return store

    def test_three_processes_preserve_all_checks(self):
        store = self.run_fixture('ok')
        self.assertEqual(store.data['codex.quota']['data']['fiveHour']['remainingPercent'], 80)
        self.assertEqual(store.data['codex.usage']['data']['last7Days'], 7)

    def test_external_account_change_between_processes_is_rejected(self):
        store = self.run_fixture('switch')
        self.assertNotIn('codex.quota', store.data)
        self.assertNotIn('codex.usage', store.data)
        for key in ('codex.quota', 'codex.usage'):
            self.assertIn('account changed during read', store.errors[key])

    def test_server_exit_does_not_block_next_module(self):
        store = self.run_fixture('exit')
        self.assertNotIn('codex.quota', store.data)
        self.assertIn('codex.usage', store.data)

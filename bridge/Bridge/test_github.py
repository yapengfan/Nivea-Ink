import datetime as dt
import io
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch
import urllib.error
from zoneinfo import ZoneInfo

import bridge
import github_source as gh
from test_m5 import loopback, wire


def repo(name, owner='example', private=False, **extra):
    return dict(name=name, owner={'login': owner}, private=private,
                description='中文 Hello · 幾億光年 · Cœur', language='Python',
                pushed_at='2026-12-01T00:00:00Z', **extra)


class Reply(io.BytesIO):
    def __init__(self, value, **headers):
        super().__init__(json.dumps(value).encode())
        self.headers = headers


class GithubTests(unittest.TestCase):
    def worker_requests(self, replies, interval=900):
        # Exercise the real worker and HTTP error classification without waiting or going online.
        times = []
        responses = iter(replies)

        class Clock:
            seconds = 0

            def is_set(self):
                return len(times) == len(replies) or self.seconds > 7200

            def wait(self, seconds):
                self.seconds += seconds

        clock = Clock()

        def upstream(req, timeout):
            times.append(clock.seconds)
            reply = next(responses)
            if isinstance(reply, Exception):
                raise reply
            return Reply(reply)

        with patch.dict(os.environ, {'NIVEA_GITHUB_TOKEN': ''}), \
             patch.object(gh, 'local_config', return_value=('example', (), interval)), \
             patch.object(gh, 'time') as timer:
            timer.monotonic.side_effect = lambda: clock.seconds
            timer.time.return_value = 0
            gh.run(bridge.Store(), clock, None, gh.GitHub(upstream))
        return times

    def test_startup_retry_then_normal_cadence_even_after_later_failure(self):
        replies = [urllib.error.URLError(OSError()), TimeoutError(), TimeoutError(),
                   urllib.error.HTTPError('url', 503, '', {}, None), [], OSError(), []]
        self.assertEqual(self.worker_requests(replies), [0, 15, 15, 45, 105, 1005, 1905])
        self.assertEqual(self.worker_requests([OSError(), [], []], 1200), [0, 15, 1215])

    def test_startup_retries_are_bounded(self):
        self.assertEqual(self.worker_requests([OSError() for _ in range(7)]),
                         [0, 15, 45, 105, 225, 525, 1425])

    def test_startup_respects_auth_rate_limits_and_invalid_responses(self):
        for code, headers, delay in [(401, {}, 900), (403, {}, 900), (404, {}, 900),
                                     (429, {'Retry-After': '1800'}, 1800),
                                     (503, {'Retry-After': '120'}, 900)]:
            with self.subTest(code=code):
                error = urllib.error.HTTPError('url', code, '', headers, None)
                self.assertEqual(self.worker_requests([error, []]), [0, delay])
        self.assertEqual(self.worker_requests([{'unexpected': True}, []]), [0, 900])
        self.assertEqual(self.worker_requests([gh.ssl.SSLCertVerificationError(), []]), [0, 900])

    def test_partial_inventory_ends_startup_retry(self):
        replies = [OSError(), [repo('one')], OSError(), OSError(), OSError(), []]
        self.assertEqual(self.worker_requests(replies), [0, 15, 15, 15, 915, 1815])

    def test_only_timeouts_get_one_immediate_retry(self):
        timeout = urllib.error.URLError(TimeoutError())
        with patch.object(gh.time, 'sleep') as wait:
            client = gh.GitHub()
            with patch.object(client, 'open', side_effect=[timeout, Reply([])]) as opener:
                self.assertEqual(client.request('/users/example/repos', '')[1], [])
                self.assertEqual(opener.call_count, 2)
                wait.assert_called_once()
                self.assertGreater(wait.call_args.args[0], 0)
            wait.reset_mock()
            with patch.object(client, 'open', side_effect=TimeoutError) as opener:
                with self.assertRaises(gh.SourceError) as ctx:
                    client.request('/users/example/repos', '')
                self.assertEqual(ctx.exception.detail, 'GitHub request timed out')
                self.assertEqual(opener.call_count, 2)
                wait.assert_called_once()

    def test_optional_commit_or_release_failure_keeps_inventory(self):
        for detail in ('commits', 'releases'):
            with self.subTest(detail=detail):
                def call(req, timeout):
                    if '/users/' in req.full_url:
                        return Reply([repo('public', stargazers_count=3, forks_count=2)])
                    if f'/{detail}' in req.full_url:
                        raise urllib.error.HTTPError(req.full_url, 502, 'fixture', {}, None)
                    if '/commits' in req.full_url:
                        return Reply([{'commit': {'message': 'fixture commit'}}])
                    return Reply({'tag_name': 'v1'})
                data = gh.GitHub(call).collect('example', (), '')
                self.assertEqual((data['state'], data['owned'], data['stars']), ('ready', 1, 3))
                self.assertTrue(data['partial'])
                item = data['repositories'][0]
                self.assertEqual(item['commit'], None if detail == 'commits' else 'fixture commit')
                self.assertEqual(item['release'], None if detail == 'releases' else 'v1')

    def test_optional_rate_limit_stops_details_and_carries_backoff(self):
        seen = []
        def call(req, timeout):
            seen.append(req.full_url)
            if '/users/' in req.full_url:
                return Reply([repo('one'), repo('two')])
            raise urllib.error.HTTPError(req.full_url, 429, 'fixture', {'Retry-After': '2100'}, None)
        client = gh.GitHub(call)
        data = client.collect('example', (), '')
        self.assertEqual(len(data['repositories']), 2)
        self.assertTrue(data['partial'])
        self.assertEqual(client.detail_retry, 2100)
        self.assertEqual(len(seen), 2)

    def test_worker_recovers_with_original_cache_timestamp_and_bearer(self):
        store = bridge.Store()
        start = bridge.now()
        scenario = [0]
        observed = []

        def upstream(req, timeout):
            if scenario[0] in (0, 2, 3):
                raise TimeoutError()
            return Reply([])  # A genuine empty inventory is cacheable.

        with tempfile.TemporaryDirectory() as folder, loopback(store) as (addr, key):
            path = Path(folder) / 'github.json'
            path.write_text('{"username":"example"}', encoding='utf-8')

            class Steps:
                def is_set(self):
                    return scenario[0] == 5

                def wait(self, interval):
                    raw = wire(addr, key, 'github/repositories')
                    headers, body = raw.split(b'\r\n\r\n', 1)
                    snapshot = json.loads(wire(addr, key, 'snapshot').split(b'\r\n\r\n', 1)[1])
                    observed.append((headers, json.loads(body), snapshot['modules']['github.repositories']['status']))
                    scenario[0] += 1

            def clock():
                return start + dt.timedelta(seconds=901 * scenario[0])

            with patch.dict(os.environ, {'NIVEA_GITHUB_TOKEN': ''}), \
                 patch.object(gh.time, 'sleep'), \
                 patch.object(gh.time, 'monotonic', side_effect=lambda: 901 * scenario[0]), \
                 patch.object(gh, 'utc_stamp', side_effect=lambda: bridge.iso(clock())), \
                 patch.object(bridge, 'now', side_effect=clock):
                gh.run(store, Steps(), path, gh.GitHub(upstream))

        self.assertEqual([row[2] for row in observed], ['no_data', 'live', 'cached', 'stale', 'live'])
        for index, status in enumerate((b'cached', b'live', b'cached', b'stale', b'live')):
            self.assertIn(b'X-Nivea-Status: ' + status, observed[index][0])
        self.assertEqual(observed[0][1]['data']['state'], 'unavailable')
        self.assertEqual(observed[1][1], observed[2][1])
        self.assertEqual(observed[1][1], observed[3][1])
        self.assertNotEqual(observed[1][1]['updatedAt'], observed[4][1]['updatedAt'])

    def test_pagination_totals_selection_and_request_budget(self):
        seen = []
        def call(req, timeout):
            seen.append(req)
            self.assertEqual(timeout, 5)
            if req.full_url.endswith('&page=1') and '/users/' in req.full_url:
                return Reply([repo('first', stargazers_count=2, forks_count=0), repo('private', private=True)],
                             Link='<https://api.github.com/ignored>; rel="next"')
            if '/users/' in req.full_url:
                return Reply([repo('second', stargazers_count=3, forks_count=5),
                              repo('outside', owner='someone'), repo('internal', visibility='internal')])
            if '/commits?' in req.full_url:
                return Reply([{'commit': {'message': '修复 · Noël\nbody'}}])
            return Reply({'tag_name': 'v1.0'})
        client = gh.GitHub(call)
        value = client.collect('example', ('second','first','missing'), 'fixtureToken')
        self.assertEqual((value['owned'],value['stars'],value['forks']), (2,5,5))
        self.assertEqual([r['id'] for r in value['repositories']], ['second','first'])
        self.assertTrue(value['partial'])
        self.assertEqual(value['repositories'][0]['commit'], '修复 · Noël')
        self.assertEqual(value['repositories'][0]['release'],'v1.0')
        self.assertEqual(len(seen), 6)
        self.assertTrue(all(req.get_header('Authorization') is None for req in seen[2:]))

    def test_bounded_inventory_and_unknown_values(self):
        def call(req, _timeout=None, **kwargs):
            if '/users/' in req.full_url:
                page = req.full_url.rsplit('=',1)[-1]
                return Reply([repo(f'item-{page}')], Link='<x>; rel="next"')
            raise urllib.error.HTTPError(req.full_url,404,'fixture',{},None)
        client = gh.GitHub(call)
        val = client.collect('example', (), '')
        self.assertEqual(len(client.responses), gh.MAX_PAGES + 2 * gh.DETAIL_REPOS)
        self.assertTrue(val['partial'])
        self.assertIsNone(val['owned'])
        self.assertIsNone(val['stars'])
        self.assertIsNone(val['repositories'][0]['stars'])
        self.assertIsNone(val['repositories'][0]['release'])
        self.assertIsNone(val['repositories'][-1]['commit'])

    def test_etag_and_scope_change(self):
        requests=[]
        def call(req, timeout):
            requests.append(req)
            if req.get_header('If-none-match'):
                raise urllib.error.HTTPError(req.full_url,304,'fixture',{},None)
            return Reply([], ETag='"fixture-tag"')
        client=gh.GitHub(call)
        self.assertEqual(client.collect('example', (), '')['owned'],0)
        self.assertEqual(client.collect('example', (), '')['owned'],0)
        self.assertEqual(requests[-1].get_header('If-none-match'), '"fixture-tag"')
        client.select_scope('other', (), '')
        self.assertFalse(client.responses)
        self.assertIsNone(client.last_ready)
        client.collect('other', (), 'newToken')
        self.assertIsNone(requests[-1].get_header('If-none-match'))
        client.collect('other', (), '')
        self.assertIsNone(requests[-1].get_header('If-none-match'))
        client.collect('other', ('named',), '')
        self.assertIsNone(requests[-1].get_header('If-none-match'))

    def test_status_timeout_malformed_and_limit(self):
        cases = [(401, {}, 'auth_failed'), (403, {}, 'auth_failed'),
                 (403, {'X-RateLimit-Remaining':'0'}, 'rate_limited'),
                 (429, {'Retry-After':'1500'}, 'rate_limited'), (404, {}, 'unavailable'),
                 (502, {}, 'unavailable'), (301, {}, 'unavailable')]
        for code, headers, state in cases:
            with self.subTest(code=code,state=state):
                def call(req, timeout):
                    raise urllib.error.HTTPError(req.full_url,code,'fixture',headers,None)
                with self.assertRaises(gh.SourceError) as ctx:
                    gh.GitHub(call).collect('example',(), '')
                self.assertEqual(ctx.exception.state,state)
                if code == 429:
                    self.assertGreaterEqual(ctx.exception.retry,1500)
        for opener in (lambda *a, **k: (_ for _ in ()).throw(TimeoutError()),
                       lambda *a, **k: Reply({'not':'array'}),
                       lambda *a, **k: Reply('x'*1048577)):
            with self.assertRaises(gh.SourceError) as ctx:
                gh.GitHub(opener).collect('example', (), '')
            self.assertEqual(ctx.exception.state,'unavailable')

    def test_config_and_scope_lifecycle(self):
        class Steps:
            def __init__(self, callbacks):
                self.callbacks = iter(callbacks)
                self.stopped = False
            def is_set(self):
                return self.stopped
            def wait(self, interval):
                action = next(self.callbacks, None)
                if action is None:
                    self.stopped = True
                else:
                    action()

        state = bridge.Store()
        with tempfile.TemporaryDirectory() as folder:
            f = Path(folder) / 'github.json'
            def write(login):
                f.write_text(json.dumps({'username':login}), encoding='utf-8')
            write('example')
            def load(req, timeout):
                if 'other' in req.full_url:
                    raise urllib.error.HTTPError(req.full_url, 401, 'fixture', {}, None)
                return Reply([repo('public')]) if '/users/' in req.full_url else Reply([])
            # Empty detail fixtures simulate not found on release.
            def api(req, timeout):
                if '/releases/' in req.full_url:
                    raise urllib.error.HTTPError(req.full_url,404,'fixture',{},None)
                return load(req,timeout)
            def first():
                self.assertEqual(state.data['github.repositories']['data']['state'], 'ready')
                write('other')
            def second():
                d = state.data['github.repositories']['data']
                self.assertEqual((d['state'], d['account'], d['repositories']), ('auth_failed', 'other', []))
                f.unlink()
            with patch.dict(os.environ, {'NIVEA_GITHUB_TOKEN':''}):
                gh.run(state,Steps([first,second]),f,gh.GitHub(api))
            self.assertEqual(state.data['github.repositories']['data'],gh.report('unconfigured'))

    def test_wire_projection_old_and_new(self):
        exe = os.environ['NIVEA_RECEIVER_TEST_EXE']
        legacy = os.environ['NIVEA_LEGACY_RECEIVER_EXE']
        store = bridge.Store()
        bridge.demo(store, ZoneInfo('UTC'))
        with loopback(store) as (addr, key):
            self.assertIn(b'503',wire(addr,key,'github/repositories').splitlines()[0])
            for name in ('github.repositories.json','github.repositories.empty.json',
                         'github.repositories.unconfigured.json','github.repositories.auth-failed.json',
                         'github.repositories.rate-limited.json','github.repositories.stale-cache.json'):
                packet = json.loads((bridge.ROOT/'protocol/examples'/name).read_bytes())
                store.data.pop('github.repositories',None)
                is_stale = 'stale-cache' in name
                if not is_stale:
                    packet['updatedAt'] = bridge.iso(bridge.now())
                store.put(packet)
                raw = wire(addr,key,'github/repositories')
                if is_stale:
                    self.assertIn(b'X-Nivea-Status: stale',raw)
                    mode = '--http'
                else:
                    mode = '--live-http'
                self.assertEqual(subprocess.run([exe, mode, '9'], input=raw,capture_output=True).returncode,0)
            self.assertIn(b'401',wire(addr,'invalid','github/repositories').splitlines()[0])
            for slot,path in ((0,'codex/quota'),(1,'codex/usage'),(2,'codex/feed'),(3,'music/current')):
                raw=wire(addr,key,path)
                self.assertEqual(subprocess.run([legacy,'--http',str(slot)],input=raw,capture_output=True).returncode,0)
            self.assertIn(b'github.repositories',wire(addr,key,'snapshot'))

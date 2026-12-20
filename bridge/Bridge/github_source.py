"""Bounded, public-only GitHub REST collector. No upstream bodies reach logs."""

import datetime as dt
import hashlib
import http.client
import json
import os
from pathlib import Path
import re
import ssl
import time
import urllib.error
import urllib.parse
import urllib.request

API = 'https://api.github.com'
MAX_PAGES = 5
MAX_REPOS = 8
DETAIL_REPOS = 4
MAX_WIRE = 16384
TIMEOUT_RETRY_DELAY = 0.5
STARTUP_RETRY_DELAYS = (15, 30, 60, 120, 300)
LOGIN = re.compile(r'[A-Za-z0-9](?:[A-Za-z0-9-]{0,38})')
NAME = re.compile(r'[A-Za-z0-9_.-]{1,100}')


class SourceError(Exception):
    def __init__(self, state, retry=0, detail=None, *, transient=False):
        self.state, self.retry, self.detail = state, retry, detail or state
        self.transient = transient


class RequestTimeout(SourceError):
    def __init__(self):
        super().__init__('unavailable', detail='GitHub request timed out', transient=True)


class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        return None


def utc_stamp():
    return dt.datetime.now(dt.timezone.utc).isoformat(timespec='milliseconds')


def local_config(path):
    if path is None:
        return None
    try:
        with path.open('rb') as f:
            raw = f.read(8193)
    except FileNotFoundError:
        return None
    if len(raw) > 8192:
        raise ValueError('config too large')
    cfg = json.loads(raw.decode('utf-8-sig'))
    if not isinstance(cfg, dict) or set(cfg) - {'username', 'repositories', 'intervalSeconds'}:
        raise ValueError('bad config')
    login = cfg.get('username')
    if login in ('', None):
        return None
    names, interval = cfg.get('repositories', []), cfg.get('intervalSeconds', 900)
    if (not isinstance(login, str) or not LOGIN.fullmatch(login) or
        not isinstance(names, list) or len(names) > MAX_REPOS or
        not all(isinstance(n, str) and NAME.fullmatch(n) and n not in ('.', '..') for n in names) or
        len(set(n.lower() for n in names)) != len(names) or
        type(interval) is not int or not 900 <= interval <= 1500):
        raise ValueError('bad config')
    return login, tuple(names), interval


def count(value):
    if type(value) is not int or not 0 <= value <= 9007199254740991:
        return None
    return value


def text(value, maximum):
    if not isinstance(value, str):
        return None
    cleaned = ' '.join(''.join(c if c.isprintable() or c.isspace() else ' ' for c in value).split())
    return (cleaned[:maximum] or None)


def date(value):
    if not isinstance(value, str) or len(value) > 29:
        return None
    try:
        stamp = dt.datetime.fromisoformat(value.replace('Z', '+00:00'))
        return stamp.astimezone(dt.timezone.utc).strftime('%Y-%m-%dT%H:%M:%SZ') if stamp.tzinfo else None
    except (ValueError, OverflowError):
        return None


def commit_summary(rows):
    if rows is None or rows == []:
        return None
    if (not isinstance(rows, list) or not isinstance(rows[0], dict)
            or not isinstance(rows[0].get('commit'), dict)):
        raise SourceError('unavailable')
    message = rows[0]['commit'].get('message')
    lines = message.splitlines() if isinstance(message, str) else []
    return text(lines[0], 72) if lines else None


def release_tag(value):
    if value is None:
        return None
    if not isinstance(value, dict) or not isinstance(value.get('tag_name'), str):
        raise SourceError('unavailable')
    return text(value['tag_name'], 48)


class GitHub:
    def __init__(self, opener=None):
        self.open = opener or urllib.request.build_opener(NoRedirect()).open
        self.scope = None
        self.responses = {}
        self.last_ready = None
        self.detail_retry = 0

    def select_scope(self, login, names, token):
        scope = (login.lower(), tuple(n.lower() for n in names), hashlib.sha256(token.encode()).digest())
        if scope != self.scope:
            self.scope = scope
            self.responses.clear()
            self.last_ready = None

    def request(self, path, token, missing=()):
        try:
            return self.request_once(path, token, missing)
        except RequestTimeout:
            time.sleep(TIMEOUT_RETRY_DELAY)
        return self.request_once(path, token, missing)

    def request_once(self, path, token, missing):
        headers = {'User-Agent': 'Nivea-Bridge/0.1.10', 'Accept': 'application/vnd.github+json',
                   'X-GitHub-Api-Version': '2022-11-28'}
        if token:
            headers['Authorization'] = 'Bearer ' + token
        old = self.responses.get(path)
        if old and old[0]:
            headers['If-None-Match'] = old[0]
        req = urllib.request.Request(API + path, headers=headers)
        try:
            with self.open(req, timeout=5) as response:
                raw = response.read(1048577)
                if len(raw) > 1048576:
                    raise SourceError('unavailable')
                payload = json.loads(raw)
                # Copy only the fields used for pagination and conditional reads.
                return (response.headers.get('ETag'), payload, response.headers.get('Link', ''))
        except urllib.error.HTTPError as err:
            try:
                if err.code == 304 and old:
                    return old
                if err.code in missing:
                    return (None, None, '')
                if err.code in (403, 429) and (err.code == 429 or err.headers.get('X-RateLimit-Remaining') == '0'
                                                   or err.headers.get('Retry-After')):
                    try:
                        retry = max(int(err.headers.get('Retry-After', 0)),
                                    int(err.headers.get('X-RateLimit-Reset', 0)) - int(time.time()))
                    except ValueError:
                        retry = 0
                    raise SourceError('rate_limited', max(900, min(86400, retry))) from None
                transient = err.code in (408, 500, 502, 503, 504) and not err.headers.get('Retry-After')
                raise SourceError('auth_failed' if err.code in (401, 403) else 'unavailable',
                                  detail=f'GitHub HTTP {err.code}', transient=transient) from None
            finally:
                err.close()
        except OSError as err:
            # urllib wraps handshake errors but a response read may raise directly.
            reason = err.reason if isinstance(err, urllib.error.URLError) else err
            if isinstance(reason, ssl.SSLCertVerificationError):
                raise SourceError('unavailable', detail='GitHub TLS certificate verification failed') from None
            if isinstance(reason, ssl.SSLError):
                raise SourceError('unavailable', detail='GitHub TLS connection failed') from None
            if isinstance(reason, TimeoutError):
                raise RequestTimeout() from None
            raise SourceError('unavailable', detail='GitHub transport error', transient=True) from None
        except (ValueError, RecursionError, http.client.HTTPException):
            raise SourceError('unavailable', detail='GitHub response rejected') from None

    def collect(self, login, names, token):
        self.select_scope(login, names, token)
        self.detail_retry = 0
        current = {}

        def get(path):
            current[path] = self.request(path, token)
            return current[path][1:]

        owned = {}
        incomplete = False
        for page in range(1, MAX_PAGES + 1):
            raw, links = get(f'/users/{login}/repos?type=owner&sort=pushed&direction=desc&per_page=100&page={page}')
            if not isinstance(raw, list) or len(raw) > 100:
                raise SourceError('unavailable')
            for item in raw:
                if not isinstance(item, dict) or not isinstance(item.get('owner'), dict):
                    raise SourceError('unavailable')
                owner, name = item['owner'].get('login'), item.get('name')
                if (item.get('private') is not False or item.get('visibility', 'public') != 'public'
                        or not isinstance(owner, str) or owner.lower() != login.lower()):
                    continue
                if not isinstance(name, str) or not NAME.fullmatch(name) or name in ('.', '..'):
                    raise SourceError('unavailable')
                owned[name.lower()] = item
            incomplete = 'rel="next"' in links
            if not incomplete:
                break

        def activity(item):
            return date(item.get('pushed_at')) or date(item.get('updated_at')) or ''

        picked = [owned[n.lower()] for n in names if n.lower() in owned] if names else sorted(
            owned.values(), key=lambda item: (activity(item), item['name'].lower()), reverse=True)[:MAX_REPOS]

        def total(key):
            values = [count(r.get(key)) for r in owned.values()]
            return count(sum(values)) if not incomplete and None not in values else None

        partial = incomplete or (bool(names) and len(picked) != len(names))

        def detail(path, missing, project):
            nonlocal partial
            if self.detail_retry:
                return None
            try:
                response = self.request(path, '', missing)
                value = project(response[1])
            except SourceError as err:
                partial = True
                self.detail_retry = err.retry
                # Retain the validated body for a later conditional request.
                if path in self.responses:
                    current[path] = self.responses[path]
                return None
            current[path] = response
            return value

        result = []
        for i, item in enumerate(picked):
            name = item['name']
            commit = release = None
            if i < DETAIL_REPOS:
                commit = detail(f'/repos/{login}/{name}/commits?per_page=1', (404, 409), commit_summary)
                release = detail(f'/repos/{login}/{name}/releases/latest', (404,), release_tag)
            result.append(dict(id=name, description=text(item.get('description'), 100),
                               language=text(item.get('language'), 24), stars=count(item.get('stargazers_count')),
                               forks=count(item.get('forks_count')), activityAt=activity(item) or None,
                               commit=commit, release=release))
        self.responses = current
        data = dict(state='ready', account=login, owned=None if incomplete else len(owned),
                    stars=total('stargazers_count'), forks=total('forks_count'), repositories=result,
                    partial=partial)
        self.last_ready = data
        return data


def report(state, login=None):
    return dict(state=state, account=login, owned=None, stars=None, forks=None,
                repositories=[], partial=False)


def run(store, stop, path, consumer=None):
    client = consumer or GitHub()
    # One bounded recovery window per worker startup, never rearmed by a cache clear.
    startup_retries = iter(STARTUP_RETRY_DELAYS)
    previous = None
    due = 0.0
    while not stop.is_set():
        token = os.environ.get('NIVEA_GITHUB_TOKEN', '')
        try:
            cfg = local_config(Path(path) if path else None)
            if token and (len(token) > 512 or not re.fullmatch(r'[A-Za-z0-9_]+', token)):
                raise ValueError('invalid token')
            config_error = False
        except (OSError, ValueError, UnicodeError, RecursionError):
            cfg, config_error = None, True
        active = (cfg, hashlib.sha256(token.encode()).digest(), config_error)
        changed = active != previous
        if changed:
            with store.lock:
                store.data.pop('github.repositories', None)
                store.errors.pop('github.repositories', None)
            client.select_scope('', (), '')
            previous, due = active, 0.0
        if time.monotonic() >= due and (cfg or changed):
            interval = cfg[2] if cfg else 900
            data = report('unavailable' if config_error else 'unconfigured')
            detail = 'Invalid GitHub configuration' if config_error else None
            retain = False
            try:
                if cfg:
                    data = client.collect(cfg[0], cfg[1], token)
                    startup_retries = iter(())
                    interval = max(interval, client.detail_retry)
            except SourceError as err:
                if err.state == 'auth_failed':
                    client.last_ready = None
                    client.responses.clear()
                else:
                    retain = True
                data = report(err.state, cfg[0])
                if err.transient and not err.retry:
                    interval = next(startup_retries, interval)
                else:
                    startup_retries = iter(())
                interval = max(interval, err.retry)
                detail = err.detail
            try:
                # No result assembled for a previous config is published after a file edit.
                if config_error or local_config(Path(path) if path else None) == cfg:
                    with store.lock:
                        old = store.data.get('github.repositories')
                        if not (retain and old and old['data']['state'] == 'ready'):
                            if not old or old['data'] != data or data['state'] == 'ready':
                                store.put(dict(type='github.repositories', schemaVersion=1, source='computer',
                                               updatedAt=utc_stamp(), data=data))
                        # Retained packets keep both the original body and timestamp.
                        store.error('github.repositories', detail)
            except (OSError, ValueError, UnicodeError, RecursionError):
                store.error('github.repositories', 'GitHub snapshot rejected')
            due = time.monotonic() + interval
        stop.wait(3)

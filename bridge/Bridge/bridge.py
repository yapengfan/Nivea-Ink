"""Nivea Bridge 0.1 — read-only Codex collector and local HTTP service."""
import sys

# Application entry point: install the Windows verifier before HTTP clients or
# schema dependencies can capture SSLContext or construct their own contexts.
if sys.platform == 'win32':
    try:
        import truststore
        truststore.inject_into_ssl()
    except ImportError:
        raise SystemExit('Windows TLS initialization failed. Run setup.bat from this Bridge release.') from None

import argparse, datetime as dt, hashlib, hmac, json, logging, math, os, pathlib, queue, secrets, shutil, subprocess, threading, time
import contextlib, getpass, warnings
import github_source
import news_source
import calendar_range
import usage_evidence
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from zoneinfo import ZoneInfo
from sources import collect_sources
import ipaddress
from protocol.validate import validate, stamp
ROOT = pathlib.Path(__file__).resolve().parent
VERSION='0.1.14'
TRANSPORTS = ('ble', 'http')
STOP = threading.Event()

UTC=dt.timezone.utc
TYPES=('codex.quota','codex.usage','codex.feed','music.current')
DEMO_TYPES=TYPES
TYPES+=('music.phone','weather.current','calendar.today','github.repositories')
TTL={'github.repositories':1800,'music.phone':60,'weather.current':3600,'calendar.today':1800,'codex.quota':600,'codex.usage':1800,'codex.feed':900,'music.current':60}
SESSION_FILE_LIMIT = 200
SESSION_CACHE_ROWS = 32768
SESSION_CACHE_SECONDS = 1800
SESSION_TAIL_BYTES = 2 * 1024 * 1024
LOCAL_USAGE_SCOPE = 'local_recent_observed_sessions'
def now(): return dt.datetime.now(UTC)
def iso(t): return t.astimezone(UTC).isoformat(timespec='milliseconds')

def validate_transport(transport, lan, bind):
    """Return an error string for an invalid publishing mode combination."""
    if transport not in TRANSPORTS:
        return 'transport must be ble or http'
    if transport == 'ble' and lan:
        return 'BLE mode cannot enable LAN data publishing; use --transport http for the legacy Wi-Fi path'
    if transport == 'ble' and bind is not None and not bind.is_loopback:
        return 'BLE mode binds HTTP diagnostics to loopback only; use --transport http for LAN'
    return None

def configure_ble_logging():
    handler = logging.StreamHandler()
    handler.setFormatter(logging.Formatter('%(asctime)s %(levelname)s %(name)s: %(message)s'))
    for name in ('ble_publisher', 'ble_transport'):
        logger = logging.getLogger(name)
        logger.setLevel(logging.INFO)
        if not any(isinstance(existing, logging.StreamHandler) for existing in logger.handlers):
            logger.addHandler(handler)
        logger.propagate = False
def packet(kind, data, at=None, **extra):
    return validate(dict(type=kind,schemaVersion=1,source='computer',updatedAt=iso(at or now()),data=data,**extra))
def token_int(x): return type(x) is int and 0 <= x <= 9007199254740991
def quota_data(limits):
    d={k:{'remainingPercent':None,'resetAt':None} for k in ('fiveHour','weekly')}
    found=False
    for key in ('primary','secondary'):
        w=limits.get(key)
        if not isinstance(w,dict): continue
        minutes=w.get('window_minutes',w.get('windowDurationMins'))
        target={300:'fiveHour',10080:'weekly'}.get(minutes)
        if not target: continue
        used=w.get('used_percent',w.get('usedPercent'))
        reset=w.get('resets_at',w.get('resetsAt'))
        if type(used) not in (int,float) or not math.isfinite(used) or not 0<=used<=100: continue
        try: reset=iso(dt.datetime.fromtimestamp(reset,UTC)) if type(reset) in (int,float) and reset>0 else None
        except (ValueError,OverflowError,OSError): reset=None
        d[target]={'remainingPercent':round(100-used,4),'resetAt':reset}; found=True
    return d if found else None

def local_token_deltas(events, session_starts, zone, scanned_at):
    increments = {}
    for sid, records in events.items():
        high_water = None
        previous_at = None
        for at, observations in sorted(records.items()):
            if at > scanned_at:
                break
            totals = {value for value, _ in observations}
            amounts = {last for _, last in observations if last is not None}
            if len(totals) != 1:
                high_water = max(totals | ({high_water} if high_water is not None else set()))
                previous_at = None
                continue
            total = totals.pop()
            last = amounts.pop() if len(amounts) == 1 else None
            if high_water is None:
                started = session_starts.get(sid)
                # A known session start and matching first increment are evidence of a zero baseline.
                starts_today = started and started <= at and started.date() == at.date()
                delta = total if starts_today and last == total else 0
            elif total < high_water:
                # A reset or out-of-order counter must never reopen a counted range.
                previous_at = None
                continue
            else:
                delta = total - high_water
                if previous_at is None or previous_at.date() != at.date():
                    # A gap crossing UTC midnight may include older usage.
                    delta = min(delta, last) if last is not None else 0
            high_water, previous_at = total, at
            if delta > 0:
                # Forked or copied logs can share the same historical counter event.
                key = (at, total)
                increments[key] = max(increments.get(key, 0), delta)
    daily = {}
    today = scanned_at.date()
    today_tokens = 0
    for (at, _), delta in increments.items():
        day = at.astimezone(zone).date().isoformat()
        daily[day] = daily.get(day, 0) + delta
        if at.date() == today:
            today_tokens += delta
    return daily, today_tokens if today_tokens > 0 and token_int(today_tokens) else None


def _read_tail(f, sid, size, cutoff):
    # Only retain normalized feed rows, counters and quota, never raw JSON or messages.
    first = f.readline(1024 * 1024)
    started = best = None
    try:
        meta = json.loads(first)
        if meta.get('type') == 'session_meta':
            identity = meta['payload'].get('id')
            if isinstance(identity, str) and identity:
                sid = identity
                value = stamp(meta['payload'].get('timestamp') or meta['timestamp'])
                if value.tzinfo is not None:
                    started = value.astimezone(UTC)
    except (ValueError, KeyError, TypeError, AttributeError, OverflowError):
        pass
    start = max(0, size - SESSION_TAIL_BYTES)
    if start:
        f.seek(start - 1)
        if f.read(1) != b'\n':
            f.readline(size - start)
    else:
        f.seek(0)
    tokens, messages = [], {}
    errors = 0
    future = False
    while (remaining := size - f.tell()) > 0:
        line = f.readline(remaining)
        if not line:
            errors += 1
            break
        try:
            if not line.endswith(b'\n'):
                continue
            x = json.loads(line)
            if not isinstance(x, dict) or x.get('type') != 'event_msg':
                continue
            p, t = x.get('payload'), stamp(x['timestamp'])
            if not isinstance(p, dict) or t.tzinfo is None:
                continue
            if t > cutoff:
                future = True
                continue
            typ = p.get('type')
            if typ == 'token_count':
                rl = p.get('rate_limits')
                if isinstance(rl, dict) and rl.get('limit_id') in (None, 'codex'):
                    d = quota_data(rl)
                    if d and (best is None or t > best[0]):
                        best = (t, d)
                info = p.get('info')
                total = (info.get('total_token_usage') or {}).get('total_tokens') if isinstance(info, dict) else None
                if token_int(total):
                    usage = info.get('last_token_usage')
                    last = usage.get('total_tokens') if isinstance(usage, dict) else None
                    last = last if token_int(last) and last <= total else None
                    tokens.append((t.astimezone(UTC), total, last))
            elif typ in ('task_started','task_complete','turn_aborted','error','agent_message'):
                kind,summary={'task_started':('progress','Codex task started'),'task_complete':('completed','Codex task finished'),'turn_aborted':('error','Codex task interrupted'),'error':('error','Codex reported an error'),'agent_message':('message','New Codex message')}[typ]
                if typ == 'task_complete' and p.get('error'):
                    kind, summary = 'error', 'Codex task finished with an error'
                key = hashlib.sha256(f'{sid}|{iso(t)}|{typ}'.encode()).hexdigest()[:24]
                messages[key] = dict(id=key, occurredAt=iso(t), kind=kind, summary=summary, taskTitle=None)
        except (ValueError, KeyError, TypeError, AttributeError, OverflowError):
            errors += 1
    return sid, started, best, tokens, messages, errors, future


def _identity(stat):
    return stat.st_dev, stat.st_ino, stat.st_size, stat.st_mtime_ns, stat.st_ctime_ns, SESSION_TAIL_BYTES


def scan_local(root, zone, cache=None):
    # One collector owns this in-memory index. Re-evaluate the original file
    # selection, cross-file duplicates and day boundary on every poll.
    candidates = []
    errors = 0
    for path in root.rglob('*.jsonl'):
        try:
            candidates.append((path.stat().st_mtime, path))
        except OSError:
            errors += 1
    candidates.sort(reverse=True)
    selected = candidates[:SESSION_FILE_LIMIT]
    truncated = len(candidates) > len(selected)
    scan_cutoff = now() + dt.timedelta(seconds=120)
    clock = time.monotonic()
    next_cache = {}
    budget = SESSION_CACHE_ROWS
    messages, counts, events, session_starts = {}, {}, {}, {}
    best = None
    files = 0
    for _, path in selected:
        try:
            # Check the open handle, including on hits: permissions, rotation
            # and file identity may have changed since enumeration.
            with path.open('rb') as f:
                stat = os.fstat(f.fileno())
                fingerprint = _identity(stat)
                truncated |= stat.st_size > SESSION_TAIL_BYTES
                hit = cache.get(path) if cache is not None else None
                if hit and hit[0] == fingerprint and hit[1] > clock and hit[2] <= scan_cutoff:
                    entry = hit
                else:
                    # Even growth can be a truncate-and-rewrite. A changed file
                    # rebuilds its bounded tail, including the new cutoff line.
                    for _ in range(2):
                        f.seek(0)
                        tail = _read_tail(f, path.relative_to(root).as_posix(), stat.st_size, scan_cutoff)
                        stat = os.fstat(f.fileno())
                        if fingerprint == _identity(stat):
                            break
                        # An active writer raced us. Retry once without caching
                        # an incomplete view or starving the other files.
                        fingerprint = _identity(stat)
                        truncated |= stat.st_size > SESSION_TAIL_BYTES
                    else:
                        errors += 1
                        continue
                    entry = (fingerprint, clock + SESSION_CACHE_SECONDS, scan_cutoff, tail)
            sid, started, quota_row, tokens, feed_rows, bad, future = entry[3]
            files += 1
            errors += bad
            records = len(tokens) + len(feed_rows)
            if (cache is not None and stat.st_ino and not bad and not future
                    and records <= budget and len(sid) <= 256):
                next_cache[path] = entry
                budget -= records
            if started is not None:
                session_starts[sid] = min(started, session_starts.get(sid, started))
            if quota_row and (best is None or quota_row[0] > best[0]):
                best = quota_row
            for at, total, last in tokens:
                counts[sid] = max(total, counts.get(sid, 0))
                events.setdefault(sid, {}).setdefault(at, set()).add((total, last))
            messages.update(feed_rows)
        except OSError:
            errors += 1
    if cache is not None:
        cache.clear()
        cache.update(next_cache)
    quota=packet('codex.quota',best[1],best[0]) if best else None
    rows=sorted(messages.values(),key=lambda x:stamp(x['occurredAt']),reverse=True)[:32]
    # updatedAt is the feed snapshot observation; occurredAt stays with each event.
    # Never renew an incomplete read or advance the packet into the future.
    scanned_at = now()
    if rows and stamp(rows[0]['occurredAt']) > scanned_at:
        errors += 1
    feed = packet('codex.feed', {'currentTask':None, 'messages':rows}, scanned_at) if rows and not errors else None
    daily, today = local_token_deltas(events, session_starts, zone, scanned_at)
    return quota, feed, dict(observedDailyDeltas=dict(sorted(daily.items())[-8:]),
                             timezone=zone.key, scope=LOCAL_USAGE_SCOPE,
                             observedSessionTotal=sum(counts.values()) if counts else None,
                             sessions=len(counts), files=files, truncated=truncated, parseErrors=errors,
                             observedTodayTokens=today, observedTodayScope=LOCAL_USAGE_SCOPE,
                             observedTodayDate=scanned_at.date().isoformat(),
                             observedTodayUpdatedAt=iso(scanned_at) if today is not None else None)

def profile_packet(result, zone, at, sparse_zero=False):
    # Explicit operator-selected timezone; date boundary is not guaranteed by backend.
    if not isinstance(result,dict) or not isinstance(result.get('summary'),dict):
        raise ValueError('invalid profile')
    rows=result.get('dailyUsageBuckets')
    total=result['summary'].get('lifetimeTokens')
    if not token_int(total) or not isinstance(rows,list):
        raise ValueError('invalid profile')
    days={}
    for row in rows:
        if not isinstance(row,dict) or not isinstance(row.get('startDate'),str):
            raise ValueError('invalid or duplicate day')
        try:
            date=dt.date.fromisoformat(row['startDate'])
        except ValueError:
            raise ValueError('invalid or duplicate day') from None
        if date.isoformat()!=row['startDate'] or date in days or not token_int(row.get('tokens')):
            raise ValueError('invalid or duplicate day')
        days[date]=row['tokens']
    today=at.astimezone(zone).date()
    if any(d>today for d in days):
        raise ValueError('future bucket / timezone mismatch')
    required=[today-dt.timedelta(days=i) for i in range(7,0,-1)]
    observed=sum(days.values())
    if observed>total:
        raise ValueError('daily buckets exceed lifetime')
    if any(d not in days for d in required):
        if not sparse_zero:
            raise ValueError('missing completed daily bucket')
        if not days or min(days)>required[0] or observed!=total:
            raise ValueError('sparse zero preconditions not met')
    vals=[{'date':d.isoformat(),'tokens':days.get(d,0)} for d in required]
    return packet('codex.usage',{'unit':'tokens','timezone':zone.key,'yesterday':vals[-1]['tokens'],'today':days.get(today),'last7Days':sum(v['tokens'] for v in vals),'accountTotal':total,'dailyLast7Days':vals},at)

def app_server_command(executable, env):
    if os.name == 'nt' and pathlib.Path(executable).suffix.lower() in ('.cmd', '.bat'):
        interpreter = str(pathlib.Path(os.environ['SystemRoot']) / 'System32' / 'cmd.exe')
        # The only shell inputs are a trusted local batch path and fixed arguments.
        # Single expansion of the quoted environment value preserves paths with spaces,
        # parentheses, ampersands, percent signs and exclamation marks.
        env['NIVEA_CODEX_BATCH'] = executable
        command = f'"{interpreter}" /d /s /v:off /c ""%NIVEA_CODEX_BATCH%" app-server --listen stdio://"'
        return interpreter, command
    return executable, [executable, 'app-server', '--listen', 'stdio://']


def stop_app_server(proc, is_batch):
    try:
        proc.stdin.close()
    except OSError:
        pass
    try:
        proc.wait(timeout=1)
        return
    except subprocess.TimeoutExpired:
        pass
    if is_batch:
        taskkill = pathlib.Path(os.environ['SystemRoot']) / 'System32' / 'taskkill.exe'
        try:
            subprocess.run([str(taskkill), '/PID', str(proc.pid), '/T', '/F'],
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=3,
                           creationflags=subprocess.CREATE_NO_WINDOW)
        except (OSError, subprocess.TimeoutExpired):
            pass
    if proc.poll() is None:
        proc.kill()
    proc.wait(timeout=3)


def rpc_call(exe, method, timeout=25):
    return rpc_sequence(exe, [(method, {})], timeout)[0]

class _RpcRound(contextlib.ExitStack):
    """Lazily reuse one initialized child for adjacent reads in this collection only."""
    def __init__(self, exe):
        super().__init__()
        self.exe = exe
        self.invoke = None

    def restart(self):
        self.invoke = None
        self.close()

    def call(self, calls, timeout):
        if self.invoke is None:
            self.invoke = self.enter_context(_app_server(self.exe, timeout))
        return self.invoke(calls, timeout)


def rpc_sequence(exe, calls, timeout=25):
    if isinstance(exe, _RpcRound):
        return exe.call(calls, timeout)
    with _app_server(exe, timeout) as invoke:
        return invoke(calls, timeout)


@contextlib.contextmanager
def _app_server(exe, timeout):
    # Codex manages its existing authentication.
    if STOP.is_set():
        raise RuntimeError('Bridge stopping')
    executable = shutil.which(exe) or (exe if pathlib.Path(exe).is_file() else None)
    if not executable:
        raise RuntimeError('Codex CLI not found')
    executable = str(pathlib.Path(executable).absolute())
    child_env = os.environ.copy()
    child_env.pop('NIVEA_BRIDGE_PAIRING_KEY', None)
    child_env.pop('NIVEA_GITHUB_TOKEN', None)
    program, command = app_server_command(executable, child_env)
    try:
        proc = subprocess.Popen(
            command, executable=program, env=child_env, stdin=subprocess.PIPE,
            stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True,
            encoding='utf-8', errors='replace', bufsize=1,
            creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
    except OSError:
        raise RuntimeError('Codex CLI start failed') from None

    q = queue.Queue()
    deadline = time.monotonic() + timeout

    def read():
        try:
            with proc.stdout:
                for line in proc.stdout:
                    try:
                        q.put(json.loads(line))
                    except ValueError:
                        pass
        finally:
            q.put(None)

    reader = threading.Thread(target=read, daemon=True)
    reader.start()
    def send(message):
        try:
            proc.stdin.write(json.dumps(message) + '\n')
            proc.stdin.flush()
        except OSError:
            raise RuntimeError('app-server closed') from None
    def receive(id):
        while True:
            remaining=deadline-time.monotonic()
            if remaining<=0: raise TimeoutError('app-server timeout')
            if STOP.is_set(): raise RuntimeError('Bridge stopping')
            try: x=q.get(timeout=min(0.25, remaining))
            except queue.Empty: continue
            if x is None: raise RuntimeError('app-server closed')
            if isinstance(x,dict) and x.get('id')==id:
                if 'error' in x: raise RuntimeError('app-server method failed')
                return x['result']
    try:
        send({'id':1,'method':'initialize','params':{'clientInfo':{'name':'nivea_bridge','version':'0.1.0'},'capabilities':{'experimentalApi':True}}}); receive(1)
        send({'method':'initialized'})
        request_id = 1
        def invoke(calls, timeout):
            nonlocal request_id, deadline
            if request_id > 1:
                deadline = time.monotonic() + timeout
            results = []
            for method, params in calls:
                if STOP.is_set():
                    raise RuntimeError('Bridge stopping')
                request_id += 1
                send({'id':request_id, 'method':method, 'params':params})
                results.append(receive(request_id))
            return results
        yield invoke
    finally:
        stop_app_server(proc, isinstance(command, str))
        reader.join(timeout=1)

def rpc_profile(exe, timeout=25):
    return rpc_call(exe, 'account/usage/read', timeout)

def account_usage(exe, zone, assume_missing_zero=False):
    return read_account_usage(exe, zone, assume_missing_zero=assume_missing_zero)[0]


def read_account_usage(exe, zone, assume_missing_zero=False):
    """Return the validated Usage packet and whether WHAM confirmed it."""
    started = now()
    profile = rpc_profile(exe)
    observed = now()
    day = started.astimezone(zone).date()
    if observed.astimezone(zone).date() != day:
        raise ValueError('crossed statistics day')
    try:
        return profile_packet(profile, zone, observed, sparse_zero=assume_missing_zero), False
    except ValueError as exc:
        if str(exc) not in ('missing completed daily bucket', 'sparse zero preconditions not met'):
            raise
    # Read profile and credential in a single CLI session. A changed snapshot
    # must wait for the next ordinary poll, even if its lifetime is identical.
    if isinstance(exe, _RpcRound):
        exe.restart()
        exe = exe.exe  # Fresh WHAM confirmation, closed before the network request.
    confirmed, auth = rpc_sequence(exe, [
        ('account/usage/read', {}),
        ('getAuthStatus', {'includeToken': True, 'refreshToken': False}),
    ])
    usage_evidence.verify_rpc_snapshot(profile, confirmed, day)
    evidence = usage_evidence.fetch_profile(auth)
    observed = now()
    if observed.astimezone(zone).date() != day:
        raise ValueError('crossed statistics day')
    complete, generated = usage_evidence.reconstruct(profile, evidence, zone, observed)
    return profile_packet(complete, zone, generated), True

def current_quota(exe):
    result = rpc_call(exe, 'account/rateLimits/read')
    by_id = result.get('rateLimitsByLimitId') or {}
    limits = by_id.get('codex') or result.get('rateLimits') or {}
    if limits.get('limitId') not in (None, 'codex'):
        raise ValueError('unexpected quota scope')
    data = quota_data(limits)
    if data is None:
        raise ValueError('unrecognized quota windows')
    return packet('codex.quota', data)

def account_scope(exe):
    # An in-memory equality key. Never record the identity in a packet or log.
    account = rpc_call(exe, 'account/read').get('account') or {}
    identity = account.get('accountId') or account.get('email')
    if not isinstance(identity, str) or not identity:
        raise ValueError('account scope unavailable')
    scope = [account.get('type'), identity, account.get('workspaceId') or account.get('workspaceName')]
    return hashlib.sha256(json.dumps(scope, ensure_ascii=False).encode()).digest()


def project_usage_today(account, diagnostic, clock):
    """Choose a UTC-day display value without changing either source packet."""
    clock = clock.astimezone(UTC)
    day = clock.date()
    display = dict(tokens=None, source=None, date=day.isoformat(), timezone='UTC')
    if account is not None:
        data = account['data']
        tokens = data.get('today')
        if (data['timezone'] in ('UTC', 'Etc/UTC') and token_int(tokens)
                and stamp(account['updatedAt']).astimezone(UTC).date() == day):
            return dict(display, tokens=tokens, source='account')

    tokens = diagnostic.get('observedTodayTokens')
    updated_at = diagnostic.get('observedTodayUpdatedAt')
    if (diagnostic.get('observedTodayScope') != LOCAL_USAGE_SCOPE
            or diagnostic.get('observedTodayDate') != display['date']
            or not token_int(tokens) or not isinstance(updated_at, str)):
        return display
    try:
        observed = stamp(updated_at)
        if observed.tzinfo is not None and observed.astimezone(UTC).date() == day:
            age = (clock - observed).total_seconds()
            if 0 <= age < TTL['codex.usage']:
                return dict(display, tokens=tokens, source='local')
    except (ValueError, OverflowError):
        pass
    return display


def device_usage_today(diagnostic, clock):
    display = project_usage_today(None, diagnostic, clock)
    if display['source'] == 'local':
        return dict(display, observedAt=iso(stamp(diagnostic['observedTodayUpdatedAt'])))
    return None


class Store:
    def __init__(self):
        self.lock = threading.RLock()
        self.data = {}
        self.diagnostic = {}
        self.session_cache = {}
        self.errors = {}
        self.mode = 'live'
        self.scope = None
        self.usage_validated_at = None
        self.calendar_next = None
        self.calendar_range = ("unconfigured", calendar_range.NO_SCOPE, None, ())
        self.news = news_source.envelope()

    def put(self, p, *, usage_scope=None, wham_confirmed=False):
        validate(p)
        if len(json.dumps(p, ensure_ascii=False, allow_nan=False, separators=(',', ':')).encode()) > 65536:
            raise ValueError('snapshot too large')
        t = 'music.phone' if p['type'] == 'music.current' and p['source'] == 'phone' else p['type']
        at = stamp(p['updatedAt'])
        checked = now()
        if at > checked + dt.timedelta(seconds=120):
            raise ValueError('future snapshot')
        with self.lock:
            if usage_scope is not None and (t != 'codex.usage' or self.scope != usage_scope):
                raise ValueError('account changed during read')
            old = self.data.get(t)
            old_at = stamp(old['updatedAt']) if old else None
            stored = old_at is None or at > old_at
            if stored:
                self.data[t] = p
            elif old != p:
                same_wham_content = (usage_scope is not None and wham_confirmed and at < old_at
                                     and old == dict(p, updatedAt=old['updatedAt']))
                if not same_wham_content:
                    raise ValueError('old/conflicting snapshot')
                zone = ZoneInfo(p['data']['timezone'])
                if not (at.astimezone(zone).date() == old_at.astimezone(zone).date()
                        == checked.astimezone(zone).date()):
                    raise ValueError('crossed statistics day')
            if usage_scope is not None:
                # A successful check is separate from publication and content expiry.
                self.usage_validated_at = max(checked, self.usage_validated_at or checked)
                self.errors.pop(t, None)
            return stored
    def error(self,t,message=None):
        with self.lock:
            if message is None: self.errors.pop(t,None)
            else: self.errors[t]=message
    def snapshot(self, *, usage_today_display=False):
        with self.lock:
            modules={}
            reasons={}
            clock=now()
            for t in TYPES:
                p=self.data.get(t)
                status='no_data'
                if p:
                    updated=stamp(p['updatedAt'])
                    age=(clock-updated).total_seconds()
                    expired=age>=TTL[t]
                    if t in ('calendar.today','codex.usage'):
                        zone=ZoneInfo(p['data']['timezone'])
                        expired |= updated.astimezone(zone).date()!=clock.astimezone(zone).date()
                    status='stale' if expired else 'cached' if t in self.errors or age < -120 else 'live'
                    if t == 'github.repositories' and p['data']['state'] != 'ready':
                        status = 'stale' if p['data']['repositories'] else 'no_data'
                reason = self.errors.get(t)
                if status == 'stale' and not reason:
                    reason = 'Statistics day changed' if t in ('codex.usage','calendar.today') and updated.astimezone(zone).date() != clock.astimezone(zone).date() else 'Source snapshot exceeded TTL'
                modules[t]={'status':status,'snapshot':p}
                if reason: reasons[t]=reason
            upcoming = self.calendar_next
            if upcoming and (modules['calendar.today']['status'] == 'stale' or stamp(upcoming['startAt']) <= clock):
                upcoming = None
            diagnostic = dict(self.diagnostic)
            if diagnostic and diagnostic.get('observedTodayDate') != clock.date().isoformat():
                diagnostic.update(observedTodayTokens=None, observedTodayUpdatedAt=None)
            result = {'calendarNext':upcoming,'bridgeVersion':VERSION,'mode':self.mode,'modules':modules,
                      'freshnessReasons':reasons,'localDiagnostic':diagnostic,'errors':dict(self.errors)}
            if usage_today_display:
                result['usageTodayDisplay'] = project_usage_today(modules['codex.usage']['snapshot'], diagnostic, clock)
            return result

def demo(store, zone):
    at=now(); today=at.astimezone(zone).date()
    for t in DEMO_TYPES:
        p=json.loads((ROOT/'protocol/examples'/f'{t}.json').read_text(encoding='utf-8')); p['updatedAt']=iso(at)
        d=p['data']
        if t=='codex.quota':
            d['fiveHour']['resetAt']=iso(at+dt.timedelta(hours=3)); d['weekly']['resetAt']=iso(at+dt.timedelta(days=3))
        elif t=='codex.usage':
            d['timezone']=zone.key
            for i,r in enumerate(d['dailyLast7Days']): r['date']=(today-dt.timedelta(days=7-i)).isoformat()
        elif t=='codex.feed':
            for i,r in enumerate(d['messages']): r['occurredAt']=iso(at-dt.timedelta(minutes=i+1))
        store.put(p)

def account_error(exc):
    # The diagnostic endpoint is shared with the device and browser. Only expose
    # fixed collector messages there, never raw OS paths or account response text.
    known = {
        'missing completed daily bucket', 'invalid profile', 'invalid or duplicate day',
        'future bucket / timezone mismatch', 'sparse zero preconditions not met',
        'daily buckets exceed lifetime', 'Codex CLI not found', 'Codex CLI start failed', 'app-server timeout',
        'app-server closed', 'app-server method failed', 'old/conflicting snapshot',
        'future snapshot', 'snapshot too large', 'crossed statistics day', 'account changed during read', 'unrecognized quota windows',
    }
    if isinstance(exc, usage_evidence.EvidenceError):
        return str(exc)
    detail = str(exc)
    summary = 'Account read or validation failed: ' + type(exc).__name__
    return summary + ': ' + detail if detail in known else summary

def collect_once(store, args, zone):
    try:
        q, feed, diag = scan_local(args.codex_home / 'sessions', zone, store.session_cache)
        with store.lock:
            store.diagnostic = diag
        if feed:
            store.put(feed)
            store.error('codex.feed')
        else:
            store.error('codex.feed', 'Incomplete local scan or no supported events')
    except Exception:
        q = None
        with store.lock:
            store.diagnostic = {}
        store.error('codex.feed', 'Local scan failed')

    if not args.account:
        if q:
            try:
                store.put(q)
                store.error('codex.quota')
            except ValueError:
                store.error('codex.quota', 'Older local quota snapshot')
        else:
            store.error('codex.quota', 'No local quota snapshot')
        store.error('codex.usage', 'Account collection disabled')
        return

    with _RpcRound(args.codex_exe) as rpc:
        _collect_account(store, args, zone, rpc)


def _collect_account(store, args, zone, rpc):
    try:
        scope = account_scope(rpc)
    except Exception:
        for kind in ('codex.quota', 'codex.usage'):
            store.error(kind, 'Account identity unavailable')
        return

    def bind_scope(identity):
        with store.lock:
            if store.scope != identity:
                for kind in ('codex.quota', 'codex.usage'):
                    store.data.pop(kind, None)
                store.usage_validated_at = None
                store.scope = identity
    bind_scope(scope)
    for kind in ('codex.quota', 'codex.usage'):
        try:
            if kind == 'codex.quota':
                snapshot = current_quota(rpc)
            else:
                snapshot, wham_confirmed = read_account_usage(
                    rpc, zone,
                    assume_missing_zero=getattr(args, 'assume_missing_zero', False))
            # A running CLI may hold a stale identity after an external login.
            # Recheck in a fresh process, then reuse it for the next read.
            rpc.restart()
            after = account_scope(rpc)
            bind_scope(after)
            if after != scope:
                # Both snapshots have been dropped. Do not start WHAM reads
                # for a different account before the next collection.
                for affected in ('codex.quota', 'codex.usage'):
                    store.error(affected, account_error(ValueError('account changed during read')))
                return
            if kind == 'codex.usage':
                store.put(snapshot, usage_scope=scope, wham_confirmed=wham_confirmed)
            else:
                store.put(snapshot)
                store.error(kind)
        except Exception as exc:
            rpc.restart()
            store.error(kind, account_error(exc))

def collect(store,args,zone):
    while not STOP.is_set():
        collect_once(store, args, zone)
        STOP.wait(args.interval)

def handler(store,key):
    class Handler(BaseHTTPRequestHandler):
        timeout=5
        def handle(self):
            try: super().handle()
            except (ConnectionError,TimeoutError): pass
        def log_message(self,*args): pass
        def send_json(self,code,obj): self.respond(code,json.dumps(obj,ensure_ascii=False,allow_nan=False,separators=(',',':')).encode(),'application/json; charset=utf-8')
        def respond(self,code,body,mime):
            self.send_response(code); self.send_header('X-Nivea-Mode',store.mode); self.send_header('X-Nivea-Status',getattr(self,'module_status','no_data')); self.send_header('Content-Type',mime); self.send_header('Content-Length',str(len(body))); self.send_header('Cache-Control','no-store'); self.send_header('X-Content-Type-Options','nosniff'); self.end_headers(); self.wfile.write(body)
        def do_GET(self):
            # Prevent browser DNS-rebinding against the local server. API is token-protected even on localhost.
            host=self.headers.get('Host','').split(':')[0]
            if host not in ('localhost','127.0.0.1') and not all(c in '0123456789.' for c in host): return self.send_json(400,{'error':'invalid_host'})
            if self.path in ('/','/simulator'):
                name='index.html' if self.path=='/' else 'simulator.html'; return self.respond(200,(ROOT/name).read_bytes(),'text/html; charset=utf-8')
            if self.path.startswith('/api/') and not hmac.compare_digest(self.headers.get('Authorization','').encode(),('Bearer '+key).encode()): return self.send_json(401,{'error':'unauthorized'})
            if self.path=='/api/v1/health':
                self.module_status='live'
                return self.send_json(200,{'version':VERSION,'mode':store.mode})
            if self.path.partition('?')[0] == '/api/v1/calendar/range':
                try:
                    request = calendar_range.read_query(self.path.partition('?')[2])
                    with store.lock:
                        snapshot = store.calendar_range
                    view = calendar_range.project(snapshot, now(), *request)
                    body = json.dumps(view, ensure_ascii=False, separators=(',', ':')).encode()
                except (ValueError, OverflowError):
                    return self.send_json(400, {'error': 'invalid_calendar_range'})
                if len(body) > calendar_range.MAX_BODY:
                    return self.send_json(503, {'error': 'calendar_range_too_large'})
                self.module_status = {'ready': 'live', 'empty': 'live', 'cached': 'cached'}.get(
                    view['state'], 'no_data')
                return self.respond(200, body, 'application/json; charset=utf-8')
            if self.path == '/api/v1/codex/usage-today':
                with store.lock:
                    local = device_usage_today(store.diagnostic, now()) if store.mode == 'live' else None
                if local is None:
                    return self.respond(204, b'', 'application/json; charset=utf-8')
                self.module_status = 'live'
                return self.send_json(200, local)
            if self.path == '/api/v1/news/rss':
                with store.lock:
                    news = news_source.current_view(store.news, now())
                self.module_status = news['freshness']
                if self.module_status == 'partial_failure':
                    self.module_status = 'cached' if news['usingCache'] else 'live'
                return self.send_json(200, news)
            wants_usage_today = (self.path == '/api/v1/snapshot'
                                 and self.headers.get('X-Nivea-Usage-Today') == 'display-v1')
            s = store.snapshot(usage_today_display=wants_usage_today)
            if self.headers.get('X-Nivea-Weather') != 'forecast-v1':
                weather_module = s['modules']['weather.current']
                packet = weather_module['snapshot']
                if packet and 'forecast' in packet:
                    weather_module['snapshot'] = {k:v for k,v in packet.items() if k != 'forecast'}
            if self.path=='/api/v1/snapshot': return self.send_json(200,s)
            for t in TYPES:
                if self.path=='/api/v1/'+t.replace('.','/'):
                    m = s['modules'][t]
                    self.module_status = m['status']
                    if t == 'github.repositories' and m['snapshot'] and self.module_status == 'no_data':
                        # Older H716 parsers accept this header for a diagnostic envelope.
                        self.module_status = 'cached'
                    return self.send_json(200,m['snapshot']) if m['snapshot'] else self.send_json(503,{'error':'no_data'})
            return self.send_json(404,{'error':'not_found'})
    return Handler

def main():
    p=argparse.ArgumentParser(); p.add_argument('--demo',action='store_true'); p.add_argument('--account',action='store_true'); p.add_argument('--timezone',default='UTC'); p.add_argument('--assume-missing-zero',action='store_true'); p.add_argument('--codex-home',type=pathlib.Path,default=pathlib.Path(os.environ.get('CODEX_HOME',pathlib.Path.home()/'.codex'))); p.add_argument('--codex-exe',default='codex'); p.add_argument('--interval',type=int,default=120); p.add_argument('--lan',action='store_true'); p.add_argument('--port',type=int,default=8765); p.add_argument('--bind',type=ipaddress.IPv4Address); p.add_argument('--import-dir',type=pathlib.Path); p.add_argument('--calendar-source',choices=['computer','phone']); p.add_argument('--weather-provider'); p.add_argument('--weather-place'); p.add_argument('--no-media',action='store_true'); p.add_argument('--stop-on-stdin',action='store_true'); p.add_argument('--github-config',type=pathlib.Path,default=pathlib.Path(os.environ.get('LOCALAPPDATA',pathlib.Path.home()))/'NiveaInk'/'Bridge'/'github.json'); p.add_argument('--weather-dir',type=pathlib.Path); p.add_argument('--calendar-config',type=pathlib.Path); p.add_argument('--news-config',type=pathlib.Path); p.add_argument('--transport',choices=TRANSPORTS,default='ble'); args=p.parse_args()
    transport_error = validate_transport(args.transport, args.lan, args.bind)
    if transport_error: p.error(transport_error)
    if args.bind and not (args.bind.is_loopback or any(args.bind in ipaddress.IPv4Network(n) for n in ('10.0.0.0/8','172.16.0.0/12','192.168.0.0/16'))): p.error('bind a private interface')
    if args.bind and not args.bind.is_loopback and not args.lan: p.error('LAN bind requires --lan')
    if args.lan and not args.bind: p.error("specify the trusted private interface using --bind")
    if args.interval<30: p.error('interval must be >=30s')
    if args.demo and args.account: p.error('demo and account are mutually exclusive')
    zone=ZoneInfo(args.timezone); store=Store(); key=os.environ.get('NIVEA_BRIDGE_PAIRING_KEY')
    if not key:
        if not sys.stdin.isatty():
            p.error('supply the pairing key from a local secret store or interactive console')
        with warnings.catch_warnings():
            warnings.simplefilter('error',getpass.GetPassWarning)
            try:
                key=getpass.getpass('Pairing key from local password manager (hidden): ')
            except (getpass.GetPassWarning,EOFError):
                p.error('hidden local input unavailable; use a local secret store')
    if not 24<=len(key)<=128 or not all(ch.isascii() and (ch.isalnum() or ch in '-_') for ch in key):
        p.error('pairing key must be 24-128 URL-safe characters')
    # Only BLE mode needs the Windows BLE runtime. The HTTP fallback must keep
    # working on a machine without Bleak installed.
    transport_factory = None
    pairing = True
    if args.transport == 'ble':
        try:
            from ble_transport import BleTransport, TransportConfig
        except ImportError as exc:
            p.error(f'BLE dependencies unavailable: {exc}. Run setup.bat.')
        # The H716 requires an encrypted bonded link. Pairing stays on unless the
        # operator explicitly opts out for a legacy prototype device.
        pairing = os.environ.get('NIVEA_BLE_PAIR', '1').strip().lower() not in ('0', 'false', 'no', 'off')
        def transport_factory():
            return BleTransport(TransportConfig(pair=pairing))
    server=ThreadingHTTPServer((str(args.bind) if args.bind else '127.0.0.1',args.port),handler(store,key))
    workers = []
    if args.demo:
        store.mode='demo'
        demo(store,zone)
    else:
        # Collectors are transport-independent and are created exactly once.
        # The BLE publisher below only consumes Store; it never starts collectors.
        workers = [threading.Thread(target=collect,args=(store,args,zone),daemon=True),
                   threading.Thread(target=collect_sources,args=(store,args,STOP),daemon=True),
                   threading.Thread(target=github_source.run,args=(store,STOP,args.github_config),daemon=True)]
        if args.weather_dir and not args.weather_provider:
            import weather
            workers.append(threading.Thread(target=weather.run,args=(store,STOP,args.weather_dir),daemon=True))
        if args.calendar_config and not (args.calendar_source and args.import_dir):
            import calendar_source
            workers.append(threading.Thread(target=calendar_source.run,args=(store,STOP,args.calendar_config,now),daemon=True))
        if args.news_config:
            workers.append(threading.Thread(target=news_source.run,args=(store,STOP,args.news_config),daemon=True))
        for worker in workers:
            worker.start()
    if args.transport == 'ble':
        configure_ble_logging()
        import ble_publisher
        worker = threading.Thread(
            target=ble_publisher.run, args=(store, STOP, now, device_usage_today, transport_factory), daemon=True
        )
        workers.append(worker)
        worker.start()
    if args.stop_on_stdin:
        def supervise():
            # The parent owns this pipe. EOF also stops an orphaned listener.
            for line in sys.stdin:
                if line.strip() == 'stop':
                    break
            STOP.set()
            server.shutdown()
        threading.Thread(target=supervise,daemon=True).start()
    print(f'Nivea Bridge {VERSION} | {store.mode} | transport={args.transport} | http://{server.server_address[0]}:{server.server_port}/',flush=True)
    if args.transport == 'ble':
        print('BLE transport active; loopback HTTP is diagnostics/simulator only.',flush=True)
        if args.demo:
            print('DEMO DATA: this run is not a production live data source.',flush=True)
        if not pairing:
            print('BLE pairing disabled by NIVEA_BLE_PAIR; the current H716 requires an encrypted link.',flush=True)
    else:
        print('Legacy HTTP/Wi-Fi transport active; BLE publisher disabled.',flush=True)
    if args.lan: print('LAN enabled: trusted private network only; HTTP is not encrypted.',flush=True)
    try: server.serve_forever()
    except KeyboardInterrupt: pass
    finally:
        STOP.set()
        server.server_close()
        for worker in workers:
            worker.join(timeout=6)
if __name__=='__main__': main()

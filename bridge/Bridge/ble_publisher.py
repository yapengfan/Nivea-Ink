"""Publish the Bridge's real snapshots over the reusable BLE transport."""
import copy
import datetime as dt
import hashlib
import json
import logging

import calendar_range
import news_source

log = logging.getLogger(__name__)

CALENDAR_SNAPSHOT = 'nivea.calendar.snapshot'
USAGE_OBSERVATION = 'nivea.usage.observation'
CALENDAR_RANGE = 'nivea.calendar.range'
REQUEST_FIELDS = ('first', 'day', 'offset')
QUOTA_SNAPSHOT = 'nivea.quota.snapshot'


def _message_key(message):
    kind = message['type']
    if kind == QUOTA_SNAPSHOT:
        return 'codex.quota'
    if kind == 'music.current' and message.get('source') == 'phone':
        return 'music.phone'
    return kind


def _digest(message):
    raw = json.dumps(message, ensure_ascii=False, allow_nan=False, sort_keys=True,
                     separators=(',', ':')).encode('utf-8')
    return hashlib.sha256(raw).hexdigest()


class Publisher:
    """One BLE publisher over a Store fed by the existing collectors."""

    def __init__(self, store, now, usage_observation, transport, interval=15):
        self.store = store
        self.now = now
        self.usage_observation = usage_observation
        self.transport = transport
        self.interval = interval
        self._sent = {}
        self._heartbeats = {}
        self._meta = {}
        self._connected = False
        self._generation = None
        self._clean_round = None
        self._offline_wait = interval
        if getattr(store, 'mode', 'live') != 'live':
            log.warning('BLE publisher is running in %s mode; payloads are not production live data',
                        store.mode)

    def messages(self):
        """Build the current V1 payloads without modifying schema or timestamps."""
        clock = self.now()
        request = None
        try:
            request = self.transport.read_calendar_request()
        except Exception as exc:
            log.warning('BLE calendar request unavailable: %s', exc)

        with self.store.lock:
            snapshot = self.store.snapshot()
            try:
                news = news_source.current_view(self.store.news, clock)
            except Exception as exc:
                log.warning('BLE news snapshot unavailable: %s', exc)
                news = None
            packets = []
            for entry in snapshot['modules'].values():
                packet = entry['snapshot']
                if packet is None:
                    continue
                # Keep V1 packets intact. A cached/stale quota needs explicit
                # source freshness, which the strict business schema cannot carry.
                if packet['type'] == 'codex.quota' and entry['status'] in ('cached', 'stale'):
                    packets.append({'type': QUOTA_SNAPSHOT, 'payload': {
                        'status': entry['status'], 'snapshot': packet}})
                else:
                    packets.append(packet)
                log.debug('BLE source type=%s status=%s updatedAt=%s',
                          packet.get('type'), entry['status'], packet.get('updatedAt'))
            if news is not None:
                packets.append(news)
            calendar = {key: snapshot[key] for key in ('mode', 'modules', 'calendarNext', 'errors')}
            calendar['modules'] = {'calendar.today': snapshot['modules']['calendar.today']}
            # Only calendar.today errors are consumed by calendarSnapshotValue.
            # Other collectors must not provoke a spurious calendar delivery.
            calendar['errors'] = {k: v for k, v in calendar['errors'].items()
                                  if k == 'calendar.today'}
            try:
                observation = (self.usage_observation(self.store.diagnostic, clock)
                               if self.store.mode == 'live' else None)
            except Exception as exc:
                log.warning('BLE usage observation unavailable: %s', exc)
                observation = None
            current_range = self.store.calendar_range

        messages = []
        meta = {}
        if self.store.mode == 'live':
            messages.append({'type': CALENDAR_SNAPSHOT, 'payload': calendar})
            calendar_packet = snapshot['modules']['calendar.today']['snapshot']
            meta[CALENDAR_SNAPSHOT] = (
                snapshot['modules']['calendar.today']['status'],
                calendar_packet.get('updatedAt') if calendar_packet else None)
        if observation is not None:
            messages.append({'type': USAGE_OBSERVATION, 'payload': observation})
            meta[USAGE_OBSERVATION] = ('diagnostic', None)
        if (isinstance(request, dict)
                and all(type(request.get(field)) is int for field in REQUEST_FIELDS)
                and request['offset'] >= 0):
            try:
                query = 'first={first}&day={day}&offset={offset}'.format(**request)
                key = calendar_range.read_query(query)
                view = calendar_range.project(current_range, clock, *key)
                messages.append({'type': CALENDAR_RANGE, 'payload': view})
                meta[CALENDAR_RANGE] = (view.get('state'), view.get('updatedAt'))
            except Exception as exc:
                log.warning('BLE calendar range unavailable: %s', exc)
        for entry in snapshot['modules'].values():
            packet = entry['snapshot']
            if packet is None:
                continue
            key = _message_key(packet)
            if key not in meta:
                meta[key] = (entry['status'], packet.get('updatedAt'))
        if news is not None:
            meta.setdefault('news.rss', (news.get('freshness'), news.get('updatedAt')))
        self._meta = meta
        messages.extend(packets)

        unique = []
        seen = set()
        for message in messages:
            key = _message_key(message)
            if key in seen:
                log.warning('BLE duplicate outbound module ignored: %s', key)
                continue
            seen.add(key)
            unique.append(message)
        return unique

    def _connection_summary(self):
        try:
            status = self.transport.connection_status
            return getattr(status, 'pairing', 'unknown'), getattr(status, 'mtu_size', None)
        except Exception:
            return 'unknown', None

    def _connection_generation(self):
        try:
            return self.transport.connection_status.generation
        except Exception:
            return None

    def _same_connection(self, generation):
        return self.transport.is_connected and self._connection_generation() == generation

    def _heartbeat(self, key, message):
        """ACK watermark for strictly timestamp-only, non-urgent observations."""
        if self.interval > 15 or self.store.mode != 'live':
            return None
        stamp = 'updatedAt'
        if key == CALENDAR_SNAPSHOT:
            # The receiver binds updatedAt only to a non-empty calendarNext.
            # The separate V1 calendar.today always carries the real timestamp.
            envelope = message['payload']
            entry = envelope['modules']['calendar.today']
            body = entry['snapshot']
            if (envelope['mode'] != 'live' or envelope['calendarNext'] is not None
                    or envelope['errors'] or entry['status'] != 'live' or not body
                    or body.get('source') != 'computer' or not isinstance(body.get('data'), dict)
                    or not body['data'].get('date')):
                return None
        elif key == USAGE_OBSERVATION:
            body = message['payload']
            stamp = 'observedAt'
            if (body.get('source') != 'local' or body.get('timezone') != 'UTC'
                    or type(body.get('tokens')) is not int or body['tokens'] < 0):
                return None
        elif key == CALENDAR_RANGE:
            body = message['payload']
            if body['state'] not in ('ready', 'empty'):
                return None
        elif key == 'music.current':
            # H716 uses updatedAt to break ties across sources. Keep every
            # sample when a phone is present or was sent on this connection.
            if (message.get('source') != 'computer' or self._meta[key][0] != 'live'
                    or 'music.phone' in self._meta or 'music.phone' in self._sent):
                return None
            body = message
        else:
            return None
        try:
            at = dt.datetime.fromisoformat(body[stamp])
            if at.tzinfo is None:
                return None
            at = at.astimezone(dt.timezone.utc)
        except (KeyError, TypeError, ValueError, OverflowError):
            return None
        if key == USAGE_OBSERVATION and body.get('date') != at.date().isoformat():
            return None
        return _digest({k: v for k, v in body.items() if k != stamp}), at

    def _can_wait(self, key, sample):
        previous = self._heartbeats.get(key)
        if not previous or sample[0] != previous[0]:
            return False
        before, latest = previous[1], sample[1]
        clock = self.now()
        if not before < latest <= clock:
            return False
        if key == CALENDAR_SNAPSHOT:
            # No independent expiry for empty next-event metadata. The day,
            # event list and all other packet fields are in the ACK digest.
            return True
        age = (clock - before).total_seconds()
        if key == USAGE_OBSERVATION:
            # Overview uses the UTC day and tokens. observedAt expires after
            # 30 minutes on H716. Renew unchanged samples well before expiry.
            # Align renewal with the next 120 s scan when possible, so we
            # avoid introducing an isolated write between Feed deliveries.
            return (age < 300 and (latest - before).total_seconds() < 240
                    and latest.date() == clock.astimezone(dt.timezone.utc).date())
        if key == CALENDAR_RANGE:
            # The grid does not display updatedAt. The 90 s source health
            # check and the first/day/offset request still run every round.
            return age < 60
        # Music displays the minute and expires at 60 s. Leave one normal
        # 15 s round plus 10 s margin. Never replace a real source timestamp.
        return (age < 35 and before.replace(second=0, microsecond=0)
                == latest.replace(second=0, microsecond=0))

    def publish_once(self):
        """Track acknowledged snapshots independently for the current connection."""
        tx = self.transport
        if not tx.is_connected:
            if self._connected:
                log.warning('BLE link lost; waiting for reconnect')
            self._connected = False
            self._sent.clear()
            self._heartbeats.clear()
            self._clean_round = None
            if getattr(tx, 'recovery_active', False):
                # The transport owns discovery and backoff. Do not race it.
                return 0
            try:
                tx.connect()
            except Exception as exc:
                log.warning('BLE connect failed: %s', exc)
                return 0
            if not tx.is_connected:
                log.warning('BLE connect did not establish a link')
                return 0

        generation = self._connection_generation()
        new_connection = not self._connected or generation != self._generation
        if new_connection:
            pairing, mtu = self._connection_summary()
            log.info('BLE connected: generation=%s pairing=%s mtu=%s', generation, pairing, mtu)
            if pairing == 'unpaired':
                log.warning('BLE link is unpaired; the H716 requires an encrypted bonded link')
            # ACKs from a previous connection cannot suppress this connection's
            # snapshots. Each module must earn its own new acknowledgement.
            self._sent.clear()
            self._heartbeats.clear()
            self._clean_round = None
            self._connected = True
            self._generation = generation

        # Re-evaluate time-dependent freshness and calendar selection even on
        # idle rounds. Only skip serialization if every message was ACKed on
        # this generation. A detached copy also detects in-place changes.
        messages = self.messages()
        # Renew a returning local observation or reopened Calendar request
        # even if the first sample still matches a formerly ACKed payload.
        for key in (CALENDAR_RANGE, USAGE_OBSERVATION):
            if key not in self._meta:
                self._sent.pop(key, None)
                self._heartbeats.pop(key, None)
        if self._clean_round == messages and self._same_connection(generation):
            return 0
        self._clean_round = None
        complete = True
        sent = 0
        for message in messages:
            if not self._same_connection(generation):
                self._connected = False
                self._sent.clear()
                break
            key = _message_key(message)
            digest = _digest(message)
            if self._sent.get(key) == digest:
                continue
            heartbeat = self._heartbeat(key, message)
            if heartbeat and self._can_wait(key, heartbeat):
                # Only the redundant companion is final. Recheck all time-
                # limited deferrals on the next tick, even if collection stops.
                if key != CALENDAR_SNAPSHOT:
                    complete = False
                continue
            self._heartbeats.pop(key, None)
            # A timeout is ambiguous: the receiver may have applied the payload.
            # Do not retain a previous digest after attempting a different value.
            self._sent.pop(key, None)
            try:
                ack = tx.send(message)
            except Exception as exc:
                complete = False
                log.warning('BLE send failed module=%s: %s', key, exc)
                if not self._same_connection(generation):
                    self._connected = False
                    self._sent.clear()
                    break
                continue
            # send() may internally reconnect. Never attribute its ACK to an
            # obsolete generation; the next round starts a fresh ledger.
            if not self._same_connection(generation):
                self._connected = False
                self._sent.clear()
                break
            self._sent[key] = digest
            if heartbeat:
                self._heartbeats[key] = heartbeat
            sent += 1
            status, updated = self._meta.get(key, ('unknown', None))
            log.info('BLE sent type=%s module=%s status=%s updatedAt=%s',
                     message['type'], key, status, updated)
            log.debug('BLE ACK module=%s msgId=%s len=%s crc32=%s', key,
                      getattr(ack, 'msg_id', None), getattr(ack, 'length', None),
                      getattr(ack, 'crc32', None))
        if complete and self._same_connection(generation):
            self._clean_round = copy.deepcopy(messages)
        if sent:
            log.info('BLE published %d message(s)%s', sent,
                     ' (resend after reconnect)' if new_connection else '')
        return sent

    def run(self, stop):
        while not stop.is_set():
            try:
                self.publish_once()
            except Exception:
                log.exception('BLE publisher round failed')
            # Cold start without a device has no transport reconnect task.
            # Only this case backs off. Auto-recovery and connected calendar
            # requests keep the existing cadence.
            if self.transport.is_connected or getattr(self.transport, 'recovery_active', False):
                self._offline_wait = self.interval
                stop.wait(self.interval)
            else:
                stop.wait(self._offline_wait)
                self._offline_wait = min(max(60, self.interval), 2 * self._offline_wait)


def run(store, stop, now, usage_observation, transport_factory=None, interval=15):
    """Create the BLE transport and publish the Store's current snapshots."""
    if transport_factory is None:
        from ble_transport import BleTransport
        transport_factory = BleTransport
    tx = transport_factory()
    try:
        Publisher(store, now, usage_observation, tx, interval).run(stop)
    finally:
        tx.close()

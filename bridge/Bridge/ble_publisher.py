"""Publish the Bridge's real snapshots over the reusable BLE transport."""
import copy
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

    def publish_once(self):
        """Track acknowledged snapshots independently for the current connection."""
        tx = self.transport
        if not tx.is_connected:
            if self._connected:
                log.warning('BLE link lost; waiting for reconnect')
            self._connected = False
            self._sent.clear()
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
            self._clean_round = None
            self._connected = True
            self._generation = generation

        # Re-evaluate time-dependent freshness and calendar selection even on
        # idle rounds. Only skip serialization if every message was ACKed on
        # this generation. A detached copy also detects in-place changes.
        messages = self.messages()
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

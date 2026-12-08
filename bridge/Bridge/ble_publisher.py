"""Publish the Bridge's real snapshots over the reusable BLE transport."""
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
        self._force = True
        self._connected = False
        self._generation = None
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
            if packet.get('type') not in meta:
                meta[packet['type']] = (entry['status'], packet.get('updatedAt'))
        if news is not None:
            meta.setdefault('news.rss', (news.get('freshness'), news.get('updatedAt')))
        self._meta = meta
        messages.extend(packets)

        unique = []
        seen = set()
        for message in messages:
            if message['type'] in seen:
                log.warning('BLE duplicate outbound type ignored: %s', message['type'])
                continue
            seen.add(message['type'])
            unique.append(message)
        return unique

    def _connection_summary(self):
        try:
            status = self.transport.connection_status
            return getattr(status, 'pairing', 'unknown'), getattr(status, 'mtu_size', None)
        except Exception:
            return 'unknown', None

    def publish_once(self):
        """Send changed payloads, and all payloads immediately after a reconnect."""
        tx = self.transport
        if not tx.is_connected:
            if self._connected:
                log.warning('BLE link lost; waiting for reconnect')
                self._connected = False
            try:
                tx.connect()
            except Exception as exc:
                log.warning('BLE connect failed: %s', exc)
                return 0
            if not tx.is_connected:
                log.warning('BLE connect did not establish a link')
                return 0

        if not self._connected:
            pairing, mtu = self._connection_summary()
            log.info('BLE connected: pairing=%s mtu=%s', pairing, mtu)
            if pairing == 'unpaired':
                log.warning('BLE link is unpaired; the H716 requires an encrypted bonded link')
            self._force = True
            self._connected = True

        try:
            generation = self.transport.connection_status.generation
        except Exception:
            generation = None
        if generation is not None:
            if self._generation is None:
                self._generation = generation
            elif generation != self._generation:
                log.info('BLE reconnected: generation=%s; resending latest snapshots',
                         generation)
                self._force = True
                self._generation = generation

        messages = self.messages()
        force = self._force
        sent = 0
        for message in messages:
            kind = message['type']
            digest = _digest(message)
            if not force and self._sent.get(kind) == digest:
                continue
            try:
                ack = tx.send(message)
            except Exception as exc:
                log.warning('BLE send failed type=%s: %s', kind, exc)
                if not tx.is_connected:
                    self._connected = False
                    self._force = True
                    break
                continue
            self._sent[kind] = digest
            sent += 1
            status, updated = self._meta.get(kind, ('unknown', None))
            log.info('BLE sent type=%s status=%s updatedAt=%s', kind, status, updated)
            log.debug('BLE ACK type=%s msgId=%s len=%s crc32=%s', kind,
                      getattr(ack, 'msg_id', None), getattr(ack, 'length', None),
                      getattr(ack, 'crc32', None))
        if force and sent:
            self._force = False
        if sent:
            log.info('BLE published %d message(s)%s', sent,
                     ' (resend after reconnect)' if force else '')
        return sent

    def run(self, stop):
        while not stop.is_set():
            try:
                self.publish_once()
            except Exception:
                log.exception('BLE publisher round failed')
            stop.wait(self.interval)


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

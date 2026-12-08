"""Read-only live verification of real Bridge sources through the BLE Publisher.

This is an operator verification tool, not part of the Bridge service. It reads
the existing production configuration (calendar.ics, news.json, weather/position)
and the Windows/Codex data, builds a Store, then runs BlePublisher against a
recording transport. It never starts HTTP or BLE, never writes production
configuration, and never uses bridge.demo().
"""
import argparse
import datetime as dt
import json
import os
import pathlib
import tempfile
from types import SimpleNamespace

import bridge
import calendar_range
import calendar_source
import news_source
import sources
import weather
import ble_publisher

UTC = dt.timezone.utc
DEFAULT_CONFIG = pathlib.Path(os.environ.get('LOCALAPPDATA', pathlib.Path.home())) / 'NiveaInk' / 'Bridge'


class RecordingTransport:
    is_connected = False

    def __init__(self, request):
        self.request = request
        self.sent = []
        self.connection_status = SimpleNamespace(pairing='paired', mtu_size=517)

    def connect(self):
        self.is_connected = True

    def read_calendar_request(self):
        return dict(self.request)

    def send(self, message):
        raw = json.dumps(message, ensure_ascii=False, separators=(',', ':')).encode('utf-8')
        self.sent.append(message)
        return SimpleNamespace(msg_id=len(self.sent), length=len(raw), crc32='0' * 8)

    def close(self):
        self.is_connected = False


def calendar_request(store, clock):
    events = store.calendar_range[3] if store.calendar_range[0] in ('ready', 'cached') else ()
    if events:
        start = events[0][0]
        day_date = start.date() if isinstance(start, dt.datetime) else start
        day = day_date.toordinal() - calendar_range.EPOCH
        return {'first': day - 7, 'day': day, 'offset': 0}
    today = clock.astimezone(calendar_range.ZONE).date()
    day = today.toordinal() - calendar_range.EPOCH
    return {'first': day - 7, 'day': day, 'offset': 0}


def collect_codex(store, args, zone):
    codex_args = SimpleNamespace(
        codex_home=args.codex_home,
        account=not args.no_account,
        codex_exe=args.codex_exe,
        assume_missing_zero=True,
    )
    bridge.collect_once(store, codex_args, zone)


def collect_music(store):
    sources.collect_once(store, SimpleNamespace(
        no_media=False, import_dir=None, calendar_source=None,
        weather_place=None, weather_provider=None))


def collect_weather(store, folder):
    position = json.loads((folder / 'position.json').read_text(encoding='utf-8-sig'))
    packet = weather.forecast(position, position['name'])
    if packet.get('provider') != 'Open-Meteo':
        raise ValueError('weather provider is not Open-Meteo')
    store.put(packet)
    store.error('weather.current')


def collect_news(store, config_path):
    feeds, minutes, limit, balance = news_source.config(config_path)
    if not feeds:
        raise ValueError('news has no enabled feeds')
    with tempfile.TemporaryDirectory(prefix='nivea-news-verify-') as folder:
        collector = news_source.Collector(pathlib.Path(folder) / 'news-cache.json')
        envelope = collector.collect(feeds, limit, balance_publishers=balance,
                                     refresh_minutes=minutes)
    store.news = envelope
    return envelope


def collect_calendar(store, config_path, clock):
    collector = calendar_source.Collector(config_path, store)
    collector.poll(clock)
    if store.calendar_range[0] not in ('ready', 'cached'):
        raise ValueError('calendar range is ' + str(store.calendar_range[0]))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--config-dir', type=pathlib.Path, default=DEFAULT_CONFIG)
    parser.add_argument('--timezone', default='Asia/Shanghai')
    parser.add_argument('--codex-home', type=pathlib.Path,
                        default=pathlib.Path(os.environ.get('CODEX_HOME', pathlib.Path.home() / '.codex')))
    parser.add_argument('--codex-exe', default='codex')
    parser.add_argument('--no-account', action='store_true',
                        help='skip the Codex account read; codex.usage will be reported missing')
    args = parser.parse_args()
    zone = bridge.ZoneInfo(args.timezone)
    clock = dt.datetime.now(UTC)
    store = bridge.Store()
    reasons = {}

    try:
        collect_codex(store, args, zone)
    except Exception as exc:
        reasons['codex'] = type(exc).__name__ + ': ' + str(exc)

    try:
        collect_music(store)
    except Exception as exc:
        reasons['music.current'] = type(exc).__name__ + ': ' + str(exc)

    try:
        collect_weather(store, args.config_dir / 'weather')
    except Exception as exc:
        reasons['weather.current'] = type(exc).__name__ + ': ' + str(exc)

    try:
        collect_news(store, args.config_dir / 'news.json')
    except Exception as exc:
        reasons['news.rss'] = type(exc).__name__ + ': ' + str(exc)

    try:
        collect_calendar(store, args.config_dir / 'calendar.json', clock)
    except Exception as exc:
        reasons['calendar.today'] = type(exc).__name__ + ': ' + str(exc)

    transport = RecordingTransport(calendar_request(store, clock))
    publisher = ble_publisher.Publisher(store, lambda: clock, lambda diagnostic, at: None, transport)
    publisher.publish_once()
    sent = {}
    for message in transport.sent:
        sent[message['type']] = message
    snapshot = store.snapshot()

    required = ('codex.quota', 'codex.usage', 'codex.feed', 'music.current',
                'weather.current', 'news.rss', 'calendar.today', 'nivea.calendar.range')
    print('category                 status     updatedAt                         bytes  sent')
    print('------------------------ ---------- --------------------------------- -----  ----')
    for kind in required:
        if kind == 'news.rss':
            message = sent.get(kind)
            status = message.get('freshness') if message else 'missing'
            updated = message.get('updatedAt') if message else None
            size = len(json.dumps(message, ensure_ascii=False).encode('utf-8')) if message else 0
        elif kind == 'nivea.calendar.range':
            message = sent.get(kind)
            status = message['payload'].get('state') if message else 'missing'
            updated = message['payload'].get('updatedAt') if message else None
            size = len(json.dumps(message, ensure_ascii=False).encode('utf-8')) if message else 0
        else:
            module = snapshot['modules'].get(kind, {})
            packet = module.get('snapshot')
            message = sent.get(kind)
            status = module.get('status', 'missing')
            updated = packet.get('updatedAt') if packet else None
            size = len(json.dumps(message, ensure_ascii=False).encode('utf-8')) if message else 0
        print(f'{kind:24} {str(status):10} {str(updated):33} {size:5}  {"yes" if message else "NO"}')

    missing = [kind for kind in required if kind not in sent]
    range_message = sent.get('nivea.calendar.range', {})
    range_payload = range_message.get('payload', {}) if range_message else {}
    print()
    print('weather provider:', sent.get('weather.current', {}).get('provider'))
    print('calendar range:', range_payload.get('state'), 'total=', range_payload.get('total'),
          'events=', len(range_payload.get('events', [])))
    print('sent types:', ', '.join(sorted(sent)))
    if reasons:
        print('collection errors:')
        for key, value in reasons.items():
            print(' ', key, '-', value)
    if missing:
        print('MISSING:', ', '.join(missing))
        return 2
    print('PASS: all required categories reached the BLE publisher')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())

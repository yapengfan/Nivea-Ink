"""No network or BLE. Test the phone clock against the real Windows publisher."""
import csv
import datetime as dt
import json
import sys
import tempfile
from pathlib import Path
from types import SimpleNamespace

BASE = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(BASE / "bridge/Bridge"), str(BASE / "android/tools")]
import ble_publisher
import export_quota
from protocol.validate import validate
from ble_transport.protocol import parse_calendar_request


def compare():
    path = BASE / 'android/app/build/interop/cadence.csv'
    with path.open(encoding="utf-8", newline="") as stream:
        rows = list(csv.DictReader(stream))
    assert len(rows) == 181 * 3
    start = dt.datetime.fromisoformat("2026-12-26T07:21:05.013+00:00")
    for i, label in enumerate(("unchanged", "rapid", "burst")):
        emitted, phone = [], []

        def on_send(packet):
            at = dt.datetime.fromisoformat(packet['updatedAt'])
            emitted.append((sec, packet['data']['title'], round(at.timestamp() * 1000)))

        fake = SimpleNamespace(is_connected=True,send=on_send,
                               connection_status=SimpleNamespace(generation=1))
        publisher = ble_publisher.Publisher(SimpleNamespace(mode="live"), lambda: now, None, fake)
        assert publisher.interval == 15
        publisher.messages = lambda: [msg]
        for row in rows[i*181:(i+1)*181]:
            sec = int(row['seconds'])
            now = start + dt.timedelta(seconds=sec)
            if sec % 20 == 0:
                msg = dict(type="music.current", source="computer", updatedAt=now.isoformat(),
                           data={"title":row['callback']})
                publisher._meta = {"music.current": ("live",msg["updatedAt"])}
            if sec % publisher.interval == 0:
                publisher.publish_once()
            if row['sent']:
                phone.append((sec,row['sent'],int(row['sampleMs'])))
        assert emitted == phone, (label,emitted,phone)
        print(f"PASS {label}: identical {len(phone)} writes, sample timestamps, titles and offsets",
              [s for s,_,_ in phone])


def test_quota():
    sample = dict(type="codex.quota", schemaVersion=1, source="computer",
                  updatedAt="2026-12-26T07:21:05.013+00:00", other="discard",
                  data=dict(fiveHour=dict(remainingPercent=0, resetAt=None, extra="discard"),
                            weekly=dict(remainingPercent=73.4, resetAt="2026-12-28T07:00:00Z")))
    with tempfile.TemporaryDirectory() as root:
        f = export_quota.write(Path(root),sample)
        raw = f.read_text()
        assert "discard" not in raw and validate(json.loads(raw))["data"]["fiveHour"]["remainingPercent"] == 0
        for bad in [dict(sample,source="phone"),dict(sample,updatedAt="2026-12-03T00:00:00Z")]:
            try:
                export_quota.write(Path(root),bad)
                raise AssertionError("should refuse")
            except ValueError:
                assert f.read_text() == raw
    print("PASS V1 quota export, only allowed fields, zero, original time, reject rollback")


if __name__ == "__main__":
    compare()
    test_quota()
    request = parse_calendar_request(b'{"first":20100,"day":20105,"offset":3,"mobile":1}\x00')
    assert tuple(request[k] for k in ble_publisher.REQUEST_FIELDS) == (20100,20105,3)
    print("PASS desktop request with optional mobile capability")

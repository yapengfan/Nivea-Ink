"""Export one user-requested, minimal Codex quota packet to a chosen directory.

No background service. Never query account credentials, sessions or Usage.
The selected directory may be synced by the user; it contains no Bridge secrets.
"""
import argparse
import datetime as dt
import json
import math
import os
from pathlib import Path
import sys
import tempfile

NAME = "nivea-quota.json"


def _time(value):
    if not isinstance(value, str) or len(value) > 48:
        raise ValueError("bad time")
    when = dt.datetime.fromisoformat(value)
    if when.tzinfo is None:
        raise ValueError("timezone missing")
    return when.astimezone(dt.timezone.utc).isoformat(timespec="milliseconds")


def minimal(packet):
    if (packet.get("type") != "codex.quota" or packet.get("source") != "computer"
            or packet.get("schemaVersion") != 1):
        raise ValueError("unsupported snapshot")
    data = {}
    for name in ("fiveHour", "weekly"):
        src = packet["data"][name]
        pct, reset = src["remainingPercent"], src.get("resetAt")
        if pct is not None and (type(pct) not in (int, float)
                                or not math.isfinite(pct) or not 0 <= pct <= 100):
            raise ValueError("bad percent")
        data[name] = {"remainingPercent": pct, "resetAt": _time(reset) if reset is not None else None}
    if not any(row["remainingPercent"] is not None for row in data.values()):
        raise ValueError("no valid quota")
    return {"type": "codex.quota", "schemaVersion": 1, "source": "computer",
            "updatedAt": _time(packet["updatedAt"]), "data": data}


def write(directory, packet):
    dest = directory / NAME
    out = minimal(packet)
    if dest.is_symlink():
        raise ValueError("symlink")
    if dest.exists():
        if not dest.is_file() or dest.stat().st_size > 8192:
            raise ValueError("unrelated file")
        old = json.loads(dest.read_text(encoding="utf-8"))
        if not isinstance(old, dict) or old != minimal(old) or out["updatedAt"] < old["updatedAt"]:
            raise ValueError("refusing to replace unrelated or newer data")
    fd, tmp = tempfile.mkstemp(prefix=".nivea-quota-", suffix=".tmp", dir=directory)
    try:
        with os.fdopen(fd, "w", encoding="utf-8", newline="\n") as stream:
            json.dump(out, stream, separators=(",", ":"), allow_nan=False)
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(tmp, dest)
    finally:
        Path(tmp).unlink(missing_ok=True)
    return dest


def main():
    parser = argparse.ArgumentParser(description="Export a Codex quota snapshot. No account data or tokens.")
    parser.add_argument("directory", type=Path, help="Existing, user-selected private directory")
    parser.add_argument("--codex-exe", default="codex")
    args = parser.parse_args()
    if not args.directory.is_dir():
        parser.error("Choose an existing private directory.")
    sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "bridge" / "Bridge"))
    try:
        import bridge
        write(args.directory, bridge.current_quota(args.codex_exe))
    except Exception as exc:
        print("No export. Check Codex sign-in, Bridge Python dependencies and destination.",
              type(exc).__name__, file=sys.stderr)
        return 1
    print(NAME + " exported. Only share this file with your own phone.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

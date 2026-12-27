package ink.nivea.music;

import java.nio.charset.StandardCharsets;
import java.util.EnumMap;
import org.json.JSONObject;

/** Main-looper ledger. The accepted version is the exact packet in flight.
 * Never mark a newer, concurrently collected payload as delivered. */
final class Dispatch {
    final EnumMap<Source,Payload> latest = new EnumMap<>(Source.class);
    private final EnumMap<Source,Payload> sent = new EnumMap<>(Source.class);
    private final EnumMap<Source,Long> backoff = new EnumMap<>(Source.class);
    private boolean checked, mobile, calendar;
    private Payload transmitting;
    private Agenda.Query request;
    private long publishAt, checkAt;
    private final boolean wantGit, wantCalendar;

    Dispatch(boolean git, boolean cal) { wantGit = git; wantCalendar = cal; }

    void reset() {
        sent.clear();
        latest.remove(Source.RANGE);
        request = null;
        checked = mobile = calendar = false;
        transmitting = null;
        publishAt = checkAt = 0;
    }
    boolean needsRequest(long now) {
        return !checked ? wantGit || wantCalendar : wantCalendar && mobile && now >= checkAt;
    }
    boolean supported(Source s) {
        return !s.needsAdapter() || (s == Source.GITHUB ? mobile : calendar);
    }
    String restriction(Source s) {
        if (!s.needsAdapter() || !checked || supported(s)) return "";
        return mobile ? "仅预览 · 设备日历未开启" : "仅预览 · 需配套固件";
    }
    Agenda.Query query() { return request; }

    void capabilities(byte[] raw, long now) {
        checked = true;
        checkAt = now + Outbox.PUBLISH;
        mobile = calendar = false;
        Agenda.Query next = null;
        try {
            JSONObject caps = new JSONObject(new String(raw, StandardCharsets.UTF_8).trim());
            mobile = caps.optInt("mobile", 0) == 1;
            if (mobile && wantCalendar && caps.has("offset")) {
                next = Agenda.Query.read(caps);
                calendar = true;
            }
        } catch (Exception invalid) { /* old or malformed response: never guess capabilities */ }
        if (next == null || request == null || !request.key().equals(next.key())) {
            latest.remove(Source.RANGE);
            sent.remove(Source.RANGE);
            request = next;
        }
    }
    boolean update(Payload p) {
        if (p.source == Source.RANGE && (request == null || !p.query.equals(request.key()))) return false;
        latest.put(p.source, p);
        return true;
    }
    void reject(long now) {
        if (transmitting != null) backoff.put(transmitting.source, now + 60_000);
        transmitting = null;
    }
    void delivered() {
        if (transmitting == null) throw new IllegalStateException("No packet");
        sent.put(transmitting.source, transmitting);
        backoff.remove(transmitting.source);
        transmitting = null;
    }
    boolean acknowledged(Source s) {
        Payload p = latest.get(s);
        return p != null && p.same(sent.get(s));
    }
    long due(long wall) {
        long due = wantCalendar && mobile ? checkAt : Long.MAX_VALUE;
        for (Payload p : latest.values()) {
            Source s = p.source;
            if (!supported(s) || p.expires <= wall || acknowledged(s)) continue;
            if (s == Source.RANGE && (request == null || !sent.containsKey(Source.CALENDAR))) continue;
            due = Math.min(due,Math.max(publishAt,backoff.getOrDefault(s,0L)));
        }
        return due;
    }

    Payload take(long elapsed, long wall) {
        if (transmitting != null || needsRequest(elapsed)) return null;
        for (Source s : Source.values()) {
            if (s != Source.RANGE && elapsed < publishAt) continue;
            Payload p = latest.get(s);
            if (p == null || !supported(s) || p.expires <= wall || acknowledged(s)
                    || elapsed < backoff.getOrDefault(s, 0L)) continue;
            if (s == Source.RANGE && (request == null || !sent.containsKey(Source.CALENDAR))) continue;
            return transmitting = p;
        }
        if (elapsed >= publishAt) publishAt = elapsed + Outbox.PUBLISH;
        return null;
    }
}

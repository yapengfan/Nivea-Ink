package ink.nivea.music;

import java.util.EnumMap;

/** In-process only. Opening preview, then starting the service or restarting
 * it does not buy a new publication timestamp or another public API request.
 * File, calendar and media permissions must be checked on every read. */
final class PublicWindow {
    private static final class Record {
        final String key;
        final Payload value;
        final long due;
        Record(String key, Payload value, long due) {
            this.key=key; this.value=value; this.due=due;
        }
    }
    private final EnumMap<Source,Record> records = new EnumMap<>(Source.class);
    private final EnumMap<Source,Long> limited = new EnumMap<>(Source.class);

    static boolean eligible(Source s,String key) {
        return s==Source.GITHUB || s==Source.WEATHER || (s==Source.NEWS && !key.startsWith("content://"));
    }
    synchronized void forget(Source s) { records.remove(s); }

    synchronized Payload get(Source s,String key,long elapsed,long wall) throws Http.Limited {
        if (!eligible(s,key)) return null;
        Record r=records.get(s);
        if (r!=null && r.key.equals(key) && elapsed<r.due && wall<r.value.expires) return r.value;
        long remaining=limited.getOrDefault(s,0L)-elapsed;
        if (remaining>0) throw new Http.Limited((remaining+999)/1000);
        return null;
    }
    synchronized void limit(Source s,long elapsed,Http.Limited error) {
        limited.put(s,elapsed+1000L*error.retry);
    }
    synchronized void save(String key,Payload p,long elapsed) {
        if (!eligible(p.source,key)) return;
        records.put(p.source,new Record(key,p,elapsed+p.source.period));
    }
    synchronized long waitMs(Payload p,long elapsed) {
        Record r=records.get(p.source);
        if (r==null || r.value!=p) return p.source.period;
        return Math.max(1000, r.due-elapsed);
    }
}

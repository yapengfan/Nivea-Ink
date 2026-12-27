package ink.nivea.music;

import android.content.ContentResolver;
import android.database.Cursor;
import android.provider.DocumentsContract.Document;
import android.net.Uri;
import android.os.Handler;
import android.os.SystemClock;
import java.io.FileNotFoundException;
import java.io.IOException;
import java.util.EnumMap;
import java.util.concurrent.*;
import java.util.function.BiConsumer;

/** Collection is independent of BLE. Only the main looper changes deadlines,
 * selects range keys, or offers immutable payloads to the connection. */
final class Collectors implements AutoCloseable {
    static final PublicWindow publicData = new PublicWindow();
    private final ContentResolver resolver;
    private final Selection choices;
    private final ExecutorService workers = Executors.newFixedThreadPool(3);
    private final Handler main;
    private final BiConsumer<Source,Payload> offer;
    private final EnumMap<Source,Slot> slots = new EnumMap<>(Source.class);
    private boolean closed;

    static final class Slot {
        Agenda.Query query;
        Future<?> work;
        Runnable timer;
        String error = "";
    }

    Collectors(ContentResolver resolver, Selection choices, Handler main, BiConsumer<Source,Payload> offer) {
        this.resolver = resolver;
        this.choices = choices;
        this.main = main;
        this.offer = offer;
    }

    static Payload read(ContentResolver r, Source source, String value, Agenda.Query query) throws Exception {
        if (PublicWindow.eligible(source,value)) {
            Payload hit = publicData.get(source,value,SystemClock.elapsedRealtime(),System.currentTimeMillis());
            if (hit!=null) return hit;
            try {
                Payload fresh=switch(source) {
                    case WEATHER -> Weather.fetch(value);
                    case NEWS -> News.fetch(Integer.parseInt(value));
                    case GITHUB -> GitHub.fetch(value);
                    default -> throw new IllegalArgumentException("source");
                };
                if (!Thread.currentThread().isInterrupted())
                    publicData.save(value,fresh,SystemClock.elapsedRealtime());
                return fresh;
            } catch (Http.Limited limited) {
                publicData.limit(source,SystemClock.elapsedRealtime(),limited);
                throw limited;
            }
        }
        return switch (source) {
            case NEWS -> {
                Uri file=Uri.parse(value);
                long stamp;
                try(Cursor c=r.query(file,new String[]{Document.COLUMN_LAST_MODIFIED},null,null,null)) {
                    if (c==null || !c.moveToFirst() || c.isNull(0)) throw new IOException("mtime");
                    stamp=c.getLong(0);
                }
                yield News.saved(Http.read(r.openInputStream(file),1_048_576),stamp,System.currentTimeMillis());
            }
            case CALENDAR, RANGE -> PhoneCalendar.read(r, value, query);
            case QUOTA -> {
                Uri file = Uri.parse(value);
                if (!"content".equals(file.getScheme())) throw new FileNotFoundException();
                yield Quota.parse(Http.read(r.openInputStream(file),8192), System.currentTimeMillis());
            }
            default -> throw new IllegalArgumentException("Not a background source");
        };
    }

    static String issue(Source s, Exception ex) {
        if (ex instanceof SecurityException) return s==Source.QUOTA || s==Source.NEWS ?
                "请重新选择文件" : "请重新授权";
        if (ex instanceof Http.Limited) return "请求受限，稍后重试";
        if (s == Source.QUOTA) return ex instanceof IOException ? "请重新选择额度文件" : "额度快照无效";
        if (s == Source.CALENDAR || s == Source.RANGE) return "请检查日历权限、选择和事件数量";
        if (s == Source.NEWS) return "新闻暂不可用";
        if (s == Source.GITHUB) return "请检查公开用户名或网络";
        return ex instanceof IOException ? "网络或数据源暂不可用" : "未取得有效数据";
    }
    String error(Source s) {
        Slot slot = slots.get(s);
        return slot == null ? "" : slot.error;
    }

    void start() {
        for (Source s : Source.values())
            if (choices.has(s) && s != Source.MUSIC && s != Source.RANGE) start(s, null);
    }
    void range(Agenda.Query query) {
        Slot old = slots.get(Source.RANGE);
        if (old != null && query == old.query) return;
        cancel(old);
        slots.remove(Source.RANGE);
        if (query != null && !closed) start(Source.RANGE, query);
    }
    private void cancel(Slot slot) {
        if (slot == null) return;
        if (slot.work != null) slot.work.cancel(true);
        main.removeCallbacks(slot.timer);
    }
    private void start(Source s, Agenda.Query query) {
        Slot slot = new Slot();
        slot.query = query;
        slots.put(s, slot);
        String value = choices.get(s == Source.RANGE ? Source.CALENDAR : s);
        slot.timer = () -> {
            if (closed || slots.get(s) != slot) return;
            slot.work = workers.submit(() -> {
                try {
                    Payload p = read(resolver,s,value,query);
                    main.post(() -> done(s,slot,p,"",publicData.waitMs(p,SystemClock.elapsedRealtime())));
                } catch (Exception failure) {
                    String text = issue(s, failure);
                    long retry = failure instanceof Http.Limited limited
                            ? Math.max(s.period,limited.retry*1000L) : Math.min(s.period,5 * 60_000L);
                    Payload error = null;
                    if (s == Source.RANGE) {
                        try { error = Agenda.unavailable(query,value,System.currentTimeMillis()); }
                        catch (Exception ignored) { /* keep the previously validated packet */ }
                    }
                    Payload reported = error;
                    main.post(() -> done(s,slot,reported,text,retry));
                }
            });
        };
        slot.timer.run();
    }
    private void done(Source s, Slot slot, Payload p, String problem, long wait) {
        if (closed || slots.get(s) != slot) return;
        slot.error = problem;
        if (s == Source.CALENDAR && p != null)
            wait = Math.min(wait,Math.max(1000L,p.expires - System.currentTimeMillis()));
        main.postDelayed(slot.timer, wait);
        offer.accept(s,p);
    }
    @Override public void close() {
        closed = true;
        for (Slot slot : slots.values()) cancel(slot);
        slots.clear();
        workers.shutdownNow();
    }
}

package ink.nivea.music;

import android.content.Context;
import android.content.SharedPreferences;
import java.util.EnumMap;

/** Snapshot of explicit choices at the start of a session. No credentials or data in prefs. */
final class Selection {
    private final EnumMap<Source, String> values = new EnumMap<>(Source.class);
    static SharedPreferences prefs(Context context) {
        return context.getSharedPreferences("sources", Context.MODE_PRIVATE);
    }
    Selection(Context context) {
        SharedPreferences prefs = prefs(context);
        for (Source s : Source.values()) {
            String v = prefs.getString(s.name(), s == Source.MUSIC ? "on" : "");
            if (!v.isEmpty()) values.put(s, v);
        }
    }
    String get(Source s) { return values.get(s); }
    boolean has(Source s) { return values.containsKey(s); }
    boolean data() { return values.size() > (has(Source.MUSIC) ? 1 : 0); }
    boolean empty() { return values.isEmpty(); }
    int count() { return values.size(); }
}

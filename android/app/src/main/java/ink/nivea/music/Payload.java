package ink.nivea.music;

import org.json.JSONException;
import org.json.JSONObject;
import java.nio.charset.StandardCharsets;
import java.time.Instant;
import java.util.Arrays;
import java.util.Objects;

/** Only app-generated or strictly reconstructed fields may reach the BLE writer. */
final class Payload {
    final Source source;
    final String type, summary, detail, query;
    final byte[] bytes;
    final long expires;
    Payload(Source source, JSONObject doc, String summary, String detail, long expires) throws JSONException {
        this(source, doc, summary, detail, expires, "");
    }
    Payload(Source source, JSONObject doc, String summary, String detail, long expires, String query)
            throws JSONException {
        this.source = source;
        this.type = doc.getString("type");
        this.bytes = doc.toString().getBytes(StandardCharsets.UTF_8);
        this.summary = summary;
        this.detail = detail;
        this.expires = expires;
        this.query = query;
        int max = switch (source) {
            case GITHUB -> 16384;
            case NEWS -> 32768;
            case RANGE -> 4096;
            default -> 65536;
        };
        if (bytes.length == 0 || bytes.length > max) throw new IllegalArgumentException("size");
    }
    static double number(Object value, double low, double high) {
        if (!(value instanceof Number n) || !Double.isFinite(n.doubleValue())
                || n.doubleValue() < low || n.doubleValue() > high) throw new IllegalArgumentException("range");
        return n.doubleValue();
    }
    static long integer(Object value, long low, long high) {
        double n = number(value, low, high);
        if (n != (long)n) throw new IllegalArgumentException("integer");
        return (long)n;
    }
    static String required(Object v, int n) {
        if (!(v instanceof String s)) throw new IllegalArgumentException("string");
        String clean = MusicPacket.clean(s, n);
        if (clean.isEmpty()) throw new IllegalArgumentException("blank");
        return clean;
    }
    static Object optional(Object v, int n) {
        String s = v instanceof String ? MusicPacket.clean((String)v,n) : "";
        return s.isEmpty() ? JSONObject.NULL : s;
    }
    static String at(long ms) { return Instant.ofEpochMilli(ms).toString(); }
    static JSONObject envelope(String type, String source, long stamp) throws JSONException {
        return new JSONObject().put("type", type).put("schemaVersion",1)
                .put("source",source).put("updatedAt", at(stamp));
    }
    static JSONObject wrap(String type, JSONObject payload) throws JSONException {
        return new JSONObject().put("type",type).put("payload",payload);
    }
    boolean same(Payload p) { return p != null && type.equals(p.type) &&
            Objects.equals(query, p.query) && Arrays.equals(bytes, p.bytes); }
}

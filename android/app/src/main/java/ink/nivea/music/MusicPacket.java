package ink.nivea.music;

import org.json.JSONException;
import org.json.JSONObject;

import java.nio.charset.StandardCharsets;
import java.time.Instant;
import java.util.Objects;

/** A single V1 music snapshot and NI frame, matching ble_protocol.h and schema_v1.inc. */
final class MusicPacket extends WirePacket {
    static final long FRESHEN_MS = 35_000; // H716 Receiver::quality expires Music at 60 s.

    static String clean(String input, int limit) {
        StringBuilder out = new StringBuilder();
        int used = 0;
        boolean space = false;
        if (input == null) return "";
        for (int i = 0; i < input.length() && used < limit;) {
            int cp = input.codePointAt(i);
            i += Character.charCount(cp);
            if (Character.isISOControl(cp) || Character.isWhitespace(cp) || Character.isSpaceChar(cp)) {
                space = used > 0;
                continue;
            }
            if (cp >= 0xd800 && cp <= 0xdfff) continue;
            if (space) {
                if (++used >= limit) break;
                out.append(' ');
                space = false;
            }
            out.appendCodePoint(cp);
            ++used;
        }
        return out.toString();
    }

    static final class Track {
        final String state, title, artist, provider;

        Track(String state, String title, String artist, String app) {
            if (!state.equals("playing") && !state.equals("paused") && !state.equals("stopped"))
                throw new IllegalArgumentException("Playback state");
            this.state = state;
            this.title = clean(title, 256);
            String who = clean(artist, 256);
            this.artist = who.isEmpty() ? "—" : who;
            // Music has 208 px for the source. Keep common Chinese player names legible.
            String source = clean(app, 59);
            provider = source.isEmpty() ? "Android" : "手机 · " + source;
            if (!stopped() && this.title.isEmpty()) throw new IllegalArgumentException("Missing title");
        }

        static Track stop() { return new Track("stopped", "", "", ""); }
        boolean stopped() { return state.equals("stopped"); }
        boolean playing() { return state.equals("playing"); }

        @Override public boolean equals(Object other) {
            if (!(other instanceof Track t)) return false;
            return state.equals(t.state) && provider.equals(t.provider)
                    && title.equals(t.title) && artist.equals(t.artist);
        }

        @Override public int hashCode() { return Objects.hash(state, title, artist, provider); }

        byte[] json(long time) {
            try {
                JSONObject data = new JSONObject().put("playbackState", state);
                if (stopped()) data.put("track", JSONObject.NULL);
                else data.put("track", new JSONObject().put("title", title).put("artist", artist)
                        .put("durationMs", JSONObject.NULL).put("positionMs", JSONObject.NULL));
                return new JSONObject().put("type", "music.current").put("schemaVersion", 1)
                        .put("source", "phone").put("provider", provider)
                        .put("updatedAt", Instant.ofEpochMilli(time).toString())
                        .put("data", data).toString().getBytes(StandardCharsets.UTF_8);
            } catch (JSONException impossible) {
                throw new IllegalStateException(impossible);
            }
        }
    }

    MusicPacket(Track track, long time, int messageId, int mtu) {
        super("music.current", track.json(time), messageId, mtu);
    }
}

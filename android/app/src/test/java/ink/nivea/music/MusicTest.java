package ink.nivea.music;

import org.json.JSONObject;
import org.junit.Test;

import java.io.ByteArrayOutputStream;
import java.io.DataOutputStream;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.time.Instant;
import java.util.Locale;
import java.util.zip.CRC32;

import static org.junit.Assert.*;

public class MusicTest {
    private static final long T = Instant.parse("2026-12-26T07:21:05.013Z").toEpochMilli();
    private static final MusicPacket.Track LIVE = new MusicPacket.Track("playing",
            "海岸线  /  Blue Hour", "林雨", "网易云音乐");
    private static final MusicPacket.Track PAUSE = new MusicPacket.Track("paused",
            LIVE.title, LIVE.artist, "网易云音乐");
    private static final MusicPacket.Track NEXT = new MusicPacket.Track("playing",
            "日本語 · L’été", null, "Spotify");

    @Test public void schemaAndPrivacy() throws Exception {
        JSONObject doc = new JSONObject(new String(LIVE.json(T), StandardCharsets.UTF_8));
        assertEquals(6, doc.length());
        assertEquals("phone", doc.getString("source"));
        assertEquals("music.current", doc.getString("type"));
        assertEquals(1, doc.getInt("schemaVersion"));
        assertEquals("手机 · 网易云音乐", doc.getString("provider"));
        assertEquals(T, Instant.parse(doc.getString("updatedAt")).toEpochMilli());
        JSONObject data = doc.getJSONObject("data");
        assertEquals("playing", data.getString("playbackState"));
        JSONObject track = data.getJSONObject("track");
        assertEquals("海岸线 / Blue Hour", track.getString("title"));
        assertEquals("林雨", track.getString("artist"));
        assertEquals(4, track.length());
        assertTrue(track.has("durationMs") && track.isNull("durationMs"));
        assertTrue(track.has("positionMs") && track.isNull("positionMs"));
        assertEquals("—", NEXT.artist);
        JSONObject stop = new JSONObject(new String(MusicPacket.Track.stop().json(T), StandardCharsets.UTF_8));
        assertTrue(stop.getJSONObject("data").isNull("track"));
    }

    @Test public void unicodeBoundsAndControls() {
        assertEquals("歌 手", MusicPacket.clean(" \n歌\0 \t手 \ud800", 10));
        assertEquals("薇𠀀", MusicPacket.clean("薇𠀀测试", 2));
        assertEquals("a", MusicPacket.clean("a b", 2));
        String longName = "𠀀".repeat(300);
        MusicPacket.Track t = new MusicPacket.Track("playing", longName, longName, longName);
        assertEquals(256, t.title.codePointCount(0, t.title.length()));
        assertEquals(256, t.artist.codePointCount(0, t.artist.length()));
        assertEquals(64, t.provider.codePointCount(0, t.provider.length()));
        assertThrows(IllegalArgumentException.class, () -> new MusicPacket.Track("paused", "\n", null, null));
        assertThrows(IllegalArgumentException.class, () -> new MusicPacket.Track("buffering", "x", null, null));
    }

    @Test public void framingAcrossMtu() throws Exception {
        MusicPacket.Track big = new MusicPacket.Track("playing", "风".repeat(255), "A".repeat(211), "播放");
        for (int mtu : new int[]{128, 185, 247, 512, 515, 517}) {
            MusicPacket p = new MusicPacket(big, T, 0x1ffff, mtu);
            ByteArrayOutputStream wire = new ByteArrayOutputStream();
            for (int i = 0; i < p.chunks; ++i) {
                byte[] frame = p.frame(i);
                assertTrue(frame.length <= mtu - 3 && frame.length <= 512);
                ByteBuffer b = ByteBuffer.wrap(frame).order(ByteOrder.LITTLE_ENDIAN);
                assertEquals('N', b.get());
                assertEquals('I', b.get());
                assertEquals(65535, b.getShort() & 65535);
                assertEquals(i, b.getShort());
                assertEquals(p.chunks, b.getShort());
                assertEquals(p.bytes.length, b.getInt());
                assertEquals(p.crc, b.getInt() & 0xffffffffL);
                wire.write(frame, MusicPacket.HEADER, b.remaining());
            }
            assertArrayEquals(p.bytes, wire.toByteArray());
            CRC32 checksum = new CRC32();
            checksum.update(wire.toByteArray());
            assertEquals(checksum.getValue(), p.crc);
            assertThrows(IllegalArgumentException.class, () -> p.frame(p.chunks));
        }
        assertThrows(IllegalArgumentException.class, () -> new MusicPacket(big, T, 2, 23));
    }

    @Test public void ackIsSpecificToTransfer() throws Exception {
        MusicPacket p = new MusicPacket(LIVE, T, 0x1fffe, 128);
        JSONObject ack = new JSONObject().put("status","ok").put("msgId", p.id)
                .put("type", "music.current").put("crc32",String.format(Locale.ROOT,"%08x",p.crc))
                .put("chunks",p.chunks).put("len",p.bytes.length);
        assertTrue(ack.toString().length() <= 125);
        assertEquals(MusicPacket.Ack.OK, p.check(ack.toString().getBytes(StandardCharsets.UTF_8)));
        for (String key : new String[]{"status","type","crc32","msgId","chunks","len"}) {
            JSONObject wrong = new JSONObject(ack.toString()).put(key,"xxxx");
            assertEquals(MusicPacket.Ack.OTHER, p.check(wrong.toString().getBytes(StandardCharsets.UTF_8)));
        }
        assertEquals(MusicPacket.Ack.OTHER, p.check(new byte[]{'{'}));
        assertEquals(MusicPacket.Ack.OTHER, p.check(null));
        assertEquals(MusicPacket.Ack.REJECTED, p.check(
                ack.put("status","error").toString().getBytes(StandardCharsets.UTF_8)));
    }

    @Test public void coalesceInFlightAndRelease() {
        Outbox q = new Outbox();
        assertNull(q.take(0));
        assertTrue(q.change(LIVE));
        assertFalse(q.change(LIVE));
        assertSame(LIVE, q.take(100));
        assertTrue(q.change(PAUSE));
        assertTrue(q.change(NEXT));
        assertNull(q.take(150));
        q.delivered(200);
        assertSame(NEXT, q.take(201));
        q.delivered(202);
        assertNull(q.take(203));
        assertTrue(q.change(MusicPacket.Track.stop()));
        assertTrue(q.take(209).stopped());
        q.delivered(210);
        assertNull(q.take(90000));
    }

    @Test public void heartbeatAndRestoredSession() {
        Outbox q = new Outbox();
        q.change(LIVE);
        q.take(10);
        q.delivered(70);
        assertNull(q.take(35069));
        assertEquals(LIVE, q.take(35070));
        q.newLink();
        assertEquals(LIVE, q.take(35071));
        q.delivered(35072);
        q.change(PAUSE);
        assertEquals(PAUSE, q.take(35073));
        q.delivered(35074);
        assertNull(q.take(70074));
        assertEquals(T, q.timestamp(T));
        assertEquals(T + 1, q.timestamp(T));
        assertEquals(T - 2500, q.timestamp(T - 2500));
    }

    @Test public void exportHostPackets() throws Exception {
        Path out = Path.of(System.getProperty("ink.wire"));
        Files.createDirectories(out);
        MusicPacket.Track[] tracks = { LIVE, LIVE, PAUSE, NEXT, MusicPacket.Track.stop(),
            new MusicPacket.Track("playing", "长".repeat(300), "歌手", "播放器") };
        int[] offset = {0, 35000, 38100, 39100, 40000, 43000};
        for (int i = 0; i < tracks.length; ++i) {
            MusicPacket p = new MusicPacket(tracks[i], T + offset[i], 500 + i, i == 3 ? 517 : 128);
            try (DataOutputStream file = new DataOutputStream(Files.newOutputStream(out.resolve(i + ".bin")))) {
                for (int n = 0; n < p.chunks; ++n) {
                    byte[] frame = p.frame(n);
                    file.writeShort(frame.length); // fixture length only, not sent over BLE
                    file.write(frame);
                }
            }
        }
    }
}

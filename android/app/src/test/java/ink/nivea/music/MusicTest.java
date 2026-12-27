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

    @Test public void capturesAtTwentyPublishesAtFifteen() {
        Outbox q = new Outbox();
        assertTrue(q.change(LIVE));
        assertFalse(q.change(LIVE));
        assertSame(LIVE, q.take(0,T));
        for (int i=1;i<=19;i++) {
            q.change(new MusicPacket.Track("playing","Skip "+i,"artist","Android"));
            assertNull(q.take(i*1000,T+i*1000));
            if (i == 1) q.delivered();
        }
        q.change(NEXT);
        assertNull(q.take(20000,T+20000));
        q.change(PAUSE);
        assertSame(NEXT,q.take(30000,T+30000));
        assertEquals(T+20000,q.sentAt());
        q.delivered();
        assertNull(q.take(40000,T+40000));
        assertSame(PAUSE,q.take(45000,T+45000));
        q.delivered();
        assertTrue(q.change(MusicPacket.Track.stop()));
        assertTrue(q.take(60000,T+60000).stopped());
        q.delivered();
        assertTrue(q.silent());
        assertNull(q.take(90000,T+90000));
        assertNull(q.finish(T+90001));
    }

    @Test public void minuteHeartbeatHandbackAndRestoredSession() {
        Outbox q = new Outbox();
        assertNull(q.take(0,T));
        q.change(LIVE);
        q.newLink();
        assertSame(LIVE,q.take(0,T));
        q.delivered();
        for(int t:new int[]{15000,20000,30000,40000}) assertNull(q.take(t,T+t));
        assertSame(LIVE,q.take(45000,T+45000));
        assertEquals(T+40000,q.sentAt());
        q.delivered();
        assertSame(LIVE,q.take(60000,T+60000)); // sample in the next minute
        q.newLink(); // ACK lost, replay only the latest fresh sample
        q.change(NEXT);
        assertSame(NEXT,q.take(60001,T+60001));
        assertNull(q.finish(T+60002)); // single writer
        q.delivered();
        assertTrue(q.finish(T+60003).stopped());
        q.delivered();
        assertTrue(q.silent());
        assertEquals(T+60004,q.timestamp(T+60003));
        assertEquals(T,q.timestamp(T));
        assertThrows(IllegalStateException.class,q::delivered);
    }

    @Test public void oneSampleAfterLongDozeAndNoBurst() {
        Outbox q=new Outbox();
        q.change(LIVE);
        q.take(0,T);
        q.delivered();
        q.change(PAUSE);
        q.change(NEXT);
        assertSame(NEXT,q.take(640000,T+640000));
        q.delivered();
        assertNull(q.take(640001,T+640001));
        assertEquals(655000,q.due());
    }

    @Test public void exportCadence() throws Exception {
        StringBuilder csv=new StringBuilder("seconds,callback,sent,sampleMs\n");
        for (int scenario=0;scenario<3;++scenario) {
            Outbox q=new Outbox();
            String name="";
            for(int sec=0;sec<=180;sec++) {
                int k=scenario==0 ? 0 : scenario==1 ? sec/2 :
                        sec<3 ? 0 : sec<8 ? sec : sec<35 ? 10 : sec<47 ? 11 : sec<51 ? 12 : 13;
                name="t"+k;
                q.change(new MusicPacket.Track("playing",name,"artist","test"));
                MusicPacket.Track emitted=q.take(sec*1000,T+sec*1000);
                csv.append(sec).append(",").append(name).append(",")
                        .append(emitted==null?"":emitted.title).append(",")
                        .append(emitted==null?"":q.sentAt()).append("\n");
                if (emitted!=null) q.delivered();
            }
        }
        Path out=Path.of(System.getProperty("ink.wire"));
        Files.createDirectories(out);
        Files.write(out.resolve("cadence.csv"),csv.toString().getBytes(StandardCharsets.UTF_8));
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

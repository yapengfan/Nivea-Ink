package ink.nivea.music;

import org.json.JSONException;
import org.json.JSONObject;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.util.Locale;
import java.util.zip.CRC32;

/** One NI transfer regardless of source. ACK identity includes type, id, size, count and CRC. */
class WirePacket {
    static final int HEADER = 16, MIN_MTU = 128;
    final String type;
    final int id, chunks, capacity;
    final long crc;
    final byte[] bytes;

    WirePacket(String type, byte[] payload, int messageId, int mtu) {
        if (mtu < MIN_MTU || mtu > 517) throw new IllegalArgumentException("MTU");
        id = messageId & 0xffff;
        if (payload.length == 0 || payload.length > 65536) throw new IllegalArgumentException("Size");
        this.type = type;
        bytes = payload;
        capacity = Math.min(512, mtu - 3) - HEADER;
        chunks = (bytes.length + capacity - 1) / capacity;
        CRC32 checksum = new CRC32();
        checksum.update(bytes);
        crc = checksum.getValue();
    }

    byte[] frame(int index) {
        if (index < 0 || index >= chunks) throw new IllegalArgumentException("Chunk index");
        int start = index * capacity;
        int n = Math.min(capacity, bytes.length - start);
        return ByteBuffer.allocate(HEADER + n).order(ByteOrder.LITTLE_ENDIAN)
                .put((byte)'N').put((byte)'I').putShort((short)id)
                .putShort((short)index).putShort((short)chunks)
                .putInt(bytes.length).putInt((int)crc).put(bytes, start, n).array();
    }

    enum Ack { OTHER, OK, REJECTED }
    Ack check(byte[] ack) {
        if (ack == null || ack.length > 512) return Ack.OTHER;
        try {
            JSONObject obj = new JSONObject(new String(ack, StandardCharsets.UTF_8));
            if (obj.optInt("msgId", -1) != id) return Ack.OTHER;
            if ("error".equals(obj.optString("status"))) return Ack.REJECTED;
            if ("ok".equals(obj.optString("status"))
                    && type.equals(obj.optString("type"))
                    && obj.optInt("chunks") == chunks && obj.optInt("len") == bytes.length
                    && String.format(Locale.ROOT, "%08x", crc).equalsIgnoreCase(obj.optString("crc32")))
                return Ack.OK;
        } catch (JSONException ignored) {
            // A partial or unrelated notification never confirms delivery.
        }
        return Ack.OTHER;
    }
}

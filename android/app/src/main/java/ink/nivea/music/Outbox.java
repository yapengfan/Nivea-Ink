package ink.nivea.music;

/**
 * Coalesce changes while the transport is busy. A reconnect never inherits the
 * last connection's ACK. "stopped" must not claim the board on a new connection.
 */
final class Outbox {
    private MusicPacket.Track latest = MusicPacket.Track.stop(), inFlight, confirmed;
    private long lastAck, stamp = -1;

    MusicPacket.Track current() { return latest; }
    boolean change(MusicPacket.Track next) {
        if (next.equals(latest)) return false;
        latest = next;
        return true;
    }
    void newLink() { inFlight = confirmed = null; }

    MusicPacket.Track take(long elapsed) {
        if (inFlight != null || (latest.stopped() && confirmed == null)) return null;
        if (latest.equals(confirmed) && (!latest.playing() || elapsed - lastAck < MusicPacket.FRESHEN_MS))
            return null;
        inFlight = latest;
        return inFlight;
    }

    void delivered(long elapsed) {
        if (inFlight == null) throw new IllegalStateException("No transfer");
        confirmed = inFlight;
        inFlight = null;
        lastAck = elapsed;
    }

    long timestamp(long now) {
        // Keep two changes in the same millisecond distinct, but never carry
        // a bad wall clock forward after a substantial phone time correction.
        stamp = now <= stamp && stamp - now < 1000 ? stamp + 1 : now;
        return stamp;
    }
}

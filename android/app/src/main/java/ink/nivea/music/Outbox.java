package ink.nivea.music;

/** Match Windows collect_sources (20 s) + BlePublisher (15 s).
 * Callbacks feed a latest-value register, never the radio. Both clocks run on
 * elapsed time. A late tick takes ONE current sample, never a backlog.
 */
final class Outbox {
    static final long SAMPLE = 20_000, PUBLISH = 15_000;
    private MusicPacket.Track latest = MusicPacket.Track.stop(), sampled, inFlight, confirmed;
    private long nextSample, nextPublish, stamp = -1, sampledWall, confirmedWall, sentWall;
    private boolean first = true;

    MusicPacket.Track current() { return latest; }
    boolean change(MusicPacket.Track next) {
        if (next.equals(latest)) return false;
        latest = next;
        return true;
    }

    void newLink() {
        sampled = inFlight = confirmed = null;
        first = true;
    }

    long due() { return first ? 0 : Math.min(nextSample, nextPublish); }
    long timestamp(long now) {
        stamp = now <= stamp && stamp - now < 1000 ? stamp + 1 : now;
        return stamp;
    }

    void tick(long elapsed, long wall) {
        if (first || elapsed >= nextSample) {
            sampled = latest;
            sampledWall = timestamp(wall);
            nextSample = elapsed + SAMPLE;
        }
        if (first) nextPublish = elapsed;
        first = false;
    }

    MusicPacket.Track take(long elapsed, long wall) {
        tick(elapsed, wall);
        if (inFlight != null || elapsed < nextPublish) return null;
        nextPublish = elapsed + PUBLISH;
        if (sampled.stopped() && confirmed == null) return null;
        if (sampled.equals(confirmed)) {
            // A repeated poll of the same sample is never a new message.
            if (sampledWall == confirmedWall || sampled.stopped()) return null;
            if (sampledWall > confirmedWall && wall >= sampledWall &&
                    wall - confirmedWall < MusicPacket.FRESHEN_MS &&
                    sampledWall / 60_000 == confirmedWall / 60_000) return null;
        }
        sentWall = sampledWall;
        return inFlight = sampled;
    }

    // User explicitly hands back the board. Terminate the previous playing
    // state once. No waiting for a publish round, no new connection.
    MusicPacket.Track finish(long wall) {
        if (inFlight != null || confirmed == null || confirmed.stopped()) return null;
        sentWall = timestamp(wall);
        return inFlight = MusicPacket.Track.stop();
    }

    long sentAt() { return sentWall; }
    boolean silent() { return inFlight == null && (confirmed == null || confirmed.stopped()); }
    void delivered() {
        if (inFlight == null) throw new IllegalStateException("No transfer");
        confirmed = inFlight;
        confirmedWall = sentWall;
        inFlight = null;
    }
}

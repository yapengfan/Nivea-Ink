package ink.nivea.music;

import android.content.ComponentName;
import android.content.Context;
import android.content.pm.PackageManager;
import android.media.MediaMetadata;
import android.media.session.MediaController;
import android.media.session.MediaSessionManager;
import android.media.session.PlaybackState;
import android.os.Handler;

import java.util.ArrayList;
import java.util.List;
import java.util.function.Consumer;

final class Playback {
    private final Context context;
    private final Handler main;
    private final Consumer<MusicPacket.Track> listener;
    private final Runnable denied;
    private final MediaSessionManager sessions;
    private final ComponentName access;
    private final List<MediaController> controllers = new ArrayList<>();
    private final MediaSessionManager.OnActiveSessionsChangedListener active = this::update;
    private final Runnable read = this::readNow;
    private final MediaController.Callback changes = new MediaController.Callback() {
        @Override public void onPlaybackStateChanged(PlaybackState state) { schedule(); }
        @Override public void onMetadataChanged(MediaMetadata metadata) { schedule(); }
        @Override public void onSessionDestroyed() { schedule(); }
    };
    private boolean running;

    Playback(Context ctx, Handler handler, Consumer<MusicPacket.Track> consumer, Runnable revoked) {
        context = ctx;
        main = handler;
        listener = consumer;
        denied = revoked;
        sessions = ctx.getSystemService(MediaSessionManager.class);
        access = new ComponentName(ctx, MediaAccess.class);
    }

    void start() {
        try {
            running = true;
            sessions.addOnActiveSessionsChangedListener(active, access, main);
            update(sessions.getActiveSessions(access));
        } catch (SecurityException e) { denied.run(); }
    }

    private void update(List<MediaController> offered) {
        if (!running) return;
        for (MediaController c : controllers) c.unregisterCallback(changes);
        controllers.clear();
        if (offered != null) {
            controllers.addAll(offered);
            for (MediaController c : controllers) c.registerCallback(changes, main);
        }
        schedule();
    }

    private void schedule() {
        if (running && !main.hasCallbacks(read)) main.postDelayed(read, 220);
    }

    private String source(String pkg) {
        PackageManager pm = context.getPackageManager();
        try {
            return pm.getApplicationLabel(pm.getApplicationInfo(pkg, 0)).toString();
        } catch (PackageManager.NameNotFoundException ignored) {
            // Package visibility can hide a session owner's label. Never query all installed apps.
            return switch (pkg) {
                case "com.spotify.music" -> "Spotify";
                case "com.netease.cloudmusic" -> "网易云音乐";
                case "com.tencent.qqmusic" -> "QQ 音乐";
                case "com.apple.android.music" -> "Apple Music";
                case "com.google.android.apps.youtube.music" -> "YouTube Music";
                default -> "";
            };
        }
    }

    private void readNow() {
        if (!running) return;
        try {
            if (!MusicService.canListen(context)) { denied.run(); return; }
            MusicPacket.Track best = MusicPacket.Track.stop();
            for (MediaController c : controllers) {
                PlaybackState state = c.getPlaybackState();
                if (state == null || (state.getState() != PlaybackState.STATE_PLAYING
                        && state.getState() != PlaybackState.STATE_PAUSED)) continue;
                MediaMetadata meta = c.getMetadata();
                if (meta == null) continue;
                String title = meta.getString(MediaMetadata.METADATA_KEY_TITLE);
                if (MusicPacket.clean(title, 256).isEmpty())
                    title = meta.getString(MediaMetadata.METADATA_KEY_DISPLAY_TITLE);
                if (MusicPacket.clean(title, 256).isEmpty()) continue;
                String artist = meta.getString(MediaMetadata.METADATA_KEY_ARTIST);
                if (MusicPacket.clean(artist, 256).isEmpty())
                    artist = meta.getString(MediaMetadata.METADATA_KEY_ALBUM_ARTIST);
                boolean playing = state.getState() == PlaybackState.STATE_PLAYING;
                if (playing || best.stopped())
                    best = new MusicPacket.Track(playing ? "playing" : "paused", title, artist,
                            source(c.getPackageName()));
                if (playing) break; // session priority order within a state
            }
            listener.accept(best);
        } catch (SecurityException e) { denied.run(); }
    }

    void close() {
        if (!running) return;
        running = false;
        main.removeCallbacks(read);
        try { sessions.removeOnActiveSessionsChangedListener(active); }
        catch (SecurityException revoked) { /* already detached by the OS */ }
        for (MediaController c : controllers) c.unregisterCallback(changes);
        controllers.clear();
    }
}

package ink.nivea.music;

import android.Manifest;
import android.annotation.SuppressLint;
import android.app.*;
import android.bluetooth.*;
import android.content.*;
import android.content.pm.PackageManager;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.SystemClock;
import java.time.LocalTime;
import java.time.format.DateTimeFormatter;

@SuppressLint("MissingPermission")
public final class MusicService extends Service implements H716Link.Observer {
    static final String STOP = "ink.nivea.music.STOP";
    static final String STORE = "target";
    static final String ADDRESS = "address";
    static final String CONFIRMED = "H716 已回执";
    private static final String CHANNEL = "transfer";
    // Foreground UI and service live on the same main looper. Never persist
    // media titles or send them in notifications / cross-process broadcasts.
    static boolean enabled;
    static String info = "";
    static String lastAck = "";
    static MusicPacket.Track visible;
    static Runnable onChange;
    private static void updateUi() { if (onChange != null) onChange.run(); }

    private final Handler main = new Handler(Looper.getMainLooper());
    private final H716Link link = new H716Link(main, this);
    private final Outbox queue = new Outbox();
    private final Runnable retry = this::pump;
    private final Runnable heartbeat = this::pump;
    private final Runnable idle = this::release;
    private BluetoothAdapter adapter;
    private BluetoothDevice board;
    private Playback media;
    private boolean stopping, registered;
    private int failures;

    static boolean canConnect(Context ctx) {
        return ctx.checkSelfPermission(Manifest.permission.BLUETOOTH_CONNECT) == PackageManager.PERMISSION_GRANTED;
    }
    static boolean canListen(Context ctx) {
        return ctx.getSystemService(NotificationManager.class)
                .isNotificationListenerAccessGranted(new ComponentName(ctx, MediaAccess.class));
    }

    private final BroadcastReceiver radio = new BroadcastReceiver() {
        @Override public void onReceive(Context ctx, Intent intent) {
            if (!enabled || !BluetoothAdapter.ACTION_STATE_CHANGED.equals(intent.getAction())) return;
            int state = intent.getIntExtra(BluetoothAdapter.EXTRA_STATE, -1);
            if (state == BluetoothAdapter.STATE_ON) {
                main.removeCallbacks(retry);
                failures = 0;
                pump();
            } else if (state == BluetoothAdapter.STATE_OFF || state == BluetoothAdapter.STATE_TURNING_OFF) {
                link.close();
                queue.newLink();
                main.removeCallbacks(retry);
                main.removeCallbacks(heartbeat);
                status("蓝牙已关闭，等待恢复");
            }
        }
    };

    @Override public IBinder onBind(Intent intent) { return null; }

    private Notification notice() {
        NotificationManager nm = getSystemService(NotificationManager.class);
        nm.createNotificationChannel(new NotificationChannel(CHANNEL, "音乐直连", NotificationManager.IMPORTANCE_LOW));
        int flags = PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT;
        PendingIntent open = PendingIntent.getActivity(this, 1, new Intent(this, MainActivity.class), flags);
        PendingIntent end = PendingIntent.getService(this, 2, new Intent(this, MusicService.class).setAction(STOP), flags);
        return new Notification.Builder(this, CHANNEL).setSmallIcon(R.drawable.vinyl)
                .setContentTitle("Nivea Ink · 音乐直连")
                .setContentText("播放时同步到 H716，停止同步可交还电脑")
                .setContentIntent(open).addAction(new Notification.Action.Builder(null, "停止同步", end).build())
                .setOngoing(true).setOnlyAlertOnce(true).build();
    }

    @Override public int onStartCommand(Intent intent, int flags, int startId) {
        if (intent == null || STOP.equals(intent.getAction())) {
            if (enabled && !stopping) {
                stopping = true;
                if (media != null) media.close();
                queue.change(MusicPacket.Track.stop());
                main.removeCallbacksAndMessages(null);
                if (link.ready()) pump();
                main.postDelayed(this::finishStop, link.active() ? 2500 : 0);
            } else if (!enabled) stopSelf();
            return START_NOT_STICKY;
        }
        if (enabled || stopping) return START_NOT_STICKY;
        try {
            startForeground(7, notice());
            adapter = getSystemService(BluetoothManager.class).getAdapter();
            String address = getSharedPreferences(STORE, MODE_PRIVATE).getString(ADDRESS, "");
            if (!canConnect(this) || !canListen(this) || adapter == null || !BluetoothAdapter.checkBluetoothAddress(address)) {
                abort("请检查权限并选择 H716");
                return START_NOT_STICKY;
            }
            board = adapter.getRemoteDevice(address);
            registerReceiver(radio, new IntentFilter(BluetoothAdapter.ACTION_STATE_CHANGED));
            registered = true;
            enabled = true;
            info = "等待音乐播放";
            lastAck = "";
            updateUi();
            media = new Playback(this, main, this::changed, () -> abort("媒体授权已关闭"));
            media.start();
        } catch (SecurityException | IllegalStateException ex) {
            abort("无法启动直连，请检查蓝牙和授权");
        }
        return START_NOT_STICKY;
    }

    private void changed(MusicPacket.Track track) {
        if (stopping || !enabled || !queue.change(track)) return;
        visible = track.stopped() ? null : track;
        if (link.ready()) info = "正在同步播放状态";
        updateUi();
        main.removeCallbacks(heartbeat);
        main.removeCallbacks(idle);
        if (!track.playing()) {
            main.removeCallbacks(retry);
            if (!link.active()) { status("等待音乐播放"); return; }
            main.postDelayed(idle, track.stopped() ? 5000 : 45_000);
        }
        pump();
    }

    private void pump() {
        if (!enabled) return;
        if (!canListen(this) || !canConnect(this)) { abort("授权已关闭，已停止同步"); return; }
        if (!link.active()) {
            if (!stopping && queue.current().playing() && !main.hasCallbacks(retry)) {
                if (adapter.isEnabled()) link.connect(this, board);
                else status("蓝牙已关闭，等待恢复");
            }
            return;
        }
        if (link.ready()) {
            MusicPacket.Track next = queue.take(SystemClock.elapsedRealtime());
            if (next != null) link.send(next, queue.timestamp(System.currentTimeMillis()));
            else if (stopping) finishStop();
        }
    }

    @Override public void status(String text) {
        info = text;
        updateUi();
    }
    @Override public void ready() {
        if (!queue.current().playing()) { release(); return; }
        queue.newLink();
        status("加密通道就绪，等待回执");
        pump();
    }
    @Override public void delivered() {
        queue.delivered(SystemClock.elapsedRealtime());
        lastAck = LocalTime.now().format(DateTimeFormatter.ofPattern("HH:mm:ss"));
        failures = 0;
        main.removeCallbacks(heartbeat);
        if (!stopping) {
            status(CONFIRMED);
            if (queue.current().playing()) main.postDelayed(heartbeat, MusicPacket.FRESHEN_MS);
        }
        pump();
    }
    @Override public void failed(String why, boolean retryable) {
        main.removeCallbacks(heartbeat);
        queue.newLink();
        if (stopping) { finishStop(); return; }
        if (!retryable) { abort(why); return; }
        if (!queue.current().playing()) { release(); return; }
        int seconds = Math.min(60, 4 << Math.min(failures++, 4));
        status(why + "，" + seconds + " 秒后重连");
        main.removeCallbacks(retry);
        main.postDelayed(retry, seconds * 1000L);
    }
    private void release() {
        link.close();
        queue.newLink();
        if (stopping) finishStop();
        else status("已释放连接，等待音乐播放");
    }
    private void finishStop() { abort("已停止同步"); }
    private void abort(String reason) {
        stopping = true;
        enabled = false;
        visible = null;
        lastAck = "";
        link.close();
        status(reason);
        stopSelf();
    }

    @Override public void onDestroy() {
        enabled = false;
        visible = null;
        lastAck = "";
        if (media != null) media.close();
        if (registered) unregisterReceiver(radio);
        main.removeCallbacksAndMessages(null);
        link.close();
        stopForeground(STOP_FOREGROUND_REMOVE);
        if (!stopping) info = "同步服务已停止";
        updateUi();
        super.onDestroy();
    }
}

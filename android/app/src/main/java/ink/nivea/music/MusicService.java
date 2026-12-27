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
    private static MusicService active;
    private final java.util.EnumMap<Source,String> acknowledgements = new java.util.EnumMap<>(Source.class);
    private Selection choices;
    private Dispatch dispatch;
    private Collectors collectors;
    private Source sending;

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
                resetLink();
                main.removeCallbacks(retry);
                main.removeCallbacks(heartbeat);
                status("蓝牙已关闭，等待恢复");
            }
        }
    };

    @Override public IBinder onBind(Intent intent) { return null; }

    private Notification notice() {
        NotificationManager nm = getSystemService(NotificationManager.class);
        nm.createNotificationChannel(new NotificationChannel(CHANNEL, "数据直连", NotificationManager.IMPORTANCE_LOW));
        int flags = PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT;
        PendingIntent open = PendingIntent.getActivity(this, 1, new Intent(this, MainActivity.class), flags);
        PendingIntent end = PendingIntent.getService(this, 2, new Intent(this, MusicService.class).setAction(STOP), flags);
        return new Notification.Builder(this, CHANNEL).setSmallIcon(R.drawable.vinyl)
                .setContentTitle("Nivea Ink · 数据直连")
                .setContentText("已选来源同步至 H716，停止后可交还电脑")
                .setContentIntent(open).addAction(new Notification.Action.Builder(null, "停止同步", end).build())
                .setOngoing(true).setOnlyAlertOnce(true).build();
    }

    @Override public int onStartCommand(Intent intent, int flags, int startId) {
        if (intent == null || STOP.equals(intent.getAction())) {
            if (enabled && !stopping) {
                stopping = true;
                if (media != null) media.close();
                collectors.close();
                main.removeCallbacks(retry);
                main.removeCallbacks(idle);
                main.removeCallbacks(heartbeat);
                main.postDelayed(this::finishStop, link.active() ? 2500 : 0);
                if (link.ready()) pump();
            } else if (!enabled) stopSelf();
            return START_NOT_STICKY;
        }
        if (enabled || stopping) return START_NOT_STICKY;
        try {
            startForeground(7, notice());
            choices = new Selection(this);
            adapter = getSystemService(BluetoothManager.class).getAdapter();
            String address = getSharedPreferences(STORE, MODE_PRIVATE).getString(ADDRESS, "");
            if (choices.empty() || !canConnect(this) || (choices.has(Source.MUSIC) && !canListen(this)) || adapter == null || !BluetoothAdapter.checkBluetoothAddress(address)) {
                abort("请检查权限并选择 H716");
                return START_NOT_STICKY;
            }
            board = adapter.getRemoteDevice(address);
            registerReceiver(radio, new IntentFilter(BluetoothAdapter.ACTION_STATE_CHANGED));
            registered = true;
            dispatch = new Dispatch(choices.has(Source.GITHUB),choices.has(Source.CALENDAR));
            collectors = new Collectors(getContentResolver(),choices,main,this::data);
            active = this;
            enabled = true;
            status(choices.data() ? "正在读取已选来源" : "等待音乐播放");
            collectors.start();
            if (choices.has(Source.MUSIC)) {
                media = new Playback(this, main, this::changed, () -> abort("媒体授权已关闭"));
                media.start();
            }
            pump();
        } catch (SecurityException | IllegalStateException ex) {
            abort("无法启动直连，请检查蓝牙和授权");
        }
        return START_NOT_STICKY;
    }

    private void changed(MusicPacket.Track track) {
        if (stopping || !enabled || !queue.change(track)) return;
        visible = track.stopped() ? null : track;
        updateUi();
        main.removeCallbacks(idle);
        if (!choices.data() && !track.playing()) {
            main.removeCallbacks(retry);
            if (!link.active()) { status("等待音乐播放"); return; }
            // Leave time for one regular sample/publication before yielding.
            main.postDelayed(idle, 45_000);
        }
        // Media callbacks cannot flush the queue on an established session.
        if (track.playing() && (!link.active() || (link.ready() && queue.silent()))) pump();
    }

    private void data(Source source, Payload p) {
        if (stopping || !enabled) return;
        if (p != null) dispatch.update(p);
        updateUi();
        if (link.ready()) pump();
    }

    private boolean wanted() { return choices.data() || queue.current().playing(); }

    private void pump() {
        main.removeCallbacks(heartbeat);
        if (!enabled) return;
        if (!canConnect(this) || (choices.has(Source.MUSIC) && !canListen(this))) {
            abort("授权已关闭，已停止同步");
            return;
        }
        if (!link.active()) {
            if (!stopping && wanted() && !main.hasCallbacks(retry)) {
                if (adapter.isEnabled()) link.connect(this, board);
                else status("蓝牙已关闭，等待恢复");
            }
            return;
        }
        if (!link.ready()) return;  // Completion or timeout owns the next operation.
        long elapsed = SystemClock.elapsedRealtime(), now = System.currentTimeMillis();
        if (!stopping && dispatch.needsRequest(elapsed)) { link.readRequest(); return; }
        boolean music = choices.has(Source.MUSIC) && (!queue.current().stopped() || !queue.silent());
        MusicPacket.Track next = null;
        if (music) next = stopping ? queue.finish(now) : queue.take(elapsed,now);
        if (next != null) {
            sending = Source.MUSIC;
            link.send("music.current",next.json(queue.sentAt()));
            return;
        }
        if (stopping) { finishStop(); return; }
        if (!choices.data() && queue.current().stopped() && queue.silent()) {
            release();
            return;
        }
        if (choices.data()) {
            Payload p = dispatch.take(elapsed,now);
            if (p != null) {
                sending = p.source;
                link.send(p.type,p.bytes);
                return;
            }
        }
        long deadline = music ? queue.due() : Long.MAX_VALUE;
        if (choices.data()) deadline = Math.min(deadline,dispatch.due(now));
        // Handler is intentionally non-wakeup: no alarms or permanent CPU lock.
        if (deadline != Long.MAX_VALUE)
            main.postDelayed(heartbeat,Math.max(1,deadline - elapsed));
    }

    @Override public void status(String text) {
        info = text;
        updateUi();
    }
    private void resetLink() {
        queue.newLink();
        dispatch.reset();
        collectors.range(null);
        lastAck = "";
        acknowledgements.clear();
        sending = null;
        main.removeCallbacks(heartbeat);
    }
    @Override public void ready() {
        if (!wanted()) { release(); return; }
        resetLink();
        status("加密通道已连接");
        pump();
    }
    @Override public void request(byte[] raw) {
        if (!enabled) return;
        if (stopping) { pump(); return; }
        dispatch.capabilities(raw,SystemClock.elapsedRealtime());
        collectors.range(dispatch.query());
        updateUi();
        pump();
    }
    @Override public void delivered() {
        if (!enabled || sending == null) return;
        if (sending == Source.MUSIC) queue.delivered();
        else dispatch.delivered();
        lastAck = LocalTime.now().format(DateTimeFormatter.ofPattern("HH:mm:ss",java.util.Locale.ROOT));
        acknowledgements.put(sending,lastAck);
        sending = null;
        failures = 0;
        if (!stopping) status(CONFIRMED);
        pump();
    }
    @Override public void failed(String why, boolean retryable) {
        if (!enabled) return;
        if (stopping) { finishStop(); return; }
        if (sending != null && sending != Source.MUSIC) dispatch.reject(SystemClock.elapsedRealtime());
        resetLink();
        if (!retryable) { abort(why); return; }
        if (!wanted()) { release(); return; }
        int seconds = Math.min(60, 4 << Math.min(failures++, 4));
        status(why + "，" + seconds + " 秒后重连");
        main.removeCallbacks(retry);
        main.postDelayed(retry, seconds * 1000L);
    }
    private void release() {
        main.removeCallbacks(idle);
        link.close();
        resetLink();
        if (stopping) finishStop();
        else status("已释放连接，等待音乐播放");
    }
    static Payload preview(Source s) {
        return active == null ? null : active.dispatch.latest.get(s);
    }
    static String line(Source s) {
        if (active == null) return "";
        if (s == Source.MUSIC)
            return visible == null ? "等待播放" : (visible.playing() ? "" : "已暂停 · ") + visible.title;
        String blocked = active.dispatch.restriction(s);
        if (!blocked.isEmpty()) return blocked;
        Payload p = preview(s);
        String error = active.collectors.error(s);
        if (!error.isEmpty()) return error;
        if (p == null) return "正在读取";
        if (p.expires <= System.currentTimeMillis()) return "已过期 · 不发送";
        return p.summary + (active.dispatch.acknowledged(s) ? "" : " · 待发送");
    }
    static String receipt(Source s) {
        return active == null ? "" : active.acknowledgements.getOrDefault(s, "");
    }
    private void finishStop() { abort("已停止同步"); }
    private void abort(String reason) {
        stopping = true;
        enabled = false;
        visible = null;
        lastAck = "";
        active = null;
        link.close();
        status(reason);
        stopSelf();
    }

    @Override public void onDestroy() {
        enabled = false;
        visible = null;
        lastAck = "";
        if (media != null) media.close();
        if (collectors != null) collectors.close();
        active = null;
        if (registered) unregisterReceiver(radio);
        main.removeCallbacksAndMessages(null);
        link.close();
        stopForeground(STOP_FOREGROUND_REMOVE);
        if (!stopping) info = "同步服务已停止";
        updateUi();
        super.onDestroy();
    }
}

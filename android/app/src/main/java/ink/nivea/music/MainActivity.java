package ink.nivea.music;

import android.Manifest;
import android.annotation.SuppressLint;
import android.app.Activity;
import android.app.AlertDialog;
import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothManager;
import android.content.*;
import android.content.pm.PackageManager;
import android.graphics.*;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.RippleDrawable;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.provider.Settings;
import android.text.TextUtils;
import android.view.*;
import android.widget.*;

@SuppressLint({"SetTextI18n", "MissingPermission"})
public final class MainActivity extends Activity {
    private static final int INK = 0xff161616, SECONDARY = 0xff595959, RULE = 0xffd2d2d2;
    private static final int NEARBY = 10, NOTICES = 11;
    private BluetoothAdapter adapter;
    private DevicePicker picker;
    private TextView state, track, artist, result, note;
    private Button nearby, access, target, action;
    private String message = "";
    private boolean starting;
    private final Runnable refresh = () -> { starting = false; message = ""; render(); };

    private int dp(int value) { return Math.round(value * getResources().getDisplayMetrics().density); }
    private LinearLayout strip(LinearLayout parent, int top, int bottom) {
        LinearLayout row = new LinearLayout(this);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setPadding(0, dp(top), 0, dp(bottom));
        parent.addView(row, -1, -2);
        return row;
    }
    private void rule(LinearLayout box, int color) {
        View line = new View(this);
        line.setBackgroundColor(color);
        box.addView(line, -1, Math.max(1, dp(1)));
    }
    private TextView label(LinearLayout parent, String text, int size, int color, boolean bold) {
        TextView v = new TextView(this);
        v.setText(text);
        v.setTextColor(color);
        v.setTextSize(size);
        v.setTypeface(Typeface.DEFAULT, bold ? Typeface.BOLD : Typeface.NORMAL);
        v.setIncludeFontPadding(false);
        v.setLineSpacing(dp(2), 1);
        parent.addView(v, parent.getOrientation() == LinearLayout.HORIZONTAL
                ? new LinearLayout.LayoutParams(0, -2, 1)
                : new LinearLayout.LayoutParams(-1, -2));
        return v;
    }
    private Button button(LinearLayout box, boolean primary, Runnable run) {
        Button b = new Button(this);
        b.setStateListAnimator(null);
        b.setElevation(0);
        b.setAllCaps(false);
        b.setTextSize(primary ? 17 : 15);
        b.setTextColor(primary ? Color.WHITE : INK);
        b.setTypeface(Typeface.DEFAULT_BOLD);
        b.setMinHeight(dp(primary ? 56 : 48));
        b.setGravity(primary ? Gravity.CENTER : Gravity.END | Gravity.CENTER_VERTICAL);
        b.setBackground(new RippleDrawable(android.content.res.ColorStateList.valueOf(
                primary ? 0x33ffffff : 0x16000000), new ColorDrawable(primary ? INK : Color.WHITE), null));
        b.setPadding(dp(6), dp(9), dp(primary ? 6 : 0), dp(9));
        b.setOnClickListener(v -> run.run());
        box.addView(b, primary ? new LinearLayout.LayoutParams(-1, -2)
                : new LinearLayout.LayoutParams(0, -2, 1.25f));
        return b;
    }
    private Button row(LinearLayout parent, String title, Runnable run) {
        LinearLayout line = strip(parent, 3, 3);
        label(line, title, 16, INK, false);
        Button b = button(line, false, run);
        rule(parent, RULE);
        return b;
    }

    @Override public void onCreate(Bundle saved) {
        super.onCreate(saved);
        adapter = getSystemService(BluetoothManager.class).getAdapter();
        picker = new DevicePicker(this, adapter, msg -> { message = msg; render(); });
        getWindow().setDecorFitsSystemWindows(false);
        ScrollView scroll = new ScrollView(this);
        scroll.setBackgroundColor(Color.WHITE);
        scroll.setOnApplyWindowInsetsListener((v, insets) -> {
            Insets i = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
            v.setPadding(i.left, i.top, i.right, i.bottom);
            return insets;
        });
        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setPadding(dp(24), dp(22), dp(24), dp(28));
        scroll.addView(box, new FrameLayout.LayoutParams(-1, -2, Gravity.CENTER_HORIZONTAL));
        scroll.addOnLayoutChangeListener((v, l, t, r, b, oldL, oldT, oldR, oldB) -> {
            int available = v.getWidth() - v.getPaddingLeft() - v.getPaddingRight();
            int width = Math.min(dp(600), available);
            if (width > 0 && box.getLayoutParams().width != width) {
                ViewGroup.LayoutParams params = box.getLayoutParams();
                params.width = width;
                box.setLayoutParams(params);
            }
        });
        LinearLayout top = strip(box, 0, 13);
        label(top, "NIVEA INK", 16, INK, true).setLetterSpacing(.19f);
        TextView platform = label(top, "ANDROID", 13, SECONDARY, true);
        platform.setLetterSpacing(.14f);
        platform.setGravity(Gravity.END);
        rule(box, INK);
        label(box, "音乐直连", 32, INK, true).setPadding(0, dp(23), 0, 0);
        label(box, "手机播放，墨水屏显示。", 16, SECONDARY, false)
                .setPadding(0, dp(6), 0, 0);

        LinearLayout media = strip(box, 26, 26);
        int size = dp(getResources().getConfiguration().screenWidthDp < 360 ? 84 : 108);
        media.addView(new Disc(this), size, size);
        LinearLayout details = new LinearLayout(this);
        details.setOrientation(LinearLayout.VERTICAL);
        details.setPadding(dp(20), 0, 0, 0);
        media.addView(details, new LinearLayout.LayoutParams(0, -2, 1));
        state = label(details, "", 13, SECONDARY, true);
        state.setLetterSpacing(.12f);
        track = label(details, "", 23, INK, true);
        track.setPadding(0, dp(5), 0, dp(4));
        track.setMaxLines(2);
        track.setEllipsize(TextUtils.TruncateAt.END);
        artist = label(details, "", 15, SECONDARY, false);
        artist.setMaxLines(2);
        artist.setEllipsize(TextUtils.TruncateAt.END);

        rule(box, INK);
        nearby = row(box, "附近的设备", this::requestRadio);
        access = row(box, "通知使用权", this::requestListener);
        target = row(box, "墨水屏", this::choose);
        result = label(box, "", 15, INK, false);
        result.setPadding(0, dp(18), 0, dp(18));
        result.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
        action = button(box, true, this::primary);
        note = label(box, "", 14, SECONDARY, false);
        note.setPadding(0, dp(16), 0, dp(8));
        label(box, "同步曲名、歌手、播放器和播放状态。只读取媒体会话，不读取通知正文，不传输音频。", 14, SECONDARY, false);
        setContentView(scroll);
    }

    @Override protected void onResume() {
        super.onResume();
        MusicService.onChange = refresh;
        if (MusicService.enabled || !MusicService.info.isEmpty()) starting = false;
        picker.check();
        render();
    }
    @Override protected void onPause() {
        if (MusicService.onChange == refresh) MusicService.onChange = null;
        super.onPause();
    }
    @Override protected void onStop() {
        picker.hide();
        super.onStop();
    }
    @Override protected void onDestroy() {
        picker.close();
        super.onDestroy();
    }

    private boolean granted(String permission) {
        return checkSelfPermission(permission) == PackageManager.PERMISSION_GRANTED;
    }
    private boolean radioAllowed() {
        return MusicService.canConnect(this) && granted(Manifest.permission.BLUETOOTH_SCAN);
    }
    private String address() {
        return getSharedPreferences(MusicService.STORE, MODE_PRIVATE).getString(MusicService.ADDRESS, "");
    }
    private boolean paired() {
        String mac = address();
        return BluetoothAdapter.checkBluetoothAddress(mac) && radioAllowed() && adapter != null
                && adapter.getRemoteDevice(mac).getBondState() == android.bluetooth.BluetoothDevice.BOND_BONDED;
    }
    private void render() {
        boolean running = MusicService.enabled;
        boolean busy = picker.busy() || starting;
        boolean allowed = radioAllowed(), accessOk = MusicService.canListen(this);
        boolean on = allowed && adapter != null && adapter.isEnabled();
        boolean selected = on && paired();
        MusicPacket.Track t = MusicService.visible;
        if (running && t != null) {
            state.setText(t.playing() ? "PLAYING" : "PAUSED");
            track.setText(t.title);
            artist.setText(t.artist + "  /  " + t.provider);
        } else {
            state.setText(running ? "STANDBY" : "MUSIC");
            track.setText(running ? "等待播放" : "尚未同步");
            artist.setText(running ? "打开音乐播放器" : "Android → H716");
        }
        nearby.setText(!allowed ? "去授权" : on ? "已允许" : "开启蓝牙");
        nearby.setContentDescription("附近的设备，" + nearby.getText());
        access.setText(accessOk ? "已允许" : "去授权");
        access.setContentDescription("通知使用权，" + access.getText());
        target.setText(selected ? DevicePicker.label(address()) + (running ? "" : "  更换") : "选择设备");
        target.setContentDescription("墨水屏，" + target.getText());
        nearby.setEnabled(!busy && !running && !on);
        access.setEnabled(!busy && !running);
        target.setEnabled(!busy && !running && adapter != null);

        String next;
        String help;
        if (adapter == null) { next = "设备不支持蓝牙"; help = "需要支持低功耗蓝牙的 Android 手机。"; }
        else if (!allowed) { next = "允许附近的设备"; help = "用蓝牙发现并连接你的 H716。"; }
        else if (!on) { next = "开启蓝牙"; help = "开启蓝牙后即可选择墨水屏。"; }
        else if (!accessOk) { next = "授权读取播放状态"; help = "请在系统通知使用权中允许「Nivea 音乐直连」。"; }
        else if (!selected) { next = "查找 H716"; help = "确认电脑已断开 H716，选择你的设备并配对。"; }
        else { next = "开始同步"; help = "播放音乐时自动连接已选的 H716。"; }
        String line = !message.isEmpty() ? message : running ? MusicService.info
                : MusicService.info.isEmpty() || !selected ? help : MusicService.info;
        if (running && !MusicService.lastAck.isEmpty()) {
            if (line.equals(MusicService.CONFIRMED)) line += "  ·  " + MusicService.lastAck;
            else line += "  ·  上次回执 " + MusicService.lastAck;
        }
        result.setText(line);
        action.setText(running ? "停止同步" : picker.busy() ? "正在配对…" : starting ? "正在开启…" : next);
        action.setEnabled(!busy && (running || adapter != null));
        note.setText(running ? "停止同步会释放蓝牙，电脑可重新连接。"
                : "H716 只连接一台设备。电脑关机后，手机可直接接手。");
    }

    private void primary() {
        message = "";
        if (MusicService.enabled) {
            startService(new Intent(this, MusicService.class).setAction(MusicService.STOP));
        } else if (!radioAllowed() || !adapter.isEnabled()) requestRadio();
        else if (!MusicService.canListen(this)) requestListener();
        else if (!paired()) choose();
        else if (Build.VERSION.SDK_INT >= 33 && !granted(Manifest.permission.POST_NOTIFICATIONS)
                && !getPreferences(MODE_PRIVATE).getBoolean("asked", false)) {
            getPreferences(MODE_PRIVATE).edit().putBoolean("asked", true).apply();
            requestPermissions(new String[]{ Manifest.permission.POST_NOTIFICATIONS }, NOTICES);
        } else begin();
    }
    private void begin() {
        if (!paired() || !MusicService.canListen(this)) { render(); return; }
        try {
            starting = true;
            startForegroundService(new Intent(this, MusicService.class));
        } catch (SecurityException | IllegalStateException failed) {
            starting = false;
            message = "系统未允许后台运行，请在前台重试。";
        }
        render();
    }

    private void choose() {
        if (!radioAllowed() || !adapter.isEnabled()) { requestRadio(); return; }
        picker.open();
    }
    private void requestRadio() {
        message = "";
        if (!radioAllowed()) {
            requestPermissions(new String[]{Manifest.permission.BLUETOOTH_SCAN,
                    Manifest.permission.BLUETOOTH_CONNECT}, NEARBY);
        } else if (!adapter.isEnabled()) {
            try { startActivity(new Intent(BluetoothAdapter.ACTION_REQUEST_ENABLE)); }
            catch (ActivityNotFoundException noUi) { message = "请在系统设置中开启蓝牙。"; render(); }
        }
    }
    private void requestListener() {
        message = "";
        try { startActivity(new Intent(Settings.ACTION_NOTIFICATION_LISTENER_SETTINGS)); }
        catch (ActivityNotFoundException noUi) {
            message = "请在系统设置中查找通知使用权。";
            render();
        }
    }
    @Override public void onRequestPermissionsResult(int request, String[] permissions, int[] results) {
        super.onRequestPermissionsResult(request, permissions, results);
        if (request == NOTICES) { begin(); return; }
        if (request == NEARBY && !radioAllowed()) {
            if (!shouldShowRequestPermissionRationale(Manifest.permission.BLUETOOTH_CONNECT)
                    && !shouldShowRequestPermissionRationale(Manifest.permission.BLUETOOTH_SCAN)) {
                new AlertDialog.Builder(this).setTitle("附近的设备")
                        .setMessage("如需直连，请在应用权限中允许访问附近的设备。")
                        .setNegativeButton("取消", null)
                        .setPositiveButton("打开设置", (d, i) -> startActivity(new Intent(
                                Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.parse("package:" + getPackageName()))))
                        .show();
            }
        }
        render();
    }

    private static final class Disc extends View {
        private final Paint ink = new Paint(Paint.ANTI_ALIAS_FLAG);
        Disc(Context context) {
            super(context);
            setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
        }
        @Override protected void onDraw(Canvas canvas) {
            float r = Math.min(getWidth(), getHeight()) / 2f;
            canvas.translate(r, r);
            ink.setStyle(Paint.Style.FILL);
            ink.setColor(INK);
            canvas.drawCircle(0, 0, r, ink);
            ink.setStyle(Paint.Style.STROKE);
            ink.setStrokeWidth(r * .009f);
            ink.setColor(0xff505050);
            for (int i = 0; i < 12; ++i) canvas.drawCircle(0, 0, r * (.43f + i * .048f), ink);
            ink.setColor(0xffdedede);
            ink.setStrokeWidth(r * .022f);
            float d = r * .87f;
            canvas.drawArc(-d, -d, d, d, 214, 23, false, ink);
            canvas.drawArc(-d, -d, d, d, 34, 23, false, ink);
            ink.setStyle(Paint.Style.FILL);
            ink.setColor(Color.WHITE);
            canvas.drawCircle(0, 0, r * .36f, ink);
            ink.setColor(INK);
            canvas.drawCircle(0, 0, r * .044f, ink);
        }
    }
}

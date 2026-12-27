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
    private TextView result, count, target;
    private boolean compact;
    private Button action;
    private SourceEditor editor;
    private InkMark link;
    private final java.util.EnumMap<Source,TextView> summaries = new java.util.EnumMap<>(Source.class);
    private final java.util.EnumMap<Source,TextView> badges = new java.util.EnumMap<>(Source.class);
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
    private Button button(LinearLayout box, Runnable run) {
        Button b = new Button(this);
        b.setStateListAnimator(null);
        b.setElevation(0);
        b.setAllCaps(false);
        b.setTextSize(17);
        b.setTextColor(Color.WHITE);
        b.setTypeface(Typeface.DEFAULT_BOLD);
        b.setMinHeight(dp(56));
        b.setGravity(Gravity.CENTER);
        b.setBackground(new RippleDrawable(android.content.res.ColorStateList.valueOf(
                0x33ffffff), new ColorDrawable(INK), null));
        b.setPadding(dp(6), dp(9), dp(6), dp(9));
        b.setOnClickListener(v -> run.run());
        box.addView(b, -1, -2);
        return b;
    }
    private void tap(View item, Runnable r) {
        item.setBackground(new RippleDrawable(android.content.res.ColorStateList.valueOf(0x16000000),
                new ColorDrawable(Color.WHITE),null));
        item.setOnClickListener(v->r.run());
        item.setMinimumHeight(dp(48));
        item.setFocusable(true);
    }

    private TextView fit(TextView v) {
        v.setLayoutParams(new LinearLayout.LayoutParams(-2,-2));
        return v;
    }

    private void source(LinearLayout parent,Source s) {
        LinearLayout row=strip(parent,12,12);
        row.addView(new InkMark(this,s),dp(24),dp(24));
        LinearLayout copy=new LinearLayout(this);
        copy.setOrientation(LinearLayout.VERTICAL);
        copy.setPadding(dp(16),0,dp(12),0);
        row.addView(copy,new LinearLayout.LayoutParams(0,-2,1));
        label(copy,s.title,17,INK,true);
        TextView summary=label(copy,"",14,SECONDARY,false);
        summary.setPadding(0,dp(4),0,0);
        summary.setMaxLines(2);
        summary.setEllipsize(TextUtils.TruncateAt.END);
        summaries.put(s,summary);
        TextView badge=compact ? label(copy,"",13,INK,true) : fit(label(row,"",14,INK,true));
        badge.setGravity(compact ? Gravity.START : Gravity.END);
        if (compact) badge.setPadding(0,dp(4),0,0);
        badges.put(s,badge);
        View arrow=new View(this) {
            final Paint paint=new Paint(Paint.ANTI_ALIAS_FLAG);
            @Override protected void onDraw(Canvas canvas) {
                paint.setColor(SECONDARY);
                paint.setStrokeWidth(Math.max(1,dp(1)*1.4f));
                float x=getWidth()-dp(7),y=getHeight()*.5f;
                canvas.drawLine(x,y-dp(5),x+dp(5),y,paint);
                canvas.drawLine(x+dp(5),y,x,y+dp(5),paint);
            }
        };
        arrow.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
        row.addView(arrow,dp(20),dp(20));
        tap(row,()->{ if (!starting) editor.open(s); });
        rule(parent,RULE);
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
        // In narrow windows give large text a full-width line. Hide secondary
        // decoration before allowing the wordmark or receipts to collide.
        android.content.res.Configuration conf = getResources().getConfiguration();
        compact = conf.screenWidthDp < 360 || conf.fontScale > 1.40f;
        LinearLayout top = strip(box, 0, 13);
        fit(label(top, "NIVEA INK", 16, INK, true)).setLetterSpacing(.19f);
        TextView platform = label(top, "ANDROID", 13, SECONDARY, true);
        platform.setLetterSpacing(.14f);
        platform.setGravity(Gravity.END);
        if (compact) platform.setVisibility(View.GONE);
        rule(box, INK);
        editor=new SourceEditor(this,()->{ message=""; render(); });
        LinearLayout headline=strip(box,20,8);
        label(headline,"数据直连",32,INK,true);
        link=new InkMark(this);
        headline.addView(link,dp(96),dp(48));
        if (compact && conf.fontScale > 1.30f) link.setVisibility(View.GONE);
        result=label(box,"",15,SECONDARY,false);
        result.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
        result.setPadding(0,0,0,dp(16));
        action=button(box,this::primary);
        target=label(box,"",15,INK,true);
        target.setGravity(Gravity.CENTER_VERTICAL|Gravity.END);
        tap(target,this::choose);
        LinearLayout group=strip(box,20,12);
        label(group,"数据来源",19,INK,true);
        count=fit(label(group,"",14,SECONDARY,false));
        rule(box,INK);
        for (Source s:Source.values()) if (s!=Source.RANGE) source(box,s);
        setContentView(scroll);
    }

    @Override protected void onActivityResult(int request,int result,Intent data) {
        super.onActivityResult(request,result,data);
        editor.document(request,result,data);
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
        editor.close();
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
        Selection cfg=new Selection(this);
        boolean needsMedia=cfg.has(Source.MUSIC) && !accessOk;
        link.connected(running && !MusicService.lastAck.isEmpty());
        target.setVisibility(selected && !running ? View.VISIBLE : View.GONE);
        target.setText(selected ? "更换设备" : "");
        target.setEnabled(!busy && !running && on);
        count.setText(running ? (compact ? "" : "最近回执") :
                (compact ? "" : "已启用 ")+cfg.count()+" / "+summaries.size());
        for (Source s : summaries.keySet()) {
            String v=cfg.get(s);
            TextView badge=badges.get(s);
            boolean received=running && v!=null && !MusicService.receipt(s).isEmpty();
            String stamp=received ? (compact?"最近回执  ":"")+MusicService.receipt(s).substring(0,5) : "";
            badge.setText(v==null ? "" : running ? stamp : "已启用");
            badge.setVisibility(badge.length()==0 ? View.GONE : View.VISIBLE);
            badge.setFontFeatureSettings("tnum");
            badge.setTypeface(Typeface.DEFAULT,v==null || running ? Typeface.NORMAL : Typeface.BOLD);
            badge.setTextColor(v==null || running ? SECONDARY : INK);
            TextView summary=summaries.get(s);
            summary.setText(editor.summary(s,v));
            ((View)summary.getParent().getParent()).setContentDescription(s.title+"，"
                    +summary.getText()+"，"+(v==null?"设置":received?"最近回执 "+MusicService.receipt(s):"已启用"));
        }
        String next,help;
        if (adapter==null) { next="设备不支持蓝牙"; help="仍可在下方预览来源。"; }
        else if (cfg.empty()) { next="开始同步"; help="请先在下方启用一个来源。"; }
        else if (!allowed) { next="允许附近的设备"; help="通过蓝牙连接 H716 墨水屏。"; }
        else if (!on) { next="开启蓝牙"; help="蓝牙未开启"; }
        else if (needsMedia) { next="授权读取播放状态"; help="请为「Nivea Ink 直连」开启通知使用权。"; }
        else if (!selected) { next="查找 H716"; help="请先断开电脑与墨水屏的连接。"; }
        else { next="开始同步"; help=DevicePicker.label(address())+" 已配对"; }
        String line = !message.isEmpty() ? message : running ? MusicService.info
                : MusicService.info.isEmpty() || !selected || needsMedia || cfg.empty() ? help : MusicService.info;
        if (running && !MusicService.lastAck.isEmpty() && line.equals(MusicService.CONFIRMED))
            line+="   "+MusicService.lastAck;
        result.setText(line);
        action.setText(running ? "停止同步" : picker.busy() ? "正在配对…" : starting ? "正在开启…" : next);
        action.setEnabled(!busy && (running || (adapter!=null && !cfg.empty())));
        action.setAlpha(action.isEnabled()?1f:.56f);
    }

    private boolean needsMedia() {
        return new Selection(this).has(Source.MUSIC) && !MusicService.canListen(this);
    }
    private void primary() {
        message = "";
        if (MusicService.enabled) {
            startService(new Intent(this, MusicService.class).setAction(MusicService.STOP));
        } else if (!radioAllowed() || !adapter.isEnabled()) requestRadio();
        else if (needsMedia()) requestListener();
        else if (!paired()) choose();
        else if (Build.VERSION.SDK_INT >= 33 && !granted(Manifest.permission.POST_NOTIFICATIONS)
                && !getPreferences(MODE_PRIVATE).getBoolean("asked", false)) {
            getPreferences(MODE_PRIVATE).edit().putBoolean("asked", true).apply();
            requestPermissions(new String[]{ Manifest.permission.POST_NOTIFICATIONS }, NOTICES);
        } else begin();
    }
    private void begin() {
        if (!paired() || needsMedia() || new Selection(this).empty()) { render(); return; }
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
        if (editor.permission(request)) return;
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


}

package ink.nivea.music;

import android.annotation.SuppressLint;
import android.app.Activity;
import android.app.AlertDialog;
import android.bluetooth.*;
import android.bluetooth.le.*;
import android.content.*;
import android.os.*;
import android.widget.ArrayAdapter;

import java.util.ArrayList;
import java.util.List;
import java.util.function.Consumer;

/** Only user-initiated discovery. Never pair with the first or strongest advertiser. */
@SuppressLint("MissingPermission")
final class DevicePicker {
    private static final String NAME = "Nivea-Ink";
    private final Activity owner;
    private final BluetoothAdapter adapter;
    private final Handler main = new Handler(Looper.getMainLooper());
    private final Consumer<String> report;
    private final ArrayList<BluetoothDevice> found = new ArrayList<>();
    private BluetoothLeScanner scanner;
    private ScanCallback scan;
    private AlertDialog dialog;
    private ArrayAdapter<String> choices;
    private BluetoothDevice selection;
    private boolean registered;
    private final Runnable deadline = () -> finishScan("搜索结束");
    private final Runnable bondTimeout = () -> finishBond("配对超时，请确认 H716 可连接");

    DevicePicker(Activity activity, BluetoothAdapter radio, Consumer<String> status) {
        owner = activity;
        adapter = radio;
        report = status;
    }

    boolean busy() { return selection != null; }

    static String label(String address) {
        return "H716  ·  " + address.substring(12).replace(":", "");
    }

    private void remember(BluetoothDevice device) {
        if (device == null || found.contains(device) || found.size() >= 16) return;
        found.add(device);
        choices.add(label(device.getAddress()) + (device.getBondState() == BluetoothDevice.BOND_BONDED
                ? "    已配对" : "    配对"));
    }

    void open() {
        if (dialog != null || busy()) return;
        found.clear();
        choices = new ArrayAdapter<>(owner, android.R.layout.simple_list_item_1);
        dialog = new AlertDialog.Builder(owner)
                .setTitle("正在查找 H716…")
                .setAdapter(choices, (d, index) -> {
                    stopScan();
                    pair(found.get(index));
                })
                .setNegativeButton("取消", null)
                .create();
        dialog.setOnDismissListener(d -> { stopScan(); dialog = null; });
        dialog.show();
        try {
            for (BluetoothDevice device : adapter.getBondedDevices())
                if (NAME.equals(device.getName())) remember(device);
            scanner = adapter.getBluetoothLeScanner();
            if (scanner == null) { finishScan("蓝牙未开启"); return; }
            scan = new ScanCallback() {
                @Override public void onScanResult(int kind, ScanResult event) {
                    if (scan != this) return;
                    try { remember(event.getDevice()); }
                    catch (SecurityException denied) { finishScan("未授权附近设备"); }
                }
                @Override public void onScanFailed(int code) {
                    if (scan == this) finishScan("搜索失败，请稍后再试");
                }
            };
            List<ScanFilter> filters = List.of(
                    new ScanFilter.Builder().setServiceUuid(new ParcelUuid(H716Link.SERVICE)).build(),
                    new ScanFilter.Builder().setDeviceName(NAME).build());
            scanner.startScan(filters, new ScanSettings.Builder()
                    .setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build(), scan);
            main.postDelayed(deadline, 12_000);
        } catch (SecurityException | IllegalStateException unavailable) {
            finishScan("请检查蓝牙权限");
        }
    }

    private void finishScan(String message) {
        stopScan();
        if (dialog == null) return;
        if (found.isEmpty()) {
            dialog.dismiss();
            report.accept(message + "。未找到 H716，请确认电脑已断开连接并靠近设备。");
        } else dialog.setTitle("选择你的 H716");
    }

    private void stopScan() {
        main.removeCallbacks(deadline);
        ScanCallback old = scan;
        scan = null;
        if (old != null) try { scanner.stopScan(old); }
        catch (SecurityException | IllegalStateException ignored) { /* adapter disabled */ }
        scanner = null;
    }

    private final BroadcastReceiver bonding = new BroadcastReceiver() {
        @Override public void onReceive(Context ctx, Intent intent) {
            if (selection == null || !BluetoothDevice.ACTION_BOND_STATE_CHANGED.equals(intent.getAction())) return;
            BluetoothDevice device = intent.getParcelableExtra(BluetoothDevice.EXTRA_DEVICE);
            if (selection.equals(device)) check();
        }
    };

    void check() {
        if (selection == null) return;
        try {
            int state = selection.getBondState();
            if (state == BluetoothDevice.BOND_BONDED) save();
            else if (state == BluetoothDevice.BOND_NONE) finishBond("未完成配对，请重新选择");
        } catch (SecurityException denied) { finishBond("未授权附近设备"); }
    }

    private void pair(BluetoothDevice device) {
        if (MusicService.enabled) return;
        selection = device;
        try {
            if (device.getBondState() == BluetoothDevice.BOND_BONDED) { save(); return; }
            owner.registerReceiver(bonding, new IntentFilter(BluetoothDevice.ACTION_BOND_STATE_CHANGED));
            registered = true;
            if (device.getBondState() == BluetoothDevice.BOND_NONE && !device.createBond()) {
                finishBond("无法发起配对");
                return;
            }
            report.accept("请在系统配对窗口确认 H716");
            main.postDelayed(bondTimeout, 45_000);
        } catch (SecurityException | IllegalStateException unavailable) {
            finishBond("配对未启动，请检查蓝牙与权限");
        }
    }

    private void save() {
        owner.getSharedPreferences(MusicService.STORE, Context.MODE_PRIVATE).edit()
                .putString(MusicService.ADDRESS, selection.getAddress()).apply();
        finishBond("已选择设备。开始同步时将检查加密服务。");
    }

    private void finishBond(String info) {
        main.removeCallbacks(bondTimeout);
        if (registered) owner.unregisterReceiver(bonding);
        registered = false;
        selection = null;
        if (info != null) report.accept(info);
    }

    void hide() {
        stopScan();
        if (dialog != null) dialog.dismiss();
    }

    void close() {
        hide();
        finishBond(null);
    }
}

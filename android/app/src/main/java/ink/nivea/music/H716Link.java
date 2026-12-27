package ink.nivea.music;

import android.annotation.SuppressLint;
import android.bluetooth.*;
import android.content.Context;
import android.os.Build;
import android.os.Handler;

import java.util.UUID;
import java.util.concurrent.ThreadLocalRandom;

/**
 * One encrypted GATT session. All state belongs to the main looper.
 * Never interleave ATT operations or accept callbacks for the preceding link.
 */
@SuppressLint("MissingPermission") // caller checks Nearby Devices; handle mid-session revocation below
final class H716Link extends BluetoothGattCallback {
    static final UUID SERVICE = id(1);
    private static final UUID RX = id(2), ACK = id(3), REQUEST = id(4);
    private static final UUID CCC = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb");
    private static UUID id(int n) { return UUID.fromString("4e495645-4100-4000-8000-00000000000" + n); }

    interface Observer {
        void status(String text);
        void ready();
        void delivered();
        void request(byte[] bytes);
        void failed(String reason, boolean retryable);
    }

    private enum Phase { OFF, CONNECT, DISCOVER, MTU, CHECK, SUBSCRIBE, READY, REQUEST_READ, WRITE, WAIT_ACK, READ_ACK }
    private final Handler handler;
    private final Observer observer;
    private BluetoothGatt gatt;
    private BluetoothGattCharacteristic rx, ack, request;
    private Phase phase = Phase.OFF;
    private int mtu, index, serial = ThreadLocalRandom.current().nextInt(65536);
    private WirePacket pending;
    private MusicPacket.Ack early;
    private final Runnable timeout = this::timedOut;

    H716Link(Handler h, Observer o) { handler = h; observer = o; }
    boolean active() { return phase != Phase.OFF; }
    boolean ready() { return phase == Phase.READY; }

    private void enter(Phase next, int ms) {
        handler.removeCallbacks(timeout);
        phase = next;
        if (ms > 0) handler.postDelayed(timeout, ms);
    }

    private void safely(Runnable work) {
        try { work.run(); }
        catch (SecurityException permission) { fail("附近设备权限已关闭", false); }
        catch (IllegalArgumentException | IllegalStateException off) { fail("蓝牙暂不可用", true); }
    }

    private void dispatch(BluetoothGatt link, Runnable work) {
        handler.post(() -> {
            if (link == gatt && active()) safely(work);
        });
    }

    private void fail(String reason, boolean retryable) {
        close();
        observer.failed(reason, retryable);
    }

    void close() {
        enter(Phase.OFF, 0);
        BluetoothGatt old = gatt;
        gatt = null;
        rx = ack = request = null;
        pending = null;
        if (old == null) return;
        try { old.disconnect(); } catch (RuntimeException ignored) { /* adapter or permission lost */ }
        try { old.close(); } catch (RuntimeException ignored) { /* best effort on teardown */ }
    }

    void connect(Context context, BluetoothDevice device) {
        if (active()) return;
        safely(() -> {
            if (device.getBondState() != BluetoothDevice.BOND_BONDED) {
                fail("未配对，请重新选择 H716", false);
                return;
            }
            mtu = 23;
            enter(Phase.CONNECT, 35_000);
            observer.status("等待 H716，电脑连接时请先释放蓝牙");
            // System auto-connect watches this one user-selected bond, no scan loop.
            gatt = device.connectGatt(context, true, this, BluetoothDevice.TRANSPORT_LE);
            if (gatt == null) fail("蓝牙连接不可用", true);
        });
    }

    @Override public void onConnectionStateChange(BluetoothGatt link, int status, int state) {
        dispatch(link, () -> {
            if (status != BluetoothGatt.GATT_SUCCESS || state == BluetoothProfile.STATE_DISCONNECTED) {
                fail("H716 已断开", true);
            } else if (state == BluetoothProfile.STATE_CONNECTED && phase == Phase.CONNECT) {
                enter(Phase.DISCOVER, 10_000);
                observer.status("核对 H716 服务与加密连接");
                if (!link.discoverServices()) fail("无法发现服务", true);
            }
        });
    }

    private static boolean supports(BluetoothGattCharacteristic c, int flags) {
        return c != null && (c.getProperties() & flags) == flags;
    }

    @Override public void onServicesDiscovered(BluetoothGatt link, int status) {
        dispatch(link, () -> {
            if (phase != Phase.DISCOVER) return;
            if (status != BluetoothGatt.GATT_SUCCESS) { fail("服务发现失败", true); return; }
            BluetoothGattService service = link.getService(SERVICE);
            if (service == null) { fail("设备缺少 Nivea Ink 服务", false); return; }
            rx = service.getCharacteristic(RX);
            ack = service.getCharacteristic(ACK);
            request = service.getCharacteristic(REQUEST);
            if (!supports(rx, BluetoothGattCharacteristic.PROPERTY_WRITE)
                    || !supports(ack, BluetoothGattCharacteristic.PROPERTY_READ | BluetoothGattCharacteristic.PROPERTY_NOTIFY)
                    || ack.getDescriptor(CCC) == null
                    || !supports(request, BluetoothGattCharacteristic.PROPERTY_READ)) {
                fail("H716 特征不匹配", false);
                return;
            }
            if (mtu >= MusicPacket.MIN_MTU) { checkBond(); return; }
            enter(Phase.MTU, 8_000);
            if (!link.requestMtu(517)) fail("无法协商 MTU", true);
        });
    }

    @Override public void onMtuChanged(BluetoothGatt link, int value, int status) {
        dispatch(link, () -> {
            if (status == BluetoothGatt.GATT_SUCCESS) mtu = Math.min(517, value);
            if (phase != Phase.MTU) return;
            if (mtu < MusicPacket.MIN_MTU) { fail("MTU 太小，无法可靠接收回执", false); return; }
            checkBond();
        });
    }

    private void checkBond() {
        enter(Phase.CHECK, 10_000);
        // The receiver marks this characteristic READ_ENC. Never use its prior
        // value as delivery proof for a new session.
        if (gatt.getDevice().getBondState() != BluetoothDevice.BOND_BONDED || !gatt.readCharacteristic(ack))
            fail("加密读取未启动", true);
    }

    private void read(BluetoothGatt link, BluetoothGattCharacteristic c, byte[] bytes, int status) {
        dispatch(link, () -> {
            if (phase == Phase.REQUEST_READ && c == request) {
                if (status != BluetoothGatt.GATT_SUCCESS || bytes == null || bytes.length > 512) {
                    fail("读取设备能力失败", true);
                    return;
                }
                enter(Phase.READY, 0);
                observer.request(bytes);
                return;
            }
            if (c != ack || (phase != Phase.CHECK && phase != Phase.READ_ACK)) return;
            if (status != BluetoothGatt.GATT_SUCCESS) {
                fail("加密读取失败", status != BluetoothGatt.GATT_INSUFFICIENT_AUTHENTICATION);
                return;
            }
            if (phase == Phase.READ_ACK) {
                if (early == MusicPacket.Ack.OK || pending.check(bytes) == MusicPacket.Ack.OK) complete();
                else fail("未收到匹配回执", true);
                return;
            }
            enter(Phase.SUBSCRIBE, 8_000);
            BluetoothGattDescriptor ccc = ack.getDescriptor(CCC);
            if (!link.setCharacteristicNotification(ack, true) || ccc == null) {
                fail("无法订阅回执", true);
                return;
            }
            byte[] value = BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE;
            boolean ok;
            if (Build.VERSION.SDK_INT >= 33)
                ok = link.writeDescriptor(ccc, value) == BluetoothStatusCodes.SUCCESS;
            else ok = ccc.setValue(value) && link.writeDescriptor(ccc);
            if (!ok) fail("回执订阅失败", true);
        });
    }

    @Override public void onCharacteristicRead(BluetoothGatt g, BluetoothGattCharacteristic c, byte[] b, int status) {
        read(g, c, b, status);
    }

    @Override public void onCharacteristicRead(BluetoothGatt g, BluetoothGattCharacteristic c, int status) {
        if (Build.VERSION.SDK_INT < 33) read(g, c, snapshot(c), status);
    }

    @Override public void onDescriptorWrite(BluetoothGatt link, BluetoothGattDescriptor d, int status) {
        dispatch(link, () -> {
            if (phase != Phase.SUBSCRIBE || d.getCharacteristic() != ack || !CCC.equals(d.getUuid())) return;
            if (status != BluetoothGatt.GATT_SUCCESS) { fail("回执订阅失败", true); return; }
            enter(Phase.READY, 0);
            observer.ready();
        });
    }

    void readRequest() {
        if (!ready()) return;
        safely(() -> {
            enter(Phase.REQUEST_READ, 6000);
            if (!gatt.readCharacteristic(request)) fail("无法读取设备请求", true);
        });
    }

    void send(String type, byte[] payload) {
        if (!ready()) return;
        safely(() -> {
            pending = new WirePacket(type, payload, ++serial, mtu);
            index = 0;
            early = MusicPacket.Ack.OTHER;
            writeNext();
        });
    }

    private void writeNext() {
        enter(Phase.WRITE, 7_000);
        byte[] chunk = pending.frame(index);
        int type = BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT;
        boolean ok;
        if (Build.VERSION.SDK_INT >= 33)
            ok = gatt.writeCharacteristic(rx, chunk, type) == BluetoothStatusCodes.SUCCESS;
        else {
            rx.setWriteType(type);
            ok = rx.setValue(chunk) && gatt.writeCharacteristic(rx);
        }
        if (!ok) fail("无法写入数据分片", true);
    }

    @Override public void onCharacteristicWrite(BluetoothGatt link, BluetoothGattCharacteristic c, int status) {
        dispatch(link, () -> {
            if (phase != Phase.WRITE || c != rx) return;
            if (status != BluetoothGatt.GATT_SUCCESS) { fail("分片写入失败", true); return; }
            if (++index < pending.chunks) writeNext();
            else if (early == MusicPacket.Ack.OK) complete();
            else enter(Phase.WAIT_ACK, 4_000);
        });
    }

    private void notification(BluetoothGatt link, BluetoothGattCharacteristic c, byte[] bytes) {
        dispatch(link, () -> {
            if (c != ack || pending == null) return;
            MusicPacket.Ack result = pending.check(bytes);
            if (result == MusicPacket.Ack.REJECTED) { fail("H716 拒收消息", true); return; }
            if (result != MusicPacket.Ack.OK) return;
            if (phase == Phase.WAIT_ACK) complete();
            // Do not start the next ATT operation before the current callback.
            else if (phase == Phase.READ_ACK || (phase == Phase.WRITE && index == pending.chunks - 1))
                early = result;
        });
    }

    private static byte[] snapshot(BluetoothGattCharacteristic c) {
        byte[] bytes = c.getValue();
        return bytes == null ? null : bytes.clone();
    }

    @Override public void onCharacteristicChanged(BluetoothGatt link, BluetoothGattCharacteristic c, byte[] bytes) {
        notification(link, c, bytes);
    }

    @Override public void onCharacteristicChanged(BluetoothGatt link, BluetoothGattCharacteristic c) {
        if (Build.VERSION.SDK_INT < 33) notification(link, c, snapshot(c));
    }

    private void timedOut() {
        safely(() -> {
            if (phase == Phase.WAIT_ACK) {
                enter(Phase.READ_ACK, 5_000);
                if (gatt.readCharacteristic(ack)) return;
            }
            if (phase == Phase.READ_ACK && early == MusicPacket.Ack.OK) {
                // No completion for our read. Reconnect to clear the operation queue.
                fail("蓝牙读操作超时", true);
            } else fail(phase == Phase.CONNECT ? "等待 H716 超时" : "传输超时", true);
        });
    }

    private void complete() {
        pending = null;
        enter(Phase.READY, 0);
        observer.delivered();
    }
}

// MuseNX2 — SPDX-License-Identifier: MIT
package com.amariscalc.musenx2.bridge;

import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothDevice;
import android.bluetooth.BluetoothGatt;
import android.bluetooth.BluetoothGattCharacteristic;
import android.bluetooth.BluetoothGattDescriptor;
import android.bluetooth.BluetoothGattServer;
import android.bluetooth.BluetoothGattServerCallback;
import android.bluetooth.BluetoothGattService;
import android.bluetooth.BluetoothManager;
import android.bluetooth.BluetoothProfile;
import android.bluetooth.le.AdvertiseCallback;
import android.bluetooth.le.AdvertiseData;
import android.bluetooth.le.AdvertiseSettings;
import android.bluetooth.le.BluetoothLeAdvertiser;
import android.content.Context;
import android.content.SharedPreferences;
import android.os.ParcelUuid;
import java.util.ArrayDeque;
import java.util.UUID;

/** The Bluetooth LE peripheral that the Muse app looks for: one service, a characteristic to write and another that notifies. */
final class Radio {
    private static final UUID SERVICE = UUID.fromString("7fdd3d1c-38ea-46cf-8b46-314ecf5f240c");
    private static final UUID RX = UUID.fromString("4d593029-28a2-4a6e-a1f0-3c2d5e8f9b01");
    private static final UUID TX = UUID.fromString("d75dc4ca-7b2b-4e9c-8f0a-1d2e3f4a5b6c");
    private static final UUID CONFIG = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb");
    private static final String OLD_NAME = "old_name";

    interface Listener {
        void phone(boolean connected, int mtu);
        void mtu(int mtu);
        void written(byte[] data);
        void announcing(String name);
        void failed(int text, int code);
    }

    private final Context context;
    private final SharedPreferences kept;
    private final BluetoothAdapter adapter;
    private final Listener listener;
    private final ArrayDeque<byte[]> waiting = new ArrayDeque<>();  // Android takes one notification at a time
    private BluetoothGattServer server;
    private BluetoothLeAdvertiser advertiser;
    private BluetoothGattCharacteristic tx;
    private BluetoothDevice phone;
    private boolean subscribed, sending;
    private String name;

    Radio(Context context, SharedPreferences kept, Listener listener) {
        this.context = context;
        this.kept = kept;
        this.listener = listener;
        BluetoothManager m = (BluetoothManager) context.getSystemService(Context.BLUETOOTH_SERVICE);
        adapter = m == null ? null : m.getAdapter();
    }

    boolean there() { return adapter != null; }
    boolean on() { return adapter != null && adapter.isEnabled(); }

    /** The Muse app lists gadgets by their name, and Android announces the phone's: it is changed, and restore() puts it back. */
    synchronized boolean open(String announced) {
        name = announced;
        advertiser = adapter.getBluetoothLeAdvertiser();
        if (advertiser == null) {
            listener.failed(R.string.no_peripheral, 0);
            return false;
        }
        if (!kept.contains(OLD_NAME) && adapter.getName() != null) kept.edit().putString(OLD_NAME, adapter.getName()).commit();
        adapter.setName(name);
        for (int i = 0; i < 30 && !name.equals(adapter.getName()); i++) {
            try {
                wait(100);
            } catch (InterruptedException e) {
                return false;
            }
        }
        if (!name.equals(adapter.getName())) {
            listener.failed(R.string.no_name, 0);
            return false;
        }
        server = ((BluetoothManager) context.getSystemService(Context.BLUETOOTH_SERVICE)).openGattServer(context, callback);
        if (server == null) {
            listener.failed(R.string.no_server, 0);
            return false;
        }
        BluetoothGattService service = new BluetoothGattService(SERVICE, BluetoothGattService.SERVICE_TYPE_PRIMARY);
        service.addCharacteristic(new BluetoothGattCharacteristic(RX,
                BluetoothGattCharacteristic.PROPERTY_WRITE | BluetoothGattCharacteristic.PROPERTY_WRITE_NO_RESPONSE, BluetoothGattCharacteristic.PERMISSION_WRITE));
        tx = new BluetoothGattCharacteristic(TX, BluetoothGattCharacteristic.PROPERTY_READ | BluetoothGattCharacteristic.PROPERTY_NOTIFY, BluetoothGattCharacteristic.PERMISSION_READ);
        tx.addDescriptor(new BluetoothGattDescriptor(CONFIG, BluetoothGattDescriptor.PERMISSION_READ | BluetoothGattDescriptor.PERMISSION_WRITE));
        service.addCharacteristic(tx);
        return server.addService(service);  // it announces once the system has it
    }

    synchronized void close() {
        if (advertiser != null && on()) advertiser.stopAdvertising(announced);
        if (server != null) {
            if (phone != null) server.cancelConnection(phone);
            server.close();
        }
        server = null;
        advertiser = null;
        phone = null;
        waiting.clear();
        sending = subscribed = false;
        restore();
    }

    /** Also at the start: the last time it may have ended without doing it. */
    void restore() {
        String old = kept.getString(OLD_NAME, null);
        if (old != null && on() && adapter.setName(old)) kept.edit().remove(OLD_NAME).commit();
    }

    synchronized void send(byte[] data) {
        waiting.add(data);
        pump();
    }

    synchronized void disconnect() {
        if (server != null && phone != null) server.cancelConnection(phone);
    }

    @SuppressWarnings("deprecation")
    private void pump() {
        if (sending || waiting.isEmpty() || !subscribed || phone == null || server == null) return;
        tx.setValue(waiting.peek());
        sending = server.notifyCharacteristicChanged(phone, tx, false);
        if (sending) waiting.poll();
    }

    private void announce() {
        AdvertiseSettings how = new AdvertiseSettings.Builder().setAdvertiseMode(AdvertiseSettings.ADVERTISE_MODE_LOW_LATENCY)
                .setTxPowerLevel(AdvertiseSettings.ADVERTISE_TX_POWER_HIGH).setConnectable(true).setTimeout(0).build();
        // 128 bits of service and the name do not fit together: the name goes in the answer to the scan.
        AdvertiseData what = new AdvertiseData.Builder().addServiceUuid(new ParcelUuid(SERVICE)).build();
        AdvertiseData more = new AdvertiseData.Builder().setIncludeDeviceName(true).addManufacturerData(0xFFFF, new byte[] {0}).build();
        advertiser.startAdvertising(how, what, more, announced);
    }

    private final AdvertiseCallback announced = new AdvertiseCallback() {
        @Override public void onStartSuccess(AdvertiseSettings s) { listener.announcing(name); }
        @Override public void onStartFailure(int code) { listener.failed(R.string.no_announce, code); }
    };

    private final BluetoothGattServerCallback callback = new BluetoothGattServerCallback() {
        @Override public void onServiceAdded(int status, BluetoothGattService service) {
            synchronized (Radio.this) {
                if (server == null || advertiser == null) return;
                if (status == BluetoothGatt.GATT_SUCCESS) announce();
                else listener.failed(R.string.no_server, status);
            }
        }

        @Override public void onConnectionStateChange(BluetoothDevice device, int status, int state) {
            synchronized (Radio.this) {
                if (state == BluetoothProfile.STATE_CONNECTED) {
                    // Android also tells of what is connected to the phone for other reasons: who writes here is who counts.
                    return;
                }
                if (!device.equals(phone)) return;
                phone = null;
                subscribed = sending = false;
                waiting.clear();
            }
            listener.phone(false, 0);
        }

        // The first that subscribes or writes is the phone, until it goes.
        private boolean ours(BluetoothDevice device) {
            synchronized (Radio.this) {
                if (phone != null) return phone.equals(device);
                phone = device;
            }
            listener.phone(true, mtu);
            return true;
        }

        private int mtu = 23;

        @Override public void onMtuChanged(BluetoothDevice device, int size) {
            mtu = size;
            boolean mine;
            synchronized (Radio.this) {
                mine = device.equals(phone);
            }
            if (mine) listener.mtu(size);
        }

        @Override public void onCharacteristicWriteRequest(BluetoothDevice device, int id, BluetoothGattCharacteristic c, boolean prepared, boolean answer, int offset, byte[] value) {
            boolean good = RX.equals(c.getUuid()) && !prepared && offset == 0 && value != null && value.length <= 512 && ours(device);
            BluetoothGattServer s = server;
            if (answer && s != null) s.sendResponse(device, id, good ? BluetoothGatt.GATT_SUCCESS : BluetoothGatt.GATT_REQUEST_NOT_SUPPORTED, 0, null);
            if (good) listener.written(value);
        }

        @Override public void onCharacteristicReadRequest(BluetoothDevice device, int id, int offset, BluetoothGattCharacteristic c) {
            BluetoothGattServer s = server;
            if (s != null) s.sendResponse(device, id, BluetoothGatt.GATT_SUCCESS, offset, new byte[0]);
        }

        @Override public void onDescriptorReadRequest(BluetoothDevice device, int id, int offset, BluetoothGattDescriptor d) {
            BluetoothGattServer s = server;
            if (s != null) s.sendResponse(device, id, BluetoothGatt.GATT_SUCCESS, offset, subscribed ? BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE : BluetoothGattDescriptor.DISABLE_NOTIFICATION_VALUE);
        }

        @Override public void onDescriptorWriteRequest(BluetoothDevice device, int id, BluetoothGattDescriptor d, boolean prepared, boolean answer, int offset, byte[] value) {
            boolean good = CONFIG.equals(d.getUuid()) && value != null && value.length == 2 && ours(device);
            BluetoothGattServer s = server;
            if (answer && s != null) s.sendResponse(device, id, good ? BluetoothGatt.GATT_SUCCESS : BluetoothGatt.GATT_REQUEST_NOT_SUPPORTED, 0, null);
            if (good) synchronized (Radio.this) {
                subscribed = value[0] != 0;
                pump();
            }
        }

        @Override public void onNotificationSent(BluetoothDevice device, int status) {
            synchronized (Radio.this) {
                sending = false;
                pump();
            }
        }
    };
}

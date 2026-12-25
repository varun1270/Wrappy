package com.wrappy.link;

import android.Manifest;
import android.annotation.SuppressLint;
import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothDevice;
import android.bluetooth.BluetoothGatt;
import android.bluetooth.BluetoothGattCharacteristic;
import android.bluetooth.BluetoothGattServer;
import android.bluetooth.BluetoothGattServerCallback;
import android.bluetooth.BluetoothGattService;
import android.bluetooth.BluetoothManager;
import android.bluetooth.BluetoothProfile;
import android.bluetooth.le.AdvertiseCallback;
import android.bluetooth.le.AdvertiseData;
import android.bluetooth.le.AdvertiseSettings;
import android.bluetooth.le.BluetoothLeAdvertiser;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.PackageManager;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.os.ParcelUuid;
import android.util.Log;

import java.security.GeneralSecurityException;
import java.security.SecureRandom;
import java.util.Arrays;
import java.util.HashMap;
import java.util.Map;
import java.util.UUID;

/**
 * Let a paired Mac ask for the hotspot when it can not reach the phone by the network.
 *
 * Nothing has to be paired in the settings of Bluetooth: the Mac reads a number, then writes a request signed
 * by its key (see BluetoothRequest). The answer tells if the user has to tap a notification.
 */
@SuppressLint({"MissingPermission", "InlinedApi"}) // checked by isAllowed() before it starts
final class Bluetooth {
    static final String[] PERMISSIONS = {Manifest.permission.BLUETOOTH_ADVERTISE,
            Manifest.permission.BLUETOOTH_CONNECT};

    // the same as in Bluetooth.swift
    private static final UUID SERVICE = UUID.fromString("b3d1c7a0-52f4-4c8e-9d06-7a1e5f0c4b01");
    private static final UUID NUMBER = UUID.fromString("b3d1c7a0-52f4-4c8e-9d06-7a1e5f0c4b02");
    private static final UUID REQUEST = UUID.fromString("b3d1c7a0-52f4-4c8e-9d06-7a1e5f0c4b03");
    private static final UUID ANSWER = UUID.fromString("b3d1c7a0-52f4-4c8e-9d06-7a1e5f0c4b04");
    private static final int MAX_REQUEST = 512; // the limit of Bluetooth
    private static final int MAX_CLIENTS = 8;
    // not the refusals known by Bluetooth: macOS would ask to pair the phone
    private static final int REFUSED = 0x80;

    private final Context context;
    private final Hotspot hotspot;
    private final BluetoothAdapter adapter;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Map<String, Client> clients = new HashMap<>();
    private volatile BluetoothGattServer server;
    private final BroadcastReceiver receiver = new BroadcastReceiver() {
        @Override
        public void onReceive(Context context, Intent intent) {
            update();
        }
    };

    /** A computer connected by Bluetooth, unknown until its request is accepted. */
    private static final class Client {
        byte[] number;
        byte[] request = new byte[0]; // received by parts
        Boolean accepted; // what it asked
    }

    Bluetooth(Context context, Hotspot hotspot) {
        this.context = context;
        this.hotspot = hotspot;
        BluetoothManager manager = context.getSystemService(BluetoothManager.class);
        adapter = manager == null ? null : manager.getAdapter();
        context.registerReceiver(receiver, new IntentFilter(BluetoothAdapter.ACTION_STATE_CHANGED));
    }

    static boolean isAllowed(Context context) {
        if (Build.VERSION.SDK_INT >= 31) {
            for (String permission : PERMISSIONS) {
                if (context.checkSelfPermission(permission) != PackageManager.PERMISSION_GRANTED) {
                    return false;
                }
            }
        }
        return true;
    }

    void close() {
        context.unregisterReceiver(receiver);
        stop();
    }

    /** Be visible only if a Mac may ask for something. Must be called on the main thread. */
    void update() {
        boolean wanted = adapter != null && isAllowed(context) && adapter.isEnabled()
                && Hotspot.exists(context) && !Identity.macs(context).isEmpty();
        if (wanted == (server != null)) {
            return;
        }
        try {
            if (wanted) {
                start();
            } else {
                stop();
            }
        } catch (SecurityException e) {
            Log.w("WrappyLink", "Bluetooth is not allowed", e);
        }
    }

    private void start() {
        server = context.getSystemService(BluetoothManager.class).openGattServer(context, new Callback());
        if (server == null) {
            return;
        }
        BluetoothGattService service = new BluetoothGattService(SERVICE, BluetoothGattService.SERVICE_TYPE_PRIMARY);
        service.addCharacteristic(new BluetoothGattCharacteristic(NUMBER,
                BluetoothGattCharacteristic.PROPERTY_READ, BluetoothGattCharacteristic.PERMISSION_READ));
        service.addCharacteristic(new BluetoothGattCharacteristic(REQUEST,
                BluetoothGattCharacteristic.PROPERTY_WRITE, BluetoothGattCharacteristic.PERMISSION_WRITE));
        service.addCharacteristic(new BluetoothGattCharacteristic(ANSWER,
                BluetoothGattCharacteristic.PROPERTY_READ, BluetoothGattCharacteristic.PERMISSION_READ));
        server.addService(service); // then onServiceAdded()
    }

    private void advertise() {
        BluetoothLeAdvertiser advertiser = adapter.getBluetoothLeAdvertiser();
        if (server == null || advertiser == null) {
            return;
        }
        // the slowest mode is enough, and spares the battery
        advertiser.startAdvertising(new AdvertiseSettings.Builder().setConnectable(true).setTimeout(0)
                        .setAdvertiseMode(AdvertiseSettings.ADVERTISE_MODE_LOW_POWER).build(),
                new AdvertiseData.Builder().addServiceUuid(new ParcelUuid(SERVICE)).build(), advertising);
    }

    private void stop() {
        BluetoothGattServer last = server;
        server = null;
        synchronized (clients) {
            clients.clear();
        }
        if (last == null) {
            return;
        }
        try {
            BluetoothLeAdvertiser advertiser = adapter.getBluetoothLeAdvertiser();
            if (advertiser != null) {
                advertiser.stopAdvertising(advertising);
            }
            last.close();
        } catch (RuntimeException e) {
            Log.d("WrappyLink", "Bluetooth is already off: " + e);
        }
    }

    private final AdvertiseCallback advertising = new AdvertiseCallback() {
        @Override
        public void onStartFailure(int error) {
            Log.w("WrappyLink", "Could not advertise by Bluetooth: " + error);
        }
    };

    private boolean receive(Client client) {
        byte[] number = client.number;
        byte[] data = client.request;
        client.number = null; // used once
        client.request = new byte[0];
        BluetoothRequest request = BluetoothRequest.parse(data);
        try {
            if (number == null || request == null || !Identity.trusts(context, request.mac)
                    || !request.isSigned(number, Identity.fingerprint())) {
                Log.w("WrappyLink", "Request refused by Bluetooth");
                return false;
            }
        } catch (GeneralSecurityException e) {
            Log.w("WrappyLink", "Could not check a request", e);
            return false;
        }
        client.accepted = request.on;
        handler.post(() -> hotspot.set(request.on));
        return true;
    }

    /** It is called by the threads of Bluetooth. */
    private final class Callback extends BluetoothGattServerCallback {
        @Override
        public void onServiceAdded(int status, BluetoothGattService service) {
            handler.post(() -> {
                try {
                    advertise();
                } catch (RuntimeException e) { // turned off or refused meanwhile
                    Log.w("WrappyLink", "Could not advertise by Bluetooth", e);
                }
            });
        }

        @Override
        public void onConnectionStateChange(BluetoothDevice device, int status, int state) {
            synchronized (clients) {
                if (state != BluetoothProfile.STATE_CONNECTED) {
                    clients.remove(device.getAddress());
                } else if (clients.size() < MAX_CLIENTS) {
                    clients.put(device.getAddress(), new Client());
                }
            }
        }

        @Override
        public void onCharacteristicReadRequest(BluetoothDevice device, int id, int offset,
                                                BluetoothGattCharacteristic characteristic) {
            byte[] value = null;
            synchronized (clients) {
                Client client = clients.get(device.getAddress());
                if (client != null && characteristic.getUuid().equals(NUMBER)) {
                    if (offset == 0 || client.number == null) {
                        client.number = new byte[16];
                        new SecureRandom().nextBytes(client.number);
                    }
                    value = client.number;
                } else if (client != null && characteristic.getUuid().equals(ANSWER) && client.accepted != null) {
                    value = new byte[]{(byte) (hotspot.needsTap(client.accepted) ? 1 : 0)};
                }
            }
            if (value == null || offset > value.length) {
                respond(device, id, REFUSED, offset, null);
            } else {
                respond(device, id, BluetoothGatt.GATT_SUCCESS, offset, Arrays.copyOfRange(value, offset, value.length));
            }
        }

        @Override
        public void onCharacteristicWriteRequest(BluetoothDevice device, int id,
                                                 BluetoothGattCharacteristic characteristic, boolean prepared,
                                                 boolean reply, int offset, byte[] value) {
            boolean ok = false;
            synchronized (clients) {
                Client client = clients.get(device.getAddress());
                if (client != null && characteristic.getUuid().equals(REQUEST)
                        && offset == (prepared ? client.request.length : 0) && offset + value.length <= MAX_REQUEST) {
                    byte[] request = Arrays.copyOf(client.request, offset + value.length);
                    System.arraycopy(value, 0, request, offset, value.length);
                    client.request = request;
                    ok = prepared || receive(client);
                }
            }
            if (reply) {
                // a part is repeated to the Mac, which checks it
                respond(device, id, ok ? BluetoothGatt.GATT_SUCCESS : REFUSED, offset, prepared ? value : null);
            }
        }

        @Override
        public void onExecuteWrite(BluetoothDevice device, int id, boolean execute) {
            boolean ok = false;
            synchronized (clients) {
                Client client = clients.get(device.getAddress());
                if (client != null && execute) {
                    ok = receive(client);
                } else if (client != null) {
                    client.request = new byte[0];
                    ok = true;
                }
            }
            respond(device, id, ok ? BluetoothGatt.GATT_SUCCESS : REFUSED, 0, null);
        }

        private void respond(BluetoothDevice device, int id, int status, int offset, byte[] value) {
            BluetoothGattServer current = server;
            try {
                if (current != null) {
                    current.sendResponse(device, id, status, offset, value);
                }
            } catch (RuntimeException e) {
                Log.d("WrappyLink", "Bluetooth connection closed: " + e);
            }
        }
    }
}

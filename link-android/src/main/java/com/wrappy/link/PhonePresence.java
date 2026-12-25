package com.wrappy.link;

import android.annotation.SuppressLint;
import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothManager;
import android.bluetooth.le.AdvertiseCallback;
import android.bluetooth.le.AdvertiseData;
import android.bluetooth.le.AdvertiseSettings;
import android.bluetooth.le.BluetoothLeAdvertiser;
import android.content.Context;
import android.hardware.Sensor;
import android.hardware.SensorEvent;
import android.hardware.SensorEventListener;
import android.hardware.SensorManager;
import android.os.ParcelUuid;
import android.os.SystemClock;

import org.json.JSONObject;

import java.util.UUID;
import java.util.function.Consumer;

/** The phone's tilt and an optional, temporary Bluetooth signal for paired Macs. Runs on the main thread. */
final class PhonePresence implements SensorEventListener {
    private final Context context;
    private final SensorManager sensors;
    private final Consumer<JSONObject> onPose;
    private final Consumer<JSONObject> onNearby;
    private final float[] rotation = new float[9];
    private boolean moving;
    private long last, lastGravity;
    private float x, y, z, sentX, sentY, sentZ;
    private Double restHeading, heading, sentHeading;
    private double flatHeadingOffset;
    private BluetoothLeAdvertiser advertiser;
    private AdvertiseCallback advertising;
    private JSONObject nearby;

    PhonePresence(Context context, Consumer<JSONObject> pose, Consumer<JSONObject> nearby) {
        this.context = context;
        sensors = context.getSystemService(SensorManager.class);
        onPose = pose;
        onNearby = nearby;
    }

    void motion(boolean enabled) {
        if (enabled == moving) {
            return;
        }
        moving = enabled;
        last = lastGravity = 0;
        flatHeadingOffset = 0;
        restHeading = heading = sentHeading = null;
        if (!enabled) {
            sensors.unregisterListener(this);
            return;
        }
        Sensor gravity = sensors.getDefaultSensor(Sensor.TYPE_GRAVITY);
        Sensor sensor = gravity != null ? gravity : sensors.getDefaultSensor(Sensor.TYPE_ACCELEROMETER);
        if (sensor != null) {
            sensors.registerListener(this, sensor, 40_000);
        }
        Sensor gameRotation = sensors.getDefaultSensor(Sensor.TYPE_GAME_ROTATION_VECTOR);
        Sensor orientation = gameRotation != null ? gameRotation : sensors.getDefaultSensor(Sensor.TYPE_ROTATION_VECTOR);
        if (orientation == null) {
            orientation = sensors.getDefaultSensor(Sensor.TYPE_GEOMAGNETIC_ROTATION_VECTOR);
        }
        if (orientation != null) {
            sensors.registerListener(this, orientation, 50_000);
        }
    }

    @Override
    public void onSensorChanged(SensorEvent event) {
        if (!moving) {
            return;
        }
        int type = event.sensor.getType();
        if (type == Sensor.TYPE_GAME_ROTATION_VECTOR || type == Sensor.TYPE_ROTATION_VECTOR
                || type == Sensor.TYPE_GEOMAGNETIC_ROTATION_VECTOR) {
            SensorManager.getRotationMatrixFromVector(rotation, event.values);
            updateHeading();
            return;
        }
        long now = SystemClock.uptimeMillis();
        double delay = type == Sensor.TYPE_GRAVITY ? 0.04 : 0.12;
        float blend = lastGravity == 0 ? 1 : (float) -Math.expm1(-(event.timestamp - lastGravity) * 1e-9 / delay);
        lastGravity = event.timestamp;
        x += (axis(event.values[0]) - x) * blend;
        y += (axis(event.values[1]) - y) * blend;
        z += (axis(event.values[2]) - z) * blend;
        long elapsed = now - last;
        double turn = Math.abs(Math.IEEEremainder(
                (heading == null ? 0 : heading) - (sentHeading == null ? 0 : sentHeading), 2 * Math.PI));
        double moved = Math.abs(sentX - x) + Math.abs(sentY - y) + Math.abs(sentZ - z);
        if (last != 0 && (elapsed < 60 || elapsed < 850 && moved + turn < 0.018)) {
            return;
        }
        sentX = x;
        sentY = y;
        sentZ = z;
        sentHeading = heading;
        last = now;
        onPose.accept(Json.of("type", "phone-pose", "x", (double) x, "y", (double) y, "z", (double) z,
                "headingRadians", heading, "heading", heading == null ? null : Math.sin(heading)));
    }

    private void updateHeading() {
        // Remove the phone's roll from its horizontal bearing so a sideways lean cannot become a turn.
        double upX = rotation[6], upY = rotation[7];
        double right = Math.atan2(rotation[0], rotation[3]);
        double current;
        if (Math.hypot(upX, upY) > 0.22) {
            current = Math.atan2(rotation[0] * upY - rotation[1] * upX,
                    rotation[3] * upY - rotation[4] * upX);
            if (Math.hypot(rotation[0], rotation[3]) > 0.4) {
                flatHeadingOffset = current - right;
            }
        } else {
            // When laid almost flat, keep the last reliable roll and read turns from the right edge.
            current = right + flatHeadingOffset;
        }
        if (restHeading == null) {
            restHeading = current;
        }
        heading = Math.IEEEremainder(current - restHeading, 2 * Math.PI);
    }

    private static float axis(float gravity) {
        return Math.max(-1, Math.min(1, gravity / SensorManager.GRAVITY_EARTH));
    }

    @Override
    public void onAccuracyChanged(Sensor sensor, int accuracy) { }

    /** Start on request. The temporary service UUID is sent through the existing paired connection. */
    @SuppressLint("MissingPermission")
    void startNearby() {
        nearby = null;
        try {
            BluetoothManager manager = context.getSystemService(BluetoothManager.class);
            BluetoothAdapter adapter = manager == null ? null : manager.getAdapter();
            if (adapter == null || !Bluetooth.isAllowed(context) || !adapter.isEnabled()
                    || (advertiser = adapter.getBluetoothLeAdvertiser()) == null) {
                reportNearby(null);
                return;
            }
            UUID uuid = UUID.randomUUID();
            advertising = new AdvertiseCallback() {
                @Override
                public void onStartSuccess(AdvertiseSettings settings) {
                    if (advertising == this) {
                        reportNearby(uuid);
                    }
                }

                @Override
                public void onStartFailure(int error) {
                    if (advertising == this) {
                        stopNearby();
                        reportNearby(null);
                    }
                }
            };
            AdvertiseSettings settings = new AdvertiseSettings.Builder().setConnectable(false)
                    .setAdvertiseMode(AdvertiseSettings.ADVERTISE_MODE_BALANCED).build();
            AdvertiseData data = new AdvertiseData.Builder().addServiceUuid(new ParcelUuid(uuid)).build();
            advertiser.startAdvertising(settings, data, advertising);
        } catch (RuntimeException e) {
            stopNearby();
            reportNearby(null);
        }
    }

    JSONObject nearby() {
        return nearby;
    }

    private void reportNearby(UUID uuid) {
        nearby = Json.of("type", "phone-nearby", "service", uuid == null ? null : uuid.toString());
        onNearby.accept(nearby);
    }

    @SuppressLint("MissingPermission")
    void stopNearby() {
        AdvertiseCallback previous = advertising;
        advertising = null;
        nearby = null;
        if (previous != null && advertiser != null) {
            try {
                advertiser.stopAdvertising(previous);
            } catch (RuntimeException ignored) {
                // Bluetooth or its permission was turned off.
            }
        }
        advertiser = null;
    }
}

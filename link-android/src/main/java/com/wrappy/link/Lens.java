package com.wrappy.link;

import android.hardware.camera2.CameraAccessException;
import android.hardware.camera2.CameraCharacteristics;
import android.hardware.camera2.CameraManager;
import android.os.Build;
import android.util.Range;
import android.util.Rational;
import android.util.SizeF;

import org.json.JSONArray;
import org.json.JSONObject;

import java.util.ArrayList;
import java.util.List;

/** A camera of the phone, as Android gives it to the apps: some phones hide the additional ones. */
final class Lens {
    final String id;
    final boolean front;
    final CameraCharacteristics about;
    String name;
    private final double angle; // horizontal, in degrees, or 0 if it is unknown

    private Lens(String id, CameraCharacteristics about) {
        this.id = id;
        this.about = about;
        Integer facing = about.get(CameraCharacteristics.LENS_FACING);
        front = facing != null && facing == CameraCharacteristics.LENS_FACING_FRONT;
        float[] focal = about.get(CameraCharacteristics.LENS_INFO_AVAILABLE_FOCAL_LENGTHS);
        SizeF sensor = about.get(CameraCharacteristics.SENSOR_INFO_PHYSICAL_SIZE);
        angle = focal == null || focal.length == 0 || sensor == null ? 0 : angle(focal[0], sensor.getWidth());
    }

    /** The main one is the first of each side. */
    static List<Lens> all(CameraManager cameras) throws CameraAccessException {
        List<Lens> lenses = new ArrayList<>();
        for (String id : cameras.getCameraIdList()) {
            Lens lens = new Lens(id, cameras.getCameraCharacteristics(id));
            Lens main = null;
            int number = 1;
            for (Lens other : lenses) {
                if (other.front == lens.front) {
                    main = main == null ? other : main;
                    ++number;
                }
            }
            lens.name = name(lens.front, number, lens.angle, main == null ? 0 : main.angle);
            lenses.add(lens);
        }
        return lenses;
    }

    static double angle(double focal, double width) {
        return Math.toDegrees(2 * Math.atan(width / (2 * focal)));
    }

    static String name(boolean front, int number, double angle, double main) {
        String side = front ? "Front" : "Back";
        if (number == 1) {
            return side;
        }
        if (angle > 0 && main > 0 && angle > main * 1.2) {
            return side + ", wide";
        }
        if (angle > 0 && main > 0 && angle < main * 0.75) {
            return side + ", close";
        }
        return side + " " + number;
    }

    /** The rotation which shows the picture upright, when the phone is held at this angle. */
    static int rotation(int sensor, int held, boolean front) {
        return (front ? sensor - held + 360 : sensor + held) % 360;
    }

    float maxZoom() {
        Range<Float> range = Build.VERSION.SDK_INT < 30 ? null
                : about.get(CameraCharacteristics.CONTROL_ZOOM_RATIO_RANGE);
        return range == null ? 1 : Math.min(8, range.getUpper()); // more is only blur
    }

    boolean hasLight() {
        return Boolean.TRUE.equals(about.get(CameraCharacteristics.FLASH_INFO_AVAILABLE));
    }

    /** From -1 (the darkest) to 1, in the steps of this camera. */
    int exposure(double value) {
        Range<Integer> range = about.get(CameraCharacteristics.CONTROL_AE_COMPENSATION_RANGE);
        Rational step = about.get(CameraCharacteristics.CONTROL_AE_COMPENSATION_STEP);
        if (range == null || step == null || step.floatValue() <= 0) {
            return 0;
        }
        // two stops are enough for a face
        return range.clamp((int) Math.round(Math.max(-1, Math.min(1, value)) * 2 / step.floatValue()));
    }

    JSONObject toJson() {
        return Json.of("id", id, "name", name, "front", front, "zoom", (double) maxZoom(), "light", hasLight());
    }

    static JSONArray toJson(List<Lens> lenses) {
        JSONArray list = new JSONArray();
        for (Lens lens : lenses) {
            list.put(lens.toJson());
        }
        return list;
    }
}

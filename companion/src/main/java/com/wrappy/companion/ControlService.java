package com.wrappy.companion;

import android.accessibilityservice.AccessibilityService;
import android.accessibilityservice.GestureDescription;
import android.graphics.Path;
import android.util.DisplayMetrics;
import android.view.accessibility.AccessibilityEvent;

/** Gesture entry point for a future, authenticated companion session. */
public final class ControlService extends AccessibilityService {
    private static volatile ControlService active;

    @Override
    protected void onServiceConnected() {
        active = this;
    }

    @Override
    public void onAccessibilityEvent(AccessibilityEvent event) {
        // This service does not read window contents or collect events.
    }

    @Override
    public void onInterrupt() {
    }

    @Override
    public void onDestroy() {
        if (active == this) {
            active = null;
        }
        super.onDestroy();
    }

    static boolean performGesture(float x1, float y1, float x2, float y2,
                                  long durationMs) {
        ControlService service = active;
        if (service == null) {
            return false;
        }
        DisplayMetrics metrics = service.getResources().getDisplayMetrics();
        if (!GestureValidation.valid(x1, y1, x2, y2, durationMs,
                                     metrics.widthPixels, metrics.heightPixels)) {
            return false;
        }
        Path path = new Path();
        path.moveTo(x1, y1);
        path.lineTo(x2, y2);
        GestureDescription gesture = new GestureDescription.Builder()
                .addStroke(new GestureDescription.StrokeDescription(path, 0, durationMs))
                .build();
        return service.dispatchGesture(gesture, null, null);
    }

    static boolean performGesture(TouchGestureAccumulator.Gesture gesture) {
        ControlService service = active;
        if (service == null || gesture == null || gesture.points.size() < 2) {
            return false;
        }
        DisplayMetrics metrics = service.getResources().getDisplayMetrics();
        Path path = new Path();
        for (int i = 0; i < gesture.points.size(); ++i) {
            TouchGestureAccumulator.Point point = gesture.points.get(i);
            if (!GestureValidation.valid(point.x, point.y, point.x, point.y,
                    gesture.durationMs, metrics.widthPixels, metrics.heightPixels)) {
                return false;
            }
            if (i == 0) {
                path.moveTo(point.x, point.y);
            } else {
                path.lineTo(point.x, point.y);
            }
        }
        GestureDescription description = new GestureDescription.Builder()
                .addStroke(new GestureDescription.StrokeDescription(path, 0, gesture.durationMs))
                .build();
        return service.dispatchGesture(description, null, null);
    }
}

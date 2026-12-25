package com.wrappy.companion;

import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

/** Converts a single pointer's bounded touch sequence into a screen gesture. */
final class TouchGestureAccumulator {
    private static final int MAX_POINTS = 512;
    private static final long MAX_DURATION_MS = 10000;
    static final class Point {
        final float x;
        final float y;
        Point(float x, float y) { this.x = x; this.y = y; }
    }
    static final class Gesture {
        final List<Point> points;
        final long durationMs;
        Gesture(List<Point> points, long durationMs) {
            this.points = Collections.unmodifiableList(new ArrayList<>(points));
            this.durationMs = durationMs;
        }
    }
    private final List<Point> points = new ArrayList<>();
    private long pointerId;
    private long startedAt;
    private int frameWidth;
    private int frameHeight;
    private int screenWidth;
    private int screenHeight;

    Gesture accept(TouchMessage event, long now, int width, int height) {
        if (width <= 0 || height <= 0 || now < 0) {
            reset();
            return null;
        }
        if (event.action == TouchMessage.DOWN) {
            reset();
            pointerId = event.pointerId;
            startedAt = now;
            frameWidth = event.frameWidth;
            frameHeight = event.frameHeight;
            screenWidth = width;
            screenHeight = height;
            add(event);
            return null;
        }
        if (points.isEmpty() || event.pointerId != pointerId || event.frameWidth != frameWidth
                || event.frameHeight != frameHeight || width != screenWidth || height != screenHeight
                || now < startedAt || now - startedAt > MAX_DURATION_MS || event.action == TouchMessage.CANCEL) {
            reset();
            return null;
        }
        if (event.action == TouchMessage.MOVE) {
            if (points.size() >= MAX_POINTS - 1) {
                reset();
            } else {
                add(event);
            }
            return null;
        }
        if (event.action == TouchMessage.UP) {
            add(event);
            Gesture gesture = new Gesture(points, Math.max(1, now - startedAt));
            reset();
            return gesture;
        }
        reset();
        return null;
    }

    private void add(TouchMessage event) {
        // Map to the valid pixel range even when source and screen sizes differ.
        float x = (float) event.x * screenWidth / frameWidth;
        float y = (float) event.y * screenHeight / frameHeight;
        points.add(new Point(Math.min(x, screenWidth - 1), Math.min(y, screenHeight - 1)));
    }

    void reset() { points.clear(); }
}

package com.wrappy.companion;

/** Reject malformed or out-of-bounds coordinates before dispatching input. */
final class GestureValidation {
    private GestureValidation() { }

    static boolean valid(float x1, float y1, float x2, float y2, long durationMs,
                         int width, int height) {
        return width > 0 && height > 0 && durationMs >= 1 && durationMs <= 60000
                && inside(x1, y1, width, height) && inside(x2, y2, width, height);
    }

    private static boolean inside(float x, float y, int width, int height) {
        return Float.isFinite(x) && Float.isFinite(y)
                && x >= 0 && y >= 0 && x < width && y < height;
    }
}

package com.wrappy.link;

import android.view.MotionEvent;

import java.nio.ByteBuffer;

/** The pen of a tablet, which draws on the Mac when it shows its display (see DisplayActivity). */
final class Pen {
    static final int SIZE = 17; // the one of all the answers of the display
    static final int DOWN = 1;
    static final int ERASER = 2;
    static final int BUTTON = 4;
    static final int SECOND_BUTTON = 8;

    // some Samsung devices have their own actions while the button of the S Pen is pressed
    private static final int SAMSUNG_DOWN = 211;
    private static final int SAMSUNG_UP = 212;
    private static final int SAMSUNG_MOVE = 213;
    private static final int SAMSUNG_CANCEL = 214;

    private Pen() {
    }

    /** The messages for this event, from the oldest position, or null if it is not from a pen. */
    static byte[] read(MotionEvent event, int width, int height) {
        int index = find(event);
        if (index < 0 || width <= 0 || height <= 0) {
            return null; // the fingers and the palm never draw
        }
        boolean down;
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN:
            case MotionEvent.ACTION_MOVE:
            case SAMSUNG_DOWN:
            case SAMSUNG_MOVE:
                down = true;
                break;
            case MotionEvent.ACTION_POINTER_UP:
                down = event.getActionIndex() != index;
                break;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_CANCEL:
            case MotionEvent.ACTION_HOVER_ENTER:
            case MotionEvent.ACTION_HOVER_MOVE:
            case SAMSUNG_UP:
            case SAMSUNG_CANCEL:
                down = false;
                break;
            default:
                // it also stops hovering when it touches the screen, and a button is in the next event
                return new byte[0];
        }
        int state = (down ? DOWN : 0)
                | (event.getToolType(index) == MotionEvent.TOOL_TYPE_ERASER ? ERASER : 0)
                | (event.isButtonPressed(MotionEvent.BUTTON_STYLUS_PRIMARY) ? BUTTON : 0)
                | (event.isButtonPressed(MotionEvent.BUTTON_STYLUS_SECONDARY) ? SECOND_BUTTON : 0);
        int history = event.getHistorySize();
        ByteBuffer messages = ByteBuffer.allocate((history + 1) * SIZE);
        for (int i = 0; i < history; ++i) {
            messages.put(message(state, event.getHistoricalX(index, i) / width, event.getHistoricalY(index, i) / height,
                    event.getHistoricalPressure(index, i),
                    event.getHistoricalAxisValue(MotionEvent.AXIS_TILT, index, i),
                    event.getHistoricalOrientation(index, i)));
        }
        messages.put(message(state, event.getX(index) / width, event.getY(index) / height, event.getPressure(index),
                event.getAxisValue(MotionEvent.AXIS_TILT, index), event.getOrientation(index)));
        return messages.array();
    }

    private static int find(MotionEvent event) {
        for (int i = 0; i < event.getPointerCount(); ++i) {
            int tool = event.getToolType(i);
            if (tool == MotionEvent.TOOL_TYPE_STYLUS || tool == MotionEvent.TOOL_TYPE_ERASER) {
                return i;
            }
        }
        return -1;
    }

    /**
     * One position: x and y from 0 to 1, the tilt from the vertical and the orientation in radians.
     *
     * The orientation is the direction of the tip: 0 to the top of the screen, pi/2 to the right. The Mac wants
     * the angles of the pen itself, to the right and to the bottom.
     */
    static byte[] message(int state, float x, float y, float pressure, float tilt, float orientation) {
        double side = Math.sin(tilt);
        double up = Math.cos(tilt);
        return ByteBuffer.allocate(SIZE).put((byte) 4).put((byte) state)
                .putShort(part(x)).putShort(part(y)).putShort((state & DOWN) != 0 ? part(pressure) : 0)
                .put((byte) Math.round(Math.toDegrees(Math.atan2(-Math.sin(orientation) * side, up))))
                .put((byte) Math.round(Math.toDegrees(Math.atan2(Math.cos(orientation) * side, up))))
                .array();
    }

    private static short part(float value) {
        return (short) Math.round(Math.max(0, Math.min(1, value)) * 0xffff);
    }
}

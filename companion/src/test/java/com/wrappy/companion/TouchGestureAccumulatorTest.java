package com.wrappy.companion;

import org.junit.Test;
import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.DataOutputStream;
import java.io.IOException;
import static org.junit.Assert.*;

public class TouchGestureAccumulatorTest {
    private static TouchMessage message(int action, long id, int x, int y, int w, int h) throws Exception {
        ByteArrayOutputStream bytes = new ByteArrayOutputStream();
        DataOutputStream out = new DataOutputStream(bytes);
        out.writeByte(2); out.writeByte(action); out.writeLong(id);
        out.writeInt(x); out.writeInt(y); out.writeShort(w); out.writeShort(h);
        out.writeShort(0xffff); out.writeInt(0); out.writeInt(1);
        assertEquals(32, bytes.size());
        return TouchMessage.read(new ByteArrayInputStream(bytes.toByteArray()));
    }

    @Test public void convertsTouchStreamToBoundedScreenGesture() throws Exception {
        TouchGestureAccumulator accumulator = new TouchGestureAccumulator();
        assertNull(accumulator.accept(message(0, -1, 10, 20, 100, 200), 100, 1000, 2000));
        assertNull(accumulator.accept(message(2, -1, 40, 70, 100, 200), 150, 1000, 2000));
        TouchGestureAccumulator.Gesture result = accumulator.accept(message(1, -1, 99, 199, 100, 200), 300, 1000, 2000);
        assertNotNull(result);
        assertEquals(200, result.durationMs);
        assertEquals(3, result.points.size());
        assertEquals(100, result.points.get(0).x, 0.01);
        assertEquals(700, result.points.get(1).y, 0.01);
        assertEquals(990, result.points.get(2).x, 0.01);
        assertNull(accumulator.accept(message(1, -1, 99, 199, 100, 200), 301, 1000, 2000));
    }

    @Test public void cancelsOnPointerResizeAndExcessDuration() throws Exception {
        TouchGestureAccumulator a = new TouchGestureAccumulator();
        a.accept(message(0, 1, 1, 1, 100, 200), 100, 100, 200);
        assertNull(a.accept(message(1, 2, 1, 1, 100, 200), 200, 100, 200));
        a.accept(message(0, 1, 1, 1, 100, 200), 100, 100, 200);
        assertNull(a.accept(message(1, 1, 1, 1, 100, 200), 200, 200, 100));
        a.accept(message(0, 1, 1, 1, 100, 200), 100, 100, 200);
        assertNull(a.accept(message(1, 1, 1, 1, 100, 200), 10101, 100, 200));
        a.accept(message(0, 1, 1, 1, 100, 200), 100, 100, 200);
        assertNull(a.accept(message(3, 1, 1, 1, 100, 200), 200, 100, 200));
    }

    @Test(expected = IOException.class)
    public void rejectsOutOfBoundsTouch() throws Exception {
        message(0, 1, 100, 0, 100, 200);
    }

    @Test(expected = IOException.class)
    public void rejectsTruncatedMessage() throws Exception {
        TouchMessage.read(new ByteArrayInputStream(new byte[] {2, 0, 0}));
    }

    @Test(expected = IOException.class)
    public void rejectsUnsupportedControlMessage() throws Exception {
        TouchMessage.read(new ByteArrayInputStream(new byte[] {1}));
    }
}

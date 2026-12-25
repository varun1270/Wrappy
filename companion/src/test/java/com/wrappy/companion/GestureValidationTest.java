package com.wrappy.companion;

import org.junit.Test;
import static org.junit.Assert.*;

public class GestureValidationTest {
    @Test public void acceptsValidTapAndSwipe() {
        assertTrue(GestureValidation.valid(0, 0, 0, 0, 50, 1080, 2400));
        assertTrue(GestureValidation.valid(5, 10, 1079, 2399, 300, 1080, 2400));
    }
    @Test public void rejectsMalformedOrOutOfBoundsInput() {
        assertFalse(GestureValidation.valid(Float.NaN, 0, 1, 1, 1, 100, 200));
        assertFalse(GestureValidation.valid(0, 0, 100, 1, 1, 100, 200));
        assertFalse(GestureValidation.valid(0, 0, 1, -1, 1, 100, 200));
        assertFalse(GestureValidation.valid(0, 0, 1, 1, 0, 100, 200));
        assertFalse(GestureValidation.valid(0, 0, 1, 1, 60001, 100, 200));
        assertFalse(GestureValidation.valid(0, 0, 1, 1, 1, 0, 200));
    }
}

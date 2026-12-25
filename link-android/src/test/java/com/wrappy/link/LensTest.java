package com.wrappy.link;

import static org.junit.Assert.assertEquals;

import org.junit.Test;

public class LensTest {
    @Test
    public void namesFollowTheAngle() {
        double main = Lens.angle(4.7, 6.4);
        assertEquals(68, main, 1);
        assertEquals("Back", Lens.name(false, 1, main, 0));
        assertEquals("Front", Lens.name(true, 1, 80, 0));
        assertEquals("Back, wide", Lens.name(false, 2, 105, main));
        assertEquals("Back, close", Lens.name(false, 3, 30, main));
        assertEquals("Back 2", Lens.name(false, 2, 70, main));
        assertEquals("Back 2", Lens.name(false, 2, 0, main)); // unknown
    }

    @Test
    public void thePictureIsUpright() {
        // the usual sensors: 90 at the back, 270 at the front
        assertEquals(90, Lens.rotation(90, 0, false));
        assertEquals(270, Lens.rotation(270, 0, true));
        assertEquals(180, Lens.rotation(90, 90, false));
        assertEquals(180, Lens.rotation(270, 90, true));
        assertEquals(0, Lens.rotation(90, 270, false));
        assertEquals(0, Lens.rotation(270, 270, true));
    }
}

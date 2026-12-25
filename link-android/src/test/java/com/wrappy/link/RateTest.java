package com.wrappy.link;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import org.junit.Test;

public class RateTest {
    @Test
    public void followsTheNetwork() {
        Rate rate = new Rate(8_000_000);
        assertFalse(rate.update(false, 5_000_000)); // already the highest
        assertTrue(rate.update(true, 6_000_000));
        assertEquals(4_000_000, rate.get());
        assertFalse(rate.update(true, 6_100_000)); // too early to know
        assertTrue(rate.update(true, 6_600_000));
        assertTrue(rate.update(true, 7_200_000));
        assertEquals(1_500_000, rate.get());
        assertFalse(rate.update(true, 9_000_000)); // the lowest
        assertFalse(rate.update(false, 10_000_000));
        long time = 11_100_000;
        int steps = 0;
        for (; rate.get() < 8_000_000; time += 33_333) {
            steps += rate.update(false, time) ? 1 : 0;
        }
        assertEquals(8, steps); // slowly
    }
}

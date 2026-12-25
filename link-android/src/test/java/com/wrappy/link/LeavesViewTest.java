package com.wrappy.link;

import static org.junit.Assert.assertEquals;

import org.junit.Test;

public class LeavesViewTest {
    @Test
    public void changingTheSpeedDoesNotMakeTheWavesJump() {
        float frame = 1 / 60f;
        float phase = 0;
        for (int i = 0; i < 60 * 600; ++i) { // the load of the Mac changes at each frame, for 10 minutes
            float next = LeavesView.advance(phase, i % 2 == 0 ? 1.15f : 1.6f, frame);
            assertEquals(phase, next, 1.7f * frame);
            phase = next;
        }
    }
}

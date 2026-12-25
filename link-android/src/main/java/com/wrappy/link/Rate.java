package com.wrappy.link;

/** The bits per second of a video, which follow what the network can carry. */
final class Rate {
    private static final int LOWEST = 1_500_000;
    private static final long PAUSE = 2_000_000; // us without a problem before more is tried

    private final int highest;
    private int value;
    private long changed;

    Rate(int highest) {
        this.highest = highest;
        value = highest;
    }

    int get() {
        return value;
    }

    /** At this time in us, the network was late or not: return whether the value has changed. */
    boolean update(boolean late, long time) {
        int wanted = value;
        if (late) {
            if (value == highest || time - changed > 500_000) { // it needs a moment to have an effect
                wanted = Math.max(LOWEST, value / 2);
                changed = time;
            }
        } else if (time - changed > PAUSE) {
            wanted = Math.min(highest, value + value / 4);
            changed = time;
        }
        boolean different = wanted != value;
        value = wanted;
        return different;
    }
}

package com.wrappy.link;

import static org.junit.Assert.assertEquals;

import org.junit.Test;

public class BatteryViewTest {
    @Test
    public void formatsDurationsCompactly() {
        assertEquals("", BatteryView.formatMinutes(-1));
        assertEquals("", BatteryView.formatMinutes(0));
        assertEquals("42m", BatteryView.formatMinutes(42));
        assertEquals("1h", BatteryView.formatMinutes(60));
        assertEquals("1h 42m", BatteryView.formatMinutes(102));
    }

    @Test
    public void buildsInlineStatusLabels() {
        assertEquals("Charging · 38m", BatteryView.statusLabel(64, true, true, 38));
        assertEquals("Charging · 1h 12m", BatteryView.statusLabel(50, true, true, 72));
        assertEquals("Charging", BatteryView.statusLabel(50, true, true, -1));
        assertEquals("Fully charged", BatteryView.statusLabel(100, true, false, -1));
        assertEquals("Plugged in", BatteryView.statusLabel(80, true, false, 45));
        assertEquals("1h 42m left", BatteryView.statusLabel(68, false, false, 102));
        assertEquals("Low battery", BatteryView.statusLabel(18, false, false, -1));
        assertEquals("Mac battery", BatteryView.statusLabel(75, false, false, -1));
        assertEquals("20m left", BatteryView.statusLabel(-5, false, true, 20));
    }

    @Test
    public void normalizesAccessibilityDescriptions() {
        assertEquals("Mac battery, 84%, charging, about 38 minutes until full",
                BatteryView.accessibilityText(84, true, true, 38));
        assertEquals("Mac battery, 100%, fully charged",
                BatteryView.accessibilityText(120, true, false, -1));
        assertEquals("Mac battery, 18%, low battery, about 1 hour 1 minute left",
                BatteryView.accessibilityText(18, false, false, 61));
    }
}

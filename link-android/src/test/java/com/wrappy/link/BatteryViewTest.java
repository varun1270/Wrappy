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

    @Test
    public void computesHealthHeatAndTransferFormatting() {
        assertEquals(0f, BatteryView.healthHeat(0.30f, 0), 0.001f);
        assertEquals(0.333f, BatteryView.healthHeat(0.65f, 0), 0.01f);
        assertEquals(0.667f, BatteryView.healthHeat(0.20f, 2), 0.01f);
        assertEquals(1f, BatteryView.healthHeat(0.99f, 3), 0.001f);

        assertEquals("", BatteryView.formatSpeed(0));
        assertEquals("640 KB/s", BatteryView.formatSpeed(640_000));
        assertEquals("2.4 MB/s", BatteryView.formatSpeed(2_400_000));
        assertEquals("18 MB/s", BatteryView.formatSpeed(18_200_000));

        assertEquals("Sending · 12 MB/s", BatteryView.transferCaption(
                new LinkService.TransferSnapshot(1, "video.mp4", true, 50, 100, 12_000_000, false, false, 0)));
        assertEquals("Saved", BatteryView.transferCaption(
                new LinkService.TransferSnapshot(2, "photo.jpg", false, 100, 100, 0, true, false, 0)));
        assertEquals("Failed", BatteryView.transferCaption(
                new LinkService.TransferSnapshot(3, "a.zip", true, 20, 100, 0, true, true, 0)));
    }
}

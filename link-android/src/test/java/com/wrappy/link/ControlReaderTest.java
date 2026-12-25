package com.wrappy.link;

import static org.junit.Assert.*;

import org.junit.Test;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.DataOutputStream;
import java.io.EOFException;
import java.io.IOException;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/** The messages must be the ones of app/tests/test_control_msg_serialize.c. */
public class ControlReaderTest {
    private static List<String> read(byte[] data) throws IOException {
        List<String> events = new ArrayList<>();
        ControlReader.run(new ByteArrayInputStream(data), new ControlReader.Listener() {
            @Override
            public void onKey(boolean down, int keycode, int meta) {
                events.add("key " + down + " " + keycode + " " + meta);
            }

            @Override
            public void onText(String text) {
                events.add("text " + text);
            }

            @Override
            public void onTouch(int action, long pointer, float x, float y) {
                events.add(String.format(Locale.ROOT, "touch %d %d %.2f %.2f", action, pointer, x, y));
            }

            @Override
            public void onScroll(float x, float y, float horizontal, float vertical) {
                events.add(String.format(Locale.ROOT, "scroll %.2f %.2f %.1f %.1f", x, y, horizontal, vertical));
            }

            @Override
            public void onBack(boolean down) {
                events.add("back " + down);
            }

            @Override
            public void onNotifications(boolean settings) {
                events.add("notifications " + settings);
            }

            @Override
            public void onCollapse() {
                events.add("collapse");
            }

            @Override
            public void onCopy(boolean cut) {
                events.add("copy " + cut);
            }

            @Override
            public void onPaste(long sequence, String text, boolean paste) {
                events.add("paste " + sequence + " " + text + " " + paste);
            }

            @Override
            public void onStartApp(String name) {
                events.add("start " + name);
            }

            @Override
            public void onResetVideo() {
                events.add("reset");
            }
        });
        return events;
    }

    @Test
    public void readsEveryMessage() throws IOException {
        ByteArrayOutputStream bytes = new ByteArrayOutputStream();
        DataOutputStream out = new DataOutputStream(bytes);
        out.write(new byte[]{0, 1, 0, 0, 0, 66, 0, 0, 0, 5, 0, 0, 0, 65});
        out.write(new byte[]{1, 0, 0, 0, 2, 'h', 'i'});
        out.writeByte(2);
        out.writeByte(0);
        out.writeLong(-1);
        out.writeInt(270);
        out.writeInt(600);
        out.writeShort(1080);
        out.writeShort(2400);
        out.write(new byte[]{-1, -1, 0, 0, 0, 1, 0, 0, 0, 1});
        out.writeByte(3);
        out.writeInt(540);
        out.writeInt(1200);
        out.writeShort(1080);
        out.writeShort(2400);
        out.writeShort(0x0800);
        out.writeShort(-0x0800);
        out.writeInt(1);
        out.write(new byte[]{4, 1, 5, 6, 7, 8, 0, 8, 1});
        out.writeByte(9);
        out.writeLong(42);
        out.writeByte(1);
        out.writeInt(3);
        out.writeBytes("abc");
        out.write(new byte[]{10, 1, 11});
        out.write(new byte[]{12, 0, 1, 0, 2, 0, 3, 2, 'm', 'n', 0, 3, 9, 9, 9});
        out.write(new byte[]{13, 0, 1, 0, 2, 9, 9, 14, 0, 1, 15});
        out.write(new byte[]{16, 1, 'x', 17, 18, 1, 19, 20, 21, 0, 1, 0, 2});
        out.write(new byte[]{22, 0, 0, 0, 1, '/'});
        assertEquals(List.of("key false 66 65", "text hi", "touch 0 -1 0.25 0.25",
                "scroll 0.50 0.50 1.0 -1.0", "back false", "notifications false", "notifications true",
                "collapse", "copy false", "paste 42 abc true", "start x", "reset"), read(bytes.toByteArray()));
    }

    @Test
    public void rejectsInvalidMessages() {
        assertThrows(IOException.class, () -> read(new byte[]{99}));
        assertThrows(IOException.class, () -> read(new byte[]{1, 127, -1, -1, -1}));
        assertThrows(IOException.class, () -> read(new byte[]{1, -1, -1, -1, -1}));
        assertThrows(EOFException.class, () -> read(new byte[]{1, 0, 0, 0, 9, 'a'}));
    }
}

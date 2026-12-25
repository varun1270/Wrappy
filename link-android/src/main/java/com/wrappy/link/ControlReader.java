package com.wrappy.link;

import java.io.DataInputStream;
import java.io.EOFException;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;

/** Read the control messages written by Wrappy (see app/src/control_msg.c). */
final class ControlReader {
    private static final int MAX_TEXT = 1 << 18;

    interface Listener {
        void onKey(boolean down, int keycode, int meta);

        void onText(String text);

        /** The position is from 0 to 1. */
        void onTouch(int action, long pointer, float x, float y);

        void onScroll(float x, float y, float horizontal, float vertical);

        void onBack(boolean down);

        void onNotifications(boolean settings);

        void onCollapse();

        void onCopy(boolean cut);

        void onPaste(long sequence, String text, boolean paste);

        void onStartApp(String name);

        void onResetVideo();
    }

    private ControlReader() {
    }

    /** Return at the end of the stream, or throw if it is invalid. */
    static void run(InputStream input, Listener listener) throws IOException {
        DataInputStream in = new DataInputStream(input);
        for (;;) {
            int type = in.read();
            if (type < 0) {
                return;
            }
            switch (type) {
                case 0: { // inject keycode
                    boolean down = in.readUnsignedByte() == 0;
                    int keycode = in.readInt();
                    in.readInt(); // repeat
                    listener.onKey(down, keycode, in.readInt());
                    break;
                }
                case 1:
                    listener.onText(text(in, in.readInt()));
                    break;
                case 2: { // touch
                    int action = in.readUnsignedByte();
                    long pointer = in.readLong();
                    float[] point = position(in);
                    skip(in, 2 + 4 + 4); // pressure and buttons
                    listener.onTouch(action, pointer, point[0], point[1]);
                    break;
                }
                case 3: { // scroll
                    float[] point = position(in);
                    float horizontal = in.readShort() / 32768f * 16;
                    float vertical = in.readShort() / 32768f * 16;
                    in.readInt(); // buttons
                    listener.onScroll(point[0], point[1], horizontal, vertical);
                    break;
                }
                case 4:
                    listener.onBack(in.readUnsignedByte() == 0);
                    break;
                case 5:
                    listener.onNotifications(false);
                    break;
                case 6:
                    listener.onNotifications(true);
                    break;
                case 7:
                    listener.onCollapse();
                    break;
                case 8: {
                    int key = in.readUnsignedByte();
                    if (key != 0) {
                        listener.onCopy(key == 2);
                    }
                    break;
                }
                case 9: {
                    long sequence = in.readLong();
                    boolean paste = in.readUnsignedByte() != 0;
                    listener.onPaste(sequence, text(in, in.readInt()), paste);
                    break;
                }
                case 10: // display power: not possible without adb
                case 18: // torch of the mirrored camera
                    in.readUnsignedByte();
                    break;
                case 12: // UHID create
                    skip(in, 6);
                    skip(in, in.readUnsignedByte());
                    skip(in, in.readUnsignedShort());
                    break;
                case 13: // UHID input
                    in.readUnsignedShort();
                    skip(in, in.readUnsignedShort());
                    break;
                case 14:
                    in.readUnsignedShort();
                    break;
                case 16:
                    listener.onStartApp(text(in, in.readUnsignedByte()));
                    break;
                case 17:
                    listener.onResetVideo();
                    break;
                case 11: // rotate
                case 15: // keyboard settings
                case 19:
                case 20: // camera zoom
                    break;
                case 21:
                    in.readInt(); // resize the display
                    break;
                case 22:
                    text(in, in.readInt()); // scan a file
                    break;
                default:
                    throw new IOException("Unknown control message: " + type);
            }
        }
    }

    private static float[] position(DataInputStream in) throws IOException {
        float x = in.readInt();
        float y = in.readInt();
        int width = in.readUnsignedShort();
        int height = in.readUnsignedShort();
        if (width == 0 || height == 0) {
            throw new IOException("Invalid size");
        }
        return new float[]{Math.max(0, Math.min(1, x / width)), Math.max(0, Math.min(1, y / height))};
    }

    private static String text(DataInputStream in, int length) throws IOException {
        if (length < 0 || length > MAX_TEXT) {
            throw new IOException("Invalid length: " + length);
        }
        byte[] bytes = new byte[length];
        in.readFully(bytes);
        return new String(bytes, StandardCharsets.UTF_8);
    }

    private static void skip(DataInputStream in, int count) throws IOException {
        while (count > 0) {
            int skipped = in.skipBytes(count);
            if (skipped <= 0) {
                throw new EOFException();
            }
            count -= skipped;
        }
    }
}

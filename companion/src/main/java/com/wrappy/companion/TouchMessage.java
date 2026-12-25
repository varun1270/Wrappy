package com.wrappy.companion;

import java.io.DataInputStream;
import java.io.IOException;
import java.io.InputStream;

/** A single Wrappy touch message, after the surrounding transport is authenticated. */
final class TouchMessage {
    static final int TYPE = 2;
    static final int DOWN = 0;
    static final int UP = 1;
    static final int MOVE = 2;
    static final int CANCEL = 3;
    final int action;
    final long pointerId;
    final int x;
    final int y;
    final int frameWidth;
    final int frameHeight;

    private TouchMessage(int action, long pointerId, int x, int y, int frameWidth, int frameHeight) {
        this.action = action;
        this.pointerId = pointerId;
        this.x = x;
        this.y = y;
        this.frameWidth = frameWidth;
        this.frameHeight = frameHeight;
    }

    static TouchMessage read(InputStream input) throws IOException {
        DataInputStream in = new DataInputStream(input);
        int type = in.readUnsignedByte();
        if (type != TYPE) {
            throw new IOException("Unsupported control message");
        }
        int action = in.readUnsignedByte();
        long pointerId = in.readLong();
        int x = in.readInt();
        int y = in.readInt();
        int width = in.readUnsignedShort();
        int height = in.readUnsignedShort();
        in.readUnsignedShort(); // pressure
        in.readInt(); // action button
        in.readInt(); // buttons
        if (action < DOWN || action > CANCEL || width == 0 || height == 0
                || x < 0 || y < 0 || x >= width || y >= height) {
            throw new IOException("Invalid touch message");
        }
        return new TouchMessage(action, pointerId, x, y, width, height);
    }
}

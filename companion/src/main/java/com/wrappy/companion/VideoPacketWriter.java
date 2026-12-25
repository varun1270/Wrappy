package com.wrappy.companion;

import java.io.DataOutputStream;
import java.io.IOException;
import java.io.OutputStream;
import java.nio.ByteBuffer;

/** Encodes H.264 packets in the format consumed by Wrappy's video demuxer. */
final class VideoPacketWriter {
    private static final int CODEC_H264 = 0x68323634;
    private static final int SESSION = 1 << 31;
    private static final long CONFIG = 1L << 62;
    private static final long KEY_FRAME = 1L << 61;
    private static final long MAX_PTS = KEY_FRAME - 1;
    private static final int MAX_PACKET = 64 * 1024 * 1024;
    private final DataOutputStream out;
    private boolean initialized;

    VideoPacketWriter(OutputStream output) {
        out = new DataOutputStream(output);
    }

    void start(int width, int height) throws IOException {
        if (initialized || width <= 0 || height <= 0) {
            throw new IllegalStateException("Invalid or repeated video session");
        }
        out.writeInt(CODEC_H264);
        out.writeInt(SESSION);
        out.writeInt(width);
        out.writeInt(height);
        initialized = true;
    }

    void write(ByteBuffer source, long ptsUs, boolean config, boolean keyFrame)
            throws IOException {
        int size = source.remaining();
        if (!initialized || size == 0 || size > MAX_PACKET || ptsUs < 0 || ptsUs > MAX_PTS) {
            throw new IllegalArgumentException("Invalid video packet");
        }
        out.writeLong(config ? CONFIG : ptsUs | (keyFrame ? KEY_FRAME : 0));
        out.writeInt(size);
        byte[] block = new byte[Math.min(size, 16384)];
        while (source.hasRemaining()) {
            int count = Math.min(source.remaining(), block.length);
            source.get(block, 0, count);
            out.write(block, 0, count);
        }
    }
}

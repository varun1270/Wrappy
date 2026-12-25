package com.wrappy.link;

import java.io.BufferedOutputStream;
import java.io.DataOutputStream;
import java.io.IOException;
import java.io.OutputStream;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;

/** Write encoded packets in the format read by the demuxer of Wrappy. */
final class PacketWriter {
    static final int H264 = 0x68323634;
    static final int OPUS = 0x6f707573;
    private static final int SESSION = 1 << 31;
    private static final long CONFIG = 1L << 62;
    private static final long KEY_FRAME = 1L << 61;

    private final DataOutputStream out;

    PacketWriter(OutputStream output) {
        out = new DataOutputStream(new BufferedOutputStream(output, 1 << 16));
    }

    void codec(int id) throws IOException {
        out.writeInt(id);
        out.flush();
    }

    /** To be called before the first video packet, and when the size changes. */
    void size(int width, int height) throws IOException {
        size(width, height, 0);
    }

    /** With the clockwise rotation to apply, in degrees, which only the camera uses. */
    void size(int width, int height, int rotation) throws IOException {
        out.writeInt(SESSION | rotation / 90);
        out.writeInt(width);
        out.writeInt(height);
        out.flush();
    }

    void packet(ByteBuffer data, long ptsUs, boolean config, boolean key) throws IOException {
        byte[] bytes = new byte[data.remaining()];
        data.get(bytes);
        out.writeLong(config ? CONFIG : (Math.max(0, ptsUs) | (key ? KEY_FRAME : 0)));
        out.writeInt(bytes.length);
        out.write(bytes);
        out.flush();
    }

    /** Keep only the OpusHead section of the configuration given by MediaCodec. */
    static ByteBuffer opusHeader(ByteBuffer config) {
        byte[] id = new byte[8];
        if (config.remaining() < 16) {
            return config;
        }
        ByteBuffer copy = config.duplicate().order(ByteOrder.nativeOrder());
        copy.get(id);
        if (!new String(id, java.nio.charset.StandardCharsets.US_ASCII).equals("AOPUSHDR")) {
            return config;
        }
        long size = copy.getLong();
        if (size <= 0 || size > copy.remaining()) {
            throw new IllegalArgumentException("Invalid Opus header");
        }
        copy.limit(copy.position() + (int) size);
        return copy;
    }
}

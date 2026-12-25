package com.wrappy.companion;

import org.junit.Test;
import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.DataInputStream;
import java.nio.ByteBuffer;
import static org.junit.Assert.*;

public class VideoPacketWriterTest {
    @Test public void writesWrappyHeadersAndRespectsBufferSlice() throws Exception {
        ByteArrayOutputStream bytes = new ByteArrayOutputStream();
        VideoPacketWriter writer = new VideoPacketWriter(bytes);
        writer.start(720, 1600);
        ByteBuffer input = ByteBuffer.wrap(new byte[] {9, 1, 2, 3, 9});
        input.position(1);
        input.limit(4);
        writer.write(input, 123, false, true);
        writer.write(ByteBuffer.wrap(new byte[] {7}), 0, true, false);
        DataInputStream in = new DataInputStream(new ByteArrayInputStream(bytes.toByteArray()));
        assertEquals(0x68323634, in.readInt());
        assertEquals(1 << 31, in.readInt());
        assertEquals(720, in.readInt());
        assertEquals(1600, in.readInt());
        assertEquals((1L << 61) | 123, in.readLong());
        assertEquals(3, in.readInt());
        assertEquals(1, in.readByte());
        assertEquals(2, in.readByte());
        assertEquals(3, in.readByte());
        assertEquals(1L << 62, in.readLong());
        assertEquals(1, in.readInt());
        assertEquals(7, in.readByte());
        assertEquals(-1, in.read());
    }

    @Test(expected = IllegalArgumentException.class)
    public void rejectsEmptyPackets() throws Exception {
        VideoPacketWriter writer = new VideoPacketWriter(new ByteArrayOutputStream());
        writer.start(2, 2);
        writer.write(ByteBuffer.allocate(0), 1, false, false);
    }
}

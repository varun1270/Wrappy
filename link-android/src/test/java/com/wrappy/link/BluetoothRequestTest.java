package com.wrappy.link;

import static org.junit.Assert.*;

import org.junit.Test;

import java.util.Arrays;
import java.util.Base64;

public class BluetoothRequestTest {
    // made by Bluetooth.swift, for the phone "phone" and the number below
    private static final byte[] ON = Base64.getDecoder().decode(
            "AUcwRQIhALMuNcsVQxEAvLkyxH82Qw4FuCFBBLz4BSXo/0BLBo3PAiBgkoaD7blkc4VVBkJzJpUY8XOhDgPPe20HjI4jg//k7TCC"
            + "AR0wgcQCCQDsev17X2/+2zAKBggqhkjOPQQDAjAWMRQwEgYDVQQDDAtXcmFwcHkgTGluazAgFw0yNjEyMjUwNzM0MDVaGA8yMDU2"
            + "MTIxNzA3MzQwNVowFjEUMBIGA1UEAwwLV3JhcHB5IExpbmswWTATBgcqhkjOPQIBBggqhkjOPQMBBwNCAATy+h+4rMSj/Y0olfP8"
            + "wHoOwj+eknGLR+4j+nEZ6DIspcQbbZXsb/PhRZJ8juuFt2akMG7e0ODynRT0kYbtalEzMAoGCCqGSM49BAMCA0gAMEUCIQDdR5DA"
            + "f7zTs82GclqDDOc0dBUmqOd5hpc+oNORm+M7igIgHEqiPZ99gFTzARhUY/FFfDySgU0wnZkGX5ccU/QzEqE=");
    private static final String MAC = "61316e80c46612ad4e9b0792cd00d81327c178c43836542042120fff53a186bb";

    private static byte[] number() {
        byte[] number = new byte[16];
        for (int i = 0; i < number.length; ++i) {
            number[i] = (byte) i;
        }
        return number;
    }

    @Test
    public void acceptsTheRequestOfAMac() {
        BluetoothRequest request = BluetoothRequest.parse(ON);
        assertEquals(MAC, request.mac);
        assertTrue(request.on);
        assertTrue(request.isSigned(number(), "phone"));
    }

    @Test
    public void refusesAnotherNumberOrPhone() {
        BluetoothRequest request = BluetoothRequest.parse(ON);
        byte[] number = number();
        number[15] ^= 1;
        assertFalse(request.isSigned(number, "phone"));
        assertFalse(request.isSigned(number(), "other"));
    }

    @Test
    public void refusesAChangedRequest() {
        byte[] off = ON.clone();
        off[0] = 0;
        assertFalse(BluetoothRequest.parse(off).isSigned(number(), "phone"));
        byte[] signature = ON.clone();
        signature[20] ^= 1;
        assertFalse(BluetoothRequest.parse(signature).isSigned(number(), "phone"));
        byte[] certificate = ON.clone();
        certificate[certificate.length - 1] ^= 1; // another fingerprint, which is not paired
        assertNotEquals(MAC, BluetoothRequest.parse(certificate).mac);
        assertFalse(BluetoothRequest.parse(certificate).isSigned(number(), "phone"));
    }

    @Test
    public void refusesWhatIsNotARequest() {
        byte[] two = ON.clone();
        two[0] = 2;
        for (byte[] data : new byte[][]{{}, {1}, {1, 0, 5}, {1, 5, 1, 2}, {1, (byte) 200, 1}, two,
                Arrays.copyOf(ON, 2 + ON[1])}) {
            assertNull(BluetoothRequest.parse(data));
        }
        assertFalse(BluetoothRequest.parse(new byte[]{1, 1, 5, 6}).isSigned(number(), "phone"));
    }
}

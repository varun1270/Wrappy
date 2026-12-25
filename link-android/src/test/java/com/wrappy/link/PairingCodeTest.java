package com.wrappy.link;

import static org.junit.Assert.*;

import org.junit.Test;

public class PairingCodeTest {
    private static final String A = "a".repeat(64);
    private static final String B = "0".repeat(32);

    @Test
    public void parsesCode() {
        PairingCode code = PairingCode.parse(" WRAPPYLINK:1:" + A + ":" + B + ":My Mac: home\n");
        assertEquals(A, code.fingerprint);
        assertEquals(B, code.secret);
        assertEquals("My Mac: home", code.name);
    }

    @Test
    public void rejectsInvalidCodes() {
        for (String text : new String[]{null, "", "https://example.com", "WRAPPYLINK:2:" + A + ":" + B + ":Mac",
                "WRAPPYLINK:1:" + A + ":short:Mac", "WRAPPYLINK:1:" + A.toUpperCase() + ":" + B + ":Mac",
                "WRAPPYLINK:1:" + A + ":" + B, "WIFI:T:ADB;S:studio;P:123;;"}) {
            assertNull(text, PairingCode.parse(text));
        }
    }

    @Test
    public void proofDependsOnEverything() {
        String proof = PairingCode.proof(B, A, B);
        assertEquals(64, proof.length());
        assertNotEquals(proof, PairingCode.proof(A, A, B));
        assertNotEquals(proof, PairingCode.proof(B, B, B));
        assertNotEquals(proof, PairingCode.proof(B, A, A));
        // the same value is checked by the tests of the Mac
        assertEquals("829cdbb22ae61816", PairingCode.proof("secret", "phone", "mac").substring(0, 16));
    }
}

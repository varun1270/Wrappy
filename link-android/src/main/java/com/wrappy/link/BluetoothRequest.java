package com.wrappy.link;

import java.io.ByteArrayInputStream;
import java.nio.charset.StandardCharsets;
import java.security.GeneralSecurityException;
import java.security.Signature;
import java.security.cert.CertificateFactory;
import java.util.Arrays;

/**
 * What a Mac sends by Bluetooth to ask for the hotspot (see Bluetooth.swift).
 *
 * It contains: 1 to turn it on or 0 to turn it off, the size of the signature, the signature, and the
 * certificate of the Mac. What is signed includes a number chosen by the phone for this request only, so
 * nobody can repeat it, and both certificates.
 */
final class BluetoothRequest {
    /** The fingerprint of the certificate of the Mac: it must be a paired one. */
    final String mac;
    final boolean on;
    private final byte[] signature;
    private final byte[] certificate;

    private BluetoothRequest(boolean on, byte[] signature, byte[] certificate) {
        this.on = on;
        this.signature = signature;
        this.certificate = certificate;
        mac = PairingCode.fingerprint(certificate);
    }

    /** Return null if this is not a request. */
    static BluetoothRequest parse(byte[] data) {
        if (data.length < 2 || data[0] < 0 || data[0] > 1) {
            return null;
        }
        int end = 2 + (data[1] & 0xff);
        if (end == 2 || end >= data.length) {
            return null;
        }
        return new BluetoothRequest(data[0] == 1, Arrays.copyOfRange(data, 2, end),
                Arrays.copyOfRange(data, end, data.length));
    }

    /** Tell if the Mac really sent it, to this phone and for this number. */
    boolean isSigned(byte[] number, String phone) {
        try {
            Signature check = Signature.getInstance("SHA256withECDSA");
            check.initVerify(CertificateFactory.getInstance("X.509")
                    .generateCertificate(new ByteArrayInputStream(certificate)));
            check.update(("WRAPPYHOTSPOT:1:" + PairingCode.hex(number) + ":" + phone + ":" + mac + ":"
                    + (on ? "on" : "off")).getBytes(StandardCharsets.US_ASCII));
            return check.verify(signature);
        } catch (GeneralSecurityException e) {
            return false;
        }
    }
}

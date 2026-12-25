package com.wrappy.link;

import java.nio.charset.StandardCharsets;
import java.security.GeneralSecurityException;
import java.security.MessageDigest;
import java.util.regex.Pattern;

import javax.crypto.Mac;
import javax.crypto.spec.SecretKeySpec;

/**
 * What the QR code of the Mac contains: "WRAPPYLINK:1:fingerprint:secret:name".
 *
 * The fingerprint is the SHA-256 of the certificate of the Mac, so the phone only
 * accepts this one. The secret (used once) proves to the Mac that it talks to the
 * phone which has seen the code.
 */
final class PairingCode {
    private static final Pattern FINGERPRINT = Pattern.compile("[0-9a-f]{64}");
    private static final Pattern SECRET = Pattern.compile("[0-9a-f]{32}");

    final String fingerprint;
    final String secret;
    final String name;

    private PairingCode(String fingerprint, String secret, String name) {
        this.fingerprint = fingerprint;
        this.secret = secret;
        this.name = name;
    }

    /** Return null if this is not a valid code. */
    static PairingCode parse(String text) {
        String[] parts = text == null ? new String[0] : text.trim().split(":", 5);
        if (parts.length != 5 || !parts[0].equals("WRAPPYLINK") || !parts[1].equals("1")
                || !FINGERPRINT.matcher(parts[2]).matches() || !SECRET.matcher(parts[3]).matches()) {
            return null;
        }
        String name = parts[4].replaceAll("\\p{Cntrl}", "").trim();
        if (name.isEmpty()) {
            name = "Mac";
        }
        return new PairingCode(parts[2], parts[3], name.substring(0, Math.min(40, name.length())));
    }

    /** Prove the knowledge of the secret, for these two certificates only. */
    static String proof(String secret, String phone, String mac) {
        try {
            Mac hmac = Mac.getInstance("HmacSHA256");
            hmac.init(new SecretKeySpec(secret.getBytes(StandardCharsets.US_ASCII), "HmacSHA256"));
            return hex(hmac.doFinal((phone + "|" + mac).getBytes(StandardCharsets.US_ASCII)));
        } catch (GeneralSecurityException e) {
            throw new IllegalStateException(e);
        }
    }

    static String fingerprint(byte[] certificate) {
        try {
            return hex(MessageDigest.getInstance("SHA-256").digest(certificate));
        } catch (GeneralSecurityException e) {
            throw new IllegalStateException(e);
        }
    }

    static String hex(byte[] bytes) {
        StringBuilder builder = new StringBuilder();
        for (byte b : bytes) {
            builder.append(Character.forDigit((b >> 4) & 15, 16)).append(Character.forDigit(b & 15, 16));
        }
        return builder.toString();
    }
}

package com.wrappy.companion;

import java.io.Closeable;
import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.IOException;
import java.net.SocketTimeoutException;
import java.security.MessageDigest;
import java.util.Arrays;
import java.util.concurrent.atomic.AtomicBoolean;
import javax.net.ssl.SSLServerSocket;
import javax.net.ssl.SSLSocket;

/**
 * Accepts one authenticated TLS session. The caller supplies a TLS server socket
 * initialized with a platform-managed identity and shares the identity's pin and
 * the randomly generated token with the intended client over a trusted channel.
 * This class is not exposed by the development app's UI or network service yet.
 */
final class SecureSessionServer implements Closeable {
    static final int TOKEN_BYTES = 32;
    private static final int MAGIC = 0x57524331; // WRC1
    private static final int MAX_FAILED_ATTEMPTS = 5;
    private final SSLServerSocket listener;
    private final byte[] token;
    private final AtomicBoolean started = new AtomicBoolean();
    private volatile boolean closed;
    private volatile IOException lastFailure;

    SecureSessionServer(SSLServerSocket listener, byte[] token) throws IOException {
        if (token == null || token.length != TOKEN_BYTES) {
            throw new IllegalArgumentException("A 256-bit pairing token is required");
        }
        this.listener = listener;
        this.token = token.clone();
        listener.setSoTimeout(1000);
    }

    /** Returns the authenticated socket; caller owns it and must close it. */
    SSLSocket accept(long timeoutMs) throws IOException {
        if (timeoutMs <= 0 || timeoutMs > 300000) {
            throw new IllegalArgumentException("Invalid pairing timeout");
        }
        if (!started.compareAndSet(false, true)) {
            throw new IllegalStateException("Pairing is single-use");
        }
        long deadline = System.nanoTime() + timeoutMs * 1000000L;
        int failures = 0;
        while (!closed && System.nanoTime() < deadline && failures < MAX_FAILED_ATTEMPTS) {
            SSLSocket socket;
            try {
                long remainingMs = Math.max(1L, (deadline - System.nanoTime()) / 1000000L);
                listener.setSoTimeout((int) Math.min(1000L, remainingMs));
                socket = (SSLSocket) listener.accept();
            } catch (SocketTimeoutException ignored) {
                continue;
            }
            boolean accepted = false;
            try {
                socket.setSoTimeout((int) Math.min(10000L,
                        Math.max(1L, (deadline - System.nanoTime()) / 1000000L)));
                socket.startHandshake();
                DataInputStream in = new DataInputStream(socket.getInputStream());
                int magic = in.readInt();
                byte[] offered = new byte[TOKEN_BYTES];
                in.readFully(offered);
                boolean matches = MessageDigest.isEqual(token, offered);
                Arrays.fill(offered, (byte) 0);
                if (closed || magic != MAGIC || !matches) {
                    ++failures;
                    continue;
                }
                DataOutputStream out = new DataOutputStream(socket.getOutputStream());
                out.writeByte(1);
                out.flush();
                socket.setSoTimeout(0);
                listener.close();
                Arrays.fill(token, (byte) 0);
                accepted = true;
                return socket;
            } catch (IOException e) {
                lastFailure = e;
                ++failures;
            } finally {
                if (!accepted) {
                    try { socket.close(); } catch (IOException ignored) { }
                }
            }
        }
        return null;
    }

    IOException lastFailure() { return lastFailure; }

    @Override
    public void close() throws IOException {
        closed = true;
        try {
            listener.close();
        } finally {
            Arrays.fill(token, (byte) 0);
        }
    }
}

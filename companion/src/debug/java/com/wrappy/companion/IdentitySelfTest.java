package com.wrappy.companion;

import android.app.Activity;
import android.os.Bundle;
import android.util.Log;
import java.io.DataOutputStream;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.security.KeyStore;
import java.security.SecureRandom;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;
import java.util.concurrent.TimeUnit;
import javax.net.ssl.SSLContext;
import javax.net.ssl.SSLServerSocket;
import javax.net.ssl.SSLSocket;
import javax.net.ssl.TrustManagerFactory;

/** Debug-only, loopback-only Keystore and TLS interoperability check. */
public final class IdentitySelfTest extends Activity {
    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        new Thread(() -> {
            test();
            runOnUiThread(this::finish);
        }, "wrappy-identity-selftest").start();
    }
    static void test() {
        ExecutorService executor = Executors.newSingleThreadExecutor();
        Log.e("WrappyCompanionSelfTest", "KEYSTORE_TEST_STARTED");
        try (CompanionIdentity identity = CompanionIdentity.create()) {
            Log.e("WrappyCompanionSelfTest", "KEYSTORE_IDENTITY_CREATED");
            try (ServerSocket plain = new ServerSocket(0, 1, InetAddress.getByName("127.0.0.1"))) {
                plain.setSoTimeout(5000);
                Future<Integer> raw = executor.submit(() -> {
                    try (Socket accepted = plain.accept()) { return accepted.getInputStream().read(); }
                });
                try (Socket client = new Socket()) {
                    client.connect(new InetSocketAddress("127.0.0.1", plain.getLocalPort()), 5000);
                    client.getOutputStream().write(7);
                    client.getOutputStream().flush();
                    if (raw.get(5, TimeUnit.SECONDS) != 7) throw new IllegalStateException("Loopback mismatch");
                }
                Log.e("WrappyCompanionSelfTest", "LOOPBACK_OK");
            }
            KeyStore trust = KeyStore.getInstance(KeyStore.getDefaultType());
            trust.load(null);
            trust.setCertificateEntry("session", identity.certificate);
            TrustManagerFactory tmf = TrustManagerFactory.getInstance(TrustManagerFactory.getDefaultAlgorithm());
            tmf.init(trust);
            SSLContext clientContext = SSLContext.getInstance("TLS");
            clientContext.init(null, tmf.getTrustManagers(), new SecureRandom());
            SSLServerSocket listener = (SSLServerSocket) identity.context.getServerSocketFactory()
                    .createServerSocket(0, 1, InetAddress.getByName("127.0.0.1"));
            int port = listener.getLocalPort();
            byte[] token = new byte[SecureSessionServer.TOKEN_BYTES];
            new SecureRandom().nextBytes(token);
            try (SecureSessionServer server = new SecureSessionServer(listener, token)) {
                Future<SSLSocket> pending = executor.submit(() -> server.accept(10000));
                try (SSLSocket client = (SSLSocket) clientContext.getSocketFactory().createSocket("127.0.0.1", port)) {
                    client.setSoTimeout(10000);
                    try {
                        client.startHandshake();
                    } catch (Exception e) {
                        Thread.sleep(200);
                        if (server.lastFailure() != null) {
                            Log.e("WrappyCompanionSelfTest", "Server handshake failure", server.lastFailure());
                        }
                        throw e;
                    }
                    DataOutputStream out = new DataOutputStream(client.getOutputStream());
                    out.writeInt(0x57524331); out.write(token); out.flush();
                    if (client.getInputStream().read() != 1) throw new IllegalStateException("No authentication acknowledgment");
                    try (SSLSocket peer = pending.get(10, TimeUnit.SECONDS)) {
                        if (peer == null) throw new IllegalStateException("No authenticated peer");
                        out.write(42); out.flush();
                        if (peer.getInputStream().read() != 42) throw new IllegalStateException("TLS data mismatch");
                    }
                }
            }
            Log.e("WrappyCompanionSelfTest", "KEYSTORE_TLS_OK");
        } catch (Exception e) {
            Log.e("WrappyCompanionSelfTest", "KEYSTORE_TLS_FAILED", e);
        } finally {
            executor.shutdownNow();
        }
    }
}

package com.wrappy.companion;

import org.junit.Test;
import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.InputStream;
import java.net.InetAddress;
import java.nio.file.Files;
import java.nio.file.Path;
import java.security.KeyStore;
import java.security.SecureRandom;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;
import java.util.concurrent.TimeUnit;
import javax.net.ssl.KeyManagerFactory;
import javax.net.ssl.SSLContext;
import javax.net.ssl.SSLParameters;
import javax.net.ssl.SSLServerSocket;
import javax.net.ssl.SSLSocket;
import javax.net.ssl.TrustManagerFactory;
import static org.junit.Assert.*;

public class SecureSessionServerTest {
    private static SSLContext context() throws Exception {
        Path store = Files.createTempFile("wrappy-test-key-", ".p12");
        Files.delete(store);
        try {
            String keytool = System.getProperty("java.home") + "/bin/keytool";
            Process process = new ProcessBuilder(keytool, "-genkeypair", "-alias", "test",
                    "-keyalg", "EC", "-groupname", "secp256r1", "-validity", "1",
                    "-dname", "CN=localhost", "-ext", "SAN=dns:localhost", "-storetype", "PKCS12",
                    "-keystore", store.toString(), "-storepass", "test-password", "-noprompt")
                    .redirectErrorStream(true).start();
            try (InputStream output = process.getInputStream()) {
                byte[] buffer = new byte[1024];
                while (output.read(buffer) != -1) { }
            }
            assertEquals(0, process.waitFor());
            KeyStore keys = KeyStore.getInstance("PKCS12");
            try (InputStream input = Files.newInputStream(store)) {
                keys.load(input, "test-password".toCharArray());
            }
            KeyManagerFactory kmf = KeyManagerFactory.getInstance(KeyManagerFactory.getDefaultAlgorithm());
            kmf.init(keys, "test-password".toCharArray());
            TrustManagerFactory tmf = TrustManagerFactory.getInstance(TrustManagerFactory.getDefaultAlgorithm());
            tmf.init(keys);
            SSLContext context = SSLContext.getInstance("TLS");
            context.init(kmf.getKeyManagers(), tmf.getTrustManagers(), new SecureRandom());
            return context;
        } finally {
            Files.deleteIfExists(store);
        }
    }

    private static SSLSocket connect(SSLContext context, int port, byte[] token) throws Exception {
        SSLSocket socket = (SSLSocket) context.getSocketFactory().createSocket("localhost", port);
        SSLParameters parameters = socket.getSSLParameters();
        parameters.setEndpointIdentificationAlgorithm("HTTPS");
        socket.setSSLParameters(parameters);
        socket.setSoTimeout(5000);
        socket.startHandshake();
        DataOutputStream out = new DataOutputStream(socket.getOutputStream());
        out.writeInt(0x57524331);
        out.write(token);
        out.flush();
        return socket;
    }

    @Test public void authenticatesOnceAndRejectsWrongToken() throws Exception {
        SSLContext context = context();
        SSLServerSocket listener = (SSLServerSocket) context.getServerSocketFactory()
                .createServerSocket(0, 5, InetAddress.getLoopbackAddress());
        int port = listener.getLocalPort();
        byte[] token = new byte[SecureSessionServer.TOKEN_BYTES];
        new SecureRandom().nextBytes(token);
        byte[] wrong = token.clone();
        wrong[0] ^= 1;
        ExecutorService pool = Executors.newSingleThreadExecutor();
        try (SecureSessionServer server = new SecureSessionServer(listener, token)) {
            Future<SSLSocket> accepted = pool.submit(() -> server.accept(10000));
            try (SSLSocket bad = connect(context, port, wrong)) {
                assertEquals(-1, new DataInputStream(bad.getInputStream()).read());
            }
            try (SSLSocket client = connect(context, port, token);
                 SSLSocket peer = accepted.get(10, TimeUnit.SECONDS)) {
                assertNotNull(peer);
                assertEquals(1, client.getInputStream().read());
                client.getOutputStream().write(42);
                client.getOutputStream().flush();
                assertEquals(42, peer.getInputStream().read());
            }
            try {
                server.accept(100);
                fail("Pairing must be single-use");
            } catch (IllegalStateException expected) { }
        } finally {
            pool.shutdownNow();
        }
    }

    @Test public void returnsAfterPairingTimeout() throws Exception {
        SSLContext context = context();
        SSLServerSocket listener = (SSLServerSocket) context.getServerSocketFactory()
                .createServerSocket(0, 1, InetAddress.getLoopbackAddress());
        try (SecureSessionServer server = new SecureSessionServer(listener, new byte[32])) {
            long start = System.nanoTime();
            assertNull(server.accept(200));
            assertTrue(TimeUnit.NANOSECONDS.toMillis(System.nanoTime() - start) < 2000);
        }
    }
}

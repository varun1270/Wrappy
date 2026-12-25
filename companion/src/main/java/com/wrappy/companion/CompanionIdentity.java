package com.wrappy.companion;

import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;

import java.io.Closeable;
import java.io.IOException;
import java.math.BigInteger;
import java.net.Socket;
import java.security.GeneralSecurityException;
import java.security.KeyPairGenerator;
import java.security.KeyStore;
import java.security.MessageDigest;
import java.security.Principal;
import java.security.PrivateKey;
import java.security.SecureRandom;
import java.security.cert.X509Certificate;
import java.security.spec.ECGenParameterSpec;
import java.util.Date;
import javax.net.ssl.KeyManager;
import javax.net.ssl.KeyManagerFactory;
import javax.net.ssl.SSLContext;
import javax.net.ssl.SSLEngine;
import javax.net.ssl.X509ExtendedKeyManager;
import javax.net.ssl.X509KeyManager;
import javax.security.auth.x500.X500Principal;

/** A short-lived TLS identity backed by Android Keystore. */
final class CompanionIdentity implements Closeable {
    private static final String STORE = "AndroidKeyStore";
    final SSLContext context;
    final byte[] certificateFingerprint;
    final X509Certificate certificate;
    private final KeyStore keys;
    private final String alias;

    private CompanionIdentity(SSLContext context, byte[] fingerprint, X509Certificate certificate, KeyStore keys, String alias) {
        this.context = context;
        this.certificateFingerprint = fingerprint;
        this.certificate = certificate;
        this.keys = keys;
        this.alias = alias;
    }

    static CompanionIdentity create() throws GeneralSecurityException, IOException {
        SecureRandom random = new SecureRandom();
        byte[] id = new byte[16];
        random.nextBytes(id);
        StringBuilder name = new StringBuilder("wrappy.session.");
        for (byte b : id) name.append(String.format(java.util.Locale.ROOT, "%02x", b & 0xff));
        String alias = name.toString();
        KeyStore keys = KeyStore.getInstance(STORE);
        keys.load(null);
        try {
            KeyPairGenerator generator = KeyPairGenerator.getInstance(KeyProperties.KEY_ALGORITHM_EC, STORE);
            long now = System.currentTimeMillis();
            generator.initialize(new KeyGenParameterSpec.Builder(alias,
                    KeyProperties.PURPOSE_SIGN | KeyProperties.PURPOSE_VERIFY)
                    .setAlgorithmParameterSpec(new ECGenParameterSpec("secp256r1"))
                    .setDigests(KeyProperties.DIGEST_SHA256)
                    .setCertificateSubject(new X500Principal("CN=Wrappy Companion"))
                    .setCertificateSerialNumber(new BigInteger(128, random).setBit(127))
                    .setCertificateNotBefore(new Date(now - 60000))
                    .setCertificateNotAfter(new Date(now + 86400000))
                    .build());
            generator.generateKeyPair();
            X509Certificate certificate = (X509Certificate) keys.getCertificate(alias);
            if (certificate == null) throw new GeneralSecurityException("No TLS certificate");
            byte[] fingerprint = MessageDigest.getInstance("SHA-256").digest(certificate.getEncoded());
            KeyManagerFactory factory = KeyManagerFactory.getInstance(KeyManagerFactory.getDefaultAlgorithm());
            factory.init(keys, null);
            X509KeyManager manager = null;
            for (KeyManager candidate : factory.getKeyManagers()) {
                if (candidate instanceof X509KeyManager) {
                    manager = (X509KeyManager) candidate;
                    break;
                }
            }
            if (manager == null) throw new GeneralSecurityException("No TLS key manager");
            SSLContext context = SSLContext.getInstance("TLS");
            context.init(new KeyManager[] {new AliasKeyManager(manager, alias)}, null, random);
            return new CompanionIdentity(context, fingerprint, certificate, keys, alias);
        } catch (GeneralSecurityException | RuntimeException e) {
            try { keys.deleteEntry(alias); } catch (GeneralSecurityException ignored) { }
            throw e;
        }
    }

    @Override
    public void close() throws IOException {
        try { keys.deleteEntry(alias); }
        catch (GeneralSecurityException e) { throw new IOException("Could not remove session key", e); }
    }

    private static final class AliasKeyManager extends X509ExtendedKeyManager {
        private final X509KeyManager delegate;
        private final String alias;
        AliasKeyManager(X509KeyManager delegate, String alias) { this.delegate = delegate; this.alias = alias; }
        @Override public String chooseServerAlias(String keyType, Principal[] issuers, Socket socket) {
            return compatible(keyType) ? alias : null;
        }
        @Override public String chooseEngineServerAlias(String keyType, Principal[] issuers, SSLEngine engine) {
            return compatible(keyType) ? alias : null;
        }
        private boolean compatible(String keyType) {
            PrivateKey key = delegate.getPrivateKey(alias);
            return key != null && key.getAlgorithm().equalsIgnoreCase(keyType);
        }
        @Override public String[] getServerAliases(String keyType, Principal[] issuers) {
            return compatible(keyType) ? new String[] {alias} : null;
        }
        @Override public X509Certificate[] getCertificateChain(String selected) { return delegate.getCertificateChain(selected); }
        @Override public PrivateKey getPrivateKey(String selected) { return delegate.getPrivateKey(selected); }
        @Override public String[] getClientAliases(String keyType, Principal[] issuers) { return null; }
        @Override public String chooseClientAlias(String[] keyTypes, Principal[] issuers, Socket socket) { return null; }
    }
}

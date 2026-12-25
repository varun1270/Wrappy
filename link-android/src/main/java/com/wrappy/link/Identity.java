package com.wrappy.link;

import android.content.Context;
import android.content.SharedPreferences;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;

import java.math.BigInteger;
import java.net.Socket;
import java.security.GeneralSecurityException;
import java.security.KeyPairGenerator;
import java.security.KeyStore;
import java.security.Principal;
import java.security.PrivateKey;
import java.security.SecureRandom;
import java.security.cert.Certificate;
import java.security.cert.CertificateException;
import java.security.cert.X509Certificate;
import java.util.Calendar;
import java.util.Date;
import java.util.Map;
import java.util.TreeMap;

import javax.net.ssl.KeyManager;
import javax.net.ssl.SSLContext;
import javax.net.ssl.SSLEngine;
import javax.net.ssl.TrustManager;
import javax.net.ssl.X509ExtendedKeyManager;
import javax.net.ssl.X509TrustManager;

/**
 * The key of this phone, and the Macs it trusts.
 *
 * The private key is generated in the Android Keystore and never leaves it. A Mac is
 * trusted if its certificate has exactly the fingerprint of the QR code scanned to pair
 * it: there is no certification authority.
 */
final class Identity {
    private static final String ALIAS = "wrappy-link";
    private static final long PAIRING_MS = 120_000;

    // the Mac being paired: accepted until the pairing ends
    private static volatile PairingCode pairing;
    private static volatile long pairingEnd;

    private Identity() {
    }

    private static SharedPreferences prefs(Context context) {
        return context.getSharedPreferences("macs", Context.MODE_PRIVATE);
    }

    /** The names of the paired Macs, by fingerprint. */
    static Map<String, String> macs(Context context) {
        Map<String, String> macs = new TreeMap<>();
        for (Map.Entry<String, ?> entry : prefs(context).getAll().entrySet()) {
            macs.put(entry.getKey(), String.valueOf(entry.getValue()));
        }
        return macs;
    }

    static void add(Context context, PairingCode code) {
        prefs(context).edit().putString(code.fingerprint, code.name).apply();
    }

    static void remove(Context context, String fingerprint) {
        prefs(context).edit().remove(fingerprint).apply();
    }

    static void startPairing(PairingCode code) {
        pairingEnd = System.currentTimeMillis() + PAIRING_MS;
        pairing = code;
    }

    static void stopPairing() {
        pairing = null;
    }

    static PairingCode pairing() {
        return System.currentTimeMillis() < pairingEnd ? pairing : null;
    }

    static boolean trusts(Context context, String fingerprint) {
        return prefs(context).contains(fingerprint);
    }

    /** A random name on the network, which does not reveal the phone. */
    static String networkName(Context context) {
        SharedPreferences prefs = context.getSharedPreferences("link", Context.MODE_PRIVATE);
        String name = prefs.getString("network-name", null);
        if (name == null) {
            byte[] random = new byte[4];
            new SecureRandom().nextBytes(random);
            name = "Wrappy-" + PairingCode.hex(random);
            prefs.edit().putString("network-name", name).apply();
        }
        return name;
    }

    private static KeyStore keyStore() throws GeneralSecurityException {
        try {
            KeyStore store = KeyStore.getInstance("AndroidKeyStore");
            store.load(null);
            if (!store.containsAlias(ALIAS)) {
                KeyPairGenerator generator =
                        KeyPairGenerator.getInstance(KeyProperties.KEY_ALGORITHM_EC, "AndroidKeyStore");
                Calendar end = Calendar.getInstance();
                end.add(Calendar.YEAR, 30);
                generator.initialize(new KeyGenParameterSpec.Builder(ALIAS, KeyProperties.PURPOSE_SIGN)
                        .setAlgorithmParameterSpec(new java.security.spec.ECGenParameterSpec("secp256r1"))
                        .setDigests(KeyProperties.DIGEST_NONE, KeyProperties.DIGEST_SHA256)
                        .setCertificateSubject(new javax.security.auth.x500.X500Principal("CN=Wrappy Link"))
                        .setCertificateSerialNumber(new BigInteger(64, new SecureRandom()))
                        .setCertificateNotBefore(new Date(0))
                        .setCertificateNotAfter(end.getTime())
                        .build());
                generator.generateKeyPair();
            }
            return store;
        } catch (java.io.IOException e) {
            throw new GeneralSecurityException(e);
        }
    }

    static String fingerprint() throws GeneralSecurityException {
        return PairingCode.fingerprint(keyStore().getCertificate(ALIAS).getEncoded());
    }

    static SSLContext sslContext(Context context) throws GeneralSecurityException {
        KeyStore store = keyStore();
        PrivateKey key = (PrivateKey) store.getKey(ALIAS, null);
        Certificate certificate = store.getCertificate(ALIAS);
        SSLContext ssl = SSLContext.getInstance("TLSv1.3");
        ssl.init(new KeyManager[]{new OnlyKey(key, (X509Certificate) certificate)},
                new TrustManager[]{new PairedMacs(context.getApplicationContext())}, null);
        return ssl;
    }

    /** Reject the certificates of the unknown computers during the handshake. */
    private static final class PairedMacs implements X509TrustManager {
        private final Context context;

        PairedMacs(Context context) {
            this.context = context;
        }

        @Override
        public void checkClientTrusted(X509Certificate[] chain, String authType) throws CertificateException {
            if (chain == null || chain.length == 0) {
                throw new CertificateException("No certificate");
            }
            String fingerprint = PairingCode.fingerprint(chain[0].getEncoded());
            PairingCode code = pairing();
            if (!trusts(context, fingerprint) && (code == null || !code.fingerprint.equals(fingerprint))) {
                throw new CertificateException("This computer is not paired");
            }
        }

        @Override
        public void checkServerTrusted(X509Certificate[] chain, String authType) throws CertificateException {
            throw new CertificateException("This phone is never a client");
        }

        @Override
        public X509Certificate[] getAcceptedIssuers() {
            return new X509Certificate[0];
        }
    }

    private static final class OnlyKey extends X509ExtendedKeyManager {
        private final PrivateKey key;
        private final X509Certificate certificate;

        OnlyKey(PrivateKey key, X509Certificate certificate) {
            this.key = key;
            this.certificate = certificate;
        }

        @Override
        public String[] getClientAliases(String type, Principal[] issuers) {
            return null;
        }

        @Override
        public String chooseClientAlias(String[] types, Principal[] issuers, Socket socket) {
            return null;
        }

        @Override
        public String[] getServerAliases(String type, Principal[] issuers) {
            return type.startsWith("EC") ? new String[]{ALIAS} : null;
        }

        @Override
        public String chooseServerAlias(String type, Principal[] issuers, Socket socket) {
            return type.startsWith("EC") ? ALIAS : null;
        }

        @Override
        public String chooseEngineServerAlias(String type, Principal[] issuers, SSLEngine engine) {
            return chooseServerAlias(type, issuers, null);
        }

        @Override
        public X509Certificate[] getCertificateChain(String alias) {
            return new X509Certificate[]{certificate};
        }

        @Override
        public PrivateKey getPrivateKey(String alias) {
            return key;
        }
    }
}

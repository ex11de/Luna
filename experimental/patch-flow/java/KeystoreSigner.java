// SPDX-License-Identifier: AGPL-3.0-only
package org.lumen.client.launcher;

import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;

import java.io.IOException;
import java.math.BigInteger;
import java.security.GeneralSecurityException;
import java.security.KeyPairGenerator;
import java.security.KeyStore;
import java.security.MessageDigest;
import java.security.PrivateKey;
import java.security.Signature;
import java.security.cert.X509Certificate;
import java.util.Calendar;

import javax.security.auth.x500.X500Principal;

/**
 * The signing key of the patched game, kept in the Android Keystore (the private key cannot be
 * read out, only used). The Keystore makes the self-signed certificate itself.
 *
 * Every part of the game must carry this same certificate, and so must a later update of it:
 * the key lives until the launcher is uninstalled. A new key means the game has to be
 * uninstalled before the next patched version can be installed.
 */
public final class KeystoreSigner implements ApkSigner {
    private static final String ALIAS = "lumen_apk_signing_v1";

    private final PrivateKey key;
    private final X509Certificate certificate;

    private KeystoreSigner(PrivateKey key, X509Certificate certificate) {
        this.key = key;
        this.certificate = certificate;
    }

    /** Opens the key, creating it on first use. */
    public static KeystoreSigner open() throws GeneralSecurityException, IOException {
        KeyStore store = KeyStore.getInstance("AndroidKeyStore");
        store.load(null);
        if (!store.containsAlias(ALIAS)) {
            Calendar from = Calendar.getInstance();
            from.add(Calendar.DAY_OF_YEAR, -1);  // tolerate a phone clock that runs a little behind
            Calendar until = Calendar.getInstance();
            until.add(Calendar.YEAR, 30);
            KeyPairGenerator generator = KeyPairGenerator.getInstance(KeyProperties.KEY_ALGORITHM_RSA, "AndroidKeyStore");
            generator.initialize(new KeyGenParameterSpec.Builder(ALIAS, KeyProperties.PURPOSE_SIGN)
                    .setKeySize(2048)
                    .setDigests(KeyProperties.DIGEST_SHA256)
                    .setSignaturePaddings(KeyProperties.SIGNATURE_PADDING_RSA_PKCS1)
                    .setCertificateSubject(new X500Principal("CN=Lumen Client"))
                    .setCertificateSerialNumber(BigInteger.valueOf(System.currentTimeMillis()))
                    .setCertificateNotBefore(from.getTime())
                    .setCertificateNotAfter(until.getTime())
                    .build());
            generator.generateKeyPair();
        }
        PrivateKey key = (PrivateKey) store.getKey(ALIAS, null);
        X509Certificate certificate = (X509Certificate) store.getCertificate(ALIAS);
        if (key == null || certificate == null) throw new GeneralSecurityException("the signing key could not be read back");
        return new KeystoreSigner(key, certificate);
    }

    /** X.509 certificate, DER. */
    public byte[] certificate() throws GeneralSecurityException {
        return certificate.getEncoded();
    }

    /** X.509 SubjectPublicKeyInfo, DER. */
    public byte[] publicKey() {
        return certificate.getPublicKey().getEncoded();
    }

    /** SHA-256 of the certificate: how an installed game is recognised as signed by us. */
    public byte[] certificateSha256() throws GeneralSecurityException {
        return MessageDigest.getInstance("SHA-256").digest(certificate.getEncoded());
    }

    @Override
    public byte[] sign(byte[] data) throws GeneralSecurityException {
        Signature signature = Signature.getInstance("SHA256withRSA");
        signature.initSign(key);
        signature.update(data);
        return signature.sign();
    }
}

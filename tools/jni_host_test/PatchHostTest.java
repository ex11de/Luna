// SPDX-License-Identifier: AGPL-3.0-only
// Calls the real Native.patchApk (JNI) on a PC JVM with a JDK signer: the same call the launcher makes
// on the phone, except that the signer here is an ordinary RSA key instead of the Android Keystore.
import org.lumen.client.Native;
import org.lumen.client.launcher.ApkSigner;

import java.nio.file.Files;
import java.nio.file.Paths;
import java.security.KeyFactory;
import java.security.PrivateKey;
import java.security.Signature;
import java.security.spec.PKCS8EncodedKeySpec;

public class PatchHostTest {
    static byte[] read(String p) throws Exception {
        return Files.readAllBytes(Paths.get(p));
    }

    static int failures = 0;

    static void check(boolean ok, String what) {
        System.out.println((ok ? "  ok   " : "  FAIL ") + what);
        if (!ok) failures++;
    }

    public static void main(String[] a) throws Exception {
        // a: in out loader.dex lib.so key.pk8 cert.der pub.der
        PrivateKey key = KeyFactory.getInstance("RSA").generatePrivate(new PKCS8EncodedKeySpec(read(a[4])));
        ApkSigner signer = data -> {
            Signature s = Signature.getInstance("SHA256withRSA");
            s.initSign(key);
            s.update(data);
            return s.sign();
        };
        byte[] dex = read(a[2]), lib = read(a[3]), cert = read(a[5]), pub = read(a[6]);

        String err = Native.patchApk(a[0], a[1], true, dex, "lib/arm64-v8a/liblumen.so", lib, cert, pub, signer);
        check(err == null, "base APK patched and signed through JNI (" + err + ")");
        check(Files.size(Paths.get(a[1])) > 0, "output file exists");

        String splitOut = a[1] + ".split";
        err = Native.patchApk(a[0], splitOut, false, null, null, null, cert, pub, signer);
        check(err == null, "a split: re-sign only, nothing added");

        err = Native.patchApk(a[0], a[1] + ".bad1", true, dex, null, null, cert, pub, (ApkSigner) d -> { throw new IllegalStateException("keystore is locked"); });
        check(err != null && err.contains("signing failed"), "a signer that throws gives a message, not a crash: " + err);
        check(!Files.exists(Paths.get(a[1] + ".bad1")) && !Files.exists(Paths.get(a[1] + ".bad1.unsigned")), "no half-written files left behind");

        err = Native.patchApk(a[0], a[1] + ".bad2", true, dex, null, null, cert, pub, (ApkSigner) d -> new byte[0]);
        check(err != null, "an empty signature is refused: " + err);

        err = Native.patchApk("/no/such/file.apk", a[1] + ".bad3", true, dex, null, null, cert, pub, signer);
        check(err != null && err.contains("cannot open"), "a missing input is reported: " + err);

        err = Native.patchApk(a[0], a[1] + ".bad4", true, null, null, null, cert, pub, signer);
        check(err != null && err.contains("loader dex"), "a base patch without the loader dex is refused: " + err);

        err = Native.patchApk(null, a[1], true, dex, null, null, cert, pub, signer);
        check(err != null, "a null argument is reported, not a crash: " + err);

        System.out.println(failures == 0 ? "ALL OK" : failures + " FAILED");
        System.exit(failures == 0 ? 0 : 1);
    }
}

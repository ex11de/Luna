// SPDX-License-Identifier: AGPL-3.0-only
package org.lumen.client;

/**
 * Bridge to liblumen.so. The native methods are bound with RegisterNatives in
 * JNI_OnLoad, so renaming this class only requires changing LUMEN_NATIVE_CLASS
 * in jni_bridge.cpp.
 */
public final class Native {
    static {
        System.loadLibrary("lumen");
    }

    private Native() {}

    /** Creates the client and loads the active profile from {@code dataDir}. Idempotent. */
    public static native boolean init(String dataDir);

    /** Flushes the config and releases all native state. */
    public static native void shutdown();

    /** Client version string. */
    public static native String version();

    /**
     * Patches and signs one APK of the installed game (see apk_jni.hpp). Returns null on success,
     * otherwise a message to show the user. Takes tens of seconds on a big APK: call it off the UI thread.
     *
     * @param patchManifest true for the base APK: points the manifest at the loader and adds {@code loaderDex}
     * @param libEntry      name of an extra file to add (lib/arm64-v8a/liblumen.so), null when none
     */
    public static native String patchApk(String in, String out, boolean patchManifest, byte[] loaderDex,
                                         String libEntry, byte[] lib, byte[] cert, byte[] pub,
                                         org.lumen.client.launcher.ApkSigner signer);
}

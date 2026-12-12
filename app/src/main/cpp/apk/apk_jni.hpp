// SPDX-License-Identifier: AGPL-3.0-only
// JNI side of the APK patcher: org.lumen.client.Native.patchApk.
#pragma once

#include <jni.h>

namespace lumen::apkjni {

// Patches and signs one APK. Returns null on success, otherwise a message for the user.
//   in/out        file paths
//   patchManifest true for the base APK: point the manifest at the loader and add loaderDex
//   libEntry/lib  an extra file to add (liblumen.so into lib/arm64-v8a/), null when none
//   cert/pub      signing certificate (DER) and public key (X.509 SubjectPublicKeyInfo)
//   signer        org.lumen.client.launcher.ApkSigner: byte[] sign(byte[]) is called for the RSA signature
// Runs for tens of seconds on a big APK: call it from a worker thread.
jstring patchApk(JNIEnv* env, jclass, jstring in, jstring out, jboolean patchManifest, jbyteArray loaderDex, jstring libEntry, jbyteArray lib,
                 jbyteArray cert, jbyteArray pub, jobject signer);

// Signature of the Java method, for the registration table.
constexpr const char* kPatchApkSignature = "(Ljava/lang/String;Ljava/lang/String;Z[BLjava/lang/String;[B[B[BLorg/lumen/client/launcher/ApkSigner;)Ljava/lang/String;";

}  // namespace lumen::apkjni

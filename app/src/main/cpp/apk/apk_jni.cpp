// SPDX-License-Identifier: AGPL-3.0-only
#include "apk/apk_jni.hpp"

#include <string>
#include <vector>

#include "lumen/apk/patcher.hpp"

namespace lumen::apkjni {

namespace {

std::string toString(JNIEnv* env, jstring s) {
  if (!s) return {};
  const char* chars = env->GetStringUTFChars(s, nullptr);
  if (!chars) return {};
  std::string out(chars);
  env->ReleaseStringUTFChars(s, chars);
  return out;
}

std::vector<std::uint8_t> toBytes(JNIEnv* env, jbyteArray a) {
  std::vector<std::uint8_t> out;
  if (!a) return out;
  const jsize n = env->GetArrayLength(a);
  out.resize(static_cast<std::size_t>(n));
  if (n > 0) env->GetByteArrayRegion(a, 0, n, reinterpret_cast<jbyte*>(out.data()));
  return out;
}

jstring message(JNIEnv* env, const std::string& text) { return env->NewStringUTF(text.c_str()); }

}  // namespace

jstring patchApk(JNIEnv* env, jclass, jstring in, jstring out, jboolean patchManifest, jbyteArray loaderDex, jstring libEntry, jbyteArray lib,
                 jbyteArray cert, jbyteArray pub, jobject signer) {
  if (!in || !out || !cert || !pub || !signer) return message(env, "patchApk: a required argument is missing");

  apk::PatchOptions options;
  options.patchManifest = patchManifest == JNI_TRUE;
  options.loaderDex = toBytes(env, loaderDex);
  if (libEntry && lib) {
    apk::NewEntry entry;
    entry.name = toString(env, libEntry);
    entry.data = toBytes(env, lib);
    entry.store = true;
    entry.align = 16384;  // native libraries: page aligned, as zipalign -p does
    options.files.push_back(std::move(entry));
  }

  jclass signerClass = env->GetObjectClass(signer);
  jmethodID signMethod = signerClass ? env->GetMethodID(signerClass, "sign", "([B)[B") : nullptr;
  if (!signMethod) {
    env->ExceptionClear();
    return message(env, "patchApk: the signer has no sign(byte[]) method");
  }

  apk::SigningKey key;
  key.certificateDer = toBytes(env, cert);
  key.publicKeyDer = toBytes(env, pub);
  // The RSA signature is made in Java (Android Keystore keeps the private key; it never reaches native code).
  key.sign = [&](const std::vector<std::uint8_t>& data, std::vector<std::uint8_t>& signature) {
    jbyteArray input = env->NewByteArray(static_cast<jsize>(data.size()));
    if (!input) {
      env->ExceptionClear();
      return false;
    }
    env->SetByteArrayRegion(input, 0, static_cast<jsize>(data.size()), reinterpret_cast<const jbyte*>(data.data()));
    jobject result = env->CallObjectMethod(signer, signMethod, input);
    env->DeleteLocalRef(input);
    if (env->ExceptionCheck()) {  // a Java exception in the signer: report it as a failed signature
      env->ExceptionDescribe();
      env->ExceptionClear();
      return false;
    }
    if (!result) return false;
    signature = toBytes(env, static_cast<jbyteArray>(result));
    env->DeleteLocalRef(result);
    return !signature.empty();
  };

  const apk::PatchResult r = apk::patchAndSignApk(toString(env, in), toString(env, out), options, key);
  return r.ok ? nullptr : message(env, r.error);
}

}  // namespace lumen::apkjni

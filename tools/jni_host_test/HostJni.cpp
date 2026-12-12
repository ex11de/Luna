// SPDX-License-Identifier: AGPL-3.0-only
// Host stand-in for jni_bridge.cpp: registers only Native.patchApk, the part that can run on a PC JVM.
#include <jni.h>

#include "apk/apk_jni.hpp"

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void*) {
  JNIEnv* env = nullptr;
  if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) return JNI_ERR;
  jclass cls = env->FindClass("org/lumen/client/Native");
  if (!cls) return JNI_ERR;
  JNINativeMethod method = {const_cast<char*>("patchApk"), const_cast<char*>(lumen::apkjni::kPatchApkSignature),
                            reinterpret_cast<void*>(lumen::apkjni::patchApk)};
  return env->RegisterNatives(cls, &method, 1) == JNI_OK ? JNI_VERSION_1_6 : JNI_ERR;
}

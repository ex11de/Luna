// SPDX-License-Identifier: AGPL-3.0-only
// JNI entry point. liblumen.so is loaded in two situations:
//  - by the launcher app (or the debug demo): org.lumen.client.Native exists, the app natives are registered;
//  - by the patched game, through the loader dex: that class does not exist there, so the library
//    starts game mode (waits for libminecraftpe.so, hooks eglSwapBuffers) and registers nothing.
#include <android/log.h>
#include <jni.h>

#include <string>

#include "apk/apk_jni.hpp"
#include "demo/demo_jni.hpp"
#include "game/game_mode.hpp"
#include "platform/platform_bridge.hpp"
#include "lumen/client.hpp"
#include "lumen/log.hpp"

#define LUMEN_NATIVE_CLASS "org/lumen/client/Native"

#ifndef LUMEN_VERSION
#define LUMEN_VERSION "dev"
#endif

namespace {

void logcatSink(lumen::LogLevel level, const char* tag, const char* message) {
  static const int kPriority[] = {ANDROID_LOG_DEBUG, ANDROID_LOG_INFO, ANDROID_LOG_WARN, ANDROID_LOG_ERROR};
  __android_log_print(kPriority[static_cast<int>(level)], "Lumen", "[%s] %s", tag, message);
}

// Creates the client and loads the active profile. Safe to call more than once.
jboolean nativeInit(JNIEnv* env, jclass, jstring dataDir) {
  if (!dataDir) return JNI_FALSE;
  const char* chars = env->GetStringUTFChars(dataDir, nullptr);
  if (!chars) return JNI_FALSE;
  const std::string path(chars);
  env->ReleaseStringUTFChars(dataDir, chars);
  if (path.empty()) return JNI_FALSE;

  if (lumen::Client::create(path)) {
    lumen::Client& client = lumen::Client::instance();
    // Later stages register the built-in modules here, before the profile is read.
    const lumen::LoadResult r = client.config.init();
    LUMEN_LOGI("jni", "profile '%s' loaded (status %d, applied %d, ignored %d)",
               client.config.activeProfile().c_str(), static_cast<int>(r.status), r.applied, r.ignored);
  }
  return JNI_TRUE;
}

void nativeShutdown(JNIEnv*, jclass) { lumen::Client::shutdown(); }

jstring nativeVersion(JNIEnv* env, jclass) { return env->NewStringUTF(LUMEN_VERSION); }

const JNINativeMethod kMethods[] = {
    {"init", "(Ljava/lang/String;)Z", reinterpret_cast<void*>(nativeInit)},
    {"shutdown", "()V", reinterpret_cast<void*>(nativeShutdown)},
    {"version", "()Ljava/lang/String;", reinterpret_cast<void*>(nativeVersion)},
    {"patchApk", lumen::apkjni::kPatchApkSignature, reinterpret_cast<void*>(lumen::apkjni::patchApk)},
};

}  // namespace

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void*) {
  lumen::setLogSink(logcatSink);
  lumen::platform::setJavaVm(vm);
  JNIEnv* env = nullptr;
  if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK || !env) return JNI_ERR;

  jclass cls = env->FindClass(LUMEN_NATIVE_CLASS);
  if (!cls) {
    // Not the launcher: we are inside the patched game. Never fail the load here: an error would be
    // caught by the loader and the game would start without us, which is the safe outcome anyway.
    env->ExceptionClear();
    LUMEN_LOGI("jni", "Lumen %s loaded inside the game", LUMEN_VERSION);
    lumen::game::start(LUMEN_VERSION);
    return JNI_VERSION_1_6;
  }
  const jint count = static_cast<jint>(sizeof(kMethods) / sizeof(kMethods[0]));
  if (env->RegisterNatives(cls, kMethods, count) != JNI_OK) {
    env->ExceptionClear();
    LUMEN_LOGE("jni", "RegisterNatives failed");
    return JNI_ERR;
  }
  env->DeleteLocalRef(cls);
  if (!lumen::platform::registerNatives(env)) LUMEN_LOGW("jni", "Platform class not found: assistant services are unavailable");
  lumen::demo::registerNatives(env);  // no-op unless the debug demo classes are present
  LUMEN_LOGI("jni", "Lumen %s loaded", LUMEN_VERSION);
  return JNI_VERSION_1_6;
}

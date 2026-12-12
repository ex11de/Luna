// SPDX-License-Identifier: AGPL-3.0-only
#include "platform/platform_bridge.hpp"

#include <atomic>
#include <mutex>
#include <unordered_map>
#include <utility>

#include "lumen/log.hpp"

namespace lumen::platform {

namespace {

constexpr const char* kTag = "platform";

JavaVM* g_vm = nullptr;
jclass g_class = nullptr;        // global ref: org.lumen.client.Platform
jclass g_stringClass = nullptr;  // global ref: java.lang.String
jmethodID g_post = nullptr;
jmethodID g_encrypt = nullptr;
jmethodID g_decrypt = nullptr;
jmethodID g_requestText = nullptr;

std::atomic<int> g_nextId{1};
std::mutex g_mutex;
std::unordered_map<int, std::function<void(ai::HttpResponse)>> g_http;
std::unordered_map<int, std::function<void(std::optional<std::string>)>> g_text;
std::vector<std::pair<std::function<void(std::optional<std::string>)>, std::optional<std::string>>> g_textDone;

// Attaches the calling thread to the JVM if needed (the game's render thread is a native thread).
struct ScopedEnv {
  JNIEnv* env = nullptr;
  bool attached = false;
  ScopedEnv() {
    if (!g_vm) return;
    const jint r = g_vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6);
    if (r == JNI_EDETACHED) {
      if (g_vm->AttachCurrentThread(&env, nullptr) == JNI_OK) attached = true;
      else env = nullptr;
    }
  }
  ~ScopedEnv() {
    if (attached) g_vm->DetachCurrentThread();
  }
};

jbyteArray toJava(JNIEnv* env, const void* data, std::size_t size) {
  jbyteArray arr = env->NewByteArray(static_cast<jsize>(size));
  if (arr && size > 0) env->SetByteArrayRegion(arr, 0, static_cast<jsize>(size), static_cast<const jbyte*>(data));
  return arr;
}

std::vector<std::uint8_t> fromJava(JNIEnv* env, jbyteArray arr) {
  std::vector<std::uint8_t> out;
  if (!arr) return out;
  const jsize n = env->GetArrayLength(arr);
  out.resize(static_cast<std::size_t>(n));
  if (n > 0) env->GetByteArrayRegion(arr, 0, n, reinterpret_cast<jbyte*>(out.data()));
  return out;
}

// True if a Java exception was pending (it is cleared and logged without its text).
bool javaFailed(JNIEnv* env, const char* what) {
  if (!env->ExceptionCheck()) return false;
  env->ExceptionClear();
  LUMEN_LOGW(kTag, "Java call failed: %s", what);
  return true;
}

void jOnHttpResult(JNIEnv* env, jclass, jint id, jint status, jbyteArray body, jstring error) {
  ai::HttpResponse r;
  r.status = status;
  const std::vector<std::uint8_t> bytes = fromJava(env, body);
  r.body.assign(bytes.begin(), bytes.end());
  if (error) {
    if (const char* chars = env->GetStringUTFChars(error, nullptr)) {
      r.error = chars;
      env->ReleaseStringUTFChars(error, chars);
    }
  }
  std::function<void(ai::HttpResponse)> done;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    auto it = g_http.find(id);
    if (it == g_http.end()) return;
    done = std::move(it->second);
    g_http.erase(it);
  }
  done(std::move(r));  // the session's callback only queues the response
}

void jOnTextResult(JNIEnv* env, jclass, jint id, jbyteArray text) {
  std::optional<std::string> value;
  if (text) {
    const std::vector<std::uint8_t> bytes = fromJava(env, text);
    value = std::string(bytes.begin(), bytes.end());
  }
  std::lock_guard<std::mutex> lock(g_mutex);
  auto it = g_text.find(id);
  if (it == g_text.end()) return;
  g_textDone.emplace_back(std::move(it->second), std::move(value));
  g_text.erase(it);
}

const JNINativeMethod kMethods[] = {
    {"nativeOnHttpResult", "(II[BLjava/lang/String;)V", reinterpret_cast<void*>(jOnHttpResult)},
    {"nativeOnTextResult", "(I[B)V", reinterpret_cast<void*>(jOnTextResult)},
};

}  // namespace

void setJavaVm(JavaVM* vm) { g_vm = vm; }

bool available() { return g_class != nullptr; }

bool registerNatives(JNIEnv* env) {
  jclass local = env->FindClass("org/lumen/client/Platform");
  if (!local) {
    env->ExceptionClear();
    return false;
  }
  jclass str = env->FindClass("java/lang/String");
  if (!str) {
    env->ExceptionClear();
    return false;
  }
  const jint count = static_cast<jint>(sizeof(kMethods) / sizeof(kMethods[0]));
  bool ok = env->RegisterNatives(local, kMethods, count) == JNI_OK;
  if (ok) {
    g_post = env->GetStaticMethodID(local, "post", "(ILjava/lang/String;[Ljava/lang/String;[BI)V");
    g_encrypt = env->GetStaticMethodID(local, "encrypt", "([B)[B");
    g_decrypt = env->GetStaticMethodID(local, "decrypt", "([B)[B");
    g_requestText = env->GetStaticMethodID(local, "requestText", "(ILjava/lang/String;[BZZI)V");
    ok = g_post && g_encrypt && g_decrypt && g_requestText;
  }
  if (!ok) {
    env->ExceptionClear();
    LUMEN_LOGE(kTag, "Platform class is incomplete");
    return false;
  }
  g_class = static_cast<jclass>(env->NewGlobalRef(local));
  g_stringClass = static_cast<jclass>(env->NewGlobalRef(str));
  env->DeleteLocalRef(local);
  env->DeleteLocalRef(str);
  return true;
}

// ------------------------------------------------------------------ HTTP ----

void AndroidHttpTransport::post(const ai::HttpRequest& request, std::function<void(ai::HttpResponse)> done) {
  auto failNow = [&done](const char* why) {
    ai::HttpResponse r;
    r.error = why;
    done(std::move(r));
  };
  ScopedEnv scoped;
  JNIEnv* env = scoped.env;
  if (!env || !g_class) {
    failNow("the Android bridge is not available");
    return;
  }
  const int id = g_nextId.fetch_add(1);
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_http[id] = done;
  }
  jstring url = env->NewStringUTF(request.url.c_str());
  jobjectArray headers = env->NewObjectArray(static_cast<jsize>(request.headers.size() * 2), g_stringClass, nullptr);
  jsize slot = 0;
  for (const auto& h : request.headers) {
    jstring k = env->NewStringUTF(h.first.c_str());
    jstring v = env->NewStringUTF(h.second.c_str());
    env->SetObjectArrayElement(headers, slot++, k);
    env->SetObjectArrayElement(headers, slot++, v);
    env->DeleteLocalRef(k);
    env->DeleteLocalRef(v);
  }
  jbyteArray body = toJava(env, request.body.data(), request.body.size());
  env->CallStaticVoidMethod(g_class, g_post, static_cast<jint>(id), url, headers, body, static_cast<jint>(request.timeoutMs));
  const bool failed = javaFailed(env, "post");
  env->DeleteLocalRef(url);
  env->DeleteLocalRef(headers);
  env->DeleteLocalRef(body);
  if (failed) {
    {
      std::lock_guard<std::mutex> lock(g_mutex);
      g_http.erase(id);
    }
    failNow("could not start the request");
  }
}

// ---------------------------------------------------------------- cipher ----

namespace {

bool callCipher(jmethodID method, const std::vector<std::uint8_t>& in, std::vector<std::uint8_t>& out) {
  ScopedEnv scoped;
  JNIEnv* env = scoped.env;
  if (!env || !g_class) return false;
  jbyteArray arg = toJava(env, in.data(), in.size());
  jobject result = env->CallStaticObjectMethod(g_class, method, arg);
  env->DeleteLocalRef(arg);
  if (javaFailed(env, "cipher") || !result) return false;
  out = fromJava(env, static_cast<jbyteArray>(result));
  env->DeleteLocalRef(result);
  return !out.empty();
}

}  // namespace

bool AndroidCipher::encrypt(const std::vector<std::uint8_t>& plain, std::vector<std::uint8_t>& out) {
  return callCipher(g_encrypt, plain, out);
}

bool AndroidCipher::decrypt(const std::vector<std::uint8_t>& in, std::vector<std::uint8_t>& plain) {
  return callCipher(g_decrypt, in, plain);
}

// ------------------------------------------------------------ text input ----

void AndroidTextInput::request(const TextRequest& request, std::function<void(std::optional<std::string>)> done) {
  ScopedEnv scoped;
  JNIEnv* env = scoped.env;
  if (!env || !g_class) {
    done(std::nullopt);
    return;
  }
  const int id = g_nextId.fetch_add(1);
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_text[id] = done;
  }
  jstring title = env->NewStringUTF(request.title.c_str());
  jbyteArray initial = toJava(env, request.initial.data(), request.initial.size());
  env->CallStaticVoidMethod(g_class, g_requestText, static_cast<jint>(id), title, initial,
                            static_cast<jboolean>(request.secret), static_cast<jboolean>(request.multiline),
                            static_cast<jint>(request.maxBytes));
  const bool failed = javaFailed(env, "requestText");
  env->DeleteLocalRef(title);
  env->DeleteLocalRef(initial);
  if (failed) {
    {
      std::lock_guard<std::mutex> lock(g_mutex);
      g_text.erase(id);
    }
    done(std::nullopt);
  }
}

void AndroidTextInput::pump() {
  decltype(g_textDone) ready;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    ready.swap(g_textDone);
  }
  for (auto& item : ready) item.first(std::move(item.second));
}

}  // namespace lumen::platform

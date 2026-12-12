// SPDX-License-Identifier: AGPL-3.0-only
// Tiny logging facade. The default sink writes to stderr; the Android bridge
// installs a logcat sink. Safe to call from any thread.
#pragma once

namespace lumen {

enum class LogLevel { Debug = 0, Info = 1, Warn = 2, Error = 3 };

using LogSink = void (*)(LogLevel level, const char* tag, const char* message);

// nullptr restores the default stderr sink.
void setLogSink(LogSink sink);
void setMinLogLevel(LogLevel level);

#if defined(__GNUC__) || defined(__clang__)
__attribute__((format(printf, 3, 4)))
#endif
void logf(LogLevel level, const char* tag, const char* fmt, ...);

}  // namespace lumen

#define LUMEN_LOGD(tag, ...) ::lumen::logf(::lumen::LogLevel::Debug, tag, __VA_ARGS__)
#define LUMEN_LOGI(tag, ...) ::lumen::logf(::lumen::LogLevel::Info, tag, __VA_ARGS__)
#define LUMEN_LOGW(tag, ...) ::lumen::logf(::lumen::LogLevel::Warn, tag, __VA_ARGS__)
#define LUMEN_LOGE(tag, ...) ::lumen::logf(::lumen::LogLevel::Error, tag, __VA_ARGS__)

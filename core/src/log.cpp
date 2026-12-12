// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/log.hpp"

#include <atomic>
#include <cstdarg>
#include <cstdio>

namespace lumen {

namespace {

std::atomic<LogSink> g_sink{nullptr};
std::atomic<int> g_minLevel{static_cast<int>(LogLevel::Debug)};

void stderrSink(LogLevel level, const char* tag, const char* message) {
  static const char* const kNames[] = {"D", "I", "W", "E"};
  std::fprintf(stderr, "[%s][%s] %s\n", kNames[static_cast<int>(level)], tag, message);
}

}  // namespace

void setLogSink(LogSink sink) { g_sink.store(sink); }

void setMinLogLevel(LogLevel level) { g_minLevel.store(static_cast<int>(level)); }

void logf(LogLevel level, const char* tag, const char* fmt, ...) {
  if (static_cast<int>(level) < g_minLevel.load()) return;
  char buffer[1024];
  va_list args;
  va_start(args, fmt);
  std::vsnprintf(buffer, sizeof buffer, fmt, args);
  va_end(args);
  LogSink sink = g_sink.load();
  (sink ? sink : stderrSink)(level, tag, buffer);
}

}  // namespace lumen

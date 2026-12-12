// SPDX-License-Identifier: AGPL-3.0-only
// Frames per second from frame times. The number is refreshed twice per second, so the
// HUD does not flicker, and a stall (the app was paused) does not poison the average.
#pragma once

namespace lumen {

class FpsCounter {
 public:
  // Frames longer than this (seconds) are not frames of the game but a pause: they restart
  // the measurement instead of being averaged in.
  static constexpr double kMaxFrameSeconds = 2.0;

  explicit FpsCounter(double intervalSeconds = 0.5) : interval_(intervalSeconds > 0.01 ? intervalSeconds : 0.5) {}

  // Feed the duration of the frame that just finished. Zero, negative, NaN and infinite values are ignored.
  void addFrame(double dt);

  // Last published values; 0 until the first interval has passed.
  int fps() const { return fps_; }
  double frameMs() const { return frameMs_; }
  bool hasValue() const { return fps_ > 0; }

  void reset();

 private:
  double interval_;
  double elapsed_ = 0.0;
  int frames_ = 0;
  int fps_ = 0;
  double frameMs_ = 0.0;
};

}  // namespace lumen

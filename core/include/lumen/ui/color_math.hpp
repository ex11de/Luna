// SPDX-License-Identifier: AGPL-3.0-only
// HSV helpers for the color picker.
#pragma once

#include <cstdint>

#include "lumen/setting.hpp"

namespace lumen::ui {

struct Hsv {
  float h = 0.f;  // 0..1 (wraps), hue of gray colors is 0
  float s = 0.f;  // 0..1
  float v = 0.f;  // 0..1
};

Hsv rgbToHsv(float r, float g, float b);
void hsvToRgb(Hsv hsv, float& r, float& g, float& b);
Hsv hsvFromColor(Color c);
Color colorFromHsv(Hsv hsv, std::uint8_t alpha = 255);

}  // namespace lumen::ui

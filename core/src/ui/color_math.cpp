// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/ui/color_math.hpp"

#include <algorithm>
#include <cmath>

#include "lumen/ui/anim.hpp"

namespace lumen::ui {

Hsv rgbToHsv(float r, float g, float b) {
  const float mx = std::max({r, g, b});
  const float mn = std::min({r, g, b});
  const float d = mx - mn;
  Hsv out;
  out.v = mx;
  out.s = mx <= 0.f ? 0.f : d / mx;
  if (d <= 1e-6f) return out;
  float h;
  if (mx == r) h = std::fmod((g - b) / d, 6.f);
  else if (mx == g) h = (b - r) / d + 2.f;
  else h = (r - g) / d + 4.f;
  h /= 6.f;
  if (h < 0.f) h += 1.f;
  out.h = h;
  return out;
}

void hsvToRgb(Hsv hsv, float& r, float& g, float& b) {
  float h = hsv.h - std::floor(hsv.h);  // wrap into [0,1)
  const float s = clamp01(hsv.s), v = clamp01(hsv.v);
  const float scaled = h * 6.f;
  const int sector = static_cast<int>(scaled) % 6;
  const float f = scaled - std::floor(scaled);
  const float p = v * (1.f - s);
  const float q = v * (1.f - s * f);
  const float t = v * (1.f - s * (1.f - f));
  switch (sector) {
    case 0: r = v; g = t; b = p; break;
    case 1: r = q; g = v; b = p; break;
    case 2: r = p; g = v; b = t; break;
    case 3: r = p; g = q; b = v; break;
    case 4: r = t; g = p; b = v; break;
    default: r = v; g = p; b = q; break;
  }
}

Hsv hsvFromColor(Color c) { return rgbToHsv(c.rf(), c.gf(), c.bf()); }

Color colorFromHsv(Hsv hsv, std::uint8_t alpha) {
  float r, g, b;
  hsvToRgb(hsv, r, g, b);
  Color c = Color::fromFloats(r, g, b);
  c.a = alpha;
  return c;
}

}  // namespace lumen::ui

// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/ui/theme.hpp"

#include <algorithm>
#include <cmath>

#include "lumen/ui/anim.hpp"

namespace lumen::ui {

namespace {

std::uint8_t mixChannel(std::uint8_t a, std::uint8_t b, float t) {
  const float v = static_cast<float>(a) + (static_cast<float>(b) - static_cast<float>(a)) * t;
  return static_cast<std::uint8_t>(std::clamp(v + 0.5f, 0.f, 255.f));
}

float linear(std::uint8_t c8) {
  const float c = static_cast<float>(c8) / 255.f;
  return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

}  // namespace

Color mix(Color a, Color b, float t) {
  t = clamp01(t);
  return Color{mixChannel(a.r, b.r, t), mixChannel(a.g, b.g, t), mixChannel(a.b, b.b, t),
               mixChannel(a.a, b.a, t)};
}

Color withAlpha(Color c, float alpha01) {
  c.a = static_cast<std::uint8_t>(std::clamp(static_cast<float>(c.a) * alpha01 + 0.5f, 0.f, 255.f));
  return c;
}

float luminance(Color c) { return 0.2126f * linear(c.r) + 0.7152f * linear(c.g) + 0.0722f * linear(c.b); }

float contrastRatio(Color a, Color b) {
  const float la = luminance(a), lb = luminance(b);
  return (std::max(la, lb) + 0.05f) / (std::min(la, lb) + 0.05f);
}

Theme lightTheme(Color accent, float opacity) {
  Theme t;
  accent.a = 255;
  t.background = withAlpha(Color::rgba(255, 255, 255), std::clamp(opacity, 0.5f, 1.f));
  t.surface = Color::rgba(245, 246, 248);
  t.surfaceHover = Color::rgba(236, 238, 242);
  t.border = Color::rgba(227, 229, 234);
  t.text = Color::rgba(21, 23, 28);
  t.textDim = Color::rgba(107, 114, 128);
  t.accent = accent;
  // White text on a very light accent would be unreadable: switch to dark text then.
  t.textOnAccent = contrastRatio(Color::rgba(255, 255, 255), accent) >= 3.f ? Color::rgba(255, 255, 255)
                                                                           : Color::rgba(21, 23, 28);
  t.accentSoft = withAlpha(accent, 0.14f);
  t.track = Color::rgba(213, 216, 223);
  t.shadow = Color::rgba(16, 24, 40, 255);
  t.success = Color::rgba(34, 179, 105);
  t.scrim = Color::rgba(10, 14, 22, 255);
  return t;
}

}  // namespace lumen::ui

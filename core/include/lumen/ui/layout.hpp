// SPDX-License-Identifier: AGPL-3.0-only
// Responsive layout of the menu window. Pure geometry, no rendering.
//
//  * portrait : header, then a horizontal tab bar, then the scrolling content
//  * landscape: header, then a vertical tab sidebar on the left and the content on the right
// All outputs are in pixels; `dp(v)` converts density-independent units.
#pragma once

namespace lumen::ui {

struct Rect {
  float x = 0.f, y = 0.f, w = 0.f, h = 0.f;
  float right() const { return x + w; }
  float bottom() const { return y + h; }
  bool contains(float px, float py) const { return px >= x && px < x + w && py >= y && py < y + h; }
  // True if this rect lies inside `outer` (small tolerance for rounding).
  bool inside(const Rect& outer, float eps = 0.01f) const {
    return x >= outer.x - eps && y >= outer.y - eps && right() <= outer.right() + eps &&
           bottom() <= outer.bottom() + eps;
  }
  Rect inset(float d) const { return Rect{x + d, y + d, w - 2.f * d, h - 2.f * d}; }
};

struct LayoutInput {
  float displayW = 0.f, displayH = 0.f;  // pixels
  float density = 1.f;                   // pixels per dp (Android: dpi / 160)
  float userScale = 1.f;                 // user preference, clamped to 0.5..2
  float insetLeft = 0.f, insetTop = 0.f, insetRight = 0.f, insetBottom = 0.f;  // notch / bars, pixels
};

struct Layout {
  bool valid = false;
  bool landscape = false;
  bool tabsVertical = false;
  float scale = 1.f;  // final pixels per dp
  Rect panel, header, tabs, content;
  float dp(float v) const { return v * scale; }
};

inline constexpr float kHeaderDp = 52.f;
inline constexpr float kTabBarDp = 44.f;
inline constexpr float kSidebarDp = 128.f;

Layout computeLayout(const LayoutInput& in);

}  // namespace lumen::ui

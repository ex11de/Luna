// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/ui/layout.hpp"

#include <algorithm>

namespace lumen::ui {

Layout computeLayout(const LayoutInput& in) {
  Layout out;
  const float usableX = in.insetLeft;
  const float usableY = in.insetTop;
  const float usableW = in.displayW - in.insetLeft - in.insetRight;
  const float usableH = in.displayH - in.insetTop - in.insetBottom;
  if (usableW < 16.f || usableH < 16.f || in.density <= 0.f) return out;  // nothing sensible to draw

  out.landscape = usableW > usableH;
  out.tabsVertical = out.landscape;
  out.scale = std::clamp(in.density * std::clamp(in.userScale, 0.5f, 2.f), 0.5f, 8.f);
  const float s = out.scale;
  const float wdp = usableW / s;
  const float hdp = usableH / s;

  float pw, ph;
  if (out.landscape) {
    pw = std::min(wdp - 24.f, 760.f);
    ph = std::min(hdp - 16.f, 460.f);
  } else {
    pw = std::min(wdp - 16.f, 480.f);
    ph = std::min(hdp - 48.f, 780.f);
  }
  pw = std::clamp(pw, std::min(wdp, 200.f), wdp);  // never wider than the screen
  ph = std::clamp(ph, std::min(hdp, 200.f), hdp);

  out.panel = Rect{usableX + (usableW - pw * s) / 2.f, usableY + (usableH - ph * s) / 2.f, pw * s, ph * s};
  const Rect& p = out.panel;
  out.header = Rect{p.x, p.y, p.w, kHeaderDp * s};
  if (out.tabsVertical) {
    const float side = std::min(kSidebarDp * s, p.w * 0.35f);
    out.tabs = Rect{p.x, p.y + out.header.h, side, p.h - out.header.h};
    out.content = Rect{p.x + side, p.y + out.header.h, p.w - side, p.h - out.header.h};
  } else {
    out.tabs = Rect{p.x, p.y + out.header.h, p.w, kTabBarDp * s};
    const float top = out.header.h + out.tabs.h;
    out.content = Rect{p.x, p.y + top, p.w, p.h - top};
  }
  out.valid = true;
  return out;
}

}  // namespace lumen::ui

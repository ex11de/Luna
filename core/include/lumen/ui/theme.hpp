// SPDX-License-Identifier: AGPL-3.0-only
// Light theme tokens. White is the base color; the accent is user-configurable.
// All sizes are in dp (density-independent pixels), the layout converts them.
#pragma once

#include "lumen/setting.hpp"

namespace lumen::ui {

struct Theme {
  Color background;     // panel
  Color surface;        // cards / rows
  Color surfaceHover;   // pressed / hovered rows
  Color border;
  Color text;
  Color textDim;
  Color textOnAccent;
  Color accent;
  Color accentSoft;     // translucent accent for selections
  Color track;          // switch / slider track (off)
  Color shadow;
  Color success;
  Color scrim;          // dimming layer behind the panel

  float radius = 16.f;      // panel corner radius
  float cardRadius = 12.f;
  float padding = 14.f;     // horizontal content padding
  float borderWidth = 1.f;
};

// 0..1 linear mix of two colors (all four channels).
Color mix(Color a, Color b, float t);
// Multiplies the alpha channel by `alpha01`.
Color withAlpha(Color c, float alpha01);
// WCAG relative luminance and contrast ratio (1..21).
float luminance(Color c);
float contrastRatio(Color a, Color b);

// `opacity` (0.5..1) is applied to the panel background only.
Theme lightTheme(Color accent, float opacity = 1.f);

}  // namespace lumen::ui

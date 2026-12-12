// SPDX-License-Identifier: AGPL-3.0-only
// Heights of menu rows, shared by the drawing code and the scroll bounds so the
// two can never disagree. All values are in dp.
#pragma once

#include <string>
#include <vector>

#include "lumen/module.hpp"
#include "lumen/setting.hpp"

namespace lumen::ui {

inline constexpr float kRowBoolDp = 44.f;
inline constexpr float kRowSliderDp = 60.f;
inline constexpr float kRowChoiceDp = 44.f;
inline constexpr float kOptionDp = 38.f;       // one entry of an open dropdown
inline constexpr float kRowColorDp = 44.f;
inline constexpr float kColorPopupDp = 176.f;  // SV square 96 + hue 16 + alpha 16 + hex 20 + gaps
inline constexpr float kRowKeyDp = 44.f;
inline constexpr float kRowTextDp = 44.f;
inline constexpr float kRowGapDp = 6.f;
inline constexpr float kCardHeaderDp = 56.f;
inline constexpr float kCardGapDp = 10.f;
inline constexpr float kCardPadDp = 8.f;

// "module.setting"
std::string settingPath(const Module& module, const Setting& setting);

// Settings that are shown right now: not hidden and passing showIf().
std::vector<Setting*> visibleSettings(Module& module);
std::vector<const Setting*> visibleSettings(const Module& module);

// `popupOpen`: the inline editor of this setting (dropdown / color picker) is open.
float settingHeightDp(const Setting& setting, bool popupOpen);

// Height of all visible settings of a module including the card padding.
// 0 when there is nothing to show. `openPopupPath` is MenuState::popupPath.
float settingsBlockHeightDp(const Module& module, const std::string& openPopupPath);

// Decimals shown for a slider with this step (1 -> 0, 0.1 -> 1, 0.01 -> 2, ...).
int valueDecimals(double step);
// "6.0", "250", ... for Int / Float settings; the JSON text for the others.
std::string formatValue(const Setting& setting);

}  // namespace lumen::ui

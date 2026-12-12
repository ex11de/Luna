// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/ui/measure.hpp"

#include <cstdio>

namespace lumen::ui {

std::string settingPath(const Module& module, const Setting& setting) {
  return module.id() + "." + setting.id();
}

std::vector<Setting*> visibleSettings(Module& module) {
  std::vector<Setting*> out;
  for (const auto& s : module.settings())
    if (s->isVisible()) out.push_back(s.get());
  return out;
}

std::vector<const Setting*> visibleSettings(const Module& module) {
  std::vector<const Setting*> out;
  for (const auto& s : module.settings())
    if (s->isVisible()) out.push_back(s.get());
  return out;
}

float settingHeightDp(const Setting& s, bool popupOpen) {
  switch (s.type()) {
    case SettingType::Bool: return kRowBoolDp;
    case SettingType::Int:
    case SettingType::Float: return kRowSliderDp;
    case SettingType::Choice:
      return kRowChoiceDp + (popupOpen ? static_cast<float>(s.options().size()) * kOptionDp : 0.f);
    case SettingType::Color: return kRowColorDp + (popupOpen ? kColorPopupDp : 0.f);
    case SettingType::Key: return kRowKeyDp;
    case SettingType::Text: return kRowTextDp;
  }
  return kRowBoolDp;
}

float settingsBlockHeightDp(const Module& module, const std::string& openPopupPath) {
  const auto list = visibleSettings(module);
  if (list.empty()) return 0.f;
  float h = 2.f * kCardPadDp;
  for (std::size_t i = 0; i < list.size(); ++i) {
    if (i) h += kRowGapDp;
    h += settingHeightDp(*list[i], openPopupPath == settingPath(module, *list[i]));
  }
  return h;
}

int valueDecimals(double step) {
  if (step >= 1.0 - 1e-9) return 0;
  if (step >= 0.1 - 1e-9) return 1;
  if (step >= 0.01 - 1e-9) return 2;
  return 3;
}

std::string formatValue(const Setting& s) {
  char buf[48];
  switch (s.type()) {
    case SettingType::Int:
      std::snprintf(buf, sizeof buf, "%d", s.asInt());
      return buf;
    case SettingType::Float:
      std::snprintf(buf, sizeof buf, "%.*f", valueDecimals(s.step()), static_cast<double>(s.asFloat()));
      return buf;
    default: {
      const json::Value v = s.toJson();
      return v.isString() ? v.str() : v.dump();
    }
  }
}

}  // namespace lumen::ui

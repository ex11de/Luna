// SPDX-License-Identifier: AGPL-3.0-only
// Typed, validated module settings.
//
// A Setting owns its value, default, limits and metadata. Every write goes
// through validation (clamping, option range, UTF-8-safe truncation), and
// returns true only if the stored value actually changed.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "lumen/input.hpp"
#include "lumen/json.hpp"

namespace lumen {

// 8-bit RGBA. Stored quantized so that save/load round-trips are exact.
struct Color {
  std::uint8_t r = 255, g = 255, b = 255, a = 255;

  static Color rgba(std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a = 255) {
    return Color{r, g, b, a};
  }
  // Components in 0..1, clamped.
  static Color fromFloats(float r, float g, float b, float a = 1.f);
  // ImGui IM_COL32 layout: 0xAABBGGRR.
  static Color fromAbgr(std::uint32_t v);
  // "#RGB", "#RRGGBB" or "#RRGGBBAA" (leading '#' optional).
  static std::optional<Color> fromHex(std::string_view text);

  std::uint32_t abgr() const;
  float rf() const { return static_cast<float>(r) / 255.f; }
  float gf() const { return static_cast<float>(g) / 255.f; }
  float bf() const { return static_cast<float>(b) / 255.f; }
  float af() const { return static_cast<float>(a) / 255.f; }
  // "#RRGGBB" when opaque, "#RRGGBBAA" otherwise.
  std::string hex() const;

  bool operator==(const Color&) const = default;
};

enum class SettingType { Bool, Int, Float, Color, Choice, Key, Text };
const char* settingTypeName(SettingType type);

// Ids are lower_snake_case: [a-z0-9_]+ . They appear in config files and in
// "module.setting" paths, so they must stay stable between versions.
bool isValidId(std::string_view id);
std::string sanitizeId(std::string_view id);

class Setting {
 public:
  using Listener = std::function<void(Setting&)>;
  using Predicate = std::function<bool()>;

  static Setting makeBool(std::string id, std::string label, bool def);
  static Setting makeInt(std::string id, std::string label, int def, int min, int max, int step = 1);
  static Setting makeFloat(std::string id, std::string label, float def, float min, float max,
                           float step = 0.01f);
  static Setting makeColor(std::string id, std::string label, Color def);
  static Setting makeChoice(std::string id, std::string label, std::vector<std::string> options,
                            int defIndex = 0);
  static Setting makeKey(std::string id, std::string label, KeyCode def = kNoKey);
  static Setting makeText(std::string id, std::string label, std::string def,
                          std::size_t maxBytes = 256);

  // --- metadata ---
  SettingType type() const { return type_; }
  const std::string& id() const { return id_; }
  const std::string& label() const { return label_; }
  const std::string& description() const { return description_; }
  Setting& describe(std::string text);
  // Hidden settings are persisted but not shown in menus or offered to the AI
  // (HUD positions, window layout, ...).
  Setting& hidden(bool value = true);
  bool isHidden() const { return hidden_; }
  // Conditional visibility, e.g. "outline width" only while "outline" is on.
  Setting& showIf(Predicate predicate);
  bool isVisible() const { return !hidden_ && (!visibleIf_ || visibleIf_()); }

  double minimum() const { return min_; }
  double maximum() const { return max_; }
  double step() const { return step_; }
  const std::vector<std::string>& options() const { return options_; }
  std::size_t maxBytes() const { return maxBytes_; }

  // --- typed getters (return a neutral value when the type does not match) ---
  bool asBool() const;
  int asInt() const;
  float asFloat() const;
  Color asColor() const;
  int choiceIndex() const;
  const std::string& choiceName() const;
  KeyCode asKey() const;
  const std::string& asText() const;

  // --- typed setters: false when the type does not match / value rejected /
  //     nothing changed. Listener fires only when the value changed. ---
  bool setBool(bool v);
  bool setInt(int v);          // clamped
  bool setFloat(float v);      // clamped, NaN / inf rejected
  bool setColor(Color v);
  bool setChoice(int index);   // out of range rejected
  bool setChoiceByName(std::string_view name);
  bool setKey(KeyCode key);    // < kNoKey rejected
  bool setText(std::string v); // truncated to maxBytes on a UTF-8 boundary

  // --- JSON ---
  json::Value toJson() const;
  // Accepts only well-formed values for this type (numbers are clamped).
  // Returns false and leaves the value untouched otherwise.
  bool fromJson(const json::Value& v);
  // What fromJson would store, without storing it.
  std::optional<json::Value> normalize(const json::Value& v) const;
  // Metadata + current value for menus and for the AI function schema.
  json::Value describeJson() const;

  void reset();
  bool isDefault() const { return value_ == default_; }

  void setListener(Listener listener) { listener_ = std::move(listener); }

 private:
  using Variant = std::variant<bool, int, float, Color, std::string>;

  Setting(SettingType type, std::string id, std::string label);
  bool assign(Variant v);
  std::optional<Variant> parse(const json::Value& v) const;
  json::Value jsonOf(const Variant& v) const;

  SettingType type_;
  std::string id_;
  std::string label_;
  std::string description_;
  bool hidden_ = false;
  Predicate visibleIf_;
  Listener listener_;

  Variant value_;
  Variant default_;
  double min_ = 0, max_ = 0, step_ = 0;
  std::vector<std::string> options_;
  std::size_t maxBytes_ = 0;
};

}  // namespace lumen

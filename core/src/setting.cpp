// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/setting.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace lumen {

// ---------------------------------------------------------------- Color ----

namespace {

std::uint8_t quantize(float f) {
  if (!(f > 0.f)) return 0;  // also catches NaN
  if (f >= 1.f) return 255;
  return static_cast<std::uint8_t>(f * 255.f + 0.5f);
}

int hexDigit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

// Shortest decimal that converts back to exactly this float, returned as a
// double so that the JSON writer prints "0.1" instead of "0.10000000149011612".
double floatToJsonDouble(float f) {
  char buf[32];
  for (int prec = 1; prec <= 9; ++prec) {
    std::snprintf(buf, sizeof buf, "%.*g", prec, static_cast<double>(f));
    if (std::strtof(buf, nullptr) == f) break;
  }
  return std::strtod(buf, nullptr);
}

std::string truncateUtf8(std::string s, std::size_t maxBytes) {
  if (s.size() <= maxBytes) return s;
  std::size_t cut = maxBytes;
  while (cut > 0 && (static_cast<unsigned char>(s[cut]) & 0xC0) == 0x80) --cut;
  s.resize(cut);
  return s;
}

}  // namespace

Color Color::fromFloats(float r, float g, float b, float a) {
  return Color{quantize(r), quantize(g), quantize(b), quantize(a)};
}

Color Color::fromAbgr(std::uint32_t v) {
  return Color{static_cast<std::uint8_t>(v & 0xFF), static_cast<std::uint8_t>((v >> 8) & 0xFF),
               static_cast<std::uint8_t>((v >> 16) & 0xFF), static_cast<std::uint8_t>((v >> 24) & 0xFF)};
}

std::uint32_t Color::abgr() const {
  return (static_cast<std::uint32_t>(a) << 24) | (static_cast<std::uint32_t>(b) << 16) |
         (static_cast<std::uint32_t>(g) << 8) | static_cast<std::uint32_t>(r);
}

std::optional<Color> Color::fromHex(std::string_view s) {
  if (!s.empty() && s.front() == '#') s.remove_prefix(1);
  if (s.size() != 3 && s.size() != 6 && s.size() != 8) return std::nullopt;
  int d[8];
  for (std::size_t i = 0; i < s.size(); ++i) {
    d[i] = hexDigit(s[i]);
    if (d[i] < 0) return std::nullopt;
  }
  Color c;
  if (s.size() == 3) {
    c.r = static_cast<std::uint8_t>(d[0] * 17);
    c.g = static_cast<std::uint8_t>(d[1] * 17);
    c.b = static_cast<std::uint8_t>(d[2] * 17);
  } else {
    c.r = static_cast<std::uint8_t>(d[0] * 16 + d[1]);
    c.g = static_cast<std::uint8_t>(d[2] * 16 + d[3]);
    c.b = static_cast<std::uint8_t>(d[4] * 16 + d[5]);
    if (s.size() == 8) c.a = static_cast<std::uint8_t>(d[6] * 16 + d[7]);
  }
  return c;
}

std::string Color::hex() const {
  char buf[16];
  if (a == 255) std::snprintf(buf, sizeof buf, "#%02x%02x%02x", r, g, b);
  else std::snprintf(buf, sizeof buf, "#%02x%02x%02x%02x", r, g, b, a);
  return buf;
}

// ------------------------------------------------------------------ ids ----

const char* settingTypeName(SettingType type) {
  switch (type) {
    case SettingType::Bool: return "bool";
    case SettingType::Int: return "int";
    case SettingType::Float: return "float";
    case SettingType::Color: return "color";
    case SettingType::Choice: return "choice";
    case SettingType::Key: return "key";
    case SettingType::Text: return "text";
  }
  return "unknown";
}

bool isValidId(std::string_view id) {
  if (id.empty() || id.size() > 48) return false;
  for (char c : id)
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
  return true;
}

std::string sanitizeId(std::string_view id) {
  std::string out;
  for (char c : id) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
    out += ok ? c : '_';
    if (out.size() == 48) break;
  }
  return out.empty() ? std::string("unnamed") : out;
}

// -------------------------------------------------------------- Setting ----

Setting::Setting(SettingType type, std::string id, std::string label)
    : type_(type), id_(std::move(id)), label_(std::move(label)) {}

Setting Setting::makeBool(std::string id, std::string label, bool def) {
  Setting s(SettingType::Bool, std::move(id), std::move(label));
  s.value_ = s.default_ = Variant(std::in_place_type<bool>, def);
  return s;
}

Setting Setting::makeInt(std::string id, std::string label, int def, int min, int max, int step) {
  Setting s(SettingType::Int, std::move(id), std::move(label));
  if (min > max) std::swap(min, max);
  s.min_ = min;
  s.max_ = max;
  s.step_ = step > 0 ? step : 1;
  s.value_ = s.default_ = Variant(std::in_place_type<int>, std::clamp(def, min, max));
  return s;
}

Setting Setting::makeFloat(std::string id, std::string label, float def, float min, float max,
                           float step) {
  Setting s(SettingType::Float, std::move(id), std::move(label));
  if (min > max) std::swap(min, max);
  s.min_ = min;
  s.max_ = max;
  s.step_ = step > 0.f ? step : 0.01f;
  s.value_ = s.default_ = Variant(std::in_place_type<float>, std::clamp(def, min, max));
  return s;
}

Setting Setting::makeColor(std::string id, std::string label, Color def) {
  Setting s(SettingType::Color, std::move(id), std::move(label));
  s.value_ = s.default_ = Variant(std::in_place_type<Color>, def);
  return s;
}

Setting Setting::makeChoice(std::string id, std::string label, std::vector<std::string> options,
                            int defIndex) {
  Setting s(SettingType::Choice, std::move(id), std::move(label));
  if (options.empty()) options.push_back("Default");
  s.options_ = std::move(options);
  defIndex = std::clamp(defIndex, 0, static_cast<int>(s.options_.size()) - 1);
  s.value_ = s.default_ = Variant(std::in_place_type<int>, defIndex);
  return s;
}

Setting Setting::makeKey(std::string id, std::string label, KeyCode def) {
  Setting s(SettingType::Key, std::move(id), std::move(label));
  if (def < kNoKey) def = kNoKey;
  s.value_ = s.default_ = Variant(std::in_place_type<int>, static_cast<int>(def));
  return s;
}

Setting Setting::makeText(std::string id, std::string label, std::string def, std::size_t maxBytes) {
  Setting s(SettingType::Text, std::move(id), std::move(label));
  s.maxBytes_ = maxBytes;
  s.value_ = s.default_ = Variant(std::in_place_type<std::string>, truncateUtf8(std::move(def), maxBytes));
  return s;
}

Setting& Setting::describe(std::string text) {
  description_ = std::move(text);
  return *this;
}

Setting& Setting::hidden(bool value) {
  hidden_ = value;
  return *this;
}

Setting& Setting::showIf(Predicate predicate) {
  visibleIf_ = std::move(predicate);
  return *this;
}

bool Setting::asBool() const {
  const bool* p = std::get_if<bool>(&value_);
  return type_ == SettingType::Bool && p && *p;
}

int Setting::asInt() const {
  const int* p = std::get_if<int>(&value_);
  return (type_ == SettingType::Int && p) ? *p : 0;
}

float Setting::asFloat() const {
  const float* p = std::get_if<float>(&value_);
  return (type_ == SettingType::Float && p) ? *p : 0.f;
}

Color Setting::asColor() const {
  const Color* p = std::get_if<Color>(&value_);
  return (type_ == SettingType::Color && p) ? *p : Color{};
}

int Setting::choiceIndex() const {
  const int* p = std::get_if<int>(&value_);
  return (type_ == SettingType::Choice && p) ? *p : 0;
}

const std::string& Setting::choiceName() const {
  static const std::string empty;
  if (type_ != SettingType::Choice) return empty;
  const int i = choiceIndex();
  return (i >= 0 && static_cast<std::size_t>(i) < options_.size()) ? options_[static_cast<std::size_t>(i)] : empty;
}

KeyCode Setting::asKey() const {
  const int* p = std::get_if<int>(&value_);
  return (type_ == SettingType::Key && p) ? static_cast<KeyCode>(*p) : kNoKey;
}

const std::string& Setting::asText() const {
  static const std::string empty;
  const std::string* p = std::get_if<std::string>(&value_);
  return (type_ == SettingType::Text && p) ? *p : empty;
}

bool Setting::assign(Variant v) {
  if (value_ == v) return false;
  value_ = std::move(v);
  if (listener_) listener_(*this);
  return true;
}

bool Setting::setBool(bool v) {
  if (type_ != SettingType::Bool) return false;
  return assign(Variant(std::in_place_type<bool>, v));
}

bool Setting::setInt(int v) {
  if (type_ != SettingType::Int) return false;
  v = std::clamp(v, static_cast<int>(min_), static_cast<int>(max_));
  return assign(Variant(std::in_place_type<int>, v));
}

bool Setting::setFloat(float v) {
  if (type_ != SettingType::Float || !std::isfinite(v)) return false;
  v = std::clamp(v, static_cast<float>(min_), static_cast<float>(max_));
  return assign(Variant(std::in_place_type<float>, v));
}

bool Setting::setColor(Color v) {
  if (type_ != SettingType::Color) return false;
  return assign(Variant(std::in_place_type<Color>, v));
}

bool Setting::setChoice(int index) {
  if (type_ != SettingType::Choice) return false;
  if (index < 0 || static_cast<std::size_t>(index) >= options_.size()) return false;
  return assign(Variant(std::in_place_type<int>, index));
}

bool Setting::setChoiceByName(std::string_view name) {
  if (type_ != SettingType::Choice) return false;
  for (std::size_t i = 0; i < options_.size(); ++i)
    if (options_[i] == name) return setChoice(static_cast<int>(i));
  return false;
}

bool Setting::setKey(KeyCode key) {
  if (type_ != SettingType::Key || key < kNoKey) return false;
  return assign(Variant(std::in_place_type<int>, static_cast<int>(key)));
}

bool Setting::setText(std::string v) {
  if (type_ != SettingType::Text) return false;
  return assign(Variant(std::in_place_type<std::string>, truncateUtf8(std::move(v), maxBytes_)));
}

void Setting::reset() { assign(default_); }

std::optional<Setting::Variant> Setting::parse(const json::Value& v) const {
  switch (type_) {
    case SettingType::Bool:
      if (!v.isBool()) return std::nullopt;
      return Variant(std::in_place_type<bool>, v.asBool());
    case SettingType::Int: {
      if (!v.isIntegral()) return std::nullopt;
      const std::int64_t x = std::clamp<std::int64_t>(v.asInt(), static_cast<std::int64_t>(min_),
                                                      static_cast<std::int64_t>(max_));
      return Variant(std::in_place_type<int>, static_cast<int>(x));
    }
    case SettingType::Float: {
      if (!v.isNumber()) return std::nullopt;
      const double d = v.asDouble();
      if (!std::isfinite(d)) return std::nullopt;
      return Variant(std::in_place_type<float>, static_cast<float>(std::clamp(d, min_, max_)));
    }
    case SettingType::Color: {
      if (!v.isString()) return std::nullopt;
      auto c = Color::fromHex(v.str());
      if (!c) return std::nullopt;
      return Variant(std::in_place_type<Color>, *c);
    }
    case SettingType::Choice: {
      if (!v.isString()) return std::nullopt;
      for (std::size_t i = 0; i < options_.size(); ++i)
        if (options_[i] == v.str()) return Variant(std::in_place_type<int>, static_cast<int>(i));
      return std::nullopt;
    }
    case SettingType::Key: {
      if (v.isString()) {
        auto k = keyFromName(v.str());
        if (!k) return std::nullopt;
        return Variant(std::in_place_type<int>, static_cast<int>(*k));
      }
      if (v.isIntegral()) {
        const std::int64_t k = v.asInt();
        if (k < kNoKey || k > std::numeric_limits<std::int32_t>::max()) return std::nullopt;
        return Variant(std::in_place_type<int>, static_cast<int>(k));
      }
      return std::nullopt;
    }
    case SettingType::Text:
      if (!v.isString()) return std::nullopt;
      return Variant(std::in_place_type<std::string>, truncateUtf8(v.str(), maxBytes_));
  }
  return std::nullopt;
}

json::Value Setting::jsonOf(const Variant& v) const {
  switch (type_) {
    case SettingType::Bool: return json::Value(std::get<bool>(v));
    case SettingType::Int: return json::Value(std::get<int>(v));
    case SettingType::Float: return json::Value(floatToJsonDouble(std::get<float>(v)));
    case SettingType::Color: return json::Value(std::get<Color>(v).hex());
    case SettingType::Choice: {
      const int i = std::get<int>(v);
      const bool ok = i >= 0 && static_cast<std::size_t>(i) < options_.size();
      return json::Value(ok ? options_[static_cast<std::size_t>(i)] : std::string());
    }
    case SettingType::Key: return json::Value(keyName(static_cast<KeyCode>(std::get<int>(v))));
    case SettingType::Text: return json::Value(std::get<std::string>(v));
  }
  return json::Value();
}

json::Value Setting::toJson() const { return jsonOf(value_); }

bool Setting::fromJson(const json::Value& v) {
  auto parsed = parse(v);
  if (!parsed) return false;
  assign(std::move(*parsed));
  return true;
}

std::optional<json::Value> Setting::normalize(const json::Value& v) const {
  auto parsed = parse(v);
  if (!parsed) return std::nullopt;
  return jsonOf(*parsed);
}

json::Value Setting::describeJson() const {
  json::Value o = json::Value::object();
  o["id"] = id_;
  o["label"] = label_;
  if (!description_.empty()) o["description"] = description_;
  o["type"] = settingTypeName(type_);
  o["value"] = toJson();
  o["default"] = jsonOf(default_);
  switch (type_) {
    case SettingType::Int:
      o["min"] = static_cast<int>(min_);
      o["max"] = static_cast<int>(max_);
      o["step"] = static_cast<int>(step_);
      break;
    case SettingType::Float:
      o["min"] = floatToJsonDouble(static_cast<float>(min_));
      o["max"] = floatToJsonDouble(static_cast<float>(max_));
      o["step"] = floatToJsonDouble(static_cast<float>(step_));
      break;
    case SettingType::Choice: {
      json::Value arr = json::Value::array();
      for (const auto& opt : options_) arr.push(opt);
      o["options"] = std::move(arr);
      break;
    }
    case SettingType::Text:
      o["max_bytes"] = static_cast<std::int64_t>(maxBytes_);
      break;
    case SettingType::Key:
      o["format"] = "key name such as G, F5, Space, Mouse2, WheelUp, Btn3 or None";
      break;
    case SettingType::Color:
      o["format"] = "#RRGGBB or #RRGGBBAA";
      break;
    case SettingType::Bool:
      break;
  }
  return o;
}

}  // namespace lumen

// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/input.hpp"

#include <cctype>
#include <cstdlib>

namespace lumen {

namespace {

struct NamedKey {
  KeyCode code;
  const char* name;
};

// Values are Android AKEYCODE_* constants.
constexpr NamedKey kNamed[] = {
    {62, "Space"},      {66, "Enter"},     {61, "Tab"},        {111, "Esc"},
    {67, "Backspace"},  {112, "Delete"},   {59, "LShift"},     {60, "RShift"},
    {113, "LCtrl"},     {114, "RCtrl"},    {57, "LAlt"},       {58, "RAlt"},
    {19, "Up"},         {20, "Down"},      {21, "Left"},       {22, "Right"},
    {68, "Grave"},      {69, "Minus"},     {70, "Equals"},     {71, "LBracket"},
    {72, "RBracket"},   {73, "Backslash"}, {74, "Semicolon"},  {75, "Apostrophe"},
    {76, "Slash"},      {55, "Comma"},     {56, "Period"},     {92, "PageUp"},
    {93, "PageDown"},   {122, "Home"},     {123, "End"},       {124, "Insert"},
    {115, "CapsLock"},  {24, "VolUp"},     {25, "VolDown"},
    {kWheelUp, "WheelUp"}, {kWheelDown, "WheelDown"},
};

constexpr KeyCode kKeyA = 29;   // AKEYCODE_A .. AKEYCODE_Z = 29..54
constexpr KeyCode kKey0 = 7;    // AKEYCODE_0 .. AKEYCODE_9 = 7..16
constexpr KeyCode kKeyF1 = 131; // AKEYCODE_F1 .. AKEYCODE_F12 = 131..142

std::string lower(std::string_view s) {
  std::string out(s);
  for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

// Parses a non-empty run of decimal digits that fills the whole string.
std::optional<int> parseUInt(std::string_view s) {
  if (s.empty() || s.size() > 9) return std::nullopt;
  int v = 0;
  for (char c : s) {
    if (c < '0' || c > '9') return std::nullopt;
    v = v * 10 + (c - '0');
  }
  return v;
}

}  // namespace

std::string keyName(KeyCode k) {
  if (k == kNoKey) return "None";
  if (k >= kKeyA && k <= kKeyA + 25) return std::string(1, static_cast<char>('A' + (k - kKeyA)));
  if (k >= kKey0 && k <= kKey0 + 9) return std::string(1, static_cast<char>('0' + (k - kKey0)));
  if (k >= kKeyF1 && k <= kKeyF1 + 11) return "F" + std::to_string(k - kKeyF1 + 1);
  for (const auto& n : kNamed)
    if (n.code == k) return n.name;
  if (isMouseButton(k)) return "Mouse" + std::to_string(k - kMouseBase + 1);
  if (isVirtualButton(k)) return "Btn" + std::to_string(k - kVirtualButtonBase);
  return "Key" + std::to_string(k);
}

std::optional<KeyCode> keyFromName(std::string_view name) {
  const std::string n = lower(name);
  if (n.empty()) return std::nullopt;
  if (n == "none") return kNoKey;
  if (n.size() == 1) {
    char c = n[0];
    if (c >= 'a' && c <= 'z') return static_cast<KeyCode>(kKeyA + (c - 'a'));
    if (c >= '0' && c <= '9') return static_cast<KeyCode>(kKey0 + (c - '0'));
  }
  if (n[0] == 'f') {
    if (auto v = parseUInt(std::string_view(n).substr(1)); v && *v >= 1 && *v <= 12)
      return static_cast<KeyCode>(kKeyF1 + *v - 1);
  }
  for (const auto& named : kNamed)
    if (lower(named.name) == n) return named.code;
  if (n.rfind("mouse", 0) == 0) {
    if (auto v = parseUInt(std::string_view(n).substr(5)); v && *v >= 1 && *v <= 8)
      return static_cast<KeyCode>(kMouseBase + *v - 1);
    return std::nullopt;
  }
  if (n.rfind("btn", 0) == 0) {
    if (auto v = parseUInt(std::string_view(n).substr(3)); v && *v < 0x10000)
      return static_cast<KeyCode>(kVirtualButtonBase + *v);
    return std::nullopt;
  }
  if (n.rfind("key", 0) == 0) {
    if (auto v = parseUInt(std::string_view(n).substr(3))) return static_cast<KeyCode>(*v);
    return std::nullopt;
  }
  return std::nullopt;
}

}  // namespace lumen

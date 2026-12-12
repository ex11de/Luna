// SPDX-License-Identifier: AGPL-3.0-only
// Minimal dependency-free JSON value, parser and writer.
//  * objects keep insertion order (stable, human-friendly config files)
//  * integers are kept as int64, everything else numeric as double
//  * parser is strict RFC 8259 (no comments, no trailing commas), depth-limited
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace lumen::json {

class Value {
 public:
  enum class Type { Null, Bool, Int, Double, String, Array, Object };
  using Member = std::pair<std::string, Value>;

  Value() = default;
  Value(std::nullptr_t) {}
  Value(bool v) : type_(Type::Bool), bool_(v) {}
  template <class T, std::enable_if_t<std::is_integral_v<T> && !std::is_same_v<T, bool>, int> = 0>
  Value(T v) : type_(Type::Int), int_(static_cast<std::int64_t>(v)) {}
  template <class T, std::enable_if_t<std::is_floating_point_v<T>, int> = 0>
  Value(T v) : type_(Type::Double), double_(static_cast<double>(v)) {}
  Value(const char* v) : type_(Type::String), string_(v ? v : "") {}
  Value(std::string v) : type_(Type::String), string_(std::move(v)) {}
  Value(std::string_view v) : type_(Type::String), string_(v) {}

  static Value array();
  static Value object();

  Type type() const { return type_; }
  bool isNull() const { return type_ == Type::Null; }
  bool isBool() const { return type_ == Type::Bool; }
  bool isInt() const { return type_ == Type::Int; }
  bool isDouble() const { return type_ == Type::Double; }
  bool isNumber() const { return type_ == Type::Int || type_ == Type::Double; }
  bool isString() const { return type_ == Type::String; }
  bool isArray() const { return type_ == Type::Array; }
  bool isObject() const { return type_ == Type::Object; }
  // Int, or Double with an exact integral value inside the int64 range.
  bool isIntegral() const;

  bool asBool(bool fallback = false) const { return isBool() ? bool_ : fallback; }
  std::int64_t asInt(std::int64_t fallback = 0) const;
  double asDouble(double fallback = 0.0) const;
  // Empty string when the value is not a string.
  const std::string& str() const;

  // Array / object size, 0 for everything else.
  std::size_t size() const;

  // --- arrays ---
  const Value& at(std::size_t index) const;  // null value when out of range
  void push(Value v);                        // null becomes an array first
  const std::vector<Value>& items() const { return array_; }

  // --- objects ---
  const Value* find(std::string_view key) const;
  bool contains(std::string_view key) const { return find(key) != nullptr; }
  // Const lookup returns a shared null value for missing keys / non-objects.
  const Value& operator[](std::string_view key) const;
  // Mutable lookup converts null into an object and inserts missing keys.
  Value& operator[](std::string_view key);
  void set(std::string key, Value v);
  bool erase(std::string_view key);
  const std::vector<Member>& members() const { return object_; }

  // indent < 0: compact; otherwise pretty-printed with `indent` spaces.
  std::string dump(int indent = -1) const;

  // On failure returns nullopt and (optionally) a "line L col C: message" text.
  static std::optional<Value> parse(std::string_view text, std::string* error = nullptr);

  friend bool operator==(const Value& a, const Value& b);
  friend bool operator!=(const Value& a, const Value& b) { return !(a == b); }

 private:
  static const Value& nullValue();

  Type type_ = Type::Null;
  bool bool_ = false;
  std::int64_t int_ = 0;
  double double_ = 0.0;
  std::string string_;
  std::vector<Value> array_;
  std::vector<Member> object_;
};

}  // namespace lumen::json

// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/json.hpp"

#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace lumen::json {

// ---------------------------------------------------------------- Value ----

Value Value::array() {
  Value v;
  v.type_ = Type::Array;
  return v;
}

Value Value::object() {
  Value v;
  v.type_ = Type::Object;
  return v;
}

const Value& Value::nullValue() {
  static const Value v;
  return v;
}

bool Value::isIntegral() const {
  if (type_ == Type::Int) return true;
  if (type_ != Type::Double) return false;
  if (!std::isfinite(double_) || std::floor(double_) != double_) return false;
  // -2^63 and 2^63 are exactly representable as double; int64 max is not.
  return double_ >= -9223372036854775808.0 && double_ < 9223372036854775808.0;
}

std::int64_t Value::asInt(std::int64_t fallback) const {
  if (type_ == Type::Int) return int_;
  if (isIntegral()) return static_cast<std::int64_t>(double_);
  return fallback;
}

double Value::asDouble(double fallback) const {
  if (type_ == Type::Double) return double_;
  if (type_ == Type::Int) return static_cast<double>(int_);
  return fallback;
}

const std::string& Value::str() const {
  static const std::string empty;
  return isString() ? string_ : empty;
}

std::size_t Value::size() const {
  if (isArray()) return array_.size();
  if (isObject()) return object_.size();
  return 0;
}

const Value& Value::at(std::size_t index) const {
  if (!isArray() || index >= array_.size()) return nullValue();
  return array_[index];
}

void Value::push(Value v) {
  if (isNull()) type_ = Type::Array;
  if (!isArray()) return;
  array_.push_back(std::move(v));
}

const Value* Value::find(std::string_view key) const {
  if (!isObject()) return nullptr;
  for (const auto& m : object_)
    if (m.first == key) return &m.second;
  return nullptr;
}

const Value& Value::operator[](std::string_view key) const {
  const Value* v = find(key);
  return v ? *v : nullValue();
}

Value& Value::operator[](std::string_view key) {
  if (isNull()) type_ = Type::Object;
  if (!isObject()) {
    // Writing through a non-object is a programming error; make it harmless.
    static thread_local Value sink;
    sink = Value();
    return sink;
  }
  for (auto& m : object_)
    if (m.first == key) return m.second;
  object_.emplace_back(std::string(key), Value());
  return object_.back().second;
}

void Value::set(std::string key, Value v) { (*this)[key] = std::move(v); }

bool Value::erase(std::string_view key) {
  if (!isObject()) return false;
  for (auto it = object_.begin(); it != object_.end(); ++it) {
    if (it->first == key) {
      object_.erase(it);
      return true;
    }
  }
  return false;
}

bool operator==(const Value& a, const Value& b) {
  if (a.isNumber() && b.isNumber()) {
    if (a.isInt() && b.isInt()) return a.int_ == b.int_;
    return a.asDouble() == b.asDouble();
  }
  if (a.type_ != b.type_) return false;
  switch (a.type_) {
    case Value::Type::Null: return true;
    case Value::Type::Bool: return a.bool_ == b.bool_;
    case Value::Type::String: return a.string_ == b.string_;
    case Value::Type::Array: return a.array_ == b.array_;
    case Value::Type::Object: return a.object_ == b.object_;
    default: return false;
  }
}

// --------------------------------------------------------------- writer ----

namespace {

void appendEscaped(std::string& out, const std::string& s) {
  out += '"';
  for (unsigned char c : s) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\b': out += "\\b"; break;
      case '\f': out += "\\f"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20) {
          char buf[8];
          std::snprintf(buf, sizeof buf, "\\u%04x", c);
          out += buf;
        } else {
          out += static_cast<char>(c);
        }
    }
  }
  out += '"';
}

// Shortest decimal text that parses back to exactly `d` (assumes "C" numeric locale,
// which is always the case in native Android code).
void appendDouble(std::string& out, double d) {
  if (!std::isfinite(d)) {
    out += "null";
    return;
  }
  char buf[40];
  for (int prec = 1; prec <= 17; ++prec) {
    std::snprintf(buf, sizeof buf, "%.*g", prec, d);
    if (std::strtod(buf, nullptr) == d) break;
  }
  std::string text = buf;
  if (text.find_first_of(".eE") == std::string::npos) text += ".0";  // keep it a double
  out += text;
}

void newline(std::string& out, int indent, int depth) {
  out += '\n';
  out.append(static_cast<std::size_t>(indent) * static_cast<std::size_t>(depth), ' ');
}

void write(const Value& v, std::string& out, int indent, int depth) {
  switch (v.type()) {
    case Value::Type::Null: out += "null"; break;
    case Value::Type::Bool: out += v.asBool() ? "true" : "false"; break;
    case Value::Type::Int: out += std::to_string(v.asInt()); break;
    case Value::Type::Double: appendDouble(out, v.asDouble()); break;
    case Value::Type::String: appendEscaped(out, v.str()); break;
    case Value::Type::Array: {
      if (v.items().empty()) {
        out += "[]";
        break;
      }
      out += '[';
      bool first = true;
      for (const auto& item : v.items()) {
        if (!first) out += ',';
        first = false;
        if (indent >= 0) newline(out, indent, depth + 1);
        write(item, out, indent, depth + 1);
      }
      if (indent >= 0) newline(out, indent, depth);
      out += ']';
      break;
    }
    case Value::Type::Object: {
      if (v.members().empty()) {
        out += "{}";
        break;
      }
      out += '{';
      bool first = true;
      for (const auto& m : v.members()) {
        if (!first) out += ',';
        first = false;
        if (indent >= 0) newline(out, indent, depth + 1);
        appendEscaped(out, m.first);
        out += indent >= 0 ? ": " : ":";
        write(m.second, out, indent, depth + 1);
      }
      if (indent >= 0) newline(out, indent, depth);
      out += '}';
      break;
    }
  }
}

}  // namespace

std::string Value::dump(int indent) const {
  std::string out;
  write(*this, out, indent, 0);
  return out;
}

// --------------------------------------------------------------- parser ----

namespace {

constexpr int kMaxDepth = 128;

class Parser {
 public:
  explicit Parser(std::string_view text) : s_(text) {}

  std::optional<Value> run(std::string* error) {
    skipWs();
    Value v;
    if (!parseValue(v, 0)) return fail(error);
    skipWs();
    if (pos_ != s_.size()) {
      err_ = "unexpected trailing characters";
      return fail(error);
    }
    return v;
  }

 private:
  std::optional<Value> fail(std::string* error) {
    if (error) {
      std::size_t line = 1, col = 1;
      for (std::size_t i = 0; i < pos_ && i < s_.size(); ++i) {
        if (s_[i] == '\n') {
          ++line;
          col = 1;
        } else {
          ++col;
        }
      }
      *error = "line " + std::to_string(line) + " col " + std::to_string(col) + ": " + err_;
    }
    return std::nullopt;
  }

  bool error(const char* msg) {
    err_ = msg;
    return false;
  }

  void skipWs() {
    while (pos_ < s_.size()) {
      char c = s_[pos_];
      if (c == ' ' || c == '\t' || c == '\n' || c == '\r') ++pos_;
      else break;
    }
  }

  bool consume(std::string_view lit) {
    if (s_.substr(pos_, lit.size()) == lit) {
      pos_ += lit.size();
      return true;
    }
    return false;
  }

  bool parseValue(Value& out, int depth) {
    if (depth > kMaxDepth) return error("nesting too deep");
    if (pos_ >= s_.size()) return error("unexpected end of input");
    char c = s_[pos_];
    switch (c) {
      case '{': return parseObject(out, depth);
      case '[': return parseArray(out, depth);
      case '"': {
        std::string str;
        if (!parseString(str)) return false;
        out = Value(std::move(str));
        return true;
      }
      case 't':
        if (consume("true")) { out = Value(true); return true; }
        return error("invalid literal");
      case 'f':
        if (consume("false")) { out = Value(false); return true; }
        return error("invalid literal");
      case 'n':
        if (consume("null")) { out = Value(); return true; }
        return error("invalid literal");
      default:
        if (c == '-' || (c >= '0' && c <= '9')) return parseNumber(out);
        return error("unexpected character");
    }
  }

  bool parseObject(Value& out, int depth) {
    ++pos_;  // '{'
    out = Value::object();
    skipWs();
    if (pos_ < s_.size() && s_[pos_] == '}') {
      ++pos_;
      return true;
    }
    for (;;) {
      skipWs();
      if (pos_ >= s_.size() || s_[pos_] != '"') return error("expected string key");
      std::string key;
      if (!parseString(key)) return false;
      skipWs();
      if (pos_ >= s_.size() || s_[pos_] != ':') return error("expected ':'");
      ++pos_;
      skipWs();
      Value member;
      if (!parseValue(member, depth + 1)) return false;
      out.set(std::move(key), std::move(member));  // duplicate key: last wins
      skipWs();
      if (pos_ >= s_.size()) return error("unterminated object");
      if (s_[pos_] == ',') { ++pos_; continue; }
      if (s_[pos_] == '}') { ++pos_; return true; }
      return error("expected ',' or '}'");
    }
  }

  bool parseArray(Value& out, int depth) {
    ++pos_;  // '['
    out = Value::array();
    skipWs();
    if (pos_ < s_.size() && s_[pos_] == ']') {
      ++pos_;
      return true;
    }
    for (;;) {
      skipWs();
      Value item;
      if (!parseValue(item, depth + 1)) return false;
      out.push(std::move(item));
      skipWs();
      if (pos_ >= s_.size()) return error("unterminated array");
      if (s_[pos_] == ',') { ++pos_; continue; }
      if (s_[pos_] == ']') { ++pos_; return true; }
      return error("expected ',' or ']'");
    }
  }

  bool parseHex4(unsigned& out) {
    if (pos_ + 4 > s_.size()) return error("bad \\u escape");
    unsigned v = 0;
    for (std::size_t i = 0; i < 4; ++i) {
      char c = s_[pos_ + i];
      v <<= 4;
      if (c >= '0' && c <= '9') v |= static_cast<unsigned>(c - '0');
      else if (c >= 'a' && c <= 'f') v |= static_cast<unsigned>(c - 'a' + 10);
      else if (c >= 'A' && c <= 'F') v |= static_cast<unsigned>(c - 'A' + 10);
      else return error("bad \\u escape");
    }
    pos_ += 4;
    out = v;
    return true;
  }

  static void appendUtf8(std::string& out, unsigned cp) {
    if (cp < 0x80) {
      out += static_cast<char>(cp);
    } else if (cp < 0x800) {
      out += static_cast<char>(0xC0 | (cp >> 6));
      out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
      out += static_cast<char>(0xE0 | (cp >> 12));
      out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
      out += static_cast<char>(0xF0 | (cp >> 18));
      out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
      out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (cp & 0x3F));
    }
  }

  bool parseString(std::string& out) {
    ++pos_;  // opening quote
    for (;;) {
      if (pos_ >= s_.size()) return error("unterminated string");
      unsigned char c = static_cast<unsigned char>(s_[pos_++]);
      if (c == '"') return true;
      if (c < 0x20) return error("control character in string");
      if (c != '\\') {
        out += static_cast<char>(c);
        continue;
      }
      if (pos_ >= s_.size()) return error("unterminated escape");
      char e = s_[pos_++];
      switch (e) {
        case '"': out += '"'; break;
        case '\\': out += '\\'; break;
        case '/': out += '/'; break;
        case 'b': out += '\b'; break;
        case 'f': out += '\f'; break;
        case 'n': out += '\n'; break;
        case 'r': out += '\r'; break;
        case 't': out += '\t'; break;
        case 'u': {
          unsigned cp = 0;
          if (!parseHex4(cp)) return false;
          if (cp >= 0xD800 && cp <= 0xDBFF) {
            if (!consume("\\u")) return error("lone high surrogate");
            unsigned lo = 0;
            if (!parseHex4(lo)) return false;
            if (lo < 0xDC00 || lo > 0xDFFF) return error("invalid surrogate pair");
            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
          } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
            return error("lone low surrogate");
          }
          appendUtf8(out, cp);
          break;
        }
        default: return error("invalid escape");
      }
    }
  }

  bool isDigit() const { return pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9'; }

  bool parseNumber(Value& out) {
    const std::size_t start = pos_;
    if (s_[pos_] == '-') ++pos_;
    if (!isDigit()) return error("invalid number");
    if (s_[pos_] == '0') {
      ++pos_;
    } else {
      while (isDigit()) ++pos_;
    }
    bool integral = true;
    if (pos_ < s_.size() && s_[pos_] == '.') {
      integral = false;
      ++pos_;
      if (!isDigit()) return error("invalid number");
      while (isDigit()) ++pos_;
    }
    if (pos_ < s_.size() && (s_[pos_] == 'e' || s_[pos_] == 'E')) {
      integral = false;
      ++pos_;
      if (pos_ < s_.size() && (s_[pos_] == '+' || s_[pos_] == '-')) ++pos_;
      if (!isDigit()) return error("invalid number");
      while (isDigit()) ++pos_;
    }
    const std::string text(s_.substr(start, pos_ - start));
    if (integral) {
      errno = 0;
      char* end = nullptr;
      long long v = std::strtoll(text.c_str(), &end, 10);
      if (errno == 0 && end && *end == '\0') {
        out = Value(static_cast<std::int64_t>(v));
        return true;
      }
      // int64 overflow: fall through and keep it as a double
    }
    double d = std::strtod(text.c_str(), nullptr);
    if (!std::isfinite(d)) return error("number out of range");
    out = Value(d);
    return true;
  }

  std::string_view s_;
  std::size_t pos_ = 0;
  std::string err_;
};

}  // namespace

std::optional<Value> Value::parse(std::string_view text, std::string* error) {
  // Skip a UTF-8 BOM (Windows editors add it).
  if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
      static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF) {
    text.remove_prefix(3);
  }
  return Parser(text).run(error);
}

}  // namespace lumen::json

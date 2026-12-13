// Minimal JSON: a reader for .qnxport.json and an escaper for output. No dependencies.
#pragma once
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace qnxport::json {

struct Value {
  enum class Type { Null, Bool, Number, String, Array, Object } type = Type::Null;
  bool b = false;
  double n = 0;
  std::string s;
  std::vector<Value> a;
  std::map<std::string, Value> o;

  const Value* get(const std::string& k) const {
    if (type != Type::Object) return nullptr;
    auto it = o.find(k);
    return it == o.end() ? nullptr : &it->second;
  }
  std::string str(const std::string& k, const std::string& def) const {
    auto v = get(k);
    return v && v->type == Type::String ? v->s : def;
  }
  int num(const std::string& k, int def) const {
    auto v = get(k);
    return v && v->type == Type::Number ? int(v->n) : def;
  }
};

class Parser {
 public:
  explicit Parser(std::string_view s) : s_(s) {}
  Value parse() {
    Value v = value();
    ws();
    if (i_ != s_.size()) fail("trailing characters");
    return v;
  }

 private:
  std::string_view s_;
  size_t i_ = 0;
  [[noreturn]] void fail(const char* m) { throw std::runtime_error(std::string("JSON: ") + m + " at offset " + std::to_string(i_)); }
  void ws() { while (i_ < s_.size() && (s_[i_] == ' ' || s_[i_] == '\n' || s_[i_] == '\r' || s_[i_] == '\t')) ++i_; }
  bool lit(std::string_view w) { if (s_.substr(i_, w.size()) == w) { i_ += w.size(); return true; } return false; }

  Value value() {
    ws();
    if (i_ >= s_.size()) fail("unexpected end");
    Value v;
    char c = s_[i_];
    if (c == '{') {
      v.type = Value::Type::Object; ++i_; ws();
      if (lit("}")) return v;
      for (;;) {
        ws();
        if (i_ >= s_.size() || s_[i_] != '"') fail("expected key");
        std::string k = string();
        ws();
        if (!lit(":")) fail("expected ':'");
        v.o[k] = value();
        ws();
        if (lit(",")) continue;
        if (lit("}")) return v;
        fail("expected ',' or '}'");
      }
    }
    if (c == '[') {
      v.type = Value::Type::Array; ++i_; ws();
      if (lit("]")) return v;
      for (;;) {
        v.a.push_back(value());
        ws();
        if (lit(",")) continue;
        if (lit("]")) return v;
        fail("expected ',' or ']'");
      }
    }
    if (c == '"') { v.type = Value::Type::String; v.s = string(); return v; }
    if (lit("true")) { v.type = Value::Type::Bool; v.b = true; return v; }
    if (lit("false")) { v.type = Value::Type::Bool; return v; }
    if (lit("null")) return v;
    char* end = nullptr;
    std::string num(s_.substr(i_, 64));
    v.n = std::strtod(num.c_str(), &end);
    if (end == num.c_str()) fail("bad value");
    i_ += size_t(end - num.c_str());
    v.type = Value::Type::Number;
    return v;
  }

  std::string string() {
    ++i_;
    std::string out;
    while (i_ < s_.size() && s_[i_] != '"') {
      char c = s_[i_++];
      if (c != '\\') { out += c; continue; }
      if (i_ >= s_.size()) fail("bad escape");
      char e = s_[i_++];
      switch (e) {
        case 'n': out += '\n'; break; case 't': out += '\t'; break; case 'r': out += '\r'; break;
        case 'b': out += '\b'; break; case 'f': out += '\f'; break;
        case 'u': {
          unsigned cp = unsigned(std::strtoul(std::string(s_.substr(i_, 4)).c_str(), nullptr, 16));
          i_ += 4;
          // UTF-16 surrogate pair: \ud83d\ude00
          if (cp >= 0xD800 && cp < 0xDC00 && s_.substr(i_, 2) == "\\u") {
            unsigned lo = unsigned(std::strtoul(std::string(s_.substr(i_ + 2, 4)).c_str(), nullptr, 16));
            if (lo >= 0xDC00 && lo < 0xE000) { cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00); i_ += 6; }
          }
          if (cp < 0x80) out += char(cp);
          else if (cp < 0x800) { out += char(0xC0 | (cp >> 6)); out += char(0x80 | (cp & 0x3F)); }
          else if (cp < 0x10000) { out += char(0xE0 | (cp >> 12)); out += char(0x80 | ((cp >> 6) & 0x3F)); out += char(0x80 | (cp & 0x3F)); }
          else {
            out += char(0xF0 | (cp >> 18)); out += char(0x80 | ((cp >> 12) & 0x3F));
            out += char(0x80 | ((cp >> 6) & 0x3F)); out += char(0x80 | (cp & 0x3F));
          }
          break;
        }
        default: out += e;
      }
    }
    if (i_ >= s_.size()) fail("unterminated string");
    ++i_;
    return out;
  }
};

inline Value parse(std::string_view s) { return Parser(s).parse(); }

/** Quote and escape a string for JSON output. */
inline std::string q(std::string_view s) {
  std::string o;
  o.reserve(s.size() + 2);
  o += '"';
  for (unsigned char c : s) {
    switch (c) {
      case '"': o += "\\\""; break; case '\\': o += "\\\\"; break;
      case '\n': o += "\\n"; break; case '\r': o += "\\r"; break; case '\t': o += "\\t"; break;
      default:
        if (c < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); o += b; }
        else o += char(c);
    }
  }
  o += '"';
  return o;
}

/** Serialise a parsed value (used to echo JSON-RPC ids). */
inline std::string dump(const Value& v) {
  switch (v.type) {
    case Value::Type::Null: return "null";
    case Value::Type::Bool: return v.b ? "true" : "false";
    case Value::Type::Number: {
      char b[32];
      std::snprintf(b, sizeof b, "%.17g", v.n);
      return b;
    }
    case Value::Type::String: return q(v.s);
    case Value::Type::Array: {
      std::string o = "[";
      for (size_t i = 0; i < v.a.size(); ++i) o += (i ? "," : "") + dump(v.a[i]);
      return o + "]";
    }
    case Value::Type::Object: {
      std::string o = "{";
      bool first = true;
      for (const auto& [k, x] : v.o) { o += (first ? "" : ",") + q(k) + ":" + dump(x); first = false; }
      return o + "}";
    }
  }
  return "null";
}

}  // namespace qnxport::json

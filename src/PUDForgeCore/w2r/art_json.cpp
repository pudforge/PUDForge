#include "art_json.hpp"

#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace pf {
namespace w2r {

JsonPtr JsonValue::make_null() { return std::make_shared<JsonValue>(); }

JsonPtr JsonValue::make_bool(bool value) {
  auto v = std::make_shared<JsonValue>();
  v->kind_ = Kind::Bool;
  v->flag_ = value;
  return v;
}

JsonPtr JsonValue::make_int(long long value) {
  auto v = std::make_shared<JsonValue>();
  v->kind_ = Kind::Number;
  v->text_ = std::to_string(value);
  return v;
}

JsonPtr JsonValue::make_number(std::string digits) {
  auto v = std::make_shared<JsonValue>();
  v->kind_ = Kind::Number;
  v->text_ = std::move(digits);
  return v;
}

JsonPtr JsonValue::make_string(std::string value) {
  auto v = std::make_shared<JsonValue>();
  v->kind_ = Kind::String;
  v->text_ = std::move(value);
  return v;
}

JsonPtr JsonValue::make_array() {
  auto v = std::make_shared<JsonValue>();
  v->kind_ = Kind::Array;
  return v;
}

JsonPtr JsonValue::make_object() {
  auto v = std::make_shared<JsonValue>();
  v->kind_ = Kind::Object;
  return v;
}

bool JsonValue::as_int(int& out) const {
  if (kind_ != Kind::Number || text_.empty()) return false;
  errno = 0;
  char* end = nullptr;
  const long long n = std::strtoll(text_.c_str(), &end, 10);
  if (errno != 0 || !end || *end != '\0' || n < -2147483647LL - 1 || n > 2147483647LL) {
    return false;
  }
  out = int(n);
  return true;
}

JsonPtr JsonValue::get(const std::string& key) const {
  if (kind_ != Kind::Object) return nullptr;
  for (const auto& field : fields_) {
    if (field.first == key) return field.second;
  }
  return nullptr;
}

void JsonValue::set(const std::string& key, JsonPtr value) {
  if (kind_ != Kind::Object) return;
  if (!value) value = make_null();
  for (auto& field : fields_) {
    if (field.first == key) {
      field.second = std::move(value);
      return;
    }
  }
  fields_.emplace_back(key, std::move(value));
}

int JsonValue::get_int(const std::string& key, int fallback) const {
  const JsonPtr v = get(key);
  int n = 0;
  return v && v->as_int(n) ? n : fallback;
}

std::string JsonValue::get_string(const std::string& key) const {
  const JsonPtr v = get(key);
  return v && v->kind_ == Kind::String ? v->text_ : std::string();
}

JsonPtr JsonValue::clone() const {
  auto copy = std::make_shared<JsonValue>();
  copy->kind_ = kind_;
  copy->flag_ = flag_;
  copy->text_ = text_;
  for (const JsonPtr& item : items_) copy->items_.push_back(item ? item->clone() : nullptr);
  for (const auto& field : fields_) {
    copy->fields_.emplace_back(field.first, field.second ? field.second->clone() : nullptr);
  }
  return copy;
}

bool JsonValue::equal(const JsonValue* a, const JsonValue* b) {
  if (!a || !b) return a == b;
  if (a->kind_ != b->kind_) return false;
  switch (a->kind_) {
    case Kind::Null: return true;
    case Kind::Bool: return a->flag_ == b->flag_;
    case Kind::String: return a->text_ == b->text_;
    case Kind::Number: {
      int x = 0, y = 0;
      if (a->as_int(x) && b->as_int(y)) return x == y;
      return std::strtod(a->text_.c_str(), nullptr) == std::strtod(b->text_.c_str(), nullptr);
    }
    case Kind::Array:
      if (a->items_.size() != b->items_.size()) return false;
      for (size_t i = 0; i < a->items_.size(); i++) {
        if (!equal(a->items_[i].get(), b->items_[i].get())) return false;
      }
      return true;
    case Kind::Object:
      // Order-blind, as DeepEquals is: a frame written back by another tool
      // in a different key order is still the same frame.
      if (a->fields_.size() != b->fields_.size()) return false;
      for (const auto& field : a->fields_) {
        const JsonPtr other = b->get(field.first);
        if (!other || !equal(field.second.get(), other.get())) return false;
      }
      return true;
  }
  return false;
}

// ------------------------------------------------------------------- parse

namespace {

struct Parser {
  const char* p;
  const char* end;
  int depth = 0;

  void space() {
    while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) p++;
  }

  static void put_utf8(std::string& out, uint32_t cp) {
    if (cp < 0x80) {
      out += char(cp);
    } else if (cp < 0x800) {
      out += char(0xc0 | (cp >> 6));
      out += char(0x80 | (cp & 0x3f));
    } else if (cp < 0x10000) {
      out += char(0xe0 | (cp >> 12));
      out += char(0x80 | ((cp >> 6) & 0x3f));
      out += char(0x80 | (cp & 0x3f));
    } else {
      out += char(0xf0 | (cp >> 18));
      out += char(0x80 | ((cp >> 12) & 0x3f));
      out += char(0x80 | ((cp >> 6) & 0x3f));
      out += char(0x80 | (cp & 0x3f));
    }
  }

  bool hex4(uint32_t& out) {
    if (end - p < 4) return false;
    out = 0;
    for (int i = 0; i < 4; i++) {
      const char c = *p++;
      out <<= 4;
      if (c >= '0' && c <= '9') out |= uint32_t(c - '0');
      else if (c >= 'a' && c <= 'f') out |= uint32_t(c - 'a' + 10);
      else if (c >= 'A' && c <= 'F') out |= uint32_t(c - 'A' + 10);
      else return false;
    }
    return true;
  }

  bool string(std::string& out) {
    if (p >= end || *p != '"') return false;
    p++;
    while (p < end && *p != '"') {
      if (*p != '\\') {
        out += *p++;
        continue;
      }
      if (++p >= end) return false;
      const char c = *p++;
      switch (c) {
        case '"': out += '"'; break;
        case '\\': out += '\\'; break;
        case '/': out += '/'; break;
        case 'b': out += '\b'; break;
        case 'f': out += '\f'; break;
        case 'n': out += '\n'; break;
        case 'r': out += '\r'; break;
        case 't': out += '\t'; break;
        case 'u': {
          uint32_t cp = 0;
          if (!hex4(cp)) return false;
          if (cp >= 0xd800 && cp < 0xdc00 && end - p >= 6 && p[0] == '\\' && p[1] == 'u') {
            p += 2;
            uint32_t low = 0;
            if (!hex4(low)) return false;
            cp = 0x10000 + ((cp - 0xd800) << 10) + (low - 0xdc00);
          }
          put_utf8(out, cp);
          break;
        }
        default: return false;
      }
    }
    if (p >= end) return false;
    p++;
    return true;
  }

  JsonPtr value() {
    space();
    if (p >= end || ++depth > 256) return nullptr;
    JsonPtr result;
    if (*p == '{') {
      p++;
      result = JsonValue::make_object();
      space();
      if (p < end && *p == '}') {
        p++;
      } else {
        while (true) {
          space();
          std::string key;
          if (!string(key)) return nullptr;
          space();
          if (p >= end || *p != ':') return nullptr;
          p++;
          JsonPtr item = value();
          if (!item) return nullptr;
          result->set(key, item);
          space();
          if (p < end && *p == ',') { p++; continue; }
          if (p < end && *p == '}') { p++; break; }
          return nullptr;
        }
      }
    } else if (*p == '[') {
      p++;
      result = JsonValue::make_array();
      space();
      if (p < end && *p == ']') {
        p++;
      } else {
        while (true) {
          JsonPtr item = value();
          if (!item) return nullptr;
          result->items().push_back(item);
          space();
          if (p < end && *p == ',') { p++; continue; }
          if (p < end && *p == ']') { p++; break; }
          return nullptr;
        }
      }
    } else if (*p == '"') {
      std::string s;
      if (!string(s)) return nullptr;
      result = JsonValue::make_string(std::move(s));
    } else if (end - p >= 4 && !std::memcmp(p, "true", 4)) {
      p += 4;
      result = JsonValue::make_bool(true);
    } else if (end - p >= 5 && !std::memcmp(p, "false", 5)) {
      p += 5;
      result = JsonValue::make_bool(false);
    } else if (end - p >= 4 && !std::memcmp(p, "null", 4)) {
      p += 4;
      result = JsonValue::make_null();
    } else {
      const char* start = p;
      while (p < end && (std::strchr("0123456789+-.eE", *p) && *p != '\0')) p++;
      if (p == start) return nullptr;
      // Kept as written: rewriting a sheet must not turn 1.0 into 1.
      result = JsonValue::make_number(std::string(start, p));
    }
    depth--;
    return result;
  }
};

void indent(std::string& out, int level) {
  out += "\r\n";
  out.append(size_t(level) * 2, ' ');
}

void write(std::string& out, const JsonValue& v, int level) {
  switch (v.kind()) {
    case JsonValue::Kind::Null: out += "null"; break;
    case JsonValue::Kind::Bool: out += v.boolean() ? "true" : "false"; break;
    case JsonValue::Kind::Number: out += v.text(); break;
    case JsonValue::Kind::String: out += json_quote(v.text()); break;
    case JsonValue::Kind::Array: {
      if (v.items().empty()) { out += "[]"; break; }
      out += '[';
      for (size_t i = 0; i < v.items().size(); i++) {
        if (i) out += ',';
        indent(out, level + 1);
        if (v.items()[i]) write(out, *v.items()[i], level + 1);
        else out += "null";
      }
      indent(out, level);
      out += ']';
      break;
    }
    case JsonValue::Kind::Object: {
      if (v.fields().empty()) { out += "{}"; break; }
      out += '{';
      for (size_t i = 0; i < v.fields().size(); i++) {
        if (i) out += ',';
        indent(out, level + 1);
        out += json_quote(v.fields()[i].first);
        out += ": ";
        if (v.fields()[i].second) write(out, *v.fields()[i].second, level + 1);
        else out += "null";
      }
      indent(out, level);
      out += '}';
      break;
    }
  }
}

void hex_escape(std::string& out, uint32_t unit) {
  static const char kHex[] = "0123456789ABCDEF";
  out += "\\u";
  for (int shift = 12; shift >= 0; shift -= 4) out += kHex[(unit >> shift) & 0xf];
}

}  // namespace

JsonPtr parse_json(const char* text, size_t length) {
  if (!text) return nullptr;
  Parser parser{text, text + length};
  // A byte-order mark is not JSON, but Windows tools write one.
  if (length >= 3 && !std::memcmp(text, "\xEF\xBB\xBF", 3)) parser.p += 3;
  JsonPtr v = parser.value();
  if (!v) return nullptr;
  parser.space();
  return parser.p == parser.end ? v : nullptr;
}

std::string write_json(const JsonValue& value) {
  std::string out;
  write(out, value, 0);
  return out;
}

std::string json_quote(const std::string& s) {
  std::string out = "\"";
  for (size_t i = 0; i < s.size();) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    if (c < 0x80) {
      switch (c) {
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\\': out += "\\\\"; break;
        // The default encoder treats these as HTML-sensitive and escapes them.
        case '"': case '&': case '<': case '>': case '\'': case '+': case '`':
          hex_escape(out, c);
          break;
        default:
          if (c < 0x20 || c == 0x7f) hex_escape(out, c);
          else out += char(c);
      }
      i++;
      continue;
    }
    // Everything outside ASCII goes out as UTF-16 escapes, as .NET writes it.
    uint32_t cp = 0;
    int extra = 0;
    if ((c & 0xe0) == 0xc0) { cp = c & 0x1f; extra = 1; }
    else if ((c & 0xf0) == 0xe0) { cp = c & 0x0f; extra = 2; }
    else if ((c & 0xf8) == 0xf0) { cp = c & 0x07; extra = 3; }
    else { hex_escape(out, 0xfffd); i++; continue; }
    if (i + size_t(extra) >= s.size()) {
      hex_escape(out, 0xfffd);
      break;
    }
    for (int k = 1; k <= extra; k++) cp = (cp << 6) | (static_cast<unsigned char>(s[i + size_t(k)]) & 0x3f);
    i += size_t(extra) + 1;
    if (cp >= 0x10000) {
      cp -= 0x10000;
      hex_escape(out, 0xd800 + (cp >> 10));
      hex_escape(out, 0xdc00 + (cp & 0x3ff));
    } else {
      hex_escape(out, cp);
    }
  }
  out += '"';
  return out;
}

}  // namespace w2r
}  // namespace pf

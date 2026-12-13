#include "strings.hpp"

#include <cstdio>

namespace pf {
namespace w2r {
namespace {

void append_utf8(std::string& out, uint32_t code) {
  if (code < 0x80) {
    out.push_back(char(code));
  } else if (code < 0x800) {
    out.push_back(char(0xC0 | (code >> 6)));
    out.push_back(char(0x80 | (code & 0x3F)));
  } else if (code < 0x10000) {
    out.push_back(char(0xE0 | (code >> 12)));
    out.push_back(char(0x80 | ((code >> 6) & 0x3F)));
    out.push_back(char(0x80 | (code & 0x3F)));
  } else {
    out.push_back(char(0xF0 | (code >> 18)));
    out.push_back(char(0x80 | ((code >> 12) & 0x3F)));
    out.push_back(char(0x80 | ((code >> 6) & 0x3F)));
    out.push_back(char(0x80 | (code & 0x3F)));
  }
}

/// The next code point of UTF-8 text; U+FFFD for a malformed sequence.
uint32_t next_code(const std::string& s, size_t& i) {
  const uint8_t c = uint8_t(s[i]);
  size_t len = 1;
  uint32_t code = c;
  if (c >= 0xF0) { len = 4; code = c & 0x07; }
  else if (c >= 0xE0) { len = 3; code = c & 0x0F; }
  else if (c >= 0xC0) { len = 2; code = c & 0x1F; }
  else if (c >= 0x80) { i++; return 0xFFFD; }
  if (i + len > s.size()) {
    i = s.size();
    return 0xFFFD;
  }
  for (size_t k = 1; k < len; k++) code = (code << 6) | (uint8_t(s[i + k]) & 0x3F);
  i += len;
  return code;
}

void escape_unit(std::string& out, uint32_t unit) {
  char buf[8];
  std::snprintf(buf, sizeof(buf), "\\u%04X", unsigned(unit));
  out += buf;
}

/// A string as System.Text.Json writes it. Strict is JavaScriptEncoder.Default:
/// everything past ASCII as UTF-16 escapes, and the HTML-sensitive characters
/// too. Relaxed is what the other locales were written with: raw, except the
/// two that cannot be and the control characters. Checked against .NET 8.
void write_string(std::string& out, const std::string& s, bool relaxed) {
  out += '"';
  size_t i = 0;
  while (i < s.size()) {
    const uint32_t code = next_code(s, i);
    switch (code) {
      case '"': out += relaxed ? "\\\"" : "\\u0022"; continue;
      case '\\': out += "\\\\"; continue;
      case '\b': out += "\\b"; continue;
      case '\t': out += "\\t"; continue;
      case '\n': out += "\\n"; continue;
      case '\f': out += "\\f"; continue;
      case '\r': out += "\\r"; continue;
      default: break;
    }
    if (code < 0x20) {
      escape_unit(out, code);
    } else if (relaxed) {
      append_utf8(out, code);
    } else if (code == '&' || code == '\'' || code == '+' || code == '<' || code == '>' ||
               code == '`' || code >= 0x7F) {
      if (code >= 0x10000) {
        escape_unit(out, 0xD800 + ((code - 0x10000) >> 10));
        escape_unit(out, 0xDC00 + ((code - 0x10000) & 0x3FF));
      } else {
        escape_unit(out, code);
      }
    } else {
      out.push_back(char(code));
    }
  }
  out += '"';
}

class Reader {
 public:
  Reader(const std::string& text) : s_(text) {}

  void space() {
    while (p_ < s_.size() && (s_[p_] == ' ' || s_[p_] == '\t' || s_[p_] == '\n' || s_[p_] == '\r')) p_++;
  }
  bool eat(char c) {
    space();
    if (p_ < s_.size() && s_[p_] == c) {
      p_++;
      return true;
    }
    return false;
  }
  bool at_end() {
    space();
    return p_ == s_.size();
  }
  bool peek_string() {
    space();
    return p_ < s_.size() && s_[p_] == '"';
  }

  bool hex4(uint32_t& out) {
    if (p_ + 4 > s_.size()) return false;
    out = 0;
    for (int k = 0; k < 4; k++) {
      const char c = s_[p_++];
      uint32_t d;
      if (c >= '0' && c <= '9') d = uint32_t(c - '0');
      else if (c >= 'a' && c <= 'f') d = uint32_t(c - 'a' + 10);
      else if (c >= 'A' && c <= 'F') d = uint32_t(c - 'A' + 10);
      else return false;
      out = out * 16 + d;
    }
    return true;
  }

  bool string(std::string& out) {
    out.clear();
    if (!eat('"')) return false;
    while (p_ < s_.size()) {
      const char c = s_[p_++];
      if (c == '"') return true;
      if (uint8_t(c) < 0x20) return false;
      if (c != '\\') {
        out.push_back(c);
        continue;
      }
      if (p_ >= s_.size()) return false;
      const char e = s_[p_++];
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
          uint32_t unit = 0;
          if (!hex4(unit)) return false;
          if (unit >= 0xD800 && unit < 0xDC00 && p_ + 6 <= s_.size() && s_[p_] == '\\' && s_[p_ + 1] == 'u') {
            const size_t back = p_;
            p_ += 2;
            uint32_t low = 0;
            if (hex4(low) && low >= 0xDC00 && low < 0xE000) {
              append_utf8(out, 0x10000 + ((unit - 0xD800) << 10) + (low - 0xDC00));
              break;
            }
            p_ = back;
          }
          append_utf8(out, unit >= 0xD800 && unit < 0xE000 ? 0xFFFD : unit);
          break;
        }
        default: return false;
      }
    }
    return false;
  }

 private:
  const std::string& s_;
  size_t p_ = 0;
};

}  // namespace

const char* const GameStrings::kKnownLocales[] = {"enUS", "deDE", "esES", "esMX", "frFR", "jaJP",
                                                  "koKR", "ptBR", "ruRU", "zhCN", "zhTW"};
const int GameStrings::kKnownLocaleCount = int(sizeof(kKnownLocales) / sizeof(kKnownLocales[0]));

std::unique_ptr<GameStrings> GameStrings::parse(const uint8_t* data, size_t size, std::string* error) {
  std::string text(reinterpret_cast<const char*>(data), size);
  if (text.compare(0, 3, "\xEF\xBB\xBF") == 0) text.erase(0, 3);

  std::unique_ptr<GameStrings> result(new GameStrings());
  // An escape anywhere means the strict encoder; none, across thousands of
  // characters a strict encoder would have escaped, means the relaxed one.
  result->relaxed_ = text.find("\\u") == std::string::npos;
  result->crlf_ = text.find('\n') == std::string::npos || text.find("\r\n") != std::string::npos;

  Reader in(text);
  const auto fail = [&](const char* why) {
    if (error) *error = why;
    return nullptr;
  };
  if (!in.eat('{')) return fail("Not a strings file: the root is not an object.");
  if (!in.eat('}')) {
    for (;;) {
      std::string key, value;
      if (!in.string(key) || !in.eat(':')) return fail("Not a strings file: a key is malformed.");
      if (!in.peek_string() || !in.string(value)) {
        if (error) *error = "Not a strings file: '" + key + "' is not a string.";
        return nullptr;
      }
      result->set(key, value);
      if (in.eat(',')) continue;
      if (in.eat('}')) break;
      return fail("Not a strings file: the object is not closed.");
    }
  }
  if (!in.at_end()) return fail("Not a strings file: there is text after the object.");
  return result;
}

int GameStrings::find(const std::string& key) const {
  const auto it = index_.find(key);
  return it == index_.end() ? -1 : it->second;
}

const std::string* GameStrings::get(const std::string& key) const {
  const int at = find(key);
  return at < 0 ? nullptr : &values_[size_t(at)];
}

void GameStrings::set(const std::string& key, const std::string& value) {
  std::string clean;
  clean.reserve(value.size());
  for (size_t i = 0; i < value.size(); i++) {
    if (value[i] != '\r') {
      clean.push_back(value[i]);
    } else {
      clean.push_back('\n');
      if (i + 1 < value.size() && value[i + 1] == '\n') i++;
    }
  }
  const int at = find(key);
  if (at >= 0) {
    values_[size_t(at)] = std::move(clean);
    return;
  }
  index_[key] = int(keys_.size());
  keys_.push_back(key);
  values_.push_back(std::move(clean));
}

bool GameStrings::remove(const std::string& key) {
  const int at = find(key);
  if (at < 0) return false;
  keys_.erase(keys_.begin() + at);
  values_.erase(values_.begin() + at);
  index_.erase(key);
  for (size_t i = size_t(at); i < keys_.size(); i++) index_[keys_[i]] = int(i);
  return true;
}

std::string GameStrings::to_json() const {
  // Utf8JsonWriter's indented layout, key by key in the file's order.
  const char* newline = crlf_ ? "\r\n" : "\n";
  if (keys_.empty()) return "{}";
  std::string out = "{";
  for (size_t i = 0; i < keys_.size(); i++) {
    out += i == 0 ? "" : ",";
    out += newline;
    out += "  ";
    write_string(out, keys_[i], relaxed_);
    out += ": ";
    write_string(out, values_[i], relaxed_);
  }
  out += newline;
  out += "}";
  return out;
}

}  // namespace w2r
}  // namespace pf

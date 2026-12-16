// The strict JSON of a trigger document (DOC-01, DOC-04). The project's other readers (json.h, mods/net_json) take what
// hand-edited settings hold; this one must refuse exactly what the engine refuses, so that a map that saves also loads.

#include <algorithm>

#include "triggers.h"

namespace pfe::triggers {

Value Value::boolean(bool b) {
    Value v;
    v.kind = Kind::Bool, v.flag = b;
    return v;
}
Value Value::number(int64_t n) {
    Value v;
    v.kind = Kind::Number, v.text = std::to_string(n);
    return v;
}
Value Value::string(std::string s) {
    Value v;
    v.kind = Kind::String, v.text = std::move(s);
    return v;
}
Value Value::array() {
    Value v;
    v.kind = Kind::Array;
    return v;
}
Value Value::object() {
    Value v;
    v.kind = Kind::Object;
    return v;
}

const Value* Value::get(std::string_view key) const {
    if (kind != Kind::Object) return nullptr;
    for (size_t i = 0; i < keys.size(); ++i)
        if (keys[i] == key) return &items[i];
    return nullptr;
}
Value* Value::get(std::string_view key) { return const_cast<Value*>(static_cast<const Value*>(this)->get(key)); }

void Value::set(std::string_view key, Value v) {
    if (Value* at = get(key)) {
        *at = std::move(v);
        return;
    }
    keys.emplace_back(key);
    items.push_back(std::move(v));
}

void Value::erase(std::string_view key) {
    for (size_t i = 0; i < keys.size(); ++i)
        if (keys[i] == key) {
            keys.erase(keys.begin() + std::ptrdiff_t(i));
            items.erase(items.begin() + std::ptrdiff_t(i));
            return;
        }
}

std::optional<int64_t> Value::integer() const {
    if (kind != Kind::Number || text.empty() || text.size() > 18) return std::nullopt;  // (18 digits always fit)
    if (text.find_first_of(".eE") != std::string::npos) return std::nullopt;
    return std::stoll(text);
}

bool Value::operator==(const Value& o) const {
    if (kind != o.kind) return false;
    switch (kind) {
    case Kind::Null: return true;
    case Kind::Bool: return flag == o.flag;
    case Kind::Number:
    case Kind::String: return text == o.text;
    case Kind::Array: return items == o.items;
    case Kind::Object: return keys == o.keys && items == o.items;
    }
    return false;
}

namespace {

constexpr int kMaxDepth = 32;

struct Parser {
    std::string_view s;
    size_t pos = 0;
    int depth = 0;

    bool end() const { return pos >= s.size(); }
    char at() const { return pos < s.size() ? s[pos] : '\0'; }
    void space() {
        while (!end() && (s[pos] == ' ' || s[pos] == '\t' || s[pos] == '\n' || s[pos] == '\r')) ++pos;
    }
    bool word(std::string_view w) {
        if (s.substr(pos, w.size()) != w) return false;
        pos += w.size();
        return true;
    }

    bool value(Value& out) {
        space();
        if (end()) return false;
        switch (s[pos]) {
        case '{': return object(out);
        case '[': return array(out);
        case '"': out.kind = Value::Kind::String; return string(out.text);
        case 't': out = Value::boolean(true); return word("true");
        case 'f': out = Value::boolean(false); return word("false");
        case 'n': out = Value{}; return word("null");
        default: return number(out);
        }
    }

    bool object(Value& out) {
        if (++depth > kMaxDepth) return false;
        out = Value::object();
        ++pos;
        space();
        if (at() == '}') return ++pos, --depth, true;
        while (true) {
            space();
            std::string key;
            if (at() != '"' || !string(key) || out.get(key)) return false;
            space();
            if (at() != ':') return false;
            ++pos;
            Value v;
            if (!value(v)) return false;
            out.keys.push_back(std::move(key));
            out.items.push_back(std::move(v));
            space();
            const char c = at();
            if (end()) return false;
            ++pos;
            if (c == '}') return --depth, true;
            if (c != ',') return false;
        }
    }

    bool array(Value& out) {
        if (++depth > kMaxDepth) return false;
        out = Value::array();
        ++pos;
        space();
        if (at() == ']') return ++pos, --depth, true;
        while (true) {
            Value v;
            if (!value(v)) return false;
            out.items.push_back(std::move(v));
            space();
            if (end()) return false;
            const char c = s[pos++];
            if (c == ']') return --depth, true;
            if (c != ',') return false;
        }
    }

    bool digits() {
        const size_t from = pos;
        while (!end() && s[pos] >= '0' && s[pos] <= '9') ++pos;
        return pos > from;
    }
    bool number(Value& out) {
        const size_t from = pos;
        if (at() == '-') ++pos;
        if (at() == '0') ++pos;
        else if (!digits()) return false;
        if (at() == '.') {
            ++pos;
            if (!digits()) return false;
        }
        if (at() == 'e' || at() == 'E') {
            ++pos;
            if (at() == '+' || at() == '-') ++pos;
            if (!digits()) return false;
        }
        out.kind = Value::Kind::Number;
        out.text = std::string(s.substr(from, pos - from));
        return true;
    }

    bool hex4(unsigned& out) {
        if (pos + 4 > s.size()) return false;
        out = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = s[pos++];
            const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (d < 0) return false;
            out = out << 4 | unsigned(d);
        }
        return true;
    }
    static void put(std::string& out, unsigned cp) {
        if (cp < 0x80) out += char(cp);
        else if (cp < 0x800) out += char(0xC0 | cp >> 6), out += char(0x80 | (cp & 0x3F));
        else if (cp < 0x10000) out += char(0xE0 | cp >> 12), out += char(0x80 | (cp >> 6 & 0x3F)), out += char(0x80 | (cp & 0x3F));
        else
            out += char(0xF0 | cp >> 18), out += char(0x80 | (cp >> 12 & 0x3F)), out += char(0x80 | (cp >> 6 & 0x3F)),
                out += char(0x80 | (cp & 0x3F));
    }
    // One UTF-8 character as it stands, checked: no overlong form, no surrogate.
    bool utf8(std::string& out) {
        const unsigned char lead = static_cast<unsigned char>(s[pos]);
        const size_t n = lead < 0x80 ? 1 : (lead >> 5) == 6 ? 2 : (lead >> 4) == 14 ? 3 : (lead >> 3) == 30 ? 4 : 0;
        if (n == 0 || pos + n > s.size()) return false;
        unsigned cp = n == 1 ? lead : lead & (0xFFu >> (n + 1));
        for (size_t i = 1; i < n; ++i) {
            const unsigned char c = static_cast<unsigned char>(s[pos + i]);
            if ((c & 0xC0) != 0x80) return false;
            cp = cp << 6 | (c & 0x3Fu);
        }
        constexpr unsigned kLeast[] = {0, 0, 0x80, 0x800, 0x10000};
        if (cp < kLeast[n] || (cp >= 0xD800 && cp < 0xE000) || cp > 0x10FFFF) return false;
        out.append(s.substr(pos, n));
        pos += n;
        return true;
    }
    bool string(std::string& out) {
        ++pos;
        out.clear();
        while (!end()) {
            const unsigned char c = static_cast<unsigned char>(s[pos]);
            if (c == '"') return ++pos, true;
            if (c < 0x20) return false;
            if (c != '\\') {
                if (!utf8(out)) return false;
                continue;
            }
            if (++pos >= s.size()) return false;
            switch (s[pos++]) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u': {
                unsigned cp = 0, low = 0;
                if (!hex4(cp) || (cp >= 0xDC00 && cp < 0xE000)) return false;
                if (cp >= 0xD800 && cp < 0xDC00) {
                    if (!word("\\u") || !hex4(low) || low < 0xDC00 || low >= 0xE000) return false;
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                }
                put(out, cp);
                break;
            }
            default: return false;
            }
        }
        return false;
    }
};

void writeString(std::string& out, const std::string& s) {
    constexpr char kHex[] = "0123456789abcdef";
    out += '"';
    for (const char ch : s) {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (c == '"' || c == '\\') out += '\\', out += ch;
        else if (c < 0x20) out += "\\u00", out += kHex[c >> 4], out += kHex[c & 15];
        else out += ch;
    }
    out += '"';
}

void writeTo(std::string& out, const Value& v) {
    switch (v.kind) {
    case Value::Kind::Null: out += "null"; break;
    case Value::Kind::Bool: out += v.flag ? "true" : "false"; break;
    case Value::Kind::Number: out += v.text; break;
    case Value::Kind::String: writeString(out, v.text); break;
    case Value::Kind::Array:
        out += '[';
        for (size_t i = 0; i < v.items.size(); ++i) {
            if (i) out += ',';
            writeTo(out, v.items[i]);
        }
        out += ']';
        break;
    case Value::Kind::Object:
        out += '{';
        for (size_t i = 0; i < v.items.size(); ++i) {
            if (i) out += ',';
            writeString(out, v.keys[i]);
            out += ':';
            writeTo(out, v.items[i]);
        }
        out += '}';
        break;
    }
}

}  // namespace

bool parseJson(std::string_view text, Value& out) {
    Parser p{text};
    if (!p.value(out)) return false;
    p.space();
    return p.end();
}

std::string writeJson(const Value& v) {
    std::string out;
    writeTo(out, v);
    return out;
}

}  // namespace pfe::triggers

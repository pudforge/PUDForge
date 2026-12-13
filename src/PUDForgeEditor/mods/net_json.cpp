#include "mods/net_json.h"

#include <cmath>
#include <cstdio>

namespace pfe::mods {
namespace {

// The next code point of UTF-8 text; a byte that starts no valid sequence reads as U+FFFD, as .NET's decoder does.
unsigned nextCodePoint(std::string_view s, size_t& i) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    if (c < 0x80) return ++i, c;
    const int extra = (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
    if (extra < 0 || i + size_t(extra) >= s.size()) return ++i, 0xFFFD;
    unsigned cp = extra == 1 ? (c & 0x1F) : extra == 2 ? (c & 0x0F) : (c & 0x07);
    for (int k = 1; k <= extra; k++) {
        const unsigned char d = static_cast<unsigned char>(s[i + size_t(k)]);
        if ((d & 0xC0) != 0x80) return ++i, 0xFFFD;
        cp = cp << 6 | (d & 0x3F);
    }
    const unsigned minimum[] = {0, 0x80, 0x800, 0x10000};
    if (cp < minimum[extra] || cp > 0x10FFFF || (cp >= 0xD800 && cp < 0xE000)) return ++i, 0xFFFD;
    i += size_t(extra) + 1;
    return cp;
}

void escapeUnit(std::string& out, unsigned unit) {
    char b[8];
    std::snprintf(b, sizeof b, "\\u%04X", unit);
    out += b;
}

void write(std::string& out, const Json& j, int depth) {
    const std::string pad(size_t(depth + 1) * 2, ' ');
    const std::string close(size_t(depth) * 2, ' ');
    switch (j.type) {
    case Json::Type::Null: out += "null"; break;
    case Json::Type::Bool: out += j.b ? "true" : "false"; break;
    case Json::Type::Number: {
        char b[40];
        if (std::isfinite(j.n) && j.n == std::floor(j.n) && std::fabs(j.n) < 9.2e18) std::snprintf(b, sizeof b, "%lld", static_cast<long long>(j.n));
        else std::snprintf(b, sizeof b, "%.17g", j.n);
        out += b;
        break;
    }
    case Json::Type::String: out += netJsonString(j.s); break;
    case Json::Type::Array:
        if (j.items.empty()) {
            out += "[]";
            break;
        }
        out += "[";
        for (size_t i = 0; i < j.items.size(); ++i) {
            out += i ? ",\r\n" : "\r\n";
            out += pad;
            write(out, j.items[i], depth + 1);
        }
        out += "\r\n" + close + "]";
        break;
    case Json::Type::Object:
        if (j.fields.empty()) {
            out += "{}";
            break;
        }
        out += "{";
        for (size_t i = 0; i < j.fields.size(); ++i) {
            out += i ? ",\r\n" : "\r\n";
            out += pad + netJsonString(j.fields[i].first) + ": ";
            write(out, j.fields[i].second, depth + 1);
        }
        out += "\r\n" + close + "}";
        break;
    }
}

}  // namespace

std::string netJsonString(std::string_view s) {
    std::string out = "\"";
    for (size_t i = 0; i < s.size();) {
        const unsigned cp = nextCodePoint(s, i);
        switch (cp) {
        case '\\': out += "\\\\"; continue;
        case '\n': out += "\\n"; continue;
        case '\r': out += "\\r"; continue;
        case '\t': out += "\\t"; continue;
        case '\b': out += "\\b"; continue;
        case '\f': out += "\\f"; continue;
        default: break;
        }
        const bool plain = cp >= 0x20 && cp < 0x7F && cp != '"' && cp != '&' && cp != '\'' && cp != '+' && cp != '<' && cp != '>' && cp != '`';
        if (plain) out += char(cp);
        else if (cp < 0x10000) escapeUnit(out, cp);
        else escapeUnit(out, 0xD800 + ((cp - 0x10000) >> 10)), escapeUnit(out, 0xDC00 + ((cp - 0x10000) & 0x3FF));
    }
    return out + "\"";
}

std::string netJsonText(const Json& value) {
    std::string out;
    write(out, value, 0);
    return out;
}

bool parseJson(std::string_view text, Json& out, std::string& error) {
    if (text.size() >= 3 && text.substr(0, 3) == "\xEF\xBB\xBF") text.remove_prefix(3);
    const std::string owned(text);
    JsonParser parser{owned};
    out = parser.value();
    parser.ws();
    if (!parser.ok || parser.i != owned.size()) {
        error = "not valid JSON (at byte " + std::to_string(parser.i) + ")";
        return false;
    }
    return true;
}

Field readString(const Json& object, const char* key, std::string& out) {
    const Json* v = object.get(key);
    if (!v) return Field::Missing;
    if (v->type == Json::Type::Null) return Field::Null;
    if (v->type != Json::Type::String) return Field::WrongType;
    out = v->s;
    return Field::Ok;
}

Field readInt(const Json& object, const char* key, long long& out) {
    const Json* v = object.get(key);
    if (!v) return Field::Missing;
    if (v->type == Json::Type::Null) return Field::Null;
    if (v->type != Json::Type::Number || v->n != std::floor(v->n) || std::fabs(v->n) > 9.007199254740992e15) return Field::WrongType;
    out = static_cast<long long>(v->n);
    return Field::Ok;
}

Field readBool(const Json& object, const char* key, bool& out) {
    const Json* v = object.get(key);
    if (!v) return Field::Missing;
    if (v->type == Json::Type::Null) return Field::Null;
    if (v->type != Json::Type::Bool) return Field::WrongType;
    out = v->b;
    return Field::Ok;
}

}  // namespace pfe::mods

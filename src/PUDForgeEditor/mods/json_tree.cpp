#include "mods/json_tree.h"

#include <cctype>
#include <cstdio>

namespace pfe::mods {
namespace {

constexpr int kMaxDepth = 256;

void appendUtf8(std::string& out, unsigned cp) {
    if (cp < 0x80) out += char(cp);
    else if (cp < 0x800) out += char(0xC0 | (cp >> 6)), out += char(0x80 | (cp & 0x3F));
    else if (cp < 0x10000) out += char(0xE0 | (cp >> 12)), out += char(0x80 | ((cp >> 6) & 0x3F)), out += char(0x80 | (cp & 0x3F));
    else
        out += char(0xF0 | (cp >> 18)), out += char(0x80 | ((cp >> 12) & 0x3F)), out += char(0x80 | ((cp >> 6) & 0x3F)),
            out += char(0x80 | (cp & 0x3F));
}

struct Parser {
    std::string_view t;
    std::vector<JsonTree::Node>& nodes;
    bool readOnly;
    size_t i = 0;
    std::string error;

    void space() {
        while (i < t.size() && (t[i] == ' ' || t[i] == '\t' || t[i] == '\r' || t[i] == '\n')) ++i;
    }
    bool fail(const char* why) {
        if (error.empty()) error = std::string(why) + " at byte " + std::to_string(i) + ".";
        return false;
    }
    bool hex4(unsigned& v) {
        if (i + 4 > t.size()) return false;
        v = 0;
        for (int k = 0; k < 4; ++k) {
            const char c = t[i++];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= unsigned(c - '0');
            else if (c >= 'a' && c <= 'f') v |= unsigned(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= unsigned(c - 'A' + 10);
            else return false;
        }
        return true;
    }
    bool string(std::string& out) {
        if (i >= t.size() || t[i] != '"') return fail("Expected a string");
        ++i;
        while (i < t.size() && t[i] != '"') {
            const char c = t[i++];
            if (static_cast<unsigned char>(c) < 0x20) return fail("A control character in a string");
            if (c != '\\') {
                out += c;
                continue;
            }
            if (i >= t.size()) break;
            switch (const char e = t[i++]) {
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
                if (!hex4(cp)) return fail("A bad \\u escape");
                if (cp >= 0xD800 && cp < 0xDC00 && i + 1 < t.size() && t[i] == '\\' && t[i + 1] == 'u') {
                    const size_t back = i;
                    i += 2;
                    unsigned lo = 0;
                    if (hex4(lo) && lo >= 0xDC00 && lo < 0xE000) cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    else i = back;
                }
                appendUtf8(out, cp);
                break;
            }
            default: (void)e; return fail("A bad escape");
            }
        }
        if (i >= t.size()) return fail("A string with no end");
        ++i;
        return true;
    }
    bool number() {
        const size_t from = i;
        if (i < t.size() && t[i] == '-') ++i;
        if (i >= t.size() || !std::isdigit(static_cast<unsigned char>(t[i]))) return fail("Expected a value");
        while (i < t.size() && (std::isdigit(static_cast<unsigned char>(t[i])) || t[i] == '.' || t[i] == 'e' || t[i] == 'E' || t[i] == '+' || t[i] == '-'))
            ++i;
        return i > from;
    }
    bool word(const char* w) {
        const std::string_view s(w);
        if (t.substr(i, s.size()) != s) return fail("Expected a value");
        i += s.size();
        return true;
    }
    // Parses a value into node `n` (already pushed with its name, depth and parent).
    bool value(int n, int depth) {
        if (depth > kMaxDepth) return fail("Nested too deep");
        space();
        if (i >= t.size()) return fail("Expected a value");
        nodes[size_t(n)].start = i;
        nodes[size_t(n)].readOnly = readOnly;
        const char c = t[i];
        if (c == '{' || c == '[') {
            const bool object = c == '{';
            nodes[size_t(n)].kind = object ? JsonTree::Kind::Object : JsonTree::Kind::Array;
            ++i;
            space();
            const char close = object ? '}' : ']';
            if (i < t.size() && t[i] == close) {
                ++i;
            } else {
                for (int index = 0;; ++index) {
                    JsonTree::Node child;
                    if (object) {
                        space();
                        if (!string(child.name)) return false;
                        space();
                        if (i >= t.size() || t[i] != ':') return fail("Expected ':'");
                        ++i;
                    } else {
                        child.name = "[" + std::to_string(index) + "]";
                    }
                    child.depth = nodes[size_t(n)].depth + 1;
                    child.parent = n;
                    nodes.push_back(std::move(child));
                    const int at = int(nodes.size()) - 1;
                    nodes[size_t(n)].children.push_back(at);
                    if (!value(at, depth + 1)) return false;
                    space();
                    if (i < t.size() && t[i] == ',') {
                        ++i;
                        continue;
                    }
                    if (i < t.size() && t[i] == close) {
                        ++i;
                        break;
                    }
                    return fail(object ? "Expected ',' or '}'" : "Expected ',' or ']'");
                }
            }
        } else if (c == '"') {
            nodes[size_t(n)].kind = JsonTree::Kind::String;
            std::string s;
            if (!string(s)) return false;
            nodes[size_t(n)].value = std::move(s);
        } else if (c == 't' || c == 'f') {
            nodes[size_t(n)].kind = JsonTree::Kind::Bool;
            if (!word(c == 't' ? "true" : "false")) return false;
            nodes[size_t(n)].value = c == 't' ? "true" : "false";
        } else if (c == 'n') {
            nodes[size_t(n)].kind = JsonTree::Kind::Null;
            if (!word("null")) return false;
            nodes[size_t(n)].value = "null";
        } else {
            nodes[size_t(n)].kind = JsonTree::Kind::Number;
            if (!number()) return false;
            nodes[size_t(n)].value = std::string(t.substr(nodes[size_t(n)].start, i - nodes[size_t(n)].start));
        }
        nodes[size_t(n)].length = i - nodes[size_t(n)].start;
        return true;
    }
};

// A JSON number exactly: -?(0|[1-9][0-9]*)(\.[0-9]+)?([eE][+-]?[0-9]+)?
bool isJsonNumber(const std::string& s) {
    size_t k = 0;
    auto digits = [&] {
        const size_t from = k;
        while (k < s.size() && std::isdigit(static_cast<unsigned char>(s[k]))) ++k;
        return k > from;
    };
    if (k < s.size() && s[k] == '-') ++k;
    if (k < s.size() && s[k] == '0') ++k;
    else if (!digits()) return false;
    if (k < s.size() && s[k] == '.') {
        ++k;
        if (!digits()) return false;
    }
    if (k < s.size() && (s[k] == 'e' || s[k] == 'E')) {
        ++k;
        if (k < s.size() && (s[k] == '+' || s[k] == '-')) ++k;
        if (!digits()) return false;
    }
    return k == s.size() && !s.empty();
}

std::string quoted(const std::string& s) {
    std::string o = "\"";
    for (const char c : s) {
        switch (c) {
        case '"': o += "\\\""; break;
        case '\\': o += "\\\\"; break;
        case '\n': o += "\\n"; break;
        case '\r': o += "\\r"; break;
        case '\t': o += "\\t"; break;
        case '\b': o += "\\b"; break;
        case '\f': o += "\\f"; break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) {
                char b[8];
                std::snprintf(b, sizeof b, "\\u%04x", unsigned(static_cast<unsigned char>(c)));
                o += b;
            } else {
                o += c;
            }
        }
    }
    return o + "\"";
}

bool containsNoCase(const std::string& hay, const std::string& lowNeedle) {
    if (lowNeedle.empty()) return true;
    if (hay.size() < lowNeedle.size()) return false;
    for (size_t at = 0; at + lowNeedle.size() <= hay.size(); ++at) {
        size_t k = 0;
        while (k < lowNeedle.size() && char(std::tolower(static_cast<unsigned char>(hay[at + k]))) == lowNeedle[k]) ++k;
        if (k == lowNeedle.size()) return true;
    }
    return false;
}

}  // namespace

bool JsonTree::parse(std::string_view text, JsonTree& out, std::string& error, bool readOnly) {
    out = JsonTree{};
    out.readOnly_ = readOnly;
    // (a UTF-8 BOM, as Notepad leaves, is kept in the text and skipped by the reader)
    const size_t bom = text.size() >= 3 && text.substr(0, 3) == "\xEF\xBB\xBF" ? 3 : 0;
    out.source_ = std::string(text);
    out.nodes_.push_back(Node{});
    Parser p{text, out.nodes_, readOnly};
    p.i = bom;
    if (!p.value(0, 0)) return error = "Not JSON: " + p.error, false;
    p.space();
    if (p.i != text.size()) return error = "Not JSON: text after the end at byte " + std::to_string(p.i) + ".", false;
    out.nodes_[0].expanded = true;
    out.rebuildRows();
    return true;
}

int JsonTree::child(int parent, std::string_view name) const {
    for (int c : nodes_[size_t(parent)].children)
        if (nodes_[size_t(c)].name == name) return c;
    return -1;
}

void JsonTree::setExpanded(int i, bool open) {
    if (i <= 0 || i >= int(nodes_.size()) || nodes_[size_t(i)].children.empty()) return;
    nodes_[size_t(i)].expanded = open;
    rebuildRows();
}

void JsonTree::collapseAll() {
    for (size_t i = 1; i < nodes_.size(); ++i) nodes_[i].expanded = false;
    rebuildRows();
}

void JsonTree::setFilter(std::string filter) {
    for (char& c : filter) c = char(std::tolower(static_cast<unsigned char>(c)));
    filter_ = std::move(filter);
    rebuildRows();
}

bool JsonTree::matches(int i) const {
    const Node& n = nodes_[size_t(i)];
    return containsNoCase(n.name, filter_) || containsNoCase(n.value, filter_);
}

void JsonTree::addRows(int i, std::vector<int>& out) const {
    for (int c : nodes_[size_t(i)].children) {
        if (!filter_.empty() && !shownByFilter_[size_t(c)]) continue;
        out.push_back(c);
        // A filter shows the way to each match whatever is open; a match's own children only when it is open.
        const bool open = nodes_[size_t(c)].expanded || (!filter_.empty() && !matches(c));
        if (open) addRows(c, out);
    }
}

void JsonTree::rebuildRows() {
    if (!filter_.empty()) {
        // Children come after their parents in the list, so one pass from the end marks every parent of a match.
        shownByFilter_.assign(nodes_.size(), 0);
        for (size_t i = nodes_.size(); i-- > 1;) {
            if (matches(int(i))) shownByFilter_[i] = 1;
            if (shownByFilter_[i] && nodes_[i].parent > 0) shownByFilter_[size_t(nodes_[i].parent)] = 1;
        }
    }
    rows_.clear();
    addRows(0, rows_);
}

bool JsonTree::setValue(int i, const std::string& typed) {
    if (i <= 0 || i >= int(nodes_.size())) return false;
    Node& n = nodes_[size_t(i)];
    n.error.clear();
    if (n.readOnly) return n.error = "The game's own file: use Copy and edit to change it in the mod.", false;
    std::string written;
    switch (n.kind) {
    case Kind::String: written = quoted(typed); break;
    case Kind::Number:
        if (!isJsonNumber(typed)) return n.error = "\"" + typed + "\" is not a number, and this value must stay a number.", false;
        written = typed;
        break;
    case Kind::Bool:
        if (typed != "true" && typed != "false") return n.error = "This value is true or false.", false;
        written = typed;
        break;
    default: return n.error = "This value cannot be edited here.", false;
    }
    if (typed == n.value) return true;
    n.value = typed;
    n.written = std::move(written);
    edited_ = true;
    if (!filter_.empty()) rebuildRows();
    return true;
}

std::string JsonTree::text() const {
    if (!edited_) return source_;
    // The leaves in the order of the text (the node list is in that order), each edited one in place of its span.
    std::string out;
    out.reserve(source_.size());
    size_t at = 0;
    for (const Node& n : nodes_) {
        if (n.written.empty()) continue;
        out.append(source_, at, n.start - at);
        out += n.written;
        at = n.start + n.length;
    }
    out.append(source_, at, std::string::npos);
    return out;
}

const char* JsonTree::typeLabel(Kind kind) {
    switch (kind) {
    case Kind::String: return "";
    case Kind::Number: return "number";
    case Kind::Bool: return "boolean";
    case Kind::Null: return "null";
    case Kind::Object: return "object";
    default: return "array";
    }
}

}  // namespace pfe::mods

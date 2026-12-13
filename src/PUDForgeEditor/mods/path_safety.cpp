#include "mods/path_safety.h"

#include <algorithm>
#include <cctype>
#include <vector>

namespace pfe::mods {
namespace {

const char* const kReserved[] = {"CON",  "PRN",  "AUX",  "NUL",  "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7",
                                 "COM8", "COM9", "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9"};

bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f'; }

std::string_view trim(std::string_view s) {
    while (!s.empty() && isSpace(s.front())) s.remove_prefix(1);
    while (!s.empty() && isSpace(s.back())) s.remove_suffix(1);
    return s;
}

std::string upper(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = char(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

// The part before the first dot, as Windows reads a device name ("nul.txt" is NUL).
bool isReserved(std::string_view segment) {
    const std::string stem = upper(segment.substr(0, segment.find('.')));
    return std::any_of(std::begin(kReserved), std::end(kReserved), [&](const char* r) { return stem == r; });
}

std::vector<std::string_view> split(std::string_view s, std::string_view separators) {
    std::vector<std::string_view> out;
    size_t at = 0;
    for (;;) {
        const size_t cut = s.find_first_of(separators, at);
        out.push_back(s.substr(at, cut == std::string_view::npos ? std::string_view::npos : cut - at));
        if (cut == std::string_view::npos) return out;
        at = cut + 1;
    }
}

// Path.GetInvalidFileNameChars on Windows.
bool invalidNameChar(unsigned char c) { return c < 32 || c == '"' || c == '<' || c == '>' || c == '|' || c == ':' || c == '*' || c == '?' || c == '\\' || c == '/'; }

}  // namespace

std::string normalizePath(std::string_view relativePath) {
    std::string p(relativePath);
    std::replace(p.begin(), p.end(), '\\', '/');
    std::string_view v = trim(p);
    while (v.substr(0, 2) == "./") v.remove_prefix(2);
    while (!v.empty() && v.front() == '/') v.remove_prefix(1);
    while (!v.empty() && v.back() == '/') v.remove_suffix(1);
    return std::string(v);
}

bool isSafeRelativePath(std::string_view relativePath, std::string& error) {
    error.clear();
    // Judged on the raw text: normalizing trims a leading slash, which would make "/windows/x" relative.
    const std::string_view raw = trim(relativePath);
    if (raw.empty()) return error = "Path is empty.", false;
    const bool drive = raw.size() >= 2 && raw[1] == ':' && std::isalpha(static_cast<unsigned char>(raw[0])) && static_cast<unsigned char>(raw[0]) < 0x80;
    if (raw[0] == '/' || raw[0] == '\\' || drive) return error = "Path must be relative to the game's Data folder.", false;
    if (raw.size() >= 2 && raw[1] == ':') return error = "Path must not contain a drive letter.", false;

    // Windows drops a trailing space or dot, so "foo " and "foo" are one file while a manifest lists two.
    for (std::string_view segment : split(relativePath, "/\\")) {
        if (!segment.empty() && (segment.back() == ' ' || segment.back() == '.') && segment != "." && segment != "..")
            return error = "Path segment '" + std::string(segment) + "' ends with a space or dot, which Windows does not preserve.", false;
    }

    const std::string p = normalizePath(relativePath);
    if (p.empty()) return error = "Path is empty.", false;
    if (p.size() > 240) return error = "Path is too long.", false;
    for (std::string_view segment : split(p, "/")) {
        if (segment.empty()) return error = "Path contains an empty folder name.", false;
        if (segment == "." || segment == "..") return error = "Path must not navigate outside the Data folder.", false;
        if (segment.back() == ' ' || segment.back() == '.') return error = "Path segment '" + std::string(segment) + "' ends with a space or dot.", false;
        if (std::any_of(segment.begin(), segment.end(), [](char c) { return invalidNameChar(static_cast<unsigned char>(c)); }))
            return error = "Path segment '" + std::string(segment) + "' contains characters Windows does not allow.", false;
        if (isReserved(segment)) return error = "'" + std::string(segment) + "' is a reserved Windows device name.", false;
    }
    return true;
}

bool resolveUnder(const std::filesystem::path& root, std::string_view relativePath, std::filesystem::path& full, std::string& error) {
    full.clear();
    if (!isSafeRelativePath(relativePath, error)) return false;
    std::error_code ec;
    std::filesystem::path base = std::filesystem::absolute(root, ec).lexically_normal();
    if (!base.empty() && !base.has_filename()) base = base.parent_path();  // (a trailing separator)
    const std::filesystem::path candidate = (base / u8path(normalizePath(relativePath))).lexically_normal();
    // Compared without case, as Windows does; both are normalised, so a ".." cannot hide.
    const std::string b = pathUtf8(base), c = pathUtf8(candidate);
    const char sep = char(std::filesystem::path::preferred_separator);
    if (c.size() <= b.size() + 1 || !equalsIgnoreCase(std::string_view(c).substr(0, b.size()), b) || c[b.size()] != sep)
        return error = "Path resolves outside the target folder.", false;
    full = candidate;
    return true;
}

bool isValidModId(std::string_view id) {
    if (id.size() < 2 || id.size() > 64) return false;
    auto lowerOrDigit = [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); };
    if (!lowerOrDigit(id[0])) return false;
    for (char c : id.substr(1))
        if (!lowerOrDigit(c) && c != '.' && c != '_' && c != '-') return false;
    return !isReserved(id);
}

std::string suggestModId(std::string_view name) {
    std::string slug;
    for (unsigned char c : name) {
        if (c >= 0x80 && (c & 0xC0) == 0x80) continue;  // (one '-' per character, not per byte)
        slug += std::isalnum(c) && c < 0x80 ? char(std::tolower(c)) : '-';
    }
    for (size_t at; (at = slug.find("--")) != std::string::npos;) slug.erase(at, 1);
    auto edge = [](char c) { return c == '-' || c == '.' || c == '_'; };
    while (!slug.empty() && edge(slug.front())) slug.erase(0, 1);
    while (!slug.empty() && edge(slug.back())) slug.pop_back();
    if (slug.size() < 2) slug = "mod-" + slug;
    if (slug.size() > 63) {
        slug.resize(63);
        while (!slug.empty() && slug.back() == '-') slug.pop_back();
    }
    return slug;
}

std::filesystem::path u8path(std::string_view utf8) {
#if defined(__cpp_char8_t)
    return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
#else
    return std::filesystem::u8path(utf8.begin(), utf8.end());
#endif
}

std::string pathUtf8(const std::filesystem::path& path) {
#if defined(__cpp_char8_t)
    const std::u8string s = path.u8string();
    return std::string(s.begin(), s.end());
#else
    return path.u8string();
#endif
}

bool equalsIgnoreCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); i++)
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
    return true;
}

bool lessIgnoreCase(std::string_view a, std::string_view b) {
    // OrdinalIgnoreCase: by the upper-cased code unit, as .NET sorts.
    const size_t n = std::min(a.size(), b.size());
    for (size_t i = 0; i < n; i++) {
        const int x = std::toupper(static_cast<unsigned char>(a[i])), y = std::toupper(static_cast<unsigned char>(b[i]));
        if (x != y) return x < y;
    }
    return a.size() < b.size();
}

}  // namespace pfe::mods

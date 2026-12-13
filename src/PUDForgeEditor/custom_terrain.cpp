#include "custom_terrain.h"

#include <algorithm>
#include <exception>
#include <fstream>
#include <iterator>
#include <sstream>
#include <system_error>

#include "file_write.h"
#include "json.h"

namespace pfe {

namespace fs = std::filesystem;

int CustomTerrain::count() const { return int(std::count(mask.begin(), mask.end(), uint8_t(1))); }

namespace {

// path::string() throws on Windows for a letter outside the system's code page.
std::string pathText(const fs::path& p) {
    const auto u = p.u8string();
    return std::string(u.begin(), u.end());
}

fs::path pathOf(const std::string& utf8) {
#if defined(__cpp_char8_t)
    return fs::path(std::u8string(utf8.begin(), utf8.end()));
#else
    return fs::u8path(utf8);
#endif
}

bool codePoints(const std::string& s, std::vector<char32_t>& out) {
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        const int n = c < 0x80 ? 0 : (c >> 5) == 6 ? 1 : (c >> 4) == 14 ? 2 : (c >> 3) == 30 ? 3 : -1;
        if (n < 0 || i + size_t(n) >= s.size() + (n ? 0 : 1)) return false;
        char32_t cp = n == 0 ? c : n == 1 ? (c & 0x1F) : n == 2 ? (c & 0x0F) : (c & 0x07);
        for (int k = 1; k <= n; ++k) {
            const unsigned char d = static_cast<unsigned char>(s[i + size_t(k)]);
            if ((d >> 6) != 2) return false;
            cp = cp << 6 | (d & 0x3F);
        }
        out.push_back(cp);
        i += size_t(n) + 1;
    }
    return true;
}

// A letter outside ASCII, roughly: not punctuation, a symbol or a picture of the common blocks. StarDraft's rule, so a
// name one editor takes the other takes too.
bool otherLetter(char32_t c) {
    if (c < 0xC0 || c == 0xD7 || c == 0xF7) return false;
    if (c >= 0x2000 && c <= 0x2BFF) return false;
    if (c >= 0x3000 && c <= 0x303F) return false;
    if (c >= 0xD800 && c <= 0xDFFF) return false;
    if (c >= 0xE000 && c <= 0xF8FF) return false;
    if (c >= 0xFE30 && c <= 0xFE4F) return false;
    if ((c >= 0xFF00 && c <= 0xFF0F) || (c >= 0xFF1A && c <= 0xFF20) || (c >= 0xFF3B && c <= 0xFF40) || (c >= 0xFF5B && c <= 0xFF65))
        return false;
    if (c >= 0xFFF0 && c <= 0xFFFF) return false;
    if (c >= 0x1F000) return false;
    return true;
}

char lowerAscii(char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; }

// A file keeps letters in lower case, so names that differ in case share one; a folder keeps its case.
std::string diskName(const std::string& name, bool lower) {
    static const char* const kHex = "0123456789ABCDEF";
    std::string out;
    for (const char ch : name) {
        const unsigned char c = static_cast<unsigned char>(ch);
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-') out += char(c);
        else if (c >= 'A' && c <= 'Z') out += lower ? lowerAscii(char(c)) : char(c);
        else out += '%', out += kHex[c >> 4], out += kHex[c & 15];
    }
    std::string low = out;
    std::transform(low.begin(), low.end(), low.begin(), lowerAscii);
    const bool device = low.find('%') == std::string::npos &&
                        (low == "con" || low == "prn" || low == "aux" || low == "nul" ||
                         (low.size() == 4 && (low.compare(0, 3, "com") == 0 || low.compare(0, 3, "lpt") == 0) && low[3] >= '0' && low[3] <= '9'));
    if (device) out = std::string("%") + kHex[(out[0] & 0xDF) >> 4] + kHex[(out[0] & 0xDF) & 15] + out.substr(1);
    return out;
}

std::string lowerText(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), lowerAscii);
    return s;
}

}  // namespace

const char* customTerrainTilesetName(int tileset) {
    static const char* const kNames[] = {"Forest", "Winter", "Wasteland", "Swamp"};
    return tileset >= 0 && tileset < 4 ? kNames[tileset] : "";
}

int customTerrainTilesetFromName(const std::string& name) {
    for (int i = 0; i < 4; ++i)
        if (lowerText(name) == lowerText(customTerrainTilesetName(i))) return i;
    return -1;
}

bool customTerrainNameOk(const std::string& name, std::string& why) {
    std::vector<char32_t> cps;
    if (!codePoints(name, cps)) return why = "The name is not valid text.", false;
    if (cps.empty()) return why = "Type a name.", false;
    if (cps.size() > kCustomTerrainNameMax) return why = "The name is too long (" + std::to_string(kCustomTerrainNameMax) + " characters at most).", false;
    if (cps.front() == ' ' || cps.back() == ' ') return why = "The name cannot start or end with a space.", false;
    for (char32_t c : cps) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '_' || c == '-' || otherLetter(c);
        if (!ok) return why = "Use only letters, digits, spaces, \"_\" and \"-\" in the name.", false;
    }
    // A letter outside ASCII is 6 to 12 bytes of the file's name, and the name has to fit a file system's names.
    if (customTerrainFileName(name).size() > kCustomTerrainFileNameMax) return why = "The name is too long. Use fewer letters.", false;
    return true;
}

std::string customTerrainFileName(const std::string& name) { return diskName(name, true); }

bool customTerrainSameName(const std::string& a, const std::string& b) { return customTerrainFileName(a) == customTerrainFileName(b); }

std::string customTerrainNameFromFile(const std::string& fileName) {
    std::string out;
    auto hex = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
    for (size_t i = 0; i < fileName.size(); ++i) {
        if (fileName[i] == '%' && i + 2 < fileName.size() && hex(fileName[i + 1]) >= 0 && hex(fileName[i + 2]) >= 0) {
            out += char(hex(fileName[i + 1]) * 16 + hex(fileName[i + 2]));
            i += 2;
        } else {
            out += fileName[i];
        }
    }
    return out;
}

fs::path customTerrainFolderPath(const fs::path& root, int tileset, const std::string& sub) {
    fs::path dir = root / customTerrainTilesetName(tileset);
    std::stringstream in(sub);
    std::error_code ec;
    for (std::string part; std::getline(in, part, '/');) {
        if (part.empty()) continue;
        fs::path next = dir / pathOf(diskName(part, false));
        // A folder made by hand keeps its own spelling on the disk: find it by the name the list shows.
        if (!fs::exists(next, ec))
            for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
                if (it->is_directory(ec) && customTerrainNameFromFile(pathText(it->path().filename())) == part) {
                    next = it->path();
                    break;
                }
        dir = next;
    }
    return dir;
}

fs::path customTerrainPath(const fs::path& root, int tileset, const std::string& name, const std::string& sub) {
    return customTerrainFolderPath(root, tileset, sub) / pathOf(customTerrainFileName(name) + kCustomTerrainExtension);
}

std::string customTerrainText(const CustomTerrain& s) {
    std::string tiles, mask;
    bool whole = true;
    const size_t n = size_t(s.width) * size_t(s.height);
    for (size_t i = 0; i < n; ++i) {
        const bool in = i < s.mask.size() && s.mask[i];
        // A row a line: custom terrain is read as often by a person pasting it as by a program.
        if (i) tiles += s.width > 0 && i % size_t(s.width) == 0 ? ",\n  " : ", ";
        tiles += std::to_string(in && i < s.tiles.size() ? s.tiles[i] : 0);
        mask += in ? '1' : '0';
        whole = whole && in;
    }
    return "{\"version\": " + std::to_string(kCustomTerrainVersion) + ", \"name\": " + quote(s.name) + ", \"tileset\": " + quote(customTerrainTilesetName(s.tileset)) +
           ", \"created\": " + std::to_string(s.created) + ", \"width\": " + std::to_string(s.width) + ", \"height\": " + std::to_string(s.height) +
           ",\n \"tiles\": [" + tiles + "]" + (whole ? "" : ",\n \"mask\": \"" + mask + "\"") + "}\n";
}

bool parseCustomTerrain(const std::string& text, CustomTerrain& out, std::string& error) {
    const size_t first = text.find('{'), last = text.rfind('}');
    if (first == std::string::npos || last == std::string::npos || last < first) return error = "it is not custom terrain", false;
    const std::string json = text.substr(first, last - first + 1);
    JsonParser p{json};
    const Json j = p.value();
    if (!p.ok || j.type != Json::Type::Object || !j.get("tiles") || !j.get("width") || !j.get("height") || !j.get("tileset"))
        return error = "it is not custom terrain", false;
    CustomTerrain s;
    s.name = j.str("name");
    s.tileset = customTerrainTilesetFromName(j.str("tileset"));
    s.width = j.integer("width", 0), s.height = j.integer("height", 0);
    const Json* created = j.get("created");
    s.created = created && created->type == Json::Type::Number ? int64_t(created->n) : 0;
    const Json* tiles = j.get("tiles");
    std::string mask = j.str("mask");
    if (!j.get("mask") && tiles && tiles->type == Json::Type::Array) mask.assign(tiles->items.size(), '1');
    if (s.tileset < 0) return error = "its tileset is not one of Warcraft II's", false;
    std::string why;
    if (!customTerrainNameOk(s.name, why)) return error = why, false;
    if (s.width < 1 || s.height < 1 || s.width > kCustomTerrainSizeMax || s.height > kCustomTerrainSizeMax || !tiles || tiles->type != Json::Type::Array ||
        tiles->items.size() != size_t(s.width) * size_t(s.height) || mask.size() != tiles->items.size())
        return error = "the fields of the custom terrain are not complete", false;
    for (size_t i = 0; i < mask.size(); ++i) {
        const Json& t = tiles->items[i];
        s.tiles.push_back(t.type == Json::Type::Number && t.n >= 0 && t.n <= 0xFFFF ? uint16_t(t.n) : 0);
        s.mask.push_back(mask[i] == '1' ? 1 : 0);
    }
    if (s.count() == 0) return error = "the custom terrain has no tiles", false;
    out = std::move(s);
    return true;
}

bool readCustomTerrain(const fs::path& file, CustomTerrain& out, std::string& error) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return error = "cannot read " + pathText(file), false;
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (!parseCustomTerrain(text, out, error)) return error = pathText(file) + ": " + error, false;
    out.file = file;
    return true;
}

bool writeCustomTerrain(const fs::path& root, CustomTerrain& s, std::string& error) {
    std::string why;
    if (!customTerrainNameOk(s.name, why)) return error = why, false;
    if (root.empty()) return error = "there is no folder for custom terrain", false;
    const fs::path file = customTerrainPath(root, s.tileset, s.name, s.folder);
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    if (ec) return error = "cannot make the folder " + pathText(file.parent_path()) + " (" + ec.message() + ")", false;
    try {  // (writeFile's error text uses path::string(), which can throw on Windows)
        if (!writeFile(file, customTerrainText(s), error)) return false;
    } catch (const std::exception&) {
        return error = "cannot write " + pathText(file), false;
    }
    s.file = file;
    return true;
}

std::vector<CustomTerrain> listCustomTerrain(const fs::path& root, int tileset) {
    std::vector<CustomTerrain> out;
    std::error_code ec;
    const fs::path dir = root / customTerrainTilesetName(tileset);
    if (root.empty() || !fs::is_directory(dir, ec)) return out;
    for (fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        if (it->path().extension() != kCustomTerrainExtension || !it->is_regular_file(ec)) continue;
        CustomTerrain s;
        std::string err;
        if (!readCustomTerrain(it->path(), s, err) || s.tileset != tileset) continue;
        for (const fs::path& part : fs::relative(it->path().parent_path(), dir, ec))
            if (const std::string p = pathText(part); !p.empty() && p != ".") s.folder += (s.folder.empty() ? "" : "/") + customTerrainNameFromFile(p);
        out.push_back(std::move(s));
    }
    sortCustomTerrain(out, false);
    return out;
}

std::vector<std::string> customTerrainFolders(const fs::path& root, int tileset) {
    std::vector<std::string> out;
    std::error_code ec;
    const fs::path dir = root / customTerrainTilesetName(tileset);
    if (root.empty() || !fs::is_directory(dir, ec)) return out;
    for (fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_directory(ec)) continue;
        std::string sub;
        for (const fs::path& part : fs::relative(it->path(), dir, ec)) sub += (sub.empty() ? "" : "/") + customTerrainNameFromFile(pathText(part));
        if (!sub.empty()) out.push_back(sub);
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

bool findCustomTerrain(const fs::path& root, int tileset, const std::string& name, CustomTerrain& out) {
    for (CustomTerrain& s : listCustomTerrain(root, tileset))
        if (customTerrainSameName(s.name, name)) return out = std::move(s), true;
    return false;
}

bool renameCustomTerrain(const fs::path& root, CustomTerrain& s, const std::string& name, std::string& error) {
    std::string why;
    if (!customTerrainNameOk(name, why)) return error = why, false;
    CustomTerrain other;
    if (!customTerrainSameName(s.name, name) && findCustomTerrain(root, s.tileset, name, other)) return error = "Custom terrain of that name is there already.", false;
    CustomTerrain renamed = s;
    renamed.name = name;
    const fs::path old = s.file;
    if (!writeCustomTerrain(root, renamed, error)) return false;
    std::error_code ec;
    // A change of case only writes the same file (one file for both spellings), so the old one is not removed then.
    if (!old.empty() && !fs::equivalent(old, renamed.file, ec)) fs::remove(old, ec);
    s = std::move(renamed);
    return true;
}

bool deleteCustomTerrain(const CustomTerrain& s, std::string& error) {
    std::error_code ec;
    if (s.file.empty() || !fs::remove(s.file, ec) || ec) return error = "cannot delete " + pathText(s.file), false;
    return true;
}

bool makeCustomTerrainFolder(const fs::path& root, int tileset, const std::string& sub, std::string& error) {
    std::stringstream in(sub);
    std::string why;
    for (std::string part; std::getline(in, part, '/');)
        if (!customTerrainNameOk(part, why)) return error = why, false;
    if (root.empty()) return error = "there is no folder for custom terrain", false;
    std::error_code ec;
    fs::create_directories(customTerrainFolderPath(root, tileset, sub), ec);
    if (ec) return error = "cannot make the folder (" + ec.message() + ")", false;
    return true;
}

bool removeCustomTerrainFolder(const fs::path& root, int tileset, const std::string& sub, std::string& error) {
    if (sub.empty()) return error = "that is not a folder of custom terrain", false;
    const fs::path dir = customTerrainFolderPath(root, tileset, sub);
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) return error = "the folder is not there", false;
    if (!fs::is_empty(dir, ec)) return error = "Only an empty folder can be deleted.", false;
    fs::remove(dir, ec);
    if (ec) return error = "cannot delete the folder (" + ec.message() + ")", false;
    return true;
}

std::vector<std::string> customTerrainNameParts(const std::string& name) {
    std::vector<std::string> parts;
    std::stringstream in(name);
    for (std::string part; std::getline(in, part, '_');)
        if (!part.empty()) parts.push_back(part);
    if (parts.empty()) parts.push_back(name);
    return parts;
}

std::string customTerrainGroup(const CustomTerrain& s) {
    std::string g = s.folder;
    const std::vector<std::string> parts = customTerrainNameParts(s.name);
    for (size_t i = 0; i + 1 < parts.size(); ++i) g += (g.empty() ? "" : "/") + parts[i];
    return g;
}

void sortCustomTerrain(std::vector<CustomTerrain>& stamps, bool newestFirst) {
    std::stable_sort(stamps.begin(), stamps.end(), [newestFirst](const CustomTerrain& a, const CustomTerrain& b) {
        if (newestFirst && a.created != b.created) return a.created > b.created;
        const std::string la = lowerText(a.name), lb = lowerText(b.name);
        return la != lb ? la < lb : a.name < b.name;
    });
}

}  // namespace pfe

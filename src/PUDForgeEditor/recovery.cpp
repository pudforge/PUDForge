#include "recovery.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>

#include "file_write.h"
#include "json.h"

namespace pfe {
namespace fs = std::filesystem;

namespace {

std::string readAll(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

// A key names two files here and nothing anywhere else.
bool goodKey(const std::string& key) {
    return !key.empty() && std::all_of(key.begin(), key.end(), [](unsigned char c) { return std::isdigit(c) || c == '-'; });
}

}  // namespace

std::string newRecoveryKey(int64_t now) {
    static int count = 0;
    return std::to_string(now) + "-" + std::to_string(++count);
}

bool writeRecovery(const fs::path& folder, const RecoveryCopy& copy, std::string_view map, std::string& error) {
    if (!goodKey(copy.key)) return error = "bad recovery key", false;
    std::error_code ec;
    fs::create_directories(folder, ec);
    if (!writeFile(folder / (copy.key + ".pud"), map, error)) return false;
    const std::string text = "{\"path\": " + quote(copy.path) + ", \"name\": " + quote(copy.name) + ", \"time\": " + std::to_string(copy.time) + "}\n";
    return writeFile(folder / (copy.key + ".json"), text, error);
}

std::vector<RecoveryCopy> recoveryCopies(const fs::path& folder) {
    std::vector<RecoveryCopy> out;
    std::error_code ec;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        if (it->path().extension() != ".json") continue;
        RecoveryCopy c;
        c.key = it->path().stem().string();
        std::error_code none;
        if (!goodKey(c.key) || fs::file_size(folder / (c.key + ".pud"), none) == 0 || none) continue;
        const std::string text = readAll(it->path());
        JsonParser p{text};
        const Json j = p.value();
        if (!p.ok || j.type != Json::Type::Object) continue;
        c.path = j.str("path"), c.name = j.str("name");
        if (const Json* t = j.get("time"); t && t->type == Json::Type::Number) c.time = int64_t(t->n);
        out.push_back(std::move(c));
    }
    std::sort(out.begin(), out.end(), [](const RecoveryCopy& a, const RecoveryCopy& b) { return a.time != b.time ? a.time < b.time : a.key < b.key; });
    return out;
}

std::string readRecovery(const fs::path& folder, const std::string& key) { return goodKey(key) ? readAll(folder / (key + ".pud")) : std::string(); }

void removeRecovery(const fs::path& folder, const std::string& key) {
    if (!goodKey(key)) return;
    std::error_code ec;
    fs::remove(folder / (key + ".json"), ec);
    fs::remove(folder / (key + ".pud"), ec);
}

}  // namespace pfe

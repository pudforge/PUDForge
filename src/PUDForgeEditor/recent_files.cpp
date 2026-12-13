#include "recent_files.h"

#include <algorithm>
#include <cctype>

namespace pfe {

namespace {
char fold(char c) {
    if (c == '\\') return '/';
#ifdef _WIN32
    return char(std::tolower(static_cast<unsigned char>(c)));  // (Windows: the case of a file name does not matter)
#else
    return c;
#endif
}
}  // namespace

bool samePath(const std::string& a, const std::string& b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return fold(x) == fold(y); });
}

std::vector<std::string> recentRemoved(std::vector<std::string> list, const std::string& path) {
    list.erase(std::remove_if(list.begin(), list.end(), [&](const std::string& p) { return samePath(p, path); }), list.end());
    return list;
}

std::vector<std::string> recentAdded(std::vector<std::string> list, const std::string& path, size_t max) {
    list = recentRemoved(std::move(list), path);
    list.insert(list.begin(), path);
    if (list.size() > max) list.resize(max);
    return list;
}

std::string fileNameOf(const std::string& path) {
    const size_t s = path.find_last_of("\\/");
    return s == std::string::npos ? path : path.substr(s + 1);
}

std::string folderOf(const std::string& path) {
    const size_t s = path.find_last_of("\\/");
    if (s == std::string::npos) return {};
    return s == 0 ? path.substr(0, 1) : path.substr(0, s);  // ("/map.pud" is in "/")
}

std::string recentMenuLabel(size_t index, const std::string& path) { return std::to_string(index + 1) + "  " + fileNameOf(path); }

std::string recentGoneMessage(const std::string& path) { return path + " is gone; removed from the list"; }

std::vector<RecentRow> recentRows(const std::vector<std::string>& list, const std::function<bool(const std::string&, std::time_t&)>& stat) {
    std::vector<RecentRow> rows;
    for (const std::string& p : list) {
        RecentRow r;
        r.path = p;
        r.name = fileNameOf(p);
        r.folder = folderOf(p);
        std::time_t t = 0;
        r.found = stat && stat(p, t);
        r.saved = r.found ? t : 0;
        rows.push_back(std::move(r));
    }
    std::stable_sort(rows.begin(), rows.end(), [](const RecentRow& a, const RecentRow& b) {
        if (a.found != b.found) return a.found;
        return a.found && a.saved > b.saved;
    });
    return rows;
}

std::string recentDate(std::time_t t) {
    if (!t) return {};
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char b[32];
    std::strftime(b, sizeof b, "%Y-%m-%d %H:%M", &tm);
    return b;
}

std::vector<int> recentPicked(std::vector<int> list, int item, size_t max) {
    list.erase(std::remove(list.begin(), list.end(), item), list.end());
    list.insert(list.begin(), item);
    if (list.size() > max) list.resize(max);
    return list;
}

}  // namespace pfe

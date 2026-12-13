#include "crash_report.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <fstream>

namespace fs = std::filesystem;

namespace pfe {

std::string withoutUserFolder(const std::string& text, const std::string& home) {
    auto fold = [](char ch) { return ch == '\\' ? '/' : char(std::tolower(static_cast<unsigned char>(ch))); };
    std::string h = home;
    while (h.size() > 1 && (h.back() == '/' || h.back() == '\\')) h.pop_back();
    if (h.size() < 3) return text;
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size();) {
        bool at = i + h.size() <= text.size();
        for (size_t k = 0; at && k < h.size(); ++k) at = fold(text[i + k]) == fold(h[k]);
        if (at) {
            out += '~';
            i += h.size();
        } else {
            out += text[i++];
        }
    }
    // The account's name elsewhere (a path that names it another way): "<user>", where it is a word of its own.
    const size_t cut = h.find_last_of("/\\");
    const std::string user = cut == std::string::npos ? std::string() : h.substr(cut + 1);
    if (user.size() < 3) return out;
    auto word = [](char ch) { return std::isalnum(static_cast<unsigned char>(ch)) || (static_cast<unsigned char>(ch) & 0x80); };
    std::string done;
    for (size_t i = 0; i < out.size();) {
        bool at = i + user.size() <= out.size() && (i == 0 || !word(out[i - 1])) && (i + user.size() == out.size() || !word(out[i + user.size()]));
        for (size_t k = 0; at && k < user.size(); ++k) at = fold(out[i + k]) == fold(user[k]);
        if (at) {
            done += "<user>";
            i += user.size();
        } else {
            done += out[i++];
        }
    }
    return done;
}

std::string crashReportText(const CrashFacts& f, const std::string& home) {
    std::string r = "PUDForge " + f.version + "\n";
    r += "System: " + f.system + "\n";
    r += (f.exception.empty() ? std::string("Exception (unknown)") : f.exception) + "\n";
    r += "Map: " + (f.map.empty() ? std::string("none open") : f.map) + "\n";
    r += "\nStack:\n";
    if (f.stack.empty()) r += "  (none)\n";
    for (const std::string& s : f.stack) r += "  " + s + "\n";
    r += "\nLog (last lines):\n";
    for (const std::string& l : f.log) r += l + "\n";
    return withoutUserFolder(r, home);
}

std::string crashTitle(const std::string& report) {
    const size_t a = report.find("Exception ");
    std::string e = a == std::string::npos ? "a crash" : report.substr(a, report.find('\n', a) - a);
    for (const char* tail : {", reading", ", writing", ", running"})
        if (const size_t r = e.find(tail); r != std::string::npos) e.resize(r);
    return "Crash: " + e;
}

CrashIssue crashIssue(const std::string& report, const std::string& note) {
    CrashIssue out;
    out.summary = crashTitle(report);
    std::string quoted;
    for (size_t at = 0; at < note.size();) {
        size_t end = note.find('\n', at);
        if (end == std::string::npos) end = note.size();
        std::string line = note.substr(at, end - at);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        quoted += "> " + line + "\n";
        at = end + 1;
    }
    if (!quoted.empty()) out.log = "What the user did before the crash:\n\n" + quoted + "\n";
    out.log += report;
    return out;
}

std::vector<fs::path> unsentCrashReports(const fs::path& folder) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(folder, ec)) {
        std::error_code ec2;
        if (!fs::exists(e.path() / "report.txt", ec2) || fs::exists(e.path() / "sent", ec2)) continue;
        out.push_back(e.path());
    }
    // (the names are the times: the newest sorts last)
    std::sort(out.begin(), out.end(), [](const fs::path& a, const fs::path& b) { return a.filename() > b.filename(); });
    return out;
}

void markCrashReport(const fs::path& dir, const std::string& reason) { std::ofstream(dir / "sent", std::ios::binary) << reason; }

void deleteOldCrashReports(const fs::path& folder, int days) {
    std::error_code ec;
    const auto now = fs::file_time_type::clock::now();
    std::vector<fs::path> old;
    for (const auto& e : fs::directory_iterator(folder, ec)) {
        std::error_code ec2;
        if (!e.is_directory(ec2) || !fs::exists(e.path() / "report.txt", ec2)) continue;  // (only report folders)
        const auto t = fs::last_write_time(e.path() / "report.txt", ec2);
        if (!ec2 && now - t > std::chrono::hours(24) * days) old.push_back(e.path());
    }
    for (const fs::path& p : old) fs::remove_all(p, ec);
}

std::string crashFolderName(int year, int month, int day, int hour, int minute, int second) {
    char b[32];
    std::snprintf(b, sizeof b, "%04d%02d%02d-%02d%02d%02d", year, month, day, hour, minute, second);
    return b;
}

}  // namespace pfe

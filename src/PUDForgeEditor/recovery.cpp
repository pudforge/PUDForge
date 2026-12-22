#include "recovery.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>

#include "file_write.h"
#include "json.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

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

// A file held open so that nobody else can hold it.
struct RecoverySession::Lock {
#ifdef _WIN32
    HANDLE h = INVALID_HANDLE_VALUE;
    explicit Lock(const fs::path& file, bool make) {
        h = CreateFileW(file.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, make ? OPEN_ALWAYS : OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        taken = h == INVALID_HANDLE_VALUE && GetLastError() == ERROR_SHARING_VIOLATION;
    }
    ~Lock() {
        if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    }
#else
    int fd = -1;
    explicit Lock(const fs::path& file, bool make) {
        fd = open(file.c_str(), O_RDWR | O_CLOEXEC | (make ? O_CREAT : 0), 0600);
        taken = fd >= 0 && flock(fd, LOCK_EX | LOCK_NB) != 0;
    }
    ~Lock() {
        if (fd >= 0) close(fd);
    }
#endif
    bool taken = false;  // another holds it
    static bool held(const fs::path& file) { return Lock(file, false).taken; }
};

RecoverySession::RecoverySession(const fs::path& folder, int64_t now) {
    std::error_code ec;
    fs::create_directories(folder, ec);
    // (two programs started in one second: the next name that nobody holds)
    for (int n = 1; n < 100; ++n) {
        name_ = std::to_string(now) + "-" + std::to_string(n);
        file_ = folder / (name_ + ".lock");
        lock_ = std::make_unique<Lock>(file_, true);
        if (!lock_->taken) return;
    }
}

RecoverySession::~RecoverySession() {
    lock_.reset();
    std::error_code ec;
    fs::remove(file_, ec);
}

std::string RecoverySession::newKey() { return name_ + "-" + std::to_string(++count_); }

bool recoveryInUse(const fs::path& folder, const std::string& key) {
    const size_t dash = key.rfind('-');
    return goodKey(key) && dash != std::string::npos && RecoverySession::Lock::held(folder / (key.substr(0, dash) + ".lock"));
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
    // The lock file a crash left goes with its copies (one that is held stays: its program removes it).
    if (const size_t dash = key.rfind('-'); dash != std::string::npos && !recoveryInUse(folder, key)) fs::remove(folder / (key.substr(0, dash) + ".lock"), ec);
}

}  // namespace pfe

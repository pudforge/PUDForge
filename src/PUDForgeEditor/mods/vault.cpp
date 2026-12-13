#include "mods/vault.h"

#include <cstdlib>
#include <fstream>

#include "mods/mod_package.h"
#include "mods/path_safety.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace pfe::mods {
namespace {

// `source` to `target` through a new file beside the target and a rename: the target is never half-written.
bool copyThrough(const fs::path& source, const fs::path& target, const char* suffix, std::string& error) {
    std::error_code ec;
    fs::create_directories(target.parent_path(), ec);
    fs::path temp = target;
    temp += suffix;
    if (!fs::copy_file(source, temp, fs::copy_options::overwrite_existing, ec)) {
        error = "Could not copy " + pathUtf8(source) + " to " + pathUtf8(temp) + ": " + ec.message();
        fs::remove(temp, ec);
        return false;
    }
    fs::rename(temp, target, ec);
    if (ec) {
        error = "Could not put " + pathUtf8(target) + " in place: " + ec.message();
        std::error_code ignored;
        fs::remove(temp, ignored);
        return false;
    }
    return true;
}

// false only when opening `file` for writing is refused for lack of rights (a file in use is not that).
bool writable(const fs::path& file) {
#ifdef _WIN32
    HANDLE h = CreateFileW(file.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) return CloseHandle(h), true;
    return GetLastError() != ERROR_ACCESS_DENIED;
#else
    std::fstream probe(file, std::ios::in | std::ios::out | std::ios::binary);
    return bool(probe);
#endif
}

}  // namespace

std::filesystem::path Vault::originalPath(std::string_view relativePath, std::string& error) const {
    std::filesystem::path full;
    if (!resolveUnder(originalsRoot(), relativePath, full, error)) return {};
    return full;
}

std::optional<std::filesystem::path> Vault::originalFile(std::string_view relativePath) const {
    std::string error;
    const std::filesystem::path p = originalPath(relativePath, error);
    std::error_code ec;
    if (p.empty() || !std::filesystem::is_regular_file(p, ec)) return std::nullopt;
    return p;
}

std::filesystem::path Vault::packagePath(std::string_view modId) const {
    if (!isValidModId(modId)) return {};
    return packagesRoot() / u8path(std::string(modId) + ".w2mod");
}

std::filesystem::path Vault::stockFile(const std::filesystem::path& gameData, std::string_view relativePath) const {
    if (auto kept = originalFile(relativePath)) return *kept;
    std::filesystem::path full;
    std::string error;
    return resolveUnder(gameData, relativePath, full, error) ? full : std::filesystem::path{};
}

bool Vault::ensureFolders(std::string& error) const {
    std::error_code ec;
    for (const fs::path& p : {originalsRoot(), packagesRoot()}) {
        fs::create_directories(p, ec);
        if (!fs::is_directory(p, ec)) return error = "Could not make " + pathUtf8(p) + ".", false;
    }
    return true;
}

bool Vault::storeOriginal(std::string_view relativePath, const fs::path& gameFile, std::string& error) const {
    const fs::path target = originalPath(relativePath, error);
    if (target.empty()) return error = "Unsafe vault path '" + std::string(relativePath) + "': " + error, false;
    std::error_code ec;
    if (fs::is_regular_file(target, ec)) return true;
    return copyThrough(gameFile, target, ".tmp", error);
}

bool Vault::restoreOriginal(std::string_view relativePath, const fs::path& gameFile, std::string& error) const {
    const auto kept = originalFile(relativePath);
    if (!kept) return error = "No backup of '" + std::string(relativePath) + "' in the vault, so it cannot be restored.", false;
    return copyThrough(*kept, gameFile, ".w2mod-restore", error);
}

std::optional<std::string> Vault::originalSha(std::string_view relativePath) const {
    const auto kept = originalFile(relativePath);
    std::string hex;
    if (!kept || !sha256File(*kept, hex)) return std::nullopt;
    return hex;
}

bool Vault::forgetOriginal(std::string_view relativePath, std::string& error) const {
    const auto kept = originalFile(relativePath);
    if (!kept) return true;
    std::error_code ec;
    if (!fs::remove(*kept, ec) || ec) return error = "Could not delete " + pathUtf8(*kept) + ": " + ec.message(), false;
    // (the kept path is absolute and normal: resolveUnder made it so)
    const size_t top = fs::absolute(originalsRoot(), ec).lexically_normal().native().size();
    for (fs::path dir = kept->parent_path(); dir.native().size() > top + 1; dir = dir.parent_path()) {
        if (!fs::is_empty(dir, ec) || ec) break;
        fs::remove(dir, ec);
    }
    return true;
}

bool Vault::importPackage(std::string_view modId, const fs::path& source, std::string& error) const {
    const fs::path target = packagePath(modId);
    if (target.empty()) return error = "Invalid mod id '" + std::string(modId) + "'.", false;
    std::error_code ec;
    if (fs::exists(target, ec) && fs::equivalent(source, target, ec)) return true;
    return copyThrough(source, target, ".tmp", error);
}

bool Vault::removePackage(std::string_view modId) const {
    const fs::path p = packagePath(modId);
    std::error_code ec;
    return !p.empty() && fs::remove(p, ec);
}

bool Vault::hasExecutable() const {
    std::error_code ec;
    return fs::is_regular_file(executablePath(), ec);
}

bool Vault::storeExecutable(const fs::path& source, std::string& error) const {
    std::error_code ec;
    if (hasExecutable() || !fs::is_regular_file(source, ec)) return true;
    return copyThrough(source, executablePath(), ".tmp", error);
}

bool Vault::canWrite(std::string& error) const {
    std::vector<fs::path> probes;
    std::error_code ec;
    if (fs::is_regular_file(statePath(), ec)) probes.push_back(statePath());
    for (fs::recursive_directory_iterator it(originalsRoot(), ec), end; !ec && it != end; it.increment(ec))
        if (it->is_regular_file(ec)) {
            probes.push_back(it->path());
            break;
        }
    for (const fs::path& p : probes)
        if (!writable(p)) {
            error = "'" + pathUtf8(p) + "' cannot be written. The vault was made by a run with administrator rights, so this program can no "
                    "longer change it.";
            return false;
        }
    return true;
}

unsigned long long Vault::originalsSize() const {
    unsigned long long total = 0;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(originalsRoot(), ec), end; !ec && it != end; it.increment(ec))
        if (it->is_regular_file(ec)) total += it->file_size(ec);
    return total;
}

std::filesystem::path chooseVaultRoot(const std::filesystem::path& sharedFolder, const std::function<bool(const std::filesystem::path&)>& exists) {
    const std::filesystem::path current = sharedFolder / Vault::kFolderName;
    const std::filesystem::path former = sharedFolder / Vault::kFormerFolderName;
    return !exists(current) && exists(former) ? former : current;
}

std::filesystem::path defaultVaultRoot() {
#ifdef _WIN32
    // (the environment rather than the shell API: the editor library links no Windows library)
    const char* shared = std::getenv("ProgramData");
    const std::filesystem::path base = shared && *shared ? std::filesystem::path(shared) : std::filesystem::path("C:\\ProgramData");
    return chooseVaultRoot(base, [](const std::filesystem::path& p) {
        std::error_code ec;
        return std::filesystem::is_directory(p, ec);
    });
#else
    return {};
#endif
}

}  // namespace pfe::mods

#include "mods/vault_lock.h"

#include <chrono>
#include <filesystem>
#include <thread>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace pfe::mods {

#ifdef _WIN32

VaultLock::VaultLock(int timeoutMs, const char* name) {
    const std::wstring wide(name, name + std::char_traits<char>::length(name));  // (ASCII)
    HANDLE m = CreateMutexW(nullptr, FALSE, wide.c_str());
    if (!m) {
        held_ = true;
        return;
    }
    const DWORD got = WaitForSingleObject(m, DWORD(timeoutMs < 0 ? 0 : timeoutMs));
    held_ = got == WAIT_OBJECT_0 || got == WAIT_ABANDONED;
    handle_ = m;
}

VaultLock::~VaultLock() {
    if (!handle_) return;
    if (held_) ReleaseMutex(static_cast<HANDLE>(handle_));
    CloseHandle(static_cast<HANDLE>(handle_));
}

#else

VaultLock::VaultLock(int timeoutMs, const char* name) {
    std::string file(name);
    for (char& c : file)
        if (c == '\\' || c == '/' || c == ':') c = '-';
    std::error_code ec;
    const std::filesystem::path path = std::filesystem::temp_directory_path(ec) / (file + ".lock");
    fd_ = ::open(path.c_str(), O_CREAT | O_RDWR, 0666);
    if (fd_ < 0) {
        held_ = true;
        return;
    }
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    for (;;) {
        if (::flock(fd_, LOCK_EX | LOCK_NB) == 0) {
            held_ = true;
            return;
        }
        if (std::chrono::steady_clock::now() >= until) return;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
}

VaultLock::~VaultLock() {
    if (fd_ < 0) return;
    if (held_) ::flock(fd_, LOCK_UN);
    ::close(fd_);
}

#endif

}  // namespace pfe::mods

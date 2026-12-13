// The single-instance channel (single_instance.h), ported from StarDraft's apps/common/instance_win32.cpp and the socket
// half of apps/common/desktop_xdg.cpp. The text is pfe::instanceText (window-free, tested).

#include "single_instance.h"

#include <SDL3/SDL.h>

#include <filesystem>
#include <memory>
#include <thread>

#include "app.h"
#include "instance_text.h"
#include "sdl_host.h"
#include "text.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#elif !defined(__APPLE__)
#include <fcntl.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#endif

namespace fs = std::filesystem;

namespace pfapp {

namespace {

std::function<void(std::vector<std::string>)> gGot;

// A text came on the listener's thread: its files go to the main thread.
void received(std::string text) {
    auto* files = new std::vector<std::string>;
    if (!pfe::readInstanceText(text, *files)) {
        delete files;
        return;
    }
    SDL_RunOnMainThread(
        [](void* p) {
            std::unique_ptr<std::vector<std::string>> f(static_cast<std::vector<std::string>*>(p));
            if (gGot) gGot(*f);
        },
        files, false);
}

std::string textFor(const std::vector<std::string>& files) {
    std::vector<std::string> abs;
    for (const std::string& f : files) {
        std::error_code ec;
        const fs::path p = fs::absolute(pathOf(f), ec);
        abs.push_back(ec ? f : utf8Of(p));
    }
    return pfe::instanceText(abs);
}

#ifdef _WIN32

std::wstring pipeName() {
    DWORD session = 0;
    ProcessIdToSessionId(GetCurrentProcessId(), &session);
    return L"\\\\.\\pipe\\PUDForge-" + std::to_wstring(session);
}

bool sendTo(const std::wstring& name, const std::string& text) {
    HANDLE pipe = INVALID_HANDLE_VALUE;
    for (int tries = 0; tries < 5 && pipe == INVALID_HANDLE_VALUE; ++tries) {
        pipe = CreateFileW(name.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (pipe == INVALID_HANDLE_VALUE && (GetLastError() != ERROR_PIPE_BUSY || !WaitNamedPipeW(name.c_str(), 2000))) break;
    }
    if (pipe == INVALID_HANDLE_VALUE) return false;
    AllowSetForegroundWindow(ASFW_ANY);  // (the open program's window may come to the front)
    DWORD wrote = 0;
    const bool ok = WriteFile(pipe, text.data(), DWORD(text.size()), &wrote, nullptr) && wrote == text.size();
    FlushFileBuffers(pipe);
    CloseHandle(pipe);
    return ok;
}

HANDLE makePipe(const std::wstring& name, bool first) {
    return CreateNamedPipeW(name.c_str(), PIPE_ACCESS_INBOUND | (first ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0),
                            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, PIPE_UNLIMITED_INSTANCES, 0, 64 * 1024, 0,
                            nullptr);
}

void listen(const std::wstring& name, HANDLE first) {
    std::thread([name, first] {
        HANDLE pipe = first;
        for (;;) {
            const bool connected = ConnectNamedPipe(pipe, nullptr) || GetLastError() == ERROR_PIPE_CONNECTED;
            HANDLE next = makePipe(name, false);  // (before this one closes: a program that sends now finds one)
            std::string text;
            if (connected) {
                char buf[4096];
                DWORD n = 0;
                while (ReadFile(pipe, buf, sizeof buf, &n, nullptr) && n && text.size() < (1u << 20)) text.append(buf, n);
            }
            DisconnectNamedPipe(pipe);
            CloseHandle(pipe);
            if (!text.empty()) received(std::move(text));
            if (next == INVALID_HANDLE_VALUE) return;
            pipe = next;
        }
    }).detach();
}

InstanceStart channel(const std::string& text, bool send) {
    const std::wstring name = pipeName();
    HANDLE turn = CreateMutexW(nullptr, FALSE, L"Local\\PUDForge-start");
    if (turn) WaitForSingleObject(turn, 10000);  // (WAIT_ABANDONED: a program that ended while it had the turn)
    InstanceStart r = InstanceStart::Neither;
    if (send && sendTo(name, text)) {
        r = InstanceStart::Sent;
    } else if (HANDLE first = makePipe(name, true); first != INVALID_HANDLE_VALUE) {
        listen(name, first);
        r = InstanceStart::Listening;
    }
    if (turn) ReleaseMutex(turn), CloseHandle(turn);
    return r;
}

#elif !defined(__APPLE__)

fs::path socketPath() {
    const char* run = std::getenv("XDG_RUNTIME_DIR");
    if (run && *run) return fs::path(run) / "pudforge.sock";
    return fs::temp_directory_path() / ("pudforge-" + std::to_string(getuid()) + ".sock");
}

bool socketAddress(const fs::path& socket, sockaddr_un& a) {
    a = {};
    a.sun_family = AF_UNIX;
    const std::string s = socket.string();
    if (s.empty() || s.size() >= sizeof a.sun_path) return false;
    std::memcpy(a.sun_path, s.c_str(), s.size() + 1);
    return true;
}

int connectTo(const fs::path& socket) {
    sockaddr_un a;
    if (!socketAddress(socket, a)) return -1;
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    if (connect(fd, reinterpret_cast<const sockaddr*>(&a), sizeof a) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

bool sendTo(const fs::path& socket, const std::string& text) {
    const int fd = connectTo(socket);
    if (fd < 0) return false;
    size_t sent = 0;
    while (sent < text.size()) {
        const ssize_t n = ::send(fd, text.data() + sent, text.size() - sent, MSG_NOSIGNAL);
        if (n <= 0) break;
        sent += size_t(n);
    }
    shutdown(fd, SHUT_WR);
    char done;
    while (recv(fd, &done, 1, 0) > 0) {}  // (until the open program has read it all and closes the connection)
    close(fd);
    return sent == text.size();
}

bool listenOn(const fs::path& socket) {
    sockaddr_un a;
    if (!socketAddress(socket, a)) return false;
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    if (bind(fd, reinterpret_cast<const sockaddr*>(&a), sizeof a) != 0) {
        // The file is there: another program listens, or a program that ended left it.
        if (errno != EADDRINUSE) return close(fd), false;
        if (const int other = connectTo(socket); other >= 0) return close(other), close(fd), false;
        unlink(a.sun_path);
        if (bind(fd, reinterpret_cast<const sockaddr*>(&a), sizeof a) != 0) return close(fd), false;
    }
    if (listen(fd, 8) != 0) return close(fd), false;
    std::thread([fd] {
        for (;;) {
            const int c = accept(fd, nullptr, nullptr);
            if (c < 0) {
                if (errno == EINTR || errno == ECONNABORTED) continue;
                return;
            }
            std::string text;
            char buf[4096];
            for (ssize_t n; (n = recv(c, buf, sizeof buf, 0)) > 0 && text.size() < (1u << 20);) text.append(buf, size_t(n));
            close(c);
            if (!text.empty()) received(std::move(text));
        }
    }).detach();
    return true;
}

InstanceStart channel(const std::string& text, bool send) {
    const fs::path socket = socketPath();
    fs::path lockFile = socket;
    lockFile += ".lock";
    const int lock = open(lockFile.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (lock >= 0)
        while (flock(lock, LOCK_EX) != 0 && errno == EINTR) {}
    InstanceStart r = InstanceStart::Neither;
    if (send && sendTo(socket, text)) r = InstanceStart::Sent;
    else if (listenOn(socket)) r = InstanceStart::Listening;
    if (lock >= 0) flock(lock, LOCK_UN), close(lock);
    return r;
}

#else

InstanceStart channel(const std::string&, bool) { return InstanceStart::Neither; }

#endif

}  // namespace

InstanceStart sendOrListen(const std::vector<std::string>& files, std::function<void(std::vector<std::string>)> got) {
    gGot = std::move(got);
    // (no files: this program opens a window of its own, as StarDraft's; it listens when it is the first)
    return channel(textFor(files), !files.empty());
}

void raiseMainWindow() {
    if (!app().host) return;
    if (SDL_Window* w = app().host->mainWindow()) {
        if (SDL_GetWindowFlags(w) & SDL_WINDOW_MINIMIZED) SDL_RestoreWindow(w);
        SDL_RaiseWindow(w);
    }
}

}  // namespace pfapp

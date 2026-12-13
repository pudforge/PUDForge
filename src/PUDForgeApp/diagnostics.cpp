#include "diagnostics.h"

#include <SDL3/SDL_timer.h>

#include <cstdio>

#include "app.h"
#include "main_window.h"
#include "sdl_host.h"
#include "text.h"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#elif defined(__APPLE__)
#include <mach/mach.h>
#else
#include <unistd.h>
#endif

namespace pfapp {
namespace {

bool gTicking = false;
long long gFrames = 0;
uint64_t gAt = 0;
double gFps = 0;

// The memory the program has in use (its working set / resident size), in bytes; 0: not known.
unsigned long long memoryInUse() {
#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS pmc{};
    pmc.cb = sizeof pmc;
    return K32GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof pmc) ? pmc.WorkingSetSize : 0;
#elif defined(__APPLE__)
    mach_task_basic_info info{};
    mach_msg_type_number_t n = MACH_TASK_BASIC_INFO_COUNT;
    return task_info(mach_task_self(), MACH_TASK_BASIC_INFO, reinterpret_cast<task_info_t>(&info), &n) == KERN_SUCCESS ? info.resident_size : 0;
#else
    unsigned long long pages = 0, resident = 0;
    if (FILE* f = std::fopen("/proc/self/statm", "r")) {
        if (std::fscanf(f, "%llu %llu", &pages, &resident) != 2) resident = 0;
        std::fclose(f);
    }
    return resident * static_cast<unsigned long long>(sysconf(_SC_PAGESIZE));
#endif
}

bool on() { return app().number("View/Diagnostics", 0) != 0; }

void tick() {
    if (!app().host || !on()) {
        gTicking = false;
        return;
    }
    const uint64_t now = SDL_GetTicks();
    const long long frames = app().host->presentedFrames();
    if (gAt && now > gAt) gFps = double(frames - gFrames) * 1000.0 / double(now - gAt);
    gFrames = frames, gAt = now;
    if (app().main) app().main->statusChanged();
    app().host->timer(1000, tick);
}

}  // namespace

std::wstring diagnosticsCell() {
    if (!appIfAny() || !on()) return {};
    if (!gTicking && app().host && !app().settingsOff) {
        gTicking = true;
        gAt = 0;
        app().host->timer(1000, tick);
    }
    const double mb = double(memoryInUse()) / (1024.0 * 1024.0);
    return gAt ? format(L"%.0f fps  %.0f MB", gFps, mb) : format(L"%.0f MB", mb);
}

}  // namespace pfapp

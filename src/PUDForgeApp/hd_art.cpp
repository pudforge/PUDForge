#include "hd_art.h"

#include <SDL3/SDL_timer.h>

#include <memory>
#include <mutex>
#include <thread>

#include "app.h"
#include "app_commands.h"
#include "main_window.h"
#include "sdl_host.h"
#include "text.h"

namespace pfapp {
namespace {

constexpr const char* kSetting = "View/RemasteredArt";  // the tile size asked for; 0: the game's own artwork

// One import. The worker holds it too, so a job given up on (the artwork turned off while it ran, the program
// quitting) is still there for the worker to finish into; whichever side comes second frees what it made.
struct Job {
    HdProgress progress;
    std::mutex lock;
    bool finished = false;
    pf_hd_cache* result = nullptr;
    uint64_t startedMs = 0;
};

bool gWanted = false;
std::shared_ptr<Job> gJob;
int gTimer = 0;

void artworkChanged() {
    if (!app().main) return;
    app().main->mapView().redrawAll();
    app().main->menusChanged();
}

void stopTimer() {
    if (gTimer && app().host) app().host->cancelTimer(gTimer);
    gTimer = 0;
}

void giveUp() {
    stopTimer();
    if (!gJob) return;
    std::lock_guard<std::mutex> hold(gJob->lock);
    gJob->progress.cancel = true;
    if (gJob->finished && gJob->result) pf_hd_cache_free(gJob->result), gJob->result = nullptr;
    gJob.reset();
}

void finish() {
    stopTimer();
    std::shared_ptr<Job> job = std::move(gJob);
    pf_hd_cache* cache = nullptr;
    {
        std::lock_guard<std::mutex> hold(job->lock);
        cache = job->result;
        job->result = nullptr;
    }
    if (!cache) return app().status(L"Could not read the Warcraft II Remastered artwork.", 2);
    app().data.adoptHd(cache);
    artworkChanged();
    if (job->progress.fromCache) app().status(L"Remastered artwork on: it shows when you zoom in past 100%.");
    else
        app().status(format(L"Remastered artwork imported in %.1f s: it shows when you zoom in past 100%%.",
                            double(SDL_GetTicks() - job->startedMs) / 1000.0));
}

void poll() {
    gTimer = 0;
    if (!gJob) return;
    bool done = false;
    {
        std::lock_guard<std::mutex> hold(gJob->lock);
        done = gJob->finished;
    }
    if (done) return finish();
    const int total = gJob->progress.total, step = gJob->progress.done;
    app().status(total > 0 ? format(L"Importing the Remastered artwork: %d of %d sheets...", step, total)
                           : std::wstring(L"Importing the Remastered artwork..."));
    if (app().host) gTimer = app().host->timer(250, poll);
}

// Match the artwork to the setting.
void ensure() {
    GameData& data = app().data;
    if (!gWanted) {
        giveUp();
        if (!data.hdReady()) return;
        data.adoptHd(nullptr);
        artworkChanged();
        app().status(L"Remastered artwork off.");
        return;
    }
    if (data.hdReady() || gJob) return;
    HdRequest request;
    if (!data.prepareHd(kHdTilePx, request))
        return app().status(L"There is no Warcraft II Remastered artwork on this computer.", 1);
    if (const std::string dir = dataDir(); !dir.empty()) request.cachePath = dir + "hd-" + std::to_string(kHdTilePx) + ".cache";
    auto job = std::make_shared<Job>();
    job->startedMs = SDL_GetTicks();
    gJob = job;
    auto work = [job, request] {
        pf_hd_cache* built = buildHdArt(request, &job->progress);
        std::lock_guard<std::mutex> hold(job->lock);
        if (job->progress.cancel && built) pf_hd_cache_free(built), built = nullptr;
        job->result = built;
        job->finished = true;
    };
    // A snapshot has no event loop to hear back on, so it waits: it is one picture, taken after the commands.
    if (app().settingsOff || !app().host) {
        work();
        return finish();
    }
    app().status(L"Importing the Remastered artwork...");
    std::thread(work).detach();
    gTimer = app().host->timer(250, poll);
}

void addHdArtCommands() {
    defineCommand("view.remastered", "&Remastered Artwork", "View", {"Ctrl+Shift+H"}, [] { setHdArt(!hdArtWanted()); },
                  [] { return true; }, [] { return hdArtWanted(); });
}
MoreCommands reg(addHdArtCommands);

}  // namespace

bool hdArtWanted() { return gWanted; }

bool hdArtAvailable() { return !app().data.hdFolder().empty(); }

void setHdArt(bool on) {
    if (on && !hdArtAvailable()) return app().status(L"There is no Warcraft II Remastered artwork on this computer.", 1);
    gWanted = on;
    app().setNumber(kSetting, on ? kHdTilePx : 0);
    ensure();
    if (app().main) app().main->menusChanged();
}

void restoreHdArt() {
    if (app().settingsOff) return;
    gWanted = app().number(kSetting, 0) > 0;
    if (gWanted) ensure();
}

}  // namespace pfapp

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
#include "ui_text.h"
#include "unit_icons.h"
#include "work_pill.h"

namespace pfapp {
namespace {

constexpr const char* kSetting = "View/RemasteredArt";  // the tile size in use; 0: the game's own artwork
constexpr const char* kSizeSetting = "View/RemasteredTilePx";  // the size asked for, kept while the artwork is off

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
int gTilePx = 0;  // the size asked for; 0: not read from the settings yet
std::shared_ptr<Job> gJob;
int gTimer = 0;
int gPill = 0;  // the import's progress pill (work_pill.h)

void endPill() {
    if (gPill) endWork(gPill);
    gPill = 0;
}

void artworkChanged() {
    forgetUnitIcons();
    if (!app().main) return;
    app().main->mapView().redrawAll();
    app().main->editorChanged();  // the palettes: their pictures follow the artwork
    app().main->menusChanged();
}

void stopTimer() {
    if (gTimer && app().host) app().host->cancelTimer(gTimer);
    gTimer = 0;
}

void giveUp() {
    stopTimer();
    endPill();
    if (!gJob) return;
    std::lock_guard<std::mutex> hold(gJob->lock);
    gJob->progress.cancel = true;
    if (gJob->finished && gJob->result) pf_hd_cache_free(gJob->result), gJob->result = nullptr;
    gJob.reset();
}

void finish() {
    stopTimer();
    endPill();
    std::shared_ptr<Job> job = std::move(gJob);
    pf_hd_cache* cache = nullptr;
    {
        std::lock_guard<std::mutex> hold(job->lock);
        cache = job->result;
        job->result = nullptr;
    }
    if (!cache) return app().status(pfe::tr(L"Could not read the Warcraft II Remastered artwork"), 2);
    app().data.adoptHd(cache);
    artworkChanged();
    const double mb = double(pf_hd_cache_bytes(cache)) / (1024.0 * 1024.0);
    if (job->progress.fromCache) app().status(format(pfe::tr(L"Turned the Remastered artwork on (%.0f MB): the map shows it when you zoom in past 100%%"), mb));
    else
        app().status(format(pfe::tr(L"Imported the Remastered artwork in %.1f s (%.0f MB): the map shows it when you zoom in past 100%%"),
                            double(SDL_GetTicks() - job->startedMs) / 1000.0, mb));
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
    const std::wstring text = total > 0 ? format(pfe::tr(L"Importing the Remastered artwork: %d of %d sheets"), step, total)
                                        : std::wstring(pfe::tr(L"Importing the Remastered artwork"));
    workProgress(gPill, step, total, text);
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
        app().status(pfe::tr(L"Turned the Remastered artwork off"));
        return;
    }
    const int px = hdTilePx();
    // The one in use stays drawn while another size imports: a map gone back to the game's art for twenty seconds
    // looks like a fault.
    if ((data.hdReady() && data.hdTilePx() == px) || gJob) return;
    HdRequest request;
    if (!data.prepareHd(px, request))
        return app().status(pfe::tr(L"There is no Warcraft II Remastered artwork on this computer"), 1);
    if (const std::string dir = dataDir(); !dir.empty()) request.cachePath = dir + "hd-" + std::to_string(px) + ".cache";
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
    // The pill's Stop turns the artwork off: the import ends, and nothing it made is kept (UX-44).
    gPill = beginWork(pfe::tr(L"Importing the Remastered artwork"), [] { app().later([] { setHdArt(false); }); });
    std::thread(work).detach();
    gTimer = app().host->timer(250, poll);
}

void addHdArtCommands() {
    defineCommand("view.remastered", "&Remastered Artwork", "View", {"Ctrl+Shift+H"}, [] { setHdArt(!hdArtWanted()); },
                  [] { return true; }, [] { return hdArtWanted(); });
    // The sizes, for the command search and for a snapshot (Options > Artwork is where they are chosen).
    for (int px : {kHdTilePx, kHdTilePxLarge})
        defineCommand("view.remastered" + std::to_string(px), "Remastered Artwork at " + std::to_string(px) + " px a Tile", "",
                      {}, [px] { setHdTilePx(px); }, [] { return true; }, [px] { return hdTilePx() == px; });
}
MoreCommands reg(addHdArtCommands);

}  // namespace

bool hdArtWanted() { return gWanted; }

int hdTilePx() {
    // A setting from before there was a choice of size holds the size in the on/off setting.
    if (!gTilePx) gTilePx = app().number(kSizeSetting, app().number(kSetting, kHdTilePx)) >= kHdTilePxLarge ? kHdTilePxLarge : kHdTilePx;
    return gTilePx;
}

void setHdTilePx(int px) {
    px = px >= kHdTilePxLarge ? kHdTilePxLarge : kHdTilePx;
    if (px == hdTilePx()) return;
    gTilePx = px;
    app().setNumber(kSizeSetting, px);
    if (!gWanted) return;
    giveUp();  // an import for the other size is no longer wanted
    app().setNumber(kSetting, px);
    ensure();
}

bool hdArtAvailable() { return !app().data.hdFolder().empty(); }

void setHdArt(bool on) {
    if (on && !hdArtAvailable()) return app().status(pfe::tr(L"There is no Warcraft II Remastered artwork on this computer"), 1);
    gWanted = on;
    app().setNumber(kSetting, on ? hdTilePx() : 0);
    ensure();
    if (app().main) app().main->menusChanged();
}

void restoreHdArt() {
    if (app().settingsOff) return;
    gWanted = app().number(kSetting, 0) > 0;
    if (gWanted) ensure();
}

}  // namespace pfapp

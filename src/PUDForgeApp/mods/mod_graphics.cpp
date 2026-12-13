// View > Mod Graphics (docs/MOD_PROJECTS.md 3.5; StarDraft's VIEW-72 to VIEW-76): a mod project's map drawn with the
// project's own unit art. A Remastered mod replaces the sheets under Art/hd, which the map draws only with View >
// Remastered Artwork on and zoomed in past 100%, so the project's art is a second Remastered cache: the unit sheets and
// their team colours cut from the project's Art/hd over the game's (pfe::mods::hdSheetFile), on a thread as the
// Remastered import is, with its pill. It is the tab's own: it is never kept in the shared hd-<px>.cache, and it is cut
// again when a step of the project's history changes a unit sheet. The terrain, the icons and the placement rules stay
// the game's (VIEW-75): the tileset art is shared by every tab.

#include <SDL3/SDL_timer.h>

#include <map>
#include <memory>
#include <mutex>
#include <thread>

#include "app_commands.h"
#include "hd_art.h"
#include "main_window.h"
#include "mods/mod_graphics.h"
#include "mods/project_tab.h"
#include "sdl_host.h"
#include "text.h"
#include "ui_text.h"
#include "work_pill.h"

namespace pfapp {
namespace mods = pfe::mods;

// One cut of the project's art. The worker holds it too, so a cut given up on (the tab closed, Mod Graphics turned
// off) is still there to finish into; whichever side comes second frees what it made (hd_art.cpp's Job).
struct ModArtJob {
    HdProgress progress;
    std::mutex lock;
    bool finished = false;
    pf_hd_cache* result = nullptr;
};

namespace {

// The choices made in this run, by setting: a snapshot keeps no settings, and its --run still turns the view on.
std::map<std::string, int>& choices() {
    static std::map<std::string, int> c;
    return c;
}

int nextGeneration() {
    static int n = 0;
    return ++n;
}

}  // namespace

struct ModArt {
    pf_hd_cache* cache = nullptr;  // the last cut, drawn while the next one is made
    int generation = 0;            // the cut's, unique in the run; 0: none
    std::string builtFor;          // what it was cut from: the project's unit art and the game's cache
    int tilePx = 0, hdGeneration = -1;
    // The project's unit art (mods::unitArtStamp), read again when the project's history moves.
    std::string stamp;
    int stampRevision = -1;
    std::shared_ptr<ModArtJob> job;
    std::string jobFor;
    int pill = 0, timer = 0;

    void stop() {
        App* a = appIfAny();  // (a tab can go with the program)
        if (timer && a && a->host) a->host->cancelTimer(timer);
        timer = 0;
        if (pill && a && a->main) endWork(pill);
        pill = 0;
        if (!job) return;
        std::lock_guard<std::mutex> hold(job->lock);
        job->progress.cancel = true;
        if (job->finished && job->result) pf_hd_cache_free(job->result), job->result = nullptr;
        job.reset();
        jobFor.clear();
    }
    ~ModArt() {
        stop();
        if (cache) pf_hd_cache_free(cache);
    }
};

namespace {

ModArt& artOf(ProjectTab& t) {
    if (!t.modArt) t.modArt = std::make_shared<ModArt>();
    ModArt& m = *t.modArt;
    if (m.stampRevision != t.revision) {
        m.stamp = mods::unitArtStamp(t.project);
        m.stampRevision = t.revision;
    }
    return m;
}

bool wantedFor(ProjectTab& t) {
    const std::string key = mods::modGraphicsSetting(t.project.projectPath);
    if (const auto it = choices().find(key); it != choices().end()) return it->second != 0;
    return app().number(key, artOf(t).stamp.empty() ? 0 : 1) != 0;  // (default: on when the project has unit art)
}

void artChanged() {
    if (!app().main) return;
    app().main->mapView().redrawAll();
    app().main->menusChanged();
}

void poll(std::weak_ptr<ProjectTab> weak);

// `redraw`: the map is drawn again (not while it is being drawn: a snapshot's cut runs inside the paint that asks).
void finish(ProjectTab& t, bool redraw) {
    ModArt& m = *t.modArt;
    std::shared_ptr<ModArtJob> job = std::move(m.job);
    const std::string key = std::move(m.jobFor);
    m.job.reset(), m.jobFor.clear();
    if (m.timer && app().host) app().host->cancelTimer(m.timer);
    m.timer = 0;
    if (m.pill) endWork(m.pill);
    m.pill = 0;
    pf_hd_cache* cache = nullptr;
    {
        std::lock_guard<std::mutex> hold(job->lock);
        cache = job->result;
        job->result = nullptr;
    }
    if (!cache) return app().status(pfe::tr(L"Could not read the mod's unit art: the map shows the game's"), 2);
    if (m.cache) pf_hd_cache_free(m.cache);
    m.cache = cache;
    m.builtFor = key;
    m.generation = nextGeneration();
    m.tilePx = pf_hd_cache_tile_px(cache);
    m.hdGeneration = app().data.hdGeneration();
    if (redraw) artChanged();
}

void poll(std::weak_ptr<ProjectTab> weak) {
    const std::shared_ptr<ProjectTab> t = weak.lock();
    if (!t || !t->modArt || !t->modArt->job) return;
    ModArt& m = *t->modArt;
    m.timer = 0;
    bool done = false;
    {
        std::lock_guard<std::mutex> hold(m.job->lock);
        done = m.job->finished;
    }
    if (done) return finish(*t, true);
    const int total = m.job->progress.total, step = m.job->progress.done;
    workProgress(m.pill, step, total,
                 total > 0 ? format(pfe::tr(L"Reading the mod's unit art: %d of %d sheets"), step, total) : std::wstring(pfe::tr(L"Reading the mod's unit art")));
    if (app().host) m.timer = app().host->timer(250, [weak] { poll(weak); });
}

void setWanted(Document& d, bool on);

void start(Document& d, ModArt& m, const std::string& key) {
    m.stop();
    GameData& data = app().data;
    HdRequest request;
    if (!data.prepareHd(data.hdTilePx(), request)) return;
    request.overlay = utf8Of(d.project->project.contentRoot() / "Art" / "hd");
    request.unitsOnly = true;
    request.cachePath.clear();  // (never the shared hd-<px>.cache: this art is the project's)
    request.iconW = request.iconH = 0;
    auto job = std::make_shared<ModArtJob>();
    m.job = job;
    m.jobFor = key;
    auto work = [job, request] {
        pf_hd_cache* built = buildHdArt(request, &job->progress);
        std::lock_guard<std::mutex> hold(job->lock);
        if (job->progress.cancel && built) pf_hd_cache_free(built), built = nullptr;
        job->result = built;
        job->finished = true;
    };
    // A snapshot has no event loop to hear back on: it waits, as the Remastered import does.
    if (app().settingsOff || !app().host) {
        work();
        return finish(*d.project, false);
    }
    const std::weak_ptr<ProjectTab> weak = d.project;
    Document* doc = &d;
    // Stop turns Mod Graphics off for the project: nothing the cut made is kept (UX-44).
    m.pill = beginWork(pfe::tr(L"Reading the mod's unit art"), [weak, doc] {
        app().later([weak, doc] {
            if (weak.lock())
                for (auto& open : app().docs)
                    if (open.get() == doc) setWanted(*doc, false);
        });
    });
    std::thread(work).detach();
    m.timer = app().host->timer(250, [weak] { poll(weak); });
}

void setWanted(Document& d, bool on) {
    if (!d.project) return;
    const std::string key = mods::modGraphicsSetting(d.project->project.projectPath);
    choices()[key] = on ? 1 : 0;
    app().setNumber(key, on ? 1 : 0);
    if (!on && d.project->modArt) d.project->modArt->stop();
    artChanged();
    if (!on) return app().status(pfe::tr(L"Turned Mod Graphics off: the map shows the game's unit art"));
    if (artOf(*d.project).stamp.empty()) return app().status(pfe::tr(L"Turned Mod Graphics on: this project replaces no unit art yet"));
    if (!hdArtWanted())
        return app().status(pfe::tr(L"Turned Mod Graphics on: the map shows the mod's unit art with View > Remastered Artwork on, zoomed in past 100%"));
    app().status(pfe::tr(L"Turned Mod Graphics on: the map shows the mod's unit art when you zoom in past 100%"));
}

Document* activeProject() {
    Document* d = app().activeDoc();
    return d && d->project ? d : nullptr;
}

void addModGraphicsCommands() {
    defineCommand("view.modGraphics", "&Mod Graphics", "View", {}, [] {
            if (Document* d = activeProject()) setWanted(*d, !modGraphicsOn(*d));
        },
        [] { return activeProject() != nullptr; }, [] { return activeProject() && modGraphicsOn(*activeProject()); });
    commandWhyNot("view.modGraphics", [] { return std::string("Open a mod project first: Mod Graphics draws its map with the mod's own unit art"); });
}
MoreCommands registrar(addModGraphicsCommands);

}  // namespace

bool modGraphicsOn(Document& d) { return d.project && wantedFor(*d.project); }

const pf_hd_cache* modGraphicsArt(Document& d, int& generation) {
    generation = 0;
    if (!d.project || !d.map || !wantedFor(*d.project)) return nullptr;
    ModArt& m = artOf(*d.project);
    GameData& data = app().data;
    // No unit art of the project's: the game's cache draws the same.
    if (m.stamp.empty() || !data.hdReady()) return nullptr;
    const std::string key = m.stamp + "|" + std::to_string(data.hdGeneration()) + "|" + std::to_string(data.hdTilePx());
    if (m.builtFor != key && m.jobFor != key) start(d, m, key);
    // The last cut while the next is made, if it was cut for the game's cache in use (its tiles are the same size).
    if (m.cache && m.hdGeneration == data.hdGeneration()) {
        generation = m.generation;
        return m.cache;
    }
    return nullptr;
}

}  // namespace pfapp

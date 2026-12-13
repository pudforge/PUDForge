// The watcher (docs/MOD_PROJECTS.md 3.10; RuneFoundry's RunningGame, ScenarioLock and the Session's watch): after a
// launch with a mod playing, it sets the mod's campaign objectives and targets in the running game and judges the
// mod's own rules a few times a second. The rules and the reading are window-free (PUDForgeEditor/mods/
// scenario_engine.h, game_memory.h); this is the loop around them.
//
// Two locks before any write, both required, neither implied: the exact build (the executable's SHA-256 is one the
// core's address table was checked against) and the player's consent, asked by PUDForge itself (consent_dialog.cpp).
// Declining applies the files and skips only the memory. Never in a snapshot.

#include <fstream>
#include <memory>

#include "file_write.h"
#include "main_window.h"
#include "sdl_host.h"
#include "mods/hashing.h"
#include "mods/mod_package.h"
#include "mods/mods_app.h"
#include "text.h"
#include "ui_text.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace pfapp {
namespace fs = std::filesystem;
namespace mods = pfe::mods;

namespace {

std::wstring trText(const std::string& english) {
    const std::wstring en = widen(english);
    return pfe::tr(en.c_str());
}

// One watcher at a time on this computer, RuneFoundry's included: the same named mutex its ScenarioLock holds.
class WatchLock {
public:
    WatchLock() {
#ifdef _WIN32
        handle_ = CreateMutexW(nullptr, TRUE, L"Global\\RuneFoundry.ScenarioWatcher");
        if (handle_ && GetLastError() == ERROR_ALREADY_EXISTS) {
            CloseHandle(handle_);
            handle_ = nullptr;
        }
        held_ = handle_ != nullptr;
#endif
    }
    ~WatchLock() {
#ifdef _WIN32
        if (handle_) ReleaseMutex(handle_), CloseHandle(handle_);
#endif
    }
    bool held() const { return held_; }

private:
#ifdef _WIN32
    HANDLE handle_ = nullptr;
#endif
    bool held_ = false;
};

struct Watch {
    mods::GameFolder game;
    std::string modId, modName;
    mods::MemoryWants wants;
    mods::MemoryPermission permission;
    std::unique_ptr<WatchLock> lock;
    std::unique_ptr<mods::GameProcess> process;
    GameProcessInfo info;
    std::unique_ptr<mods::MemoryWrites> writes;
    std::unique_ptr<mods::LiveSnapshot> snapshot;
    std::unique_ptr<mods::ScenarioEngine> engine;
    fs::path sessionFile;
    int waited = 0;      // polls spent waiting for the process
    bool tablesDone = false;
    std::wstring line;   // the Mods window's line
    bool stopped = false;
};

std::shared_ptr<Watch>& current() {
    static std::shared_ptr<Watch> w;
    return w;
}

void setLine(Watch& w, std::wstring line) {
    if (w.line == line) return;
    w.line = std::move(line);
    if (app().main) app().main->invalidate();
}

void endWatch(const std::shared_ptr<Watch>& w, const std::wstring& why) {
    if (w->stopped) return;
    w->stopped = true;
    if (w->engine) w->engine->stop();
    std::error_code ec;
    if (!w->sessionFile.empty()) fs::remove(w->sessionFile, ec);
    w->engine.reset(), w->snapshot.reset(), w->writes.reset(), w->process.reset(), w->lock.reset();
    setLine(*w, why);
    app().log(L"Mods: " + why);
}

void tick(std::shared_ptr<Watch> w);

void schedule(const std::shared_ptr<Watch>& w, int ms) {
    if (app().host && !w->stopped) app().host->timer(ms, [w] { tick(w); });
}

// The game is up: the tables, the session record, the engine.
bool attach(Watch& w) {
    w.process = openGameProcess(w.info);
    if (!w.process) return false;
    w.writes = std::make_unique<mods::MemoryWrites>(*w.process, w.permission);
    std::string exe;
    std::string error;
    if (!w.wants.objectives.empty() || !w.wants.thresholds.empty()) {
        std::ifstream in(w.game.executable(), std::ios::binary);
        const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const mods::TablesResult r = mods::applyCampaignTables(*w.writes, *w.process, bytes, w.wants);
        if (!r.applied) app().log(L"Mods: " + trText(r.message), 1);
        else if (r.changed) app().log(L"Mods: " + trText(r.message));
        w.tablesDone = r.applied;
    }
    if (!w.wants.rules.empty()) {
        // The record a crashed watcher is resumed from, beside RuneFoundry's vault where it keeps its own.
        mods::ScenarioSession s;
        s.pid = w.info.pid, s.startedUtcMs = w.info.startedUtcMs, s.modId = w.modId;
        for (const auto& [slot, rules] : w.wants.rules) s.slots.push_back(slot);
        w.sessionFile = modVaultInUse().root / "scenario-session.json";
        if (!pfe::writeFile(w.sessionFile, mods::sessionToJson(s), error)) w.sessionFile.clear();
        w.snapshot = std::make_unique<mods::LiveSnapshot>(*w.process);
        mods::LiveSnapshot* look = w.snapshot.get();
        mods::GameProcess* proc = w.process.get();
        w.engine = std::make_unique<mods::ScenarioEngine>(
            w.wants.rules, [look, proc]() -> const mods::GameSnapshot* { return proc->running() ? look : nullptr; },
            mods::engineWrite(*w.writes), mods::enginePoke(*w.writes));
        Watch* raw = &w;
        w.engine->onArmed = [raw](int slot) {
            setLine(*raw, format(pfe::tr(L"Watching %ls's rules"), widen(mods::slotName(slot)).c_str()));
            app().status(format(pfe::tr(L"Armed the rules of %ls"), widen(mods::slotName(slot)).c_str()));
        };
        w.engine->onFired = [raw](bool won) {
            setLine(*raw, won ? pfe::tr(L"The mission was won by its rules") : pfe::tr(L"The mission was lost by its rules"));
            app().status(won ? pfe::tr(L"Ended the mission as won by its rules") : pfe::tr(L"Ended the mission as lost by its rules"));
        };
        w.engine->onRefused = [raw](const std::string& why) { setLine(*raw, trText(why)); };
        w.engine->onDisarmed = [raw](const std::string&) { setLine(*raw, pfe::tr(L"Waiting for a mission with rules")); };
    }
    return true;
}

void tick(std::shared_ptr<Watch> w) {
    if (w->stopped || current() != w) return;
    if (!w->process) {
        // Battle.net can be slow: up to a minute and a half.
        if (!attach(*w)) {
            if (++w->waited > 90 * 4) return endWatch(w, pfe::tr(L"Stopped waiting for the game: it did not start"));
            setLine(*w, pfe::tr(L"Waiting for the game to start"));
            return schedule(w, mods::ScenarioEngine::kPollMs);
        }
        if (!w->engine) return endWatch(w, w->tablesDone ? pfe::tr(L"Set the campaign values for this game") : pfe::tr(L"Did not set the campaign values"));
        setLine(*w, pfe::tr(L"Waiting for a mission with rules"));
    }
    if (!w->process->running()) return endWatch(w, pfe::tr(L"Stopped watching: the game has closed"));
    w->engine->poll();
    schedule(w, mods::ScenarioEngine::kPollMs);
}

}  // namespace

void stopGameWatch() {
    if (auto w = current()) endWatch(w, pfe::tr(L"Stopped watching the game"));
    current().reset();
}

std::wstring gameWatchLine() { return current() ? current()->line : std::wstring(); }

void startGameWatch(const mods::GameFolder& game, const std::string& modId) {
    App& a = app();
    if (a.settingsOff || modId.empty()) return;  // (a snapshot never touches a game)
    stopGameWatch();
    auto w = std::make_shared<Watch>();
    w->game = game, w->modId = modId;
    // What the mod wants of the running game: from its package in the library.
    mods::ModPackage package;
    std::string error;
    if (!mods::ModPackage::open(modVaultInUse().packagePath(modId), package, error)) {
        a.log(L"Mods: " + trText(error), 1);
        return;
    }
    w->modName = package.manifest.name;
    for (const auto& [slot, id] : package.manifest.objectives) w->wants.objectives[slot] = id;
    for (const auto& [slot, value] : package.manifest.thresholds) w->wants.thresholds[slot] = value;
    for (const auto& [slot, rules] : package.manifest.scenarios) {
        if (rules.isEmpty()) continue;
        w->wants.rules[slot] = rules;
        // The mission's own rule is set aside: the inert objective makes the game wait for ours.
        w->wants.objectives[slot] = mods::gameAddresses().inertObjective;
    }
    if (!w->wants.any()) return;
    // The build first, then the question: nobody is asked about a risk that will not be taken.
    const auto hashes = mods::sha256Files({game.executable()});
    const std::string sha = hashes.count(game.executable()) ? hashes.at(game.executable()) : std::string();
    w->permission = mods::memoryPermission(w->wants, sha, mods::consentFromText(a.text(mods::kConsentSetting)));
    if (w->permission.mustAsk) w->permission = mods::memoryPermission(w->wants, sha, askCampaignConsent(!w->wants.rules.empty()));
    if (!w->permission.allowed) {
        a.log(L"Mods: " + trText(w->permission.why), 1);
        a.status(w->permission.knownBuild ? pfe::tr(L"Skipped the campaign rules: the rest of the mod applies")
                                          : pfe::tr(L"Skipped the campaign rules: PUDForge does not know this build of the game"),
                 1);
        return;
    }
    w->lock = std::make_unique<WatchLock>();
    if (!w->lock->held()) {
        a.log(L"Mods: another program (RuneFoundry, or a second PUDForge) is watching the game, so this one does not", 1);
        a.status(pfe::tr(L"Skipped the campaign rules: another program is watching the game"), 1);
        return;
    }
    current() = w;
    w->line = pfe::tr(L"Waiting for the game to start");
    a.log(format(L"Mods: watching the game for %ls", widen(w->modName).c_str()));
    schedule(w, mods::ScenarioEngine::kPollMs);
}

}  // namespace pfapp

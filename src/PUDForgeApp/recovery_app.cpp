#include "recovery_app.h"

#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <memory>

#include "app.h"
#include "dialogs.h"
#include "main_window.h"
#include "recent_files.h"
#include "recovery.h"
#include "sdl_host.h"
#include "text.h"
#include "ui_text.h"

namespace pfapp {

namespace {

constexpr int kEveryMs = 30000;

const char* shotFolder() { return app().settingsOff ? std::getenv("PUDFORGE_RECOVERY") : nullptr; }
std::filesystem::path folder() { return shotFolder() ? pathOf(shotFolder()) : pathOf(dataDir()) / "recovery"; }
// Options > General: Unsaved maps.
bool keepsCopies() { return app().settingsOff ? shotFolder() != nullptr : app().number("Save/Recovery", 1) != 0; }

// This run's, from its first copy on (null until then: a snapshot makes no folder).
std::unique_ptr<pfe::RecoverySession>& session() {
    static std::unique_ptr<pfe::RecoverySession> s;
    return s;
}
std::string newKey() {
    if (!session()) session() = std::make_unique<pfe::RecoverySession>(folder(), int64_t(std::time(nullptr)));
    return session()->newKey();
}

void tick() {
    app().host->timer(kEveryMs, tick);
    keepRecovery();
}

bool restore(const pfe::RecoveryCopy& copy) {
    const std::string bytes = pfe::readRecovery(folder(), copy.key);
    pf_status st = PF_OK;
    pf_map* m = pf_map_open(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), &st);
    if (!m) {
        app().log(format(pfe::tr(L"Could not restore %ls: %ls"), widen(copy.name).c_str(), widen(pf_status_message(st)).c_str()), 2);
        return false;
    }
    // Two tabs on one file would save over each other. The last session's tab may show the file as it was saved: this one
    // takes its place. One with changes (a newer copy of the same map) stays, and this one opens as a map of its own.
    std::string path = copy.path, name = copy.name;
    for (size_t i = 0; i < app().docs.size() && !path.empty(); ++i) {
        const Document& d = *app().docs[i];
        if (d.project || d.path.empty() || pathOf(d.path) != pathOf(path)) continue;
        if (d.ed->Dirty()) path.clear(), name = narrow(format(pfe::tr(L"Older copy of %ls"), widen(copy.name).c_str()));
        else app().closeDocument(int(i));
        break;
    }
    app().adoptMap(m, path, name);
    Document* d = app().doc();
    if (!d) return false;
    d->ed->MarkMapChanged();  // (not what the file has: the tab shows its dot, and a close asks)
    app().mapEdited();
    // This run's copy first, then the old one goes.
    const std::string key = newKey();
    std::string error;
    if (pfe::writeRecovery(folder(), {key, path, name, copy.time}, bytes, error)) {
        d->recoveryKey = key, d->recoveryRevision = d->ed->revision();
        pfe::removeRecovery(folder(), copy.key);
    }
    return true;
}

}  // namespace

void keepRecovery() {
    // Not in the middle of a stroke: half of it would be in the copy, and the write would be felt.
    if (!keepsCopies() || !app().main || app().main->mapView().stroking()) return;
    for (auto& d : app().docs) {
        // (a mod project saves its map into the project, with a history of its own)
        if (!d->map || !d->ed || d->project) continue;
        if (!d->ed->Dirty()) {
            forgetRecovery(*d);
            continue;
        }
        if (d->recoveryRevision == d->ed->revision()) continue;
        size_t n = 0;
        pf_status st = PF_OK;
        uint8_t* bytes = pf_map_save(d->map, &n, &st);
        if (!bytes) continue;
        const int64_t now = int64_t(std::time(nullptr));
        if (d->recoveryKey.empty()) d->recoveryKey = newKey();
        std::string error;
        const bool ok = pfe::writeRecovery(folder(), {d->recoveryKey, d->path, d->name, now}, {reinterpret_cast<const char*>(bytes), n}, error);
        pf_buffer_free(bytes);
        // A full disk says so once for these changes, not each half minute.
        d->recoveryRevision = d->ed->revision();
        if (!ok) app().log(pfe::tr(L"Could not keep a copy of the unsaved map: ") + widen(error), 1);
    }
}

void forgetRecovery(Document& d) {
    if (!d.recoveryKey.empty()) pfe::removeRecovery(folder(), d.recoveryKey);
    d.recoveryKey.clear();
    d.recoveryRevision = -1;
}

void startRecovery() {
    if (app().settingsOff && !shotFolder()) return;
    std::vector<pfe::RecoveryCopy> copies = pfe::recoveryCopies(folder());
    // (another PUDForge that runs keeps its own)
    copies.erase(std::remove_if(copies.begin(), copies.end(), [](const pfe::RecoveryCopy& c) { return pfe::recoveryInUse(folder(), c.key); }), copies.end());
    std::reverse(copies.begin(), copies.end());  // the newest first: it is the one that gets its file's name back
    if (!copies.empty()) {
        std::wstring list;
        constexpr size_t kNamed = 8;
        for (size_t i = 0; i < std::min(kNamed, copies.size()); ++i)
            list += L"\n" + widen(copies[i].name) + L"  (" + widen(pfe::recentDate(std::time_t(copies[i].time))) + L")";
        if (copies.size() > kNamed) list += format(pfe::tr(L"\nand %d more"), int(copies.size() - kNamed));
        enum { kLater = 0, kRestore = 1, kDelete = 2 };
        const int r = ask(pfe::tr(L"Restore unsaved maps"),
                          pfe::tr(L"PUDForge closed before these maps were saved. Restore them? Your own files stay as they are until you save.") + (L"\n" + list),
                          {{pfe::tr(L"&Restore"), kRestore, true}, {pfe::tr(L"&Delete copies"), kDelete}, {pfe::tr(L"Ask again later"), kLater, false, true}});
        int restored = 0;
        for (const pfe::RecoveryCopy& c : copies) {
            if (r == kRestore) restored += restore(c);
            else if (r == kDelete) pfe::removeRecovery(folder(), c.key);
        }
        if (restored) app().status(format(restored == 1 ? pfe::tr(L"Restored %d map. Save it to keep it.") : pfe::tr(L"Restored %d maps. Save them to keep them."), restored));
    }
    if (!app().settingsOff) app().host->timer(kEveryMs, tick);
}

}  // namespace pfapp

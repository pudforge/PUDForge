// Game > Mods (docs/MOD_PROJECTS.md 3.8): RuneFoundry's Launcher as a window of PUDForge's. The library at the left,
// Vanilla first; the chosen mod's cover, details and files at the right; Install, Remove, Verify, the vault, Apply
// and Play below. The window is not modal: the game runs while it is open.
//
// What is installed and how is window-free (PUDForgeEditor/mods/install_apply.*). An apply runs on a thread of its
// own, holding the vault lock RuneFoundry takes too; when the game folder or the vault cannot be written it is done
// again by the elevated helper (mod_elevated.cpp), and the game is started by this program afterwards, never by the
// helper.

#include <stb_image.h>

#include <atomic>
#include <memory>
#include <thread>

#include "app.h"
#include "app_commands.h"
#include "dialog_kit.h"
#include "dialogs.h"
#include "dropdown.h"
#include "label.h"
#include "list_view.h"
#include "mods/mod_package.h"
#include "mods/mods_app.h"
#include "mods/project_tab.h"
#include "mods/vault_lock.h"
#include "res/ui_icons.h"
#include "sdl_host.h"
#include "text.h"
#include "theme.h"
#include "work_pill.h"

namespace pfapp {
namespace fs = std::filesystem;
namespace kit = ui::kit;
namespace mods = pfe::mods;

namespace {

// English from the editor library, in the language in use.
std::wstring trText(const std::string& english) {
    const std::wstring en = widen(english);
    return pfe::tr(en.c_str());
}

// The dialog's buttons (step buttons: they act, the window stays).
enum : int { kClose = 0, kInstall = 1, kRemove, kVerify, kVault, kApply, kPlay };

// ------------------------------------------------------------------ the work on a thread

// One apply, verify or start at a time; the window shows what it did when it is done.
struct Task {
    enum Kind { Apply, Verify } kind = Apply;
    mods::GameFolder game;
    mods::Vault vault;
    std::string modId;      // the mod to make the only one on; empty: vanilla
    std::string modName;    // for the messages
    std::string removeId;   // after the apply: take this mod out of the library
    bool launch = false;    // after the apply: start the game
    std::string scenario;   // a mission to start at
    std::filesystem::path addPackage;  // Save and Test: added to the library first, and made the mod played
    std::atomic<bool> done{false};
    // What came of it.
    mods::ApplyResult result;
    bool elevated = false;
    bool launched = false;
    std::string launchError;
    std::vector<std::string> problems;  // Verify
};

std::shared_ptr<Task>& running() {
    static std::shared_ptr<Task> t;
    return t;
}

void work(const std::shared_ptr<Task>& t) {
    if (t->kind == Task::Verify) {
        mods::Installer inst(t->game, t->vault);
        std::string error;
        if (!inst.load(error)) t->problems.push_back(error);
        else t->problems = inst.verify();
        return;
    }
    {
        // Held across the elevated helper too: the helper does not take it.
        mods::VaultLock lock(20000);
        if (!lock.acquired()) {
            t->result.succeeded = false;
            t->result.failureMessage = mods::VaultLock::kBusyMessage;
            return;
        }
        mods::Installer inst(t->game, t->vault);
        std::string error;
        if (!inst.load(error)) {
            t->result.succeeded = false;
            t->result.failureMessage = error;
            return;
        }
        if (!t->addPackage.empty()) {
            std::string id;
            if (!inst.addPackage(t->addPackage, id, error) || !inst.save(error)) {
                t->result.succeeded = false;
                t->result.failureMessage = error;
                return;
            }
            t->modId = id;
            for (const mods::InstalledMod& m : inst.state().mods)
                if (m.id == id) t->modName = m.name;
        }
        inst.setOnlyEnabled(t->modId.empty() ? nullptr : &t->modId);
        std::string why;
        const bool needsRights = !t->game.canWrite(why) || !t->vault.canWrite(why);
        if (!needsRights) t->result = inst.apply();
        else {
            t->elevated = true;
            t->result = applyElevated(t->game, t->vault, t->modId);
        }
        if (t->result.succeeded && !t->removeId.empty()) {
            // (read again: the helper saved the state, and it made the vault writable for this user)
            if (inst.reload(error)) {
                inst.removeMod(t->removeId);
                if (inst.save(error)) t->vault.removePackage(t->removeId);
                else t->result.warnings.push_back(error);
            }
        }
    }
    if (t->launch && t->result.succeeded) t->launched = launchGame(t->game, t->scenario, t->launchError);
}

void refreshModsWindow(const std::string& select = {});
void taskDone(const std::shared_ptr<Task>& t);

void poll(std::shared_ptr<Task> t, int pill) {
    if (!t->done) {
        if (app().host) app().host->timer(150, [t, pill] { poll(t, pill); });
        return;
    }
    endWork(pill);
    running().reset();
    taskDone(t);
}

void startTask(std::shared_ptr<Task> t, const std::wstring& what) {
    if (running()) return app().status(pfe::tr(L"Waited: PUDForge is still busy with the game folder"), 1);
    running() = t;
    const int pill = beginWork(what);
    // (detached: an apply that is under way finishes even if the program is closed meanwhile, rather than leaving the
    // game folder half-changed)
    std::thread([t] {
        work(t);
        t->done = true;
    }).detach();
    poll(t, pill);
    refreshModsWindow();
}

std::wstring counts(const mods::ApplyResult& r) {
    std::vector<std::wstring> parts;
    if (r.filesWritten) parts.push_back(format(pfe::tr(L"%ls replaced"), plural(r.filesWritten, L"file", L"files").c_str()));
    if (r.filesRestored) parts.push_back(format(pfe::tr(L"%d restored"), r.filesRestored));
    if (r.filesDeleted) parts.push_back(format(pfe::tr(L"%d removed"), r.filesDeleted));
    std::wstring out;
    for (const std::wstring& p : parts) out += (out.empty() ? L"" : L", ") + p;
    return out;
}

void taskDone(const std::shared_ptr<Task>& t) {
    App& a = app();
    if (t->kind == Task::Verify) {
        if (t->problems.empty()) a.status(pfe::tr(L"Verified the game folder: every file is as the last apply left it"));
        else {
            std::wstring text;
            for (const std::string& p : t->problems) text += L"• " + trText(p) + L"\n";
            a.status(format(pfe::tr(L"Found %ls in the game folder"), plural(int(t->problems.size()), L"problem", L"problems").c_str()), 1);
            message(pfe::tr(L"Verify Files"), std::wstring(pfe::tr(L"These files differ from what the last apply wrote. Apply the mod again to put them right.")) +
                                                  L"\n\n" + text);
        }
        refreshModsWindow();
        return;
    }
    const mods::ApplyResult& r = t->result;
    if (!r.succeeded) {
        a.status(t->modId.empty() ? pfe::tr(L"Did not restore the game files") : pfe::tr(L"Did not apply the mod"), 2);
        a.log(L"Mods: " + widen(r.failureMessage), 2);
        message(pfe::tr(L"Mods"), trText(r.failureMessage), true);
    } else {
        const std::wstring name = widen(t->modName);
        const std::wstring c = counts(r);
        if (!t->removeId.empty()) a.status(format(pfe::tr(L"Removed %ls from the library"), name.c_str()));
        else if (r.didNothing()) a.status(pfe::tr(L"Found nothing to change: the game folder was up to date"));
        else if (t->modId.empty()) a.status(format(pfe::tr(L"Restored the game files: %ls"), c.c_str()));
        else a.status(format(pfe::tr(L"Applied %ls: %ls"), name.c_str(), c.c_str()));
        for (const std::string& w : r.warnings) a.log(L"Mods: " + trText(w), 1);
        if (!r.warnings.empty()) message(pfe::tr(L"Mods"), std::wstring(pfe::tr(L"The mod was applied, with these notes:")) + L"\n\n" + [&] {
            std::wstring s;
            for (const std::string& w : r.warnings) s += L"• " + trText(w) + L"\n";
            return s;
        }());
        if (t->launch) {
            if (t->launched) {
                a.status(t->modId.empty() ? pfe::tr(L"Started the game") : format(pfe::tr(L"Started the game with %ls"), name.c_str()));
                // (Play and Save and Test alike: the mod's campaign rules, when it has any and the player allows them)
                startGameWatch(t->game, t->modId);
            } else {
                a.status(pfe::tr(L"Did not start the game"), 2);
                message(pfe::tr(L"Play"), trText(t->launchError), true);
            }
        }
    }
    refreshModsWindow();
}

// ------------------------------------------------------------------ the window

// The mod picked's cover, read out of its package in the vault.
std::shared_ptr<draw::Bitmap> coverOf(const mods::ModPackage& pkg) {
    std::vector<uint8_t> png;
    if (!pkg.readPreview(png) || png.empty()) return nullptr;
    int w = 0, h = 0, n = 0;
    unsigned char* px = stbi_load_from_memory(png.data(), int(png.size()), &w, &h, &n, 4);
    if (!px) return nullptr;
    auto b = std::make_shared<draw::Bitmap>(w, h);
    uint32_t* out = b->pixels();
    for (size_t i = 0; i < size_t(w) * size_t(h); ++i) {
        const uint32_t r = px[i * 4], g = px[i * 4 + 1], bl = px[i * 4 + 2], al = px[i * 4 + 3];
        out[i] = (r * al / 255) | (g * al / 255) << 8 | (bl * al / 255) << 16 | al << 24;  // (premultiplied)
    }
    stbi_image_free(px);
    b->changed();
    return b;
}

class ModsPane : public draw::View {
public:
    explicit ModsPane(kit::Dialog& d) : dialog_(d) {
        list_.setRowHeight(46);
        list_.label = [this](int i) { return i == 0 ? pfe::tr(L"Vanilla") : widen(modAt(i).name); };
        list_.paintRow = [this](draw::Canvas& c, int i, draw::Rect r, kit::RowState s) { paintRow(c, i, r, s); };
        list_.onSelect = [this] { showSelected(); };
        list_.onActivate = [this](int) { app().later([] { modsAction(kApply); }); };
        add(list_, {});
        name_.setFont(draw::FontDesc{draw::Face::Ui, kit::px(17), true});
        meta_.setTone(kit::LabelTone::Dim);
        about_.setWrap(true);
        filesHead_.setFont(draw::FontDesc{draw::Face::Ui, 0, true});
        files_.setEmptyHint(pfe::tr(L"None"));
        files_.paintRow = [this](draw::Canvas& c, int i, draw::Rect r, kit::RowState s) { paintFile(c, i, r, s); };
        files_.label = [this](int i) { return widen(fileRows_[size_t(i)].first); };
        gameHead_.setTone(kit::LabelTone::Dim);
        gameHead_.setText(pfe::tr(L"Game folder"));
        game_.setPath(true);
        startHead_.setTone(kit::LabelTone::Dim);
        startHead_.setText(pfe::tr(L"Start at"));
        std::vector<kit::DropdownItem> items;
        for (const mods::LaunchTarget& t : mods::launchTargets()) {
            kit::DropdownItem it;
            it.label = t.scenario.empty() ? pfe::tr(L"Main menu") : widen(t.label);
            items.push_back(std::move(it));
        }
        start_.setItems(std::move(items));
        start_.setValue(0);
        start_.setTip(pfe::tr(L"Where Play starts the game: a mission skips the menus and starts the game without Battle.net"));
        status_.setTone(kit::LabelTone::Dim);
        for (draw::View* v : std::initializer_list<draw::View*>{&name_, &meta_, &about_, &filesHead_, &files_, &gameHead_, &game_, &change_, &startHead_,
                                                                &start_, &status_})
            add(*v, {});
        change_.setText(pfe::tr(L"Change..."));
        change_.setTip(pfe::tr(L"Choose the Warcraft II Remastered folder mods go into"));
        change_.onClick = [] { app().later(chooseGame); };
        reload();
    }

    // The library and the game again from disk (after an apply, here or by the helper).
    void reload(const std::string& select = {}) {
        const std::string was = select.empty() ? selectedId() : select;
        std::string why;
        haveGame_ = modGame(game_folder_, why);
        gameWhy_ = why;
        vault_ = modVaultInUse();
        mods::Installer inst(game_folder_, vault_);
        std::string error;
        loadError_.clear();
        if (!inst.load(error)) loadError_ = error;
        state_ = inst.state();
        list_.setCount(1 + int(state_.mods.size()));
        int row = 0;
        if (!was.empty())
            for (size_t i = 0; i < state_.mods.size(); ++i)
                if (state_.mods[i].id == was) row = int(i) + 1;
        if (was.empty())
            for (size_t i = 0; i < state_.mods.size(); ++i)
                if (state_.mods[i].enabled) row = int(i) + 1;
        list_.selectOnly(row);
        list_.ensureVisible(row);
        game_.setText(haveGame_ ? game_folder_.root.wstring() : trText(gameWhy_));
        game_.setTone(haveGame_ ? kit::LabelTone::Normal : kit::LabelTone::Warn);
        showSelected();
    }

    void resized() override { place(); }
    void paint(draw::Canvas& c) override {
        const kit::Theme& t = kit::theme();
        c.fill({0, 0, width(), height()}, t.bg);
        // The cover, at the detail's top right.
        if (!cover_.empty()) {
            c.roundBox(cover_, t.ctl, t.border, float(kit::px(kit::kRadius)));
            if (coverPx_) {
                const int bw = coverPx_->width(), bh = coverPx_->height();
                const double s = std::min(double(cover_.width() - 2) / bw, double(cover_.height() - 2) / bh);
                const int w = int(bw * s), h = int(bh * s);
                const int x = cover_.left + (cover_.width() - w) / 2, y = cover_.top + (cover_.height() - h) / 2;
                c.bitmap(*coverPx_, {0, 0, bw, bh}, {x, y, x + w, y + h}, true);
            } else c.icon(cover_, int(UiIcon::Play), t.faint, kit::px(32));
        }
        c.line(divider_, kit::px(4), divider_, height() - footer_, t.border);
        c.line(0, height() - footer_, width(), height() - footer_, t.border);
    }

    std::string selectedId() const {
        const std::vector<int> sel = list_.selection();
        return sel.empty() || sel[0] == 0 || sel[0] > int(state_.mods.size()) ? std::string() : state_.mods[size_t(sel[0] - 1)].id;
    }
    const mods::InstalledMod* selectedMod() const {
        const std::vector<int> sel = list_.selection();
        return sel.empty() || sel[0] == 0 || sel[0] > int(state_.mods.size()) ? nullptr : &state_.mods[size_t(sel[0] - 1)];
    }
    const mods::InstalledMod* activeMod() const {
        for (const mods::InstalledMod& m : state_.mods)
            if (m.enabled) return &m;
        return nullptr;
    }
    bool haveGame() const { return haveGame_; }
    const mods::GameFolder& game() const { return game_folder_; }
    const mods::Vault& vault() const { return vault_; }
    std::string scenario() const {
        const std::vector<mods::LaunchTarget> t = mods::launchTargets();
        const int v = start_.value();
        return v > 0 && v < int(t.size()) ? t[size_t(v)].scenario : std::string();
    }
    void focusList() {
        if (host()) host()->focus(list_);
    }

    // The buttons' state: what can be done now, and why not.
    void updateButtons() {
        const bool busy = running() != nullptr;
        const bool vanilla = selectedMod() == nullptr;
        dialog_.setEnabledFor(kRemove, !busy && !vanilla);
        dialog_.setEnabledFor(kApply, !busy && haveGame_ && loadError_.empty());
        dialog_.setEnabledFor(kPlay, !busy && haveGame_ && loadError_.empty());
        dialog_.setEnabledFor(kVerify, !busy && haveGame_ && loadError_.empty());
        dialog_.setEnabledFor(kInstall, !busy);
        const std::wstring noGame = trText(gameWhy_);
        dialog_.setTipFor(kApply, !haveGame_ ? noGame
                                             : vanilla ? pfe::tr(L"Put back every file a mod replaced, from the backup vault")
                                                       : pfe::tr(L"Make this the mod the game plays, without starting the game"));
        dialog_.setTipFor(kPlay, !haveGame_ ? noGame : pfe::tr(L"Apply the mod picked, then start the game"));
        dialog_.setTipFor(kRemove, vanilla ? pfe::tr(L"Vanilla is the game itself and stays") : pfe::tr(L"Take the mod out of the library"));
        dialog_.setTipFor(kVerify, pfe::tr(L"Check the replaced files against what was written, and that the vault still holds the originals"));
        dialog_.setTipFor(kVault, utf8Of(vault_.root).empty() ? std::wstring() : vault_.root.wstring());
    }

private:
    const mods::InstalledMod& modAt(int row) const { return state_.mods[size_t(row - 1)]; }

    void paintRow(draw::Canvas& c, int i, draw::Rect r, kit::RowState s) {
        const kit::Theme& t = kit::theme();
        if (s.selected) c.fill(r, list_.hasFocus() ? t.accentLine : t.hot);
        else if (s.hot) c.fill(r, t.rowHot);
        const bool vanilla = i == 0;
        const mods::InstalledMod* m = vanilla ? nullptr : &modAt(i);
        const bool playing = vanilla ? activeMod() == nullptr : m->enabled;
        const int pad = kit::px(10);
        const int mid = r.top + r.height() / 2;
        int right = r.right - pad;
        if (playing) {
            const std::wstring chip = pfe::tr(L"Playing");
            const int w = c.measure(chip) + kit::px(14);
            const draw::Rect box{right - w, mid - kit::px(10), right, mid + kit::px(10)};
            c.roundBox(box, t.goodFill, t.goodLine, float(kit::px(kit::kRadius)));
            c.text(box, chip, t.good, draw::kCenter | draw::kMiddle);
            right = box.left - kit::px(6);
        }
        const draw::Font bold = c.font(draw::FontDesc{draw::Face::Ui, 0, true});
        const draw::Font was = c.setFont(bold);
        c.text({r.left + pad, r.top + kit::px(5), right, mid + kit::px(1)}, vanilla ? pfe::tr(L"Vanilla") : widen(m->name), t.text, draw::kMiddle | draw::kEllipsis);
        c.setFont(was);
        std::wstring second;
        if (vanilla) second = pfe::tr(L"The game as Blizzard ships it");
        else {
            if (!m->version.empty()) second = format(pfe::tr(L"Version %ls"), widen(m->version).c_str());
            if (!m->author.empty()) second += (second.empty() ? L"" : L" · ") + widen(m->author);
        }
        c.text({r.left + pad, mid + kit::px(1), right, r.bottom - kit::px(5)}, second, t.dim, draw::kMiddle | draw::kEllipsis);
    }

    void paintFile(draw::Canvas& c, int i, draw::Rect r, kit::RowState s) {
        const kit::Theme& t = kit::theme();
        if (s.selected) c.fill(r, files_.hasFocus() ? t.accentLine : t.hot);
        else if (s.hot) c.fill(r, t.rowHot);
        const auto& [path, applied] = fileRows_[size_t(i)];
        const int pad = kit::px(8);
        const int dot = kit::px(8);
        const int mid = r.top + r.height() / 2;
        const draw::Rect d{r.left + pad, mid - dot / 2, r.left + pad + dot, mid + dot / 2};
        if (applied) c.ellipse(d, t.good, t.good);
        else c.ellipse(d, kit::theme().bg, t.dim);
        int right = r.right - pad;
        if (!applied) {
            const std::wstring note = pfe::tr(L"not applied");
            right -= c.measure(note);
            c.text({right, r.top, r.right - pad, r.bottom}, note, t.faint, draw::kMiddle);
            right -= kit::px(8);
        }
        c.text({d.right + kit::px(8), r.top, right, r.bottom}, widen(path), applied ? t.text : t.dim, draw::kMiddle | draw::kPathEllipsis);
    }

    void showSelected() {
        const mods::InstalledMod* m = selectedMod();
        fileRows_.clear();
        coverPx_.reset();
        if (!m) {
            name_.setText(pfe::tr(L"Vanilla"));
            meta_.setText(pfe::tr(L"Warcraft II Remastered as Blizzard ships it"));
            about_.setText(pfe::tr(L"Apply puts back every file a mod replaced, from the backup vault. Play does that and starts the game."));
            filesHead_.setText(pfe::tr(L"Files"));
        } else {
            name_.setText(widen(m->name));
            std::wstring meta;
            auto part = [&meta](const std::wstring& p) { meta += (meta.empty() ? L"" : L" · ") + p; };
            if (!m->version.empty()) part(format(pfe::tr(L"Version %ls"), widen(m->version).c_str()));
            if (!m->author.empty()) part(format(pfe::tr(L"by %ls"), widen(m->author).c_str()));
            mods::ModPackage pkg;
            std::string error;
            const bool open = mods::ModPackage::open(vault_.packagePath(m->id), pkg, error);
            if (open && !pkg.manifest.writtenByField.empty()) part(format(pfe::tr(L"made with %ls"), widen(pkg.manifest.writtenByField).c_str()));
            else if (!m->builtWith.empty()) part(format(pfe::tr(L"made with RuneFoundry %ls"), widen(m->builtWith).c_str()));
            else part(pfe::tr(L"made with RuneFoundry 0.6.2 or earlier"));
            if (m->addedUtc.size() >= 10) part(format(pfe::tr(L"added %ls"), widen(m->addedUtc.substr(0, 10)).c_str()));
            meta_.setText(meta);
            std::wstring about = m->description.empty() ? pfe::tr(L"No description.") : widen(m->description);
            if (!open) about += L"\n\n" + std::wstring(pfe::tr(L"Its package is missing from the backup vault: install the .w2mod again to play it."));
            about_.setText(about);
            if (open) coverPx_ = coverOf(pkg);
            for (const std::string& p : m->providedPaths) {
                const std::string* owner = state_.owner(p);
                fileRows_.emplace_back(p, owner && *owner == m->id);
            }
            filesHead_.setText(format(pfe::tr(L"Files (%d)"), int(fileRows_.size())));
        }
        files_.setCount(int(fileRows_.size()));
        files_.clearSelection();
        files_.setScrollTop(0);
        std::wstring status;
        if (!loadError_.empty()) status = trText(loadError_);
        else {
            const mods::InstalledMod* a = activeMod();
            status = format(pfe::tr(L"Playing: %ls"), a ? widen(a->name).c_str() : pfe::tr(L"Vanilla"));
            status += L" · " + plural(int(state_.applied.size()), L"file replaced", L"files replaced");
            status += L" · " + plural(int(state_.mods.size()), L"mod in the library", L"mods in the library");
            if (running()) status += L" · " + std::wstring(pfe::tr(L"working"));
            if (const std::wstring watch = gameWatchLine(); !watch.empty()) status += L" · " + watch;
        }
        status_.setText(status);
        status_.setTone(loadError_.empty() ? kit::LabelTone::Dim : kit::LabelTone::Bad);
        updateButtons();
        place();
        invalidate();
    }

    void place() {
        const int w = width(), h = height();
        if (w <= 0 || h <= 0) return;
        const int gap = kit::px(12);
        const int rowH = kit::px(kit::kFieldH);
        footer_ = rowH * 2 + gap * 2 + kit::px(8);
        divider_ = kit::px(280);
        list_.setFrame({0, 0, divider_ - gap, h - footer_ - gap});
        const int x = divider_ + gap * 2 / 3 + kit::px(4);
        const int top = 0;
        const bool hasCover = selectedMod() != nullptr;
        const int coverW = hasCover ? kit::px(192) : 0, coverH = hasCover ? kit::px(108) : 0;
        cover_ = hasCover ? draw::Rect{w - coverW, top, w, top + coverH} : draw::Rect{};
        const int textR = hasCover ? cover_.left - gap : w;
        name_.setFrame({x, top, textR, top + kit::px(26)});
        meta_.setFrame({x, top + kit::px(28), textR, top + kit::px(48)});
        int y = top + kit::px(54);
        draw::Rect aboutR{x, y, textR, std::max(y + kit::px(20), top + coverH)};
        // The description: its lines, at most a quarter of the pane, under the cover when it is longer.
        const int maxAbout = std::max(kit::px(40), (h - footer_) / 4);
        aboutR.bottom = std::min(aboutR.top + maxAbout, h - footer_ - kit::px(80));
        about_.setFrame(aboutR);
        y = std::max(aboutR.bottom, top + coverH) + gap;
        filesHead_.setFrame({x, y, w, y + kit::px(22)});
        y += kit::px(24);
        files_.setFrame({x, y, w, std::max(y + kit::px(26), h - footer_ - gap)});
        // The footer: the game folder and where to start, then the state of things.
        int fy = h - footer_ + gap;
        const int headW = kit::px(90);
        gameHead_.setFrame({0, fy, headW, fy + rowH});
        const int changeW = kit::px(96);
        const int startW = kit::px(220);
        const int startL = w - startW;
        startHead_.setFrame({startL - kit::px(70), fy, startL - kit::px(6), fy + rowH});
        start_.setFrame({startL, fy, w, fy + rowH});
        change_.setFrame({startL - kit::px(70) - gap - changeW, fy - kit::px(2), startL - kit::px(70) - gap, fy + rowH + kit::px(2)});
        game_.setFrame({headW, fy, change_.frame().left - gap, fy + rowH});
        fy += rowH + kit::px(8);
        status_.setFrame({0, fy, w, fy + rowH});
    }

    static void chooseGame() {
        const std::string folder = pickFolder();
        if (folder.empty()) return;
        mods::GameFolder g;
        std::string error;
        if (!mods::GameFolder::open(pathOf(folder), g, error)) return message(pfe::tr(L"Game Folder"), trText(error), true);
        setModGame(g.root);
        app().status(format(pfe::tr(L"Chose %ls for mods"), g.root.wstring().c_str()));
        refreshModsWindow();
    }

    kit::Dialog& dialog_;
    kit::ListView list_, files_;
    kit::Label name_, meta_, about_, filesHead_, gameHead_, game_, startHead_, status_;
    kit::Button change_;
    kit::Dropdown start_;
    std::shared_ptr<draw::Bitmap> coverPx_;
    draw::Rect cover_;
    int divider_ = 0, footer_ = 0;
    std::vector<std::pair<std::string, bool>> fileRows_;
    mods::InstallState state_;
    mods::GameFolder game_folder_;
    mods::Vault vault_;
    bool haveGame_ = false;
    std::string gameWhy_, loadError_;

public:
    static void modsAction(int which);
};

// The window while it is open.
struct ModsWindow {
    kit::Dialog dialog;
    std::unique_ptr<ModsPane> pane;
};
std::unique_ptr<ModsWindow>& window() {
    static std::unique_ptr<ModsWindow> w;
    return w;
}

void refreshModsWindow(const std::string& select) {
    if (window() && window()->pane) window()->pane->reload(select);
}

std::shared_ptr<Task> newTask(const ModsPane& p) {
    auto t = std::make_shared<Task>();
    t->game = p.game();
    t->vault = p.vault();
    return t;
}

void ModsPane::modsAction(int which) {
    ModsPane* p = window() ? window()->pane.get() : nullptr;
    if (which == kInstall) {
        const std::string file = openFileDialog({{"Warcraft II mods", "w2mod"}});
        if (!file.empty()) offerModInstall(file);
        return;
    }
    if (!p) return;
    if (which == kVault) {
        std::string url = utf8Of(p->vault().root);
        std::error_code ec;
        if (url.empty() || !fs::is_directory(p->vault().root, ec)) return app().status(pfe::tr(L"Found no backup vault: nothing was installed yet"), 1);
        for (char& ch : url)
            if (ch == '\\') ch = '/';
        openUrl("file:///" + url);
        return;
    }
    if (which == kVerify) {
        auto t = newTask(*p);
        t->kind = Task::Verify;
        return startTask(t, pfe::tr(L"Checking the game files"));
    }
    if (gameRunning())
        return message(pfe::tr(L"Mods"), pfe::tr(L"Warcraft II is running. Close the game first: the files a mod replaces are in use while it runs."));
    const mods::InstalledMod* m = p->selectedMod();
    if (which == kRemove) {
        if (!m) return;
        const std::string id = m->id, name = m->name;
        if (!confirm(pfe::tr(L"Remove from Library"),
                     format(pfe::tr(L"Remove %ls from the library? Its package is deleted from the backup vault; the .w2mod you installed it from is not touched."),
                            widen(name).c_str()),
                     pfe::tr(L"&Remove")))
            return;
        if (m->enabled) {
            // Playing: its files come off first (the game goes back to vanilla), then it leaves the library.
            auto t = newTask(*p);
            t->removeId = id, t->modName = name;
            return startTask(t, pfe::tr(L"Removing the mod"));
        }
        mods::VaultLock lock(2000);
        if (!lock.acquired()) return message(pfe::tr(L"Mods"), trText(mods::VaultLock::kBusyMessage), true);
        mods::Installer inst(p->game(), p->vault());
        std::string error;
        if (!inst.load(error)) return message(pfe::tr(L"Mods"), trText(error), true);
        inst.removeMod(id);
        if (!inst.save(error)) return message(pfe::tr(L"Mods"), trText(error), true);
        p->vault().removePackage(id);
        app().status(format(pfe::tr(L"Removed %ls from the library"), widen(name).c_str()));
        return refreshModsWindow();
    }
    auto t = newTask(*p);
    if (m) t->modId = m->id, t->modName = m->name;
    t->launch = which == kPlay;
    if (t->launch) {
        t->scenario = p->scenario();
        // Named now, before anything starts: the game cannot be watched from here, and Battle.net can stall.
        for (const fs::path& exe : mods::flaggedRunAsAdmin(p->game()))
            app().log(format(pfe::tr(L"Mods: %ls is set to run as an administrator (Properties, Compatibility). PUDForge cannot see a game started that way."),
                             exe.filename().wstring().c_str()),
                      1);
    }
    startTask(t, t->launch ? pfe::tr(L"Starting the game") : m ? pfe::tr(L"Applying the mod") : pfe::tr(L"Restoring the game files"));
}

void closeModsWindow() {
    if (!window()) return;
    // (later: the dialog's own button or close box is under way)
    app().later([] { window().reset(); });
}

}  // namespace

void showModsWindow() {
    if (window()) {
        // Shown already: to the front.
        if (SDL_Window* w = static_cast<ui::kit_sdl::SdlHost*>(app().host)->sdlWindow(window()->dialog)) SDL_RaiseWindow(w);
        return;
    }
    if (!app().main || !app().host) return;
    auto& win = window();
    win = std::make_unique<ModsWindow>();
    win->pane = std::make_unique<ModsPane>(win->dialog);
    kit::Dialog& d = win->dialog;
    d.setContent(*win->pane);
    d.setResizable(true);
    d.setButtons({{pfe::tr(L"&Install a Mod..."), kInstall, false, false, true, 0, true},
                  {pfe::tr(L"&Remove from Library"), kRemove, false, false, true, 0, true},
                  {pfe::tr(L"&Verify Files"), kVerify, false, false, true, 0, true},
                  {pfe::tr(L"Open Backup &Vault"), kVault, false, false, true, 0, true},
                  {pfe::tr(L"&Apply"), kApply, false, false, false, 0, true},
                  {pfe::tr(L"&Play"), kPlay, true, false, false, 0, true},
                  {pfe::tr(L"Close"), kClose, false, true}});
    d.stepped = [](int which) { app().later([which] { ModsPane::modsAction(which); }); };
    d.onHelp = [] { openHelpForDialog(L"Mods"); };
    win->pane->updateButtons();
    const kit::DialogInsets in;
    const draw::Point size{kit::px(980) + kit::px(in.left + in.right), kit::px(560) + kit::px(in.top + in.gap + kit::kButtonH + in.bottom)};
    auto* host = static_cast<ui::kit_sdl::SdlHost*>(app().host);
    if (!host->sdlWindow(*app().main)) {
        // A snapshot has no windows of the system's: the window is shown as a dialog is, so it is in the picture.
        d.run(*app().main, pfe::tr(L"Mods"), size);
        window().reset();
        return;
    }
    host->openWindow(*app().main, d, draw::WindowSpec{draw::WindowKind::Dialog, {0, 0, size.x, size.y}, pfe::tr(L"Mods"), false, true}, closeModsWindow);
    win->pane->focusList();
}

bool offerModInstall(const std::string& utf8Path) {
    const fs::path file = pathOf(utf8Path);
    mods::ModPackage pkg;
    std::string error;
    if (!mods::ModPackage::open(file, pkg, error)) {
        message(pfe::tr(L"Install a Mod"), format(pfe::tr(L"%ls cannot be installed.\n\n%ls"), file.filename().wstring().c_str(), trText(error).c_str()), true);
        return false;
    }
    const mods::ModManifest& m = pkg.manifest;
    std::wstring who = format(pfe::tr(L"version %ls"), widen(m.version).c_str());
    if (!m.author.empty()) who += L", " + format(pfe::tr(L"by %ls"), widen(m.author).c_str());
    const int r = ask(pfe::tr(L"Install a Mod"),
                      format(pfe::tr(L"Add %ls (%ls) to your mods? The game does not change until you press Apply or Play in the Mods window."),
                             widen(m.name).c_str(), who.c_str()),
                      {{pfe::tr(L"&Add"), 1, true}, {pfe::tr(L"Make a &Project from It"), 2}, {pfe::tr(L"Cancel"), 0, false, true}});
    if (r == 2) {
        showImportWizard(utf8Path);
        return true;
    }
    if (r != 1) return false;
    if (running()) {
        message(pfe::tr(L"Install a Mod"), pfe::tr(L"PUDForge is changing the game folder. Try again when it is done."));
        return false;
    }
    mods::GameFolder game;
    std::string why;
    modGame(game, why);  // (the library needs no game; only Apply does)
    mods::VaultLock lock(2000);
    if (!lock.acquired()) {
        message(pfe::tr(L"Install a Mod"), trText(mods::VaultLock::kBusyMessage), true);
        return false;
    }
    mods::Installer inst(game, modVaultInUse());
    std::string id;
    if (!inst.load(error) || !inst.addPackage(file, id, error) || !inst.save(error)) {
        message(pfe::tr(L"Install a Mod"), format(pfe::tr(L"Could not add %ls.\n\n%ls"), widen(m.name).c_str(), trText(error).c_str()), true);
        return false;
    }
    app().status(format(pfe::tr(L"Added %ls to the library"), widen(m.name).c_str()));
    if (window()) refreshModsWindow(id);
    else {
        showModsWindow();
        refreshModsWindow(id);
    }
    return true;
}

namespace {

bool haveModGame() {
    mods::GameFolder g;
    std::string why;
    return modGame(g, why);
}

// Play and Vanilla from the menu: as the window's buttons, with the library's state.
void quickTask(bool vanilla, bool launch) {
    if (gameRunning()) return message(pfe::tr(L"Mods"), pfe::tr(L"Warcraft II is running. Close the game first: the files a mod replaces are in use while it runs."));
    auto t = std::make_shared<Task>();
    std::string why;
    if (!modGame(t->game, why)) return message(pfe::tr(L"Mods"), trText(why), true);
    t->vault = modVaultInUse();
    if (!vanilla) {
        mods::Installer inst(t->game, t->vault);
        std::string error;
        if (inst.load(error))
            if (const mods::InstalledMod* m = inst.activeMod()) t->modId = m->id, t->modName = m->name;
    }
    t->launch = launch;
    startTask(t, launch ? pfe::tr(L"Starting the game") : pfe::tr(L"Restoring the game files"));
}

}  // namespace

void startModTest(const std::filesystem::path& package, const std::string& scenario) {
    if (running()) return app().status(pfe::tr(L"Waited: PUDForge is still busy with the game folder"), 1);
    if (gameRunning()) return message(pfe::tr(L"Save and Test"), pfe::tr(L"Warcraft II is running. Close the game first: the files a mod replaces are in use while it runs."));
    auto t = std::make_shared<Task>();
    std::string why;
    if (!modGame(t->game, why)) return message(pfe::tr(L"Save and Test"), trText(why), true);
    t->vault = modVaultInUse();
    t->addPackage = package;
    t->modName = narrow(package.stem().wstring());
    t->launch = true;
    t->scenario = scenario;
    startTask(t, pfe::tr(L"Starting the game"));
}

namespace {

void addModsCommands() {
    defineCommand("game.mods", "&Mods...", "Game", {}, showModsWindow, [] { return true; });
    defineCommand("game.installMod", "&Install a Mod...", "Game", {}, [] { ModsPane::modsAction(kInstall); }, [] { return !running(); });
    defineCommand("game.play", "&Play", "Game", {}, [] { quickTask(false, true); }, [] { return !running() && haveModGame(); });
    commandWhyNot("game.play", [] { return std::string("Choose the Warcraft II Remastered folder in Game > Mods first"); });
    defineCommand("game.vanilla", "Restore &Vanilla Files", "Game", {}, [] { quickTask(true, false); }, [] { return !running() && haveModGame(); });
    commandWhyNot("game.vanilla", [] { return std::string("Choose the Warcraft II Remastered folder in Game > Mods first"); });
    menuGapBefore("game.play");
    // A .w2mod opened or dropped comes here (project_tab.cpp's openModPath).
    modPackageOpener() = offerModInstall;
}

MoreCommands reg(addModsCommands);

}  // namespace

}  // namespace pfapp

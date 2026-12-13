// The Files workspace (docs/MOD_PROJECTS.md 3.6; RuneFoundry's Files tab; StarDraft's Assets "All files"): every file
// of the game's data and of the project, one row each; "In this mod" for the project's own; Copy and Edit, Replace,
// Reset to Game, Open and Show in Folder; the preview at the right. A change is written at once and is a step of the
// project's history (Undo and Redo in the bar), as RuneFoundry and StarDraft's Data workspace do (DAT-88).

#include <algorithm>
#include <cstdlib>

#include "button.h"
#include "check_box.h"
#include "dialog_kit.h"
#include "dialogs.h"
#include "label.h"
#include "list_view.h"
#include "main_window.h"
#include "mods/mod_package.h"
#include "mods/project_tab.h"
#include "text.h"
#include "text_field.h"
#include "theme.h"
#include "ui_text.h"

namespace pfapp {
namespace fs = std::filesystem;
namespace mods = pfe::mods;
namespace kit = ui::kit;
using draw::Rect;

namespace {

std::wstring trText(const std::string& english) {
    const std::wstring en = widen(english);
    return pfe::tr(en.c_str());
}

std::wstring sizeCell(long long n) {
    if (n < 0) return L"";
    if (n < 1024) return format(L"%d B", int(n));
    if (n < 1024 * 1024) return format(L"%.1f KB", double(n) / 1024.0);
    return format(L"%.1f MB", double(n) / (1024.0 * 1024.0));
}

// (only a change repaints: the buttons are set at each paint)
void enable(kit::Button& b, bool on) {
    if (b.enabled() != on) b.setEnabled(on);
}

void openFileUrl(const fs::path& p) {
    std::string url = utf8Of(p);
    for (char& ch : url)
        if (ch == '\\') ch = '/';
    openUrl((url.rfind('/', 0) == 0 ? "file://" : "file:///") + url);
}

class FilesWorkspace : public draw::View {
public:
    explicit FilesWorkspace(Document& d) : doc_(d) {
        find_.setPlaceholder(pfe::tr(L"Search the files (every word)"));
        find_.onChange = [this] { filter(); };
        onlyMod_.setLabel(pfe::tr(L"In this mod"));
        onlyMod_.setTip(pfe::tr(L"Show only the files the project has its own copy of"));
        onlyMod_.onChange = [this](bool) { filter(); };
        count_.setTone(kit::LabelTone::Dim);
        add(find_, {});
        add(onlyMod_, {});
        add(count_, {});

        list_.setColumns({{pfe::tr(L"File"), 360}, {pfe::tr(L"Kind"), 80}, {pfe::tr(L"Size"), 80, kit::ColAlign::Right}, {pfe::tr(L"In this mod"), 110}});
        list_.cell = [this](int i, size_t k) { return cell(i, k); };
        list_.onSelect = [this] { selected(); };
        list_.onActivate = [this](int) { app().later([this] { openFile(); }); };
        list_.setEmptyHint(pfe::tr(L"None"));
        add(list_, {});

        struct B {
            kit::Button* b;
            const wchar_t* text;
            const wchar_t* tip;
            void (FilesWorkspace::*run)();
        };
        const B bs[] = {
            {&copy_, L"Copy and Edit", L"Put the game's own copy of the file in the project, to change it there", &FilesWorkspace::copyAndEdit},
            {&replace_, L"Replace...", L"Put a file of yours in the project in place of this one", &FilesWorkspace::replaceFile},
            {&reset_, L"Reset to Game", L"Remove the project's copy, so the mod leaves the game's own file", &FilesWorkspace::resetFile},
            {&open_, L"Open", L"Open the file: a map in a map tab, anything else in the program your computer uses for it", &FilesWorkspace::openFile},
            {&folder_, L"Show in Folder", L"Show the file in the file manager", &FilesWorkspace::showInFolder},
            {&undo_, L"Undo", L"Take back the last change to the project's files", &FilesWorkspace::undo},
            {&redo_, L"Redo", L"Make the change that was taken back again", &FilesWorkspace::redo},
        };
        for (const B& b : bs) {
            b.b->setText(pfe::tr(b.text));
            b.b->setTip(pfe::tr(b.tip));
            const auto run = b.run;
            b.b->onClick = [this, run] { app().later([this, run] { (this->*run)(); }); };
            add(*b.b, {});
        }
        preview_ = makeFilePreview(d);
        add(*preview_, {});
        reread();
        // A snapshot can start on a file (the headless checks of the preview).
        if (const char* at = app().settingsOff ? std::getenv("PUDFORGE_FILES_SELECT") : nullptr) {
            find_.setText(widen(at));
            filter();
            if (!shown_.empty()) list_.selectOnly(0), selected();
        }
    }

    void resized() override { place(); }

    void paint(draw::Canvas&) override { enableButtons(); }

private:
    mods::ModProject& project() { return doc_.project->project; }

    const mods::ProjectFile* current() const {
        const int i = list_.cursor();
        return list_.isSelected(i) && i >= 0 && i < int(shown_.size()) ? &shown_[size_t(i)] : nullptr;
    }

    std::wstring cell(int i, size_t k) const {
        if (i < 0 || i >= int(shown_.size())) return {};
        const mods::ProjectFile& f = shown_[size_t(i)];
        switch (k) {
        case 0: return widen(f.path);
        case 1: return trText(mods::fileKindOf(f.path));
        case 2: return sizeCell(f.inMod ? f.modSize : f.gameSize);
        default: return !f.inMod ? std::wstring() : f.inGame ? std::wstring(pfe::tr(L"Changed")) : std::wstring(pfe::tr(L"New"));
        }
    }

    // The rows again from the disk (after a change, an undo).
    void reread() {
        const fs::path root = remasteredRoot();
        rows_ = mods::listProjectFiles(project(), root.empty() ? fs::path() : mods::gameDataFolder(root));
        filter();
    }

    void filter() {
        const std::string keep = current() ? current()->path : std::string();
        shown_ = mods::filterProjectFiles(rows_, narrow(find_.text()), onlyMod_.on());
        list_.setCount(int(shown_.size()));
        int at = -1;
        for (size_t i = 0; i < shown_.size() && !keep.empty(); ++i)
            if (shown_[i].path == keep) at = int(i);
        if (at >= 0) list_.selectOnly(at), list_.ensureVisible(at);
        else list_.clearSelection();
        int mine = 0;
        for (const auto& r : rows_) mine += r.inMod;
        count_.setText(format(pfe::tr(L"%ls, %d in this mod"), plural(int(shown_.size()), L"file", L"files").c_str(), mine));
        selected();
    }

    void selected() {
        const mods::ProjectFile* f = current();
        const std::string path = f ? f->path : std::string();
        if (path != previewOf_) previewOf_ = path, showFilePreview(*preview_, path);
        invalidate();
    }

    void enableButtons() {
        const mods::ProjectFile* f = current();
        enable(copy_, f && f->inGame && !f->inMod);
        enable(replace_, f != nullptr);
        enable(reset_, f && f->inMod);
        enable(open_, f != nullptr);
        enable(folder_, f != nullptr);
        const ProjectTab& t = *doc_.project;
        enable(undo_, t.history->canUndo());
        enable(redo_, t.history->canRedo());
        undo_.setTip(t.history->canUndo() ? format(pfe::tr(L"Undo %ls"), widen(t.history->undoName()).c_str()) : std::wstring(pfe::tr(L"Nothing to undo")));
        redo_.setTip(t.history->canRedo() ? format(pfe::tr(L"Redo %ls"), widen(t.history->redoName()).c_str()) : std::wstring(pfe::tr(L"Nothing to redo")));
    }

    // A change to the project's files, as one step of its history.
    void change(const std::string& name, const std::string& path, const std::function<bool(std::string&)>& run, const std::wstring& done) {
        ProjectTab& t = *doc_.project;
        std::string error;
        const bool ok = t.history->record(t.project, name, {path}, [&] { return run(error); });
        if (!ok && !error.empty()) {
            app().status(format(pfe::tr(L"Could not change %ls: %ls"), widen(path).c_str(), trText(error).c_str()), 2);
            return;
        }
        app().status(done);
        previewOf_.clear();
        reread();
    }

    void copyAndEdit() {
        const mods::ProjectFile* f = current();
        if (!f) return;
        const std::string path = f->path;
        const fs::path root = remasteredRoot();
        change("Copy and Edit " + path, path, [&](std::string& error) { return project().seedFromGame(path, root, modVault(), error); },
               format(pfe::tr(L"Copied %ls into the project"), widen(path).c_str()));
    }

    void replaceFile() {
        const mods::ProjectFile* f = current();
        if (!f) return;
        const std::string path = f->path;
        const std::string file = openFileDialog({{"All files", "*"}});
        if (file.empty()) return;
        change("Replace " + path, path, [&](std::string& error) { return project().importOverride(path, pathOf(file), error); },
               format(pfe::tr(L"Replaced %ls"), widen(path).c_str()));
    }

    void resetFile() {
        const mods::ProjectFile* f = current();
        if (!f || !f->inMod) return;
        const std::string path = f->path;
        const std::wstring question = f->inGame ? format(pfe::tr(L"Reset %ls to the game's own file? The project's copy is removed. Undo brings it back."), widen(path).c_str())
                                                : format(pfe::tr(L"Remove %ls from the project? The game has no file of that name. Undo brings it back."), widen(path).c_str());
        if (!confirm(pfe::tr(L"Reset to Game"), question, f->inGame ? pfe::tr(L"&Reset") : pfe::tr(L"&Remove"))) return;
        change("Reset " + path, path, [&](std::string& error) { return project().removeOverride(path, error); },
               format(pfe::tr(L"Reset %ls to the game's own file"), widen(path).c_str()));
    }

    fs::path sourceOf(const mods::ProjectFile& f) {
        const fs::path root = remasteredRoot();
        return mods::previewSource(project(), root.empty() ? fs::path() : mods::gameDataFolder(root), modVault(), f.path);
    }

    void openFile() {
        const mods::ProjectFile* f = current();
        if (!f) return;
        const fs::path source = sourceOf(*f);
        if (source.empty()) return;
        if (mods::fileKindOf(f->path) == "Map") {
            // The project's own map opens in place (a save writes the project's copy); the game's own is a copy that
            // is never saved over (Copy and Edit first to keep changes in the project).
            if (f->inMod) {
                app().openPath(utf8Of(source));
                return;
            }
            std::vector<uint8_t> bytes;
            if (mods::readWholeFile(source, bytes)) app().openBytes(bytes, utf8Of(source.filename()));
            return;
        }
        openFileUrl(source);
    }

    void showInFolder() {
        const mods::ProjectFile* f = current();
        if (!f) return;
        const fs::path source = sourceOf(*f);
        if (!source.empty()) openFileUrl(source.parent_path());
    }

    void undo() { step(false); }
    void redo() { step(true); }
    void step(bool redo) {
        ProjectTab& t = *doc_.project;
        const std::string name = redo ? t.history->redoName() : t.history->undoName();
        if (name.empty()) return;
        std::string error;
        if (!(redo ? t.history->redo(t.project, error) : t.history->undo(t.project, error))) {
            app().status(format(pfe::tr(L"Could not undo %ls: %ls"), widen(name).c_str(), trText(error).c_str()), 2);
            return;
        }
        app().status(format(redo ? pfe::tr(L"Redid %ls") : pfe::tr(L"Undid %ls"), widen(name).c_str()));
        previewOf_.clear();
        reread();
    }

    void place() {
        const int W = width(), H = height(), fh = kit::px(kit::kFieldH), bh = kit::px(kit::kButtonH), gap = kit::px(kit::kButtonGap);
        const int previewW = std::clamp(W * 2 / 5, kit::px(260), kit::px(560));
        const int listR = W - previewW - kit::px(12);
        find_.setFrame({0, 0, std::min(listR, kit::px(360)), fh});
        onlyMod_.setFrame({std::min(listR, kit::px(360)) + kit::px(16), 0, std::min(listR, kit::px(360)) + kit::px(140), fh});
        count_.setFrame({std::min(listR, kit::px(360)) + kit::px(150), 0, listR, fh});
        int x = 0;
        const int y = fh + kit::px(10);
        for (kit::Button* b : {&copy_, &replace_, &reset_, &open_, &folder_, &undo_, &redo_}) {
            const int bw = std::max(kit::px(kit::kButtonMinW), kit::px(int(b->text().size()) * 7 + 24));
            b->setFrame({x, y, x + bw, y + bh});
            x += bw + gap;
            if (b == &folder_) x += kit::px(12);
        }
        list_.setFrame({0, y + bh + kit::px(10), listR, H});
        preview_->setFrame({W - previewW, 0, W, H});
    }

    Document& doc_;
    std::vector<mods::ProjectFile> rows_, shown_;
    std::string previewOf_;
    kit::TextField find_;
    kit::CheckBox onlyMod_;
    kit::Label count_;
    kit::ListView list_;
    kit::Button copy_, replace_, reset_, open_, folder_, undo_, redo_;
    std::unique_ptr<draw::View> preview_;
};

}  // namespace

std::unique_ptr<draw::View> makeFilesWorkspace(Document& d) { return std::make_unique<FilesWorkspace>(d); }

}  // namespace pfapp

// The Sprites workspace of a mod project (docs/MOD_PROJECTS.md 3.6; RuneFoundry's Sprites tab; StarDraft's AST-*):
// every unit's and building's frames in the HD sheets (Art/hd/sprites.json), shown as the grid Export Art writes for
// the era chosen. Export Art writes that grid and its frames.json to a folder to draw in; Import Art reads the folder
// back into every era that draws the sprite; the restore button puts the game's frames back. Each import or restore is
// written at once and is one step of the project's history (art_edits.h).

#include <algorithm>
#include <set>

#include "dialogs.h"
#include "dropdown.h"
#include "label.h"
#include "list_view.h"
#include "mods/mod_workspaces.h"
#include "text.h"
#include "text_field.h"
#include "theme.h"
#include "ui_icons.h"
#include "ui_text.h"

namespace pfapp {
namespace mods = pfe::mods;
namespace kit = ui::kit;

namespace {

std::string lowerOf(std::string s) {
    for (char& ch : s) ch = char(ch >= 'A' && ch <= 'Z' ? ch - 'A' + 'a' : ch);
    return s;
}

class SpritesWorkspace : public draw::View {
public:
    explicit SpritesWorkspace(Document& d) : doc_(d) {
        find_.setPlaceholder(pfe::tr(L"Search the sprites"));
        find_.onChange = [this] { filter(); };
        add(find_, {});
        era_.setTip(pfe::tr(L"The era whose sheet shows: each draws the sprite its own way"));
        era_.onChange = [this](int) { showSprite(); };
        add(era_, {});
        list_.setColumns({{pfe::tr(L"Sprite"), 260}, {pfe::tr(L"Sheet"), 140}});
        list_.cell = [this](int i, size_t k) { return cell(i, k); };
        list_.onSelect = [this] { showSprite(); };
        list_.setEmptyHint(pfe::tr(L"None"));
        add(list_, {});
        workspaceButton(*this, export_, int(UiIcon::ExportImage), L"Export the sprite's frames to a folder as one picture to draw in", [this] { exportArt(); });
        workspaceButton(*this, import_, int(UiIcon::Open), L"Import a folder that Export Art made, into every era that draws the sprite", [this] { importArt(); });
        workspaceButton(*this, restore_, int(UiIcon::Undo), L"Put the game's own frames back", [this] { restore(); });
        head_.setFont(draw::FontDesc{draw::Face::Ui, kit::px(15), true});
        add(head_, {});
        info_.setTone(kit::LabelTone::Dim);
        add(info_, {});
        none_.setWrap(true);
        none_.setTone(kit::LabelTone::Dim);
        add(none_, {});
        load();
    }

    void resized() override {
        const int W = width(), H = height(), fh = kit::px(kit::kFieldH), ib = kit::px(kit::IconButton::preferredSize()), g = kit::px(12);
        const int lw = std::min(kit::px(440), W / 2);
        find_.setFrame({0, 0, lw, fh});
        list_.setFrame({0, fh + kit::px(8), lw, H});
        int x = lw + g;
        era_.setFrame({x, 0, x + kit::px(160), fh});
        x += kit::px(172);
        for (kit::IconButton* b : {&export_, &import_, &restore_}) {
            b->setFrame({x, 0, x + ib, ib});
            x += ib + kit::px(4);
        }
        head_.setFrame({lw + g, ib + kit::px(10), W, ib + kit::px(38)});
        info_.setFrame({lw + g, ib + kit::px(40), W, ib + kit::px(64)});
        previewTop_ = ib + kit::px(72);
        none_.setFrame({0, 0, W, kit::px(80)});
    }

    void paint(draw::Canvas& c) override {
        if (doc_.project->revision != seen_ && !reloading_) {
            reloading_ = true;
            app().later([this] {
                reloading_ = false;
                load();
            });
        }
        const mods::SpriteEntry* s = current();
        enableButton(export_, s != nullptr);
        enableButton(import_, s != nullptr);
        enableButton(restore_, s && changed_.count(s->path) > 0);
        if (grid_.width() > 0) {
            const draw::Rect box{list_.frame().right + kit::px(12), previewTop_, width(), height()};
            c.frame(box, kit::theme().border);
            paintFitted(c, grid_, {box.left + 4, box.top + 4, box.right - 4, box.bottom - 4});
        }
    }

private:
    const mods::SpriteEntry* current() const {
        const int i = list_.cursor();
        return list_.isSelected(i) && i >= 0 && i < int(shown_.size()) ? &all_[size_t(shown_[size_t(i)])] : nullptr;
    }

    std::wstring cell(int i, size_t k) const {
        if (i < 0 || i >= int(shown_.size())) return {};
        const mods::SpriteEntry& e = all_[size_t(shown_[size_t(i)])];
        if (k == 1) return widen(e.group);
        return trEnglish(e.label) + (changed_.count(e.path) ? std::wstring(L"  ●") : std::wstring());
    }

    void load() {
        seen_ = doc_.project->revision;
        const mods::GameFiles game = projectGameFiles();
        const std::string keep = current() ? current()->path : std::string();
        all_ = mods::listSprites(doc_.project->project, game);
        eras_ = mods::spriteEras(doc_.project->project, game);
        std::vector<kit::DropdownItem> items;
        for (const std::string& e : eras_) items.push_back({widen(e)});
        const int era = era_.value();
        era_.setItems(items);
        era_.setValue(eras_.empty() ? -1 : std::clamp(era, 0, int(eras_.size()) - 1));
        // Only the sprites whose sheets the project has its own copy of can differ from the game's.
        changed_.clear();
        std::vector<std::string> own;
        for (const std::string& p : doc_.project->project.enumerateOverrides())
            if (lowerOf(p).rfind("art/hd/", 0) == 0) own.push_back(lowerOf(p));
        if (!own.empty())
            for (const mods::SpriteEntry& e : all_) {
                const std::string group = lowerOf(e.group);
                const bool mine = std::any_of(own.begin(), own.end(), [&](const std::string& p) {
                    return p.find(group) != std::string::npos || p == lowerOf(PF_W2R_SPRITE_INDEX_PATH);
                });
                if (mine && mods::spriteChanged(doc_.project->project, game, e)) changed_.insert(e.path);
            }
        const bool ok = !all_.empty();
        for (draw::View* v : std::initializer_list<draw::View*>{&find_, &era_, &list_, &export_, &import_, &restore_, &head_, &info_}) v->setVisible(ok);
        none_.setVisible(!ok);
        none_.setText(pfe::tr(L"Art/hd/sprites.json cannot be read. Select Warcraft II Remastered (Tools > Warcraft II Data): the project starts from its files."));
        filter(keep);
    }

    void filter(const std::string& keep = {}) {
        const std::string want = keep.empty() && current() ? current()->path : keep;
        std::wstring words = find_.text();
        for (wchar_t& ch : words) ch = wchar_t(towlower(ch));
        shown_.clear();
        for (size_t i = 0; i < all_.size(); ++i) {
            std::wstring hay = trEnglish(all_[i].label) + L" " + widen(all_[i].path) + L" " + widen(all_[i].group);
            for (wchar_t& ch : hay) ch = wchar_t(towlower(ch));
            if (words.empty() || hay.find(words) != std::wstring::npos) shown_.push_back(int(i));
        }
        list_.setCount(int(shown_.size()));
        int at = shown_.empty() ? -1 : 0;
        for (size_t i = 0; i < shown_.size(); ++i)
            if (all_[size_t(shown_[i])].path == want) at = int(i);
        if (at >= 0) list_.selectOnly(at), list_.ensureVisible(at);
        else list_.clearSelection();
        showSprite();
    }

    void showSprite() {
        const mods::SpriteEntry* s = current();
        grid_ = draw::Bitmap();
        if (!s) {
            head_.setText(L"");
            info_.setText(L"");
            invalidate();
            return;
        }
        head_.setText(trEnglish(s->label));
        const std::string era = era_.value() >= 0 && era_.value() < int(eras_.size()) ? eras_[size_t(era_.value())] : std::string();
        mods::RgbaPicture p;
        int frames = 0;
        if (!era.empty() && mods::spriteGrid(doc_.project->project, projectGameFiles(), *s, era, p, frames)) {
            toBitmap(p, grid_);
            info_.setText(format(pfe::tr(L"%ls in %ls"), plural(frames, L"frame", L"frames").c_str(), widen(era).c_str()) +
                          (changed_.count(s->path) ? std::wstring(L"; ") + pfe::tr(L"changed in this project") : std::wstring()));
        } else {
            info_.setText(format(pfe::tr(L"No art in %ls"), widen(era).c_str()));
        }
        invalidate();
    }

    std::string era() const { return era_.value() >= 0 && era_.value() < int(eras_.size()) ? eras_[size_t(era_.value())] : std::string(); }

    void exportArt() {
        const mods::SpriteEntry* s = current();
        if (!s) return;
        const std::string folder = pickFolder();
        if (folder.empty()) return;
        std::string written, error;
        if (!mods::exportSprite(doc_.project->project, projectGameFiles(), *s, era(), pathOf(folder), written, error))
            return app().status(format(pfe::tr(L"Could not export %ls: %ls"), trEnglish(s->label).c_str(), trEnglish(error).c_str()), 2);
        app().status(format(pfe::tr(L"Exported %ls to %ls: %ls"), trEnglish(s->label).c_str(), widen(folder).c_str(), trEnglish(written).c_str()));
    }

    void importArt() {
        const mods::SpriteEntry* s = current();
        if (!s) return;
        const std::string folder = pickFolder();
        if (folder.empty()) return;
        std::vector<mods::ArtWrite> writes;
        std::vector<std::string> report;
        std::string error;
        if (!mods::importSprite(doc_.project->project, projectGameFiles(), *s, pathOf(folder), writes, report, error))
            return app().status(format(pfe::tr(L"Could not import %ls: %ls"), trEnglish(s->label).c_str(), trEnglish(error).c_str()), 2);
        std::wstring eras;
        for (const std::string& r : report) eras += (eras.empty() ? L"" : L"; ") + trEnglish(r);
        if (projectArtChange(doc_, "Import " + s->label, writes, format(pfe::tr(L"Imported %ls: %ls"), trEnglish(s->label).c_str(), eras.c_str()))) load();
    }

    void restore() {
        const mods::SpriteEntry* s = current();
        if (!s) return;
        std::vector<mods::ArtWrite> writes;
        std::string error;
        if (!mods::restoreSprite(doc_.project->project, projectGameFiles(), *s, writes, error)) return app().status(trEnglish(error), 1);
        if (projectArtChange(doc_, "Restore " + s->label, writes, format(pfe::tr(L"Put the game's frames back in %ls"), trEnglish(s->label).c_str()))) load();
    }

    Document& doc_;
    std::vector<mods::SpriteEntry> all_;
    std::vector<int> shown_;
    std::vector<std::string> eras_;
    std::set<std::string> changed_;
    draw::Bitmap grid_;
    int seen_ = 0, previewTop_ = 0;
    bool reloading_ = false;
    kit::TextField find_;
    kit::Dropdown era_;
    kit::ListView list_;
    kit::IconButton export_, import_, restore_;
    kit::Label head_, info_, none_;
};

}  // namespace

std::unique_ptr<draw::View> makeSpritesWorkspace(Document& d) { return std::make_unique<SpritesWorkspace>(d); }

}  // namespace pfapp

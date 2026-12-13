// The Media workspace of a mod project (docs/MOD_PROJECTS.md 3.6; RuneFoundry's Media tab; StarDraft's AST-*): the
// game's own pictures, movies, music and sound cues, one row each; the picture shown, a sound played; Replace puts a
// file of yours in its place (a picture scaled to the game's size, a sound checked to be the plain PCM WAV the game
// plays) and the restore button puts the game's back. Each is written at once and is one step of the project's
// history.

#include <algorithm>

#include "dialogs.h"
#include "label.h"
#include "list_view.h"
#include "mods/mod_workspaces.h"
#include "sound.h"
#include "text.h"
#include "theme.h"
#include "ui_icons.h"
#include "ui_text.h"

namespace pfapp {
namespace mods = pfe::mods;
namespace kit = ui::kit;

namespace {

const wchar_t* kindLabel(mods::MediaKind k) {
    switch (k) {
    case mods::MediaKind::Picture: return L"Picture";
    case mods::MediaKind::Movie: return L"Movie";
    case mods::MediaKind::Music: return L"Music";
    case mods::MediaKind::Sound: return L"Sound";
    }
    return L"";
}

class MediaWorkspace : public draw::View {
public:
    explicit MediaWorkspace(Document& d) : doc_(d), items_(mods::listMedia()) {
        list_.setColumns({{pfe::tr(L"Name"), 260}, {pfe::tr(L"Kind"), 70}, {pfe::tr(L"Part of"), 130}, {pfe::tr(L"In this mod"), 90}});
        list_.setCount(int(items_.size()));
        list_.cell = [this](int i, size_t k) { return cell(i, k); };
        list_.onSelect = [this] { showItem(); };
        list_.onActivate = [this](int) { app().later([this] { play(); }); };
        list_.setEmptyHint(pfe::tr(L"None"));
        add(list_, {});
        workspaceButton(*this, play_, int(UiIcon::Play), L"Play the sound", [this] { play(); });
        workspaceButton(*this, stop_, int(UiIcon::Stop), L"Stop the sound", [] { stopWav(); });
        workspaceButton(*this, replace_, int(UiIcon::Open), L"Put a file of yours in the project in place of this one", [this] { replace(); });
        workspaceButton(*this, restore_, int(UiIcon::Undo), L"Put the game's own file back", [this] { restore(); });
        head_.setFont(draw::FontDesc{draw::Face::Ui, kit::px(15), true});
        add(head_, {});
        info_.setWrap(true);
        info_.setTone(kit::LabelTone::Dim);
        add(info_, {});
        if (!items_.empty()) list_.selectOnly(0);
        seen_ = doc_.project->revision;
        showItem();
    }

    void resized() override {
        const int W = width(), H = height(), ib = kit::px(kit::IconButton::preferredSize()), g = kit::px(12);
        const int lw = std::min(kit::px(580), W * 11 / 20);
        list_.setFrame({0, 0, lw, H});
        int x = lw + g;
        for (kit::IconButton* b : {&play_, &stop_, &replace_, &restore_}) {
            b->setFrame({x, 0, x + ib, ib});
            x += ib + kit::px(4);
            if (b == &stop_) x += kit::px(10);
        }
        head_.setFrame({lw + g, ib + kit::px(10), W, ib + kit::px(38)});
        info_.setFrame({lw + g, ib + kit::px(40), W, ib + kit::px(110)});
        previewTop_ = ib + kit::px(116);
    }

    void paint(draw::Canvas& c) override {
        if (doc_.project->revision != seen_) {
            seen_ = doc_.project->revision;
            app().later([this] {
                list_.invalidate();
                showItem();
            });
        }
        const mods::MediaItem* m = current();
        const bool sound = m && (m->kind == mods::MediaKind::Music || m->kind == mods::MediaKind::Sound);
        enableButton(play_, sound && !soundsSilent());
        enableButton(stop_, sound && wavPlaying());
        enableButton(replace_, m != nullptr);
        enableButton(restore_, m && mods::mediaChanged(doc_.project->project, *m));
        if (picture_.width() > 0) {
            const draw::Rect box{list_.frame().right + kit::px(12), previewTop_, width(), height()};
            c.frame(box, kit::theme().border);
            paintFitted(c, picture_, {box.left + 4, box.top + 4, box.right - 4, box.bottom - 4});
        }
    }

private:
    const mods::MediaItem* current() const {
        const int i = list_.cursor();
        return list_.isSelected(i) && i >= 0 && i < int(items_.size()) ? &items_[size_t(i)] : nullptr;
    }

    std::wstring cell(int i, size_t k) const {
        if (i < 0 || i >= int(items_.size())) return {};
        const mods::MediaItem& m = items_[size_t(i)];
        switch (k) {
        case 0: return trEnglish(m.label);
        case 1: return pfe::tr(kindLabel(m.kind));
        case 2: return trEnglish(m.group);
        default: return mods::mediaChanged(doc_.project->project, m) ? std::wstring(pfe::tr(L"Changed")) : std::wstring();
        }
    }

    void showItem() {
        const mods::MediaItem* m = current();
        picture_ = draw::Bitmap();
        if (!m) {
            head_.setText(L"");
            info_.setText(L"");
            invalidate();
            return;
        }
        head_.setText(trEnglish(m->label));
        std::wstring info = widen(m->path);
        if (!m->note.empty()) info += L"\n" + trEnglish(m->note);
        switch (m->kind) {
        case mods::MediaKind::Picture: {
            mods::RgbaPicture p;
            if (mods::mediaPicture(doc_.project->project, projectGameFiles(), *m, p)) {
                toBitmap(p, picture_);
                info += L"\n" + format(pfe::tr(L"%d x %d pixels: a picture of yours is scaled to this size"), p.width, p.height);
            }
            break;
        }
        case mods::MediaKind::Movie: info += L"\n" + std::wstring(pfe::tr(L"A WebM movie: Replace takes another .webm file")); break;
        default: info += L"\n" + std::wstring(pfe::tr(L"A PCM WAV sound: Replace takes another plain WAV file")); break;
        }
        if (mods::mediaChanged(doc_.project->project, *m)) info += L"\n" + std::wstring(pfe::tr(L"Changed in this project"));
        info_.setText(info);
        invalidate();
    }

    void play() {
        const mods::MediaItem* m = current();
        if (!m || (m->kind != mods::MediaKind::Music && m->kind != mods::MediaKind::Sound)) return;
        std::string bytes;
        if (!mods::readProjectOrStock(doc_.project->project, projectGameFiles(), m->path, bytes))
            return app().status(format(pfe::tr(L"Could not read %ls"), widen(m->path).c_str()), 2);
        if (!playWavBytes(bytes)) return app().status(format(pfe::tr(L"Could not play %ls"), widen(m->path).c_str()), 1);
        app().status(format(pfe::tr(L"Started playing %ls"), trEnglish(m->label).c_str()));
    }

    void replace() {
        const mods::MediaItem* m = current();
        if (!m) return;
        std::vector<FileFilter> filters;
        switch (m->kind) {
        case mods::MediaKind::Picture: filters = {{"PNG images (*.png)", "png;PNG"}}; break;
        case mods::MediaKind::Movie: filters = {{"WebM movies (*.webm)", "webm;WEBM"}}; break;
        default: filters = {{"WAV sounds (*.wav)", "wav;WAV"}}; break;
        }
        const std::string file = openFileDialog(filters);
        if (file.empty()) return;
        std::vector<mods::ArtWrite> writes;
        std::string error;
        stopWav();
        if (!mods::mediaReplace(doc_.project->project, projectGameFiles(), *m, pathOf(file), writes, error))
            return app().status(format(pfe::tr(L"Could not replace %ls: %ls"), trEnglish(m->label).c_str(), trEnglish(error).c_str()), 1);
        // Written as is: a file of the person's is not the game's even when it says the same.
        const std::string path = m->path;
        const std::string bytes = writes.empty() ? std::string() : writes.front().bytes;
        projectChange(doc_, "Replace " + m->label, {path}, [&](std::string& e) { return doc_.project->project.writeOverride(path, bytes, e); },
                      format(pfe::tr(L"Replaced %ls"), trEnglish(m->label).c_str()));
        showItem();
    }

    void restore() {
        const mods::MediaItem* m = current();
        if (!m || !mods::mediaChanged(doc_.project->project, *m)) return;
        stopWav();
        const std::string path = m->path;
        projectChange(doc_, "Reset " + m->label, {path}, [&](std::string& e) { return doc_.project->project.removeOverride(path, e); },
                      format(pfe::tr(L"Put the game's %ls back"), trEnglish(m->label).c_str()));
        showItem();
    }

    Document& doc_;
    std::vector<mods::MediaItem> items_;
    draw::Bitmap picture_;
    int seen_ = 0, previewTop_ = 0;
    kit::ListView list_;
    kit::IconButton play_, stop_, replace_, restore_;
    kit::Label head_, info_;
};

}  // namespace

std::unique_ptr<draw::View> makeMediaWorkspace(Document& d) { return std::make_unique<MediaWorkspace>(d); }

}  // namespace pfapp

// The Icons workspace of a mod project (docs/MOD_PROJECTS.md 3.6; RuneFoundry's Icons tab; StarDraft's AST-*): every
// portrait and command button of the HD sheets (Art/hd/HUD/Portrait-face and its team-colour mask), shown in the
// tileset chosen; give an icon another icon's art, draw a new picture or team colour, export it, or put it back.
// Each action is written at once and is one step of the project's history (art_edits.h).

#include <algorithm>
#include <map>
#include <set>

#include "dialog_kit.h"
#include "dialogs.h"
#include "dropdown.h"
#include "file_write.h"
#include "label.h"
#include "list_view.h"
#include "mods/mod_workspaces.h"
#include "text.h"
#include "theme.h"
#include "ui_icons.h"
#include "ui_text.h"

namespace pfapp {
namespace mods = pfe::mods;
namespace kit = ui::kit;
namespace fs = std::filesystem;

namespace {

const wchar_t* tilesetLabel(int t) {
    static const wchar_t* names[] = {L"Forest", L"Winter", L"Swamp", L"Swamp (expansion)"};
    return t >= 0 && t < 4 ? names[t] : L"?";
}

class IconsWorkspace : public draw::View {
public:
    explicit IconsWorkspace(Document& d) : doc_(d) {
        std::vector<kit::DropdownItem> ts;
        for (int t = 0; t < pf_w2r_icon_tileset_count(); ++t) ts.push_back({pfe::tr(tilesetLabel(t))});
        tileset_.setItems(ts);
        tileset_.setValue(0);
        tileset_.setTip(pfe::tr(L"The tileset whose icons show: each has its own drawing of most of them"));
        tileset_.onChange = [this](int) {
            pictures_.clear();
            list_.invalidate();
            showIcon();
        };
        add(tileset_, {});
        count_.setTone(kit::LabelTone::Dim);
        add(count_, {});

        list_.setRowHeight(44);
        list_.label = [this](int i) { return rowName(i); };
        list_.paintRow = [this](draw::Canvas& c, int i, draw::Rect r, kit::RowState s) { paintRow(c, i, r, s); };
        list_.onSelect = [this] { showIcon(); };
        list_.setEmptyHint(pfe::tr(L"None"));
        add(list_, {});

        workspaceButton(*this, useArt_, int(UiIcon::Replace), L"Give this icon the art of another icon", [this] { useArt(); });
        workspaceButton(*this, picture_, int(UiIcon::Open), L"Draw a picture of yours in this icon (a PNG, scaled to fit)", [this] { replace(false); });
        workspaceButton(*this, team_, int(UiIcon::Palette), L"Draw a team-colour mask of yours in this icon (a PNG)", [this] { replace(true); });
        workspaceButton(*this, export_, int(UiIcon::ExportImage), L"Save this icon's picture as a PNG", [this] { exportPicture(); });
        workspaceButton(*this, restore_, int(UiIcon::Undo), L"Put the game's own art back in this icon", [this] { restore(); });
        head_.setFont(draw::FontDesc{draw::Face::Ui, kit::px(15), true});
        add(head_, {});
        info_.setWrap(true);
        info_.setTone(kit::LabelTone::Dim);
        add(info_, {});
        none_.setWrap(true);
        none_.setTone(kit::LabelTone::Dim);
        add(none_, {});
        load();
    }

    void resized() override {
        const int W = width(), H = height(), fh = kit::px(kit::kFieldH), ib = kit::px(kit::IconButton::preferredSize()), g = kit::px(12);
        const int lw = std::min(kit::px(360), W / 2);
        tileset_.setFrame({0, 0, kit::px(200), fh});
        count_.setFrame({kit::px(212), 0, lw, fh});
        list_.setFrame({0, fh + kit::px(8), lw, H});
        int x = lw + g;
        for (kit::IconButton* b : {&useArt_, &picture_, &team_, &export_, &restore_}) {
            b->setFrame({x, 0, x + ib, ib});
            x += ib + kit::px(4);
            if (b == &team_) x += kit::px(10);
        }
        head_.setFrame({lw + g, ib + kit::px(10), W, ib + kit::px(38)});
        previewTop_ = ib + kit::px(44);
        info_.setFrame({lw + g, H - kit::px(90), W, H});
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
        const int at = current();
        enableButton(useArt_, at >= 0);
        enableButton(picture_, at >= 0);
        enableButton(team_, at >= 0);
        enableButton(export_, at >= 0);
        enableButton(restore_, at >= 0 && changed_.count(ids_[size_t(at)]) > 0);
        if (at < 0) return;
        // The face and its team colour, side by side, as large as fits.
        const kit::Theme& t = kit::theme();
        const int x0 = list_.frame().right + kit::px(12), W = width(), bottom = info_.frame().top - kit::px(8);
        const int half = (W - x0 - kit::px(12)) / 2;
        const draw::Rect face{x0, previewTop_, x0 + half, bottom}, mask{x0 + half + kit::px(12), previewTop_, W, bottom};
        for (const draw::Rect& r : {face, mask}) c.frame(r, t.border);
        if (big_.width() > 0) paintFitted(c, big_, {face.left + 4, face.top + 4, face.right - 4, face.bottom - 4});
        if (bigMask_.width() > 0) paintFitted(c, bigMask_, {mask.left + 4, mask.top + 4, mask.right - 4, mask.bottom - 4});
        c.text({face.left, face.bottom - kit::px(22), face.right, face.bottom}, pfe::tr(L"Picture"), t.dim, draw::kMiddle | draw::kCenter);
        c.text({mask.left, mask.bottom - kit::px(22), mask.right, mask.bottom}, pfe::tr(L"Team colour"), t.dim, draw::kMiddle | draw::kCenter);
    }

private:
    int current() const {
        const int i = list_.cursor();
        return list_.isSelected(i) && i >= 0 && i < int(ids_.size()) ? i : -1;
    }

    void load() {
        seen_ = doc_.project->revision;
        const mods::GameFiles game = projectGameFiles();
        std::string error;
        const bool ok = sheets_.load(doc_.project->project, game, error);
        ids_ = ok ? mods::iconIds(doc_.project->project, game) : std::vector<int>();
        const std::vector<int> ch = ok ? mods::changedIcons(doc_.project->project, game) : std::vector<int>();
        changed_ = std::set<int>(ch.begin(), ch.end());
        drawnBy_.clear();
        pictures_.clear();
        const int keep = current();
        list_.setCount(int(ids_.size()));
        if (!ids_.empty()) list_.selectOnly(std::clamp(keep, 0, int(ids_.size()) - 1));
        count_.setText(format(pfe::tr(L"%ls, %d changed"), plural(int(ids_.size()), L"icon", L"icons").c_str(), int(changed_.size())));
        for (draw::View* v : std::initializer_list<draw::View*>{&tileset_, &count_, &list_, &useArt_, &picture_, &team_, &export_, &restore_, &head_, &info_})
            v->setVisible(ok);
        none_.setVisible(!ok);
        if (!ok) none_.setText(format(pfe::tr(L"The portrait sheets cannot be read: %ls"), trEnglish(error).c_str()));
        showIcon();
    }

    std::wstring rowName(int i) const {
        if (i < 0 || i >= int(ids_.size())) return {};
        const std::string units = mods::iconUnits(ids_[size_t(i)]);
        return format(pfe::tr(L"Icon %d"), ids_[size_t(i)]) + (units.empty() ? std::wstring() : L"  " + trEnglish(units));
    }

    draw::Bitmap* small(int id) {
        auto it = pictures_.find(id);
        if (it != pictures_.end()) return it->second.get();
        auto b = std::make_unique<draw::Bitmap>();
        mods::RgbaPicture p;
        if (sheets_.picture(id, tileset_.value(), false, p)) toBitmap(p, *b);
        else b.reset();
        draw::Bitmap* out = b.get();
        pictures_[id] = std::move(b);
        return out;
    }

    void paintRow(draw::Canvas& c, int i, draw::Rect r, kit::RowState s) {
        if (i < 0 || i >= int(ids_.size())) return;
        const kit::Theme& t = kit::theme();
        if (s.selected) {
            c.fill(r, t.sel);
            c.fill({r.left, r.top, r.left + kit::px(2), r.bottom}, t.accent);
        } else if (s.hot) {
            c.fill(r, t.rowHot);
        }
        const int id = ids_[size_t(i)], ih = r.height() - kit::px(6), iw = ih * 46 / 38;
        if (draw::Bitmap* b = small(id)) c.bitmap(*b, {0, 0, b->width(), b->height()}, {r.left + kit::px(8), r.top + kit::px(3), r.left + kit::px(8) + iw, r.top + kit::px(3) + ih}, true);
        const bool changed = changed_.count(id) > 0;
        const int dot = kit::px(8), x = r.left + kit::px(16) + iw;
        c.text({x, r.top, r.right - dot - kit::px(16), r.bottom}, rowName(i), changed ? t.good : s.selected ? t.accent : t.text, draw::kMiddle | draw::kEllipsis);
        if (changed) {
            const int dx = r.right - dot - kit::px(10), dy = r.top + (r.height() - dot) / 2;
            c.ellipse({dx, dy, dx + dot, dy + dot}, t.accent, t.accent);
        }
        if (s.focused) c.frame(r, t.accent);
    }

    void showIcon() {
        const int at = current();
        big_ = draw::Bitmap();
        bigMask_ = draw::Bitmap();
        if (at < 0) {
            head_.setText(L"");
            info_.setText(L"");
            invalidate();
            return;
        }
        const int id = ids_[size_t(at)];
        mods::RgbaPicture p;
        if (sheets_.picture(id, tileset_.value(), false, p)) toBitmap(p, big_);
        if (sheets_.picture(id, tileset_.value(), true, p)) toBitmap(p, bigMask_);
        head_.setText(rowName(at));
        const int by = drawnByOf(id);
        std::wstring info = by != id ? format(pfe::tr(L"Draws the art of icon %d"), by) + L"\n" : std::wstring();
        info += changed_.count(id) ? pfe::tr(L"Changed in this project: the restore button puts the game's art back") : pfe::tr(L"The game's own art");
        info_.setText(info);
        invalidate();
    }

    int drawnByOf(int id) {
        auto it = drawnBy_.find(id);
        if (it != drawnBy_.end()) return it->second;
        return drawnBy_[id] = mods::iconDrawnBy(doc_.project->project, projectGameFiles(), id);
    }

    void write(const std::string& name, bool ok, const std::vector<mods::ArtWrite>& writes, const std::string& error, const std::wstring& done) {
        if (!ok) return app().status(trEnglish(error), 1);
        if (projectArtChange(doc_, name, writes, done)) load();
    }

    void useArt() {
        const int at = current();
        if (at < 0) return;
        std::vector<std::wstring> items;
        for (size_t i = 0; i < ids_.size(); ++i) items.push_back(rowName(int(i)));
        const int pick = pickFromList(pfe::tr(L"Use the Art of"), items, at, pfe::tr(L"Search the icons"));
        if (pick < 0 || pick == at) return;
        const int id = ids_[size_t(at)], from = ids_[size_t(pick)];
        std::vector<mods::ArtWrite> writes;
        std::string error;
        const bool ok = mods::iconUseArt(doc_.project->project, projectGameFiles(), id, from, writes, error);
        write("Icon " + std::to_string(id) + " art", ok, writes, error, format(pfe::tr(L"Gave icon %d the art of icon %d"), id, from));
    }

    void replace(bool mask) {
        const int at = current();
        if (at < 0) return;
        const std::string file = openFileDialog({{"PNG images (*.png)", "png;PNG"}});
        if (file.empty()) return;
        std::string png;
        if (!mods::readFileBytes(pathOf(file), png)) return app().status(format(pfe::tr(L"Could not read %ls"), widen(file).c_str()), 2);
        const int id = ids_[size_t(at)];
        std::vector<mods::ArtWrite> writes;
        std::string error;
        const bool ok = mods::iconReplacePicture(doc_.project->project, projectGameFiles(), id, png, mask, writes, error);
        write("Icon " + std::to_string(id) + (mask ? " team colour" : " picture"), ok, writes, error,
              format(mask ? pfe::tr(L"Drew a new team colour in icon %d") : pfe::tr(L"Drew a new picture in icon %d"), id));
    }

    void exportPicture() {
        const int at = current();
        if (at < 0) return;
        const int id = ids_[size_t(at)];
        mods::RgbaPicture p;
        if (!sheets_.picture(id, tileset_.value(), false, p)) return;
        std::string path = saveFileDialog("icon-" + std::to_string(id) + ".png", {{"PNG images (*.png)", "png;PNG"}});
        if (path.empty()) return;
        size_t len = 0;
        uint8_t* png = pf_png_encode(p.pixels.data(), p.width, p.height, &len);
        std::string error;
        const bool ok = png && pfe::writeFile(pathOf(path), std::string_view(reinterpret_cast<const char*>(png), len), error);
        if (png) pf_buffer_free(png);
        if (!ok) return app().status(format(pfe::tr(L"Could not write %ls"), widen(path).c_str()), 2);
        app().status(format(pfe::tr(L"Saved icon %d as %ls"), id, widen(path).c_str()));
    }

    void restore() {
        const int at = current();
        if (at < 0) return;
        const int id = ids_[size_t(at)];
        std::vector<mods::ArtWrite> writes;
        std::string error;
        const bool ok = mods::iconRestore(doc_.project->project, projectGameFiles(), id, writes, error);
        write("Restore icon " + std::to_string(id), ok, writes, error, format(pfe::tr(L"Put the game's art back in icon %d"), id));
    }

    Document& doc_;
    mods::IconSheets sheets_;
    std::vector<int> ids_;
    std::set<int> changed_;
    std::map<int, int> drawnBy_;
    std::map<int, std::unique_ptr<draw::Bitmap>> pictures_;
    draw::Bitmap big_, bigMask_;
    int seen_ = 0, previewTop_ = 0;
    bool reloading_ = false;
    kit::Dropdown tileset_;
    kit::Label count_, head_, info_, none_;
    kit::ListView list_;
    kit::IconButton useArt_, picture_, team_, export_, restore_;
};

}  // namespace

std::unique_ptr<draw::View> makeIconsWorkspace(Document& d) { return std::make_unique<IconsWorkspace>(d); }

}  // namespace pfapp

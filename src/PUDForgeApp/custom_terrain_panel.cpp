// The Custom Terrain panel: the current tileset's custom terrain, as pictures or a list, under headings made from the
// folders and the "_" groups of the names. A click holds one as the stamp brush; the right button renames, deletes,
// copies as text, moves to a folder, and changes the order and the look.

#include <algorithm>

#include "button.h"
#include "custom_terrain_ui.h"
#include "dialog_kit.h"
#include "dialogs.h"
#include "icon_button.h"
#include "main_window.h"
#include "panel.h"
#include "scroll_view.h"
#include "sdl_host.h"
#include "text.h"
#include "tips.h"
#include "theme.h"
#include "ui_icons.h"
#include "ui_text.h"

namespace pfapp {
namespace kit = ui::kit;
using draw::Rect;

namespace {

// At 100 %.
constexpr int kPad = 8, kBarH = 28, kCell = 76, kName = 16, kHeading = 24, kListRow = 40;

struct Spot {
    Rect r;
    int item = -1;       // the custom terrain's index; -1: a heading
    std::string folder;  // a heading's real folder, when it is one (a "_" group is not)
};

class Sheet : public draw::View {
public:
    std::vector<pfe::CustomTerrain>* items = nullptr;
    std::vector<std::string> emptyFolders;
    bool list = false;
    std::function<void(int)> pick;
    std::function<void(int, std::string, draw::Point)> context;  // item or -1, a heading's folder, where
    std::vector<std::shared_ptr<draw::Bitmap>> pics;
    int tileset = 0;
    std::wstring hint, emptyTip;  // (emptyTip: the tooltip while there is nothing)
    std::string armed;  // the name of the custom terrain held (the panel's own; empty: none)

    int build(int w) {
        spots_.clear();
        if (!items) return 0;
        // Headings in order of their names, the ungrouped first; inside one, the order the list was sorted in.
        std::vector<std::pair<std::string, std::vector<int>>> groups;
        auto groupOf = [&](const std::string& g) -> std::vector<int>& {
            for (auto& [name, list] : groups)
                if (name == g) return list;
            groups.push_back({g, {}});
            return groups.back().second;
        };
        for (int i = 0; i < int(items->size()); ++i) groupOf(pfe::customTerrainGroup((*items)[size_t(i)])).push_back(i);
        for (const std::string& f : emptyFolders) groupOf(f);
        std::stable_sort(groups.begin(), groups.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        const int pad = kit::px(kPad), cell = kit::px(kCell), name = kit::px(kName), head = kit::px(kHeading), row = kit::px(kListRow);
        const int cols = std::max(1, (w - pad) / (cell + pad));
        int y = pad / 2;
        for (const auto& [g, members] : groups) {
            if (!g.empty()) {
                Spot s;
                s.r = {pad, y, w - pad, y + head};
                s.folder = isFolder(g) ? g : std::string();
                headings_.push_back(widen(g));
                s.item = -1 - int(headings_.size() - 1) - 1;  // (headings are -2, -3, ...: the text is headings_[-item - 2])
                spots_.push_back(s);
                y += head;
            }
            for (size_t k = 0; k < members.size(); ++k) {
                Spot s;
                s.item = members[k];
                if (list_view()) {
                    s.r = {pad, y, w - pad, y + row};
                    y += row;
                } else {
                    const int c = int(k) % cols;
                    s.r = {pad + c * (cell + pad), y, pad + c * (cell + pad) + cell, y + cell + name};
                    if (c == cols - 1 || k + 1 == members.size()) y += cell + name + pad;
                }
                spots_.push_back(s);
            }
            y += pad / 2;
        }
        return y + pad;
    }

    void paint(draw::Canvas& c) override {
        const kit::Theme& t = kit::theme();
        c.fill({0, 0, width(), height()}, t.panel);
        if (spots_.empty()) {
            c.text({kit::px(12), 0, width() - kit::px(12), kit::px(120)}, hint, t.dim, draw::kCenter | draw::kMiddle | draw::kWrap);
            return;
        }
        for (size_t i = 0; i < spots_.size(); ++i) {
            const Spot& s = spots_[i];
            if (s.item < 0) {
                c.text({s.r.left, s.r.top, s.r.right, s.r.bottom}, headings_[size_t(-s.item - 2)], t.dim, draw::kLeft | draw::kMiddle | draw::kEllipsis);
                c.fill({s.r.left, s.r.bottom - 1, s.r.right, s.r.bottom}, t.border);
                continue;
            }
            const pfe::CustomTerrain& ct = (*items)[size_t(s.item)];
            const bool on = !armed.empty() && pfe::customTerrainSameName(armed, ct.name);
            if (on) c.roundBox(s.r, t.sel, t.accent, float(kit::px(4)));
            else if (int(i) == hot_) c.roundBox(s.r, t.rowHot, t.rowHot, float(kit::px(4)));
            auto& pic = pics[size_t(s.item)];
            const int box = list_view() ? s.r.height() - kit::px(8) : s.r.width() - kit::px(8);
            const Rect area = list_view() ? Rect{s.r.left + kit::px(4), s.r.top + kit::px(4), s.r.left + kit::px(4) + box, s.r.top + kit::px(4) + box}
                                          : Rect{s.r.left + kit::px(4), s.r.top + kit::px(4), s.r.right - kit::px(4), s.r.top + kit::px(4) + box};
            if (pic && pic->width() > 0) {
                // Its proportions kept, in the middle of the box.
                const double k = std::min(double(area.width()) / pic->width(), double(area.height()) / pic->height());
                const int pw = std::max(1, int(pic->width() * k)), ph = std::max(1, int(pic->height() * k));
                const int px = (area.left + area.right - pw) / 2, py = (area.top + area.bottom - ph) / 2;
                c.bitmap(*pic, {0, 0, pic->width(), pic->height()}, {px, py, px + pw, py + ph}, k < 1);
            }
            const draw::Color ink = on ? t.accent : t.text;
            if (list_view()) {
                const int x = area.right + kit::px(10);
                c.text({x, s.r.top, s.r.right - kit::px(6), (s.r.top + s.r.bottom) / 2 + kit::px(2)}, widen(ct.name), ink,
                       draw::kLeft | draw::kBottom | draw::kEllipsis);
                c.text({x, (s.r.top + s.r.bottom) / 2 + kit::px(2), s.r.right - kit::px(6), s.r.bottom}, format(L"%d x %d", ct.width, ct.height), t.dim,
                       draw::kLeft);
            } else {
                c.text({s.r.left + kit::px(2), area.bottom, s.r.right - kit::px(2), s.r.bottom}, widen(lastPart(ct.name)), ink,
                       draw::kCenter | draw::kMiddle | draw::kEllipsis);
            }
        }
    }

    bool mouse(const draw::MouseEvent& e) override {
        const int at = spotAt(e.pt);
        if (e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Leave) {
            const int h = e.kind == draw::MouseKind::Leave ? -1 : at;
            if (h != hot_) hot_ = h, invalidate();
            return true;
        }
        if (e.kind == draw::MouseKind::Down && e.button == 0 && at >= 0 && spots_[size_t(at)].item >= 0) {
            if (pick) pick(spots_[size_t(at)].item);
            return true;
        }
        if (e.kind == draw::MouseKind::Up && e.button == 1) {
            if (context) {
                if (at >= 0) context(spots_[size_t(at)].item >= 0 ? spots_[size_t(at)].item : -1, spots_[size_t(at)].folder, e.pt);
                else context(-1, {}, e.pt);
            }
            return true;
        }
        return e.kind == draw::MouseKind::Down;
    }

    // A piece's full name and size, and what a click and the right button do (UX-71).
    std::wstring tip(draw::Point p) override {
        const int at = spotAt(p);
        if (spots_.empty()) return emptyTip;
        if (at < 0 || spots_[size_t(at)].item < 0) return {};
        const pfe::CustomTerrain& ct = (*items)[size_t(spots_[size_t(at)].item)];
        return format(pfe::tr(L"%ls, %d x %d tiles: click to place it, right-click for more"), widen(ct.name).c_str(), ct.width, ct.height);
    }
    bool hoverTip() const override { return true; }

    bool isFolder(const std::string& g) const {
        if (std::find(emptyFolders.begin(), emptyFolders.end(), g) != emptyFolders.end()) return true;
        for (const pfe::CustomTerrain& t : *items)
            if (t.folder == g) return true;
        return false;
    }
    void resetHeadings() { headings_.clear(); }

private:
    bool list_view() const { return list; }
    static std::string lastPart(const std::string& name) { return pfe::customTerrainNameParts(name).back(); }
    int spotAt(draw::Point p) const {
        for (size_t i = 0; i < spots_.size(); ++i)
            if (p.x >= spots_[i].r.left && p.x < spots_[i].r.right && p.y >= spots_[i].r.top && p.y < spots_[i].r.bottom) return int(i);
        return -1;
    }
    std::vector<Spot> spots_;
    std::vector<std::wstring> headings_;
    int hot_ = -1;
};

class CustomTerrainPanel : public Panel {
public:
    CustomTerrainPanel()
        : newFolder_(kit::IconGlyph::ofIcon(int(UiIcon::NewProject)), kit::IconStyle::Boxed, pfe::tr(L"New folder"), [this] { newFolder(); }),
          sort_(kit::IconGlyph{}, kit::IconStyle::Boxed, L"", [this] { setNewest(!newest_); }),
          look_(kit::IconGlyph{}, kit::IconStyle::Boxed, L"", [this] { setList(!sheet_.list); }) {
        newest_ = app().number("CustomTerrain/Newest", 0) != 0;
        sheet_.list = app().number("CustomTerrain/List", 0) != 0;
        sheet_.items = &items_;
        sheet_.pick = [this](int i) { armCustomTerrain(items_[size_t(i)]), sheet_.invalidate(); };
        sheet_.context = [this](int i, std::string folder, draw::Point at) { menu(i, folder, at); };
        scroll_.setContent(&sheet_);
        add(newFolder_, {});
        add(sort_, {});
        add(look_, {});
        add(scroll_, {});
        labels();
    }
    ~CustomTerrainPanel() override { scroll_.setContent(nullptr); }

    std::string id() const override { return "customTerrain"; }
    std::wstring title() const override { return pfe::tr(L"Custom terrain"); }
    int icon() const override { return int(UiIcon::Stamp); }

    void resized() override { place(); }
    void paint(draw::Canvas& c) override { c.fill({0, 0, width(), height()}, kit::theme().panel); }

    void documentChanged() override { reload(); }
    void editorChanged() override {
        noteArmed();
        // The tileset can change in the map window; the folder is read again only then, not on every click.
        // And the Remastered artwork turned on or off: the pictures are drawn in it.
        if (tilesetNow() != shownTileset_ || customTerrainRevision() != shownRevision_ || app().data.hdGeneration() != shownHd_) reload();
        else sheet_.invalidate();
    }
    void mapChanged(bool full) override {
        if (full && tilesetNow() != shownTileset_) reload();
    }
    void refresh() override { reload(); }

private:
    static int tilesetNow() {
        Document* d = app().doc();
        return d ? pf_map_tileset(d->map) : -1;
    }

    void labels() {
        // The icon and the tip say the order and the look there are now; a click changes to the other one.
        sort_.setGlyph(kit::IconGlyph::ofIcon(int(newest_ ? UiIcon::Recent : UiIcon::Sort)));
        sort_.setTip(newest_ ? pfe::tr(L"Newest first (click for by name)") : pfe::tr(L"By name (click for newest first)"));
        look_.setGlyph(kit::IconGlyph::ofIcon(int(sheet_.list ? UiIcon::ListView : UiIcon::PictureView)));
        look_.setTip(sheet_.list ? pfe::tr(L"List (click for Pictures)") : pfe::tr(L"Pictures (click for List)"));
    }

    // What this panel holds, as the editor has it now (a copy that is not the active one: its own).
    void noteArmed() {
        Editor* e = app().ed();
        sheet_.armed = e && e->stamping() ? e->stamp().name : std::string();
    }

    void reload() {
        noteArmed();
        shownTileset_ = tilesetNow();
        shownRevision_ = customTerrainRevision();
        shownHd_ = app().data.hdGeneration();
        root_ = customTerrainRoot();
        items_.clear();
        sheet_.emptyFolders.clear();
        if (shownTileset_ >= 0 && !root_.empty()) {
            items_ = pfe::listCustomTerrain(root_, shownTileset_);
            pfe::sortCustomTerrain(items_, newest_);
            for (const std::string& f : pfe::customTerrainFolders(root_, shownTileset_)) {
                bool used = false;
                for (const pfe::CustomTerrain& t : items_) used = used || t.folder == f || t.folder.rfind(f + "/", 0) == 0;
                if (!used) sheet_.emptyFolders.push_back(f);
            }
        }
        sheet_.pics.assign(items_.size(), nullptr);
        const pf_tileset_art* art = app().art();
        // Up to the size the Remastered tiles were cut for when they are in: a small piece then has the detail its box
        // can show, where the game's 32 would be enlarged.
        const int hdPx = app().data.hdReady() && art ? pf_tileset_art_hd_size(art) : 0;
        for (size_t i = 0; i < items_.size(); ++i) {
            const pfe::CustomTerrain& t = items_[i];
            sheet_.pics[i] = customTerrainPicture(t, art, std::clamp(256 / std::max(t.width, t.height), 2, hdPx > 0 ? hdPx : 32), hdPx > 0);
        }
        // An empty state says "None" (UX-22); how to make one is its tooltip.
        sheet_.hint = shownTileset_ >= 0 && root_.empty() ? pfe::tr(L"There is no folder for custom terrain") : pfe::tr(L"None");
        sheet_.emptyTip = shownTileset_ < 0 ? std::wstring() : std::wstring(pfe::tr(L"Select terrain on the map, right-click it and select Save as custom terrain"));
        newFolder_.setEnabled(shownTileset_ >= 0 && !root_.empty());
        place();
        invalidate();
    }

    void place() {
        const int pad = kit::px(kPad / 2), bh = kit::px(kBarH);
        int x = pad;
        for (kit::IconButton* b : {&newFolder_, &sort_, &look_}) {
            b->setFrame({x, pad, x + bh, pad + bh});
            x += bh + pad;
        }
        scroll_.setFrame({0, pad * 2 + bh, width(), height()});
        scroll_.refresh();
        sheet_.resetHeadings();
        const int w = std::max(1, scroll_.viewportWidth());
        const int h = sheet_.build(w);
        sheet_.setSize(w, std::max(h, kit::px(120)));
        scroll_.refresh();
        sheet_.invalidate();
    }

    void setNewest(bool on) {
        newest_ = on;
        app().setNumber("CustomTerrain/Newest", on);
        labels();
        reload();
    }
    void setList(bool on) {
        sheet_.list = on;
        app().setNumber("CustomTerrain/List", on);
        labels();
        place();
    }

    void newFolder() {
        if (root_.empty() || shownTileset_ < 0) return;
        const std::string name = askCustomTerrainName(pfe::tr(L"New folder"), {}, pfe::tr(L"Make"));
        if (name.empty()) return;
        std::string error;
        if (!pfe::makeCustomTerrainFolder(root_, shownTileset_, name, error)) return message(pfe::tr(L"New folder"), widen(error), true);
        customTerrainChanged();
    }

    void menu(int item, const std::string& folder, draw::Point at) {
        std::vector<kit::MenuItem> items;
        auto sep = [&] {
            kit::MenuItem s;
            s.separator = true;
            items.push_back(s);
        };
        auto add = [&](std::wstring label, std::function<void()> run, bool enabled = true) {
            kit::MenuItem m;
            m.label = std::move(label);
            m.run = std::move(run);
            m.enabled = enabled;
            items.push_back(m);
        };
        if (item >= 0) {
            const pfe::CustomTerrain t = items_[size_t(item)];
            add(pfe::tr(L"Place"), [t] { armCustomTerrain(t); });
            add(pfe::tr(L"Rename\x2026"), [this, t] { app().later([this, t] { rename(t); }); });
            add(pfe::tr(L"Copy as text"), [t] {
                if (app().host) app().host->setClipboardText(pfe::customTerrainText(t));
                app().status(pfe::tr(L"Copied as text. Ctrl+V places it, and the text can be pasted anywhere."));
            });
            kit::MenuItem move;
            move.label = pfe::tr(L"Move to folder");
            const std::vector<std::string> folders = pfe::customTerrainFolders(root_, shownTileset_);
            kit::MenuItem none;
            none.label = pfe::tr(L"(No folder)");
            none.checked = t.folder.empty();
            none.run = [this, t] { moveTo(t, ""); };
            move.sub.push_back(none);
            for (const std::string& f : folders) {
                kit::MenuItem m;
                m.label = widen(f);
                m.checked = t.folder == f;
                m.run = [this, t, f] { moveTo(t, f); };
                move.sub.push_back(m);
            }
            items.push_back(move);
            add(pfe::tr(L"Delete\x2026"), [this, t] { app().later([this, t] { remove(t); }); });
            sep();
        }
        if (!folder.empty())
            add(pfe::tr(L"Delete folder"), [this, folder] { deleteFolder(folder); }, std::find(sheet_.emptyFolders.begin(), sheet_.emptyFolders.end(), folder) !=
                                                                               sheet_.emptyFolders.end());
        add(pfe::tr(L"New folder\x2026"), [this] { app().later([this] { newFolder(); }); }, !root_.empty() && shownTileset_ >= 0);
        sep();
        kit::MenuItem byName, newest, pics, list;
        byName.label = pfe::tr(L"Sort by name"), byName.radio = true, byName.checked = !newest_, byName.run = [this] { setNewest(false); };
        newest.label = pfe::tr(L"Newest first"), newest.radio = true, newest.checked = newest_, newest.run = [this] { setNewest(true); };
        pics.label = pfe::tr(L"Show pictures"), pics.radio = true, pics.checked = !sheet_.list, pics.run = [this] { setList(false); };
        list.label = pfe::tr(L"Show a list"), list.radio = true, list.checked = sheet_.list, list.run = [this] { setList(true); };
        for (auto* m : {&byName, &newest}) items.push_back(*m);
        sep();
        for (auto* m : {&pics, &list}) items.push_back(*m);
        contextMenu(sheet_, at, std::move(items), feedbackNameAt(sheet_, at, pfe::tr(L"the custom terrain panel")));
    }

    void rename(const pfe::CustomTerrain& t) {
        const std::string name = askCustomTerrainName(pfe::tr(L"Rename custom terrain"), t.name, pfe::tr(L"Rename"));
        if (name.empty() || name == t.name) return;
        pfe::CustomTerrain copy = t;
        std::string error;
        if (!pfe::renameCustomTerrain(root_, copy, name, error)) return message(pfe::tr(L"Rename custom terrain"), widen(error), true);
        customTerrainChanged();
    }

    void remove(const pfe::CustomTerrain& t) {
        // Not undone: the file is outside the map and its history.
        if (!confirm(pfe::tr(L"Delete custom terrain"), format(pfe::tr(L"Delete \"%ls\"? This cannot be undone."), widen(t.name).c_str()), pfe::tr(L"Delete"))) return;
        std::string error;
        if (!pfe::deleteCustomTerrain(t, error)) return message(pfe::tr(L"Delete custom terrain"), widen(error), true);
        customTerrainChanged();
    }

    void moveTo(const pfe::CustomTerrain& t, const std::string& folder) {
        if (t.folder == folder) return;
        pfe::CustomTerrain moved = t;
        moved.folder = folder;
        std::string error;
        if (!pfe::writeCustomTerrain(root_, moved, error)) return message(pfe::tr(L"Move to folder"), widen(error), true);
        std::error_code ec;
        if (!std::filesystem::equivalent(t.file, moved.file, ec)) std::filesystem::remove(t.file, ec);
        customTerrainChanged();
    }

    void deleteFolder(const std::string& folder) {
        std::string error;
        if (!pfe::removeCustomTerrainFolder(root_, shownTileset_, folder, error)) return message(pfe::tr(L"Delete folder"), widen(error), true);
        customTerrainChanged();
    }

    kit::IconButton newFolder_, sort_, look_;
    kit::ScrollView scroll_;
    Sheet sheet_;
    std::vector<pfe::CustomTerrain> items_;
    std::filesystem::path root_;
    bool newest_ = false;
    int shownTileset_ = -2, shownRevision_ = -1, shownHd_ = -1;
};

}  // namespace

std::unique_ptr<Panel> makeCustomTerrainPanel() { return std::make_unique<CustomTerrainPanel>(); }

}  // namespace pfapp

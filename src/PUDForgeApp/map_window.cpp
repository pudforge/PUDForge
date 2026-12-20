// The map's small pages: the map's properties and size, the players, the statistics; and Apply. The three table
// pages (units, upgrades, restrictions) are in map_window_tables.cpp; the workspaces that show them in
// workspace_view.cpp.
//
// Revert means revert: each page reads the map when it is made and keeps its own copy, and nothing goes back until
// Apply. Editing live and undoing on Revert would look the same until the user pressed Ctrl+Z and lost an edit made
// before the page opened.

#include "map_window.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>

#include "dialog.h"
#include "dialog_kit.h"
#include "dialogs.h"
#include "link.h"
#include "main_window.h"
#include "map_window_pages.h"
#include "text.h"
#include "theme.h"
#include "triggers.h"
#include "triggers_ui.h"
#include "ui_text.h"

namespace pfapp::mapwin {

// ------------------------------------------------------------------ helpers

const std::vector<int>& playerSlots() {
    static const std::vector<int> slots = [] {
        std::vector<int> out;
        for (int i = 0; i < 16; ++i)
            if (pf_player_is_supported(i)) out.push_back(i);
        return out;
    }();
    return slots;
}

std::wstring playerName(int player) {
    const char* n = pf_player_name(player);
    return n ? widen(n) : format(pfe::tr(L"Player %d"), player + 1);
}

draw::Color playerColor(int player) {
    const uint32_t c = pf_player_color(player);
    return draw::rgb(int(c >> 16 & 255), int(c >> 8 & 255), int(c & 255));
}

std::wstring fieldLabel(const char* name) {
    if (!name) return L"?";
    char label[128] = {};
    if (pf_field_label(name, label, int(sizeof label)) <= 0) return widen(name);
    return widen(label);
}

std::wstring tilesetName(int tileset) {
    static const wchar_t* const kNames[] = {L"Forest", L"Winter", L"Wasteland", L"Swamp"};
    return tileset >= 0 && tileset < 4 ? kNames[tileset] : L"unknown";
}

NumberField::NumberField(int64_t lo, int64_t hi) : lo_(lo), hi_(hi) {
    setFilter([](wchar_t ch) { return ch >= L'0' && ch <= L'9'; });
    setMaxLength(10);
    setAlignRight(true);
    onChange = [this] {
        if (onValue) onValue(value());
    };
    // What was typed past the range is put back to the number that was written.
    onFocusLost = [this] {
        const std::wstring want = std::to_wstring(value());
        if (text() != want) setText(want);
    };
}

void NumberField::setValue(int64_t v) { setText(std::to_wstring(std::clamp(v, lo_, hi_))); }

int64_t NumberField::value() const {
    int64_t v = 0;
    for (wchar_t ch : text()) {
        if (ch < L'0' || ch > L'9') continue;
        v = v * 10 + (ch - L'0');
        if (v > hi_) return hi_;
    }
    return std::clamp(v, lo_, hi_);
}

void Narrow::resized() { v_.setFrame({0, 0, std::min(width(), kit::px(w_)), height()}); }

int Note::heightFor(int width) const {
    // The UI font's letters (7 px) and lines (17 px) at 100 %, as Form estimates its notes.
    int lines = 0;
    const std::wstring& t = text();
    if (t.empty()) return 0;
    size_t start = 0;
    const int perLine = std::max(1, width / kit::px(7));
    while (true) {
        const size_t nl = t.find(L'\n', start);
        const int len = int((nl == std::wstring::npos ? t.size() : nl) - start);
        lines += std::max(1, (len + perLine - 1) / perLine);
        if (nl == std::wstring::npos) break;
        start = nl + 1;
    }
    return lines * kit::px(17);
}

draw::Bitmap* Icons::frame(int frame) {
    if (frame < 0) return nullptr;
    auto it = cache_.find(frame);
    if (it != cache_.end()) return it->second.get();
    std::unique_ptr<draw::Bitmap> bmp;
    Document* d = app().doc();
    const int tileset = d ? pf_map_tileset(d->map) : 0;
    if (const pf_sprite* sheet = app().data.portraits(tileset)) {
        const int w = pf_sprite_width(sheet), h = pf_sprite_height(sheet);
        if (w > 0 && h > 0 && frame < pf_sprite_frame_count(sheet)) {
            bmp = std::make_unique<draw::Bitmap>(w, h);
            if (pf_sprite_draw(sheet, frame, 0, app().art(), bmp->pixels()) == PF_OK) bmp->changed();
            else bmp.reset();
        }
    }
    draw::Bitmap* out = bmp.get();
    cache_[frame] = std::move(bmp);
    return out;
}

// ------------------------------------------------------------ section files
//
// Raw section payloads with no header of any kind: a `.un` is the bytes of a `UDTA` section, so the length is the only
// thing that says what a file is, and a wrong one is refused rather than written into the map. Importing takes effect
// at once and is its own undo step: making it cancellable would mean a second copy of the whole table for the window's
// life.

namespace {

const char* extensionOf(int component) {
    switch (component) {
    case PF_COMPONENT_UDTA: return "un";
    case PF_COMPONENT_UGRD: return "up";
    case PF_COMPONENT_ALOW: return "alo";
    default: return "bin";
    }
}

std::wstring nameOfPath(const std::string& path) {
    const size_t slash = path.find_last_of("\\/");
    return widen(slash == std::string::npos ? path : path.substr(slash + 1));
}

}  // namespace

bool importSection(pf_map* map, int expect) {
    if (!map) return false;
    const std::string ext = extensionOf(expect);
    const std::string path = openFileDialog({{"Component files (*.un;*.up;*.alo)", ext.c_str()}, {"All files", "*"}});
    if (path.empty()) return false;
    std::vector<uint8_t> bytes;
    {
        std::ifstream f(pathOf(path), std::ios::binary);
        if (f) bytes.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    }
    const std::wstring refused = format(pfe::tr(L"%ls is %d bytes, which is no component file"), nameOfPath(path).c_str(), int(bytes.size()));
    if (bytes.empty() || pf_component_kind(bytes.size()) != expect) {
        message(pfe::tr(L"Import"), refused, true);
        return false;
    }
    if (Editor* e = app().ed()) e->Checkpoint("Import component");
    const bool ok = pf_map_import_component(map, bytes.data(), bytes.size()) == PF_OK;
    if (!ok) pf_map_undo(map);
    message(pfe::tr(L"Import"), ok ? format(pfe::tr(L"Imported %ls"), nameOfPath(path).c_str()) : refused, !ok);
    if (ok) {
        if (Editor* e = app().ed()) e->MarkMapChanged();
        app().mapEdited();
    }
    return ok;
}

void exportSection(pf_map* map, int component) {
    if (!map) return;
    size_t length = 0;
    uint8_t* bytes = pf_map_export_component(map, component, &length);
    if (!bytes) {
        message(pfe::tr(L"Export"), pfe::tr(L"This map has no such section to export"));
        return;
    }
    const std::string ext = extensionOf(component);
    const std::string path = saveFileDialog(std::string("section.") + ext, {{"Component files (*.un;*.up;*.alo)", ext.c_str()}, {"All files", "*"}});
    if (!path.empty()) {
        std::ofstream f(pathOf(path), std::ios::binary | std::ios::trunc);
        const bool ok = f && f.write(reinterpret_cast<const char*>(bytes), std::streamsize(length));
        message(pfe::tr(L"Export"), ok ? format(pfe::tr(L"Wrote %ls"), nameOfPath(path).c_str()) : format(pfe::tr(L"Could not write %ls."), widen(path).c_str()), !ok);
    }
    pf_buffer_free(bytes);
}

// ------------------------------------------------------------- properties
//
// The description, the tileset and the size. Resizing lives here because the page has to say how big the map is, and
// "how big is it" and "make it that size instead" are one thought.

namespace {

const int kMapSizes[] = {32, 64, 96, 128};

// Where the old map sits in the new grid: a 3 x 3 choice of corners, edges and the middle, in reading order.
class AnchorPicker : public draw::View {
public:
    int ax = 1, ay = 1;
    bool enabled = true;
    std::function<void()> onChange;

    static int side() { return kit::px(22) * 3 + kit::px(4) * 2; }

    void paint(draw::Canvas& c) override {
        const kit::Theme& t = kit::theme();
        const int cell = kit::px(22), gap = kit::px(4);
        for (int y = 0; y < 3; ++y)
            for (int x = 0; x < 3; ++x) {
                const draw::Rect r{x * (cell + gap), y * (cell + gap), x * (cell + gap) + cell, y * (cell + gap) + cell};
                const bool on = x == ax && y == ay, hot = enabled && x == hx_ && y == hy_;
                const draw::Color fill = on ? (enabled ? t.accentFill : t.ctlDown) : hot ? t.ctlHot : t.ctl;
                const draw::Color line = on && enabled ? t.accentLine : hasFocus() && on ? t.accent : t.border;
                c.roundBox(r, fill, line, float(kit::px(kit::kRadius)));
                if (on) {
                    const int m = cell / 3;
                    c.roundBox({r.left + m, r.top + m, r.right - m, r.bottom - m}, enabled ? t.onText : t.faint, enabled ? t.onText : t.faint, 2.0f);
                }
            }
        if (hasFocus()) {
            const draw::Rect r{ax * (cell + gap) - 2, ay * (cell + gap) - 2, ax * (cell + gap) + cell + 2, ay * (cell + gap) + cell + 2};
            c.frame(r, t.accent);
        }
    }
    bool mouse(const draw::MouseEvent& e) override {
        const int step = kit::px(22) + kit::px(4);
        const int x = std::clamp(e.pt.x / step, 0, 2), y = std::clamp(e.pt.y / step, 0, 2);
        if (e.kind == draw::MouseKind::Move) {
            if (x != hx_ || y != hy_) hx_ = x, hy_ = y, invalidate();
        } else if (e.kind == draw::MouseKind::Leave) {
            hx_ = hy_ = -1, invalidate();
        } else if (e.kind == draw::MouseKind::Down && e.button == 0 && enabled) {
            pick(x, y);
            return true;
        }
        return false;
    }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down || !enabled) return false;
        int x = ax, y = ay;
        if (e.key == draw::Key::Left) --x;
        else if (e.key == draw::Key::Right) ++x;
        else if (e.key == draw::Key::Up) --y;
        else if (e.key == draw::Key::Down) ++y;
        else return false;
        pick(std::clamp(x, 0, 2), std::clamp(y, 0, 2));
        return true;
    }
    std::wstring tip(draw::Point p) override {
        static const wchar_t* const kNames[] = {L"top left", L"top", L"top right", L"left", L"middle", L"right", L"bottom left", L"bottom", L"bottom right"};
        const int step = kit::px(22) + kit::px(4);
        const int x = std::clamp(p.x / step, 0, 2), y = std::clamp(p.y / step, 0, 2);
        return std::wstring(pfe::tr(L"Keep the map at the ")) + kNames[y * 3 + x];
    }
    draw::Cursor cursor(draw::Point) override { return enabled ? draw::Cursor::Hand : draw::Cursor::Arrow; }
    bool focusable() const override { return enabled; }
    void focusChanged(bool) override { invalidate(); }

private:
    void pick(int x, int y) {
        if (x == ax && y == ay) return;
        ax = x, ay = y;
        invalidate();
        if (onChange) onChange();
    }
    int hx_ = -1, hy_ = -1;
};

class PropertiesPage : public Page {
public:
    explicit PropertiesPage(pf_map* map) : map_(map) {
        const char* desc = pf_map_description(map);
        description_ = desc ? widen(desc) : L"";
        tileset_ = pf_map_tileset(map);
        size_ = pf_map_width(map);

        // The text first: the field's limit holds what is typed, not what the map already says (one shipped map's
        // description fills every byte).
        desc_.setText(description_);
        desc_.setMaxLength(size_t(std::max(1, pf_map_description_max())));
        desc_.setFilter([this](wchar_t ch) {
            // A character the file cannot keep is turned down as it is typed (or pasted), and said so.
            const bool ok = ch < L' ' || pf_map_description_bytes(narrow(std::wstring(1, ch)).c_str()) > 0;
            if (!ok) refused_ = true;
            return ok;
        });
        desc_.onChange = [this] { refreshRoom(); };
        std::vector<kit::DropdownItem> ts;
        for (int i = 0; i < 4; ++i) ts.push_back({tilesetName(i)});
        tilesetBox_.setItems(ts);
        tilesetBox_.setValue(tileset_);
        tilesetBox_.onChange = [this](int v) {
            tileset_ = v;
            tilesetBox_.setChanged(v != pf_map_tileset(map_));
        };
        std::vector<kit::DropdownItem> sizes;
        int at = -1;
        for (int i = 0; i < int(std::size(kMapSizes)); ++i) {
            sizes.push_back({format(L"%d x %d", kMapSizes[i], kMapSizes[i])});
            if (kMapSizes[i] == size_) at = i;
        }
        sizeBox_.setItems(sizes);
        sizeBox_.setValue(at);
        sizeBox_.onChange = [this](int v) {
            if (v >= 0 && v < int(std::size(kMapSizes))) size_ = kMapSizes[v];
            refreshResize();
        };
        anchor_.onChange = [this] { refreshResize(); };
        // The version follows what the map holds: any trigger data makes it a triggers map (PUD-01).
        hadTriggers_ = pf_map_triggers_state(map) != PF_TRIGGERS_NONE;
        version_ = hadTriggers_ ? 1 : 0;
        versionBox_.setItems({{pfe::tr(L"Standard")}, {pfe::tr(L"W2R")}});
        versionBox_.setValue(version_);
        versionBox_.onChange = [this](int v) { pickVersion(v); };
        versionNote_.setTone(kit::LabelTone::Dim);
        refreshVersion();
        now_.setText(format(L"The map is %d x %d tiles.", pf_map_width(map), pf_map_height(map)));
        room_.setTone(kit::LabelTone::Dim);

        form_.addSection(pfe::tr(L"Map"));
        form_.addRow(pfe::tr(L"Map description"), descBox_);
        form_.addRow(L"", room_);
        form_.addRow(pfe::tr(L"Tileset"), tilesetWrap_);
        form_.addRow(pfe::tr(L"Map version"), versionWrap_);
        form_.addRow(L"", versionNote_);
        loaderLink_.setTip(L"https://w2r.gg/");
        form_.addRow(L"", loaderWrap_);
        form_.addSpace(8);
        form_.addSection(pfe::tr(L"Size"));
        form_.addRow(pfe::tr(L"Size"), now_);
        form_.addRow(pfe::tr(L"New size"), sizeWrap_);
        add(form_, {});
        add(anchor_, {});
        add(note_, {});
        warning_.setTone(kit::LabelTone::Warn);
        add(warning_, {});
        refreshRoom();
        refreshResize();
    }

    void resized() override {
        const int W = width(), lw = kit::px(form_.labelWidth());
        form_.setFrame({0, 0, W, 0});
        form_.setSize(W, form_.contentHeight());
        int y = form_.contentHeight() + kit::px(6);
        anchorY_ = y;
        anchor_.setFrame({lw, y, lw + AnchorPicker::side(), y + AnchorPicker::side()});
        y += AnchorPicker::side() + kit::px(12);
        const int nh = note_.heightFor(W - lw);
        note_.setFrame({lw, y, W, y + nh});
        y += nh + kit::px(6);
        warning_.setFrame({lw, y, W, y + warning_.heightFor(W - lw)});
    }
    void paint(draw::Canvas& c) override {
        c.fill({0, 0, width(), height()}, kit::theme().bg);
        c.text({0, anchorY_, kit::px(form_.labelWidth()) - kit::px(8), anchorY_ + kit::px(22)}, L"Keep the map", kit::theme().dim, draw::kMiddle);
    }

    bool edited() const override {
        const char* was = pf_map_description(map_);
        return desc_.text() != (was ? widen(was) : L"") || tileset_ != pf_map_tileset(map_) || size_ != pf_map_width(map_) ||
               version_ != (hadTriggers_ ? 1 : 0);
    }
    int apply(pf_map* map, Editor& ed, std::wstring& note, Outcome& out) override {
        int steps = 0;
        const std::wstring typed = desc_.text();
        const char* was = pf_map_description(map);
        if (typed != (was ? widen(was) : L"") || tileset_ != pf_map_tileset(map)) {
            ed.Checkpoint("Map properties");
            // The field turns unstorable characters down as they are typed, so this only fails by a route round that,
            // and then the old description is kept rather than a mangled one written.
            const bool named = pf_map_set_description(map, narrow(typed).c_str()) == PF_OK;
            if (tileset_ != pf_map_tileset(map)) {
                pf_map_set_tileset(map, tileset_);
                out.tilesetChanged = true;
                note = pfe::tr(L"Tileset changed. Every tile was repainted with the nearest terrain the new tileset draws.");
            } else {
                note = pfe::tr(L"Map properties updated");
            }
            if (!named) note = pfe::tr(L"The description was left as it was because the game cannot show every character in it.");
            ++steps;
        }
        // The version is its own step too: undoing it brings the triggers back.
        if (version_ != (pf_map_triggers_state(map) != PF_TRIGGERS_NONE ? 1 : 0)) {
            ed.Checkpoint("Map version");
            if (version_ == 0) {
                pf_map_set_triggers(map, nullptr, 0);
                note = pfe::tr(L"Map version set to Standard. The trigger data was deleted.");
            } else {
                // A document needs a trigger (DOC-01's 1 to 2,048): the first one, for the Triggers workspace to fill in.
                namespace trig = pfe::triggers;
                trig::Document doc;
                trig::Trigger t;
                t.players = {"P1"};
                t.conditions.push_back(trig::makeBlock(doc, "cond.always"));
                doc.triggers.push_back(std::move(t));
                const std::string json = trig::write(doc);
                pf_map_set_triggers(map, reinterpret_cast<const uint8_t*>(json.data()), json.size());
                note = pfe::tr(L"Map version set to W2R, with one trigger to start");
            }
            ++steps;
        }
        // The resize is its own undo step: undoing a resize and undoing a renaming are not one thought.
        if (size_ != pf_map_width(map)) {
            int ox = 0, oy = 0;
            offset(ox, oy);
            ed.Checkpoint("Resize map");
            pf_status st = PF_OK;
            const int dropped = pf_map_resize(map, size_, size_, ox, oy, &st);
            if (dropped < 0) {
                pf_map_undo(map);  // an operation that did nothing must not take an undo step
                out.resizeFailed = true;
            } else {
                pfe::triggers::mapResized(map, ox, oy);
                out.resized = true;
                out.droppedUnits = dropped;
                note = dropped == 0 ? format(pfe::tr(L"Resized to %d x %d"), size_, size_)
                                    : format(dropped == 1 ? pfe::tr(L"Resized to %d x %d, dropping %d unit") : pfe::tr(L"Resized to %d x %d, dropping %d units"), size_, size_,
                                             dropped);
                ++steps;
            }
        }
        return steps;
    }

private:
    void pickVersion(int v) {
        if (v == version_) return;
        if (v == 0 && hadTriggers_) {
            const int r = ask(pfe::tr(L"Map version"),
                              format(pfe::tr(L"A standard map cannot keep trigger data. When you select Apply, this deletes %ls from the map.\n\n"
                                             L"Edit \u25B8 Undo brings it back."),
                                     triggerContents(map_).c_str()),
                              {{pfe::tr(L"&Delete trigger data"), 1}, {pfe::tr(L"Cancel"), 0, true, true}}, MsgIcon::Warning);
            if (r != 1) return versionBox_.setValue(version_);
        } else if (v == 1 && !hadTriggers_ && !confirmTriggerMap()) {
            return versionBox_.setValue(version_);
        }
        version_ = v;
        refreshVersion();
    }
    void refreshVersion() {
        versionBox_.setChanged(version_ != (hadTriggers_ ? 1 : 0));
        versionNote_.setText(version_ == 0 ? pfe::tr(L"Every version of Warcraft II opens the map.")
                                           : pfe::tr(L"Opens only in Warcraft II: Remastered with the W2R Mod Loader and its Triggers plugin."));
        versionNote_.setTone(version_ == 1 ? kit::LabelTone::Warn : kit::LabelTone::Dim);
    }

    void refreshRoom() {
        const int used = pf_map_description_bytes(narrow(desc_.text()).c_str());
        if (refused_) {
            refused_ = false;
            room_.setText(L"The game cannot show that character in a map description, so it was left out.");
            room_.setTone(kit::LabelTone::Warn);
            return;
        }
        room_.setTone(used < 0 ? kit::LabelTone::Warn : kit::LabelTone::Dim);
        room_.setText(used < 0 ? std::wstring(L"This description uses characters the game cannot show, and it will not be saved.")
                               : format(L"%d of %d characters used", used, pf_map_description_max()));
        const char* was = pf_map_description(map_);
        desc_.setChanged(desc_.text() != (was ? widen(was) : L""));
    }

    void offset(int& ox, int& oy) const {
        const int sx = size_ - pf_map_width(map_), sy = size_ - pf_map_height(map_);
        // Rounded, so an odd slack lands one tile past the middle rather than short.
        ox = anchor_.ax == 0 ? 0 : (sx * anchor_.ax + 1) / 2;
        oy = anchor_.ay == 0 ? 0 : (sy * anchor_.ay + 1) / 2;
    }

    int unitsLost() const {
        int ox = 0, oy = 0;
        offset(ox, oy);
        int lost = 0;
        for (int i = 0, n = pf_map_unit_count(map_); i < n; ++i) {
            pf_unit u{};
            if (pf_map_unit(map_, i, &u) != PF_OK) continue;
            int fw = 1, fh = 1;
            pf_map_unit_footprint(map_, u.type, &fw, &fh);
            const int x = int(u.x) + ox, y = int(u.y) + oy;
            if (x < 0 || y < 0 || x + fw > size_ || y + fh > size_) ++lost;
        }
        return lost;
    }

    // What resizing would do, in words: cropping throws work away, and a number in a dropdown does not show that.
    void refreshResize() {
        const int from = pf_map_width(map_);
        std::wstring line;
        if (size_ == from) line = pfe::tr(L"Already that size.");
        else if (size_ > from) line = format(pfe::tr(L"Pads %d tiles of ground on each side of the map."), size_ - from);
        else {
            const int lost = unitsLost();
            line = lost == 0 ? format(pfe::tr(L"Crops %d tiles. No unit is lost."), from - size_)
                             : format(lost == 1 ? pfe::tr(L"Crops %d tiles, and %d unit no longer fits.") : pfe::tr(L"Crops %d tiles, and %d units no longer fit."),
                                      from - size_, lost);
        }
        note_.setText(line);
        note_.setTone(size_ < from && unitsLost() > 0 ? kit::LabelTone::Warn : kit::LabelTone::Dim);
        // War2mod keeps trigger bytecode in OILM, which is not a per-tile grid: a resize scrambles it.
        warning_.setText(pf_map_oil_map_used(map_) > 0 && size_ != from
                             ? L"This map stores triggers in OILM. Resizing remaps that tile by tile and will break them."
                             : L"");
        anchor_.enabled = size_ != from;
        anchor_.invalidate();
        sizeBox_.setChanged(size_ != from);
        resized();
    }

    pf_map* map_;
    std::wstring description_;
    int tileset_ = 0, size_ = 64;
    bool refused_ = false;
    kit::Form form_;
    kit::TextField desc_;
    Narrow descBox_{desc_, 360};
    kit::Label room_;
    kit::Dropdown tilesetBox_;
    Narrow tilesetWrap_{tilesetBox_, 200};
    bool hadTriggers_ = false;
    int version_ = 0;  // 0 standard, 1 triggers
    kit::Dropdown versionBox_;
    Narrow versionWrap_{versionBox_, 200};
    kit::Label versionNote_;
    kit::Link loaderLink_{pfe::tr(L"W2R Mod Loader (w2r.gg)"), [] { openUrl("https://w2r.gg/"); }};
    Narrow loaderWrap_{loaderLink_, 200};
    kit::Label now_;
    kit::Dropdown sizeBox_;
    Narrow sizeWrap_{sizeBox_, 200};
    AnchorPicker anchor_;
    Note note_, warning_;
    int anchorY_ = 0;
};

// ---------------------------------------------------------------- players
//
// One row a slot, every setting of the slot a cell: a mapper sets players up by comparing them, and a table answers
// "who plays which race with how much gold" at a glance. The AI script is a number in the file, so what the chosen
// script does is shown under the table for the row last touched.

const struct {
    int value;
    const wchar_t* label;
} kOwners[] = {
    {PF_OWNER_NOBODY, L"Nobody"},
    {PF_OWNER_HUMAN, L"Human player"},
    {PF_OWNER_COMPUTER, L"Computer"},
    {PF_OWNER_PASSIVE_COMPUTER, L"Passive computer"},
    {PF_OWNER_RESCUE_PASSIVE, L"Rescue (passive)"},
    {PF_OWNER_RESCUE_ACTIVE, L"Rescue (active)"},
};

int ownerIndex(int owner) {
    for (int i = 0; i < int(std::size(kOwners)); ++i)
        if (kOwners[i].value == owner) return i;
    return 0;
}

struct PlayerRow {
    int owner = PF_OWNER_NOBODY, race = PF_RACE_HUMAN, gold = 0, lumber = 0, oil = 0, ai = 0;
};

constexpr int kResourceMost = 655350;  // the format keeps them as 16-bit words times 10

class PlayerTable : public draw::View {
public:
    struct Cells {
        int slot = 0;
        kit::Dropdown owner, race, ai;
        NumberField gold{0, kResourceMost}, lumber{0, kResourceMost}, oil{0, kResourceMost};
        int units = 0;
        // The values the map had, kept until their cell is changed: an owner, race or AI script the lists do not
        // name stays as it is rather than becoming the first item.
        int rawOwner = 0, rawRace = 0, rawAi = 0;
    };
    // Column widths at 100 %; the AI script's takes what is left (at least its own).
    enum { kName = 150, kOwner = 140, kRace = 96, kRes = 76, kAi = 170, kUnits = 56 };
    static int headerH() { return kit::px(28); }
    static int rowH() { return kit::px(34); }
    static int minWidth() { return kit::px(kName + kOwner + kRace + 3 * kRes + kAi + kUnits + 8 * 8); }

    std::vector<std::unique_ptr<Cells>> rows;
    int current = 0;
    std::function<void(int)> onCurrent;

    void place() {
        const int W = width(), gap = kit::px(8);
        const int aiW = std::max(kit::px(kAi), W - (minWidth() - kit::px(kAi)));
        int y = headerH();
        for (auto& r : rows) {
            const int fy = y + (rowH() - kit::px(kit::kFieldH)) / 2, fh = kit::px(kit::kFieldH);
            int x = kit::px(kName) + gap;
            auto put = [&](draw::View& v, int w) {
                v.setFrame({x, fy, x + w, fy + fh});
                x += w + gap;
            };
            put(r->owner, kit::px(kOwner));
            put(r->race, kit::px(kRace));
            put(r->gold, kit::px(kRes));
            put(r->lumber, kit::px(kRes));
            put(r->oil, kit::px(kRes));
            put(r->ai, aiW);
            y += rowH();
        }
        setSize(std::max(W, minWidth()), y);
    }
    void resized() override { place(); }

    void paint(draw::Canvas& c) override {
        const kit::Theme& t = kit::theme();
        const int W = width(), gap = kit::px(8);
        const int aiW = std::max(kit::px(kAi), W - (minWidth() - kit::px(kAi)));
        const draw::Font of = c.setFont(c.font(draw::FontDesc{draw::Face::Ui, kit::px(11)}));
        int x = kit::px(8);
        auto head = [&](const wchar_t* s, int w, unsigned align = draw::kLeft) {
            c.text({x, 0, x + w, headerH()}, s, t.dim, draw::kMiddle | align);
            x += w + gap;
        };
        head(pfe::tr(L"Player"), kit::px(kName) - kit::px(8));
        head(pfe::tr(L"Controlled by"), kit::px(kOwner));
        head(pfe::tr(L"Race"), kit::px(kRace));
        head(pfe::tr(L"Gold"), kit::px(kRes) - kit::px(6), draw::kRight);
        x += kit::px(6);
        head(pfe::tr(L"Lumber"), kit::px(kRes) - kit::px(6), draw::kRight);
        x += kit::px(6);
        head(pfe::tr(L"Oil"), kit::px(kRes) - kit::px(6), draw::kRight);
        x += kit::px(6);
        head(pfe::tr(L"AI script"), aiW);
        head(pfe::tr(L"Units"), kit::px(kUnits) - kit::px(8), draw::kRight);
        c.setFont(of);
        c.fill({0, headerH() - 1, W, headerH()}, t.border);
        int y = headerH();
        for (size_t i = 0; i < rows.size(); ++i) {
            const Cells& r = *rows[i];
            const draw::Rect row{0, y, W, y + rowH()};
            if (int(i) == current) c.roundBox({row.left + 1, row.top + 1, row.right - 1, row.bottom - 1}, t.sel, t.sel, float(kit::px(6)));
            else if (int(i) == hot_) c.roundBox({row.left + 1, row.top + 1, row.right - 1, row.bottom - 1}, t.rowHot, t.rowHot, float(kit::px(6)));
            const int sw = kit::px(12), sy = y + (rowH() - sw) / 2;
            c.roundBox({kit::px(8), sy, kit::px(8) + sw, sy + sw}, playerColor(r.slot), t.borderStrong, 2.0f);
            const bool dead = r.rawOwner == PF_OWNER_NOBODY;
            c.text({kit::px(8) + sw + kit::px(8), y, kit::px(kName), y + rowH()}, playerName(r.slot), dead ? t.dim : t.text, draw::kMiddle | draw::kEllipsis);
            const int ux = kit::px(kName) + gap + kit::px(kOwner + kRace + 3 * kRes) + aiW + 6 * gap;
            c.text({ux, y, ux + kit::px(kUnits) - kit::px(8), y + rowH()}, std::to_wstring(r.units), r.units ? t.text : t.faint, draw::kMiddle | draw::kRight);
            y += rowH();
            if (i + 1 < rows.size()) c.fill({kit::px(8), y - 1, W - kit::px(8), y}, t.rowLine);
        }
    }
    int rowAt(draw::Point p) const {
        if (p.y < headerH()) return -1;
        const int i = (p.y - headerH()) / rowH();
        return i < int(rows.size()) ? i : -1;
    }
    bool mouse(const draw::MouseEvent& e) override {
        if (e.kind == draw::MouseKind::Move) {
            const int h = rowAt(e.pt);
            if (h != hot_) hot_ = h, invalidate();
        } else if (e.kind == draw::MouseKind::Leave) {
            hot_ = -1, invalidate();
        } else if (e.kind == draw::MouseKind::Down && e.button == 0) {
            const int i = rowAt(e.pt);
            if (i >= 0) setCurrent(i);
            return i >= 0;
        }
        return false;
    }
    std::wstring tip(draw::Point p) override {
        const int i = rowAt(p);
        if (i < 0 || p.x < width() - kit::px(kUnits)) return {};
        return format(rows[size_t(i)]->units == 1 ? pfe::tr(L"%d unit on the map") : pfe::tr(L"%d units on the map"), rows[size_t(i)]->units);
    }
    void setCurrent(int i) {
        if (i == current) return;
        current = i;
        invalidate();
        if (onCurrent) onCurrent(i);
    }

private:
    int hot_ = -1;
};

class PlayersPage : public Page {
public:
    PlayersPage(pf_map* map, int startSlot) : map_(map) {
        std::vector<kit::DropdownItem> owners, races, ais;
        for (const auto& o : kOwners) owners.push_back({o.label});
        for (const wchar_t* r : {pfe::tr(L"Human"), pfe::tr(L"Orc"), pfe::tr(L"Neutral")}) races.push_back({r});
        for (int i = 0; i < pf_ai_name_count(); ++i) {
            const char* n = pf_ai_name(i);
            kit::DropdownItem it{n ? widen(n) : L""};
            it.number = i;
            ais.push_back(it);
        }
        std::vector<int> units(16, 0);
        for (int i = 0, n = pf_map_unit_count(map); i < n; ++i) {
            pf_unit u{};
            if (pf_map_unit(map, i, &u) == PF_OK && u.owner < 16) ++units[u.owner];
        }
        for (int slot : playerSlots()) {
            auto r = std::make_unique<PlayerTable::Cells>();
            r->slot = slot;
            r->units = units[size_t(slot)];
            r->owner.setItems(owners);
            r->owner.setValue(ownerIndex(pf_map_owner(map, slot)));
            r->race.setItems(races);
            r->race.setValue(std::clamp(pf_map_race(map, slot), 0, 2));
            r->ai.setItems(ais);
            r->ai.searchable = true;
            r->ai.setValue(pf_map_ai(map, slot));
            r->gold.setValue(pf_map_start_gold(map, slot));
            r->lumber.setValue(pf_map_start_lumber(map, slot));
            r->oil.setValue(pf_map_start_oil(map, slot));
            const int row = int(table_.rows.size());
            PlayerTable::Cells* c = r.get();
            auto touched = [this, row, c] {
                table_.setCurrent(row);
                mark(*c);
            };
            r->rawOwner = pf_map_owner(map, slot), r->rawRace = pf_map_race(map, slot), r->rawAi = pf_map_ai(map, slot);
            r->owner.onChange = [c, touched](int v) { c->rawOwner = kOwners[std::clamp(v, 0, int(std::size(kOwners)) - 1)].value, touched(); };
            r->race.onChange = [c, touched](int v) { c->rawRace = std::max(0, v), touched(); };
            r->ai.onChange = [this, c, touched](int v) { c->rawAi = std::max(0, v), touched(), refreshAi(); };
            r->gold.onValue = r->lumber.onValue = r->oil.onValue = [touched](int64_t) { touched(); };
            for (draw::View* v : std::initializer_list<draw::View*>{&r->owner, &r->race, &r->gold, &r->lumber, &r->oil, &r->ai}) table_.add(*v, {});
            table_.rows.push_back(std::move(r));
        }
        for (size_t i = 0; i < table_.rows.size(); ++i)
            if (table_.rows[i]->slot == startSlot) table_.current = int(i);
        table_.onCurrent = [this](int) { refreshAi(); };
        scroll_.setHorizontal(true);
        scroll_.setContent(&table_);
        add(scroll_, {});
        aiTitle_.setFont(draw::FontDesc{draw::Face::Ui, 0, true});
        add(aiTitle_, {});
        // On the script the row is showing, not at the top of the listing: the note under it says what the script does
        // in a few lines, and this is where somebody goes when that is not enough (the Win32 client's button by the
        // dropdown).
        aiOpen_.setText(pfe::tr(L"View AI scripts"));
        aiOpen_.onClick = [this] {
            if (table_.rows.empty()) return;
            showAiScripts(table_.rows[size_t(std::clamp(table_.current, 0, int(table_.rows.size()) - 1))]->rawAi);
        };
        add(aiOpen_, {});
        aiText_.setMultiline(true);
        aiText_.setWrap(true);
        aiText_.setReadOnly(true);
        add(aiText_, {});
        if (app().data.ready()) scripts_ = app().data.openAiScripts();
        refreshAi();
        // What the game needs before a match can start on this map (StarDraft's VIEW-60): Check Map's errors.
        needsTitle_.setFont(draw::FontDesc{draw::Face::Ui, 0, true});
        needsTitle_.setText(pfe::tr(L"To start a game"));
        add(needsTitle_, {});
        std::wstring needs;
        if (const int total = pf_map_validate(map, nullptr, 0); total > 0) {
            std::vector<pf_issue> issues(static_cast<size_t>(total));
            pf_map_validate(map, issues.data(), total);
            for (const pf_issue& is : issues)
                if (is.severity == PF_SEVERITY_ERROR) needs += (needs.empty() ? L"" : L"\n") + std::wstring(L"\u2022 ") + widen(is.message);
        }
        needs_.setText(needs.empty() ? std::wstring(pfe::tr(L"Nothing is missing: the game can start a match on this map.")) : needs);
        needs_.setTone(needs.empty() ? kit::LabelTone::Dim : kit::LabelTone::Warn);
        add(needs_, {});
    }
    ~PlayersPage() override {
        if (scripts_) pf_ai_scripts_free(scripts_);
    }

    void resized() override {
        const int W = width(), H = height();
        const int tableH = std::min(PlayerTable::headerH() + PlayerTable::rowH() * int(table_.rows.size()) + kit::px(14), H * 2 / 3);
        table_.setSize(W, table_.height());
        scroll_.setFrame({0, 0, W, tableH});
        int y = tableH + kit::px(12);
        needsTitle_.setFrame({0, y, W, y + kit::px(22)});
        y += kit::px(24);
        const int nh = needs_.heightFor(W);
        needs_.setFrame({0, y, W, y + nh});
        y += nh + kit::px(12);
        const int bw = kit::px(150), bh = kit::px(kit::kFieldH);
        aiTitle_.setFrame({0, y, W - bw - kit::px(8), y + kit::px(22)});
        aiOpen_.setFrame({W - bw, y + (kit::px(22) - bh) / 2, W, y + (kit::px(22) - bh) / 2 + bh});
        y += kit::px(26);
        aiText_.setFrame({0, y, W, std::max(y, H)});
    }

    bool edited() const override {
        for (const auto& r : table_.rows)
            if (differs(*r)) return true;
        return false;
    }
    void selectRow(int slot) override {
        for (size_t i = 0; i < table_.rows.size(); ++i)
            if (table_.rows[i]->slot == slot) table_.setCurrent(int(i));
    }
    int apply(pf_map* map, Editor& ed, std::wstring& note, Outcome& out) override {
        // Asked before the checkpoint: an undo step that undoes nothing would only be pressed through.
        int touched = 0;
        for (const auto& r : table_.rows) touched += differs(*r) ? 1 : 0;
        if (touched == 0) return 0;
        ed.Checkpoint("Players");
        for (const auto& r : table_.rows) {
            const PlayerRow p = read(*r);
            const int s = r->slot;
            if (pf_map_owner(map, s) != p.owner) pf_map_set_owner(map, s, p.owner);
            if (pf_map_race(map, s) != p.race) {
                pf_map_set_race(map, s, p.race);
                // The units on the map follow (the window does it, each its own undo step): `SIDE` and a base that
                // disagree make the base unbuildable rather than merely odd.
                out.racesChanged.push_back(s);
            }
            if (pf_map_start_gold(map, s) != p.gold || pf_map_start_lumber(map, s) != p.lumber || pf_map_start_oil(map, s) != p.oil)
                pf_map_set_start_resources(map, s, p.gold, p.lumber, p.oil);
            if (pf_map_ai(map, s) != p.ai) pf_map_set_ai(map, s, p.ai);
        }
        note = format(touched == 1 ? pfe::tr(L"Updated %d player") : pfe::tr(L"Updated %d players"), touched);
        return 1;
    }

private:
    static PlayerRow read(const PlayerTable::Cells& c) {
        PlayerRow p;
        p.owner = c.rawOwner, p.race = c.rawRace, p.ai = c.rawAi;
        p.gold = int(c.gold.value()), p.lumber = int(c.lumber.value()), p.oil = int(c.oil.value());
        return p;
    }
    bool differs(const PlayerTable::Cells& c) const {
        const PlayerRow p = read(c);
        const int s = c.slot;
        return pf_map_owner(map_, s) != p.owner || pf_map_race(map_, s) != p.race || pf_map_start_gold(map_, s) != p.gold ||
               pf_map_start_lumber(map_, s) != p.lumber || pf_map_start_oil(map_, s) != p.oil || pf_map_ai(map_, s) != p.ai;
    }
    // The cells that differ from the map in the changed look.
    void mark(PlayerTable::Cells& c) {
        const PlayerRow p = read(c);
        const int s = c.slot;
        c.owner.setChanged(pf_map_owner(map_, s) != p.owner);
        c.race.setChanged(pf_map_race(map_, s) != p.race);
        c.gold.setChanged(pf_map_start_gold(map_, s) != p.gold);
        c.lumber.setChanged(pf_map_start_lumber(map_, s) != p.lumber);
        c.oil.setChanged(pf_map_start_oil(map_, s) != p.oil);
        c.ai.setChanged(pf_map_ai(map_, s) != p.ai);
        table_.invalidate();
    }
    void refreshAi() {
        if (table_.rows.empty()) return;
        const PlayerTable::Cells& c = *table_.rows[size_t(std::clamp(table_.current, 0, int(table_.rows.size()) - 1))];
        const int ai = c.rawAi;
        const char* n = pf_ai_name(ai);
        aiTitle_.setText(format(L"%ls: AI script %d, %ls", playerName(c.slot).c_str(), ai, n ? widen(n).c_str() : L""));
        std::wstring text;
        if (!scripts_) text = pfe::tr(L"The AI scripts live in the game's own files. Point PUDForge at Warcraft II first.");
        else {
            const int need = pf_ai_script_summary(scripts_, ai, nullptr, 0);
            if (need > 0) {
                std::vector<char> buf(size_t(need) + 1);
                pf_ai_script_summary(scripts_, ai, buf.data(), int(buf.size()));
                text = widen(buf.data());
            }
        }
        aiText_.setText(text);
        aiOpen_.setEnabled(scripts_ != nullptr);
    }

    pf_map* map_;
    kit::ScrollView scroll_;
    PlayerTable table_;
    kit::Label aiTitle_;
    kit::Label needsTitle_;
    Note needs_;  // (the map as it is, not the page's edits: Check Map's rules read a map)
    kit::Button aiOpen_;
    kit::TextField aiText_;
    pf_ai_scripts* scripts_ = nullptr;
};

// ------------------------------------------------------------- statistics
//
// What the map is made of. Read-only, so a list of names and numbers under headings.

class StatisticsPage : public Page {
public:
    explicit StatisticsPage(pf_map* map) {
        const int w = pf_map_width(map), h = pf_map_height(map), tileset = pf_map_tileset(map);
        heading(pfe::tr(L"The map"));
        row(pfe::tr(L"Size"), format(pfe::tr(L"%d x %d tiles"), w, h));
        row(pfe::tr(L"Tileset"), tilesetName(tileset));
        // Corners, not tiles: a tile is four of them and can hold two terrains, so counting tiles would round every
        // coastline to whichever side won.
        std::map<int, int> corners;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                uint8_t q[4] = {};
                pf_tile_quadrants(uint16_t(pf_map_tile_at(map, x, y)), q);
                for (uint8_t c : q) ++corners[int(c)];
            }
        const double total = double(w) * double(h) * 4.0;
        heading(pfe::tr(L"Terrain"));
        for (int t = 0; t <= PF_TERRAIN_UNKNOWN; ++t) {
            const auto f = corners.find(t);
            if (f == corners.end() || f->second == 0) continue;
            const char* name = pf_terrain_name(t, tileset);
            row(name ? widen(name) : L"unknown", format(L"%.1f%%", 100.0 * double(f->second) / total));
        }
        std::map<int, int> byOwner;
        int64_t gold = 0, oil = 0;
        const int units = pf_map_unit_count(map);
        for (int i = 0; i < units; ++i) {
            pf_unit u{};
            if (pf_map_unit(map, i, &u) != PF_OK) continue;
            ++byOwner[u.owner];
            const int res = pf_unit_resource(u.type);
            if (res == PF_RESOURCE_GOLD) gold += pf_resource_amount(u.value);
            else if (res == PF_RESOURCE_OIL) oil += pf_resource_amount(u.value);
        }
        heading(pfe::tr(L"Units"));
        row(pfe::tr(L"All units"), std::to_wstring(units));
        for (const auto& [owner, n] : byOwner) row(playerName(owner), std::to_wstring(n), owner);
        if (gold || oil) {
            heading(pfe::tr(L"Resources"));
            if (gold) row(pfe::tr(L"Gold"), std::to_wstring(gold));
            if (oil) row(pfe::tr(L"Oil"), std::to_wstring(oil));
        }

        list_.setCount(int(rows_.size()));
        list_.paintRow = [this](draw::Canvas& c, int i, draw::Rect r, kit::RowState) {
            const kit::Theme& t = kit::theme();
            const Row& row = rows_[size_t(i)];
            if (row.heading) {
                const draw::Font of = c.setFont(c.font(draw::FontDesc{draw::Face::Ui, 0, true}));
                c.text({r.left + kit::px(8), r.top, r.right, r.bottom}, row.label, t.text, draw::kMiddle);
                c.setFont(of);
                c.fill({r.left + kit::px(8), r.bottom - 1, r.right - kit::px(8), r.bottom}, t.border);
                return;
            }
            int x = r.left + kit::px(20);
            if (row.player >= 0) {
                const int s = kit::px(10), y = r.top + (r.height() - s) / 2;
                c.roundBox({x, y, x + s, y + s}, playerColor(row.player), t.borderStrong, 2.0f);
                x += s + kit::px(8);
            }
            c.text({x, r.top, r.right - kit::px(180), r.bottom}, row.label, t.dim, draw::kMiddle | draw::kEllipsis);
            c.text({r.right - kit::px(180), r.top, r.right - kit::px(12), r.bottom}, row.value, t.text, draw::kMiddle | draw::kRight);
        };
        add(list_, {});
    }
    void resized() override { list_.setFrame({0, 0, std::min(width(), kit::px(560)), height()}); }
    int apply(pf_map*, Editor&, std::wstring&, Outcome&) override { return 0; }

private:
    struct Row {
        std::wstring label, value;
        bool heading = false;
        int player = -1;
    };
    void heading(const std::wstring& s) { rows_.push_back({s, L"", true}); }
    void row(const std::wstring& l, const std::wstring& v, int player = -1) { rows_.push_back({l, v, false, player}); }
    std::vector<Row> rows_;
    kit::ListView list_;
};

}  // namespace

std::unique_ptr<Page> makePropertiesPage(pf_map* map) { return std::make_unique<PropertiesPage>(map); }
std::unique_ptr<Page> makePlayersPage(pf_map* map, int startSlot) { return std::make_unique<PlayersPage>(map, startSlot); }
std::unique_ptr<Page> makeStatisticsPage(pf_map* map) { return std::make_unique<StatisticsPage>(map); }

int applyPages(Document& d, const std::vector<Page*>& pages) {
    pf_map* map = d.map;
    Editor& e = *d.ed;
    // Each page in turn, each its own undo step: "undo the unit table I just changed" and "undo the players I just
    // changed" are two different things a person means. The last note wins the status bar; the log keeps them all.
    std::wstring note, one;
    int changed = 0;
    Outcome out;
    for (Page* p : pages) {
        one.clear();
        const int n = p->apply(map, e, one, out);
        if (n > 0) {
            changed += n;
            note = one;
            app().log(one);
        }
    }
    // A player whose race changed takes their units along, each player its own undo step.
    for (int player : out.racesChanged) {
        const int race = pf_map_race(map, player);
        if (race != PF_RACE_HUMAN && race != PF_RACE_ORC) continue;
        const Editor::BulkResult r = e.SwitchPlayerRace(player, race);
        if (r.changed == 0 && r.kept == 0) continue;
        note = format(pfe::tr(L"%ls is now %ls, so %d units swapped. %d had no counterpart and were left alone."), playerName(player).c_str(),
                      race == PF_RACE_ORC ? pfe::tr(L"Orc") : pfe::tr(L"Human"), r.changed, r.kept);
        app().log(note);
    }
    if (changed > 0 || out.resizeFailed) {
        if (out.tilesetChanged && d.sprites) {
            // The sprites are the tileset's own (winter buildings are white).
            pf_sprite_set_free(d.sprites);
            d.sprites = pf_sprite_set_create();
            if (d.sprites) app().data.addMissingSprites(map, d.sprites);
        }
        e.MarkMapChanged();
        if (out.resized) {
            // Both selections are rectangles of a grid that no longer exists, and the view's size is the old one.
            e.ClearSelection();
            e.ClearTerrainSelection();
            if (app().doc() == &d) {
                app().main->mapView().setDocument(nullptr);
                app().main->documentsChanged();
            }
        }
        app().mapEdited();
        if (out.resized) app().editorChanged();
    }
    if (changed == 0) note = pfe::tr(L"Nothing changed");
    if (changed > 1) note = format(pfe::tr(L"%d sections of the map changed"), changed);
    // Louder than the rest: a refused resize is the one thing asked for that did not happen.
    if (out.resizeFailed) note = pfe::tr(L"The map could not be resized");
    app().status(note, out.droppedUnits > 0 || out.resizeFailed ? 1 : 0);
    return changed;
}

}  // namespace pfapp::mapwin

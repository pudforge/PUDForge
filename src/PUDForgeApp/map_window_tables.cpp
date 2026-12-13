// The map window's three table pages: the unit table (UDTA), the upgrade table (UGRD) and the restrictions (ALOW).
//
// The unit and upgrade pages share one shape: the subjects down the left, everything about the chosen one as a form on
// the right. "What does this unit cost" is the question asked constantly; a 110 x 40 grid answers it by making the
// mapper count columns. The restrictions are a real grid: one block of 32 bits for every player at once, because
// "who may build what" is a comparison across players.
//
// Edits are held as differences from what the game would read, so putting a value back is a deletion and a row knows
// whether it is changed without a second copy of the table.

#include <algorithm>
#include <array>

#include "dialogs.h"
#include "map_window.h"
#include "map_window_pages.h"
#include "menu.h"
#include "text.h"
#include "tips.h"
#include "theme.h"
#include "ui_icons.h"
#include "ui_text.h"

namespace pfapp::mapwin {

namespace {

// --------------------------------------------------------------- the model

struct Field {
    enum Kind { Number, Bool, Choice, Flag } kind = Number;
    int id = 0;  // the model's own
    std::wstring label;
    std::wstring group;                 // Flag: the name of the field the bit is in
    std::vector<std::wstring> choices;  // Choice
    int64_t lo = 0, hi = 0;             // Number
};

// One table: its subjects (units or upgrades), their fields, and the edits not yet written.
class Model {
public:
    virtual ~Model() = default;
    virtual int count() const = 0;
    virtual std::wstring name(int i) const = 0;
    virtual int icon(int i) const = 0;  // a frame of the icon sheet; -1: none
    virtual std::vector<Field> fields(int i) const = 0;
    // A Choice reads as the index of its choice, a Bool or a Flag as 0 or 1.
    virtual int64_t read(int i, const Field& f) const = 0;
    virtual void write(int i, const Field& f, int64_t v) = 0;
    // Different from the game's own table.
    virtual bool fieldChanged(int i, const Field& f) const = 0;
    virtual void fieldReset(int i, const Field& f) = 0;
    virtual bool changed(int i) const = 0;
    virtual bool reset(int i) = 0;
    // After an import: the edits described the table that was replaced.
    virtual void dropEdits() = 0;
    virtual int apply(pf_map* map, Editor& ed, std::wstring& note) = 0;
    // Edits that apply would write.
    virtual bool pending() const = 0;
    int changedCount() const {
        int n = 0;
        for (int i = 0; i < count(); ++i) n += changed(i) ? 1 : 0;
        return n;
    }
    void resetAll() {
        for (int i = 0; i < count(); ++i) reset(i);
    }

    // "Use the game's own table": a flag of the section that says the game reads none of it.
    bool defaults = false, defaultsBefore = false;
    // Texts and the section the page is about.
    std::wstring title, plural, defaultsLabel, hint;
    std::wstring (*resetAllQuestion)(int n) = nullptr;
    int component = 0;
};

// `goldCost`, `lumberCost` and `oilCost` are one byte each in UDTA, so the format keeps them in tens: a Footman's
// stored 60 is 600 gold. Shown and typed in the game's units.
constexpr int kCostScale = 10;
bool isCost(int field) {
    const char* n = pf_udta_field_name(field);
    if (!n) return false;
    const std::string s = n;
    return s == "goldCost" || s == "lumberCost" || s == "oilCost";
}

// The flag ticks are bits of one field: a row id packs the field's cell and the bit's option.
constexpr int kFlagBase = 1000, kFlagStride = 64;

class UnitModel : public Model {
public:
    explicit UnitModel(pf_map* map) : map_(map) {
        for (int f = 0; f < pf_udta_field_count(); ++f) {
            if (pf_udta_field_units(f) <= 0) continue;  // not per-unit
            for (int c = 0; c < std::max(1, pf_udta_field_components(f)); ++c) cells_.push_back({f, c});
        }
        // Field 0 is not per-unit: it is the map saying "ignore all of this and use the game's own table".
        defaults = defaultsBefore = pf_map_has_unit_data(map) && pf_map_unit_field(map, 0, 0, 0) != 0;
        title = pfe::tr(L"Units"), plural = L"units", defaultsLabel = pfe::tr(L"Use the game default unit table");
        hint = pfe::tr(L"Changed units are marked with a dot. Right-click a unit or a field to reset it.");
        resetAllQuestion = [](int n) {
            return format(pfe::tr(L"Put all %d units back to the values Warcraft II uses?\n\nEvery change this map makes to the unit table is discarded."), n);
        };
        component = PF_COMPONENT_UDTA;
    }

    int count() const override { return PF_UNIT_COUNT; }
    std::wstring name(int i) const override {
        const char* n = pf_unit_name(i);
        std::wstring s = n ? widen(n) : L"?";
        if (pf_unit_is_unused(i)) s += pfe::tr(L"  (unused)");
        return s;
    }
    int icon(int i) const override { return pf_unit_icon(i); }

    std::vector<Field> fields(int unit) const override {
        std::vector<Field> rows, flags;
        for (size_t k = 0; k < cells_.size(); ++k) {
            const Cell& at = cells_[k];
            if (unit >= pf_udta_field_units(at.field)) continue;  // the field stops short of this unit
            Field r;
            r.id = int(k);
            r.label = fieldLabel(pf_udta_field_name(at.field));
            if (pf_udta_field_components(at.field) > 1) r.label += at.component == 0 ? pfe::tr(L" (width)") : pfe::tr(L" (height)");
            switch (pf_udta_field_kind(at.field)) {
            case PF_UDTA_BOOL: r.kind = Field::Bool; break;
            case PF_UDTA_ENUM: {
                r.kind = Field::Choice;
                const int64_t v = value(at.field, unit, at.component);
                bool known = false;
                for (int o = 0; o < pf_udta_field_option_count(at.field); ++o) {
                    int ov = 0;
                    const char* name = pf_udta_field_option(at.field, o, &ov);
                    r.choices.push_back(name ? widen(name) : L"?");
                    known = known || ov == v;
                }
                // A value with no name is kept, not snapped to the nearest one: it is somebody's data.
                if (!known) r.choices.push_back(format(L"%lld", (long long)v));
                break;
            }
            case PF_UDTA_FLAGS:
                // One tick per named bit, below the numbers: thirty flags among a dozen numbers bury the numbers.
                // Bits the field does not name stay as they are and are not shown.
                for (int o = 0; o < pf_udta_field_option_count(at.field); ++o) {
                    int mask = 0;
                    const char* name = pf_udta_field_option(at.field, o, &mask);
                    Field t;
                    t.kind = Field::Flag;
                    t.id = kFlagBase + int(k) * kFlagStride + o;
                    t.label = name ? widen(name) : L"?";
                    t.group = r.label;
                    flags.push_back(t);
                }
                continue;
            default: {
                r.kind = Field::Number;
                // The field's own width is the ceiling: 70000 in a two-byte field is not an edit, it is corruption.
                const int bytes = pf_udta_field_width(at.field);
                r.hi = bytes >= 4 ? 0x7FFFFFFF : (int64_t(1) << (8 * bytes)) - 1;
                if (isCost(at.field)) r.hi *= kCostScale;
                break;
            }
            }
            rows.push_back(r);
        }
        rows.insert(rows.end(), flags.begin(), flags.end());
        return rows;
    }

    int64_t read(int unit, const Field& f) const override {
        if (f.kind == Field::Flag) {
            int64_t mask = 0;
            const Cell& at = flagCell(f, mask);
            return (value(at.field, unit, at.component) & mask) ? 1 : 0;
        }
        const Cell& at = cells_[size_t(f.id)];
        const int64_t v = value(at.field, unit, at.component);
        if (isCost(at.field)) return v * kCostScale;
        if (f.kind != Field::Choice) return v;
        for (int o = 0; o < pf_udta_field_option_count(at.field); ++o) {
            int ov = 0;
            pf_udta_field_option(at.field, o, &ov);
            if (ov == v) return o;
        }
        return pf_udta_field_option_count(at.field);  // the unnamed value's own choice
    }

    void write(int unit, const Field& f, int64_t v) override {
        if (f.kind == Field::Flag) {
            int64_t mask = 0;
            const Cell& at = flagCell(f, mask);
            const int64_t held = value(at.field, unit, at.component);
            // Only this bit moves; whatever else the mask holds, named or not, stays.
            set(at.field, unit, at.component, v ? (held | mask) : (held & ~mask));
            return;
        }
        const Cell& at = cells_[size_t(f.id)];
        if (isCost(at.field)) v = (v + kCostScale / 2) / kCostScale;  // rounded: 649 is 650, not 640
        else if (f.kind == Field::Choice) {
            if (v >= pf_udta_field_option_count(at.field)) return;  // the unnamed value: unchanged
            int ov = 0;
            pf_udta_field_option(at.field, int(v), &ov);
            v = ov;
        }
        set(at.field, unit, at.component, v);
    }

    bool fieldChanged(int unit, const Field& f) const override {
        if (f.kind == Field::Flag) {
            int64_t mask = 0;
            const Cell& at = flagCell(f, mask);
            return (value(at.field, unit, at.component) & mask) != (pf_udta_default_field(at.field, unit, at.component) & mask);
        }
        const Cell& at = cells_[size_t(f.id)];
        return value(at.field, unit, at.component) != pf_udta_default_field(at.field, unit, at.component);
    }

    void fieldReset(int unit, const Field& f) override {
        if (f.kind == Field::Flag) {
            int64_t mask = 0;
            const Cell& at = flagCell(f, mask);
            const int64_t held = value(at.field, unit, at.component);
            set(at.field, unit, at.component, (held & ~mask) | (pf_udta_default_field(at.field, unit, at.component) & mask));
            return;
        }
        const Cell& at = cells_[size_t(f.id)];
        set(at.field, unit, at.component, pf_udta_default_field(at.field, unit, at.component));
    }

    // Not "edited in this window": a map that came with a changed Footman has a changed Footman.
    bool changed(int unit) const override {
        for (const Cell& c : cells_)
            if (unit < pf_udta_field_units(c.field) && value(c.field, unit, c.component) != pf_udta_default_field(c.field, unit, c.component)) return true;
        return false;
    }
    bool reset(int unit) override {
        bool any = false;
        for (const Cell& c : cells_) {
            if (unit >= pf_udta_field_units(c.field)) continue;
            const int64_t want = pf_udta_default_field(c.field, unit, c.component);
            if (value(c.field, unit, c.component) == want) continue;
            set(c.field, unit, c.component, want);
            any = true;
        }
        return any;
    }
    void dropEdits() override { edits_.clear(); }

    bool pending() const override { return !edits_.empty() || defaults != defaultsBefore; }
    int apply(pf_map* map, Editor& ed, std::wstring& note) override {
        if (edits_.empty() && defaults == defaultsBefore) return 0;
        ed.Checkpoint("Unit Data");
        // A map with no section gets one, seeded from the game's table, which is what it was using already.
        if (!edits_.empty() && !pf_map_has_unit_data(map)) pf_map_add_unit_data(map);
        // The page showed the game's table while the tick was on, because that is what the game read. Turning it off
        // writes out what was on show, not whatever the ignored section held (commonly zeros for every hero).
        if (defaultsBefore && !defaults) pf_map_reset_unit_data(map);
        for (const auto& [key, v] : edits_) pf_map_set_unit_field(map, key[0], key[1], key[2], v);
        if (defaults != defaultsBefore) {
            if (!pf_map_has_unit_data(map)) pf_map_add_unit_data(map);
            pf_map_set_unit_field(map, 0, 0, 0, defaults ? 1 : 0);
        }
        const int n = int(edits_.size());
        note = format(n == 1 ? pfe::tr(L"%d unit property changed") : pfe::tr(L"%d unit properties changed"), n);
        return 1;
    }

private:
    struct Cell {
        int field, component;
    };
    const Cell& flagCell(const Field& f, int64_t& mask) const {
        const int cell = (f.id - kFlagBase) / kFlagStride, option = (f.id - kFlagBase) % kFlagStride;
        int m = 0;
        pf_udta_field_option(cells_[size_t(cell)].field, option, &m);
        mask = int64_t(uint32_t(m));
        return cells_[size_t(cell)];
    }
    // What the game will read. A map need not carry UDTA, and with the tick on the game ignores the section (131 of 357
    // maps set it over a payload that is zeros for every hero). The tick as it was when the window opened, so the
    // baseline an edit is measured against holds still while the tick is clicked.
    int64_t stored(int field, int unit, int comp) const {
        if (pf_map_has_unit_data(map_) && !defaultsBefore) return pf_map_unit_field(map_, field, unit, comp);
        return pf_udta_default_field(field, unit, comp);
    }
    int64_t value(int field, int unit, int comp) const {
        const auto f = edits_.find({field, unit, comp});
        return f != edits_.end() ? f->second : stored(field, unit, comp);
    }
    void set(int field, int unit, int comp, int64_t v) {
        if (stored(field, unit, comp) == v) edits_.erase({field, unit, comp});
        else edits_[{field, unit, comp}] = v;
    }

    pf_map* map_;
    std::vector<Cell> cells_;
    std::map<std::array<int, 3>, int64_t> edits_;
};

int upgradeCount() {
    int most = 0;
    for (int f = 0; f < pf_ugrd_field_count(); ++f) most = std::max(most, pf_ugrd_field_entries(f));
    return most;
}

class UpgradeModel : public Model {
public:
    explicit UpgradeModel(pf_map* map) : map_(map) {
        for (int f = 0; f < pf_ugrd_field_count(); ++f) {
            if (pf_ugrd_field_entries(f) <= 0) continue;  // not per-upgrade: the flag
            fields_.push_back(f);
            const char* n = pf_ugrd_field_name(f);
            if (n && std::string(n) == "icon") iconField_ = f;
        }
        defaults = defaultsBefore = pf_map_has_upgrade_data(map) && pf_map_upgrade_field(map, 0, 0) != 0;
        title = pfe::tr(L"Upgrades"), plural = L"upgrades", defaultsLabel = pfe::tr(L"Use the game default upgrade table");
        hint = pfe::tr(L"Changed upgrades are marked with a dot. Right-click an upgrade or a field to reset it.");
        resetAllQuestion = [](int n) {
            return format(pfe::tr(L"Put all %d upgrades back to the values Warcraft II uses?\n\nEvery change this map makes to the upgrade table is discarded."), n);
        };
        component = PF_COMPONENT_UGRD;
    }

    int count() const override { return upgradeCount(); }
    std::wstring name(int i) const override {
        const char* n = pf_upgrade_name(i);
        return n ? widen(n) : L"?";
    }
    // An upgrade's artwork is a frame number in UGRD itself, so the list follows an edit to it.
    int icon(int i) const override { return iconField_ >= 0 ? int(value(iconField_, i)) : -1; }

    std::vector<Field> fields(int up) const override {
        std::vector<Field> rows;
        for (size_t k = 0; k < fields_.size(); ++k) {
            const int f = fields_[k];
            if (up >= pf_ugrd_field_entries(f)) continue;
            Field r;
            r.id = int(k);
            r.label = fieldLabel(pf_ugrd_field_name(f));
            const int bytes = pf_ugrd_field_width(f);
            r.hi = bytes >= 4 ? 0x7FFFFFFF : (int64_t(1) << (8 * bytes)) - 1;
            rows.push_back(r);
        }
        return rows;
    }
    int64_t read(int up, const Field& f) const override { return value(fields_[size_t(f.id)], up); }
    void write(int up, const Field& f, int64_t v) override { set(fields_[size_t(f.id)], up, v); }
    bool fieldChanged(int up, const Field& f) const override {
        const int field = fields_[size_t(f.id)];
        return value(field, up) != pf_ugrd_default_field(field, up);
    }
    void fieldReset(int up, const Field& f) override {
        const int field = fields_[size_t(f.id)];
        set(field, up, pf_ugrd_default_field(field, up));
    }
    bool changed(int up) const override {
        for (int f : fields_)
            if (up < pf_ugrd_field_entries(f) && value(f, up) != pf_ugrd_default_field(f, up)) return true;
        return false;
    }
    bool reset(int up) override {
        bool any = false;
        for (int f : fields_) {
            if (up >= pf_ugrd_field_entries(f) || value(f, up) == pf_ugrd_default_field(f, up)) continue;
            set(f, up, pf_ugrd_default_field(f, up));
            any = true;
        }
        return any;
    }
    void dropEdits() override { edits_.clear(); }

    bool pending() const override { return !edits_.empty() || defaults != defaultsBefore; }
    int apply(pf_map* map, Editor& ed, std::wstring& note) override {
        if (edits_.empty() && defaults == defaultsBefore) return 0;
        ed.Checkpoint("Upgrade Data");
        if (!edits_.empty() && !pf_map_has_upgrade_data(map)) pf_map_add_upgrade_data(map);
        if (defaultsBefore && !defaults) pf_map_reset_upgrade_data(map);  // see UnitModel::apply
        for (const auto& [key, v] : edits_) pf_map_set_upgrade_field(map, key[0], key[1], v);
        if (defaults != defaultsBefore) {
            if (!pf_map_has_upgrade_data(map)) pf_map_add_upgrade_data(map);
            pf_map_set_upgrade_field(map, 0, 0, defaults ? 1 : 0);
        }
        const int n = int(edits_.size());
        note = format(n == 1 ? pfe::tr(L"%d upgrade property changed") : pfe::tr(L"%d upgrade properties changed"), n);
        return 1;
    }

private:
    int64_t stored(int f, int u) const {
        if (pf_map_has_upgrade_data(map_) && !defaultsBefore) return pf_map_upgrade_field(map_, f, u);
        return pf_ugrd_default_field(f, u);
    }
    int64_t value(int f, int u) const {
        const auto it = edits_.find({f, u});
        return it != edits_.end() ? it->second : stored(f, u);
    }
    void set(int f, int u, int64_t v) {
        if (stored(f, u) == v) edits_.erase({f, u});
        else edits_[{f, u}] = v;
    }

    pf_map* map_;
    std::vector<int> fields_;
    int iconField_ = -1;
    std::map<std::array<int, 2>, int64_t> edits_;
};

// --------------------------------------------------------------- the form

void popupMenu(draw::View& from, draw::Point at, std::vector<kit::MenuItem> items) {
    if (items.empty()) return;
    contextMenu(from, at, std::move(items), feedbackNameAt(from, at, pfe::tr(L"the Map window")));
}

// The fields of one subject: a form of numbers, choices and ticks, then the flag ticks under a heading each, in
// columns. Right-click on a row's label puts the value back to the game's.
class Detail : public draw::View {
public:
    explicit Detail(Model& m) : m_(m) { add(form_, {}); }

    std::function<void()> onEdited;  // a value changed (the list's marks, the defaults tick)

    void show(int subject) {
        subject_ = subject;
        form_.clear();
        rows_.clear();
        groups_.clear();
        for (const Field& f : m_.fields(subject)) {
            Row r;
            r.field = f;
            switch (f.kind) {
            case Field::Number: {
                auto n = std::make_unique<NumberField>(f.lo, f.hi);
                n->setValue(m_.read(subject, f));
                NumberField* p = n.get();
                n->onValue = [this, f, p](int64_t v) { edited(f, v, p); };
                r.view = std::make_unique<Narrow>(*n, 140);
                r.input = std::move(n);
                break;
            }
            case Field::Bool: {
                auto b = std::make_unique<kit::CheckBox>(L"", m_.read(subject, f) != 0);
                kit::CheckBox* p = b.get();
                b->onChange = [this, f, p](bool on) { edited(f, on ? 1 : 0, p); };
                r.view = std::move(b);
                break;
            }
            case Field::Choice: {
                std::vector<kit::DropdownItem> items;
                for (const std::wstring& c : f.choices) items.push_back({c});
                auto d = std::make_unique<kit::Dropdown>(items, int(m_.read(subject, f)));
                kit::Dropdown* p = d.get();
                d->onChange = [this, f, p](int v) { edited(f, v, p); };
                r.view = std::make_unique<Narrow>(*d, 240);
                r.input = std::move(d);
                break;
            }
            case Field::Flag: {
                auto b = std::make_unique<kit::CheckBox>(f.label, m_.read(subject, f) != 0);
                kit::CheckBox* p = b.get();
                b->setPlainLabel(true);
                b->onChange = [this, f, p](bool on) { edited(f, on ? 1 : 0, p); };
                r.view = std::move(b);
                if (groups_.empty() || groups_.back().name != f.group) groups_.push_back({f.group});
                break;
            }
            }
            if (f.kind == Field::Flag) add(*r.view, {});
            else form_.addRow(f.label, *r.view);
            rows_.push_back(std::move(r));
        }
        marks();
        resized();
    }

    void resized() override {
        const int W = width();
        form_.setFrame({0, 0, W, 0});
        form_.setSize(W, form_.contentHeight());
        int y = form_.contentHeight();
        const int cols = W >= kit::px(560) ? 3 : 2, cw = W / cols, rowH = kit::px(26);
        size_t g = 0;
        int col = 0;
        for (Row& r : rows_) {
            if (r.field.kind != Field::Flag) continue;
            if (g == 0 || groups_[g - 1].name != r.field.group) {
                if (col) y += rowH, col = 0;
                y += kit::px(10);
                groups_[g].top = y;
                y += kit::px(kit::kFormRowH) + kit::px(kit::kFormSectionGap);
                ++g;
            }
            r.view->setFrame({col * cw, y, (col + 1) * cw - kit::px(8), y + rowH});
            if (++col == cols) col = 0, y += rowH;
        }
        if (col) y += rowH;
        y += kit::px(8);
        if (height() != y) setSize(W, y);
    }

    void paint(draw::Canvas& c) override {
        const kit::Theme& t = kit::theme();
        const int rowH = kit::px(kit::kFormRowH);
        for (const Group& g : groups_) {
            c.text({0, g.top, width(), g.top + rowH}, g.name, t.text, draw::kMiddle);
            c.fill({0, g.top + rowH - 1, width(), g.top + rowH}, t.border);
        }
    }

    bool mouse(const draw::MouseEvent& e) override {
        if (e.kind != draw::MouseKind::Down || e.button != 1) return false;
        for (const Row& r : rows_) {
            const draw::Rect f = r.view->frame();
            const bool flag = r.field.kind == Field::Flag;
            // A form row is its label as well as its field.
            const int top = flag ? f.top : f.top - (kit::px(kit::kFormRowH) - kit::px(kit::kFieldH)) / 2;
            const int bottom = flag ? f.bottom : top + kit::px(kit::kFormRowH);
            if (e.pt.y < top || e.pt.y >= bottom || (flag && (e.pt.x < f.left || e.pt.x >= f.right))) continue;
            if (!m_.fieldChanged(subject_, r.field)) return true;
            const Field field = r.field;
            kit::MenuItem reset;
            reset.label = format(pfe::tr(L"Reset %ls to default"), field.label.c_str());
            reset.run = [this, field] {
                m_.fieldReset(subject_, field);
                show(subject_);
                if (onEdited) onEdited();
            };
            popupMenu(*this, e.pt, {reset});
            return true;
        }
        return false;
    }

private:
    struct Row {
        Field field;
        std::unique_ptr<draw::View> input;  // the field itself, when `view` only holds it
        std::unique_ptr<draw::View> view;   // what the form shows
    };
    struct Group {
        std::wstring name;
        int top = 0;
    };

    void edited(const Field& f, int64_t v, draw::View*) {
        m_.write(subject_, f, v);
        marks();
        if (onEdited) onEdited();
    }
    // The rows whose value is not the game's, green.
    void marks() {
        for (Row& r : rows_) {
            const bool ch = m_.fieldChanged(subject_, r.field);
            draw::View* in = r.input ? r.input.get() : r.view.get();
            if (r.field.kind != Field::Flag) form_.setMark(*r.view, ch ? kit::RowMark::Changed : kit::RowMark::Normal);
            if (auto* t = dynamic_cast<kit::TextField*>(in)) t->setChanged(ch);
            else if (auto* d = dynamic_cast<kit::Dropdown*>(in)) d->setChanged(ch);
            else if (auto* b = dynamic_cast<kit::CheckBox*>(in)) b->setChanged(ch);
        }
    }

    Model& m_;
    kit::Form form_;
    std::vector<Row> rows_;
    std::vector<Group> groups_;
    int subject_ = 0;
};

// ---------------------------------------------------------------- the page

class TablePage : public Page {
public:
    TablePage(pf_map* map, std::unique_ptr<Model> model, Icons& icons, int start)
        : map_(map), m_(std::move(model)), icons_(icons), detail_(*m_) {
        defaults_.setLabel(m_->defaultsLabel);
        defaults_.setOn(m_->defaults);
        defaults_.onChange = [this](bool on) { m_->defaults = on; };
        add(defaults_, {});
        resetAll_.setText(L"Reset All...");
        resetAll_.onClick = [this] { resetAll(); };
        import_.setText(L"Import...");
        import_.onClick = [this] {
            if (importSection(map_, m_->component)) {
                m_->dropEdits();
                detail_.show(at_);
                list_.invalidate();
            }
        };
        export_.setText(L"Export...");
        export_.onClick = [this] { exportSection(map_, m_->component); };
        resetAll_.setTip(pfe::tr(L"Put every ") + m_->plural.substr(0, m_->plural.size() - 1) + pfe::tr(L" back to the values Warcraft II uses"));
        add(resetAll_, {});
        add(import_, {});
        add(export_, {});

        list_.setRowHeight(34);
        list_.setCount(m_->count());
        list_.label = [this](int i) { return m_->name(i); };
        list_.paintRow = [this](draw::Canvas& c, int i, draw::Rect r, kit::RowState s) { paintRow(c, i, r, s); };
        list_.onSelect = [this] {
            const int i = list_.cursor();
            if (i >= 0) select(i);
        };
        list_.onContext = [this](int i, draw::Point pt) {
            if (i < 0) return;
            if (i != at_) select(i);
            if (!m_->changed(i)) return;
            kit::MenuItem reset;
            reset.label = format(pfe::tr(L"Reset %ls to default"), m_->name(i).c_str());
            reset.run = [this, i] {
                if (m_->reset(i)) edited(), detail_.show(at_);
            };
            popupMenu(list_, pt, {reset});
        };
        add(list_, {});
        hint_.setText(m_->hint);
        add(hint_, {});
        subject_.setFont(draw::FontDesc{draw::Face::Ui, kit::px(15), true});
        add(subject_, {});
        scroll_.setContent(&detail_);
        add(scroll_, {});
        detail_.onEdited = [this] { edited(); };

        at_ = std::clamp(start, 0, std::max(0, m_->count() - 1));
        list_.selectOnly(at_);
        select(at_);
    }

    void shown() override { list_.ensureVisible(at_); }
    void selectRow(int i) override {
        if (i < 0 || i >= m_->count()) return;
        list_.selectOnly(i);
        list_.ensureVisible(i);
        select(i);
    }

    void resized() override {
        const int W = width(), H = height(), gap = kit::px(8), bh = kit::px(kit::kButtonH);
        defaults_.setFrame({0, 0, std::max(0, W / 2), bh});
        int x = W;
        for (kit::Button* b : {&export_, &import_, &resetAll_}) {
            const int bw = kit::px(100);
            b->setFrame({x - bw, 0, x, bh});
            x -= bw + gap;
        }
        const int top = bh + kit::px(12), listW = std::min(kit::px(300), W / 3);
        const int hintH = hint_.heightFor(W);
        list_.setFrame({0, top, listW, H - hintH - gap});
        hint_.setFrame({0, H - hintH, W, H});
        const int dx = listW + kit::px(20);
        subject_.setFrame({dx, top, W, top + kit::px(28)});
        scroll_.setFrame({dx, top + kit::px(36), W, H - hintH - gap});
        detail_.setSize(scroll_.viewportWidth() > 0 ? scroll_.viewportWidth() : W - dx, detail_.height());
    }
    void paint(draw::Canvas& c) override {
        // The list's frame, as a panel in a page.
        const kit::Theme& t = kit::theme();
        const draw::Rect r = list_.frame();
        c.frame({r.left - 1, r.top - 1, r.right + 1, r.bottom + 1}, t.border);
    }

    int apply(pf_map* map, Editor& ed, std::wstring& note, Outcome&) override { return m_->apply(map, ed, note); }
    bool edited() const override { return m_->pending(); }

private:
    void select(int i) {
        at_ = i;
        subject_.setText(m_->name(i));
        detail_.show(i);
        scroll_.setOffset(0, scroll_.offsetY());
    }

    // An edit that the game would not read with the tick on: the person typing it has said which of the two they
    // want, so the tick is what gives (and says so). Only ever cleared here, never set.
    void edited() {
        list_.invalidate();
        if (m_->defaults && m_->changed(at_)) {
            m_->defaults = false;
            defaults_.setOn(false);
            hint_.setText(L"Cleared \"" + m_->defaultsLabel + L"\", or this change would not reach the game.");
            hint_.setTone(kit::LabelTone::Warn);
        }
    }

    void resetAll() {
        const int n = m_->changedCount();
        if (n <= 0) return message(m_->title, pfe::tr(L"Nothing to reset. This map already uses the values Warcraft II uses."));
        // Cancel is the default: this throws away every change the map makes to the table.
        if (ask(m_->title, m_->resetAllQuestion(n), {{pfe::tr(L"&Reset All"), 1}, {pfe::tr(L"Cancel"), 0, true, true}}) != 1) return;
        m_->resetAll();
        list_.invalidate();
        detail_.show(at_);
    }

    void paintRow(draw::Canvas& c, int i, draw::Rect r, kit::RowState s) {
        const kit::Theme& t = kit::theme();
        if (s.selected) {
            c.fill(r, t.sel);
            c.fill({r.left, r.top, r.left + kit::px(2), r.bottom}, t.accent);
        } else if (s.hot) {
            c.fill(r, t.rowHot);
        }
        int x = r.left + kit::px(8);
        const int ih = r.height() - kit::px(6), iw = ih * 46 / 38;
        if (draw::Bitmap* b = icons_.frame(m_->icon(i))) {
            const int y = r.top + (r.height() - ih) / 2;
            c.bitmap(*b, {0, 0, b->width(), b->height()}, {x, y, x + iw, y + ih}, true);
        }
        x += iw + kit::px(8);
        const bool changed = m_->changed(i);
        const int dot = kit::px(8);
        c.text({x, r.top, r.right - dot - kit::px(16), r.bottom}, m_->name(i), changed ? t.good : s.selected ? t.accent : t.text,
               draw::kMiddle | draw::kEllipsis);
        if (changed) {
            const int dx = r.right - dot - kit::px(10), dy = r.top + (r.height() - dot) / 2;
            c.ellipse({dx, dy, dx + dot, dy + dot}, t.accent, t.accent);
        }
        if (s.focused) c.frame(r, t.accent);
    }

    pf_map* map_;
    std::unique_ptr<Model> m_;
    Icons& icons_;
    kit::CheckBox defaults_{L""};
    kit::Button resetAll_, import_, export_;
    kit::ListView list_;
    Note hint_;
    kit::Label subject_;
    kit::ScrollView scroll_;
    Detail detail_;
    int at_ = 0;
};

// ------------------------------------------------------------- restrictions
//
// ALOW: six blocks of 32 bits per player. One block at a time, every player a column, every bit a row: what a mapper
// opens it for is "who may build what", which is a comparison across the players.

constexpr int64_t kEverything = int64_t(0xFFFFFFFFu);

// What the game reads for a map with no ALOW, per block: the core's, because two of the six blocks are not
// "allowed" flags and all-ones there would show a lie and then save it.
int64_t allowDefault(int block) {
    const int64_t v = pf_alow_default(block);
    return v < 0 ? kEverything : v;
}

class AllowGrid : public draw::View {
public:
    std::function<bool(int bit, int col)> get;
    std::function<bool(int bit, int col)> changedAt;
    std::function<void(int bit, int col, bool on)> set;
    std::function<std::wstring(int bit)> bitName;
    std::function<void()> onEdited;

    static int labelW() { return kit::px(230); }
    static int headerH() { return kit::px(52); }
    static int rowH() { return kit::px(26); }
    int colW() const { return std::max(kit::px(64), (width() - labelW()) / std::max(1, cols())); }
    static int cols() { return int(playerSlots().size()); }

    int fitHeight() const { return headerH() + 33 * rowH() + kit::px(4); }

    void paint(draw::Canvas& c) override {
        const kit::Theme& t = kit::theme();
        const int cw = colW();
        // The header: each player's colour and number, the bit names' column empty.
        for (int k = 0; k < cols(); ++k) {
            const int slot = playerSlots()[size_t(k)];
            const int x = labelW() + k * cw;
            if (k == hotCol_ && hotRow_ < 0) c.roundBox({x + 2, 2, x + cw - 2, headerH() - 2}, t.rowHot, t.rowHot, float(kit::px(6)));
            const int s = kit::px(14);
            c.roundBox({x + (cw - s) / 2, kit::px(8), x + (cw + s) / 2, kit::px(8) + s}, playerColor(slot), t.borderStrong, 2.0f);
            c.text({x, kit::px(26), x + cw, headerH() - kit::px(4)}, slot == 15 ? std::wstring(L"Neutral") : format(L"Player %d", slot + 1), t.dim,
                   draw::kCenter | draw::kMiddle | draw::kEllipsis);
        }
        c.fill({0, headerH() - 1, labelW() + cols() * cw, headerH()}, t.border);
        for (int bit = 0; bit < 32; ++bit) {
            const int y = headerH() + bit * rowH();
            if (bit == hotRow_) c.fill({0, y, labelW() + cols() * cw, y + rowH()}, t.rowHot);
            const std::wstring name = bitName(bit);
            const bool unknown = name.rfind(L"bit ", 0) == 0;
            c.text({kit::px(8), y, labelW() - kit::px(8), y + rowH()}, name, unknown ? t.faint : t.text, draw::kMiddle | draw::kEllipsis);
            for (int k = 0; k < cols(); ++k) {
                const int x = labelW() + k * cw;
                if (k == hotCol_ && bit != hotRow_) c.fill({x, y, x + cw, y + rowH()}, t.rowHot, 110);
                drawBox(c, {x + (cw - kit::px(16)) / 2, y + (rowH() - kit::px(16)) / 2}, get(bit, k), changedAt(bit, k),
                        hasFocus() && bit == curRow_ && k == curCol_);
            }
        }
        // The count of each column, under it.
        const int fy = headerH() + 32 * rowH();
        c.fill({0, fy, labelW() + cols() * cw, fy + 1}, t.border);
        c.text({kit::px(8), fy, labelW(), fy + rowH()}, L"Ticked", t.dim, draw::kMiddle);
        for (int k = 0; k < cols(); ++k) {
            int on = 0;
            for (int bit = 0; bit < 32; ++bit) on += get(bit, k) ? 1 : 0;
            const int x = labelW() + k * cw;
            c.text({x, fy, x + cw, fy + rowH()}, format(L"%d of 32", on), t.dim, draw::kCenter | draw::kMiddle);
        }
    }

    bool mouse(const draw::MouseEvent& e) override {
        int bit = -1, col = -1;
        hit(e.pt, bit, col);
        switch (e.kind) {
        case draw::MouseKind::Move:
            if (bit != hotRow_ || col != hotCol_) hotRow_ = bit, hotCol_ = col, invalidate();
            if (painting_ && bit >= 0 && col >= 0 && get(bit, col) != paintTo_) set(bit, col, paintTo_), edited();
            return painting_;
        case draw::MouseKind::Leave:
            hotRow_ = hotCol_ = -1, invalidate();
            return false;
        case draw::MouseKind::Down:
        case draw::MouseKind::DoubleClick:
            if (e.button != 0) return false;
            if (bit >= 0 && col >= 0) {
                // A drag paints the same state over the cells it crosses.
                paintTo_ = !get(bit, col);
                set(bit, col, paintTo_);
                painting_ = true;
                curRow_ = bit, curCol_ = col;
                host()->capture(*this, true);
            } else if (col >= 0) {
                fillColumn(col);
            } else if (bit >= 0) {
                fillRow(bit);
            } else {
                return false;
            }
            edited();
            return true;
        case draw::MouseKind::Up:
            if (painting_) painting_ = false, host()->capture(*this, false);
            return true;
        default: return false;
        }
    }
    void captureLost() override { painting_ = false; }

    bool key(const draw::KeyEvent& e) override {
        if (!e.down) return false;
        switch (e.key) {
        case draw::Key::Up: curRow_ = std::max(0, curRow_ - 1); break;
        case draw::Key::Down: curRow_ = std::min(31, curRow_ + 1); break;
        case draw::Key::Left: curCol_ = std::max(0, curCol_ - 1); break;
        case draw::Key::Right: curCol_ = std::min(cols() - 1, curCol_ + 1); break;
        case draw::Key::Space:
            set(curRow_, curCol_, !get(curRow_, curCol_));
            edited();
            break;
        default: return false;
        }
        invalidate();
        return true;
    }
    std::wstring tip(draw::Point p) override {
        int bit = -1, col = -1;
        hit(p, bit, col);
        if (col >= 0 && bit < 0) return playerName(playerSlots()[size_t(col)]) + L"\nClick to tick every row, or none";
        if (bit >= 0 && col < 0) return pfe::tr(L"Click to tick this row for every player, or for none");
        return {};
    }
    draw::Cursor cursor(draw::Point p) override {
        int bit = -1, col = -1;
        hit(p, bit, col);
        return bit >= 0 || col >= 0 ? draw::Cursor::Hand : draw::Cursor::Arrow;
    }
    bool focusable() const override { return true; }
    void focusChanged(bool) override { invalidate(); }

private:
    void hit(draw::Point p, int& bit, int& col) const {
        bit = col = -1;
        const int cw = colW();
        if (p.x >= labelW() && p.x < labelW() + cols() * cw) col = (p.x - labelW()) / cw;
        if (p.y >= headerH() && p.y < headerH() + 32 * rowH()) bit = (p.y - headerH()) / rowH();
        if (p.y >= headerH() + 32 * rowH()) bit = col = -1;  // the counts
    }
    void fillColumn(int col) {
        bool all = true;
        for (int b = 0; b < 32; ++b) all = all && get(b, col);
        for (int b = 0; b < 32; ++b) set(b, col, !all);
    }
    void fillRow(int bit) {
        bool all = true;
        for (int k = 0; k < cols(); ++k) all = all && get(bit, k);
        for (int k = 0; k < cols(); ++k) set(bit, k, !all);
    }
    void edited() {
        invalidate();
        if (onEdited) onEdited();
    }
    static void drawBox(draw::Canvas& c, draw::Point at, bool on, bool changed, bool focus) {
        const kit::Theme& t = kit::theme();
        const int s = kit::px(16);
        const draw::Rect r{at.x, at.y, at.x + s, at.y + s};
        const draw::Color line = changed ? t.good : on ? t.accentLine : t.borderHot;
        c.roundBox(r, on ? (changed ? t.goodFill : t.accentFill) : t.ctl, line, 3.0f, changed ? 2 : 1);
        if (on) c.icon(r, int(UiIcon::Check), changed ? t.good : t.onText, kit::px(14));
        if (focus) c.frame({r.left - 3, r.top - 3, r.right + 3, r.bottom + 3}, t.accent);
    }

    int hotRow_ = -1, hotCol_ = -1, curRow_ = 0, curCol_ = 0;
    bool painting_ = false, paintTo_ = false;
};

class RestrictionsPage : public Page {
public:
    explicit RestrictionsPage(pf_map* map) : map_(map) {
        reread();
        // A map with no section is using the game's defaults, which is exactly what the tick says.
        defaults_ = !present_;
        defaultsBox_.setLabel(pfe::tr(L"Use the game default restrictions"));
        defaultsBox_.setOn(defaults_);
        defaultsBox_.onChange = [this](bool on) {
            defaults_ = on;
            // Ticking it is also the reset: the ticks show what the map will play as, and with no section that is
            // the game's table.
            if (on) {
                for (int b = 0; b < 6; ++b)
                    for (int p = 0; p < 16; ++p) bits_[b][p] = allowDefault(b);
                grid_.invalidate();
            }
        };
        add(defaultsBox_, {});
        import_.setText(L"Import...");
        import_.onClick = [this] {
            if (!importSection(map_, PF_COMPONENT_ALOW)) return;
            // The whole table was replaced: read it again, `before_` too, or OK would write the old ticks back.
            reread();
            fillBlocks();
            grid_.invalidate();
        };
        export_.setText(L"Export...");
        export_.onClick = [this] { exportSection(map_, PF_COMPONENT_ALOW); };
        add(import_, {});
        add(export_, {});
        whatLabel_.setText(L"What");
        whatLabel_.setTone(kit::LabelTone::Dim);
        add(whatLabel_, {});
        blocks_.onChange = [this](int row) {
            if (row < 0 || row >= int(shown_.size())) return;
            block_ = shown_[size_t(row)];
            refreshMeaning();
            grid_.invalidate();
        };
        add(blocks_, {});
        add(meaning_, {});
        meaning_.setTone(kit::LabelTone::Dim);
        fillBlocks();

        grid_.get = [this](int bit, int col) { return (bits_[block_][playerSlots()[size_t(col)]] >> bit & 1) != 0; };
        grid_.changedAt = [this](int bit, int col) {
            const int p = playerSlots()[size_t(col)];
            return ((bits_[block_][p] ^ before_[block_][p]) >> bit & 1) != 0;
        };
        grid_.set = [this](int bit, int col, bool on) {
            int64_t& m = bits_[block_][playerSlots()[size_t(col)]];
            if (on) m |= int64_t(1) << bit;
            else m &= ~(int64_t(1) << bit);
        };
        grid_.bitName = [this](int bit) {
            const char* n = pf_alow_bit_name(block_, bit);
            // Blizzard left gaps: a row for a bit with no known meaning is honest, and leaving it out would hide it.
            return n ? widen(n) : format(pfe::tr(L"bit %d"), bit);
        };
        grid_.onEdited = [this] { syncDefaults(); };
        scroll_.setHorizontal(true);
        scroll_.setContent(&grid_);
        add(scroll_, {});
    }

    void resized() override {
        const int W = width(), H = height(), bh = kit::px(kit::kButtonH), gap = kit::px(8);
        defaultsBox_.setFrame({0, 0, W / 2, bh});
        export_.setFrame({W - kit::px(100), 0, W, bh});
        import_.setFrame({W - kit::px(200) - gap, 0, W - kit::px(100) - gap, bh});
        int y = bh + kit::px(12);
        const int fh = kit::px(kit::kFieldH);
        whatLabel_.setFrame({0, y, kit::px(60), y + fh});
        blocks_.setFrame({kit::px(60), y, kit::px(300), y + fh});
        meaning_.setFrame({kit::px(316), y, W, y + fh});
        y += fh + kit::px(12);
        scroll_.setFrame({0, y, W, H});
        const int gw = std::max(W - kit::px(12), AllowGrid::labelW() + AllowGrid::cols() * kit::px(64));
        grid_.setSize(gw, grid_.fitHeight());
    }

    bool edited() const override {
        if ((pf_map_has_restrictions(map_) != 0) != !defaults_) return true;
        for (int b = 0; b < 6; ++b)
            for (int p = 0; p < 16; ++p)
                if (bits_[b][p] != before_[b][p]) return true;
        return false;
    }
    int apply(pf_map* map, Editor& ed, std::wstring& note, Outcome&) override {
        // Nothing moved: no checkpoint and no section. A map with no ALOW must not be given one by looking at the
        // page, which is the promise that lets the page be editable at all.
        const bool has = pf_map_has_restrictions(map) != 0, want = !defaults_;
        bool any = false;
        for (int b = 0; b < 6 && !any; ++b)
            for (int p = 0; p < 16; ++p)
                if (bits_[b][p] != before_[b][p]) any = true;
        if (!any && has == want) return 0;
        if (!want) {
            ed.Checkpoint("Restrictions");
            // The game's defaults are the absence of the section, not a section holding the open table.
            pf_map_clear_restrictions(map);
            note = pfe::tr(L"Restrictions removed; the map uses the game defaults");
            return 1;
        }
        int touched = 0;
        for (int b = 0; b < 6; ++b)
            for (int p = 0; p < 16; ++p) {
                const int64_t now = has ? pf_map_allow(map, b, p) : allowDefault(b);
                if (now != bits_[b][p]) ++touched;
            }
        if (touched == 0 && has) return 0;
        ed.Checkpoint("Restrictions");
        // Seeded with the game's table, which is how a map with no section already plays.
        if (!has) pf_map_add_restrictions(map);
        for (int b = 0; b < 6; ++b)
            for (int p = 0; p < 16; ++p)
                if (pf_map_allow(map, b, p) != bits_[b][p]) pf_map_set_allow(map, b, p, bits_[b][p]);
        note = touched ? format(touched == 1 ? pfe::tr(L"%d restriction set changed") : pfe::tr(L"%d restriction sets changed"), touched)
                       : std::wstring(pfe::tr(L"Restrictions added, none set yet"));
        return 1;
    }

private:
    void reread() {
        // What the game will read: with no section the core answers -1, and every bit unset is the opposite of true.
        present_ = pf_map_has_restrictions(map_) != 0;
        for (int b = 0; b < 6; ++b)
            for (int p = 0; p < 16; ++p) bits_[b][p] = before_[b][p] = present_ ? pf_map_allow(map_, b, p) : allowDefault(b);
    }

    // Not all six blocks: the two "researching" ones say what a player is part-way through at the first tick, and of
    // the 40 corpus maps with an ALOW, 39 hold zero in both (the one exception writes all-ones everywhere, the bug
    // overrides/alow_defaults.cpp avoids). Hidden only while the map agrees they are unused.
    void fillBlocks() {
        shown_.clear();
        for (int b = 0; b < 6; ++b) {
            const bool researching = b == 3 || b == 5;
            bool used = false;
            for (int p = 0; p < 16 && researching; ++p) used = used || bits_[b][p] != allowDefault(b);
            if (!researching || used) shown_.push_back(b);
        }
        std::vector<kit::DropdownItem> items;
        int at = 0;
        for (size_t i = 0; i < shown_.size(); ++i) {
            items.push_back({fieldLabel(pf_alow_block_name(shown_[i]))});
            if (shown_[i] == block_) at = int(i);
        }
        blocks_.setItems(items);
        blocks_.setValue(at);
        block_ = shown_.empty() ? 0 : shown_[size_t(at)];
        refreshMeaning();
    }
    // Only three of the six blocks say "allowed".
    void refreshMeaning() {
        meaning_.setText(block_ == 1 ? L"Ticked means already known." : block_ == 3 || block_ == 5 ? L"Ticked means part-researched." : L"Ticked means allowed.");
    }
    // The defaults tick comes off once the table stops matching it; it is only ever cleared here, never set.
    void syncDefaults() {
        if (!defaults_) return;
        for (int b = 0; b < 6; ++b)
            for (int p = 0; p < 16; ++p)
                if (bits_[b][p] != allowDefault(b)) {
                    defaults_ = false;
                    defaultsBox_.setOn(false);
                    return;
                }
    }

    pf_map* map_;
    int64_t bits_[6][16] = {}, before_[6][16] = {};
    bool present_ = false, defaults_ = false;
    int block_ = 0;
    std::vector<int> shown_;
    kit::CheckBox defaultsBox_{L""};
    kit::Button import_, export_;
    kit::Label whatLabel_, meaning_;
    kit::Dropdown blocks_;
    kit::ScrollView scroll_;
    AllowGrid grid_;
};

}  // namespace

std::unique_ptr<Page> makeUnitsPage(pf_map* map, Icons& icons, int startUnit) {
    return std::make_unique<TablePage>(map, std::make_unique<UnitModel>(map), icons, startUnit);
}
std::unique_ptr<Page> makeUpgradesPage(pf_map* map, Icons& icons) {
    return std::make_unique<TablePage>(map, std::make_unique<UpgradeModel>(map), icons, 0);
}
std::unique_ptr<Page> makeRestrictionsPage(pf_map* map) { return std::make_unique<RestrictionsPage>(map); }

}  // namespace pfapp::mapwin

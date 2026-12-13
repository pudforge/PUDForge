// The Units and Upgrades workspaces of a mod project (docs/MOD_PROJECTS.md 3.6; RuneFoundry's Units and Upgrades tabs;
// StarDraft's Data workspace, DAT-1 to DAT-10): the project's Rez/unitdata.dat or Rez/upgrades.dat as the map's Data
// workspace shows a map's tables (table_view.h), one subject at a time with search and Changed.
//
// The table is a working copy: Apply writes it as one step of the project's history, with RuneFoundry's mirrors (a
// unit change reaches Rez/unitdato.dat and the unit tables of the project's maps; dat_table.h), and a table that is the
// game's again leaves no file in the project (DAT-88).

#include <algorithm>
#include <map>

#include "label.h"
#include "main_window.h"
#include "mods/dat_table.h"
#include "mods/mod_workspaces.h"
#include "table_view.h"
#include "text.h"
#include "theme.h"
#include "ui_text.h"

namespace pfapp {
namespace mods = pfe::mods;
namespace kit = ui::kit;

namespace {

// A field's id packs the row and, for a flag, the bit's option.
constexpr int kStride = 64;

class DatModel : public TableModel {
public:
    explicit DatModel(mods::DatTable& t) : t_(t) {}

    int count() const override { return t_.isOpen() ? t_.records() : 0; }
    std::wstring name(int i) const override { return widen(t_.recordName(i)); }
    int icon(int i) const override { return t_.recordIcon(i); }

    std::vector<TableField> fields(int i) const override {
        std::vector<TableField> out;
        const auto& rows = t_.rows();
        for (size_t r = 0; r < rows.size(); ++r) {
            const mods::DatRow& row = rows[r];
            if (!t_.has(row, i)) continue;
            TableField f;
            f.id = int(r) * kStride;
            f.label = trEnglish(row.label);
            f.readOnly = !row.editable;
            f.tip = row.help.empty() ? std::wstring() : trEnglish(row.help);
            switch (row.control) {
            case mods::DatControl::Number:
                f.kind = TableField::Number;
                f.hi = row.hi;
                if (!row.editable) f.tip = pfe::tr(L"Frame numbers of the game's art: shown, not changed here");
                else if (row.scale > 1) f.tip = format(pfe::tr(L"Kept in steps of %d"), row.scale);
                out.push_back(f);
                break;
            case mods::DatControl::Toggle:
                f.kind = TableField::Bool;
                out.push_back(f);
                break;
            case mods::DatControl::Choice:
                f.kind = TableField::Choice;
                for (const mods::DatOption& o : row.options) f.choices.push_back(trEnglish(o.name));
                // A value the game uses that has no name: shown as its number, kept until another is chosen.
                if (t_.choice(row, i) >= int(row.options.size())) f.choices.push_back(format(pfe::tr(L"Value %u"), t_.raw(row, i)));
                out.push_back(f);
                break;
            case mods::DatControl::Flags:
                for (size_t o = 0; o < row.options.size(); ++o) {
                    TableField b;
                    b.kind = TableField::Flag;
                    b.id = int(r) * kStride + int(o) + 1;
                    b.label = trEnglish(row.options[o].name);
                    b.group = trEnglish(row.label);
                    b.readOnly = !row.editable;
                    b.uncertain = !row.options[o].certain;
                    out.push_back(b);
                }
                break;
            }
        }
        return out;
    }

    int64_t read(int i, const TableField& f) const override {
        const mods::DatRow& row = rowOf(f);
        switch (row.control) {
        case mods::DatControl::Choice: return t_.choice(row, i);
        case mods::DatControl::Flags: return t_.bit(row, i, optionOf(f)) ? 1 : 0;
        default: return t_.value(row, i);
        }
    }

    bool write(int i, const TableField& f, int64_t v, std::wstring& why) override {
        const mods::DatRow& row = rowOf(f);
        std::string error;
        bool ok = false;
        switch (row.control) {
        case mods::DatControl::Choice: ok = t_.setChoice(row, i, int(v), error); break;
        case mods::DatControl::Flags: ok = t_.setBit(row, i, optionOf(f), v != 0, error); break;
        default: ok = t_.setValue(row, i, v, error); break;
        }
        if (!ok) why = trEnglish(error);
        return ok;
    }

    bool fieldChanged(int i, const TableField& f) const override {
        const mods::DatRow& row = rowOf(f);
        return row.control == mods::DatControl::Flags ? t_.bitChanged(row, i, optionOf(f)) : t_.fieldChanged(row, i);
    }
    void fieldReset(int i, const TableField& f) override {
        const mods::DatRow& row = rowOf(f);
        if (row.control == mods::DatControl::Flags) t_.resetBit(row, i, optionOf(f));
        else t_.resetField(row, i);
    }
    bool changed(int i) const override { return t_.recordChanged(i); }
    bool reset(int i) override { return t_.resetRecord(i); }

private:
    const mods::DatRow& rowOf(const TableField& f) const { return t_.rows()[size_t(f.id / kStride)]; }
    static int optionOf(const TableField& f) { return f.id % kStride - 1; }

    mods::DatTable& t_;
};

class DatWorkspace : public WorkspacePage {
public:
    DatWorkspace(Document& d, int kind)
        : doc_(d), kind_(kind), model_(table_), view_(model_, [this](int id) { return icon(id); }, true) {
        view_.setSearchCue(kind == PF_DAT_UNITS ? pfe::tr(L"Search the units") : pfe::tr(L"Search the upgrades"));
        view_.onEdited = [this] { edited_(); };
        view_.onRefused = [this](const std::wstring& why) {
            app().status(why, 1);
            view_.reread();
        };
        add(view_, {});
        note_.setTone(kit::LabelTone::Dim);
        add(note_, {});
        none_.setWrap(true);
        none_.setTone(kit::LabelTone::Dim);
        add(none_, {});
        load();
    }

    bool edited() const override { return table_.isOpen() && table_.edited(); }
    std::wstring applyTip() const override {
        return format(pfe::tr(L"Write the changes to %ls in the project"), widen(mods::datPath(kind_)).c_str());
    }
    void focusFirst() override { view_.focusList(); }

    void apply() override {
        if (!edited()) return;
        ProjectTab& t = *doc_.project;
        const mods::GameFiles game = projectGameFiles();
        std::vector<std::string> notes;
        const std::string name = kind_ == PF_DAT_UNITS ? "Edit Units" : "Edit Upgrades";
        const bool ok = projectChange(doc_, name, mods::datSavePaths(t.project, kind_),
                                      [&](std::string& error) { return mods::saveDatTable(t.project, game, table_, notes, error); }, {});
        if (!ok) return;
        table_.markSaved();
        seen_ = t.revision;
        std::wstring done = format(pfe::tr(L"Wrote %ls"), widen(mods::datPath(kind_)).c_str());
        if (!table_.differsFromStock()) done = format(pfe::tr(L"Wrote %ls, which is the game's again, so the project leaves it out"), widen(mods::datPath(kind_)).c_str());
        for (const std::string& n : notes) done += L"; " + trEnglish(n);
        app().status(done);
        summary();
    }

    void revert() override {
        if (!table_.isOpen()) return;
        table_.revert();
        view_.reread();
        summary();
    }

    void resized() override {
        const int W = width(), H = height(), nh = kit::px(24);
        view_.setFrame({0, 0, W, H - nh - kit::px(6)});
        note_.setFrame({0, H - nh, W, H});
        none_.setFrame({0, 0, W, kit::px(80)});
    }

    void paint(draw::Canvas&) override {
        // Another page's change or an undo since the table was read: read it again (changes not applied stay).
        if (doc_.project->revision != seen_ && !edited() && !reloading_) {
            reloading_ = true;
            app().later([this] {
                reloading_ = false;
                load();
            });
        }
    }

private:
    void load() {
        seen_ = doc_.project->revision;
        sheetsTried_ = false;
        iconCache_.clear();
        std::string error;
        const bool ok = mods::loadDatTable(doc_.project->project, projectGameFiles(), kind_, table_, error);
        view_.setVisible(ok);
        note_.setVisible(ok);
        none_.setVisible(!ok);
        if (!ok)
            none_.setText(format(pfe::tr(L"%ls cannot be read: %ls\n\nSelect Warcraft II Remastered (Tools > Warcraft II Data): the project starts from its files."),
                                 widen(mods::datPath(kind_)).c_str(), trEnglish(error).c_str()));
        view_.reread();
        summary();
    }

    // The HD portraits the game draws (the project's, Icons' changes included), read when the list first asks.
    draw::Bitmap* icon(int id) {
        if (id < 0) return nullptr;
        auto it = iconCache_.find(id);
        if (it != iconCache_.end()) return it->second.get();
        if (!sheetsTried_) {
            sheetsTried_ = true;
            std::string error;
            sheets_.load(doc_.project->project, projectGameFiles(), error);
        }
        auto b = std::make_unique<draw::Bitmap>();
        mods::RgbaPicture p;
        if (sheets_.picture(id, 0, false, p)) toBitmap(p, *b);
        else b.reset();
        draw::Bitmap* out = b.get();
        iconCache_[id] = std::move(b);
        return out;
    }

    void edited_() {
        summary();
        if (app().main) app().main->invalidate();  // (the rail's dot and the Apply bar)
    }

    void summary() {
        if (!table_.isOpen()) return;
        const int n = table_.changedRecords();
        const wchar_t* what = kind_ == PF_DAT_UNITS ? L"unit" : L"upgrade";
        const wchar_t* whats = kind_ == PF_DAT_UNITS ? L"units" : L"upgrades";
        std::wstring s = n == 0 ? std::wstring(pfe::tr(L"The game's own values"))
                                : format(pfe::tr(L"%ls differ from the game's"), plural(n, what, whats).c_str());
        if (edited()) s += L"  " + std::wstring(pfe::tr(L"(not applied)"));
        note_.setText(s);
    }

    Document& doc_;
    int kind_;
    mods::DatTable table_;
    DatModel model_;
    mods::IconSheets sheets_;
    bool sheetsTried_ = false;
    std::map<int, std::unique_ptr<draw::Bitmap>> iconCache_;
    TableView view_;
    kit::Label note_, none_;
    int seen_ = 0;
    bool reloading_ = false;
};

}  // namespace

std::unique_ptr<WorkspacePage> makeDatWorkspace(Document& d, int kind) { return std::make_unique<DatWorkspace>(d, kind); }

}  // namespace pfapp

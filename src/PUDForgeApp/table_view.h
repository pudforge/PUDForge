#pragma once
// A table of subjects (units, upgrades) and the fields of the chosen one: the list down the left with each subject's
// icon and the changed dot, everything about the chosen one as a form on the right (numbers, choices, ticks, then the
// flag ticks under a heading each), and right-click to put a field or a subject back to the game's.
//
// One view for the map's Units and Upgrades pages (map_window_tables.cpp: a map's UDTA and UGRD) and a mod project's
// Units and Upgrades workspaces (mods/dat_workspace.cpp: unitdata.dat and upgrades.dat). What the values are and where
// they go is the model's.

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "app.h"
#include "check_box.h"
#include "form.h"
#include "label.h"
#include "list_view.h"
#include "scroll_view.h"
#include "text_field.h"
#include "view.h"

namespace pfapp {

struct TableField {
    enum Kind { Number, Bool, Choice, Flag } kind = Number;
    int id = 0;  // the model's own
    std::wstring label;
    std::wstring group;                 // Flag: the name of the field the bit is in
    std::vector<std::wstring> choices;  // Choice
    int64_t lo = 0, hi = 0;             // Number
    bool readOnly = false;              // shown, not changed here
    bool uncertain = false;             // Flag: the name fits the data badly; shown dim
    std::wstring tip;                   // what the field does; empty: nothing
};

class TableModel {
public:
    virtual ~TableModel() = default;
    virtual int count() const = 0;
    virtual std::wstring name(int i) const = 0;
    virtual int icon(int i) const = 0;  // a frame of the icon sheet; -1: none
    virtual std::vector<TableField> fields(int i) const = 0;
    // A Choice reads as the index of its choice, a Bool or a Flag as 0 or 1.
    virtual int64_t read(int i, const TableField& f) const = 0;
    // False with `why` when the value cannot be stored (the field keeps its old value).
    virtual bool write(int i, const TableField& f, int64_t v, std::wstring& why) = 0;
    // Different from the game's own table.
    virtual bool fieldChanged(int i, const TableField& f) const = 0;
    virtual void fieldReset(int i, const TableField& f) = 0;
    virtual bool changed(int i) const = 0;
    virtual bool reset(int i) = 0;
    int changedCount() const {
        int n = 0;
        for (int i = 0; i < count(); ++i) n += changed(i) ? 1 : 0;
        return n;
    }
    void resetAll() {
        for (int i = 0; i < count(); ++i) reset(i);
    }
};

// The fields of one subject as a form.
class TableForm : public draw::View {
public:
    explicit TableForm(TableModel& m);
    ~TableForm() override;
    std::function<void()> onEdited;                      // a value changed (the list's marks)
    std::function<void(const std::wstring&)> onRefused;  // a value the model did not take, and why

    void show(int subject);
    void resized() override;
    void paint(draw::Canvas& c) override;
    bool mouse(const draw::MouseEvent& e) override;

private:
    struct Row;
    struct Group {
        std::wstring name;
        int top = 0;
    };
    void edited(const TableField& f, int64_t v);
    void marks();

    TableModel& m_;
    ui::kit::Form form_;
    std::vector<std::unique_ptr<Row>> rows_;
    std::vector<Group> groups_;
    int subject_ = 0;
};

// The list and the form. `iconOf` draws a frame of the game's icon sheet (null: none).
class TableView : public draw::View {
public:
    TableView(TableModel& m, std::function<draw::Bitmap*(int frame)> iconOf, bool searchable);
    std::function<void()> onEdited;
    std::function<void(const std::wstring&)> onRefused;
    // The text of the search box's cue ("Search units").
    void setSearchCue(const std::wstring& cue);

    void select(int subject);
    int at() const { return at_; }
    // The model changed under the view (an import, a reset, an undo): the list and the form read it again.
    void reread();
    void focusList();
    void ensureShown();

    void resized() override;
    void paint(draw::Canvas& c) override;

private:
    void paintRow(draw::Canvas& c, int row, draw::Rect r, ui::kit::RowState s);
    void filter();
    int subjectAt(int row) const { return row >= 0 && row < int(shown_.size()) ? shown_[size_t(row)] : -1; }
    void edited();

    TableModel& m_;
    std::function<draw::Bitmap*(int)> iconOf_;
    bool searchable_;
    ui::kit::TextField find_;
    ui::kit::CheckBox onlyChanged_{L""};
    ui::kit::ListView list_;
    ui::kit::Label subject_;
    ui::kit::ScrollView scroll_;
    TableForm form_;
    std::vector<int> shown_;
    int at_ = 0;
};

}  // namespace pfapp

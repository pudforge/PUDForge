#pragma once
// The painted parts of the Triggers tab, as StarDraft's Classic triggers page has them: the list of triggers, the
// conditions and actions as sentences whose values are chips, and the pickers that a chip opens.

#include <functional>
#include <set>
#include <string>
#include <vector>

#include "app.h"
#include "list_view.h"
#include "triggers.h"

namespace pfapp {
using draw::Rect;

// ------------------------------------------------------------------ the pickers

struct PickItem {
    std::wstring label, section, tip;
    int player = -1;  // 0 to 7: a player's color before the label
};
// A list with a search row in a pop-out under `under` (a rectangle in `from`). The item, or -1.
int pickOne(draw::View& from, Rect under, const std::wstring& prompt, std::vector<PickItem> items, int current = -1);
// The same with a check for each item. `firstIsAll`: the first item stands for the rest, so it excludes them.
bool pickMany(draw::View& from, Rect under, const std::wstring& prompt, std::vector<PickItem> items, std::vector<bool>& checked, bool firstIsAll);

// A number or a text in a dialog. `variable`: the dialog offers to use a variable in place of the number.
enum class ValueAnswer { Cancel, Set, Variable };
ValueAnswer askValue(const pfe::triggers::Field& f, const std::wstring& hint, bool variable, pfe::triggers::Value& value);

// ------------------------------------------------------------------ the lists

// "+ Add trigger", with its key.
class AddRow : public draw::View {
public:
    AddRow(std::wstring text, std::wstring key, std::wstring tip) : text_(std::move(text)), key_(std::move(key)), tip_(std::move(tip)) {}
    std::function<void()> onClick;
    void paint(draw::Canvas& c) override;
    bool mouse(const draw::MouseEvent& e) override;
    draw::Cursor cursor(draw::Point) override { return draw::Cursor::Hand; }
    std::wstring tip(draw::Point) override { return tip_; }

private:
    std::wstring text_, key_, tip_;
    bool hot_ = false;
};

// The triggers: a name and its players, Duplicate and Delete on the row under the mouse, and rows that a drag moves.
class TriggerList : public ui::kit::ListView {
public:
    using ui::kit::ListView::cursor;
    std::function<std::wstring(int)> name, under;
    std::function<int(int)> level;  // 1 a warning, 2 an error
    std::function<void(int)> onDuplicate, onDelete;
    std::function<void(int from, int to)> onDrop;  // `to`: the row it goes before, in the list as it is
    std::function<void(int by)> onMove;

    TriggerList();
    void paint(draw::Canvas& c) override;
    bool mouse(const draw::MouseEvent& e) override;
    bool key(const draw::KeyEvent& e) override;
    bool text(const draw::TextEvent&) override { return true; }  // (letters are the tab's commands, not a search)
    void captureLost() override { press_ = -1, dropAt_ = -1; }
    draw::Cursor cursor(draw::Point p) override;
    std::wstring tip(draw::Point p) override;

private:
    Rect button(int row, int k) const;
    int buttonAt(draw::Point p, int& row) const;
    int press_ = -1, pressY_ = 0, dropAt_ = -1, hotButton_ = -1, downButton_ = -1, downRow_ = -1;
};

struct EntryRow {
    std::vector<pfe::triggers::Part> parts;
    int level = 0;     // 1 a warning, 2 an error
    std::wstring tip;  // what is wrong with it, or what it does
};

// A trigger's conditions and actions in one view (the content of a ScrollView: it sets its own height).
class EntriesView : public draw::View {
public:
    std::function<void(bool action, int i, unsigned mods)> onSelect;
    std::function<void(bool action, int i, const std::string& path, Rect chip)> onChip;
    std::function<void(bool action, int i, const std::string& path, int dir)> onStep;
    std::function<void(bool action, int i, draw::Point at)> onContext;
    std::function<void(bool action, int i)> onDuplicate, onDelete;
    std::function<void(bool action, int from, int to)> onDrop;
    std::function<void(bool action, Rect row)> onAdd;

    void setRows(bool action, std::vector<EntryRow> rows, int most);
    void select(bool action, int i, std::set<int> marked);
    Rect rowRect(bool action, int i) const;
    Rect addRect(bool action) const { return lists_[action].add; }

    void resized() override { layout(); }
    void paint(draw::Canvas& c) override;
    bool mouse(const draw::MouseEvent& e) override;
    void captureLost() override;
    draw::Cursor cursor(draw::Point p) override;
    std::wstring tip(draw::Point p) override;
    bool hoverTip() const override { return true; }
    bool sameItem(draw::Point a, draw::Point b) const override { return at(a) == at(b); }
    bool focusable() const override { return true; }

private:
    struct Word {
        Rect r;
        std::wstring text;
        int part = -1;  // a chip: its place in the row's parts
    };
    struct Row {
        EntryRow entry;
        int top = 0, bottom = 0;
        std::vector<Word> words;
    };
    struct List {
        std::vector<Row> rows;
        int most = 0;
        Rect title, add;
    };
    enum class On { Nothing, Row, Chip, Duplicate, Delete, Add };
    struct Spot {
        On on = On::Nothing;
        bool action = false;
        int row = -1, word = -1;
        bool operator==(const Spot& o) const { return on == o.on && action == o.action && row == o.row && word == o.word; }
    };
    Spot at(draw::Point p) const;
    Rect button(const Row& r, int k) const;
    bool full(const List& l) const { return int(l.rows.size()) >= l.most; }
    int z(int n) const;  // pixels of a size at 100 %, by the screen's scale and the view's zoom
    draw::FontDesc font() const;
    void layout();

    List lists_[2];
    int sel_ = -1;
    bool selAction_ = false;
    std::set<int> marked_;
    Spot hot_, press_;
    draw::Point pressAt_{};
    int dropAt_ = -1;
    float wheel_ = 0;
    bool placing_ = false;
};

// A row's ground as StarDraft's lists have it: selected with a bar at the left, or under the mouse.
void paintRowGround(draw::Canvas& c, const Rect& r, bool selected, bool hot);

}  // namespace pfapp

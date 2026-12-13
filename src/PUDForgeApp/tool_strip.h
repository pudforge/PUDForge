// A row of tool buttons where tools that do one job share a button (StarDraft's tool strip, core/views_toolstrip.inc:
// stripGroup and stripGroupPopout). A shared button shows the tool in use, else the one used last, with a small
// triangle in its corner; a click picks that tool and opens a row of its siblings under it, and the corner or a right
// click opens the row alone. A choice (a setting with a few answers, such as the detail of the tiles) is a box with the
// answer's icon and an arrow; its row opens on a click. Toggles (the mirrors) combine, so their row stays open.

#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "view.h"

namespace pfapp {

struct StripTool {
    int icon = -1;
    std::function<std::wstring()> tip;  // the tool's name and key (commandTip), and what it does
    std::function<bool()> on;           // in use now
    std::function<void()> pick;
    bool lineAfter = false;  // a line after it in the row: what follows combines (No mirroring, then the mirrors)
    bool noLight = false;    // (toggles) being on does not light the button: No mirroring
};

struct StripItem {
    enum class Kind { Tool, Choice, Toggles };
    Kind kind = Kind::Tool;
    std::vector<StripTool> members;  // one: a plain button
    std::function<std::wstring()> tip;  // a choice's or the toggles' own tip (empty: the shown member's)
    bool right = false;    // packed at the right end of the row
    bool enabled = true;
    int last = 0;  // the member used last
};

class ToolStrip : public ui::draw::View {
public:
    ToolStrip();
    ~ToolStrip() override;

    std::vector<StripItem> items;

    // The height the items take at width `w` (they wrap when they do not fit).
    int heightFor(int w) const;
    // The member each button shows follows the tools in use.
    void sync();
    // Closes the row of siblings, if open.
    void closeRow();

    void paint(ui::draw::Canvas& c) override;
    bool mouse(const ui::draw::MouseEvent& e) override;
    bool key(const ui::draw::KeyEvent& e) override;
    std::wstring tip(ui::draw::Point p) override;
    bool sameItem(ui::draw::Point a, ui::draw::Point b) const override;
    ui::draw::Cursor cursor(ui::draw::Point p) override;
    bool focusable() const override { return !items.empty(); }
    void focusChanged(bool) override { invalidate(); }
    void captureLost() override;
    void resized() override { invalidate(); }

    // The button of item `i` in the strip's coordinates (empty: none), for a test or a snapshot.
    ui::draw::Rect itemRect(int i) const;

    class Row;

private:
    int shown(const StripItem& it) const;
    bool lit(const StripItem& it) const;
    std::vector<ui::draw::Rect> arrange(int w) const;
    int itemAt(ui::draw::Point p) const;
    bool inCorner(int i, ui::draw::Point p) const;
    void click(int i, bool rowOnly);
    void openRow(int i);

    std::unique_ptr<Row> row_;
    int hot_ = -1, down_ = -1, focus_ = 0, rowOf_ = -1;
    unsigned long long rowClosedAt_ = 0;  // a press outside the row closes it before the button's click comes
};

}  // namespace pfapp

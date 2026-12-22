#pragma once
// The start page (StarDraft's SHL-64 to SHL-72, apps/editor/core/views_start.inc): what the map's place shows while no
// map is open, and over an open map after File > Start Page or the + after the tabs (until a card, Esc, a tab or an
// open). The program's name and the game data in use at the top (a banner with Browse... when there is none), the ways to
// a map as cards (large: New map, Open, Surprise map; small: Generate, Open from archive, Mod project), the recent maps as pictures or rows (newest first; "Not
// found" last, with its remove button), and at the bottom the user guide, Discord, GitHub, Report issue and the version.
//
// It paints itself and keeps what each paint put under the mouse (spots_): a card, a row, its remove button, a link.

#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "recent_files.h"
#include "view.h"

namespace pfapp {

class StartPage : public ui::draw::View {
public:
    // The recent list or the game data changed: the rows are read again at the next paint.
    void refresh();
    // Shown again: from the top, the first card (and a page over it goes).
    void reset();
    // A page over the start page (File > New Mod Project's New page, SHL-73); null: none.
    void setCover(std::unique_ptr<ui::draw::View> page);
    ui::draw::View* cover() const { return cover_.get(); }
    void resized() override;

    void paint(ui::draw::Canvas& c) override;
    bool mouse(const ui::draw::MouseEvent& e) override;
    bool key(const ui::draw::KeyEvent& e) override;
    ui::draw::Cursor cursor(ui::draw::Point p) override;
    std::wstring tip(ui::draw::Point p) override;
    std::wstring feedbackName(ui::draw::Point p) override;
    bool sameItem(ui::draw::Point a, ui::draw::Point b) const override;
    bool hoverTip() const override { return true; }
    bool focusable() const override { return true; }
    void focusChanged(bool) override { invalidate(); }

private:
    struct Spot {
        ui::draw::Rect r;
        std::function<void()> run;
        std::wstring tip;
        std::wstring name;  // what Report Feedback names
        int row = -1;       // a recent row (its index in rows_), for the right button's menu
        bool remove = false;
    };
    const Spot* spotAt(ui::draw::Point p) const;
    bool hot(ui::draw::Rect r) const;
    void readRows();
    void scrollTo(int y);
    void openRow(size_t i);
    void removeRow(size_t i);
    void rowMenu(size_t i, ui::draw::Point at);

    std::vector<Spot> spots_;
    std::vector<pfe::RecentRow> rows_;
    std::vector<std::string> rowsOf_;  // the list rows_ were read from
    std::chrono::steady_clock::time_point readAt_{};
    std::vector<ui::draw::Rect> rowRects_;
    int card_ = 0;   // the card the keys are on
    int focusRow_ = -1;  // the recent row the keys are on (-1: the cards)
    int scroll_ = 0, contentH_ = 0;
    bool grid_ = false;  // the recent maps as pictures (as last painted)
    int cols_ = 1;       // pictures in a row (as last painted)
    std::unique_ptr<ui::draw::View> cover_;
};

}  // namespace pfapp

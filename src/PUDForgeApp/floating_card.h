#pragma once
// Floating cards (StarDraft's SHL-122): the program's own small panels over the map (Display, Symmetry Options, Rush
// Distance), in place of a window of their own. Each is a child of the map view: a header with its title, which moves
// the card inside the map's area, and a close button; Esc closes it too. A card does not dock, and keeps its place
// while the program runs (VIEW-81: it may go partly out of the map's area, but its header stays where the mouse can
// take it). The content is a view of its own under the header, with the same margin in each card.

#include <functional>
#include <string>

#include "view.h"

namespace pfapp {

class FloatingCard : public ui::draw::View {
public:
    // `closed`: the close button or Esc closed the card (not hide()).
    FloatingCard(std::wstring title, ui::draw::View& content, std::function<void()> closed = {});
    ~FloatingCard() override;
    static int headerH();
    static int pad();  // the content's margin, in each card

    bool isShown() const { return shown_; }
    // Shows the card with its content `size` (the card adds its header and border): the first time at the top left of
    // the map's area, below and right of the cards there; after that where it was. `focus`: the card takes the keys.
    void show(ui::draw::Point size, bool focus = true);
    // A new size of the content while the card shows; its place stays.
    void resizeContent(ui::draw::Point size);
    void hide();
    void toggle(ui::draw::Point size) { shown_ ? closeCard() : show(size); }
    void closeCard();
    // The card's place in the map view (after a layout, a move, a new size).
    void place();

    bool key(const ui::draw::KeyEvent& e) override;
    bool focusable() const override { return true; }
    bool mouse(const ui::draw::MouseEvent& e) override;
    void captureLost() override { dragging_ = false; }
    ui::draw::Cursor cursor(ui::draw::Point pt) override;
    std::wstring tip(ui::draw::Point pt) override;
    void paint(ui::draw::Canvas& c) override;

private:
    ui::draw::Point firstPlace() const;
    ui::draw::Rect closeRect() const;
    std::wstring title_;
    ui::draw::View& content_;
    std::function<void()> closed_;
    ui::draw::Point size_{0, 0}, at_{-1, -1}, grab_{};
    bool shown_ = false, dragging_ = false, closeHot_ = false;
};

// The map view laid out: each card keeps its place in it.
void floatingCardsPlace();
// Whether a card shows (Esc on the map closes the last one shown when the map has nothing else for Esc).
bool closeLastFloatingCard();

}  // namespace pfapp

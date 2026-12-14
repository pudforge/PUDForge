// The hover tooltips and Report Feedback on the thing under a right click. Ported from StarDraft (core/views_tip.inc,
// sdl_tips.inc, sdl_menus.inc' sdlPopupMenu and sdlWindowRightClick): the wait, the place under the pointer, the
// wrap at 360 px and the reasons a tip goes are its spec (SHL-114, SHL-115); the menu item is SHL-39.

#include "tips.h"

#include <algorithm>
#include <chrono>

#include "app.h"
#include "canvas_imgui.h"
#include "native_shell.h"
#include "panel.h"
#include "tab_strip.h"
#include "res/ui_icons.h"
#include "text_field.h"
#include "theme.h"
#include "ui_text.h"

namespace pfapp {
namespace kit = ui::kit;

namespace {

// The tooltip's window: the text in the control color, wrapped at 360 px, 9 px from the sides and 6 px from the top
// and bottom, as the native tooltips were.
class TipView final : public draw::View {
public:
    std::wstring text;
    static constexpr int kMaxTextW = 360, kMarginX = 9, kMarginY = 6, kExtraW = 2, kExtraH = 3;

    draw::Point measure(draw::Canvas& c) const {
        const draw::Font of = c.setFont(c.font({}));
        const draw::Point t = c.measureBox(text, kit::px(kMaxTextW), draw::kWrap);
        c.setFont(of);
        return {t.x + 2 * kit::px(kMarginX) + kExtraW, t.y + 2 * kit::px(kMarginY) + kExtraH};
    }
    void paint(draw::Canvas& c) override {
        const kit::Theme& t = kit::theme();
        c.fill({0, 0, width(), height()}, t.ctl);
        c.frame({0, 0, width(), height()}, t.borderHot);
        const draw::Font of = c.setFont(c.font({}));
        c.text({kit::px(kMarginX), kit::px(kMarginY), width() - kit::px(kMarginX), height() - kit::px(kMarginY)}, text, t.text, draw::kWrap);
        c.setFont(of);
    }
};

// The tip shows after kWaitMs with the mouse on a part that has one (a tenth of it when a tip showed a moment ago),
// under the pointer; it stays while the text under the mouse is the same, goes when the text changes, on a press, a
// wheel turn or a key, when the mouse leaves the window, and after ten times the wait.
class HoverTipper {
public:
    static constexpr int kWaitMs = 500;
    static constexpr int kBelow = 21;  // the tip's top below the pointer's hot spot (the arrow's height)

    void moved(draw::View& root, draw::Point pt, std::wstring t) {
        t = keysText(t);  // (macOS: the Mac key symbols)
        if (&root != owner_) hide(), cancel(), text_.clear(), popped_ = false, owner_ = &root;
        at_ = pt;
        if (t == text_) return;
        const bool was = shown_;
        hide();
        text_ = std::move(t), popped_ = false;
        if (text_.empty()) return cancel();
        const bool recent = std::chrono::steady_clock::now() - hiddenAt_ < std::chrono::milliseconds(kWaitMs);
        start(was || recent ? kWaitMs / 10 : kWaitMs);
    }
    void reset(draw::View& root) {
        if (&root != owner_) return;
        hide(), cancel();
        text_.clear(), popped_ = false, owner_ = nullptr;
    }
    const std::wstring& shownText() const { return shown_ ? view_.text : kNoText; }

private:
    inline static const std::wstring kNoText;

    void cancel() {
        if (timer_ && owner_ && owner_->host()) owner_->host()->cancelTimer(timer_);
        timer_ = 0, ++gen_;  // (a timer that could not be cancelled does nothing when it comes)
    }
    void start(int ms) {
        cancel();
        const int gen = gen_;
        if (owner_ && owner_->host()) timer_ = owner_->host()->timer(ms, [this, gen] {
            if (gen == gen_) tick();
        });
    }
    void hide() {
        if (shown_ && owner_ && owner_->host()) owner_->host()->closeWindow(view_);
        if (shown_) hiddenAt_ = std::chrono::steady_clock::now();
        shown_ = false;
    }
    void tick() {
        timer_ = 0;
        if (shown_) {  // it showed long enough; it shows again on another part
            hide();
            popped_ = true;
            return;
        }
        if (popped_ || text_.empty() || !owner_ || !owner_->host()) return;
        open();
    }
    void open() {
        view_.text = text_;
        const draw::Point size = view_.measure(ui::kit_sdl::measuringCanvas());
        const int y = at_.y + kit::px(kBelow);
        // (the host keeps it on the screen's work area: left at the right edge, above the pointer at the bottom)
        owner_->host()->openWindow(*owner_, view_, draw::WindowSpec{draw::WindowKind::Tooltip, draw::Rect{at_.x, y, at_.x + size.x, y + size.y}, L""},
                                   [this] { shown_ = false; });
        shown_ = true;
        start(kWaitMs * 10);
    }

    draw::View* owner_ = nullptr;  // the root view the mouse is over
    draw::Point at_{};
    std::wstring text_;  // the tip under the mouse (shown, or waiting)
    bool shown_ = false, popped_ = false;
    int timer_ = 0, gen_ = 0;
    std::chrono::steady_clock::time_point hiddenAt_{};
    TipView view_;
};

// Never destroyed: the program's windows (and the host) go before the statics, and a tip may be open then.
HoverTipper& tipper() {
    static HoverTipper* t = new HoverTipper;
    return *t;
}

// The first line of a name, without access keys and the end's punctuation, at most 48 characters.
std::wstring feedbackShort(std::wstring t) {
    if (const size_t n = t.find_first_of(L"\r\n\t"); n != std::wstring::npos) t.resize(n);
    // A tip's key in brackets names the key, not the thing.
    if (const size_t k = t.rfind(L" ("); k != std::wstring::npos && !t.empty() && t.back() == L')') t.resize(k);
    t.erase(std::remove(t.begin(), t.end(), L'&'), t.end());
    while (!t.empty() && (t.back() == L' ' || t.back() == L':' || t.back() == L'.')) t.pop_back();
    if (t.size() > 48) t = t.substr(0, 47) + L"\x2026";
    return t;
}

}  // namespace

void tipHover(draw::View& root, draw::Point pt, const std::wstring& tip, bool reset) {
    if (reset) tipper().reset(root);
    else tipper().moved(root, pt, tip);
}

const std::wstring& shownTip() { return tipper().shownText(); }

std::wstring feedbackNameAt(draw::View& root, draw::Point at, const std::wstring& fallback) {
    draw::Point local;
    const draw::Point ro = root.origin();
    for (draw::View* v = root.viewAt(at, local); v; v = v->parent()) {  // (past `root`: the panel it is in)
        // (a tab's tip is the map's path: a public issue must not quote the user's folders)
        if (dynamic_cast<kit::TabStrip*>(v)) return pfe::tr(L"the map tabs");
        const draw::Point o = v->origin();
        if (std::wstring t = feedbackShort(v->feedbackName({at.x + ro.x - o.x, at.y + ro.y - o.y})); !t.empty()) return t;
        if (auto* p = dynamic_cast<Panel*>(v)) return L"the " + p->name() + L" panel";
    }
    return fallback;
}

void contextMenu(draw::View& from, draw::Point at, std::vector<kit::MenuItem> items, const std::wstring& on) {
    if (!items.empty() && !items.back().separator) items.push_back({}), items.back().separator = true;
    kit::MenuItem fb;
    fb.label = pfe::tr(L"Report feedback on ") + (on.empty() ? std::wstring(L"PUDForge") : on) + L"\x2026";
    fb.icon = int(UiIcon::Feedback);
    const std::wstring about = on;
    fb.run = [about] { app().later([about] { reportFeedback(about); }); };
    items.push_back(std::move(fb));
    kit::Menu::popup(from, at, items, kit::Menu::measure(items, &ui::kit_sdl::measuringCanvas()));
}

void windowRightClick(draw::View& root, draw::Point at, const std::wstring& title) {
    if (kit::Menu::open()) return;
    draw::Point local;
    for (draw::View* v = root.viewAt(at, local); v; v = v->parent())
        if (dynamic_cast<kit::TextField*>(v)) return;
    contextMenu(root, at, {}, feedbackNameAt(root, at, title.empty() ? std::wstring(L"PUDForge") : title));
}

}  // namespace pfapp

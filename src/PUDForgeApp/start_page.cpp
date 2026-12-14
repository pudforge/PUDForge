#include "start_page.h"

#include <algorithm>
#include <filesystem>

#include "app.h"
#include "app_commands.h"
#include "dialog_kit.h"
#include "main_window.h"
#include "text.h"
#include "theme.h"
#include "tips.h"
#include "ui_icons.h"
#include "version.h"
#include "ui_text.h"

namespace pfapp {
namespace kit = ui::kit;
using draw::Rect;

namespace {

// The cards: the ways to a map, each a command.
struct CardDef {
    const char* command;
    UiIcon icon;
    const wchar_t* name;
    const wchar_t* text;
};
const CardDef kCards[] = {
    {"file.new", UiIcon::New, L"New Map", L"A blank map, of the size and terrain you choose."},
    {"file.open", UiIcon::Open, L"Open", L"A map (.pud) from your computer."},
    {"file.generate", UiIcon::Generate, L"Generate", L"A new map with land, water, gold and start locations made for you."},
    {"file.archive", UiIcon::Archive, L"Open from Archive", L"A map from inside the game's own files."},
    {"file.newModProject", UiIcon::NewProject, L"Mod Project", L"Warcraft II Remastered only: a mod's units, rules, art and sounds."},
};
constexpr int kCardCount = int(sizeof kCards / sizeof kCards[0]);

constexpr char kGitHubUrl[] = "https://github.com/pudforge/PUDForge";

bool cardEnabled(int k) {
    const pfe::Command* c = app().commands.find(kCards[k].command);
    return c && c->canRun();
}

void runCard(int k) {
    const std::string id = kCards[k].command;
    app().later([id] { app().run(id); });
}

// When a file was last written, as a time_t (the file clock's epoch is not the system clock's everywhere).
bool fileTime(const std::string& path, std::time_t& t) {
    std::error_code ec;
    const std::filesystem::path p = pathOf(path);
    if (!std::filesystem::is_regular_file(p, ec)) return false;
    const auto ft = std::filesystem::last_write_time(p, ec);
    if (ec) return false;
    const auto sys = std::chrono::system_clock::now() +
                     std::chrono::duration_cast<std::chrono::system_clock::duration>(ft - std::filesystem::file_time_type::clock::now());
    t = std::chrono::system_clock::to_time_t(sys);
    return true;
}

}  // namespace

void StartPage::refresh() {
    rowsOf_.clear();
    readAt_ = {};
    invalidate();
}

void StartPage::setCover(std::unique_ptr<draw::View> page) {
    if (cover_) remove(*cover_);
    cover_ = std::move(page);
    if (cover_) add(*cover_, {0, 0, width(), height()});
    invalidate();
}

void StartPage::resized() {
    if (cover_) cover_->setFrame({0, 0, width(), height()});
}

void StartPage::reset() {
    setCover(nullptr);
    scroll_ = 0;
    card_ = 0;
    focusRow_ = -1;
    refresh();
}

void StartPage::readRows() {
    const std::vector<std::string> list = app().recent();
    const auto now = std::chrono::steady_clock::now();
    // The dates are read when the list changes and at most each 5 s (a file on a drive that is gone is slow).
    if (list == rowsOf_ && now - readAt_ < std::chrono::seconds(5)) return;
    rowsOf_ = list;
    readAt_ = now;
    rows_ = pfe::recentRows(list, fileTime);
    if (focusRow_ >= int(rows_.size())) focusRow_ = int(rows_.size()) - 1;
}

bool StartPage::hot(Rect r) const { return host() && r.contains(host()->mouse(*this)); }

const StartPage::Spot* StartPage::spotAt(draw::Point p) const {
    // The last added first: a remove button is over its row.
    for (auto it = spots_.rbegin(); it != spots_.rend(); ++it)
        if (it->r.contains(p)) return &*it;
    return nullptr;
}

void StartPage::paint(draw::Canvas& c) {
    if (cover_) {
        spots_.clear();  // (the page over it paints all of it, and takes the mouse)
        return;
    }
    const kit::Theme& t = kit::theme();
    readRows();
    spots_.clear();
    rowRects_.clear();
    const int w = width(), h = height();
    c.fill({0, 0, w, h}, t.bg);
    const int pad = kit::px(32), gap = kit::px(16);
    const int colW = std::min(w - 2 * pad, kit::px(900));
    const int x1 = std::max(pad, (w - colW) / 2), x2 = x1 + colW;
    int y = pad - scroll_;

    // The game data: which install the maps are drawn with, and the way to change it. None: a warning, with Browse.
    {
        const bool ready = app().data.ready();
        const int bh = kit::px(kit::kButtonH), inPad = kit::px(12), is = kit::px(16);
        const int boxH = kit::px(52);
        const Rect box{x1, y, x2, y + boxH};
        c.roundBox(box, t.panel, ready ? t.border : t.warn, float(kit::px(kit::kRadius)));
        c.icon({box.left + inPad, box.top, box.left + inPad + is, box.bottom}, int(ready ? UiIcon::Folder : UiIcon::Warning), ready ? t.dim : t.warn, is);
        const std::wstring label = ready ? pfe::tr(L"Change...") : pfe::tr(L"Browse...");
        const int bw = std::max(kit::px(kit::kButtonMinW), c.measure(label) + kit::px(28));
        const Rect button{box.right - inPad - bw, box.top + (boxH - bh) / 2, box.right - inPad, box.top + (boxH - bh) / 2 + bh};
        const int tx = box.left + inPad + is + kit::px(10), tr = button.left - kit::px(12);
        const std::wstring head = ready ? pfe::tr(L"Warcraft II data") : pfe::tr(L"Warcraft II was not found");
        const std::wstring sub = ready ? widen(app().data.folder()) : pfe::tr(L"PUDForge draws maps with the game's own artwork. Choose the folder the game is in.");
        c.text({tx, box.top + kit::px(7), tr, box.top + kit::px(26)}, head, t.text, draw::kMiddle | draw::kEllipsis);
        c.text({tx, box.top + kit::px(26), tr, box.top + kit::px(45)}, sub, t.dim, draw::kMiddle | (ready ? draw::kPathEllipsis : draw::kEllipsis));
        const bool over = hot(button);
        if (ready) c.roundBox(button, over ? t.ctlHot : t.ctl, over ? t.borderHot : t.border, float(kit::px(kit::kRadius)));
        else c.roundBox(button, over ? t.selHot : t.sel, t.accentLine, float(kit::px(kit::kRadius)));
        c.text(button, label, ready ? t.text : t.onText, draw::kCenter | draw::kMiddle);
        spots_.push_back({button, [] { app().later([] { showGameSetup(false); }); },
                          ready ? pfe::tr(L"Choose another Warcraft II installation") : pfe::tr(L"Choose the folder Warcraft II is installed in"),
                          pfe::tr(L"the Warcraft II data banner")});
        y = box.bottom + kit::px(28);
    }

    // The cards, side by side: their icon, name and what they make.
    {
        const int inPad = kit::px(16), iconS = kit::px(32);
        const int cardW = (colW - (kCardCount - 1) * gap) / kCardCount;
        int textH = 0;
        for (const CardDef& k : kCards) textH = std::max(textH, c.measureBox(k.text, cardW - 2 * inPad, draw::kWrap).y);
        const int cardH = inPad + iconS + kit::px(10) + kit::px(24) + kit::px(4) + textH + inPad;
        const draw::Font titleFont = c.font(draw::FontDesc{draw::Face::Ui, kit::px(17), true});
        for (int k = 0; k < kCardCount; ++k) {
            const Rect r{x1 + k * (cardW + gap), y, x1 + k * (cardW + gap) + cardW, y + cardH};
            const bool on = cardEnabled(k), over = on && hot(r), focused = on && hasFocus() && kit::keyboardFocus() && focusRow_ < 0 && card_ == k;
            if (on) c.roundBox(r, over ? t.ctlHot : t.ctl, over ? t.borderHot : t.border, float(kit::px(kit::kRadius)));
            else c.roundBox(r, t.readOnly, t.readOnlyLine, float(kit::px(kit::kRadius)));
            c.icon({r.left + inPad, r.top + inPad, r.left + inPad + iconS, r.top + inPad + iconS}, int(kCards[k].icon), on ? t.accent : t.faint, iconS);
            int ty = r.top + inPad + iconS + kit::px(10);
            const draw::Font was = c.setFont(titleFont);
            c.text({r.left + inPad, ty, r.right - inPad, ty + kit::px(24)}, kCards[k].name, on ? t.text : t.faint, draw::kMiddle | draw::kEllipsis);
            c.setFont(was);
            ty += kit::px(28);
            c.text({r.left + inPad, ty, r.right - inPad, r.bottom - inPad}, kCards[k].text, on ? t.dim : t.faint, draw::kWrap);
            if (focused) kit::paintFocusRing(c, r);
            if (on) spots_.push_back({r, [k] { runCard(k); }, commandTip(kCards[k].command), std::wstring(L"the ") + kCards[k].name + L" card"});
            else {
                const std::wstring why = app().whyNot(kCards[k].command);
                spots_.push_back({r, nullptr, why.empty() ? std::wstring(pfe::tr(L"Choose the Warcraft II folder first: a map is drawn with the game's artwork")) : why,
                                  std::wstring(L"the ") + kCards[k].name + L" card"});
            }
        }
        y += cardH + kit::px(32);
    }

    // The recent maps: a row each, its name, folder and date ("Not found", in the warning color, for a file that is gone).
    {
        const draw::Font headFont = c.font(draw::FontDesc{draw::Face::Ui, kit::px(15), true});
        const draw::Font was = c.setFont(headFont);
        c.text({x1, y, x2, y + kit::px(24)}, L"Recent", t.text, draw::kMiddle);
        c.setFont(was);
        y += kit::px(28);
        c.fill({x1, y, x2, y + 1}, t.border);
        y += kit::px(6);
        const int lineH = kit::px(32), is = kit::px(16);
        if (rows_.empty()) {
            c.text({x1 + kit::px(8), y, x2, y + lineH}, L"None", t.dim, draw::kMiddle);
            y += lineH;
        }
        for (size_t i = 0; i < rows_.size(); ++i) {
            const pfe::RecentRow& row = rows_[i];
            const Rect r{x1, y, x2, y + lineH};
            rowRects_.push_back(r);
            const bool over = hot(r), focused = hasFocus() && kit::keyboardFocus() && focusRow_ == int(i);
            if (over) c.roundBox(r, t.ctlHot, t.borderHot, float(kit::px(kit::kRadius)));
            if (focused) kit::paintFocusRing(c, r);
            spots_.push_back({r, [this, i] { openRow(i); }, widen(row.path), pfe::tr(L"the recent map ") + widen(row.name), int(i)});
            const int iy = (r.top + r.bottom - is) / 2;
            // (a mod project's file: its own icon)
            const bool project = row.path.size() > 7 && pfe::fileNameOf(row.path).find(".w2proj") != std::string::npos;
            c.icon({r.left + kit::px(8), iy, r.left + kit::px(8) + is, iy + is}, int(project ? UiIcon::Project : UiIcon::Map), row.found ? t.dim : t.faint, is);
            // The remove button: under the mouse, and always on a row that is not found.
            const int bw = kit::px(kit::kIconBox);
            const Rect rm{r.right - kit::px(4) - bw, r.top + (lineH - bw) / 2, r.right - kit::px(4), r.top + (lineH - bw) / 2 + bw};
            const bool showRemove = over || !row.found;
            const std::wstring date = row.found ? widen(pfe::recentDate(row.saved)) : pfe::tr(L"Not found");
            const int dateW = c.measure(date) + kit::px(8);
            const int dateRight = rm.left - kit::px(8);
            const std::wstring name = widen(row.name);
            const int nameL = r.left + kit::px(32), nameW = std::min(c.measure(name), colW / 2);
            c.text({nameL, r.top, nameL + nameW, r.bottom}, name, row.found ? t.text : t.dim, draw::kMiddle | draw::kEllipsis);
            c.text({nameL + nameW + kit::px(16), r.top, dateRight - dateW - kit::px(12), r.bottom}, widen(row.folder), t.dim,
                   draw::kMiddle | draw::kPathEllipsis);
            c.text({dateRight - dateW, r.top, dateRight, r.bottom}, date, row.found ? t.dim : t.warn, draw::kMiddle | draw::kRight);
            if (showRemove) {
                const bool overRm = hot(rm);
                if (overRm) c.roundBox(rm, t.badFill, draw::kNone, float(kit::px(kit::kRadius)));
                c.icon(rm, int(UiIcon::Close), overRm ? t.bad : t.dim, kit::px(16));
                Spot s{rm, [this, i] { removeRow(i); }, L"Remove from the list", L"the recent map " + widen(row.name), int(i), true};
                spots_.push_back(std::move(s));
            }
            y += lineH;
        }
        y += kit::px(28);
    }

    // At the bottom: help, the project's page, a report, and which version this is.
    {
        const int bh = kit::px(kit::kButtonH), is = kit::px(16);
        int x = x1;
        auto link = [&](const std::wstring& text, UiIcon icon, std::function<void()> run, const std::wstring& tip) {
            const Rect r{x, y, x + kit::px(10) + is + kit::px(8) + c.measure(text) + kit::px(12), y + bh};
            const bool over = hot(r);
            if (over) c.roundBox(r, t.ctlHot, draw::kNone, float(kit::px(kit::kRadius)));
            c.icon({r.left + kit::px(10), r.top, r.left + kit::px(10) + is, r.bottom}, int(icon), over ? t.accentBright : t.dim, is);
            c.text({r.left + kit::px(10) + is + kit::px(8), r.top, r.right, r.bottom}, text, over ? t.text : t.dim, draw::kMiddle);
            spots_.push_back({r, std::move(run), tip, L"the " + text + L" link"});
            x = r.right + kit::px(4);
        };
        link(pfe::tr(L"User Guide"), UiIcon::Help, [] { app().later([] { app().run("help.guide"); }); }, commandTip("help.guide"));
        link(L"GitHub", UiIcon::Link, [] { openUrl(kGitHubUrl); }, pfe::tr(L"Open PUDForge's page on GitHub"));
        link(pfe::tr(L"Report an Issue"), UiIcon::Feedback, [] { app().later([] { app().run("help.report"); }); },
             pfe::tr(L"Report a problem or an idea. You can also right-click anything"));
        c.text({x, y, x2, y + bh}, L"PUDForge " PF_APP_VERSION_WSTR, t.faint, draw::kMiddle | draw::kRight);
        y += bh;
    }
    contentH_ = y + scroll_ + pad;
}

void StartPage::scrollTo(int s) {
    const int s2 = std::clamp(s, 0, std::max(0, contentH_ - height()));
    if (s2 != scroll_) scroll_ = s2, invalidate();
}

void StartPage::openRow(size_t i) {
    if (i >= rows_.size()) return;
    const std::string p = rows_[i].path;
    app().later([p] { app().openRecent(p); });
}

void StartPage::removeRow(size_t i) {
    if (i >= rows_.size()) return;
    const std::string p = rows_[i].path;
    app().later([p] {
        app().removeRecent(p);
        app().status(pfe::tr(L"Removed ") + widen(pfe::fileNameOf(p)) + pfe::tr(L" from the recent list."));
    });
}

void StartPage::rowMenu(size_t i, draw::Point at) {
    if (i >= rows_.size()) return;
    const pfe::RecentRow row = rows_[i];
    std::vector<kit::MenuItem> items;
    kit::MenuItem open;
    open.label = pfe::tr(L"Open");
    open.enabled = row.found;
    open.run = [this, i] { openRow(i); };
    items.push_back(open);
    kit::MenuItem folder;
    folder.label = pfe::tr(L"Show in Folder");
    folder.icon = int(UiIcon::Folder);
    folder.enabled = !row.folder.empty() && std::filesystem::is_directory(pathOf(row.folder));
    folder.run = [f = row.folder] {
        std::string url = (f.rfind('/', 0) == 0 ? "file://" : "file:///") + f;
        for (char& ch : url)
            if (ch == '\\') ch = '/';
        openUrl(url);
    };
    items.push_back(folder);
    kit::MenuItem rm;
    rm.label = pfe::tr(L"Remove from List");
    rm.icon = int(UiIcon::Close);
    rm.run = [this, i] { removeRow(i); };
    items.push_back(rm);
    contextMenu(*this, at, items, pfe::tr(L"the recent map ") + widen(row.name));
}

bool StartPage::mouse(const draw::MouseEvent& e) {
    switch (e.kind) {
    case draw::MouseKind::Move:
    case draw::MouseKind::Leave: invalidate(); return true;  // (a card or a row under the mouse lights up)
    case draw::MouseKind::Wheel: scrollTo(scroll_ - int(draw::wheelDistance(e, float(kit::px(32) * 3)))); return true;
    case draw::MouseKind::Down:
        if (e.button == 0) focus();
        return true;
    case draw::MouseKind::DoubleClick: return true;
    case draw::MouseKind::Up: {
        const Spot* s = spotAt(e.pt);
        if (!s) return true;
        if (e.button == 1) {
            if (s->row >= 0) rowMenu(size_t(s->row), e.pt);
            return true;
        }
        if (e.button == 0 && s->run) {
            const auto run = s->run;  // (the run can repaint, which rebuilds spots_)
            run();
        }
        return true;
    }
    default: return false;
    }
}

// Left and Right move between the cards, Enter and Space open one; Down and Up go through the recent rows (Delete
// removes the row).
bool StartPage::key(const draw::KeyEvent& e) {
    if (cover_) return false;
    if (!e.down || (e.mods & (draw::kCtrl | draw::kAlt))) return false;
    const int n = int(rows_.size());
    switch (e.key) {
    case draw::Key::Left:
    case draw::Key::Right:
        focusRow_ = -1;
        card_ = std::clamp(card_ + (e.key == draw::Key::Left ? -1 : 1), 0, kCardCount - 1);
        break;
    case draw::Key::Down:
        if (n) focusRow_ = std::min(focusRow_ + 1, n - 1);
        break;
    case draw::Key::Up: focusRow_ = std::max(focusRow_ - 1, -1); break;
    case draw::Key::Enter:
    case draw::Key::Space:
        if (focusRow_ >= 0) openRow(size_t(focusRow_));
        else if (cardEnabled(card_)) runCard(card_);
        return true;
    case draw::Key::Delete:
        if (focusRow_ < 0) return false;
        removeRow(size_t(focusRow_));
        return true;
    default: return false;
    }
    if (focusRow_ >= 0 && size_t(focusRow_) < rowRects_.size()) {
        const Rect r = rowRects_[size_t(focusRow_)];
        if (r.top < 0) scrollTo(scroll_ + r.top - kit::px(8));
        else if (r.bottom > height()) scrollTo(scroll_ + r.bottom - height() + kit::px(8));
    }
    kit::keyboardFocus() = true;  // (the keys moved the ring: it shows)
    invalidate();
    return true;
}

draw::Cursor StartPage::cursor(draw::Point p) {
    const Spot* s = spotAt(p);
    return s && s->run ? draw::Cursor::Hand : draw::Cursor::Arrow;
}

std::wstring StartPage::tip(draw::Point p) {
    const Spot* s = spotAt(p);
    return s ? s->tip : std::wstring();
}

std::wstring StartPage::feedbackName(draw::Point p) {
    const Spot* s = spotAt(p);
    return s ? s->name : std::wstring(pfe::tr(L"the start page"));
}

bool StartPage::sameItem(draw::Point a, draw::Point b) const { return spotAt(a) == spotAt(b); }

// ------------------------------------------------------------------ commands

namespace {

void stepTab(int by) {
    // The page over a map: back to that map first.
    if (app().main && app().main->startShown()) return app().activate(app().active);
    const int n = int(app().docs.size());
    if (n > 1) app().activate(((app().active + by) % n + n) % n);
}

void addStartCommands() {
    defineCommand("file.start", "Start &Page", "File", {}, [] { app().main->showStart(true); }, [] { return app().main && !app().docs.empty(); },
                  [] { return app().main && app().main->startShown(); });
    // (SHL-47: round at the ends)
    defineCommand("window.nextTab", "&Next Map", "View/Map &Tabs", {"Ctrl+Tab"}, [] { stepTab(1); }, [] { return app().docs.size() > 1; });
    defineCommand("window.prevTab", "&Previous Map", "View/Map &Tabs", {"Ctrl+Shift+Tab"}, [] { stepTab(-1); },
                  [] { return app().docs.size() > 1; });
}
MoreCommands registerStart(addStartCommands);

}  // namespace

}  // namespace pfapp

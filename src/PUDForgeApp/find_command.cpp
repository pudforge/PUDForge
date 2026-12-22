// View > Find Command (Ctrl+P, StarDraft's SHL-40 and sdlFindCommand): every command of the menus and the tool bar in
// the quick picker's look, found by its name, its menu or its key. Enter runs the command as its menu item does; one
// that cannot run now is gray, and picked it says so.

#include <algorithm>
#include <cstdlib>
#include <cwctype>
#include <map>

#include "app_commands.h"
#include "list_view.h"
#include "main_window.h"
#include "res/ui_icons.h"
#include "sdl_host.h"
#include "text.h"
#include "ui_text.h"
#include "text_field.h"
#include "theme.h"

namespace pfapp {
namespace kit = ui::kit;
using draw::Rect;

namespace {

// At 100 %.
constexpr int kW = 560, kH = 480, kPad = 12, kSearchH = 36, kRowH = 44;

std::wstring lower(std::wstring s) {
    for (wchar_t& c : s) c = wchar_t(std::towlower(c));
    return s;
}
std::wstring accessFree(std::wstring s) {
    s.erase(std::remove(s.begin(), s.end(), L'&'), s.end());
    return s;
}

struct Row {
    std::string id;
    std::wstring name, path, keys;  // path: "View > Zoom"; keys: "Ctrl+S" (the first), as the keymap has them now
    std::wstring hay, nameLow;      // what a search looks in (lower case)
    bool option = false;            // an on-or-off command (a check)
    int order = 0;
};

// The commands found here before, newest first ("Find/Recent" in the settings).
constexpr size_t kRecentKept = 8;
std::vector<std::string> recentCommands() {
    const auto l = app().settingsOff ? std::nullopt : app().settings().list("Find/Recent");
    return l ? *l : std::vector<std::string>{};
}
void rememberCommand(const std::string& id) {
    if (app().settingsOff) return;
    std::vector<std::string> l = recentCommands();
    l.erase(std::remove(l.begin(), l.end(), id), l.end());
    l.insert(l.begin(), id);
    if (l.size() > kRecentKept) l.resize(kRecentKept);
    app().settings().set("Find/Recent", l);
}

// Every command a user can give: those in a menu, and the tools of the modes' panels.
std::vector<Row> allRows() {
    std::vector<Row> rows;
    std::map<std::wstring, int> names;
    for (const pfe::Command& c : app().commands.all()) {
        if (c.id == "view.findCommand" || !c.run) continue;
        if (c.menu.empty() && c.id.rfind("tool.", 0) != 0) continue;
        Row r;
        r.id = c.id;
        r.name = accessFree(pfe::tr(accessFree(widen(c.label))));
        // A tool with no menu is in its mode's panel (the tool rows of the Terrain and Units panels).
        const bool unitTool = c.id == "tool.select" || c.id == "tool.place" || c.id == "tool.erase";
        std::wstring path = accessFree(widen(c.menu.empty() ? std::string(unitTool ? "Units panel" : "Terrain panel") : c.menu));
        for (size_t at; (at = path.find(L'/')) != std::wstring::npos;) path.replace(at, 1, L" > ");
        r.path = path;
        r.option = bool(c.checked);
        const auto& keys = app().keymap.keys(c.id);
        std::wstring all;
        for (const pfe::KeySeq& k : keys) all += L" " + widen(pfe::keysText(k));
        if (!keys.empty()) r.keys = widen(pfe::keysText(keys.front()));
        else if (!c.shortcut.empty()) r.keys = widen(c.shortcut), all = L" " + r.keys;
        r.hay = all;
        ++names[lower(r.name)];
        rows.push_back(std::move(r));
    }
    for (size_t i = 0; i < rows.size(); ++i) {
        Row& r = rows[i];
        // Out of its menu a name can say too little ("50%", "Player 1"): it starts with its submenu's name then.
        const size_t last = r.path.rfind(L" > ");
        const std::wstring menu = last == std::wstring::npos ? r.path : r.path.substr(last + 3);
        if ((last != std::wstring::npos || names[lower(r.name)] > 1) && lower(r.name).find(lower(menu)) == std::wstring::npos)
            r.name = menu + L": " + r.name;
        r.nameLow = lower(r.name);
        r.hay = lower(r.name + L" " + r.path + r.hay);
        r.order = int(i);
    }
    // The commands run from here last, first (an empty search lists the table as it is).
    const std::vector<std::string> recent = recentCommands();
    std::stable_sort(rows.begin(), rows.end(), [&](const Row& a, const Row& b) {
        return std::find(recent.begin(), recent.end(), a.id) - recent.begin() < std::find(recent.begin(), recent.end(), b.id) - recent.begin();
    });
    return rows;
}

// How well `q` (lower case) finds a row: every word of it in the row's text; else its letters in order in the name (a
// fuzzy "zin" for Zoom In). 0: not at all.
int score(const Row& r, const std::wstring& q) {
    std::vector<std::wstring> words;
    for (size_t i = 0; i < q.size();) {
        while (i < q.size() && q[i] == L' ') ++i;
        size_t j = i;
        while (j < q.size() && q[j] != L' ') ++j;
        if (j > i) words.push_back(q.substr(i, j - i));
        i = j;
    }
    if (words.empty()) return 1;
    bool all = true;
    int s = 1000;
    for (const std::wstring& w : words) {
        const size_t at = r.hay.find(w);
        if (at == std::wstring::npos) {
            all = false;
            break;
        }
        const size_t inName = r.nameLow.find(w);
        if (inName == 0) s += 400;
        else if (inName != std::wstring::npos) s += (r.nameLow[inName - 1] == L' ' ? 200 : 100);
    }
    if (all) return s;
    // Letters in order, fewer gaps first.
    std::wstring letters;
    for (const std::wstring& w : words) letters += w;
    size_t at = 0;
    int gaps = 0;
    for (wchar_t ch : letters) {
        const size_t f = r.nameLow.find(ch, at);
        if (f == std::wstring::npos) return 0;
        gaps += int(f - at);
        at = f + 1;
    }
    return std::max(1, 500 - gaps * 10);
}

class SearchField : public kit::TextField {
public:
    std::function<void(int)> move;
    bool key(const draw::KeyEvent& e) override {
        if (e.down && move && !(e.mods & (draw::kCtrl | draw::kAlt))) {
            switch (e.key) {
            case draw::Key::Up: return move(-1), true;
            case draw::Key::Down: return move(1), true;
            case draw::Key::PageUp: return move(-10), true;
            case draw::Key::PageDown: return move(10), true;
            default: break;
            }
        }
        return kit::TextField::key(e);
    }
};

class PickList : public kit::ListView {
public:
    std::function<void(int)> pick;
    bool mouse(const draw::MouseEvent& e) override {
        const int row = rowAt(e.pt);
        if (e.kind == draw::MouseKind::Down && e.button == 0) pressed_ = row;
        const bool used = kit::ListView::mouse(e);
        if (e.kind == draw::MouseKind::Up && e.button == 0 && row >= 0 && row == pressed_ && pick) pick(row);
        if (e.kind == draw::MouseKind::Up) pressed_ = -1;
        return used;
    }

private:
    int pressed_ = -1;
};

class FindCommand : public draw::View {
public:
    std::string chosen;

    explicit FindCommand(std::wstring query) : all_(allRows()) {
        field_.setPlaceholder(pfe::tr(L"Find a command by name, menu or key"));
        field_.setPlain(true);
        field_.onChange = [this] { refresh(); };
        field_.onEnter = [this] { take(list_.cursor()); };
        field_.onEscape = [this] { finish(); };
        field_.move = [this](int step) {
            const int n = list_.count();
            if (!n) return;
            const int at = list_.cursor() < 0 ? 0 : list_.cursor();
            const int next = ((at + step) % n + n) % n;
            list_.selectOnly(next);
            list_.ensureVisible(next);
        };
        list_.setRowHeight(kRowH);
        list_.setEmptyHint(pfe::tr(L"None"));
        list_.label = [this](int i) { return all_[size_t(rows_[size_t(i)])].name; };
        list_.paintRow = [this](draw::Canvas& c, int i, Rect r, kit::RowState s) { paintRow(c, i, r, s); };
        list_.onActivate = [this](int i) { take(i); };
        list_.pick = [this](int i) { take(i); };
        add(field_, {});
        add(list_, {});
        if (!query.empty()) field_.setText(query);
        refresh();
    }

    void resized() override {
        const int p = kit::px(kPad), sh = kit::px(kSearchH), fh = kit::px(kit::kFieldH);
        const int fx = p + kit::px(28);
        field_.setFrame({fx, p + (sh - fh) / 2, width() - p - kit::px(90), p + (sh - fh) / 2 + fh});
        list_.setFrame({kit::px(6), p + sh + kit::px(15), width() - kit::px(6), height() - kit::px(6)});
    }

    void paint(draw::Canvas& c) override {
        if (!focused_ && host()) focused_ = true, field_.focus();
        const auto& t = kit::theme();
        c.fill({0, 0, width(), height()}, t.panel);
        c.frame({0, 0, width(), height()}, t.borderHot);
        const int p = kit::px(kPad), sh = kit::px(kSearchH), is = kit::px(20);
        c.icon({p, p + (sh - is) / 2, p + is, p + (sh + is) / 2}, int(UiIcon::Search), t.dim, is);
        c.text({width() - p - kit::px(90), p, width() - p, p + sh}, plural(int(rows_.size()), L"command", L"commands"), t.dim,
               draw::kRight | draw::kMiddle);
        c.fill({p, p + sh + kit::px(8), width() - p, p + sh + kit::px(9)}, t.border);
    }

    bool key(const draw::KeyEvent& e) override {
        if (e.down && e.key == draw::Key::Escape) return finish(), true;
        return false;
    }

private:
    void refresh() {
        const std::wstring q = lower(field_.text());
        std::vector<std::pair<int, int>> found;  // score, row
        for (size_t i = 0; i < all_.size(); ++i)
            if (const int s = score(all_[i], q)) found.push_back({s, int(i)});
        std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        rows_.clear();
        for (const auto& f : found) rows_.push_back(f.second);
        list_.setCount(int(rows_.size()));
        list_.setScrollTop(0);
        if (!rows_.empty()) list_.selectOnly(0);
        invalidate();
    }

    // The name (gray when it cannot run now, a check when it is on), and under it its menus and its key.
    void paintRow(draw::Canvas& c, int i, Rect r, kit::RowState s) {
        const auto& t = kit::theme();
        const Row& row = all_[size_t(rows_[size_t(i)])];
        const pfe::Command* cmd = app().commands.find(row.id);
        const bool can = cmd && app().canRun(cmd->id), on = cmd && cmd->isChecked();
        const Rect box{r.left + kit::px(2), r.top + kit::px(2), r.right - kit::px(2), r.bottom - kit::px(2)};
        if (s.selected) c.roundBox(box, t.sel, t.sel, float(kit::px(6)));
        else if (s.hot) c.roundBox(box, t.rowHot, t.rowHot, float(kit::px(6)));
        const int mid = (r.top + r.bottom) / 2, is = kit::px(16), x = r.left + kit::px(36);
        const Rect ib{r.left + kit::px(12), mid - is / 2, r.left + kit::px(12) + is, mid + is / 2};
        if (on) c.icon(ib, int(UiIcon::Check), t.accent, is);
        else if (!row.option) c.icon(ib, int(UiIcon::ChevronRight), t.dim, is);
        const draw::Color name = !can ? t.faint : s.selected && !t.light ? t.onText : t.text;  // (the light sel is pale)
        c.text({x, r.top + kit::px(3), r.right - kit::px(12), mid + kit::px(1)}, row.name, name, draw::kMiddle | draw::kEllipsis);
        const draw::Font was = c.setFont(c.font({draw::Face::Ui, kit::px(11)}));
        // A gray command says why in place of its menus (UX-41).
        const std::wstring why = can ? std::wstring() : app().whyNot(row.id);
        c.text({x, mid + kit::px(1), r.right - kit::px(12), r.bottom - kit::px(3)}, why.empty() ? row.path : why, t.dim, draw::kMiddle | draw::kEllipsis);
        if (!row.keys.empty()) c.text({x, mid + kit::px(1), r.right - kit::px(12), r.bottom - kit::px(3)}, row.keys, t.dim, draw::kRight | draw::kMiddle);
        c.setFont(was);
    }

    void take(int i) {
        if (i < 0 || i >= int(rows_.size())) return;
        chosen = all_[size_t(rows_[size_t(i)])].id;
        finish();
    }
    void finish() {
        if (draw::Host* h = host()) h->closeWindow(*this);
    }

    std::vector<Row> all_;
    std::vector<int> rows_;
    SearchField field_;
    PickList list_;
    bool focused_ = false;
};

void showFindCommand() {
    if (!app().main || !app().host) return;
    // A snapshot cannot type: PUDFORGE_FIND_QUERY gives it a search (the headless check of the ranking).
    const char* shotQuery = app().settingsOff ? std::getenv("PUDFORGE_FIND_QUERY") : nullptr;
    FindCommand pick(shotQuery ? widen(shotQuery) : std::wstring());
    MainWindow& w = *app().main;
    const int pw = kit::px(kW), ph = kit::px(kH);
    const int x = std::max(0, (w.width() - pw) / 2), y = std::max(0, (w.height() - ph) / 3);
    draw::WindowSpec spec;
    spec.kind = draw::WindowKind::Popup;
    spec.at = {x, y, x + pw, y + ph};
    pick.setSize(pw, ph);
    app().host->runModal(w, pick, spec);
    if (pick.chosen.empty()) return;
    const pfe::Command* c = app().commands.find(pick.chosen);
    if (!c) return;
    if (!app().canRun(c->id)) return app().refused(c->id);
    rememberCommand(c->id);
    app().run(c->id);
}

void addCommands() {
    defineCommand("view.findCommand", "Find &command…", "View", {"Ctrl+P"}, [] { app().later(showFindCommand); }, [] { return true; });
}

MoreCommands reg(addCommands);

}  // namespace

}  // namespace pfapp

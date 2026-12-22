#include "start_page.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>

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
    {"file.new", UiIcon::New, L"New map", L"A blank map, of the size and terrain you set."},
    {"file.open", UiIcon::Open, L"Open", L"A map (.pud) from your computer."},
    {"file.surprise", UiIcon::Shuffle, L"Surprise map", L"A fair map for 2 or 4 players, ready to play. Each one is different."},
    {"file.generate", UiIcon::Generate, L"Generate", L"Set the land, water and forest"},
    {"file.archive", UiIcon::Archive, L"Open from archive", L"A map in the game's own files"},
    {"file.newModProject", UiIcon::NewProject, L"Mod project", L"For Warcraft II Remastered"},
};
constexpr int kCardCount = int(sizeof kCards / sizeof kCards[0]);
// The first row's cards are large; the second row's are the ways fewer people need, one line each.
constexpr int kLarge = 3;

constexpr char kGitHubUrl[] = "https://github.com/pudforge/PUDForge";

// The recent maps as a grid of pictures (true) or as rows (false); kept as "Start/RecentGrid".
bool recentGrid() { return app().number("Start/RecentGrid", 1) != 0; }

// A recent map's picture: the whole map at one pixel a tile, with the game's colors when the game data is there.
// Kept per path and file date, so a map saved since is drawn again; a file that cannot be read has none.
std::shared_ptr<draw::Bitmap> mapThumbnail(const std::string& path, std::time_t saved) {
    struct Entry {
        std::time_t saved = 0;
        bool art = false;
        std::shared_ptr<draw::Bitmap> bmp;
    };
    static std::map<std::string, Entry> cache;
    const bool art = app().data.ready();
    auto it = cache.find(path);
    if (it != cache.end() && it->second.saved == saved && it->second.art == art) return it->second.bmp;
    Entry e{saved, art, nullptr};
    std::ifstream in(pathOf(path), std::ios::binary);
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    pf_status st{};
    if (pf_map* m = bytes.empty() ? nullptr : pf_map_open(bytes.data(), bytes.size(), &st)) {
        const int w = pf_map_width(m), h = pf_map_height(m);
        if (w > 0 && h > 0) {
            auto bmp = std::make_shared<draw::Bitmap>(w, h);
            pf_map_compose_minimap(m, art ? app().data.tileset(pf_map_tileset(m)) : nullptr, bmp->pixels(), size_t(w) * size_t(h));
            for (int i = 0; i < w * h; ++i) bmp->pixels()[i] |= 0xFF000000u;
            bmp->opaque = true;
            bmp->changed();
            e.bmp = std::move(bmp);
        }
        pf_map_free(m);
    }
    cache[path] = e;
    return e.bmp;
}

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
    c.fill({0, 0, w, h}, t.backdrop);
    const int pad = kit::px(32), gap = kit::px(16);
    const int colW = std::min(w - 2 * pad, kit::px(900));
    const int x1 = std::max(pad, (w - colW) / 2), x2 = x1 + colW;
    int y = pad - scroll_;

    // The program's name, and at the right the game data in use: a quiet line while there is one.
    const bool ready = app().data.ready();
    {
        const int h1 = kit::px(44), is = kit::px(16);
        const draw::Font was = c.setFont(c.font(draw::FontDesc{draw::Face::Ui, kit::px(32), false, false, false, 600}));
        c.text({x1, y, x2, y + h1}, L"PUDForge", t.text, draw::kMiddle);
        const int nameR = x1 + c.measure(L"PUDForge") + kit::px(24);
        c.setFont(was);
        if (ready) {
            const std::wstring folder = widen(app().data.folder());
            const int w1 = std::min(c.measure(folder), std::max(0, x2 - nameR - is - kit::px(28))) + is + kit::px(28), bh = kit::px(kit::kButtonH);
            const Rect r{x2 - w1, y + (h1 - bh) / 2, x2, y + (h1 + bh) / 2};
            const bool over = hot(r);
            if (over) c.roundBox(r, t.rowHot, draw::kNone, float(kit::px(kit::kRadius)));
            c.icon({r.left + kit::px(8), r.top, r.left + kit::px(8) + is, r.bottom}, int(UiIcon::Folder), over ? t.text : t.dim, is);
            c.text({r.left + kit::px(16) + is, r.top, r.right - kit::px(8), r.bottom}, folder, over ? t.text : t.dim, draw::kMiddle | draw::kPathEllipsis);
            spots_.push_back({r, [] { app().later([] { showGameSetup(false); }); }, pfe::tr(L"The Warcraft II data in use. Click to select another installation."),
                              pfe::tr(L"the Warcraft II data folder")});
        }
        y += h1 + kit::px(20);
    }
    // No game data: nothing else works before it, so it is a banner over the cards.
    if (!ready) {
        const int bh = kit::px(kit::kButtonH), inPad = kit::px(16), is = kit::px(20), boxH = kit::px(64);
        const Rect box{x1, y, x2, y + boxH};
        c.roundBox(box, t.panel, t.warn, float(kit::px(kit::kPanelRadius)));
        c.icon({box.left + inPad, box.top, box.left + inPad + is, box.bottom}, int(UiIcon::Warning), t.warn, is);
        const std::wstring label = pfe::tr(L"Browse\x2026");
        const int bw = std::max(kit::px(kit::kButtonMinW), c.measure(label) + kit::px(28));
        const Rect button{box.right - inPad - bw, box.top + (boxH - bh) / 2, box.right - inPad, box.top + (boxH - bh) / 2 + bh};
        const int tx = box.left + inPad + is + kit::px(12), tr = button.left - kit::px(12), mid = (box.top + box.bottom) / 2;
        c.text({tx, mid - kit::px(20), tr, mid}, pfe::tr(L"Warcraft II was not found"), t.text, draw::kMiddle | draw::kEllipsis);
        c.text({tx, mid, tr, mid + kit::px(20)}, pfe::tr(L"PUDForge draws maps with the game's own artwork. Select the folder the game is in."), t.dim, draw::kMiddle | draw::kEllipsis);
        c.roundBox(button, hot(button) ? t.selHot : t.sel, t.accentLine, float(kit::px(kit::kRadius)));
        c.text(button, label, t.accent, draw::kCenter | draw::kMiddle);
        spots_.push_back({button, [] { app().later([] { showGameSetup(false); }); }, pfe::tr(L"Select the folder Warcraft II is installed in"),
                          pfe::tr(L"the Warcraft II data banner")});
        y = box.bottom + kit::px(20);
    }

    // The cards: three large ones, then a row of the other ways.
    {
        const int inPad = kit::px(20), iconS = kit::px(32), smallS = kit::px(20);
        const auto rad = float(kit::px(kit::kPanelRadius));
        const int perRow = kLarge, cardW = (colW - (perRow - 1) * gap) / perRow;
        int textH = 0;
        for (int k = 0; k < kLarge; ++k) textH = std::max(textH, c.measureBox(pfe::tr(kCards[k].text), cardW - 2 * inPad, draw::kWrap).y);
        const int largeH = inPad + iconS + kit::px(14) + kit::px(26) + kit::px(4) + textH + inPad, smallH = kit::px(60);
        const draw::Font titleFont = c.font(draw::FontDesc{draw::Face::Ui, kit::px(19), false, false, false, 600});
        for (int k = 0; k < kCardCount; ++k) {
            const bool large = k < kLarge;
            const int col = k % perRow, top = large ? y : y + largeH + gap;
            const Rect r{x1 + col * (cardW + gap), top, x1 + col * (cardW + gap) + cardW, top + (large ? largeH : smallH)};
            const bool on = cardEnabled(k), over = on && hot(r), focused = on && hasFocus() && kit::keyboardFocus() && focusRow_ < 0 && card_ == k;
            if (on) c.roundBox(r, over ? t.ctlHot : large ? t.ctl : t.panel, over ? t.accentLine : t.border, rad);
            else c.roundBox(r, t.readOnly, t.readOnlyLine, rad);
            const std::wstring name = pfe::tr(kCards[k].name), text = pfe::tr(kCards[k].text);
            const draw::Color ink = on ? t.accent : t.faint, title = on ? t.text : t.faint, note = on ? t.dim : t.faint;
            if (large) {
                c.icon({r.left + inPad, r.top + inPad, r.left + inPad + iconS, r.top + inPad + iconS}, int(kCards[k].icon), ink, iconS);
                const int ty = r.top + inPad + iconS + kit::px(14);
                const draw::Font was = c.setFont(titleFont);
                c.text({r.left + inPad, ty, r.right - inPad, ty + kit::px(26)}, name, title, draw::kMiddle | draw::kEllipsis);
                c.setFont(was);
                c.text({r.left + inPad, ty + kit::px(30), r.right - inPad, r.bottom - inPad}, text, note, draw::kWrap);
            } else {
                const int tx = r.left + inPad + smallS + kit::px(14), mid = (r.top + r.bottom) / 2;
                c.icon({r.left + inPad, r.top, r.left + inPad + smallS, r.bottom}, int(kCards[k].icon), ink, smallS);
                c.text({tx, mid - kit::px(20), r.right - kit::px(12), mid}, name, title, draw::kMiddle | draw::kEllipsis);
                c.text({tx, mid, r.right - kit::px(12), mid + kit::px(20)}, text, note, draw::kMiddle | draw::kEllipsis);
            }
            if (focused) kit::paintFocusRing(c, r, kit::px(kit::kPanelRadius));
            if (on) spots_.push_back({r, [k] { runCard(k); }, commandTip(kCards[k].command), std::wstring(L"the ") + kCards[k].name + L" card"});
            else {
                const std::wstring why = app().whyNot(kCards[k].command);
                spots_.push_back({r, nullptr, why.empty() ? std::wstring(pfe::tr(L"Select the Warcraft II folder first: maps use the game's artwork")) : why,
                                  std::wstring(L"the ") + kCards[k].name + L" card"});
            }
        }
        y += largeH + gap + smallH + kit::px(32);
    }

    // The recent maps: a row each, its name, folder and date ("Not found", in the warning color, for a file that is gone).
    {
        const draw::Font headFont = c.font(draw::FontDesc{draw::Face::Ui, kit::px(15), true});
        const draw::Font was = c.setFont(headFont);
        c.text({x1, y, x2, y + kit::px(24)}, pfe::tr(L"Recent"), t.text, draw::kMiddle);
        c.setFont(was);
        // List or pictures: two joined buttons at the right of the heading.
        const bool grid = recentGrid();
        grid_ = grid;
        {
            const int bw = kit::px(28), bh = kit::px(24);
            for (int k = 0; k < 2; ++k) {
                const Rect br{x2 - (2 - k) * bw, y, x2 - (1 - k) * bw, y + bh};
                const bool on = (k == 1) == grid, over = hot(br);
                if (on || over) c.roundBox(br, on ? t.sel : t.ctlHot, on ? t.accentLine : draw::kNone, float(kit::px(kit::kRadius)));
                c.icon(br, int(k ? UiIcon::PictureView : UiIcon::ListView), on ? t.text : t.dim, kit::px(16));
                spots_.push_back({br, [k] {
                                      app().setNumber("Start/RecentGrid", k);
                                      if (app().main) app().main->invalidate();
                                  },
                                  k ? pfe::tr(L"Show the recent maps as pictures") : pfe::tr(L"Show the recent maps as a list"),
                                  pfe::tr(L"the recent maps' view buttons")});
            }
        }
        y += kit::px(28);
        y += kit::px(6);
        const int lineH = kit::px(32), is = kit::px(16);
        if (rows_.empty()) {
            c.text({x1 + kit::px(8), y, x2, y + lineH}, pfe::tr(L"None"), t.dim, draw::kMiddle);
            y += lineH;
        }
        if (grid && !rows_.empty()) {
            // A picture each, its name under it and the date (or "Not found") under that.
            const int cellW = kit::px(150), cgap = kit::px(12), inPad = kit::px(8);
            cols_ = std::max(1, (colW + cgap) / (cellW + cgap));
            const int cw = (colW - (cols_ - 1) * cgap) / cols_;
            const int picH = cw - 2 * inPad, ch = inPad + picH + kit::px(6) + kit::px(20) + kit::px(18) + inPad;
            y += kit::px(6);
            for (size_t i = 0; i < rows_.size(); ++i) {
                const pfe::RecentRow& row = rows_[i];
                const int col = int(i) % cols_, line = int(i) / cols_;
                const Rect r{x1 + col * (cw + cgap), y + line * (ch + cgap), x1 + col * (cw + cgap) + cw, y + line * (ch + cgap) + ch};
                rowRects_.push_back(r);
                const bool over = hot(r), focused = hasFocus() && kit::keyboardFocus() && focusRow_ == int(i);
                c.roundBox(r, over ? t.ctlHot : t.ctl, over ? t.borderHot : t.border, float(kit::px(kit::kPanelRadius)));
                if (focused) kit::paintFocusRing(c, r, kit::px(kit::kPanelRadius));
                spots_.push_back({r, [this, i] { openRow(i); }, widen(row.path), pfe::tr(L"the recent map ") + widen(row.name), int(i)});
                const Rect pic{r.left + inPad, r.top + inPad, r.right - inPad, r.top + inPad + picH};
                const bool project = pfe::fileNameOf(row.path).find(".w2proj") != std::string::npos;
                std::shared_ptr<draw::Bitmap> bmp = row.found && !project ? mapThumbnail(row.path, row.saved) : nullptr;
                if (bmp) {
                    // The map's shape kept, in the middle of the square.
                    const int bw = bmp->width(), bh = bmp->height();
                    const int dw = bw >= bh ? pic.width() : pic.width() * bw / bh, dh = bh >= bw ? pic.height() : pic.height() * bh / bw;
                    const Rect d{pic.left + (pic.width() - dw) / 2, pic.top + (pic.height() - dh) / 2, pic.left + (pic.width() + dw) / 2,
                                 pic.top + (pic.height() + dh) / 2};
                    c.bitmap(*bmp, {0, 0, bw, bh}, d);
                    c.frame({d.left - 1, d.top - 1, d.right + 1, d.bottom + 1}, t.border);
                } else {
                    c.fill(pic, t.panel);
                    const int big = kit::px(40);
                    c.icon(pic, int(project ? UiIcon::Project : UiIcon::Map), row.found ? t.dim : t.faint, big);
                }
                int ty = pic.bottom + kit::px(6);
                c.text({r.left + inPad, ty, r.right - inPad, ty + kit::px(20)}, widen(row.name), row.found ? t.text : t.dim, draw::kMiddle | draw::kEllipsis);
                ty += kit::px(20);
                const std::wstring date = row.found ? widen(pfe::recentDate(row.saved)) : pfe::tr(L"Not found");
                c.text({r.left + inPad, ty, r.right - inPad, ty + kit::px(18)}, date, row.found ? t.dim : t.warn, draw::kMiddle | draw::kEllipsis);
                if (over || !row.found) {
                    const int rb = kit::px(kit::kIconBox);
                    const Rect rm{pic.right - rb - kit::px(4), pic.top + kit::px(4), pic.right - kit::px(4), pic.top + kit::px(4) + rb};
                    const bool overRm = hot(rm);
                    c.roundBox(rm, overRm ? t.badFill : t.panel, draw::kNone, float(kit::px(kit::kRadius)));
                    c.icon(rm, int(UiIcon::Close), overRm ? t.bad : t.dim, kit::px(16));
                    spots_.push_back({rm, [this, i] { removeRow(i); }, pfe::tr(L"Remove from list"), L"the recent map " + widen(row.name), int(i), true});
                }
            }
            const int lines = (int(rows_.size()) + cols_ - 1) / cols_;
            y += lines * (ch + cgap) - cgap;
        }
        for (size_t i = 0; i < (grid ? 0 : rows_.size()); ++i) {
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
                Spot s{rm, [this, i] { removeRow(i); }, pfe::tr(L"Remove from list"), L"the recent map " + widen(row.name), int(i), true};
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
        link(pfe::tr(L"User guide"), UiIcon::Help, [] { app().later([] { app().run("help.guide"); }); }, commandTip("help.guide"));
        link(L"Discord", UiIcon::Discord, [] { openUrl(kDiscordUrl); }, pfe::tr(L"Join the PUDForge server on Discord"));
        link(L"GitHub", UiIcon::Link, [] { openUrl(kGitHubUrl); }, pfe::tr(L"Open PUDForge's page on GitHub"));
        link(pfe::tr(L"Report issue"), UiIcon::Feedback, [] { app().later([] { app().run("help.report"); }); },
             pfe::tr(L"Report a problem or an idea, also from any right-click menu"));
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
    folder.label = pfe::tr(L"Show in folder");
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
    rm.label = pfe::tr(L"Remove from list");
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
        // In the pictures, Left and Right go through the maps.
        if (grid_ && focusRow_ >= 0) {
            focusRow_ = std::clamp(focusRow_ + (e.key == draw::Key::Left ? -1 : 1), 0, std::max(0, n - 1));
            break;
        }
        focusRow_ = -1;
        card_ = std::clamp(card_ + (e.key == draw::Key::Left ? -1 : 1), 0, kCardCount - 1);
        break;
    case draw::Key::Down:
        if (n) focusRow_ = focusRow_ < 0 ? 0 : std::min(focusRow_ + (grid_ ? cols_ : 1), n - 1);
        break;
    case draw::Key::Up: focusRow_ = focusRow_ < (grid_ ? cols_ : 1) ? -1 : focusRow_ - (grid_ ? cols_ : 1); break;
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
    defineCommand("file.start", "Start &page", "File", {}, [] { app().main->showStart(true); }, [] { return app().main && !app().docs.empty(); },
                  [] { return app().main && app().main->startShown(); });
    // (SHL-47: round at the ends)
    defineCommand("window.nextTab", "&Next map", "View/Map &tabs", {"Ctrl+Tab"}, [] { stepTab(1); }, [] { return app().docs.size() > 1; });
    defineCommand("window.prevTab", "&Previous map", "View/Map &tabs", {"Ctrl+Shift+Tab"}, [] { stepTab(-1); },
                  [] { return app().docs.size() > 1; });
}
MoreCommands registerStart(addStartCommands);

}  // namespace

}  // namespace pfapp

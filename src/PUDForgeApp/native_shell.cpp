// The system's own shell (native_shell.h): on macOS the menus as the system's (mac_shell.mm draws them), the title
// bar's document and the Mac key symbols; elsewhere nothing. After StarDraft's sdl_native_menus.inc.

#include "native_shell.h"

#include <cwchar>
#include <cwctype>
#include <string>
#include <utility>

#ifdef __APPLE__
#include <SDL3/SDL.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <functional>
#include <set>
#include <vector>

#include "app.h"
#include "app_commands.h"
#include "commands.h"
#include "mac_shell.h"
#include "menu.h"
#include "sdl_host.h"
#include "text.h"
#endif

namespace pfapp {

#ifdef __APPLE__
namespace kit = ui::kit;

namespace {

bool gOn = false;
std::string gBarSig;  // the titles the menu bar was made with: the same titles are not made again
// The runs of each menu's items as the menu last opened. A pick's tag is (menu + 1) * kStride + the item's place.
std::vector<std::vector<std::function<void()>>> gRuns;
constexpr int kStride = 100000;
constexpr int kAboutTag = -2, kSettingsTag = -3, kMapTag = -1000;  // an open map of the Window menu: kMapTag - its index

std::string utf8Of(unsigned cp) {
    std::string s;
    if (cp < 0x80) s += char(cp);
    else if (cp < 0x800) s += char(0xC0 | (cp >> 6)), s += char(0x80 | (cp & 0x3F));
    else s += char(0xE0 | (cp >> 12)), s += char(0x80 | ((cp >> 6) & 0x3F)), s += char(0x80 | (cp & 0x3F));
    return s;
}

// The key equivalent of a shortcut text ("Ctrl+Shift+S": "s" with Cmd and Shift; Ctrl is Cmd and Alt is Option).
// False when the text is no key, or a key the menus must not show: one with no modifier (a tool's letter, Esc, Del)
// other than an F key, as the window runs those only where no text field types.
bool macKeyOf(const std::wstring& shortcut, std::string& key, unsigned& mods) {
    if (shortcut.find(L", ") != std::wstring::npos) return false;  // (a two-key shortcut: no menu can show it)
    const auto c = pfe::parseShortcut(narrow(shortcut));
    if (!c) return false;
    mods = (c->ctrl ? pfmac::kCmd : 0) | (c->shift ? pfmac::kShift : 0) | (c->alt ? pfmac::kOption : 0);
    const std::string& k = c->key;
    const bool fKey = k.size() >= 2 && k[0] == 'F';
    if (!mods && !fKey) return false;
    if (k.size() == 1) {
        key = std::string(1, char(std::tolower(static_cast<unsigned char>(k[0]))));
        return true;
    }
    // (NSEvent's function key characters: NSDeleteFunctionKey, the arrows, Home, End, the pages, Insert and F1)
    static const std::pair<const char*, unsigned> kNames[] = {
        {"Del", 0xF728}, {"Backspace", 0x08}, {"Tab", 0x09}, {"Enter", 0x0D}, {"Esc", 0x1B}, {"Space", 0x20}, {"Left", 0xF702},
        {"Right", 0xF703}, {"Up", 0xF700}, {"Down", 0xF701}, {"Home", 0xF729}, {"End", 0xF72B}, {"PgUp", 0xF72C}, {"PgDn", 0xF72D}, {"Ins", 0xF727}};
    for (const auto& [name, cp] : kNames)
        if (k == name) return key = utf8Of(cp), true;
    if (fKey) return key = utf8Of(0xF704 + unsigned(std::atoi(k.c_str() + 1) - 1)), true;
    return false;
}

// A label as macOS writes it: "..." at the end is the ellipsis character.
std::string macTitle(const std::wstring& label) {
    std::wstring t = label;
    t.erase(std::remove(t.begin(), t.end(), L'&'), t.end());
    if (t.size() > 3 && t.compare(t.size() - 3, 3, L"...") == 0) t.replace(t.size() - 3, 3, L"\x2026");
    return narrow(t);
}

// No separator first, last or two together.
void tidy(std::vector<pfmac::MenuItem>& items) {
    std::vector<pfmac::MenuItem> out;
    for (pfmac::MenuItem& it : items) {
        if (it.separator && (out.empty() || out.back().separator)) continue;
        out.push_back(std::move(it));
    }
    while (!out.empty() && out.back().separator) out.pop_back();
    items = std::move(out);
}

// The items that macOS keeps in the application menu (About, Settings, Quit), by their labels in the menus.
bool inApplicationMenu(const kit::MenuItem& it) {
    for (const char* id : {"file.exit", "help.about", "tools.options"})
        if (it.label == app().item(id).label) return true;
    return false;
}

// The kit's items as the system's. `tagOf` gives each item that runs its tag (and keeps what it runs).
std::vector<pfmac::MenuItem> macItems(const std::vector<kit::MenuItem>& items, bool bar, const std::function<int(const kit::MenuItem&)>& tagOf) {
    std::vector<pfmac::MenuItem> out;
    for (const kit::MenuItem& it : items) {
        pfmac::MenuItem m;
        if (it.separator) m.separator = true;
        else {
            if (bar && it.sub.empty() && inApplicationMenu(it)) continue;
            m.title = macTitle(it.label), m.checked = it.checked, m.enabled = it.enabled;
            if (!it.sub.empty()) {
                m.sub = macItems(it.sub, bar, tagOf);
                if (m.sub.empty()) continue;
            } else {
                m.tag = tagOf(it);
                if (!macKeyOf(it.shortcut, m.key, m.mods)) m.key.clear(), m.mods = 0;
            }
        }
        out.push_back(std::move(m));
    }
    tidy(out);
    return out;
}

// The program waits for a dialog: its own (the host's modal loop) or the system's. The menu bar's picks do nothing then.
bool waiting() {
    App* a = appIfAny();
    return !a || (a->host && a->host->modalOpen()) || pfmac::dialogOpen();
}

// Menu `menu`'s items now (mac_shell.h: as it opens); -1: the Window menu's open maps.
std::vector<pfmac::MenuItem> refresh(int menu) {
    std::vector<pfmac::MenuItem> out;
    App* a = appIfAny();
    if (!a) return out;
    if (menu < 0) {
        for (int i = 0; i < int(a->docs.size()); ++i) {
            pfmac::MenuItem m;
            m.title = a->docs[size_t(i)]->name, m.tag = kMapTag - i, m.checked = i == a->active;
            out.push_back(std::move(m));
        }
        return out;
    }
    const std::vector<kit::MenuGroup> groups = buildMenus();
    if (menu >= int(groups.size())) return out;
    if (gRuns.size() < groups.size()) gRuns.resize(groups.size());
    std::vector<std::function<void()>>& runs = gRuns[size_t(menu)];
    runs.clear();
    return macItems(groups[size_t(menu)].items, true, [&](const kit::MenuItem& it) {
        runs.push_back(it.run);
        return (menu + 1) * kStride + int(runs.size()) - 1;
    });
}

void pick(int tag) {
    if (waiting()) return;
    if (tag == kAboutTag) return app().later([] { app().run("help.about"); });
    if (tag == kSettingsTag) return app().later([] { app().run("tools.options"); });
    if (tag <= kMapTag) {
        const int i = kMapTag - tag;
        return app().later([i] {
            if (i < int(app().docs.size())) app().activate(i);
        });
    }
    const int menu = tag / kStride - 1, at = tag % kStride;
    if (menu < 0 || menu >= int(gRuns.size()) || at >= int(gRuns[size_t(menu)].size())) return;
    if (const std::function<void()> run = gRuns[size_t(menu)][size_t(at)]) run();  // (a command's run goes through app().later)
}

}  // namespace

void useNativeShell() {
    gOn = true;
    kit::Menu::setShortcutText([](const std::wstring& s) { return keysText(s, true); });
    kit::Menu::setNativeHook([](ui::draw::View&, ui::draw::Point, const std::vector<kit::MenuItem>& items, const kit::MenuItem*& picked) {
        std::vector<const kit::MenuItem*> flat;
        const std::vector<pfmac::MenuItem> mac = macItems(items, false, [&](const kit::MenuItem& it) {
            flat.push_back(&it);
            return int(flat.size()) - 1;
        });
        const int tag = pfmac::popupMenu(mac);
        picked = tag >= 0 && tag < int(flat.size()) ? flat[size_t(tag)] : nullptr;
        return true;
    });
    gBarSig.clear();
}

bool nativeMenuBar() { return gOn; }

void nativeMenusChanged() {
    if (!gOn || !appIfAny()) return;
    std::vector<std::string> titles;
    for (const kit::MenuGroup& g : buildMenus()) titles.push_back(macTitle(g.label));
    std::string sig;
    for (const std::string& t : titles) sig += t + '\x1f';
    if (sig == gBarSig) return;  // (the items are read again as each menu opens)
    pfmac::MenuTexts t;
    t.app = "PUDForge", t.about = "About PUDForge", t.settings = "Settings\xE2\x80\xA6", t.services = "Services";
    t.hide = "Hide PUDForge", t.hideOthers = "Hide Others", t.showAll = "Show All", t.quit = "Quit PUDForge";
    t.window = "Window", t.minimize = "Minimize", t.zoom = "Zoom", t.bringAll = "Bring All to Front";
    if (pfmac::setMenuBar(t, kAboutTag, kSettingsTag, titles, refresh, pick)) gBarSig = sig;
    else if (app().host) app().host->timer(250, [] { nativeMenusChanged(); });  // (a menu is open: when it has closed)
}

void nativeDocumentChanged(SDL_Window* window, const std::string& path, bool edited) {
    if (!gOn || !window) return;
    static std::set<SDL_Window*> setUp;
    if (setUp.insert(window).second) pfmac::setupWindow(window);
    pfmac::setWindowDocument(window, path, edited);
}

#else

void useNativeShell() {}
bool nativeMenuBar() { return false; }
void nativeMenusChanged() {}
void nativeDocumentChanged(SDL_Window*, const std::string&, bool) {}

#endif

// StarDraft's shellKeysText: the Mac order of the symbols is Control, Option, Shift, Command.
std::wstring keysText(const std::wstring& s, bool whole) {
#ifdef __APPLE__
    static const std::pair<const wchar_t*, const wchar_t*> kKeys[] = {
        {L"wheel", nullptr}, {L"click", nullptr}, {L"drag", nullptr}, {L"Backspace", L"\x232B"}, {L"Plus", L"+"}, {L"Minus", L"-"},
        {L"Del", L"\x2326"}, {L"Tab", L"\x21E5"}, {L"Enter", L"\x21A9"}, {L"Esc", L"\x238B"}, {L"Home", L"\x2196"}, {L"End", L"\x2198"},
        {L"PgUp", L"\x21DE"}, {L"PgDn", L"\x21DF"}, {L"Left", L"\x2190"}, {L"Right", L"\x2192"}, {L"Up", L"\x2191"}, {L"Down", L"\x2193"},
        {L"Space", L"Space"}};
    auto word = [](wchar_t c) { return std::iswalnum(wint_t(c)) != 0; };
    std::wstring out;
    for (size_t i = 0; i < s.size();) {
        if (i == 0 || !word(s[i - 1])) {
            bool ctrl = false, shift = false, alt = false;
            size_t j = i;
            for (bool more = true; more;) {
                more = false;
                for (auto [name, flag] : {std::pair{L"Ctrl+", &ctrl}, std::pair{L"Cmd+", &ctrl}, std::pair{L"Shift+", &shift}, std::pair{L"Alt+", &alt}}) {
                    const size_t n = std::wcslen(name);
                    if (s.compare(j, n, name) == 0 && j + n < s.size()) j += n, *flag = more = true;
                }
            }
            if (ctrl || shift || alt || whole) {
                const std::wstring mods = std::wstring(alt ? L"\x2325" : L"") + (shift ? L"\x21E7" : L"") + (ctrl ? L"\x2318" : L"");
                std::wstring key;
                size_t end = j;
                for (const auto& [name, symbol] : kKeys) {
                    const size_t n = std::wcslen(name);
                    if (s.compare(j, n, name) == 0 && (j + n == s.size() || !word(s[j + n]))) {
                        if (!symbol && mods.empty()) break;  // (a "click" with no modifier is a word)
                        key = symbol ? std::wstring(symbol) : L"-" + std::wstring(name), end = j + n;
                        break;
                    }
                }
                if (key.empty() && j + 1 < s.size() && s[j] == L'F' && std::iswdigit(wint_t(s[j + 1]))) {
                    end = j + 1;
                    while (end < s.size() && std::iswdigit(wint_t(s[end]))) ++end;
                    if (end < s.size() && word(s[end])) end = j;
                    else key = s.substr(j, end - j);
                }
                if (key.empty() && !mods.empty() && j < s.size() && s[j] > L' ' && (j + 1 == s.size() || !word(s[j + 1]) || !word(s[j])))
                    key = std::wstring(1, wchar_t(std::towupper(wint_t(s[j])))), end = j + 1;
                if (!key.empty()) {
                    out += mods + key;
                    i = end;
                    continue;
                }
            }
        }
        out += s[i++];
    }
    return out;
#else
    (void)whole;
    return s;
#endif
}

}  // namespace pfapp

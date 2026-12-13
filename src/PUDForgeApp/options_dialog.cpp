// Tools > Options: the program's options as StarDraft's Program options (core/views_options.inc, SHL-83 and SHL-84):
// a list of tabs at the left, the tab's options at the right, and a change applies at once (no OK and no Cancel; Close
// closes). Ctrl+Tab and Ctrl+Shift+Tab go to the next tab and the one before. An option that a command also changes
// (one with no menu item: Find Command and the keys run it too) runs that command, so the menu, the keys and this window cannot disagree. A value that differs
// from a new install has a green label. Also here: the start option that opens the last session's maps again.

#include <algorithm>
#include <filesystem>
#include <memory>

#include "app_commands.h"
#include "appearance.h"
#include "button.h"
#include "check_box.h"
#include "dialog_kit.h"
#include "dialogs.h"
#include "dropdown.h"
#include "form.h"
#include "hd_art.h"
#include "immersive.h"
#include "label.h"
#include "language.h"
#include "list_view.h"
#include "mods/game_memory.h"
#include "options.h"
#include "slider.h"
#include "sound.h"
#include "ui_text.h"
#include "res/ui_icons.h"
#include "text.h"
#include "updates.h"

namespace pfapp {
namespace kit = ui::kit;

namespace {

// ------------------------------------------------------------------ the editor's options

const Editor::Option* option(const char* name) {
    for (const Editor::Option& o : Editor::SavedOptions())
        if (std::string(o.name) == name) return &o;
    return nullptr;
}

// What the options show when no map is open: the saved value, as the next map gets it.
int savedOption(const Editor::Option& o) {
    if (Editor* e = app().ed()) return o.get(*e);
    return app().number(std::string("Editor/") + o.name, o.fallback);
}

void setOption(const Editor::Option& o, int v) {
    app().setNumber(std::string("Editor/") + o.name, v);
    for (auto& d : app().docs)
        if (d->ed) o.set(*d->ed, v);
}

// Forgets the settings file's every value, so a setting added later cannot be the one thing a reset forgets to forget,
// and writes nothing more this session: the running window keeps its layout (moving everything mid-edit is worse than
// waiting for the restart), but writing it all back on the way out would undo the reset.
void forgetEverything() {
    pfe::Settings& s = app().settings();
    for (const std::string& name : s.names()) s.remove(name);
    app().settingsOff = true;
    if (app().main) app().main->menusChanged();  // the recent files are a menu
}

// What a unit looks like, or how the editor works, not anything about the map: nothing here marks it changed.
void refreshMain() {
    if (!app().main) return;
    app().main->mapChanged(false);
    app().main->editorChanged();
    app().main->menusChanged();
}

// ------------------------------------------------------------------ the accent's swatches

// Automatic (the system's accent color) and the eight accent colors in a row: one Tab stop; Left and Right pick the
// one before or after (StarDraft's accentStop_). Slot 0 is Automatic, slot i + 1 the accent i.
class AccentPicker : public draw::View {
public:
    std::function<void(int)> onPick;  // -1: Automatic; else an index of kit::kAccents
    void paint(draw::Canvas& c) override {
        const kit::Theme& th = kit::theme();
        for (int slot = 0; slot < kSlots; ++slot) {
            const draw::Rect r = swatch(slot);
            c.smoothEllipse({float(r.left), float(r.top)}, float(r.width()), float(r.height()), colorOf(slot));
            if (slot == 0) {  // Automatic: an "A" on the system's color
                c.text(r, L"A", th.onText, draw::kCenter | draw::kMiddle);
            }
            if (slot == current()) {
                const int g = kit::px(3);
                c.smoothRoundOutline({r.left - g, r.top - g, r.right + g, r.bottom + g}, float(r.width() / 2 + g), th.text, float(kit::px(2)));
            }
            if (slot == 0) c.fill({r.right + kit::px(8), r.top, r.right + kit::px(9), r.bottom}, th.border);
        }
        if (hasFocus() && kit::keyboardFocus()) {
            const draw::Rect r = swatch(current());
            const int g = kit::px(6);
            kit::paintFocusRing(c, {r.left - g, r.top - g, r.right + g, r.bottom + g}, kit::px(6));
        }
    }
    bool mouse(const draw::MouseEvent& e) override {
        if (e.kind == draw::MouseKind::Move) return true;
        if (e.kind != draw::MouseKind::Down || e.button != 0) return false;
        if (const int i = at(e.pt); i >= 0) pick(i);
        return true;
    }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down || (e.key != draw::Key::Left && e.key != draw::Key::Right)) return false;
        pick(std::clamp(current() + (e.key == draw::Key::Left ? -1 : 1), 0, kSlots - 1));
        return true;
    }
    bool focusable() const override { return true; }
    void focusChanged(bool) override { invalidate(); }
    std::wstring tip(draw::Point p) override {
        const int i = at(p);
        return i < 0 ? std::wstring() : nameOf(i);
    }
    bool hoverTip() const override { return true; }
    std::wstring focusedItem() const override { return nameOf(current()); }

private:
    static constexpr int kSlots = kit::kAccentCount + 1;
    static int current() { return accentAutomatic() ? 0 : accentIndex() + 1; }
    static std::wstring nameOf(int slot) {
        if (slot == 0) return pfe::tr(L"Automatic: the system's accent color");
        return std::wstring(pfe::tr(kit::kAccents[slot - 1].name)) + (slot == 1 ? pfe::tr(L" (default)") : L"");
    }
    static draw::Color colorOf(int slot) {
        if (slot > 0) return kit::accentSwatch(slot - 1);
        double hue = -1;
        const int a = systemAccent(hue);
        return hue >= 0 ? kit::hueSwatch(hue) : kit::accentSwatch(a);
    }
    void pick(int slot) {
        if (onPick) onPick(slot - 1);
        invalidate();
    }
    draw::Rect swatch(int slot) const {
        const int s = kit::px(18), gap = kit::px(10), y = (height() - s) / 2, x = kit::px(6) + slot * (s + gap) + (slot > 0 ? kit::px(8) : 0);
        return {x, y, x + s, y + s};
    }
    int at(draw::Point p) const {
        for (int i = 0; i < kSlots; ++i) {
            const draw::Rect r = swatch(i);
            if (p.x >= r.left - kit::px(4) && p.x < r.right + kit::px(4) && p.y >= 0 && p.y < height()) return i;
        }
        return -1;
    }
};

// ------------------------------------------------------------------ the window

struct TabSpec {
    const char* id;  // the command tools.options.<id> opens the window at this tab
    const wchar_t* name;
    UiIcon icon;
};
const TabSpec kTabs[] = {
    {"general", L"General", UiIcon::Settings},  {"appearance", L"Appearance", UiIcon::Palette}, {"map", L"Map", UiIcon::Map},
    {"sounds", L"Sounds", UiIcon::Sound},       {"feedback", L"Feedback", UiIcon::Immersive},   {"artwork", L"Artwork", UiIcon::PictureView},
    {"keyboard", L"Keyboard", UiIcon::Keyboard}, {"advanced", L"Advanced", UiIcon::Code},
};
constexpr int kTabCount = int(std::size(kTabs));
int gTab = 0;  // the tab the window opens at: the one it was closed on

// The list of tabs at the left and the tab's form at its right; Ctrl+Tab moves between the tabs.
class OptionsPane : public draw::View {
public:
    kit::ListView list;
    std::vector<std::unique_ptr<kit::Form>> pages;

    OptionsPane() {
        list.setCount(kTabCount);
        list.setRowHeight(32);
        list.label = [](int i) { return std::wstring(kTabs[i].name); };
        list.paintRow = [](draw::Canvas& c, int i, draw::Rect row, kit::RowState s) {
            const kit::Theme& th = kit::theme();
            const draw::Rect pill{row.left + kit::px(2), row.top + kit::px(1), row.right - kit::px(2), row.bottom - kit::px(1)};
            if (s.selected) c.roundBox(pill, th.sel, draw::kNone, float(kit::px(kit::kRadius)));
            else if (s.hot) c.roundBox(pill, th.rowHot, draw::kNone, float(kit::px(kit::kRadius)));
            const draw::Color ink = s.selected ? th.accent : th.text;
            const int is = kit::px(16), x = row.left + kit::px(10), y = (row.top + row.bottom - is) / 2;
            c.icon({x, y, x + is, y + is}, int(kTabs[i].icon), s.selected ? th.accent : th.dim, is);
            c.text({x + is + kit::px(10), row.top, row.right - kit::px(4), row.bottom}, kTabs[i].name, ink, draw::kMiddle | draw::kEllipsis);
            if (s.focused && kit::keyboardFocus()) kit::paintFocusRing(c, pill, kit::px(kit::kRadius));
        };
        list.onSelect = [this] {
            if (list.cursor() >= 0) show(list.cursor());
        };
        add(list, {});
    }
    void addPage(std::unique_ptr<kit::Form> f) {
        add(*f, {});
        f->setVisible(false);
        pages.push_back(std::move(f));
    }
    void show(int t) {
        gTab = std::clamp(t, 0, kTabCount - 1);
        for (int i = 0; i < int(pages.size()); ++i) pages[size_t(i)]->setVisible(i == gTab);
        list.selectOnly(gTab);
        invalidate();
    }
    void resized() override {
        const int lw = kit::px(176), gap = kit::px(20);
        list.setFrame({0, 0, lw, height()});
        for (auto& p : pages) p->setFrame({lw + gap, 0, width(), height()});
    }
    void paint(draw::Canvas& c) override {
        const kit::Theme& th = kit::theme();
        const int x = kit::px(176) + kit::px(10);
        c.fill({x, 0, x + 1, height()}, th.border);
    }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down || e.key != draw::Key::Tab || !(e.mods & draw::kCtrl) || (e.mods & draw::kAlt)) return false;
        show((gTab + ((e.mods & draw::kShift) ? kTabCount - 1 : 1)) % kTabCount);
        draw::keyFocusShown() = true;
        list.focus();
        return true;
    }
};

// A button in a form's row, as wide as its name (a form gives its fields the row's whole width).
class ButtonCell : public draw::View {
public:
    kit::Button button;
    ButtonCell(std::wstring text, kit::Tone tone, std::function<void()> click) : button(std::move(text), tone, std::move(click)) { add(button, {}); }
    void paint(draw::Canvas& c) override {
        const int w = std::min(width(), button.preferredWidth(c));
        if (button.frame().right != w) button.setFrame({0, 0, w, height()});
    }
    void resized() override { button.setFrame({0, 0, std::min(width(), kit::px(180)), height()}); }
};

// A check box on an option, saved at once.
struct Tick {
    std::unique_ptr<kit::CheckBox> box;
    int fallback = 0;  // a new install's value: another one shows the label green
};

void showOptionsAt(int tab) {
    gTab = std::clamp(tab, 0, kTabCount - 1);
    OptionsPane pane;
    std::vector<Tick> ticks;  // (pointers into it are kept: reserved so they stay)
    ticks.reserve(32);
    auto tick = [&](const wchar_t* label, bool on, int fallback, std::function<void(bool)> set) -> kit::CheckBox& {
        Tick t{std::make_unique<kit::CheckBox>(label), fallback};
        t.box->setPlainLabel(true);
        t.box->setOn(on);
        t.box->setChanged(int(on) != fallback);
        kit::CheckBox* box = t.box.get();
        box->onChange = [box, fallback, set](bool v) {
            box->setChanged(int(v) != fallback);
            set(v);
        };
        ticks.push_back(std::move(t));
        return *box;
    };
    auto editorTick = [&](const char* name, const wchar_t* label) -> kit::CheckBox& {
        const Editor::Option* o = option(name);
        return tick(label, o && savedOption(*o) != 0, o ? o->fallback : 0, [o](bool v) {
            if (o) setOption(*o, v ? 1 : 0), refreshMain();
        });
    };
    auto settingTick = [&](const char* setting, int fallback, const wchar_t* label) -> kit::CheckBox& {
        return tick(label, app().number(setting, fallback) != 0, fallback, [setting](bool v) {
            app().setNumber(setting, v ? 1 : 0);
            refreshMain();
        });
    };
    // A View menu tick: the command does the change. Null when this build has no such command.
    auto commandTick = [&](const char* id, int fallback, const wchar_t* label) -> kit::CheckBox* {
        const pfe::Command* c = app().commands.find(id);
        if (!c) return nullptr;
        kit::CheckBox& b = tick(label, c->isChecked(), fallback, [id](bool) {
            app().run(id);
            refreshMain();
        });
        return &b;
    };
    auto page = [&]() -> kit::Form& {
        auto f = std::make_unique<kit::Form>();
        f->setLabelWidth(110);
        kit::Form& ref = *f;
        pane.addPage(std::move(f));
        return ref;
    };

    // General: the start, the updates.
    kit::Form& general = page();
    general.addSection(pfe::tr(L"Start"));
    general.addRow(L"", tick(pfe::tr(L"Open the last session's maps on start"), sessionReopenOn(), 0, [](bool v) { setSessionReopenOn(v); }));
    // (after the last session's maps when both are on and the session had none: SHL-125's order)
    general.addRow(L"", tick(pfe::tr(L"Open the last map on start"), lastMapOn(), 0, [](bool v) { setLastMapOn(v); }));
    general.addSection(pfe::tr(L"Saving"));
    // (the save's question about missing start locations has "Do not ask again": this asks again)
    general.addRow(L"", tick(pfe::tr(L"Ask to place missing start locations before a save"), app().number("Save/AskStartLocations", 1) != 0, 1,
                             [](bool v) { app().setNumber("Save/AskStartLocations", v ? 1 : 0); }));
    // The system's program for maps (StarDraft's SHL-85, General > Maps; was Tools > Open ... Files with PUDForge).
    general.addSection(pfe::tr(L"Files"));
    ButtonCell fileTypes(pfe::tr(L"Open Map Files with PUDForge..."), kit::Tone::Normal, [] { app().later([] { app().run("tools.fileTypes"); }); });
    fileTypes.button.setTip(commandTip("tools.fileTypes"));
    fileTypes.button.setEnabled(app().canRun("tools.fileTypes"));
    general.addRow(L"", fileTypes);
    // The language (SHL-87, SHL-104): Automatic and the languages that have a table; applied at the next start.
    general.addSection(pfe::tr(L"Language"));
    std::vector<std::string> langCodes{"auto"};
    std::vector<kit::DropdownItem> langItems{{pfe::tr(L"Automatic (the system's language)")}};
    {
        size_t n = 0;
        const UiLanguage* all = uiLanguages(n);
        for (size_t i = 0; i < n; ++i) langCodes.push_back(all[i].code), langItems.push_back({all[i].name});
    }
    int langAt = 0;
    for (size_t i = 0; i < langCodes.size(); ++i)
        if (langCodes[i] == uiLanguageSetting()) langAt = int(i);
    kit::Dropdown language(langItems, langAt);
    language.setChanged(langAt != 0);
    language.setTip(pfe::tr(L"The language of the menus and windows. A change applies after a restart"));
    language.onChange = [&](int v) {
        if (v < 0 || v >= int(langCodes.size())) return;
        language.setChanged(v != 0);
        setUiLanguageSetting(langCodes[size_t(v)]);
        if (ask(pfe::tr(L"Language"), pfe::tr(L"The new language shows after PUDForge starts again.\n\nThe maps you have open open again."),
                {{pfe::tr(L"&Restart Now"), 1, true}, {pfe::tr(L"&Later"), 0, false, true}}, MsgIcon::Info) == 1)
            app().later([] {
                if (!restartProgram()) app().status(pfe::tr(L"Could not restart PUDForge. Start it again to use the new language."), 1);
            });
    };
    general.addRow(pfe::tr(L"Language"), language);
    general.addSection(pfe::tr(L"Updates"));
    general.addRow(L"", tick(pfe::tr(L"Look for updates on start (once a day)"), updateCheckOn(), 1, [](bool v) { setUpdateCheckOn(v); }));
    ButtonCell checkNow(pfe::tr(L"Check Now"), kit::Tone::Normal, [] { app().later([] { app().run("help.update"); }); });
    checkNow.button.setTip(pfe::tr(L"Look for a newer release now"));
    general.addRow(L"", checkNow);
    general.addNote(isPreviewBuild() ? pfe::tr(L"This is a preview build: it also looks for newer previews.") : pfe::tr(L"Only stable releases are offered."));
    // Mods: PUDForge's own answer about changing a running game (docs/MOD_PROJECTS.md 3.10), and forgetting it.
    general.addSection(pfe::tr(L"Mods"));
    const std::string consent = app().text(pfe::mods::kConsentSetting);
    general.addNote(consent == "allow"  ? pfe::tr(L"Campaign rules: you allowed PUDForge to change the running game, and asked not to be asked again.")
                    : consent == "skip" ? pfe::tr(L"Campaign rules: you chose to skip them, and asked not to be asked again.")
                                        : pfe::tr(L"Campaign rules: PUDForge asks each time a mod would change the running game."));
    ButtonCell askAgain(pfe::tr(L"Ask Again"), kit::Tone::Normal, [] {});
    askAgain.button.onClick = [&askAgain] {
        app().setText(pfe::mods::kConsentSetting, "");
        askAgain.button.setEnabled(false);
        app().status(pfe::tr(L"Forgot the answer about campaign rules"));
    };
    askAgain.button.setTip(pfe::tr(L"Forget the answer, so the next mod that changes campaign rules asks"));
    askAgain.button.setEnabled(!consent.empty());
    general.addRow(L"", askAgain);

    // Appearance: the theme, the accent, the status bar, the units.
    kit::Form& appearance = page();
    appearance.addSection(pfe::tr(L"Colors"));
    kit::Button themeButtons[3];
    const wchar_t* themeNames[3] = {L"Dark", L"Light", L"Automatic"};
    const wchar_t* themeTips[3] = {pfe::tr(L"Dark theme (default)"), pfe::tr(L"Light theme"), pfe::tr(L"As the system's light or dark setting, also when it changes")};
    Pane themeRow;
    auto syncTheme = [&] {
        for (int i = 0; i < 3; ++i) themeButtons[i].setTone(int(themeMode()) == i ? kit::Tone::Primary : kit::Tone::Normal);
    };
    for (int i = 0; i < 3; ++i) {
        themeButtons[i].setText(themeNames[i]);
        themeButtons[i].setTip(themeTips[i]);
        themeButtons[i].setJoined(i > 0, i < 2);
        themeButtons[i].onClick = [&, i] {
            setThemeMode(ThemeMode(i));
            syncTheme();
        };
        themeRow.add(themeButtons[i], {});
    }
    themeRow.place = [&](Pane& p) {
        const int w = std::min(kit::px(110), p.width() / 3);
        for (int i = 0; i < 3; ++i) themeButtons[i].setFrame({i * w, 0, (i + 1) * w, p.height()});
    };
    syncTheme();
    appearance.addRow(pfe::tr(L"Theme"), themeRow);
    AccentPicker accent;
    accent.onPick = [](int i) { i < 0 ? setAccentAutomatic(true) : setAccent(i); };
    appearance.addRow(pfe::tr(L"Accent color"), accent);
    appearance.addNote(pfe::tr(L"The map, the minimap and the palettes are game pictures: they look the same in both themes."));
    if (kit::CheckBox* hints = commandTick("view.keyHints", 1, pfe::tr(L"Show the tool's keys in the status bar"))) {
        appearance.addSection(pfe::tr(L"Status bar"));
        appearance.addRow(L"", *hints);
    }
    appearance.addSection(pfe::tr(L"Diagnostics"));
    appearance.addRow(L"", settingTick("View/Diagnostics", 0, pfe::tr(L"Show frames a second and memory in the status bar")));
    appearance.addSection(pfe::tr(L"Units"));
    kit::Dropdown art({{pfe::tr(L"Command icons")}, {pfe::tr(L"Unit sprites")}}, std::clamp(app().number("View/UnitArt", 0), 0, 1));
    art.setChanged(art.value() != 0);
    art.onChange = [&](int v) {
        art.setChanged(v != 0);
        app().setNumber("View/UnitArt", std::max(0, v));
        refreshMain();
    };
    appearance.addRow(pfe::tr(L"Unit artwork"), art);
    appearance.addRow(L"", settingTick("View/VaryFacing", 1, pfe::tr(L"Vary rotation")));

    // Map: editing terrain and placing units, and the view's motion.
    kit::Form& map = page();
    map.addSection(pfe::tr(L"Terrain"));
    map.addRow(L"", editorTick("FitEdges", pfe::tr(L"Adjust surrounding terrain when editing")));
    map.addRow(L"", editorTick("FitPasted", pfe::tr(L"Adjust edges when pasting")));
    map.addRow(L"", editorTick("KeepStranded", pfe::tr(L"Keep units the terrain no longer supports")));
    // (was Select > Magic Wand Matches the Exact Tile: a setting is set once and left, so it is here only)
    if (kit::CheckBox* wand = commandTick("select.wandTile", 0, pfe::tr(L"Magic wand matches the exact tile, not only the terrain")))
        map.addRow(L"", *wand);
    map.addSection(pfe::tr(L"Unit placement"));
    map.addRow(L"", editorTick("AllowIllegal", pfe::tr(L"Allow placing units at illegal positions")));
    map.addRow(L"", editorTick("AllowStacked", pfe::tr(L"Allow units on top of each other")));
    map.addRow(L"", editorTick("MarkSpecial", pfe::tr(L"Mark special units")));
    // With it off the palette follows the chosen player and handing a unit to the other race converts it.
    map.addRow(L"", editorTick("ShowAllRaces", pfe::tr(L"Unit Toolbar: Show units from all races")));
    // A warning rather than a preference: five of these are slots the game has no unit for, and a map that places one
    // crashes it.
    map.addRow(L"", editorTick("OfferUnusedUnits", pfe::tr(L"Offer unused and special units (may crash the game)")));
    {
        kit::CheckBox* motion[] = {commandTick("view.smoothZoom", 1, pfe::tr(L"Smooth zoom")), commandTick("view.smoothPan", 1, pfe::tr(L"Smooth pan")),
                                   commandTick("view.middleScrolls", 0, pfe::tr(L"The middle button scrolls toward the pointer"))};
        bool any = false;
        for (kit::CheckBox* b : motion)
            if (b) {
                if (!any) map.addSection(pfe::tr(L"Map view")), any = true;
                map.addRow(L"", *b);
            }
    }

    // Sounds.
    kit::Form& sounds = page();
    sounds.addSection(pfe::tr(L"Volume"));
    kit::Slider volume(0, 100, std::clamp(app().number("Sound/Volume", 100), 0, 100), 5);
    volume.setTip(pfe::tr(L"The volume of every sound PUDForge plays"));
    volume.onChange = [](int v) { setSoundVolume(v); };
    sounds.addRow(pfe::tr(L"Volume"), volume);
    sounds.addSection(pfe::tr(L"Units"));
    // Off unless asked for: the clips are read out of the game's archives like every other byte of artwork.
    sounds.addRow(L"", settingTick("View/UnitSounds", 0, pfe::tr(L"Play unit sounds")));
    sounds.addNote(pfe::tr(L"A unit says its line when it is placed or selected, as in the game."));

    // Feedback: Immersive mode, hidden until the About window's logo unlocks it: shown, but disabled and "Locked".
    kit::Form& feedback = page();
    feedback.addSection(pfe::tr(L"Immersive mode"));
    kit::CheckBox& immersive = tick(pfe::tr(L"Immersive mode"), immersiveOn(), 0, [](bool v) {
        if (immersiveUnlocked()) setImmersiveOn(v);
    });
    immersive.setEnabled(immersiveUnlocked());
    feedback.addRow(immersiveUnlocked() ? L"" : pfe::tr(L"Locked"), immersive, immersiveUnlocked() ? kit::RowMark::Normal : kit::RowMark::Disabled);
    feedback.addNote(pfe::tr(L"Edits on the map give sounds, tile shards, dust and a shake."));

    // Artwork: offered only where it can do something; on most installs (War2Combat alone) a tick would change nothing.
    kit::Form& artwork = page();
    artwork.addSection(pfe::tr(L"Remastered artwork"));
    const bool hdAvailable = hdArtAvailable();
    kit::CheckBox& remastered = tick(pfe::tr(L"Draw the Remastered artwork"), hdArtWanted() && hdAvailable, 0, [hdAvailable](bool v) {
        if (hdAvailable && v != hdArtWanted()) setHdArt(v), refreshMain();
    });
    remastered.setEnabled(hdAvailable);
    artwork.addRow(L"", remastered, hdAvailable ? kit::RowMark::Normal : kit::RowMark::Disabled);
    // A size, not only a tick: the trade is sharpness against memory, and the person making it should see both.
    kit::Dropdown tileSize({{pfe::tr(L"64 px a tile: sharp to 200%")}, {pfe::tr(L"96 px a tile: sharp to 300%, twice the memory")}},
                           hdTilePx() == kHdTilePxLarge ? 1 : 0);
    tileSize.setChanged(tileSize.value() != 0);
    tileSize.setEnabled(hdAvailable);
    tileSize.onChange = [&](int v) {
        tileSize.setChanged(v != 0);
        setHdTilePx(v == 1 ? kHdTilePxLarge : kHdTilePx);
        refreshMain();
    };
    artwork.addRow(pfe::tr(L"Tile size"), tileSize, hdAvailable ? kit::RowMark::Normal : kit::RowMark::Disabled);
    if (!hdAvailable) artwork.addNote(pfe::tr(L"Needs Warcraft II Remastered, which is not installed on this computer."));
    else
        artwork.addNote(pfe::tr(L"The map shows it when zoomed in past 100%; the terrain palettes and the unit icons always. Each size is "
                        L"imported once and kept."));

    // Keyboard: the shortcuts have their own window.
    kit::Form& keyboard = page();
    keyboard.addSection(pfe::tr(L"Keyboard shortcuts"));
    keyboard.addNote(pfe::tr(L"Every menu command and tool can have its own keys. Search by name or key, record a new key, or reset one or all."));
    ButtonCell shortcuts(pfe::tr(L"Keyboard Shortcuts..."), kit::Tone::Normal, [] { app().later([] { app().run("tools.shortcuts"); }); });
    keyboard.addRow(L"", shortcuts);

    // Advanced: start again from nothing.
    kit::Form& advanced = page();
    advanced.addSection(pfe::tr(L"Reset"));
    advanced.addNote(pfe::tr(L"Forget every option, the window's layout, the recent maps and where Warcraft II is installed. Maps on disk are "
                     L"not touched."));
    kit::Dialog d;
    ButtonCell reset(pfe::tr(L"Reset Everything..."), kit::Tone::Danger, [&] {
        if (ask(pfe::tr(L"Reset PUDForge"),
                pfe::tr(L"Forget everything PUDForge has remembered?\n\n- Options and editing preferences\n- Window size, panels, tool bar and view "
                L"settings\n- The list of recent maps\n- Where Warcraft II is installed\n\nThe maps you have open are not touched, and no file "
                L"on disk is deleted."),
                {{pfe::tr(L"&Reset"), 1}, {pfe::tr(L"Cancel"), 0, true, true}}, MsgIcon::Warning) != 1)
            return;
        forgetEverything();
        message(pfe::tr(L"Reset PUDForge"),
                pfe::tr(L"PUDForge has forgotten its settings.\n\nThey go back to the defaults the next time it starts, and it will ask again where "
                L"Warcraft II is installed."));
        d.close(0);
    });
    advanced.addRow(L"", reset);
    advanced.addNote(pfe::tr(L"Settings file: ") + app().settings().file().wstring());

    pane.show(gTab);
    d.setContent(pane);
    d.setButtons({{pfe::tr(L"Close"), 0, true, true}});
    runDialog(d, L"Options", kit::px(700), kit::px(440));
}

void addOptionsCommands() {
    auto always = [] { return true; };
    defineCommand("tools.options", "&Options...", "Tools", {"Ctrl+,"}, [] { showOptionsAt(gTab); }, always);
    // One per tab, for Find Command and the snapshots (not in the menus: "Options" is no menu of the bar).
    for (int i = 0; i < kTabCount; ++i)
        defineCommand(std::string("tools.options.") + kTabs[i].id, narrow(std::wstring(L"Options: ") + kTabs[i].name), "Options", {},
                      [i] { showOptionsAt(i); }, always);
}
MoreCommands registerOptions(addOptionsCommands);

}  // namespace

// ------------------------------------------------------------------ the last session

bool sessionReopenOn() { return app().number("Start/ReopenMaps", 0) != 0; }
void setSessionReopenOn(bool on) { app().setNumber("Start/ReopenMaps", on ? 1 : 0); }

bool lastMapOn() { return app().number("Start/OpenLastMap", 0) != 0; }
void setLastMapOn(bool on) { app().setNumber("Start/OpenLastMap", on ? 1 : 0); }

void saveSession() {
    if (app().settingsOff) return;
    std::vector<std::string> paths;
    std::string active;
    for (size_t i = 0; i < app().docs.size(); ++i) {
        const auto& d = app().docs[i];
        if (d->path.empty()) continue;
        paths.push_back(d->path);
        if (int(i) == app().active) active = d->path;
    }
    app().settings().set("Start/LastMaps", paths);
    app().setText("Start/LastActive", active);
}

bool openLastMap() {
    if (!lastMapOn()) return false;
    const std::vector<std::string> recent = app().recent();
    std::error_code ec;
    return !recent.empty() && std::filesystem::exists(pathOf(recent.front()), ec) && app().openPath(recent.front());
}

bool reopenSession() {
    // Once after an update's restart (updates.cpp), else when the option is on.
    const bool once = app().number("Start/ReopenOnce", 0) != 0;
    if (once) app().setNumber("Start/ReopenOnce", 0);
    if (!once && !sessionReopenOn()) return false;
    const auto paths = app().settings().list("Start/LastMaps");
    if (!paths) return false;
    bool any = false;
    for (const std::string& p : *paths) {
        std::error_code ec;
        if (std::filesystem::exists(pathOf(p), ec)) any |= app().openPath(p);
    }
    // The tab that was in front is in front again.
    const std::string active = app().text("Start/LastActive");
    for (size_t i = 0; i < app().docs.size() && !active.empty(); ++i)
        if (app().docs[i]->path == active) app().activate(int(i));
    return any;
}

}  // namespace pfapp

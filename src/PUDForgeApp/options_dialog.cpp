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
#include "scroll_view.h"
#include "slider.h"
#include "sound.h"
#include "triggers_ui.h"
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

// StarDraft's tabs (views_options.inc kTabs), in its order, with the icons of its Settings window (sdl_dock.inc's
// symbols: gearshape, paintbrush, keyboard, map, puzzle piece, folder; a mod is a package, so a box).
struct TabSpec {
    const char* id;  // the command tools.options.<id> opens the window at this tab
    const wchar_t* name;
    UiIcon icon;
};
const TabSpec kTabs[] = {
    {"general", L"General", UiIcon::Settings}, {"appearance", L"Appearance", UiIcon::Brush}, {"keyboard", L"Keyboard shortcuts", UiIcon::Keyboard},
    {"map", L"Map", UiIcon::Map},              {"mods", L"Mods", UiIcon::Archive},           {"folders", L"Folders", UiIcon::Folder},
};
constexpr int kTabCount = int(std::size(kTabs));
// The tabs of earlier releases: their commands (a keymap may name one) open the tab that has their options now.
struct OldTab {
    const char* id;
    const wchar_t* name;
    int now;
};
const OldTab kOldTabs[] = {{"sounds", L"Sounds", 0}, {"feedback", L"Feedback", 1}, {"artwork", L"Artwork", 1}, {"advanced", L"Advanced", 0}};
int gTab = 0;  // the tab the window opens at: the one it was closed on

// The list of tabs at the left and the tab's page at its right; Ctrl+Tab moves between the tabs. Margins as
// StarDraft's (56f05d03): 16 px around the list, the divider 16 px from the list and from the page.
class OptionsPane : public draw::View {
public:
    kit::ListView list;
    std::vector<std::unique_ptr<kit::Form>> forms;
    std::vector<std::unique_ptr<kit::ScrollView>> pages;

    static int listW() { return kit::px(200); }
    static int margin() { return kit::px(16); }

    OptionsPane() {
        list.setCount(kTabCount);
        list.setRowHeight(32);
        list.label = [](int i) { return std::wstring(pfe::tr(kTabs[i].name)); };
        list.paintRow = [](draw::Canvas& c, int i, draw::Rect row, kit::RowState s) {
            const kit::Theme& th = kit::theme();
            const draw::Rect pill{row.left, row.top + kit::px(1), row.right, row.bottom - kit::px(1)};
            if (s.selected) {
                c.roundBox(pill, th.sel, draw::kNone, float(kit::px(kit::kRadius)));
                c.fill({pill.left, pill.top + kit::px(2), pill.left + kit::px(3), pill.bottom - kit::px(2)}, th.accent);  // (StarDraft's bar)
            } else if (s.hot)
                c.roundBox(pill, th.rowHot, draw::kNone, float(kit::px(kit::kRadius)));
            const draw::Color ink = s.selected ? th.accent : th.text;
            const int is = kit::px(16), x = row.left + kit::px(12), y = (row.top + row.bottom - is) / 2;
            c.icon({x, y, x + is, y + is}, int(kTabs[i].icon), s.selected ? th.accent : th.dim, is);
            c.text({x + is + kit::px(10), row.top, row.right - kit::px(4), row.bottom}, pfe::tr(kTabs[i].name), ink, draw::kMiddle | draw::kEllipsis);
            if (s.focused && kit::keyboardFocus()) kit::paintFocusRing(c, pill, kit::px(kit::kRadius));
        };
        list.onSelect = [this] {
            if (list.cursor() >= 0) show(list.cursor());
        };
        add(list, {});
    }
    kit::Form& addPage() {
        auto f = std::make_unique<kit::Form>();
        f->setLabelWidth(190);
        auto s = std::make_unique<kit::ScrollView>();
        s->setContent(f.get());
        add(*s, {});
        s->setVisible(false);
        kit::Form& ref = *f;
        forms.push_back(std::move(f));
        pages.push_back(std::move(s));
        return ref;
    }
    void show(int t) {
        gTab = std::clamp(t, 0, kTabCount - 1);
        for (int i = 0; i < int(pages.size()); ++i) pages[size_t(i)]->setVisible(i == gTab);
        list.selectOnly(gTab);
        invalidate();
    }
    void resized() override {
        const int m = margin(), lw = listW();
        list.setFrame({m, m, m + lw, height() - m});
        const int x = m + lw + m + 1 + m;
        for (auto& p : pages) p->setFrame({x, m, width(), height()});
    }
    void paint(draw::Canvas& c) override {
        const int x = margin() + listW() + margin();
        c.fill({x, margin(), x + 1, height() - margin()}, kit::theme().border);
    }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down || e.key != draw::Key::Tab || !(e.mods & draw::kCtrl) || (e.mods & draw::kAlt)) return false;
        show((gTab + ((e.mods & draw::kShift) ? kTabCount - 1 : 1)) % kTabCount);
        draw::keyFocusShown() = true;
        list.focus();
        return true;
    }
};

// A button in a form's row, as wide as its name (a form gives its fields the row's whole width), and optionally a
// second one beside it (StarDraft's Look for updates [Check now]).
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

// A check box with a button after it in one row.
class TickAndButton : public draw::View {
public:
    kit::CheckBox* box = nullptr;
    kit::Button button;
    TickAndButton(kit::CheckBox& b, std::wstring text, std::function<void()> click) : box(&b), button(std::move(text), kit::Tone::Normal, std::move(click)) {
        add(*box, {});
        add(button, {});
    }
    void paint(draw::Canvas& c) override {
        const int bw = button.preferredWidth(c), tw = std::min(width() - bw - kit::px(12), box->preferredWidth(c));
        if (box->frame().right != tw) {
            box->setFrame({0, 0, tw, height()});
            button.setFrame({tw + kit::px(12), 0, tw + kit::px(12) + bw, height()});
        }
    }
    void resized() override {
        box->setFrame({0, 0, width() / 2, height()});
        button.setFrame({width() / 2, 0, width() / 2 + kit::px(110), height()});
    }
};

// A choice of a few as joined buttons, the chosen one in the accent (StarDraft's Drag map | Pan map, Ask | Send).
class Segments : public draw::View {
public:
    std::function<void(int)> onPick;
    Segments(std::vector<std::wstring> names, std::vector<std::wstring> tips, int chosen) : buttons_(names.size()), chosen_(chosen) {
        for (size_t i = 0; i < buttons_.size(); ++i) {
            kit::Button& b = buttons_[i];
            b.setText(names[i]);
            if (i < tips.size()) b.setTip(tips[i]);
            b.setJoined(i > 0, i + 1 < buttons_.size());
            b.onClick = [this, i] {
                set(int(i));
                if (onPick) onPick(int(i));
            };
            add(b, {});
        }
        set(chosen);
    }
    void set(int i) {
        chosen_ = i;
        for (size_t k = 0; k < buttons_.size(); ++k) buttons_[k].setTone(int(k) == i ? kit::Tone::Primary : kit::Tone::Normal);
    }
    int chosen() const { return chosen_; }
    void paint(draw::Canvas& c) override {
        int w = 0;
        for (auto& b : buttons_) w = std::max(w, b.preferredWidth(c));
        w = std::min(w, width() / int(buttons_.size()));
        if (w != segW_) segW_ = w, place();
    }
    void resized() override { place(); }

private:
    void place() {
        const int w = segW_ > 0 ? segW_ : std::min(kit::px(100), width() / int(buttons_.size()));
        for (size_t i = 0; i < buttons_.size(); ++i) buttons_[i].setFrame({int(i) * w, 0, int(i + 1) * w, height()});
    }
    std::vector<kit::Button> buttons_;
    int chosen_ = 0, segW_ = 0;
};

// A folder or file shown as text, dim, with the middle left out when it does not fit.
class PathText : public draw::View {
public:
    std::wstring text;
    void paint(draw::Canvas& c) override {
        c.text({0, 0, width(), height()}, text.empty() ? pfe::tr(L"None") : text, kit::theme().dim, draw::kMiddle | draw::kPathEllipsis);
    }
    std::wstring tip(draw::Point) override { return text; }
    bool hoverTip() const override { return true; }
};

// A field no wider than StarDraft's value column (a dropdown across a 900 px window reads as a text field).
class Narrow : public draw::View {
public:
    explicit Narrow(draw::View& v, int w100 = 260) : v_(v), w_(w100) { add(v, {}); }
    void resized() override { v_.setFrame({0, 0, std::min(width(), kit::px(w_)), height()}); }

private:
    draw::View& v_;
    int w_;
};

// A note that belongs to a row: dim, in the value column (StarDraft's notes under a field).
class RowNote : public draw::View {
public:
    explicit RowNote(std::wstring t) : text(std::move(t)) {}
    std::wstring text;
    void paint(draw::Canvas& c) override { c.text({0, 0, width(), height()}, text, kit::theme().dim, draw::kMiddle | draw::kEllipsis); }
    std::wstring tip(draw::Point) override { return text; }
    bool hoverTip() const override { return true; }
};

// The volume: its percentage right-aligned just before a slider of a fixed width, as StarDraft's.
class VolumeCell : public draw::View {
public:
    kit::Slider slider;
    VolumeCell(int v) : slider(0, 100, v, 5) { add(slider, {}); }
    void paint(draw::Canvas& c) override {
        c.text({0, 0, kit::px(44), height()}, std::to_wstring(slider.value()) + L"%", kit::theme().text, draw::kMiddle | draw::kRight);
    }
    void resized() override { slider.setFrame({kit::px(52), 0, std::min(width(), kit::px(52 + 208)), height()}); }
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
    // A command's tick: the command does the change. Null when this build has no such command.
    auto commandTick = [&](const char* id, int fallback, const wchar_t* label) -> kit::CheckBox* {
        const pfe::Command* c = app().commands.find(id);
        if (!c) return nullptr;
        kit::CheckBox& b = tick(label, c->isChecked(), fallback, [id](bool) {
            app().run(id);
            refreshMain();
        });
        return &b;
    };
    kit::Dialog d;

    // ---- General: start, language and sound, mouse, updates and crash reports, reset.
    kit::Form& general = pane.addPage();
    general.addSection(pfe::tr(L"Start"));
    general.addRow(pfe::tr(L"Maps"), tick(pfe::tr(L"Open the last session's maps on start"), sessionReopenOn(), 0, [](bool v) { setSessionReopenOn(v); }));
    // (after the last session's maps when both are on and the session had none: SHL-125's order)
    general.addRow(L"", tick(pfe::tr(L"Open the last map on start"), lastMapOn(), 0, [](bool v) { setLastMapOn(v); }));
    general.addRow(pfe::tr(L"Unsaved maps"), settingTick("Save/Recovery", 1, pfe::tr(L"Keep a copy to restore after a crash")));
    // The system's program for maps (StarDraft's SHL-85, General > Maps).
    ButtonCell fileTypes(pfe::tr(L"Set as default app"), kit::Tone::Normal, [] { app().later([] { app().run("tools.fileTypes"); }); });
    fileTypes.button.setTip(pfe::tr(L"Make PUDForge the program that opens .pud maps"));
    fileTypes.button.setEnabled(app().canRun("tools.fileTypes"));
    general.addRow(pfe::tr(L"Map files"), fileTypes);

    // The language (SHL-87, SHL-104): Automatic and the languages that have a table; applied at the next start.
    general.addSection(pfe::tr(L"Language and sound"));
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
    language.setTip(pfe::tr(L"The language of the menus and windows, used after a restart"));
    language.onChange = [&](int v) {
        if (v < 0 || v >= int(langCodes.size())) return;
        language.setChanged(v != 0);
        setUiLanguageSetting(langCodes[size_t(v)]);
        if (ask(pfe::tr(L"Language"), pfe::tr(L"The new language shows after PUDForge starts again.\n\nThe maps you have open open again."),
                {{pfe::tr(L"&Restart now"), 1, true}, {pfe::tr(L"&Later"), 0, false, true}}, MsgIcon::Info) == 1)
            app().later([] {
                if (!restartProgram()) app().status(pfe::tr(L"Could not restart PUDForge. Start it again to use the new language."), 1);
            });
    };
    Narrow languageCell(language);
    general.addRow(pfe::tr(L"Language"), languageCell);
    VolumeCell volume(std::clamp(app().number("Sound/Volume", 100), 0, 100));
    volume.slider.setTip(pfe::tr(L"The volume of every sound PUDForge plays"));
    volume.slider.onChange = [&volume](int v) {
        setSoundVolume(v);
        volume.invalidate();
    };
    general.addRow(pfe::tr(L"Volume"), volume);
    // Off unless asked for: the clips are read out of the game's archives like every other byte of artwork.
    general.addRow(pfe::tr(L"Unit sounds"), settingTick("View/UnitSounds", 0, pfe::tr(L"Play a unit's line when it is placed or selected")));

    // The middle button: StarDraft's Middle button hold, Drag map | Pan map.
    std::unique_ptr<Segments> middle;
    if (const pfe::Command* mc = app().commands.find("view.middleScrolls")) {
        general.addSection(pfe::tr(L"Mouse"));
        middle = std::make_unique<Segments>(std::vector<std::wstring>{pfe::tr(L"Drag map"), pfe::tr(L"Pan map")},
                                            std::vector<std::wstring>{pfe::tr(L"The map follows the pointer, as a hand moves it (default)"),
                                                                      pfe::tr(L"The map scrolls toward the pointer while the button is held")},
                                            mc->isChecked() ? 1 : 0);
        middle->onPick = [](int i) {
            const pfe::Command* c = app().commands.find("view.middleScrolls");
            if (c && c->isChecked() != (i == 1)) app().run("view.middleScrolls");
        };
        general.addRow(pfe::tr(L"Middle button hold"), *middle);
    }

    general.addSection(pfe::tr(L"Updates and crash reports"));
    TickAndButton updates(tick(pfe::tr(L"Look for updates"), updateCheckOn(), 1, [](bool v) { setUpdateCheckOn(v); }), pfe::tr(L"Check now"),
                          [] { app().later([] { app().run("help.update"); }); });
    updates.box->setTip(pfe::tr(L"Look for a newer release on start, once a day"));
    updates.button.setTip(pfe::tr(L"Look for a newer release now"));
    general.addRow(L"", updates);
    // The track (StarDraft's Daily alpha builds): the note says what the choice means as it changes.
    auto trackNote = [](bool alphas) {
        return alphas ? pfe::tr(L"Alpha builds come every few hours, with the newest changes. They can have more errors.")
                      : pfe::tr(L"Only stable releases are offered.");
    };
    RowNote channel(trackNote(followAlphas()));
    kit::CheckBox& alphas = tick(pfe::tr(L"Alpha builds"), followAlphas(), isAlphaBuild() ? 1 : 0, [&channel, trackNote](bool v) {
        setFollowAlphas(v);
        channel.text = trackNote(v);
        channel.invalidate();
    });
    alphas.setTip(pfe::tr(L"Offer the alpha builds too, not only the stable releases"));
    general.addRow(L"", alphas);
    general.addRow(L"", channel);
    Segments crashes({pfe::tr(L"Ask"), pfe::tr(L"Send")},
                     {pfe::tr(L"Ask before a crash report is sent (default)"), pfe::tr(L"Send crash reports without asking")},
                     app().text("Crash/Send") == "always" ? 1 : 0);
    crashes.onPick = [](int i) { app().setText("Crash/Send", i == 1 ? "always" : ""); };
    general.addRow(pfe::tr(L"Crash reports"), crashes);

    general.addSection(pfe::tr(L"Reset"));
    ButtonCell reset(pfe::tr(L"Reset all settings\x2026"), kit::Tone::Danger, [&] {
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
    reset.button.setTip(pfe::tr(L"Forget every option, the window's layout, the recent maps and where Warcraft II is installed"));
    general.addRow(L"", reset);

    // ---- Appearance: theme, accent, units; the status bar; graphics.
    kit::Form& appearance = pane.addPage();
    appearance.addSection(pfe::tr(L"Appearance"));
    Segments theme({pfe::tr(L"Dark"), pfe::tr(L"Light"), pfe::tr(L"Automatic")},
                   {pfe::tr(L"Dark theme (default)"), pfe::tr(L"Light theme"), pfe::tr(L"As the system's light or dark setting, also when it changes")},
                   int(themeMode()));
    theme.onPick = [](int i) { setThemeMode(ThemeMode(i)); };
    // (the map, the minimap and the palettes are game pictures: they look the same in both themes)
    appearance.addRow(pfe::tr(L"Theme"), theme);
    AccentPicker accent;
    accent.onPick = [](int i) { i < 0 ? setAccentAutomatic(true) : setAccent(i); };
    appearance.addRow(pfe::tr(L"Accent color"), accent);
    kit::Dropdown art({{pfe::tr(L"Command icons")}, {pfe::tr(L"Unit sprites")}}, std::clamp(app().number("View/UnitArt", 0), 0, 1));
    art.setChanged(art.value() != 0);
    art.onChange = [&](int v) {
        art.setChanged(v != 0);
        app().setNumber("View/UnitArt", std::max(0, v));
        refreshMain();
    };
    Narrow artCell(art);
    appearance.addRow(pfe::tr(L"Unit artwork"), artCell);
    appearance.addRow(L"", settingTick("View/VaryFacing", 1, pfe::tr(L"Vary rotation")));
    // Hidden until the About window's logo unlocks it: shown, but disabled and "Locked".
    kit::CheckBox& immersive = tick(pfe::tr(L"Immersive mode"), immersiveOn(), 0, [](bool v) {
        if (immersiveUnlocked()) setImmersiveOn(v);
    });
    immersive.setEnabled(immersiveUnlocked());
    immersive.setTip(pfe::tr(L"Edits on the map give sounds, tile shards, dust and a shake"));
    appearance.addRow(immersiveUnlocked() ? pfe::tr(L"Fun") : pfe::tr(L"Locked"), immersive,
                      immersiveUnlocked() ? kit::RowMark::Normal : kit::RowMark::Disabled);

    appearance.addSection(pfe::tr(L"Status bar"));
    if (kit::CheckBox* hints = commandTick("view.keyHints", 1, pfe::tr(L"Show the tool's keys"))) appearance.addRow(pfe::tr(L"Keys"), *hints);
    appearance.addRow(pfe::tr(L"Diagnostics"), settingTick("View/Diagnostics", 0, pfe::tr(L"Show frames a second and memory")));

    // Graphics: the Remastered artwork, offered only where it can do something (War2Combat alone has none).
    appearance.addSection(pfe::tr(L"Graphics"));
    const bool hdAvailable = hdArtAvailable();
    kit::CheckBox& remastered = tick(pfe::tr(L"Draw the Remastered artwork"), hdArtWanted() && hdAvailable, 0, [hdAvailable](bool v) {
        if (hdAvailable && v != hdArtWanted()) setHdArt(v), refreshMain();
    });
    remastered.setEnabled(hdAvailable);
    appearance.addRow(pfe::tr(L"Artwork"), remastered, hdAvailable ? kit::RowMark::Normal : kit::RowMark::Disabled);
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
    tileSize.setTip(pfe::tr(L"Used on the map past 100% zoom, and always in the palettes and unit icons"));
    Narrow tileCell(tileSize, 320);
    appearance.addRow(pfe::tr(L"Tile size"), tileCell, hdAvailable ? kit::RowMark::Normal : kit::RowMark::Disabled);
    RowNote hdNote(pfe::tr(L"Needs Warcraft II Remastered, which is not installed on this computer."));
    if (!hdAvailable) appearance.addRow(L"", hdNote);

    // ---- Keyboard shortcuts: their own window.
    kit::Form& keyboard = pane.addPage();
    keyboard.addSection(pfe::tr(L"Keyboard shortcuts"));
    ButtonCell shortcuts(pfe::tr(L"Keyboard shortcuts\x2026"), kit::Tone::Normal, [] { app().later([] { app().run("tools.shortcuts"); }); });
    shortcuts.button.setTip(pfe::tr(L"Search by name or key, record a new key, or reset one or all"));
    keyboard.addRow(pfe::tr(L"Shortcuts"), shortcuts);
    RowNote keysNote(pfe::tr(L"Every menu command and tool can have its own keys."));
    keyboard.addRow(L"", keysNote);

    // ---- Map: the view's motion, editing terrain, placing units, saving.
    kit::Form& map = pane.addPage();
    {
        kit::CheckBox* motion[] = {commandTick("view.smoothZoom", 1, pfe::tr(L"Smooth zoom")), commandTick("view.smoothPan", 1, pfe::tr(L"Smooth pan"))};
        bool any = false;
        for (kit::CheckBox* b : motion)
            if (b) {
                if (!any) map.addSection(pfe::tr(L"Map view"));
                map.addRow(any ? L"" : pfe::tr(L"Motion"), *b), any = true;
            }
    }
    map.addSection(pfe::tr(L"Painting terrain"));
    map.addRow(pfe::tr(L"Edges"), editorTick("FitEdges", pfe::tr(L"Adjust surrounding terrain when editing")));
    map.addRow(L"", editorTick("FitPasted", pfe::tr(L"Adjust edges when pasting")));
    map.addRow(pfe::tr(L"Units"), editorTick("KeepStranded", pfe::tr(L"Keep units the terrain no longer supports")));
    // (was Select > Magic Wand Matches the Exact Tile: a setting is set once and left, so it is here only)
    if (kit::CheckBox* wand = commandTick("select.wandTile", 0, pfe::tr(L"Match the exact tile, not only the terrain"))) map.addRow(pfe::tr(L"Magic wand"), *wand);
    map.addSection(pfe::tr(L"Placing units"));
    map.addRow(pfe::tr(L"Positions"), editorTick("AllowIllegal", pfe::tr(L"Allow placing units at illegal positions")));
    map.addRow(L"", editorTick("AllowStacked", pfe::tr(L"Allow units on top of each other")));
    map.addRow(pfe::tr(L"Units panel"), editorTick("MarkSpecial", pfe::tr(L"Mark special units")));
    // With it off the palette follows the chosen player and handing a unit to the other race converts it.
    map.addRow(L"", editorTick("ShowAllRaces", pfe::tr(L"Show units from all races")));
    // A warning rather than a preference: five of these are slots the game has no unit for, and a map that places one
    // crashes it.
    map.addRow(L"", editorTick("OfferUnusedUnits", pfe::tr(L"Offer unused and special units (some crash the game)")));
    map.addSection(pfe::tr(L"Saving maps"));
    // (the save's question about missing start locations has "Do not ask again": this asks again)
    map.addRow(pfe::tr(L"Start locations"), tick(pfe::tr(L"Ask to place missing start locations before a save"), app().number("Save/AskStartLocations", 1) != 0, 1,
                                                 [](bool v) { app().setNumber("Save/AskStartLocations", v ? 1 : 0); }));
    // (the question when a standard map gets trigger data has "Do not ask again": this asks again)
    map.addRow(pfe::tr(L"Triggers"), tick(pfe::tr(L"Ask before a standard map becomes a W2R map"), app().number(kTriggerMapAsk, 1) != 0, 1,
                                          [](bool v) { app().setNumber(kTriggerMapAsk, v ? 1 : 0); }));

    // ---- Mods: PUDForge's own answer about changing a running game (docs/MOD_PROJECTS.md 3.10), and forgetting it.
    kit::Form& mods = pane.addPage();
    mods.addSection(pfe::tr(L"Campaign rules"));
    const std::string consent = app().text(pfe::mods::kConsentSetting);
    RowNote consentNote(consent == "allow"  ? pfe::tr(L"You allowed PUDForge to change the running game, and asked not to be asked again.")
                 : consent == "skip" ? pfe::tr(L"You skipped campaign rules, and asked not to be asked again.")
                                          : pfe::tr(L"PUDForge asks each time a mod would change the running game."));
    ButtonCell askAgain(pfe::tr(L"Ask again"), kit::Tone::Normal, [] {});
    askAgain.button.onClick = [&askAgain] {
        app().setText(pfe::mods::kConsentSetting, "");
        askAgain.button.setEnabled(false);
        app().status(pfe::tr(L"Forgot the answer about campaign rules"));
    };
    askAgain.button.setTip(pfe::tr(L"Forget the answer, so the next mod that changes campaign rules asks"));
    askAgain.button.setEnabled(!consent.empty());
    mods.addRow(pfe::tr(L"Running game"), consentNote);
    mods.addRow(L"", askAgain);

    // ---- Folders: where Warcraft II is, and where the settings are.
    kit::Form& folders = pane.addPage();
    folders.addSection(pfe::tr(L"Warcraft II"));
    PathText gameFolder;
    gameFolder.text = pathOf(app().data.folder()).make_preferred().wstring();
    folders.addRow(pfe::tr(L"In use"), gameFolder);
    ButtonCell gameBrowse(pfe::tr(L"Change\x2026"), kit::Tone::Normal, [] { app().later([] { app().run("tools.data"); }); });
    gameBrowse.button.setTip(commandTip("tools.data"));
    folders.addRow(L"", gameBrowse);
    folders.addSection(pfe::tr(L"Settings"));
    PathText settingsFile;
    settingsFile.text = app().settings().file().wstring();
    folders.addRow(pfe::tr(L"Settings file"), settingsFile);

    pane.show(gTab);
    d.setContent(pane);
    d.setButtons({{pfe::tr(L"Close"), 0, true, true}});
    runDialog(d, pfe::tr(L"Options"), kit::px(900), kit::px(600));
}

void addOptionsCommands() {
    auto always = [] { return true; };
    defineCommand("tools.options", "&Options…", "Tools", {"Ctrl+,"}, [] { showOptionsAt(gTab); }, always);
    // One per tab, for Find Command and the snapshots (not in the menus: "Options" is no menu of the bar).
    for (int i = 0; i < kTabCount; ++i)
        defineCommand(std::string("tools.options.") + kTabs[i].id, narrow(std::wstring(L"Options: ") + kTabs[i].name), "Options", {},
                      [i] { showOptionsAt(i); }, always);
    for (const OldTab& t : kOldTabs)
        defineCommand(std::string("tools.options.") + t.id, narrow(std::wstring(L"Options: ") + t.name), "Options", {},
                      [n = t.now] { showOptionsAt(n); }, always);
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

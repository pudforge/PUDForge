// Tools > Keyboard Shortcuts: every command with its keys, a filter, and a key recorder. The keymap is the one
// source of keys (menus, tool bar tips and the window's key handling all read it), so a change here is everywhere at
// once; the settings keep only the differences from the defaults, as Keys/<id>.

#include <algorithm>

#include "app.h"
#include "app_commands.h"
#include "button.h"
#include "dialog.h"
#include "dialogs.h"
#include "label.h"
#include "list_view.h"
#include "main_window.h"
#include "text.h"
#include "ui_text.h"
#include "text_field.h"
#include "theme.h"

namespace pfapp {

namespace kit = ui::kit;
using draw::Rect;

namespace {

std::wstring plainLabel(const pfe::Command& c) {
    std::wstring s = widen(c.label);
    s.erase(std::remove(s.begin(), s.end(), L'&'), s.end());
    if (s.size() > 3 && s.compare(s.size() - 3, 3, L"...") == 0) s.resize(s.size() - 3);
    return pfe::tr(s);  // (the label in the language in use: docs/REWRITE.md, "Strings")
}

std::wstring keysOf(const std::string& id) {
    std::wstring out;
    for (const pfe::KeySeq& k : app().keymap.keys(id)) {
        if (!out.empty()) out += L"  or  ";
        out += widen(pfe::keysText(k));
    }
    return out;
}

void saveKeys() {
    for (const std::string& name : app().settings().names("Keys/")) app().settings().remove(name);
    for (const auto& [id, keys] : app().keymap.overrides()) app().settings().set("Keys/" + id, keys);
    if (app().main) app().main->menusChanged();
}

// Takes the next key press as a shortcut. It has the focus while recording, so the window's own keys do not run.
class Recorder : public draw::View {
public:
    std::function<void(pfe::KeyChord)> got;
    std::function<void()> cancelled;
    bool focusable() const override { return true; }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down) return true;
        if (e.key == draw::Key::Escape && !e.mods) {
            if (cancelled) cancelled();
            return true;
        }
        if (auto c = chordOf(e))
            if (got) got(*c);
        return true;
    }
    bool text(const draw::TextEvent&) override { return true; }
    void focusChanged(bool on) override {
        if (!on && cancelled) cancelled();
    }
    void paint(draw::Canvas& c) override {
        const auto& t = kit::theme();
        c.fill({0, 0, width(), height()}, t.chip);
        c.frame({0, 0, width(), height()}, t.accentLine);
        c.text({0, 0, width(), height()}, L"Press the new key (Esc: cancel)", t.accentBright, draw::kCenter | draw::kMiddle);
    }
};

class ShortcutsView : public draw::View {
public:
    ShortcutsView() {
        filter_.setPlaceholder(pfe::tr(L"Filter by name or key"));
        filter_.onChange = [this] { rebuild(); };
        list_.setColumns({{pfe::tr(L"Command"), 0}, {pfe::tr(L"Menu"), 160}, {pfe::tr(L"Keys"), 200}});
        list_.cell = [this](int row, size_t col) -> std::wstring {
            const pfe::Command* c = app().commands.find(rows_[size_t(row)]);
            if (!c) return {};
            if (col == 0) return plainLabel(*c) + (app().keymap.changed(c->id) ? L"  •" : L"");
            if (col == 1) {
                std::wstring m = widen(c->menu);
                std::replace(m.begin(), m.end(), L'/', L'›');
                m.erase(std::remove(m.begin(), m.end(), L'&'), m.end());
                return m;
            }
            return keysOf(c->id);
        };
        list_.onSelect = [this] { update(); };
        list_.onActivate = [this](int) { record(); };
        add_.onClick = [this] { record(); };
        clear_.onClick = [this] {
            if (const std::string id = current(); !id.empty()) app().keymap.setKeys(id, {}), changed();
        };
        reset_.onClick = [this] {
            if (const std::string id = current(); !id.empty()) app().keymap.reset(id), changed();
        };
        resetAll_.onClick = [this] {
            if (confirm(pfe::tr(L"Keyboard Shortcuts"), pfe::tr(L"Give every command its own keys again?"), pfe::tr(L"Reset All"))) app().keymap.resetAll(), changed();
        };
        recorder_.got = [this](pfe::KeyChord k) { take(k); };
        recorder_.cancelled = [this] { stopRecording(); };
        add(filter_, {});
        add(list_, {});
        add(note_, {});
        add(add_, {});
        add(clear_, {});
        add(reset_, {});
        add(resetAll_, {});
        add(recorder_, {});
        recorder_.setVisible(false);
        rebuild();
    }

    void resized() override {
        const int p = kit::px(8), row = kit::px(30), w = width(), h = height();
        filter_.setFrame({0, 0, w, row});
        const int bottom = h - row;
        list_.setFrame({0, row + p, w, bottom - kit::px(28) - p});
        note_.setFrame({0, bottom - kit::px(26), w, bottom - p / 2});
        int x = 0;
        for (kit::Button* b : {&add_, &clear_, &reset_}) {
            const int bw = kit::px(b == &add_ ? 110 : 100);
            b->setFrame({x, bottom, x + bw, h});
            x += bw + p;
        }
        resetAll_.setFrame({w - kit::px(100), bottom, w, h});
        recorder_.setFrame({0, bottom, x - p, h});
    }

private:
    std::string current() const {
        const int i = list_.cursor();
        return i >= 0 && i < int(rows_.size()) && list_.isSelected(i) ? rows_[size_t(i)] : std::string();
    }

    void rebuild() {
        const std::string keep = current();
        std::wstring want = filter_.text();
        std::transform(want.begin(), want.end(), want.begin(), ::towlower);
        rows_.clear();
        for (const pfe::Command& c : app().commands.all()) {
            if (c.menu.empty() || !app().keymap.command(c.id)) continue;
            std::wstring hay = plainLabel(c) + L" " + keysOf(c.id) + L" " + widen(c.menu);
            std::transform(hay.begin(), hay.end(), hay.begin(), ::towlower);
            if (want.empty() || hay.find(want) != std::wstring::npos) rows_.push_back(c.id);
        }
        list_.setCount(int(rows_.size()));
        if (auto it = std::find(rows_.begin(), rows_.end(), keep); it != rows_.end()) list_.selectOnly(int(it - rows_.begin()));
        update();
    }

    void update() {
        const std::string id = current();
        add_.setEnabled(!id.empty());
        clear_.setEnabled(!id.empty() && !app().keymap.keys(id).empty());
        reset_.setEnabled(!id.empty() && app().keymap.changed(id));
        if (note_.text().empty() || !noteHolds_) note_.setText(id.empty() ? L"Choose a command, then Add Key and press the key." : L"");
        noteHolds_ = false;
    }

    void changed() {
        saveKeys();
        list_.invalidate();
        update();
    }

    void record() {
        if (current().empty()) return;
        recorder_.setVisible(true);
        for (kit::Button* b : {&add_, &clear_, &reset_}) b->setVisible(false);
        recorder_.focus();
    }

    void stopRecording() {
        if (!recorder_.visible()) return;
        recorder_.setVisible(false);
        for (kit::Button* b : {&add_, &clear_, &reset_}) b->setVisible(true);
        list_.focus();
    }

    void take(const pfe::KeyChord& k) {
        const std::string id = current();
        stopRecording();
        if (id.empty()) return;
        pfe::KeySeq seq{k, std::nullopt};
        const pfe::KeyCommand* kc = app().keymap.command(id);
        const auto clashes = app().keymap.clashes(seq, kc ? kc->scope : pfe::KeyScope::Everywhere, id);
        for (const auto& c : clashes)
            if (c.command.empty()) {
                note(widen(pfe::keysText(seq)) + pfe::tr(L" cannot change: ") + widen(c.fixed ? c.fixed->what : std::string()) + L".");
                return;
            }
        // A key another command had moves here: one key, one meaning. The note names what lost it.
        std::wstring lost;
        for (const auto& c : clashes) {
            std::vector<pfe::KeySeq> keys = app().keymap.keys(c.command);
            keys.erase(std::remove(keys.begin(), keys.end(), seq), keys.end());
            app().keymap.setKeys(c.command, keys);
            if (const pfe::Command* other = app().commands.find(c.command)) lost += (lost.empty() ? L"" : L", ") + plainLabel(*other);
        }
        std::vector<pfe::KeySeq> keys = app().keymap.keys(id);
        if (std::find(keys.begin(), keys.end(), seq) == keys.end()) keys.push_back(seq);
        app().keymap.setKeys(id, keys);
        changed();
        if (!lost.empty()) note(widen(pfe::keysText(seq)) + pfe::tr(L" was the key of ") + lost + pfe::tr(L"; it is not any more."));
    }

    void note(std::wstring t) {
        note_.setText(std::move(t));
        noteHolds_ = true;
    }

    kit::TextField filter_;
    kit::ListView list_;
    kit::Label note_{L"", kit::LabelTone::Dim};
    kit::Button add_{L"Add Key", kit::Tone::Normal, {}};
    kit::Button clear_{L"Remove Keys", kit::Tone::Normal, {}};
    kit::Button reset_{L"Default", kit::Tone::Normal, {}};
    kit::Button resetAll_{L"Reset All", kit::Tone::Quiet, {}};
    Recorder recorder_;
    std::vector<std::string> rows_;
    bool noteHolds_ = false;
};

void showShortcuts() {
    ShortcutsView v;
    kit::Dialog d;
    d.setContent(v);
    d.setResizable(true);
    d.setButtons({{pfe::tr(L"Close"), 0, true, true}});
    d.run(*app().main, L"Keyboard Shortcuts", {kit::px(720), kit::px(560)});
}

void addCommands() {
    defineCommand("tools.shortcuts", "&Keyboard Shortcuts...", "Tools", {}, [] { showShortcuts(); }, [] { return true; });
}

MoreCommands reg(addCommands);

}  // namespace

}  // namespace pfapp

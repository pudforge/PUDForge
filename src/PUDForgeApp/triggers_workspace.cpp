// The Triggers workspace (StarDraft's trigger editor, for the w2r SDK's docs/map-triggers.md): the triggers at the
// left, the selected one in the middle as sentences, the selected condition or action as rows at the right; and the
// locations, the variables and switches, and the settings in tabs of their own. Each change goes in the map at once, as
// an undo step of the map (typing in one field is one step), so there is no Apply here.

#include <algorithm>
#include <cwctype>

#include "button.h"
#include "canvas_imgui.h"
#include "check_box.h"
#include "dialogs.h"
#include "icon_button.h"
#include "label.h"
#include "list_view.h"
#include "main_window.h"
#include "map_view.h"
#include "menu.h"
#include "scroll_view.h"
#include "text.h"
#include "text_field.h"
#include "theme.h"
#include "tips.h"
#include "triggers_ui.h"
#include "ui_icons.h"
#include "ui_text.h"
#include "workspace_view.h"

namespace pfapp {
namespace kit = ui::kit;
namespace trig = pfe::triggers;
using draw::Rect;
using trig::Value;

std::wstring triggersTabName(int tab) {
    switch (tab) {
    case kTriggersTab: return pfe::tr(L"Triggers");
    case kLocationsTab: return pfe::tr(L"Locations");
    case kVariablesTab: return pfe::tr(L"Variables");
    default: return pfe::tr(L"Settings");
    }
}
int triggersTabIcon(int tab) {
    switch (tab) {
    case kTriggersTab: return int(UiIcon::Triggers);
    case kLocationsTab: return int(UiIcon::Locations);
    case kVariablesTab: return int(UiIcon::Data);
    default: return int(UiIcon::Settings);
    }
}

namespace {

constexpr int kListW = 270, kInspectorW = 350, kRowH = 30, kGap = 8, kStripH = 36;

std::wstring lower(std::wstring s) {
    for (wchar_t& c : s) c = wchar_t(std::towlower(wint_t(c)));
    return s;
}

// ------------------------------------------------------------------ the conditions or the actions of a trigger

struct BlockRow {
    std::vector<trig::Part> parts;
    std::wstring tip;   // what is wrong with it; empty: what it does
    int level = 0;      // 1 a warning, 2 an error
    std::wstring help;
};

// The blocks as sentences, their arguments in the accent color; each row as high as its sentence needs.
class BlockList : public draw::View {
public:
    std::function<void(int)> onSelect;
    std::function<void(draw::Point)> onContext;
    std::function<bool(const draw::KeyEvent&)> onKey;

    void setRows(std::vector<BlockRow> rows, std::wstring empty) {
        rows_ = std::move(rows), empty_ = std::move(empty);
        hot_ = -1;
        layout();
        invalidate();
    }
    void select(int i) {
        if (sel_ != i) sel_ = i, invalidate();
    }
    Rect rowRect(int i) const { return i >= 0 && i < int(places_.size()) ? Rect{0, places_[size_t(i)].top, width(), places_[size_t(i)].bottom} : Rect{}; }

    void resized() override { layout(); }
    void paint(draw::Canvas& c) override {
        const kit::Theme& t = kit::theme();
        c.roundBox({0, 0, width(), height()}, t.panel, t.border, float(kit::px(6)));
        if (rows_.empty()) c.text({kit::px(12), 0, width() - kit::px(12), height()}, empty_, t.dim, draw::kMiddle | draw::kEllipsis);
        for (size_t i = 0; i < places_.size(); ++i) {
            const Place& p = places_[i];
            const Rect r{1, p.top, width() - 1, p.bottom};
            if (int(i) == sel_) c.roundBox(r, t.sel, hasFocus() ? t.accentLine : draw::kNone, float(kit::px(5)));
            else if (int(i) == hot_) c.roundBox(r, t.rowHot, draw::kNone, float(kit::px(5)));
            if (i && int(i) != sel_ && int(i) != sel_ + 1) c.fill({kit::px(8), p.top, width() - kit::px(8), p.top + 1}, t.rowLine);
            for (const Word& w : p.words) c.text({w.x, w.y, w.x + w.w + kit::px(4), w.y + lineH_}, w.text, w.value ? t.accent : t.text, draw::kMiddle);
            if (const int level = rows_[i].level)
                c.icon({width() - kit::px(26), p.top, width() - kit::px(6), p.bottom}, int(level > 1 ? UiIcon::Error : UiIcon::Warning), level > 1 ? t.bad : t.warn,
                       kit::px(16));
        }
    }
    bool mouse(const draw::MouseEvent& e) override {
        const int at = rowAt(e.pt);
        switch (e.kind) {
        case draw::MouseKind::Move:
            if (at != hot_) hot_ = at, invalidate();
            return true;
        case draw::MouseKind::Leave:
            hot_ = -1, invalidate();
            return true;
        case draw::MouseKind::Down:
        case draw::MouseKind::DoubleClick:
            kit::keyboardFocus() = false;
            if (e.button > 1) return false;
            if (at >= 0 && onSelect) onSelect(at);
            return true;
        case draw::MouseKind::Up:
            if (e.button != 1) return false;
            if (onContext) onContext(e.pt);
            return true;
        default: return false;
        }
    }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down) return false;
        if (!e.mods && (e.key == draw::Key::Up || e.key == draw::Key::Down) && !rows_.empty()) {
            const int to = std::clamp(sel_ + (e.key == draw::Key::Up ? -1 : 1), 0, int(rows_.size()) - 1);
            if (to != sel_ && onSelect) onSelect(to);
            return true;
        }
        return onKey && onKey(e);
    }
    std::wstring tip(draw::Point p) override {
        const int i = rowAt(p);
        return i < 0 ? std::wstring() : rows_[size_t(i)].tip.empty() ? rows_[size_t(i)].help : rows_[size_t(i)].tip;
    }
    bool hoverTip() const override { return true; }
    bool sameItem(draw::Point a, draw::Point b) const override { return rowAt(a) == rowAt(b); }
    bool focusable() const override { return !rows_.empty(); }
    void focusChanged(bool) override { invalidate(); }

private:
    struct Word {
        int x = 0, y = 0, w = 0;
        std::wstring text;
        bool value = false;
    };
    struct Place {
        int top = 0, bottom = 0;
        std::vector<Word> words;
    };
    int rowAt(draw::Point p) const {
        for (size_t i = 0; i < places_.size(); ++i)
            if (p.y >= places_[i].top && p.y < places_[i].bottom) return int(i);
        return -1;
    }
    void layout() {
        if (placing_ || width() <= 0) return;
        placing_ = true;
        draw::Canvas& m = ui::kit_sdl::measuringCanvas();
        const int pad = kit::px(6), left = kit::px(12), right = width() - kit::px(30);
        lineH_ = kit::px(20);
        places_.clear();
        int y = 1;
        for (const BlockRow& row : rows_) {
            Place p;
            p.top = y;
            int x = left, line = y + pad;
            // Word by word, so that a long message breaks where the sentence round it does.
            for (const trig::Part& part : row.parts) {
                for (size_t i = 0; i < part.text.size();) {
                    size_t end = part.text.find(L' ', i);
                    end = end == std::wstring::npos ? part.text.size() : end + 1;
                    Word w{x, line, 0, part.text.substr(i, end - i), part.value};
                    w.w = m.measure(w.text);
                    if (x > left && x + w.w > right) w.x = left, w.y = line += lineH_;
                    x = w.x + w.w;
                    if (!p.words.empty() && p.words.back().y == w.y && p.words.back().value == w.value) {
                        p.words.back().text += w.text, p.words.back().w = x - p.words.back().x;
                    } else {
                        p.words.push_back(std::move(w));
                    }
                    i = end;
                }
            }
            p.bottom = y = line + lineH_ + pad;
            places_.push_back(std::move(p));
        }
        const int h = rows_.empty() ? kit::px(34) : y + 1;
        if (height() != h) setSize(width(), h);
        placing_ = false;
    }

    std::vector<BlockRow> rows_;
    std::vector<Place> places_;
    std::wstring empty_;
    int sel_ = -1, hot_ = -1, lineH_ = 20;
    bool placing_ = false;
};

// A row of the Variables tab: which list it is in, and its place there.
struct Named {
    trig::NameKind kind = trig::NameKind::Variable;
    int index = 0;
};

class TriggersPane : public TriggersView {
public:
    explicit TriggersPane(Document& d) : doc_(d) {
        // --- the triggers
        search_.setPlaceholder(pfe::tr(L"Search triggers"));
        search_.setTip(pfe::tr(L"Show only the triggers with this text in their name, comment or blocks"));
        search_.onChange = [this] { rebuildList(); };
        add(search_, {});
        list_.setRowHeight(46);
        list_.onMove = [this](int by) { moveTrigger(by); };
        list_.label = [this](int i) { return triggerTitle(visible_[size_t(i)]); };
        list_.paintRow = [this](draw::Canvas& c, int i, Rect r, kit::RowState s) { paintTrigger(c, visible_[size_t(i)], r, s); };
        list_.onSelect = [this] {
            const int i = list_.cursor();
            if (i >= 0 && i < int(visible_.size())) selectTrigger(visible_[size_t(i)]);
        };
        list_.onContext = [this](int, draw::Point at) { contextMenu(list_, at, triggerMenu(), pfe::tr(L"the trigger list")); };
        add(list_, {});
        const auto button = [this](kit::IconButton& b, UiIcon icon, const wchar_t* tip, std::function<void()> run) {
            b.setGlyph(kit::IconGlyph::ofIcon(int(icon)));
            b.setStyle(kit::IconStyle::Boxed);
            b.setTip(pfe::tr(tip));
            b.onClick = [run = std::move(run)] { app().later(run); };
            add(b, {});
        };
        button(add_, UiIcon::Add, L"Add a trigger", [this] { addTrigger(); });
        button(copy_, UiIcon::Duplicate, L"Duplicate the trigger", [this] { duplicateTrigger(); });
        button(remove_, UiIcon::Delete, L"Delete the trigger", [this] { deleteTrigger(); });
        button(up_, UiIcon::MoveUp, L"Move the trigger up", [this] { moveTrigger(-1); });
        button(down_, UiIcon::MoveDown, L"Move the trigger down", [this] { moveTrigger(1); });

        add(middle_, {});
        middle_.setContent(&page_);
        page_.add(head_, {});
        page_.add(ownersTitle_, {});
        for (int i = 0; i < 9; ++i) {
            owners_[i].setLabel(trig::playerText(ownerId(i)));
            owners_[i].setPlainLabel(true);
            owners_[i].setTip(i ? pfe::tr(L"Run the trigger for this player") : pfe::tr(L"Run the trigger for each player in the game"));
            owners_[i].onChange = [this, i](bool on) { setOwner(i, on); };
            page_.add(owners_[i], {});
        }
        for (int a = 0; a < 2; ++a) {
            page_.add(blockTitle_[a], {});
            addBlock_[a].setText(a ? pfe::tr(L"Add action\x2026") : pfe::tr(L"Add condition\x2026"));
            addBlock_[a].onClick = [this, a] { blockMenu(a == 1); };
            page_.add(addBlock_[a], {});
            blocks_[a].onSelect = [this, a](int i) { selectBlock(a == 1, i); };
            blocks_[a].onContext = [this, a](draw::Point at) { contextMenu(blocks_[a], at, editMenu(a == 1), a ? pfe::tr(L"an action") : pfe::tr(L"a condition")); };
            blocks_[a].onKey = [this, a](const draw::KeyEvent& e) { return blockKey(a == 1, e); };
            page_.add(blocks_[a], {});
        }
        for (kit::Label* l : {&ownersTitle_, &blockTitle_[0], &blockTitle_[1]}) l->setFont(draw::FontDesc{draw::Face::Ui, kit::px(15), true});
        ownersTitle_.setText(pfe::tr(L"Runs for"));
        page_.onResized = [this] { placePage(); };
        add(side_, {});
        side_.setContent(&inspector_);

        // --- the locations, the variables (one list and one form serve both tabs)
        names_.label = [this](int i) { return namedLabel(i); };
        names_.setRowHeight(46);
        names_.paintRow = [this](draw::Canvas& c, int i, Rect r, kit::RowState s) { paintNamed(c, i, r, s); };
        names_.onSelect = [this] {
            chosen_[tab_ == kVariablesTab] = names_.cursor();
            rebuildNamedForm();
        };
        names_.onActivate = [this](int) { showOnMap(); };
        add(names_, {});
        button(addName_, UiIcon::Add, L"Add one", [this] { addNamed(); });
        button(removeName_, UiIcon::Delete, L"Delete it", [this] { deleteNamed(); });
        add(namedSide_, {});
        namedSide_.setContent(&namedForm_);

        // --- the settings, or what is wrong with a section that cannot be read
        add(settingsSide_, {});
        settingsSide_.setContent(&settings_);

        add(strip_, {});
        showIssue_.setText(pfe::tr(L"Show"));
        showIssue_.setTip(pfe::tr(L"Show where the problem is, then the next one"));
        showIssue_.onClick = [this] { app().later([this] { nextIssue(); }); };
        add(showIssue_, {});
        load();
    }
    ~TriggersPane() override {
        // (the contents are members that go before the views that hold them)
        for (kit::ScrollView* v : {&middle_, &side_, &namedSide_, &settingsSide_}) v->setContent(nullptr);
    }

    void setTab(int tab) override {
        if (tab == tab_) return;
        tab_ = tab;
        rebuildTab();
    }
    void sync() override {
        if (doc_.ed->revision() != seen_) load();
    }
    void focusList() override {
        if (tab_ == kTriggersTab && !unreadable()) list_.focus();
        else if (tab_ != kTriggerSettingsTab && !unreadable()) names_.focus();
    }
    void showAt(const std::string& pointer) override {
        const trig::Place p = trig::placeOf(pointer);
        if (p.trigger >= 0) {
            if (tab_ != kTriggersTab) showTriggers(kTriggersTab);
            if (p.trigger >= int(td_.triggers.size())) return;
            search_.setText({});
            sel_ = p.trigger, action_ = p.action, block_ = p.index;
            rebuildList();
            rebuildTrigger();
            if (block_ >= 0) revealBlock();
            return;
        }
        const auto indexIn = [&](const char* list) {
            const std::string head = std::string("/") + list + "/";
            return pointer.compare(0, head.size(), head) == 0 ? std::atoi(pointer.c_str() + head.size()) : -1;
        };
        if (const int i = indexIn("locations"); i >= 0) return showNamed(kLocationsTab, i);
        const int vars = int(td_.vars.size()), units = int(td_.unitVars.size());
        if (const int i = indexIn("vars"); i >= 0) return showNamed(kVariablesTab, i);
        if (const int i = indexIn("unitVars"); i >= 0) return showNamed(kVariablesTab, vars + i);
        if (const int i = indexIn("switches"); i >= 0) return showNamed(kVariablesTab, vars + units + i);
        if (tab_ != kTriggerSettingsTab) showTriggers(kTriggerSettingsTab);
    }
    void showLocation(int id) override {
        sync();
        for (size_t i = 0; i < td_.locations.size(); ++i)
            if (td_.locations[i].id == id) showNamed(kLocationsTab, int(i));
    }

    void resized() override { place(); }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down) return false;
        // What a control here has no use for stops here: these keys are the map's selection's, which does not show.
        const bool mapKey = (!e.mods && e.key == draw::Key::Delete) ||
                            (e.mods == draw::kCtrl && (e.key == draw::Key('C') || e.key == draw::Key('X') || e.key == draw::Key('V')));
        if (unreadable()) return mapKey;
        if (tab_ == kTriggersTab && list_.hasFocus()) {
            if (e.key == draw::Key::Delete && !e.mods) return deleteTrigger(), true;
        }
        if (names_.hasFocus() && e.key == draw::Key::Delete && !e.mods) return deleteNamed(), true;
        return mapKey;
    }

private:
    // Alt+Up and Alt+Down move the trigger; the list would move its cursor.
    struct TriggerList : kit::ListView {
        std::function<void(int)> onMove;
        bool key(const draw::KeyEvent& e) override {
            if (e.down && e.mods == draw::kAlt && (e.key == draw::Key::Up || e.key == draw::Key::Down)) return onMove(e.key == draw::Key::Up ? -1 : 1), true;
            return kit::ListView::key(e);
        }
    };
    // The middle's content, which places its own children.
    struct PageView : draw::View {
        std::function<void()> onResized;
        void resized() override {
            if (onResized) onResized();
        }
    };

    static const char* ownerId(int i) {
        static const char* const ids[9] = {"All", "P1", "P2", "P3", "P4", "P5", "P6", "P7", "P8"};
        return ids[i];
    }
    bool unreadable() const { return !trouble_.empty(); }
    trig::Trigger* trigger() { return sel_ >= 0 && sel_ < int(td_.triggers.size()) ? &td_.triggers[size_t(sel_)] : nullptr; }
    std::vector<Value>& listOf(trig::Trigger& t, bool action) { return action ? t.actions : t.conditions; }
    Value* block() {
        trig::Trigger* t = trigger();
        if (!t || block_ < 0) return nullptr;
        auto& l = listOf(*t, action_);
        return block_ < int(l.size()) ? &l[size_t(block_)] : nullptr;
    }

    // ---------------------------------------------------------------- the map and the document

    void load() {
        seen_ = doc_.ed->revision();
        typing_.clear();
        trouble_.clear();
        td_ = {};
        const int state = pf_map_triggers_state(doc_.map);
        if (state == PF_TRIGGERS_NEWER) {
            trouble_ = pfe::tr(L"A newer version of the trigger format made these triggers. PUDForge keeps them in the map as they are and cannot show them.");
        } else if (state == PF_TRIGGERS_BAD_SECTION) {
            trouble_ = pfe::tr(L"The map's trigger data is damaged, and the game does not open such a map.");
        } else if (state == PF_TRIGGERS_OK) {
            size_t n = 0;
            uint8_t* p = pf_map_triggers(doc_.map, &n);
            trig::Problem why;
            if (!trig::read(std::string_view(reinterpret_cast<const char*>(p), n), td_, why))
                trouble_ = format(pfe::tr(L"The map's triggers cannot be read.\n\n%ls\n%ls (%ls)"), widen(why.at).c_str(), why.text.c_str(),
                                  widen(trig::codeName(why.code)).c_str());
            pf_buffer_free(p);
        }
        if (td_.triggers.empty()) sel_ = -1, block_ = -1;
        else sel_ = std::clamp(sel_, 0, int(td_.triggers.size()) - 1);
        if (!block()) block_ = -1;
        findIssues();
        rebuildTab();
    }

    // The document as it is now goes in the map. `field`: the field typed in; the next change of it is the same step.
    void commit(const char* step, const std::string& field = {}) {
        const bool same = !field.empty() && field == typing_ && seen_ == doc_.ed->revision() && doc_.ed->Dirty();
        storeTriggers(doc_, td_, step, same);
        seen_ = doc_.ed->revision();
        typing_ = field;
        findIssues();
        list_.invalidate();
        names_.invalidate();
    }

    struct Issue {
        std::string at;
        std::wstring text;
        bool error = false;
    };
    void findIssues() {
        issues_.clear();
        issue_ = 0;
        if (!unreadable() && !td_.empty()) {
            if (td_.triggers.empty()) issues_.push_back({"/triggers", pfe::tr(L"The map has no triggers, so the rest of this workspace is not saved. Add a trigger to keep it."), false});
            else if (const auto p = trig::check(td_, pf_map_unit_count(doc_.map))) issues_.push_back({p->at, p->text, true});
            for (const trig::Warning& w : trig::warnings(td_, pf_map_width(doc_.map), pf_map_height(doc_.map))) issues_.push_back({w.at, w.text, false});
        }
        showStrip();
    }
    void showStrip() {
        const bool any = !issues_.empty();
        const bool had = strip_.visible();
        strip_.setVisible(!unreadable() && !td_.empty());
        if (strip_.visible() != had) place();  // (the lists give it room)
        showIssue_.setVisible(any && strip_.visible());
        if (!any) {
            strip_.setText(pfe::tr(L"No problems found"));
            strip_.setTone(kit::LabelTone::Dim);
            strip_.setIcon(int(UiIcon::Info));
            return;
        }
        const Issue& i = issues_[size_t(issue_)];
        std::wstring where;
        if (const trig::Place p = trig::placeOf(i.at); p.trigger >= 0)
            where = p.index < 0 ? format(pfe::tr(L"Trigger %d: "), p.trigger + 1)
                                : format(p.action ? pfe::tr(L"Trigger %d, action %d: ") : pfe::tr(L"Trigger %d, condition %d: "), p.trigger + 1, p.index + 1);
        strip_.setText(where + i.text + (issues_.size() > 1 ? format(pfe::tr(L" (%d of %d)"), issue_ + 1, int(issues_.size())) : std::wstring()));
        strip_.setTone(i.error ? kit::LabelTone::Bad : kit::LabelTone::Warn);
        strip_.setIcon(int(i.error ? UiIcon::Error : UiIcon::Warning));
    }
    void nextIssue() {
        if (issues_.empty()) return;
        if (shownIssue_ == issues_[size_t(issue_)].at) issue_ = (issue_ + 1) % int(issues_.size());
        shownIssue_ = issues_[size_t(issue_)].at;
        showStrip();
        if (shownIssue_ == "/triggers") showTriggers(kTriggersTab);
        else showAt(std::string(shownIssue_));
    }
    // 2: an error there, 1: a warning, 0: nothing. `text` gets what.
    int levelAt(int trigger, const trig::Place* place, std::wstring* text = nullptr) const {
        int level = 0;
        for (const Issue& i : issues_) {
            const trig::Place p = trig::placeOf(i.at);
            if (p.trigger != trigger || trigger < 0 || (place && !(p == *place))) continue;
            if (text && level < (i.error ? 2 : 1)) *text = i.text;
            level = std::max(level, i.error ? 2 : 1);
        }
        return level;
    }

    // ---------------------------------------------------------------- what shows

    void rebuildTab() {
        const bool bad = unreadable(), triggers = !bad && tab_ == kTriggersTab, named = !bad && (tab_ == kLocationsTab || tab_ == kVariablesTab);
        for (draw::View* v : std::initializer_list<draw::View*>{&search_, &list_, &add_, &copy_, &remove_, &up_, &down_, &middle_, &side_}) v->setVisible(triggers);
        for (draw::View* v : std::initializer_list<draw::View*>{&names_, &addName_, &removeName_, &namedSide_}) v->setVisible(named);
        settingsSide_.setVisible(bad || tab_ == kTriggerSettingsTab);
        showStrip();
        place();
        if (bad) rebuildTrouble();
        else if (triggers) rebuildList(), rebuildTrigger();
        else if (named) rebuildNamed();
        else rebuildSettings();
        invalidate();
    }

    void place() {
        const int W = width(), gap = kit::px(kGap), rowH = kit::px(kRowH), listW = std::min(kit::px(kListW), W / 3), strip = kit::px(kStripH);
        const bool stripOn = strip_.visible();
        const int H = height() - (stripOn ? strip : 0);
        const int showW = kit::px(80);
        strip_.setFrame({0, H + gap / 2, W - showW - gap, height()});
        showIssue_.setFrame({W - showW, H + gap / 2, W, height() - gap / 4});
        settingsSide_.setFrame({0, 0, std::min(W, kit::px(620)), std::max(1, H)});
        // The triggers: the search, the list, its buttons; the trigger; the block.
        search_.setFrame({0, 0, listW, rowH});
        const int bottom = H - rowH;
        list_.setFrame({0, rowH + gap, listW, std::max(rowH + gap + 1, bottom - gap)});
        int x = 0;
        for (kit::IconButton* b : {&add_, &copy_, &remove_, &up_, &down_}) b->setFrame({x, bottom, x + rowH, H}), x += rowH + gap / 2;
        const int sideW = std::min(kit::px(kInspectorW), W / 3);
        middle_.setFrame({listW + 2 * gap, 0, std::max(listW + 2 * gap + 1, W - sideW - 2 * gap), std::max(1, H)});
        side_.setFrame({W - sideW, 0, W, std::max(1, H)});
        // The names.
        names_.setFrame({0, 0, listW, std::max(1, bottom - gap)});
        addName_.setFrame({0, bottom, rowH, H});
        removeName_.setFrame({rowH + gap / 2, bottom, 2 * rowH + gap / 2, H});
        namedSide_.setFrame({listW + 2 * gap, 0, std::min(W, listW + 2 * gap + kit::px(560)), std::max(1, H)});
    }

    void placePage() {
        if (placing_ || page_.width() <= 0) return;
        placing_ = true;
        draw::Canvas& m = ui::kit_sdl::measuringCanvas();
        const int W = page_.width() - kit::px(10), gap = kit::px(kGap), rowH = kit::px(kRowH);
        head_.setFrame({0, 0, W, head_.height()});
        int y = head_.height() + gap;
        if (trigger()) {
            ownersTitle_.setFrame({0, y, W, y + rowH});
            y += rowH;
            int x = 0;
            for (kit::CheckBox& b : owners_) {
                const int w = b.preferredWidth(m) + kit::px(14);
                if (x && x + w > W) x = 0, y += rowH;
                b.setFrame({x, y, x + w, y + rowH});
                x += w;
            }
            y += rowH + gap;
            for (int a = 0; a < 2; ++a) {
                const int bw = addBlock_[a].preferredWidth(m);
                blockTitle_[a].setFrame({0, y, W - bw - gap, y + rowH});
                addBlock_[a].setFrame({W - bw, y, W, y + rowH});
                y += rowH + gap;
                blocks_[a].setFrame({0, y, W, y + blocks_[a].height()});
                y += blocks_[a].height() + 2 * gap;
            }
        }
        if (page_.height() != y) page_.setSize(page_.width(), y);
        placing_ = false;
    }

    void rebuildTrouble() {
        std::vector<FormRow> rows{noteRow(trouble_, true)};
        rows.push_back(buttonRow({{pfe::tr(L"Remove the triggers\x2026"), [this] {
                                      if (!confirm(pfe::tr(L"Remove the triggers"), pfe::tr(L"Remove the map's trigger data? Edit > Undo puts it back."), pfe::tr(L"Remove"))) return;
                                      doc_.ed->Checkpoint("Remove triggers");
                                      pf_map_set_triggers(doc_.map, nullptr, 0);
                                      doc_.ed->MarkMapChanged();
                                      app().mapEdited();
                                      load();
                                      app().status(pfe::tr(L"Removed the map's triggers"));
                                  }}}));
        settings_.setRows(std::move(rows));
    }

    // ---------------------------------------------------------------- the list of triggers

    std::wstring triggerTitle(int i) const {
        const trig::Trigger& t = td_.triggers[size_t(i)];
        if (!t.name.empty()) return widen(t.name);
        // A trigger with no name is known by what it does: its first action that does something.
        for (const Value& a : t.actions) {
            const std::string& type = a.get("type")->text;
            if (type != "act.preserve" && type != "act.comment") return trig::sentenceText(td_, a);
        }
        return pfe::tr(L"Trigger without a name");
    }
    static std::wstring ownersText(const trig::Trigger& t) {
        std::wstring out;
        for (const std::string& p : t.players) out += (out.empty() ? L"" : L", ") + trig::playerText(p);
        return out.empty() ? std::wstring(pfe::tr(L"No player")) : out;
    }
    void rebuildList() {
        const std::wstring want = lower(search_.text());
        visible_.clear();
        for (size_t i = 0; i < td_.triggers.size(); ++i) {
            const trig::Trigger& t = td_.triggers[i];
            bool hit = want.empty() || lower(widen(t.name + "\n" + t.comment) + L"\n" + ownersText(t)).find(want) != std::wstring::npos;
            for (const std::vector<Value>* l : {&t.conditions, &t.actions})
                for (size_t k = 0; k < l->size() && !hit; ++k) hit = lower(trig::sentenceText(td_, (*l)[k])).find(want) != std::wstring::npos;
            if (hit) visible_.push_back(int(i));
        }
        list_.setEmptyHint(pfe::tr(L"None"));
        list_.setCount(int(visible_.size()));
        const auto at = std::find(visible_.begin(), visible_.end(), sel_);
        if (at == visible_.end()) {
            list_.clearSelection();
        } else {
            list_.selectOnly(int(at - visible_.begin()));
            list_.ensureVisible(int(at - visible_.begin()));
        }
        for (kit::IconButton* b : {&copy_, &remove_}) b->setEnabled(trigger() != nullptr);
        up_.setEnabled(sel_ > 0), down_.setEnabled(sel_ >= 0 && sel_ + 1 < int(td_.triggers.size()));
        list_.invalidate();
    }
    static void rowBack(draw::Canvas& c, const Rect& r, const kit::RowState& s) {
        const kit::Theme& t = kit::theme();
        if (s.selected) c.roundBox({r.left + 2, r.top + 1, r.right - 2, r.bottom - 1}, t.sel, s.focused ? t.accentLine : t.sel, float(kit::px(6)));
        else if (s.hot) c.roundBox({r.left + 2, r.top + 1, r.right - 2, r.bottom - 1}, t.rowHot, t.rowHot, float(kit::px(6)));
    }
    static void twoLines(draw::Canvas& c, const Rect& r, const std::wstring& name, const std::wstring& under, int right) {
        const kit::Theme& t = kit::theme();
        const int mid = r.top + r.height() / 2, left = r.left + kit::px(10);
        c.text({left, r.top + kit::px(4), right, mid + kit::px(2)}, name, t.text, draw::kMiddle | draw::kEllipsis);
        c.text({left, mid, right, r.bottom - kit::px(4)}, under, t.dim, draw::kMiddle | draw::kEllipsis);
    }
    void paintTrigger(draw::Canvas& c, int i, Rect r, kit::RowState s) const {
        const kit::Theme& t = kit::theme();
        rowBack(c, r, s);
        int right = r.right - kit::px(8);
        if (const int level = levelAt(i, nullptr)) {
            right -= kit::px(20);
            c.icon({right, r.top, right + kit::px(20), r.bottom}, int(level > 1 ? UiIcon::Error : UiIcon::Warning), level > 1 ? t.bad : t.warn, kit::px(16));
        }
        twoLines(c, r, std::to_wstring(i + 1) + L". " + triggerTitle(i), ownersText(td_.triggers[size_t(i)]), right);
    }

    void selectTrigger(int i) {
        if (i == sel_) return;
        sel_ = i, block_ = -1;
        typing_.clear();
        rebuildTrigger();
        up_.setEnabled(sel_ > 0), down_.setEnabled(sel_ + 1 < int(td_.triggers.size()));
    }
    void listChanged(const char* step) {
        commit(step);
        rebuildList();
        rebuildTrigger();
    }
    void addTrigger() {
        if (int(td_.triggers.size()) >= trig::kMaxTriggers) return app().status(pfe::tr(L"Could not add a trigger because the map has 2,048"), 1);
        trig::Trigger t;
        t.players = {"All"};
        search_.setText({});
        sel_ = trigger() ? sel_ + 1 : int(td_.triggers.size());
        td_.triggers.insert(td_.triggers.begin() + sel_, std::move(t));
        td_.triggers[size_t(sel_)].conditions.push_back(trig::makeBlock(td_, "cond.always"));
        action_ = false, block_ = 0;
        listChanged("Add trigger");
        app().status(pfe::tr(L"Added a trigger"));
    }
    void duplicateTrigger() {
        if (!trigger()) return;
        if (int(td_.triggers.size()) >= trig::kMaxTriggers) return app().status(pfe::tr(L"Could not add a trigger because the map has 2,048"), 1);
        const trig::Trigger copy = *trigger();
        td_.triggers.insert(td_.triggers.begin() + ++sel_, copy);
        listChanged("Duplicate trigger");
        app().status(pfe::tr(L"Duplicated the trigger"));
    }
    void deleteTrigger() {
        if (!trigger()) return;
        td_.triggers.erase(td_.triggers.begin() + sel_);
        sel_ = std::min(sel_, int(td_.triggers.size()) - 1), block_ = -1;
        listChanged("Delete trigger");
        app().status(pfe::tr(L"Deleted the trigger"));
    }
    void moveTrigger(int by) {
        const int to = sel_ + by;
        if (!trigger() || to < 0 || to >= int(td_.triggers.size())) return;
        std::swap(td_.triggers[size_t(sel_)], td_.triggers[size_t(to)]);
        sel_ = to;
        listChanged("Move trigger");
    }
    kit::MenuItem menuItem(const wchar_t* label, UiIcon icon, const wchar_t* keys, bool enabled, std::function<void()> run) {
        kit::MenuItem m;
        m.label = pfe::tr(label), m.icon = int(icon), m.shortcut = keys, m.enabled = enabled, m.run = std::move(run);
        return m;
    }
    std::vector<kit::MenuItem> triggerMenu() {
        const bool on = trigger() != nullptr;
        return {menuItem(L"Add trigger", UiIcon::Add, L"", true, [this] { addTrigger(); }),
                menuItem(L"Duplicate", UiIcon::Duplicate, L"", on, [this] { duplicateTrigger(); }),
                menuItem(L"Move up", UiIcon::MoveUp, L"Alt+Up", on && sel_ > 0, [this] { moveTrigger(-1); }),
                menuItem(L"Move down", UiIcon::MoveDown, L"Alt+Down", on && sel_ + 1 < int(td_.triggers.size()), [this] { moveTrigger(1); }),
                menuItem(L"Delete", UiIcon::Delete, L"Delete", on, [this] { deleteTrigger(); })};
    }

    // ---------------------------------------------------------------- the trigger

    void rebuildTrigger() {
        const trig::Trigger* t = trigger();
        for (draw::View* v : std::initializer_list<draw::View*>{&ownersTitle_, &blockTitle_[0], &blockTitle_[1], &addBlock_[0], &addBlock_[1], &blocks_[0], &blocks_[1]})
            v->setVisible(t != nullptr);
        for (kit::CheckBox& b : owners_) b.setVisible(t != nullptr);
        std::vector<FormRow> rows;
        if (!t) {
            if (!td_.triggers.empty()) rows.push_back(noteRow(pfe::tr(L"Select a trigger.")));
            else {
                rows.push_back(headingRow(pfe::tr(L"This map has no triggers")));
                rows.push_back(noteRow(pfe::tr(L"A trigger runs its actions when its conditions are true: show a message, create units, or end the game.")));
                rows.push_back(noteRow(pfe::tr(L"A map with triggers needs the Triggers plugin for Warcraft II: Remastered. The game does not open the map without it.")));
                rows.push_back(buttonRow({{pfe::tr(L"Add trigger"), [this] { addTrigger(); }}}));
            }
        } else {
            rows.push_back(textRow(L"Name", t->name, 64, [this](const std::string& s) {
                if (trig::Trigger* now = trigger()) now->name = s, commit("Change trigger", "name" + std::to_string(sel_));
            }));
            rows.push_back(textRow(L"Comment", t->comment, 1024, [this](const std::string& s) {
                if (trig::Trigger* now = trigger()) now->comment = s, commit("Change trigger", "comment" + std::to_string(sel_));
            }));
            for (int i = 0; i < 9; ++i) owners_[i].setOn(std::find(t->players.begin(), t->players.end(), ownerId(i)) != t->players.end());
        }
        head_.setRows(std::move(rows));
        rebuildBlocks();
        rebuildInspector();
    }
    void setOwner(int i, bool on) {
        trig::Trigger* t = trigger();
        if (!t) return;
        const std::string id = ownerId(i);
        // All players has each of them: one or the other.
        std::vector<std::string> now;
        for (int k = 0; k < 9; ++k) {
            const bool was = std::find(t->players.begin(), t->players.end(), ownerId(k)) != t->players.end();
            if (k == i ? on : was && !(on && (i == 0 || k == 0))) now.push_back(ownerId(k));
        }
        t->players = std::move(now);
        for (int k = 0; k < 9; ++k) owners_[k].setOn(std::find(t->players.begin(), t->players.end(), ownerId(k)) != t->players.end());
        commit("Change trigger players");
        rebuildBlocks();
    }
    void rebuildBlocks() {
        const trig::Trigger* t = trigger();
        for (int a = 0; a < 2; ++a) {
            std::vector<BlockRow> rows;
            if (t) {
                const std::vector<Value>& from = a ? t->actions : t->conditions;
                for (size_t i = 0; i < from.size(); ++i) {
                    BlockRow r;
                    r.parts = trig::sentence(td_, from[i]);
                    const trig::Place p{sel_, a == 1, int(i)};
                    r.level = levelAt(sel_, &p, &r.tip);
                    if (const trig::BlockInfo* info = trig::blockInfo(from[i].get("type")->text)) r.help = pfe::tr(info->help);
                    rows.push_back(std::move(r));
                }
                blockTitle_[a].setText(format(a ? pfe::tr(L"Actions (%d of %d)") : pfe::tr(L"Conditions (%d of %d)"), int(from.size()), a ? trig::kMaxActions : trig::kMaxConditions));
                addBlock_[a].setEnabled(int(from.size()) < (a ? trig::kMaxActions : trig::kMaxConditions));
            }
            blocks_[a].setRows(std::move(rows), a ? pfe::tr(L"No actions: the trigger does nothing") : pfe::tr(L"No conditions: the trigger does not run"));
            blocks_[a].select((a == 1) == action_ ? block_ : -1);
        }
        placePage();
        page_.invalidate();
    }

    // ---------------------------------------------------------------- the blocks

    void selectBlock(bool action, int i) {
        if (action == action_ && i == block_) return;
        action_ = action, block_ = i;
        typing_.clear();
        for (int a = 0; a < 2; ++a) blocks_[a].select((a == 1) == action_ ? block_ : -1);
        rebuildInspector();
        revealBlock();
    }
    void revealBlock() {
        const BlockList& l = blocks_[action_];
        const Rect r = l.rowRect(block_), f = l.frame();
        if (!r.empty()) middle_.scrollTo({f.left, f.top + r.top, f.right, f.top + r.bottom});
    }
    void blockMenu(bool action) {
        if (!trigger()) return;
        std::vector<kit::MenuItem> groups;
        for (const trig::BlockInfo& b : trig::blocks()) {
            // (OPT-03: what Warcraft II has no match for shows only in a map that asks for it, in the Settings tab)
            if (b.action != action || (b.feature && !td_.hasFeature(b.feature))) continue;
            const std::wstring name = pfe::tr(b.group);
            auto at = std::find_if(groups.begin(), groups.end(), [&](const kit::MenuItem& m) { return m.label == name; });
            if (at == groups.end()) {
                groups.push_back({});
                groups.back().label = name;
                at = groups.end() - 1;
            }
            kit::MenuItem m;
            m.label = pfe::tr(b.name), m.tip = pfe::tr(b.help);
            const std::string type = b.type;
            m.run = [this, action, type] { insertBlocks(action, {trig::makeBlock(td_, type)}, action ? "Add action" : "Add condition"); };
            at->sub.push_back(std::move(m));
        }
        kit::Button& from = addBlock_[action];
        kit::Menu::popup(from, {0, from.height()}, groups, kit::Menu::measure(groups, &ui::kit_sdl::measuringCanvas()));
    }
    void blocksChanged(const char* step) {
        commit(step);
        rebuildBlocks();
        rebuildInspector();
        revealBlock();
    }
    void insertBlocks(bool action, std::vector<Value> add, const char* step) {
        trig::Trigger* t = trigger();
        if (!t) return;
        std::vector<Value>& l = listOf(*t, action);
        if (int(l.size() + add.size()) > (action ? trig::kMaxActions : trig::kMaxConditions))
            return app().status(action ? pfe::tr(L"Could not add it because a trigger has 64 actions at most") : pfe::tr(L"Could not add it because a trigger has 16 conditions at most"), 1);
        // After the selected one; a new trigger's Always gives way to the first condition that says more.
        size_t at = action == action_ && block_ >= 0 ? size_t(block_) + 1 : l.size();
        if (!action && l.size() == 1 && l[0].get("type")->text == "cond.always") l.clear(), at = 0;
        at = std::min(at, l.size());
        l.insert(l.begin() + std::ptrdiff_t(at), add.begin(), add.end());
        action_ = action, block_ = int(at + add.size()) - 1;
        blocksChanged(step);
    }
    void removeBlock() {
        if (!block()) return;
        std::vector<Value>& l = listOf(*trigger(), action_);
        l.erase(l.begin() + block_);
        block_ = std::min(block_, int(l.size()) - 1);
        blocksChanged(action_ ? "Delete action" : "Delete condition");
    }
    void moveBlock(int by) {
        if (!block()) return;
        std::vector<Value>& l = listOf(*trigger(), action_);
        const int to = block_ + by;
        if (to < 0 || to >= int(l.size())) return;
        std::swap(l[size_t(block_)], l[size_t(to)]);
        block_ = to;
        blocksChanged(action_ ? "Move action" : "Move condition");
    }
    // One block, for every map open (its names are those of the map it came from: the checker says which are missing).
    struct Clip {
        Value block;
        bool action = false, full = false;
    };
    static Clip& clip() {
        static Clip c;
        return c;
    }
    void copyBlock() {
        if (const Value* b = block()) clip() = {*b, action_, true};
    }
    void pasteBlock(bool action) {
        if (clip().full && clip().action == action) insertBlocks(action, {clip().block}, action ? "Paste action" : "Paste condition");
    }
    std::vector<kit::MenuItem> editMenu(bool action) {
        const bool on = block() && action_ == action;
        const int n = trigger() ? int(listOf(*trigger(), action).size()) : 0;
        return {menuItem(L"Copy", UiIcon::Copy, L"Ctrl+C", on, [this] { copyBlock(); }),
                menuItem(L"Paste", UiIcon::Paste, L"Ctrl+V", clip().full && clip().action == action, [this, action] { pasteBlock(action); }),
                menuItem(L"Duplicate", UiIcon::Duplicate, L"", on, [this, action] { insertBlocks(action, {Value(*block())}, action ? "Duplicate action" : "Duplicate condition"); }),
                menuItem(L"Move up", UiIcon::MoveUp, L"Alt+Up", on && block_ > 0, [this] { moveBlock(-1); }),
                menuItem(L"Move down", UiIcon::MoveDown, L"Alt+Down", on && block_ + 1 < n, [this] { moveBlock(1); }),
                menuItem(L"Delete", UiIcon::Delete, L"Delete", on, [this] { removeBlock(); })};
    }
    bool blockKey(bool action, const draw::KeyEvent& e) {
        if (action != action_) return false;
        if (e.key == draw::Key::Delete && !e.mods) return removeBlock(), true;
        if (e.mods == draw::kAlt && e.key == draw::Key::Up) return moveBlock(-1), true;
        if (e.mods == draw::kAlt && e.key == draw::Key::Down) return moveBlock(1), true;
        if (e.mods == draw::kCtrl && e.key == draw::Key('C')) return copyBlock(), true;
        if (e.mods == draw::kCtrl && e.key == draw::Key('X')) return copyBlock(), removeBlock(), true;
        if (e.mods == draw::kCtrl && e.key == draw::Key('V')) return pasteBlock(action), true;
        return false;
    }

    void rebuildInspector() {
        std::vector<FormRow> rows;
        Value* b = block();
        if (!b) {
            if (trigger()) rows.push_back(noteRow(pfe::tr(L"Select a condition or an action to change it.")));
            inspector_.setRows(std::move(rows));
            return;
        }
        const trig::BlockInfo* info = trig::blockInfo(b->get("type")->text);
        rows.push_back(headingRow(info ? std::wstring(pfe::tr(info->name)) : widen(b->get("type")->text)));
        rows.push_back(noteRow(info ? pfe::tr(info->help) : pfe::tr(L"This version of PUDForge does not know it. Delete it to save the map.")));
        std::wstring wrong;
        const trig::Place here{sel_, action_, block_};
        if (levelAt(sel_, &here, &wrong)) rows.push_back(noteRow(wrong, true));
        std::vector<trig::Field> fields = trig::fields(td_, *b);
        for (size_t i = 0; i < fields.size(); ++i) {
            FormRow r;
            r.field = fields[i];
            const trig::Field f = fields[i];
            r.change = [this, f, i](const Value& v) {
                Value* now = block();
                if (!now) return;
                trig::applyField(td_, *now, f, v);
                const bool typed = f.kind == trig::Field::Kind::Text || f.kind == trig::Field::Kind::Number;
                commit(action_ ? "Change action" : "Change condition", typed ? "field" + std::to_string(i) : std::string());
                rebuildBlocks();
                // What is typed changes no other row, and new rows would take the caret away.
                if (!typed) app().later([this] { rebuildInspector(); });
            };
            rows.push_back(std::move(r));
        }
        rows.push_back(buttonRow({{pfe::tr(L"Move up"), [this] { moveBlock(-1); }}, {pfe::tr(L"Move down"), [this] { moveBlock(1); }}, {pfe::tr(L"Delete"), [this] { removeBlock(); }}}));
        inspector_.setRows(std::move(rows));
    }

    // ---------------------------------------------------------------- locations, variables, switches

    int namedCount() const { return tab_ == kLocationsTab ? int(td_.locations.size()) : int(td_.vars.size() + td_.unitVars.size() + td_.switches.size()); }
    Named named(int i) const {
        if (tab_ == kLocationsTab) return {trig::NameKind::Location, i};
        const int v = int(td_.vars.size()), u = int(td_.unitVars.size());
        if (i < v) return {trig::NameKind::Variable, i};
        if (i < v + u) return {trig::NameKind::UnitVariable, i - v};
        return {trig::NameKind::Switch, i - v - u};
    }
    // What usesOf looks for: a name, or a number.
    std::string nameKey(const Named& n) const {
        switch (n.kind) {
        case trig::NameKind::Location: return std::to_string(td_.locations[size_t(n.index)].id);
        case trig::NameKind::Switch: return std::to_string(td_.switches[size_t(n.index)].id);
        case trig::NameKind::UnitVariable: return td_.unitVars[size_t(n.index)].name;
        default: return td_.vars[size_t(n.index)].name;
        }
    }
    std::wstring namedLabel(int i) const {
        const Named n = named(i);
        if (n.kind == trig::NameKind::Location) return widen(td_.locations[size_t(n.index)].name);
        if (n.kind == trig::NameKind::Switch) return widen(td_.switches[size_t(n.index)].name);
        return widen(nameKey(n));
    }
    std::wstring namedNote(int i) const {
        const Named n = named(i);
        switch (n.kind) {
        case trig::NameKind::Location: {
            const trig::Location& l = td_.locations[size_t(n.index)];
            return format(pfe::tr(L"%d x %d tiles at %d, %d"), l.right - l.left, l.bottom - l.top, l.left, l.top);
        }
        case trig::NameKind::Switch: return format(pfe::tr(L"Switch %d"), td_.switches[size_t(n.index)].id);
        case trig::NameKind::UnitVariable:
            return td_.unitVars[size_t(n.index)].perPlayer ? pfe::tr(L"Unit variable, one for each player") : pfe::tr(L"Unit variable");
        default: return td_.vars[size_t(n.index)].perPlayer ? pfe::tr(L"Variable, one for each player") : pfe::tr(L"Variable");
        }
    }
    void paintNamed(draw::Canvas& c, int i, Rect r, kit::RowState s) const {
        rowBack(c, r, s);
        twoLines(c, r, namedLabel(i), namedNote(i), r.right - kit::px(8));
    }
    int& chosen() { return chosen_[tab_ == kVariablesTab]; }
    void rebuildNamed() {
        const int n = namedCount();
        chosen() = n ? std::clamp(chosen(), 0, n - 1) : -1;
        names_.setEmptyHint(pfe::tr(L"None"));
        addName_.setTip(tab_ == kLocationsTab ? pfe::tr(L"Add a location") : pfe::tr(L"Add a variable, a unit variable or a switch"));
        removeName_.setTip(tab_ == kLocationsTab ? pfe::tr(L"Delete the location") : pfe::tr(L"Delete the variable or switch"));
        names_.setCount(n);
        if (n) names_.selectOnly(chosen()), names_.ensureVisible(chosen());
        else names_.clearSelection();
        removeName_.setEnabled(n > 0);
        names_.invalidate();
        rebuildNamedForm();
    }
    void showNamed(int tab, int i) {
        if (tab_ != tab) showTriggers(tab);
        chosen() = i;
        rebuildNamed();
    }
    void addNamed() {
        if (tab_ == kLocationsTab) {
            app().run("map.drawLocation");
            return;
        }
        const auto item = [this](const wchar_t* label, const wchar_t* tip, std::function<void()> run) {
            kit::MenuItem m;
            m.label = pfe::tr(label), m.tip = pfe::tr(tip), m.run = std::move(run);
            return m;
        };
        const std::vector<kit::MenuItem> items = {
            item(L"Variable", L"A number that triggers change and compare",
                 [this] {
                     trig::Variable v;
                     v.name = trig::freeName(td_, "variable");
                     td_.vars.push_back(v);
                     commit("Add variable");
                     showNamed(kVariablesTab, int(td_.vars.size()) - 1);
                 }),
            item(L"Unit variable", L"Holds one unit, so that triggers can follow it",
                 [this] {
                     trig::UnitVariable v;
                     v.name = trig::freeName(td_, "unit");
                     td_.unitVars.push_back(v);
                     commit("Add unit variable");
                     showNamed(kVariablesTab, int(td_.vars.size() + td_.unitVars.size()) - 1);
                 }),
            item(L"Switch", L"Is set or cleared", [this] {
                trig::SwitchName s;
                s.id = trig::freeSwitch(td_);
                if (!s.id) return app().status(pfe::tr(L"Could not add a switch because the map has 256"), 1);
                s.name = "Switch " + std::to_string(s.id);
                td_.switches.push_back(s);
                commit("Add switch");
                showNamed(kVariablesTab, namedCount() - 1);
            })};
        kit::Menu::popup(addName_, {0, addName_.height()}, items, kit::Menu::measure(items, &ui::kit_sdl::measuringCanvas()));
    }
    void deleteNamed() {
        if (chosen() < 0 || chosen() >= namedCount()) return;
        const Named n = named(chosen());
        const std::wstring label = namedLabel(chosen());
        const std::vector<std::string> uses = trig::usesOf(td_, n.kind, nameKey(n));
        // (a switch's name is only a label: its number works without one)
        if (!uses.empty() && n.kind != trig::NameKind::Switch) {
            if (ask(pfe::tr(L"Delete"), format(pfe::tr(L"Could not delete \"%ls\" because the triggers use it in %d places."), label.c_str(), int(uses.size())),
                    {{pfe::tr(L"Show the first"), 1, true}, {pfe::tr(L"Cancel"), 0, false, true}}, MsgIcon::Warning) == 1)
                showAt(uses.front());
            return;
        }
        const auto drop = [&](auto& list) { list.erase(list.begin() + n.index); };
        if (n.kind == trig::NameKind::Location) drop(td_.locations);
        else if (n.kind == trig::NameKind::Switch) drop(td_.switches);
        else if (n.kind == trig::NameKind::UnitVariable) drop(td_.unitVars);
        else drop(td_.vars);
        commit(n.kind == trig::NameKind::Location ? "Delete location" : n.kind == trig::NameKind::Switch ? "Delete switch" : "Delete variable");
        rebuildNamed();
        app().status(format(pfe::tr(L"Deleted %ls"), label.c_str()));
    }
    void showOnMap() {
        if (tab_ != kLocationsTab || chosen() < 0 || chosen() >= namedCount()) return;
        const trig::Location l = td_.locations[size_t(chosen())];
        app().later([l] {
            showWorkspace(pfe::Workspace::Map);
            app().main->mapView().centreOn((l.left + l.right) / 2, (l.top + l.bottom) / 2);
            app().viewChanged();
        });
    }

    void rebuildNamedForm() {
        std::vector<FormRow> rows;
        if (chosen() >= 0 && chosen() < namedCount()) {
            const Named n = named(chosen());
            if (n.kind == trig::NameKind::Location) locationRows(rows, size_t(n.index));
            else if (n.kind == trig::NameKind::Switch) switchRows(rows, size_t(n.index));
            else variableRows(rows, n);
            const std::vector<std::string> uses = trig::usesOf(td_, n.kind, nameKey(n));
            rows.push_back(headingRow(pfe::tr(L"Used by")));
            if (uses.empty()) rows.push_back(noteRow(pfe::tr(L"No trigger uses it.")));
            // (a few, each a way there)
            std::vector<std::pair<std::wstring, std::function<void()>>> links;
            int last = -2;
            for (const std::string& at : uses) {
                const trig::Place p = trig::placeOf(at);
                if (p.trigger == last || links.size() >= 8) continue;
                last = p.trigger;
                links.push_back({p.trigger < 0 ? std::wstring(pfe::tr(L"Briefing")) : format(pfe::tr(L"Trigger %d"), p.trigger + 1), [this, at] { showAt(at); }});
            }
            if (!links.empty()) rows.push_back(buttonRow(std::move(links)));
        } else if (tab_ == kLocationsTab) {
            rows.push_back(noteRow(pfe::tr(L"A location is a rectangle of tiles that conditions and actions can name: a gate, a base, a place for new units.")));
            rows.push_back(buttonRow({{pfe::tr(L"Draw a location"), [this] { addNamed(); }}}));
        } else {
            rows.push_back(noteRow(pfe::tr(L"A variable holds a number, a unit variable holds a unit, and a switch is set or cleared. Triggers use them to remember things.")));
        }
        namedForm_.setRows(std::move(rows));
    }
    void locationRows(std::vector<FormRow>& rows, size_t i) {
        const trig::Location& l = td_.locations[i];
        const std::string field = "location" + std::to_string(i);
        rows.push_back(textRow(L"Name", l.name, 64, [this, i, field](const std::string& s) {
            if (s.empty()) return;  // (a location needs a name: the last one stays until there is another)
            td_.locations[i].name = s;
            commit("Change location", field);
        }));
        // The place and the size; a corner that moves takes the rectangle with it, and the map's edge stops both.
        const int W = std::min(128, pf_map_width(doc_.map)), H = std::min(128, pf_map_height(doc_.map));
        const auto side = [&](const wchar_t* label, int value, int lo, int hi, std::function<void(trig::Location&, int)> set, const char* key) {
            rows.push_back(numberRow(label, value, lo, hi, [this, i, set = std::move(set), name = field + key](int64_t v) {
                set(td_.locations[i], int(v));
                commit("Change location", name);
            }));
        };
        side(L"Left", l.left, 0, W - 1, [](trig::Location& x, int v) { x.right = std::min(128, x.right + v - x.left), x.left = v; }, "x");
        side(L"Top", l.top, 0, H - 1, [](trig::Location& x, int v) { x.bottom = std::min(128, x.bottom + v - x.top), x.top = v; }, "y");
        side(L"Width", l.right - l.left, 1, W, [](trig::Location& x, int v) { x.right = std::min(128, x.left + v); }, "w");
        side(L"Height", l.bottom - l.top, 1, H, [](trig::Location& x, int v) { x.bottom = std::min(128, x.top + v); }, "h");
        const std::pair<const wchar_t*, unsigned> layers[] = {{L"Land units", trig::kLand}, {L"Ships", trig::kSea}, {L"Flying units", trig::kAir}};
        for (const auto& [label, bit] : layers)
            rows.push_back(checkRow(label, (l.layers & bit) != 0, [this, i, bit = bit](bool on) {
                unsigned& now = td_.locations[i].layers;
                const unsigned next = on ? now | bit : now & ~bit;
                if (next) now = next, commit("Change location");
                else app().status(pfe::tr(L"A location needs land units, ships or flying units"), 1);
                app().later([this] { rebuildNamedForm(); });
            }));
        rows.push_back(buttonRow({{pfe::tr(L"Show on the map"), [this] { showOnMap(); }}, {pfe::tr(L"Draw again"), [this, i] {
                                                                                               if (i >= td_.locations.size()) return;
                                                                                               const int id = td_.locations[i].id;
                                                                                               showWorkspace(pfe::Workspace::Map);
                                                                                               app().main->mapView().beginLocation(id);
                                                                                           }}}));
    }
    void switchRows(std::vector<FormRow>& rows, size_t i) {
        rows.push_back(textRow(L"Name", td_.switches[i].name, 64, [this, i](const std::string& s) {
            if (s.empty()) return;
            td_.switches[i].name = s;
            commit("Change switch", "switch" + std::to_string(i));
        }));
        rows.push_back(noteRow(format(pfe::tr(L"Switch %d. All switches are cleared when the game starts."), td_.switches[i].id)));
    }
    void variableRows(std::vector<FormRow>& rows, const Named& n) {
        const bool unit = n.kind == trig::NameKind::UnitVariable;
        const size_t i = size_t(n.index);
        const std::string name = nameKey(n);
        FormRow r = textRow(L"Name", name, 32, [this, name, kind = n.kind](const std::string& s) {
            if (s == name) return;
            if (!trig::goodName(s)) app().status(pfe::tr(L"Could not rename it. Use letters, digits and _, and start with no digit."), 1);
            else if (trig::nameTaken(td_, s)) app().status(format(pfe::tr(L"Could not rename it because \"%ls\" is another variable"), widen(s).c_str()), 1);
            else trig::rename(td_, kind, name, s), commit("Rename variable");
            app().later([this] { rebuildNamedForm(); });
        });
        r.whenLeft = true;
        r.tip = pfe::tr(L"Letters, digits and _. The triggers that use it follow the new name.");
        rows.push_back(std::move(r));
        rows.push_back(checkRow(L"One value for each player", unit ? td_.unitVars[i].perPlayer : td_.vars[i].perPlayer, [this, unit, i](bool on) {
            if (unit) {
                td_.unitVars[i].perPlayer = on;
                if (on) td_.unitVars[i].placed = -1;  // (DOC: a placed unit is one, not one for each)
            } else {
                td_.vars[i].perPlayer = on;
            }
            trig::repairAll(td_);
            commit("Change variable");
            app().later([this] { rebuildNamedForm(); });
        }));
        if (!unit) {
            const trig::Variable& v = td_.vars[i];
            rows.push_back(checkRow(L"Can be below 0", v.isSigned, [this, i](bool on) {
                td_.vars[i].isSigned = on;
                td_.vars[i].initial = std::clamp<int64_t>(td_.vars[i].initial, on ? -2147483648LL : 0, on ? 2147483647LL : 4294967295LL);
                commit("Change variable");
                app().later([this] { rebuildNamedForm(); });
            }));
            rows.push_back(numberRow(L"Starts at", v.initial, v.isSigned ? -2147483648LL : 0, v.isSigned ? 2147483647LL : 4294967295LL, [this, i](int64_t x) {
                td_.vars[i].initial = x;
                commit("Change variable", "initial" + std::to_string(i));
            }));
            return;
        }
        const trig::UnitVariable& v = td_.unitVars[i];
        if (v.perPlayer) return rows.push_back(noteRow(pfe::tr(L"It starts empty. An action puts a unit in it.")));
        // The units the map places, by type, owner and place.
        FormRow p;
        p.field.kind = trig::Field::Kind::Choice, p.field.label = pfe::tr(L"Starts with");
        p.field.options.push_back({pfe::tr(L"No unit"), Value::number(-1), -1});
        p.field.chosen = v.placed < 0 ? 0 : -1;
        for (int u = 0, count = pf_map_unit_count(doc_.map); u < count; ++u) {
            pf_unit at{};
            if (pf_map_unit(doc_.map, u, &at) != PF_OK) continue;
            const char* type = pf_unit_name(at.type);
            if (u == v.placed) p.field.chosen = int(p.field.options.size());
            p.field.options.push_back({format(pfe::tr(L"%ls at %d, %d"), widen(type ? type : "").c_str(), int(at.x), int(at.y)), Value::number(u), at.owner < 8 ? int(at.owner) : -1});
        }
        if (p.field.chosen < 0) {
            p.field.chosen = int(p.field.options.size());
            p.field.options.push_back({pfe::tr(L"A unit that is not on the map any more"), Value::number(v.placed), -1});
        }
        const auto set = [this, i](int unit) {
            if (i >= td_.unitVars.size()) return;
            td_.unitVars[i].placed = unit;
            commit("Change unit variable");
            app().later([this] { rebuildNamedForm(); });
        };
        p.change = [set](const Value& x) { set(int(x.integer().value_or(-1))); };
        rows.push_back(std::move(p));
        if (doc_.ed->selected().size() == 1) rows.push_back(buttonRow({{pfe::tr(L"Use the unit selected on the map"), [set, u = *doc_.ed->selected().begin()] { set(u); }}}));
    }

    // ---------------------------------------------------------------- the settings

    void rebuildSettings() {
        std::vector<FormRow> rows;
        rows.push_back(headingRow(pfe::tr(L"Game")));
        rows.push_back(noteRow(pfe::tr(L"A map with triggers needs the Triggers plugin for Warcraft II: Remastered. The game does not open the map without it.")));
        rows.push_back(checkRow(L"Keep the game's own victory and defeat rules", td_.keepGameRules, [this](bool on) {
            td_.keepGameRules = on;
            commit("Change trigger settings");
        }));
        rows.push_back(noteRow(pfe::tr(L"Off: the game ends only by the Victory and Defeat actions.")));
        rows.push_back(numberRow(L"Check every", td_.cycleTicks, 1, 255, [this](int64_t n) {
            td_.cycleTicks = int(n);
            commit("Change trigger settings", "cycle");
        }));
        rows.push_back(noteRow(pfe::tr(L"The game ticks between two checks of the triggers. 1 is the most exact.")));

        rows.push_back(headingRow(pfe::tr(L"Briefing")));
        rows.push_back(checkRow(L"Show a briefing before the game starts", td_.briefing.has_value(), [this](bool on) {
            if (on) td_.briefing.emplace();
            else td_.briefing.reset();
            commit("Change briefing");
            app().later([this] { rebuildSettings(); });
        }));
        if (td_.briefing) {
            rows.push_back(textRow(L"Title", td_.briefing->title, 199, [this](const std::string& s) {
                td_.briefing->title = s;
                commit("Change briefing", "briefingTitle");
            }));
            rows.push_back(textRow(L"Text", td_.briefing->text, 2000, [this](const std::string& s) {
                td_.briefing->text = s;
                commit("Change briefing", "briefingText");
            }, true));
            static const char* const kBack[] = {"human", "orc", "humanExpansion", "orcExpansion"};
            const int now = int(std::find(std::begin(kBack), std::end(kBack), td_.briefing->background) - std::begin(kBack));
            rows.push_back(choiceRow(L"Background", {pfe::tr(L"Human"), pfe::tr(L"Orc"), pfe::tr(L"Human expansion"), pfe::tr(L"Orc expansion")}, now < 4 ? now : -1, [this](int i) {
                td_.briefing->background = kBack[std::clamp(i, 0, 3)];
                commit("Change briefing");
            }));
        }

        rows.push_back(headingRow(pfe::tr(L"Optional features")));
        rows.push_back(noteRow(pfe::tr(L"These have no match in Warcraft II. Turn one on to use its conditions and actions in this map.")));
        for (const trig::Feature& f : trig::features()) {
            const std::string id = f.id;
            rows.push_back(checkRow(f.name, td_.hasFeature(id), [this, id](bool on) {
                const std::vector<std::string> uses = on ? std::vector<std::string>{} : trig::usesOf(td_, trig::NameKind::Feature, id);
                if (!uses.empty()) {
                    app().status(format(pfe::tr(L"Could not turn it off because the triggers use it in %d places"), int(uses.size())), 1);
                } else {
                    // In the features' own order, so the same choice is the same document.
                    std::vector<std::string> now;
                    for (const trig::Feature& k : trig::features())
                        if (k.id == id ? on : td_.hasFeature(k.id)) now.push_back(k.id);
                    td_.features = std::move(now);
                    commit("Change trigger settings");
                }
                app().later([this] { rebuildSettings(); });
            }));
            rows.push_back(noteRow(pfe::tr(f.why)));
        }
        settings_.setRows(std::move(rows));
    }

    Document& doc_;
    trig::Document td_;
    std::wstring trouble_;  // why the section cannot be shown; empty: it can
    int seen_ = -1;         // the map's revision td_ was read at
    std::string typing_;    // the field the last step typed in
    int tab_ = kTriggersTab;
    int sel_ = 0, block_ = -1;
    bool action_ = false;
    int chosen_[2] = {0, 0};  // Locations, Variables
    std::vector<int> visible_;
    std::vector<Issue> issues_;
    int issue_ = 0;
    std::string shownIssue_;
    bool placing_ = false;

    kit::TextField search_;
    TriggerList list_;
    kit::ListView names_;
    kit::IconButton add_, copy_, remove_, up_, down_, addName_, removeName_;
    kit::ScrollView middle_, side_, namedSide_, settingsSide_;
    PageView page_;
    FormView head_, inspector_, namedForm_, settings_;
    kit::Label ownersTitle_, blockTitle_[2], strip_;
    kit::CheckBox owners_[9];
    kit::Button addBlock_[2], showIssue_;
    BlockList blocks_[2];
};

}  // namespace

std::unique_ptr<TriggersView> makeTriggersView(Document& d) { return std::make_unique<TriggersPane>(d); }

}  // namespace pfapp

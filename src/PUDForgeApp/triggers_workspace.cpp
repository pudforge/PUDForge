// The Triggers workspace, laid out and worked as StarDraft's Classic triggers page (for the w2r SDK's
// docs/map-triggers.md): the triggers at the left, the selected one in the middle as sentences whose values are chips,
// the selected condition or action as rows at the right; and the locations, the variables and switches, and the settings
// in tabs of their own. Each change goes in the map at once, as an undo step of the map (typing in one field is one
// step), so there is no Apply here.

#include <algorithm>
#include <optional>
#include <set>

#include "button.h"
#include "canvas_imgui.h"
#include "commands.h"
#include "dialog_kit.h"
#include "dialogs.h"
#include "dropdown.h"
#include "icon_button.h"
#include "label.h"
#include "link.h"
#include "list_view.h"
#include "main_window.h"
#include "map_view.h"
#include "menu.h"
#include "scroll_view.h"
#include "sdl_host.h"
#include "text.h"
#include "text_field.h"
#include "theme.h"
#include "tips.h"
#include "triggers_lists.h"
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

constexpr int kRowH = 30, kGap = 8, kColGap = 14, kStripH = 36;

draw::FontDesc titleFont() { return {draw::Face::Ui, kit::px(21)}; }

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
        search_.setTip(pfe::tr(L"Show only the triggers with these words (Ctrl+Shift+F)"));
        search_.onChange = [this] { rebuildList(); };
        add(search_, {});
        std::vector<kit::DropdownItem> groups{{pfe::tr(L"All triggers")}};
        for (int i = 0; i < 9; ++i) groups.push_back({trig::playerText(ownerId(i))});
        filter_.setItems(std::move(groups));
        filter_.setValue(0);
        filter_.setTip(pfe::tr(L"Show the triggers of one player"));
        filter_.onChange = [this](int) { rebuildList(); };
        add(filter_, {});
        addTrigger_.onClick = [this] { app().later([this] { addTrigger(); }); };
        add(addTrigger_, {});
        list_.name = [this](int i) { return std::to_wstring(visible_[size_t(i)] + 1) + L". " + triggerTitle(visible_[size_t(i)]); };
        list_.under = [this](int i) { return ownersText(td_.triggers[size_t(visible_[size_t(i)])]); };
        list_.level = [this](int i) { return levelAt(visible_[size_t(i)], nullptr); };
        list_.rowTip = [this](int i) { return triggerText(td_.triggers[size_t(visible_[size_t(i)])]); };
        list_.onMove = [this](int by) { moveTrigger(by); };
        list_.onDrop = [this](int from, int to) { dropTrigger(from, to); };
        list_.onDuplicate = [this](int i) { app().later([this, i = visible_[size_t(i)]] { duplicateTriggers({i}); }); };
        list_.onDelete = [this](int i) { app().later([this, i = visible_[size_t(i)]] { deleteTriggers({i}); }); };
        list_.onSelect = [this] {
            const int i = list_.cursor();
            if (i >= 0 && i < int(visible_.size())) selectTrigger(visible_[size_t(i)]);
        };
        list_.onContext = [this](int, draw::Point at) { contextMenu(list_, at, triggerMenu(), pfe::tr(L"the trigger list")); };
        add(list_, {});
        const auto button = [this](kit::IconButton& b, UiIcon icon, const wchar_t* tip, std::function<void()> run, kit::IconStyle style = kit::IconStyle::Boxed) {
            b.setGlyph(kit::IconGlyph::ofIcon(int(icon)));
            b.setStyle(style);
            b.setTip(pfe::tr(tip));
            b.onClick = [run = std::move(run)] { app().later(run); };
            add(b, {});
        };

        title_.setFont(titleFont());
        add(title_, {});
        for (kit::Link* l : {&name_, &comment_}) l->setTone(kit::Tone::Quiet), add(*l, {});
        name_.onClick = [this] { app().later([this] { editName(false); }); };
        comment_.onClick = [this] { app().later([this] { editName(true); }); };
        button(remove_, UiIcon::Delete, L"Delete the trigger", [this] { if (trigger()) deleteTriggers({sel_}); }, kit::IconStyle::Bare);
        players_.setTip(pfe::tr(L"The players that the trigger runs for"));
        players_.onOpen = [this] { app().later([this] { editPlayers(); }); };
        add(players_, {});
        add(intro_, {});

        add(middle_, {});
        middle_.setContent(&entries_);
        entries_.onSelect = [this](bool action, int i, unsigned mods) { clickBlock(action, i, mods); };
        entries_.onChip = [this](bool action, int i, const std::string& path, Rect chip) {
            app().later([this, action, i, path, chip] { openValue(action, i, path, chip); });
        };
        entries_.onStep = [this](bool action, int i, const std::string& path, int dir) { stepValue(action, i, path, dir); };
        entries_.onContext = [this](bool action, int, draw::Point at) {
            contextMenu(entries_, at, editMenu(action), action ? pfe::tr(L"an action") : pfe::tr(L"a condition"));
        };
        entries_.onDuplicate = [this](bool action, int i) { app().later([this, action, i] { selectBlock(action, i), duplicateBlocks(); }); };
        entries_.onDelete = [this](bool action, int i) { app().later([this, action, i] { selectBlock(action, i), removeBlocks(); }); };
        entries_.onDrop = [this](bool action, int from, int to) { dropBlock(action, from, to); };
        entries_.onAdd = [this](bool action, Rect) { app().later([this, action] { addBlock(action); }); };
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
            search_.setText({}), filter_.setValue(0);
            sel_ = p.trigger, action_ = p.action, block_ = p.index, marked_.clear();
            if (block_ < 0) selectFirst();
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
                            (e.mods == draw::kCtrl && (e.key == draw::Key('C') || e.key == draw::Key('X') || e.key == draw::Key('V') || e.key == draw::Key('D')));
        if (unreadable()) return mapKey;
        if (tab_ == kTriggersTab && triggersKey(e)) return true;
        if (names_.hasFocus() && e.key == draw::Key::Delete && !e.mods) return deleteNamed(), true;
        return mapKey;
    }

private:
    // The Triggers tab's keys: T, C, A and Q add (not while a field takes the letters); the rest work on the list that
    // has the focus.
    bool triggersKey(const draw::KeyEvent& e) {
        const auto is = [&](char k) { return e.key == draw::Key(k); };
        if (e.mods == (draw::kCtrl | draw::kShift) && is('F')) return search_.focus(), true;
        const draw::View* f = app().host ? app().host->focusedView(*this) : nullptr;
        if ((f && f->typesText()) || kit::Dropdown::anyListOpen()) return false;
        if (!e.mods && (is('T') || is('C') || is('A') || is('Q'))) {
            if (e.repeat) return true;
            app().later([this, k = e.key] {
                if (k == draw::Key('T')) addTrigger();
                else if (k == draw::Key('Q')) quickAdd();
                else addBlock(k == draw::Key('A'));
            });
            return true;
        }
        const bool ctrl = e.mods == draw::kCtrl, del = !e.mods && e.key == draw::Key::Delete;
        if (list_.hasFocus()) {
            if (del) return deleteTriggers(chosenTriggers()), true;
            if (ctrl && is('D')) return duplicateTriggers(chosenTriggers()), true;
            if (ctrl && is('C')) return copyTriggers(), true;
            if (ctrl && is('X')) return copyTriggers(), deleteTriggers(chosenTriggers()), true;
            if (ctrl && is('V')) return paste(), true;
            return false;
        }
        if (!entries_.hasFocus()) return false;
        if (del) return removeBlocks(), true;
        if (ctrl && is('D')) return duplicateBlocks(), true;
        if (ctrl && is('C')) return copyBlocks(), true;
        if (ctrl && is('X')) return copyBlocks(), removeBlocks(), true;
        if (ctrl && is('V')) return paste(), true;
        if (e.key != draw::Key::Up && e.key != draw::Key::Down) return false;
        const int by = e.key == draw::Key::Up ? -1 : 1;
        if (ctrl || e.mods == draw::kAlt) return moveBlock(by), true;
        const trig::Trigger* t = trigger();
        if (!t) return false;
        // From the conditions to the actions and back, as one list.
        const int conditions = int(t->conditions.size()), all = conditions + int(t->actions.size());
        if (!all) return true;
        const int to = std::clamp((block_ < 0 ? 0 : block_ + (action_ ? conditions : 0)) + by, 0, all - 1);
        if (e.mods == draw::kShift && (to >= conditions) == action_) clickBlock(action_, to - (action_ ? conditions : 0), e.mods);
        else selectBlock(to >= conditions, to - (to >= conditions ? conditions : 0));
        return true;
    }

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
        if (!block()) selectFirst();
        marked_.clear();
        findIssues();
        rebuildTab();
    }

    // The document as it is now goes in the map. `field`: the field typed in; the next change of it is the same step.
    void commit(const char* step, const std::string& field = {}) {
        const bool same = !field.empty() && field == typing_ && seen_ == doc_.ed->revision() && doc_.ed->Dirty();
        if (!storeTriggers(doc_, td_, step, same)) {
            // (kept a standard map: what was added goes again, after the row that asked is done)
            app().later([this] { load(); });
            return;
        }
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
        for (draw::View* v : std::initializer_list<draw::View*>{&search_, &filter_, &addTrigger_, &list_, &middle_, &side_}) v->setVisible(triggers);
        showHead(triggers);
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
        const int W = width(), gap = kit::px(kGap), rowH = kit::px(kRowH), listW = std::clamp(W * 22 / 100, kit::px(240), kit::px(380)), strip = kit::px(kStripH);
        const bool stripOn = strip_.visible();
        const int H = height() - (stripOn ? strip : 0);
        const int showW = kit::px(80);
        strip_.setFrame({0, H + gap / 2, W - showW - gap, height()});
        showIssue_.setFrame({W - showW, H + gap / 2, W, height() - gap / 4});
        settingsSide_.setFrame({0, 0, std::min(W, kit::px(620)), std::max(1, H)});
        const int bottom = H - rowH, col = kit::px(kColGap);
        // The triggers (StarDraft's three columns): the search and the filter over the list; the selected trigger's name
        // and players over its conditions and actions; the selected one of these.
        const int filterW = std::min(kit::px(130), listW / 2), addH = kit::px(28);
        search_.setFrame({0, 0, listW - filterW - gap, rowH});
        filter_.setFrame({listW - filterW, 0, listW, rowH});
        addTrigger_.setFrame({0, rowH + gap, listW, rowH + gap + addH});
        list_.setFrame({0, rowH + gap + addH, listW, std::max(rowH + gap + addH + 1, H)});
        const int sideW = std::clamp(W * 30 / 100, kit::px(300), kit::px(520)), x = listW + col, right = std::max(x + kit::px(200), W - sideW - col);
        side_.setFrame({std::min(W - 1, right + col), 0, W, std::max(1, H)});
        const int box = kit::px(kit::kIconBox), titleH = kit::px(30), line = kit::px(24);
        remove_.setFrame({right - box, kit::px(3), right, kit::px(3) + box});
        draw::Canvas& m = ui::kit_sdl::measuringCanvas();
        const draw::Font was = m.setFont(m.font(titleFont()));
        const int titleW = std::min(m.measure(title_.text()) + kit::px(14), (right - x) / 2);
        m.setFont(was);
        title_.setFrame({x, 0, x + titleW, titleH});
        const auto link = [&](kit::Link& l, int from, int top) {
            const int w = l.preferredWidth(m) + kit::px(4);
            l.setFrame({from, top, std::max(from + 1, std::min(from + w, right - box - gap)), top + line});
        };
        link(name_, x + titleW, kit::px(5));
        int y = titleH + kit::px(6);
        players_.setFrame({x, y, right, y + rowH});
        y += rowH + kit::px(4);
        link(comment_, x, y);
        y += line + gap;
        middle_.setFrame({x, y, right, std::max(y + 1, H)});
        intro_.setFrame({x, 0, right, std::max(1, intro_.height())});
        // The names.
        names_.setFrame({0, 0, listW, std::max(1, bottom - gap)});
        addName_.setFrame({0, bottom, rowH, H});
        removeName_.setFrame({rowH + gap / 2, bottom, 2 * rowH + gap / 2, H});
        namedSide_.setFrame({listW + 2 * gap, 0, std::min(W, listW + 2 * gap + kit::px(560)), std::max(1, H)});
    }

    // The selected trigger's head, or what to do when there is none.
    void showHead(bool tab) {
        const trig::Trigger* t = trigger();
        for (draw::View* v : std::initializer_list<draw::View*>{&title_, &name_, &comment_, &remove_, &players_, &middle_}) v->setVisible(tab && t);
        intro_.setVisible(tab && !t);
        if (!t) return;
        title_.setText(format(pfe::tr(L"Trigger %d"), sel_ + 1));
        name_.setText(t->name.empty() ? std::wstring(pfe::tr(L"Add name")) : widen(t->name));
        name_.setTip(pfe::tr(L"Change the trigger's name"));
        comment_.setText(t->comment.empty() ? std::wstring(pfe::tr(L"Add comment")) : oneLine(t->comment));
        comment_.setTip(pfe::tr(L"Change the trigger's comment"));
        players_.setItems({{ownersText(*t)}});
        players_.setValue(0);
        place();
    }
    static std::wstring oneLine(std::string s) {
        std::replace(s.begin(), s.end(), '\n', ' ');
        return widen(s);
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

    // A trigger with no name is known by what it does (StarDraft's TRG-10): its comment, the first condition that says
    // something, or its first action.
    std::wstring triggerTitle(int i) const {
        const trig::Trigger& t = td_.triggers[size_t(i)];
        if (!t.name.empty()) return widen(t.name);
        if (!t.comment.empty()) return oneLine(t.comment);
        for (const Value& c : t.conditions)
            if (c.get("type")->text != "cond.always") return trig::sentenceText(td_, c);
        for (const Value& a : t.actions)
            if (a.get("type")->text != "act.preserve") return format(pfe::tr(L"Always: %ls"), trig::sentenceText(td_, a).c_str());
        return pfe::tr(L"Always");
    }
    std::wstring triggerText(const trig::Trigger& t) const {
        std::wstring out;
        for (const std::vector<Value>* l : {&t.conditions, &t.actions}) {
            out += (out.empty() ? L"" : L"\n") + std::wstring(l == &t.actions ? pfe::tr(L"Actions") : pfe::tr(L"Conditions"));
            for (size_t k = 0; k < l->size() && k < 8; ++k) out += L"\n   " + trig::sentenceText(td_, (*l)[k]);
            if (l->size() > 8) out += L"\n   \x2026";
            if (l->empty()) out += L"\n   " + std::wstring(pfe::tr(L"None"));
        }
        return out;
    }
    static std::wstring ownersText(const trig::Trigger& t) {
        std::wstring out;
        for (const std::string& p : t.players) out += (out.empty() ? L"" : L", ") + trig::playerText(p);
        return out.empty() ? std::wstring(pfe::tr(L"No player")) : out;
    }
    void rebuildList() {
        const std::wstring want = search_.text();
        const int group = filter_.value() - 1;
        visible_.clear();
        for (size_t i = 0; i < td_.triggers.size(); ++i) {
            const trig::Trigger& t = td_.triggers[i];
            if (group >= 0 && std::find(t.players.begin(), t.players.end(), ownerId(group)) == t.players.end()) continue;
            if (!want.empty()) {
                std::wstring all = widen(t.name + " " + t.comment) + L" " + ownersText(t);
                for (const std::vector<Value>* l : {&t.conditions, &t.actions})
                    for (const Value& b : *l) all += L" " + trig::sentenceText(td_, b);
                if (!pfe::matchesWords(all, want)) continue;
            }
            visible_.push_back(int(i));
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
        list_.invalidate();
    }
    static void twoLines(draw::Canvas& c, const Rect& r, const std::wstring& name, const std::wstring& under, int right) {
        const kit::Theme& t = kit::theme();
        const int mid = r.top + r.height() / 2, left = r.left + kit::px(10);
        c.text({left, r.top + kit::px(4), right, mid + kit::px(2)}, name, t.text, draw::kMiddle | draw::kEllipsis);
        c.text({left, mid, right, r.bottom - kit::px(4)}, under, t.dim, draw::kMiddle | draw::kEllipsis);
    }

    // Its first condition is selected, so the column at the right has something to change.
    void selectFirst() {
        const trig::Trigger* t = trigger();
        action_ = t && t->conditions.empty();
        block_ = t && !(t->conditions.empty() && t->actions.empty()) ? 0 : -1;
        marked_.clear();
    }
    void selectTrigger(int i) {
        if (i == sel_) return;
        sel_ = i;
        selectFirst();
        typing_.clear();
        rebuildTrigger();
        middle_.setOffset(0, 0);
    }
    // The rows that Ctrl and Shift selected, in order; else the selected trigger.
    std::vector<int> chosenTriggers() const {
        std::vector<int> out;
        for (int i : list_.selection())
            if (i < int(visible_.size())) out.push_back(visible_[size_t(i)]);
        if (out.empty() && sel_ >= 0 && sel_ < int(td_.triggers.size())) out.push_back(sel_);
        return out;
    }
    void listChanged(const char* step) {
        commit(step);
        rebuildList();
        rebuildTrigger();
    }
    // Puts them after `at`, and selects the last.
    bool insertTriggers(int at, std::vector<trig::Trigger> add, const char* step) {
        if (add.empty()) return false;
        if (td_.triggers.size() + add.size() > size_t(trig::kMaxTriggers)) return app().status(pfe::tr(L"Could not add a trigger because a map has at most 2,048"), 1), false;
        const int n = int(add.size());
        at = std::clamp(at + 1, 0, int(td_.triggers.size()));
        td_.triggers.insert(td_.triggers.begin() + at, std::make_move_iterator(add.begin()), std::make_move_iterator(add.end()));
        sel_ = at + n - 1;
        selectFirst();
        listChanged(step);
        return true;
    }
    void addTrigger() {
        trig::Trigger t;
        // (it runs for the player whose triggers show, so that it shows too)
        t.players = {ownerId(std::max(0, filter_.value() - 1))};
        t.conditions.push_back(trig::makeBlock(td_, "cond.always"));
        search_.setText({});
        if (insertTriggers(trigger() ? sel_ : int(td_.triggers.size()) - 1, {std::move(t)}, "Add trigger")) app().status(pfe::tr(L"Added a trigger"));
        list_.focus();
    }
    void duplicateTriggers(const std::vector<int>& which) {
        std::vector<trig::Trigger> copies;
        for (int i : which) copies.push_back(td_.triggers[size_t(i)]);
        if (which.empty() || !insertTriggers(which.back(), std::move(copies), "Duplicate trigger")) return;
        app().status(which.size() == 1 ? std::wstring(pfe::tr(L"Duplicated the trigger")) : format(pfe::tr(L"Duplicated %d triggers"), int(which.size())));
    }
    void deleteTriggers(const std::vector<int>& which) {
        if (which.empty()) return;
        for (size_t k = which.size(); k-- > 0;) td_.triggers.erase(td_.triggers.begin() + which[k]);
        sel_ = std::min(which.front(), int(td_.triggers.size()) - 1);
        selectFirst();
        listChanged("Delete trigger");
        app().status(which.size() == 1 ? std::wstring(pfe::tr(L"Deleted the trigger")) : format(pfe::tr(L"Deleted %d triggers"), int(which.size())));
    }
    // From one row of the list to before another, whatever the search hides between them.
    void dropTrigger(int from, int to) {
        const int n = int(visible_.size());
        if (from < 0 || from >= n || to < 0 || to > n) return;
        const int was = visible_[size_t(from)];
        int at = to < n ? visible_[size_t(to)] : visible_.back() + 1;
        if (at > was) --at;
        if (at == was) return;
        trig::Trigger t = std::move(td_.triggers[size_t(was)]);
        td_.triggers.erase(td_.triggers.begin() + was);
        td_.triggers.insert(td_.triggers.begin() + at, std::move(t));
        sel_ = at;
        listChanged("Move trigger");
    }
    void moveTrigger(int by) {
        const auto at = std::find(visible_.begin(), visible_.end(), sel_);
        if (at == visible_.end()) return;
        const int i = int(at - visible_.begin());
        dropTrigger(i, by < 0 ? i - 1 : i + 2);
    }
    kit::MenuItem menuItem(const wchar_t* label, UiIcon icon, const wchar_t* keys, bool enabled, std::function<void()> run) {
        kit::MenuItem m;
        m.label = pfe::tr(label), m.icon = int(icon), m.shortcut = keys, m.enabled = enabled, m.run = std::move(run);
        return m;
    }
    std::vector<kit::MenuItem> triggerMenu() {
        const bool on = trigger() != nullptr;
        return {menuItem(L"Add trigger", UiIcon::Add, L"T", true, [this] { addTrigger(); }),
                menuItem(L"Duplicate", UiIcon::Duplicate, L"Ctrl+D", on, [this] { duplicateTriggers(chosenTriggers()); }),
                menuItem(L"Copy", UiIcon::Copy, L"Ctrl+C", on, [this] { copyTriggers(); }),
                menuItem(L"Paste", UiIcon::Paste, L"Ctrl+V", !clip().triggers.empty(), [this] { paste(); }),
                menuItem(L"Move up", UiIcon::MoveUp, L"Ctrl+Up", on && sel_ > 0, [this] { moveTrigger(-1); }),
                menuItem(L"Move down", UiIcon::MoveDown, L"Ctrl+Down", on && sel_ + 1 < int(td_.triggers.size()), [this] { moveTrigger(1); }),
                menuItem(L"Delete", UiIcon::Delete, L"Delete", on, [this] { deleteTriggers(chosenTriggers()); })};
    }

    // ---------------------------------------------------------------- the trigger

    void rebuildTrigger() {
        std::vector<FormRow> rows;
        if (!trigger()) {
            if (!td_.triggers.empty()) rows.push_back(noteRow(pfe::tr(L"Select a trigger.")));
            else {
                rows.push_back(headingRow(pfe::tr(L"This map has no triggers")));
                rows.push_back(noteRow(pfe::tr(L"A trigger runs its actions when its conditions are true: show a message, create units, or end the game.")));
                rows.push_back(noteRow(pfe::tr(L"A map with triggers needs the Triggers plugin for Warcraft II: Remastered. The game does not open the map without it.")));
                rows.push_back(buttonRow({{pfe::tr(L"Add trigger"), [this] { addTrigger(); }}}));
            }
        }
        intro_.setRows(std::move(rows));
        showHead(tab_ == kTriggersTab && !unreadable());
        rebuildBlocks();
        rebuildInspector();
    }
    void editName(bool comment) {
        trig::Trigger* t = trigger();
        if (!t) return;
        std::string& now = comment ? t->comment : t->name;
        trig::Field f;
        f.kind = trig::Field::Kind::Text, f.label = comment ? pfe::tr(L"Comment") : pfe::tr(L"Name");
        f.text = now, f.maxLength = comment ? 1024 : 64;
        Value v;
        if (askValue(f, comment ? pfe::tr(L"A note for map makers. It does nothing in the game.") : pfe::tr(L"The name in the list of triggers"), false, v) != ValueAnswer::Set) return;
        if (v.text == now) return;
        now = v.text;
        commit("Change trigger");
        rebuildList();
        showHead(true);
    }
    void editPlayers() {
        trig::Trigger* t = trigger();
        if (!t) return;
        std::vector<PickItem> items;
        std::vector<bool> on;
        for (int i = 0; i < 9; ++i) {
            items.push_back({trig::playerText(ownerId(i)), {}, {}, i - 1});
            on.push_back(std::find(t->players.begin(), t->players.end(), ownerId(i)) != t->players.end());
        }
        // (All players has each of them: one or the other)
        if (!pickMany(players_, {0, 0, players_.width(), players_.height()}, pfe::tr(L"Search players"), std::move(items), on, true)) return;
        std::vector<std::string> now;
        for (int i = 0; i < 9; ++i)
            if (on[size_t(i)]) now.push_back(ownerId(i));
        if (now == t->players) return;
        t->players = std::move(now);
        commit("Change trigger players");
        rebuildList();
        showHead(true);
        rebuildBlocks();
    }
    void rebuildBlocks() {
        const trig::Trigger* t = trigger();
        for (int a = 0; a < 2; ++a) {
            std::vector<EntryRow> rows;
            const std::vector<Value> none;
            const std::vector<Value>& from = !t ? none : a ? t->actions : t->conditions;
            for (size_t i = 0; i < from.size(); ++i) {
                EntryRow r;
                r.parts = trig::sentence(td_, from[i]);
                const trig::Place p{sel_, a == 1, int(i)};
                r.level = levelAt(sel_, &p, &r.tip);
                const trig::BlockInfo* info = trig::blockInfo(from[i].get("type")->text);
                if (r.tip.empty() && info) r.tip = pfe::tr(info->help);
                rows.push_back(std::move(r));
            }
            entries_.setRows(a == 1, std::move(rows), a ? trig::kMaxActions : trig::kMaxConditions);
        }
        entries_.select(action_, block_, marked_);
    }

    // ---------------------------------------------------------------- the blocks

    void selectBlock(bool action, int i) {
        marked_.clear();
        if (action != action_ || i != block_) {
            action_ = action, block_ = i;
            typing_.clear();
            rebuildInspector();
        }
        entries_.select(action_, block_, marked_);
        revealBlock();
    }
    // Ctrl adds a row to the selected ones or takes it out, Shift takes the rows between.
    void clickBlock(bool action, int i, unsigned mods) {
        if (!(mods & (draw::kCtrl | draw::kShift)) || action != action_ || block_ < 0) return selectBlock(action, i);
        std::set<int> marked = marked_.empty() ? std::set<int>{block_} : marked_;
        if (mods & draw::kShift) {
            for (int k = std::min(i, block_); k <= std::max(i, block_); ++k) marked.insert(k);
        } else if (marked.count(i) && marked.size() > 1) {
            marked.erase(i), i = *marked.begin();
        } else {
            marked.insert(i);
        }
        selectBlock(action, i);
        if (marked.size() > 1) marked_ = std::move(marked);
        entries_.select(action_, block_, marked_);
    }
    std::vector<int> chosenBlocks() {
        if (!block()) return {};
        if (marked_.empty()) return {block_};
        return {marked_.begin(), marked_.end()};
    }
    void revealBlock() {
        if (const Rect r = entries_.rowRect(action_, block_); !r.empty()) middle_.scrollTo(r);
    }
    bool offered(const trig::BlockInfo& b) const {
        // (OPT-03: what Warcraft II has no match for shows only in a map that asks for it, in the Settings tab)
        return !b.feature || td_.hasFeature(b.feature);
    }
    // "Add condition..." and "Add action...": a list to search, under the row. What is selected goes at the end.
    void addBlock(bool action) {
        trig::Trigger* t = trigger();
        if (!t) return app().status(pfe::tr(L"Select a trigger first"), 1);
        if (!room(action, 1)) return;
        std::vector<PickItem> items;
        std::vector<std::string> types;
        for (const trig::BlockInfo& b : trig::blocks())
            if (b.action == action && offered(b)) items.push_back({pfe::tr(b.name), pfe::tr(b.group), pfe::tr(b.help), -1}), types.push_back(b.type);
        middle_.scrollTo(entries_.addRect(action));
        const int i = pickOne(entries_, entries_.addRect(action), action ? pfe::tr(L"Search actions") : pfe::tr(L"Search conditions"), std::move(items));
        if (i >= 0) insertBlocks(action, {trig::makeBlock(td_, types[size_t(i)])}, action ? "Add action" : "Add condition", int(listOf(*t, action).size()));
        entries_.focus();
    }
    // Q: every condition and action in one list, and what is selected goes after the selected one.
    void quickAdd() {
        if (!trigger()) return app().status(pfe::tr(L"Select a trigger first"), 1);
        std::vector<PickItem> items;
        std::vector<const trig::BlockInfo*> all;
        for (const trig::BlockInfo& b : trig::blocks())
            if (offered(b)) items.push_back({pfe::tr(b.name), b.action ? pfe::tr(L"Actions") : pfe::tr(L"Conditions"), pfe::tr(b.help), -1}), all.push_back(&b);
        const int x = (width() - kit::px(380)) / 2;
        const int i = pickOne(*this, {x, 0, x, kit::px(60)}, pfe::tr(L"Add a condition or an action"), std::move(items));
        if (i >= 0) {
            const bool action = all[size_t(i)]->action;
            if (room(action, 1)) insertBlocks(action, {trig::makeBlock(td_, all[size_t(i)]->type)}, action ? "Add action" : "Add condition", afterSelected(action));
        }
        entries_.focus();
    }
    void blocksChanged(const char* step) {
        marked_.clear();
        commit(step);
        rebuildBlocks();
        rebuildInspector();
        revealBlock();
    }
    bool room(bool action, size_t add) {
        const size_t most = size_t(action ? trig::kMaxActions : trig::kMaxConditions);
        if (listOf(*trigger(), action).size() + add <= most) return true;
        app().status(format(action ? pfe::tr(L"Could not add it because a trigger has at most %d actions") : pfe::tr(L"Could not add it because a trigger has at most %d conditions"), int(most)), 1);
        return false;
    }
    int afterSelected(bool action) {
        if (action != action_ || block_ < 0) return int(listOf(*trigger(), action).size());
        return (marked_.empty() ? block_ : *marked_.rbegin()) + 1;
    }
    void insertBlocks(bool action, std::vector<Value> add, const char* step, int at) {
        if (!trigger() || add.empty()) return;
        std::vector<Value>& l = listOf(*trigger(), action);
        // A new trigger's Always gives way to the first condition that says more.
        if (!action && l.size() == 1 && l[0].get("type")->text == "cond.always") l.clear(), at = 0;
        if (!room(action, add.size())) return;
        at = std::clamp(at, 0, int(l.size()));
        l.insert(l.begin() + at, add.begin(), add.end());
        action_ = action, block_ = at + int(add.size()) - 1;
        blocksChanged(step);
    }
    void removeBlocks() {
        const std::vector<int> which = chosenBlocks();
        if (which.empty()) return;
        std::vector<Value>& l = listOf(*trigger(), action_);
        for (size_t k = which.size(); k-- > 0;) l.erase(l.begin() + which[k]);
        block_ = std::min(which.front(), int(l.size()) - 1);
        if (block_ < 0) selectFirst();
        blocksChanged(action_ ? "Delete action" : "Delete condition");
    }
    std::vector<Value> chosenValues() {
        std::vector<Value> out;
        for (int i : chosenBlocks()) out.push_back(listOf(*trigger(), action_)[size_t(i)]);
        return out;
    }
    void duplicateBlocks() {
        if (block()) insertBlocks(action_, chosenValues(), action_ ? "Duplicate action" : "Duplicate condition", afterSelected(action_));
    }
    void dropBlock(bool action, int from, int to) {
        if (!trigger()) return;
        std::vector<Value>& l = listOf(*trigger(), action);
        if (from < 0 || from >= int(l.size()) || to < 0 || to > int(l.size())) return;
        if (to > from) --to;
        if (to == from) return;
        Value v = std::move(l[size_t(from)]);
        l.erase(l.begin() + from);
        l.insert(l.begin() + to, std::move(v));
        action_ = action, block_ = to;
        blocksChanged(action_ ? "Move action" : "Move condition");
    }
    void moveBlock(int by) {
        if (block()) dropBlock(action_, block_, by < 0 ? block_ - 1 : block_ + 2);
    }
    // For every map open (the names are those of the map they came from: the checker says which are missing). Triggers,
    // or conditions, or actions: what was copied last.
    struct Clip {
        std::vector<trig::Trigger> triggers;
        std::vector<Value> blocks;
        bool action = false;
    };
    static Clip& clip() {
        static Clip c;
        return c;
    }
    void copyBlocks() {
        if (block()) clip() = {{}, chosenValues(), action_};
    }
    void copyTriggers() {
        if (!trigger()) return;
        clip() = {};
        for (int i : chosenTriggers()) clip().triggers.push_back(td_.triggers[size_t(i)]);
    }
    void paste() {
        if (!clip().triggers.empty()) insertTriggers(trigger() ? sel_ : int(td_.triggers.size()) - 1, clip().triggers, "Paste trigger");
        else if (trigger() && !clip().blocks.empty())
            insertBlocks(clip().action, clip().blocks, clip().action ? "Paste action" : "Paste condition", afterSelected(clip().action));
    }
    std::vector<kit::MenuItem> editMenu(bool action) {
        const bool on = block() && action_ == action;
        const int n = trigger() ? int(listOf(*trigger(), action).size()) : 0;
        return {menuItem(L"Copy", UiIcon::Copy, L"Ctrl+C", on, [this] { copyBlocks(); }),
                menuItem(L"Paste", UiIcon::Paste, L"Ctrl+V", !clip().blocks.empty() || !clip().triggers.empty(), [this] { paste(); }),
                menuItem(L"Duplicate", UiIcon::Duplicate, L"Ctrl+D", on, [this] { duplicateBlocks(); }),
                menuItem(L"Move up", UiIcon::MoveUp, L"Ctrl+Up", on && block_ > 0, [this] { moveBlock(-1); }),
                menuItem(L"Move down", UiIcon::MoveDown, L"Ctrl+Down", on && block_ + 1 < n, [this] { moveBlock(1); }),
                menuItem(L"Delete", UiIcon::Delete, L"Delete", on, [this] { removeBlocks(); })};
    }

    // ---------------------------------------------------------------- a value of a sentence

    // The rows that edit the value at `path` of the selected one: a choice, a number or a text, or a choice and the
    // number it has now (a number that can be a variable).
    struct ValueRows {
        std::optional<trig::Field> choice, typed;
        int count = 0;
    };
    ValueRows rowsAt(const std::string& path) {
        ValueRows out;
        const Value* b = block();
        if (!b || path.empty()) return out;
        for (trig::Field& f : trig::fields(td_, *b)) {
            if (f.path != path) continue;
            ++out.count;
            if (f.kind == trig::Field::Kind::Choice) out.choice = std::move(f);
            else if (f.kind != trig::Field::Kind::Check) out.typed = std::move(f);
        }
        return out;
    }
    void setValue(const trig::Field& f, const Value& v, const std::string& typing = {}) {
        Value* now = block();
        if (!now) return;
        trig::applyField(td_, *now, f, v);
        commit(action_ ? "Change action" : "Change condition", typing);
        rebuildBlocks();
        list_.invalidate();
        // (the change can come from one of the rows, or from the wheel over a value)
        app().later([this] { rebuildInspector(); });
    }
    void openValue(bool action, int i, const std::string& path, Rect chip) {
        selectBlock(action, i);
        const ValueRows rows = rowsAt(path);
        // (several rows for one value, as a selection's filters: the column at the right has them)
        if (!rows.count || rows.count > 2 || (rows.count == 2 && !(rows.choice && rows.typed))) return;
        if (rows.typed) {
            const trig::BlockInfo* info = trig::blockInfo(block()->get("type")->text);
            Value v;
            const ValueAnswer a = askValue(*rows.typed, info ? pfe::tr(info->help) : L"", rows.choice && rows.choice->options.size() > 1, v);
            if (a == ValueAnswer::Set) setValue(*rows.typed, v);
            if (a != ValueAnswer::Variable) return entries_.focus();
        }
        if (rows.choice) pickValue(*rows.choice, rows.typed.has_value(), chip);
        entries_.focus();
    }
    void pickValue(const trig::Field& f, bool variables, Rect chip) {
        std::vector<PickItem> items;
        const int extra = f.location && !td_.locations.empty() ? 1 : 0, from = variables ? 1 : 0;
        if (extra) items.push_back({pfe::tr(L"Select on map\x2026"), {}, {}, -1});
        for (size_t k = size_t(from); k < f.options.size(); ++k) items.push_back({f.options[k].name, {}, {}, f.options[k].player});
        const int at = pickOne(entries_, chip, f.label, std::move(items), f.chosen < from ? -1 : f.chosen - from + extra);
        if (at < 0) return;
        if (at < extra) return selectOnMap(f.path);
        const int option = at - extra + from;
        if (option != f.chosen) setValue(f, f.options[size_t(option)].value);
    }
    // The wheel over a value: the next of a list (it stops at the ends), or a number up or down.
    void stepValue(bool action, int i, const std::string& path, int dir) {
        if (action != action_ || i != block_) selectBlock(action, i);
        const ValueRows rows = rowsAt(path);
        const std::string typing = "wheel" + path;
        if (rows.typed && rows.typed->kind == trig::Field::Kind::Number) {
            const int64_t n = std::clamp(rows.typed->number - dir, rows.typed->lo, rows.typed->hi);
            if (n != rows.typed->number) setValue(*rows.typed, Value::number(n), typing);
        } else if (rows.choice && rows.count == 1 && rows.choice->chosen >= 0) {
            const int to = std::clamp(rows.choice->chosen + dir, 0, int(rows.choice->options.size()) - 1);
            if (to != rows.choice->chosen) setValue(*rows.choice, rows.choice->options[size_t(to)].value, typing);
        }
    }
    void selectOnMap(const std::string& path) {
        showWorkspace(pfe::Workspace::Map);
        app().main->mapView().pickLocation([this, alive = std::weak_ptr<bool>(alive_), path, trigger = sel_, action = action_, i = block_](int id) {
            if (alive.expired()) return;
            showTriggers(kTriggersTab);
            if (trigger >= int(td_.triggers.size())) return;
            sel_ = trigger, action_ = action, block_ = i, marked_.clear();
            rebuildList();
            rebuildTrigger();
            if (const ValueRows rows = rowsAt(path); id && rows.choice && rows.choice->location) setValue(*rows.choice, Value::number(id));
            revealBlock();
            entries_.focus();
        });
    }

    void rebuildInspector() {
        std::vector<FormRow> rows;
        Value* b = block();
        if (!b) {
            inspector_.setRows({});
            return;
        }
        const std::string type = b->get("type")->text;
        const trig::BlockInfo* info = trig::blockInfo(type);
        rows.push_back(headingRow(format(action_ ? pfe::tr(L"Action %d of %d") : pfe::tr(L"Condition %d of %d"), block_ + 1, int(listOf(*trigger(), action_).size()))));
        std::vector<std::wstring> names;
        std::vector<std::string> types;
        int chosen = -1;
        for (const trig::BlockInfo& x : trig::blocks()) {
            if (x.action != action_ || !(offered(x) || type == x.type)) continue;
            if (type == x.type) chosen = int(types.size());
            names.push_back(pfe::tr(x.name)), types.push_back(x.type);
        }
        rows.push_back(choiceRow(L"Type", std::move(names), chosen, [this, types](int i) {
            Value* now = block();
            if (!now || i < 0 || i >= int(types.size())) return;
            *now = trig::changeType(td_, *now, types[size_t(i)]);
            commit(action_ ? "Change action" : "Change condition");
            rebuildBlocks();
            app().later([this] { rebuildInspector(); });
        }));
        std::vector<trig::Field> fields = trig::fields(td_, *b);
        for (size_t i = 0; i < fields.size(); ++i) {
            FormRow r;
            r.field = fields[i];
            const trig::Field f = fields[i];
            r.change = [this, f, i](const Value& v) {
                const bool typed = f.kind == trig::Field::Kind::Text || f.kind == trig::Field::Kind::Number;
                if (!typed) return setValue(f, v);
                Value* now = block();
                if (!now) return;
                trig::applyField(td_, *now, f, v);
                commit(action_ ? "Change action" : "Change condition", "field" + std::to_string(i));
                // What is typed changes no other row, and new rows would take the caret away.
                rebuildBlocks();
            };
            rows.push_back(std::move(r));
        }
        std::wstring wrong;
        const trig::Place here{sel_, action_, block_};
        if (levelAt(sel_, &here, &wrong)) rows.push_back(noteRow(wrong, true));
        rows.push_back(noteRow(info ? pfe::tr(info->help) : pfe::tr(L"This version of PUDForge does not know it. Delete it to save the map.")));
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
        paintRowGround(c, r, s.selected, s.hot);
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
            std::string goals;
            for (const std::string& o : td_.briefing->objectives) goals += (goals.empty() ? "" : "\n") + o;
            rows.push_back(textRow(L"Objectives", goals, 8 * 121, [this](const std::string& s) {
                td_.briefing->objectives.clear();
                for (size_t from = 0; from <= s.size();) {
                    const size_t end = std::min(s.find('\n', from), s.size());
                    if (end > from) td_.briefing->objectives.push_back(s.substr(from, end - from));
                    from = end + 1;
                }
                commit("Change briefing", "briefingObjectives");
            }, true));
            rows.push_back(noteRow(pfe::tr(L"One objective on each line, 8 at most")));
            if (td_.hasFeature("objectives"))
                rows.push_back(noteRow(pfe::tr(L"These are also each player's objectives at the start. The first 3 show in the top-left corner of the screen, cut at 64 characters.")));
            static const char* const kBack[] = {"human", "orc", "humanExpansion", "orcExpansion"};
            const int now = int(std::find(std::begin(kBack), std::end(kBack), td_.briefing->background) - std::begin(kBack));
            rows.push_back(choiceRow(L"Background", {pfe::tr(L"Human"), pfe::tr(L"Orc"), pfe::tr(L"Human expansion"), pfe::tr(L"Orc expansion")}, now < 4 ? now : -1, [this](int i) {
                td_.briefing->background = kBack[std::clamp(i, 0, 3)];
                commit("Change briefing");
            }));
            // (a song set while the feature is off stays in sight: the check says what is wrong)
            if (td_.hasFeature("music") || !td_.briefing->music.empty()) {
                std::vector<std::wstring> names{pfe::tr(L"(default)")};
                int song = td_.briefing->music.empty() ? 0 : -1;
                for (const trig::Song& s : trig::songs()) {
                    if (td_.briefing->music == s.id) song = int(names.size());
                    names.push_back(pfe::tr(s.name));
                }
                rows.push_back(choiceRow(L"Music", std::move(names), song, [this](int i) {
                    const std::vector<trig::Song>& all = trig::songs();
                    td_.briefing->music = i >= 1 && size_t(i) <= all.size() ? all[size_t(i) - 1].id : "";
                    commit("Change briefing");
                }));
                rows.push_back(noteRow(pfe::tr(L"Default: the war room song for the background.")));
            }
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
    std::set<int> marked_;  // the rows selected with it (empty: only it)
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
    int chosen_[2] = {0, 0};  // Locations, Variables
    std::vector<int> visible_;
    std::vector<Issue> issues_;
    int issue_ = 0;
    std::string shownIssue_;

    kit::TextField search_;
    kit::Dropdown filter_, players_;
    AddRow addTrigger_{pfe::tr(L"Add trigger"), L"T", pfe::tr(L"Add a trigger after the selected one (T)")};
    TriggerList list_;
    kit::ListView names_;
    kit::IconButton remove_, addName_, removeName_;
    kit::ScrollView middle_, side_, namedSide_, settingsSide_;
    EntriesView entries_;
    FormView intro_, inspector_, namedForm_, settings_;
    kit::Label title_, strip_;
    kit::Link name_, comment_;
    kit::Button showIssue_;
};

}  // namespace

std::unique_ptr<TriggersView> makeTriggersView(Document& d) { return std::make_unique<TriggersPane>(d); }

}  // namespace pfapp

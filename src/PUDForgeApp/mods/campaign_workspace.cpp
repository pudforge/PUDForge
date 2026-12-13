// The Campaign workspace (docs/MOD_PROJECTS.md 3.10; RuneFoundry's Campaign tab): every campaign mission at the left;
// at the right the one picked — its name, objectives and briefing text (the language file), its briefing recordings,
// its map, the game's own victory rule or the mod's own rules, and Reset Mission. A change is written when it is made
// (a text when its field is left), as the Files workspace does: files as steps of the project's history, the rules in
// the .w2proj.

#include <algorithm>
#include <cstdlib>
#include <fstream>

#include "app_commands.h"
#include "button.h"
#include "dialogs.h"
#include "dropdown.h"
#include "label.h"
#include "list_view.h"
#include "main_window.h"
#include "mods/mission_reset.h"
#include "mods/project_data.h"
#include "mods/project_tab.h"
#include "mods/rules_editor.h"
#include "mods/scenario_engine.h"
#include "scroll_view.h"
#include "text.h"
#include "text_field.h"
#include "theme.h"
#include "ui_text.h"

namespace pfapp {
namespace fs = std::filesystem;
namespace mods = pfe::mods;
namespace kit = ui::kit;
using draw::Rect;

namespace {

std::wstring trText(const std::string& english) {
    const std::wstring en = widen(english);
    return pfe::tr(en.c_str());
}

constexpr int kListW = 260, kLabelW = 130, kRowH = 34;

struct Mission {
    int campaign = 0, number = 0, slot = 0;
    std::string id;  // "human03": the scenario a launch opens
};

std::vector<Mission> allMissions() {
    std::vector<Mission> out;
    for (int c = 0; c < pf_w2r_campaign_count(); ++c)
        for (int m = 1; m <= pf_w2r_campaign_mission_count(c); ++m) {
            char id[32];
            std::snprintf(id, sizeof id, "%s%02d", pf_w2r_campaign_id(c), m);
            out.push_back({c, m, pf_w2r_mission_exe_slot(c, m), id});
        }
    return out;
}

std::string missionKey(int c, int m, int which) {
    char key[96] = {};
    pf_w2r_mission_key(c, m, which, key, sizeof key);
    return key;
}

struct Strings {
    pf_game_strings* s = nullptr;
    ~Strings() { pf_game_strings_free(s); }
    void reset(pf_game_strings* n) {
        pf_game_strings_free(s);
        s = n;
    }
    std::string get(const std::string& key) const {
        const char* v = s ? pf_game_strings_get(s, key.c_str()) : nullptr;
        return v ? v : "";
    }
};

pf_game_strings* parseStrings(const std::string& bytes) {
    pf_status st = PF_OK;
    return bytes.empty() ? nullptr : pf_game_strings_open_memory(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), &st);
}

class CampaignWorkspace : public WorkspacePage {
public:
    explicit CampaignWorkspace(Document& d) : doc_(d), missions_(allMissions()) {
        list_.label = [this](int i) { return rowLabel(i); };
        list_.setCount(int(missions_.size()));
        list_.setTip(pfe::tr(L"The campaign's missions: pick one to change"));
        list_.onSelect = [this] { app().later([this] { show(list_.cursor()); }); };
        add(list_, {});
        add(scroll_, {});
        scroll_.setContent(&page_);

        heading_.setTone(kit::LabelTone::Normal);
        page_.add(heading_, {});
        where_.setTone(kit::LabelTone::Dim);
        where_.setPath(true);
        page_.add(where_, {});

        editMap_.setText(pfe::tr(L"Edit Map"));
        editMap_.setTip(pfe::tr(L"Open the mission's map in a map tab: the game's copy is put in the project first"));
        editMap_.onClick = [this] { app().later([this] { editMap(); }); };
        test_.setText(pfe::tr(L"Test This Mission"));
        test_.setTone(kit::Tone::Primary);
        test_.setTip(commandTip("project.test"));
        test_.onClick = [] { app().later([] { app().run("project.test"); }); };
        reset_.setText(pfe::tr(L"Reset Mission..."));
        reset_.setTip(pfe::tr(L"Put the mission back to the game's own: its map, recordings, text and rule"));
        reset_.onClick = [this] { app().later([this] { resetMission(); }); };
        for (kit::Button* b : {&editMap_, &test_, &reset_}) page_.add(*b, {});

        const auto textField = [this](kit::TextField& f, bool multi, const wchar_t* tip) {
            f.setMultiline(multi);
            f.setWrap(multi);
            f.setTip(pfe::tr(tip));
            f.onFocusLost = [this] { writeText(); };
            page_.add(f, {});
        };
        textField(name_, false, L"The mission's name on the mission list and the briefing");
        textField(objectives_, true, L"The objectives the briefing lists");

        std::vector<kit::DropdownItem> rules{{pfe::tr(L"The game's own")}};
        for (int i = 0; i < pf_w2r_objective_rule_count(); ++i) {
            pf_w2r_objective_rule r{};
            if (pf_w2r_objective_rule_at(i, &r) != PF_OK) continue;
            char text[256] = {};
            pf_w2r_objective_describe(r.id, text, sizeof text);
            rules.push_back({trText(text)});
            ruleIds_.push_back(r.id);
        }
        objective_.setItems(rules);
        objective_.searchable = true;
        objective_.setTip(pfe::tr(L"How the game decides the mission when the mod has no rules of its own for it"));
        objective_.onChange = [this](int v) { setObjective(v); };
        page_.add(objective_, {});
        target_.setTip(pfe::tr(L"The count a counting rule waits for; empty: the game's"));
        target_.setPlaceholder(pfe::tr(L"The game's"));
        target_.onFocusLost = [this] { setTarget(); };
        target_.onEnter = [this] { setTarget(); };
        page_.add(target_, {});
        ruleNote_.setWrap(true);
        ruleNote_.setTone(kit::LabelTone::Dim);
        page_.add(ruleNote_, {});

        rules_.onChange = [this] { rulesChanged(); };
        page_.add(rules_, {});

        loadStrings();
        int first = 0;
        // (a snapshot case picks its mission: "human05")
        if (const char* at = app().settingsOff ? std::getenv("PUDFORGE_CAMPAIGN_SELECT") : nullptr)
            for (size_t k = 0; k < missions_.size(); ++k)
                if (missions_[k].id == at) first = int(k);
        list_.selectOnly(first);
        show(first);
    }

    // (every change is written when it is made)
    bool edited() const override { return false; }
    void apply() override { writeText(); }
    void revert() override { show(current_); }
    std::wstring applyTip() const override { return pfe::tr(L"Write the mission's text to the project"); }
    void focusFirst() override {
        if (host()) host()->focus(list_);
    }

    void resized() override { place(); }

    void paint(draw::Canvas& c) override {
        const kit::Theme& t = kit::theme();
        c.fill({kit::px(kListW), 0, kit::px(kListW) + 1, height()}, t.border);
        // (the right side's labels: painted on the page through its own paint would need a class; drawn here instead)
    }

private:
    mods::ModProject& project() { return doc_.project->project; }
    mods::GameFiles files() const {
        const fs::path root = remasteredRoot();
        return {root.empty() ? fs::path() : mods::gameDataFolder(root), modVault()};
    }
    std::string languagePath() const {
        const std::string chosen = app().text("Mods/CampaignLocale");
        return chosen.empty() ? std::string("Strings/enUS.json") : chosen;
    }
    const Mission& mission() const { return missions_[size_t(current_)]; }

    std::wstring rowLabel(int i) const {
        const Mission& m = missions_[size_t(i)];
        const std::string name = text_.get(missionKey(m.campaign, m.number, PF_W2R_KEY_NAME));
        std::wstring l = widen(mods::slotName(m.slot));
        if (!name.empty()) l += L" · " + widen(name);
        if (doc_.project->project.scenarioFor(m.slot) || doc_.project->project.objectiveFor(m.slot)) l += L" · " + std::wstring(pfe::tr(L"rule"));
        return l;
    }

    void loadStrings() {
        std::string mine, stock;
        mods::readProjectOrStock(project(), files(), languagePath(), mine);
        files().readStock(languagePath(), stock);
        text_.reset(parseStrings(mine));
        stock_.reset(parseStrings(stock));
    }

    // The game's own objective for a slot, from its executable; -1 when it cannot be read.
    int stockObjective(int slot) {
        if (stockObjectives_.empty()) {
            stockObjectives_.assign(PF_W2R_EXE_SLOTS, 0xFFFF);
            const fs::path root = remasteredRoot();
            std::ifstream in(root / "x86" / "Warcraft II.exe", std::ios::binary);
            const std::vector<uint8_t> exe((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            char error[128];
            if (exe.empty() || pf_w2r_exe_objectives(exe.data(), exe.size(), stockObjectives_.data(), error, sizeof error) != PF_OK)
                stockObjectives_.assign(PF_W2R_EXE_SLOTS, 0xFFFF);
        }
        return slot >= 0 && slot < int(stockObjectives_.size()) && stockObjectives_[size_t(slot)] != 0xFFFF ? stockObjectives_[size_t(slot)] : -1;
    }

    void show(int i) {
        if (i < 0 || i >= int(missions_.size())) return;
        writeText();
        current_ = i;
        const Mission& m = mission();
        doc_.project->testScenario = m.id;
        heading_.setText(widen(mods::slotName(m.slot)) + L" · " + widen(m.id));
        char map[260] = {};
        pf_w2r_mission_map_path(m.campaign, m.number, map, sizeof map);
        mapPath_ = map;
        where_.setText(widen(mapPath_) + L"  ·  " + (project().hasOverride(mapPath_) ? pfe::tr(L"the project's copy") : pfe::tr(L"the game's")));
        name_.setText(widen(text_.get(missionKey(m.campaign, m.number, PF_W2R_KEY_NAME))));
        objectives_.setText(widen(text_.get(missionKey(m.campaign, m.number, PF_W2R_KEY_OBJECTIVES))));
        shownName_ = name_.text(), shownObjectives_ = objectives_.text();
        // The briefing pages: their text and recordings.
        for (auto& p : pages_) page_.remove(*p.text), page_.remove(*p.sound), page_.remove(*p.replace);
        pages_.clear();
        int pageNumbers[16];
        const auto has = [](const char* key, void* ctx) { return pf_game_strings_get(static_cast<pf_game_strings*>(ctx), key) != nullptr ? 1 : 0; };
        const int n = pf_w2r_mission_pages(m.campaign, m.number, stock_.s ? +has : nullptr, stock_.s, pageNumbers, 16);
        for (int k = 0; k < std::min(n, 16); ++k) {
            Page p;
            p.number = pageNumbers[k];
            char key[96] = {}, speech[260] = {};
            pf_w2r_mission_page_key(m.campaign, m.number, p.number, key, sizeof key);
            pf_w2r_mission_speech_path(m.campaign, m.number, p.number, speech, sizeof speech);
            p.key = key, p.speech = speech;
            p.text = std::make_unique<kit::TextField>();
            p.text->setMultiline(true), p.text->setWrap(true);
            p.text->setText(widen(text_.get(p.key)));
            p.text->setTip(format(pfe::tr(L"Briefing page %d"), p.number));
            p.text->onFocusLost = [this] { writeText(); };
            p.shown = p.text->text();
            p.sound = std::make_unique<kit::Label>();
            p.sound->setTone(kit::LabelTone::Dim);
            p.sound->setText(widen(p.speech) + L"  ·  " + (project().hasOverride(p.speech) ? pfe::tr(L"the project's") : pfe::tr(L"the game's")));
            const std::string speechPath = p.speech;
            p.replace = std::make_unique<kit::Button>(pfe::tr(L"Replace..."), kit::Tone::Normal, [this, speechPath] {
                app().later([this, speechPath] { replaceSpeech(speechPath); });
            });
            p.replace->setTip(pfe::tr(L"Use a recording of your own for this page (WAV)"));
            page_.add(*p.text, {}), page_.add(*p.sound, {}), page_.add(*p.replace, {});
            pages_.push_back(std::move(p));
        }
        // The rule: the game's own, chosen, or the mod's own rules.
        const std::optional<int> obj = project().objectiveFor(m.slot);
        int value = 0;
        if (obj)
            for (size_t k = 0; k < ruleIds_.size(); ++k)
                if (ruleIds_[k] == *obj) value = int(k) + 1;
        objective_.setValue(value);
        std::vector<kit::DropdownItem> items = objective_.items();
        char stock[256] = {};
        const int own = stockObjective(m.slot);
        if (own >= 0) pf_w2r_objective_describe(own, stock, sizeof stock);
        items[0].label = own >= 0 ? format(pfe::tr(L"The game's own: %ls"), trText(stock).c_str()) : std::wstring(pfe::tr(L"The game's own"));
        objective_.setItems(items);
        const std::optional<int> threshold = project().thresholdFor(m.slot);
        target_.setText(threshold ? std::to_wstring(*threshold) : L"");
        const mods::ScenarioRules* rules = project().scenarioFor(m.slot);
        rules_.setRules(rules ? *rules : mods::ScenarioRules{});
        // The map the rules are checked against: as the mod will ship it.
        std::string bytes;
        mods::readProjectOrStock(project(), files(), mapPath_, bytes);
        auto facts = std::make_shared<mods::MapFacts>();
        rules_.setMap(!bytes.empty() && mods::mapFactsOf(std::vector<uint8_t>(bytes.begin(), bytes.end()), *facts) ? facts : nullptr);
        noteRule();
        place();
        invalidate();
    }

    void noteRule() {
        const mods::ScenarioRules* rules = project().scenarioFor(mission().slot);
        ruleNote_.setText(rules && !rules->isEmpty() ? pfe::tr(L"The mod's own rules below decide this mission: the game's rule is set aside while they run.")
                                                     : pfe::tr(L"Rules of your own below replace the game's rule. They need the game's exact build and the "
                                                               L"player's permission when the mod is played."));
    }

    // The text fields into the language file, when they changed.
    void writeText() {
        if (current_ < 0 || !text_.s) return;
        const Mission& m = mission();
        std::vector<std::pair<std::string, std::wstring>> changes;
        if (name_.text() != shownName_) changes.push_back({missionKey(m.campaign, m.number, PF_W2R_KEY_NAME), name_.text()});
        if (objectives_.text() != shownObjectives_) changes.push_back({missionKey(m.campaign, m.number, PF_W2R_KEY_OBJECTIVES), objectives_.text()});
        for (Page& p : pages_)
            if (p.text->text() != p.shown) changes.push_back({p.key, p.text->text()}), p.shown = p.text->text();
        shownName_ = name_.text(), shownObjectives_ = objectives_.text();
        if (changes.empty()) return;
        for (const auto& [key, value] : changes) pf_game_strings_set(text_.s, key.c_str(), narrow(value).c_str());
        size_t len = 0;
        uint8_t* bytes = pf_game_strings_bytes(text_.s, &len);
        const std::string out(reinterpret_cast<const char*>(bytes), len);
        pf_buffer_free(bytes);
        writeFile(format(L"Change %ls's text", widen(mods::slotName(m.slot)).c_str()), languagePath(), [&](std::string& error) {
            bool kept = false;
            return mods::writeOrDropOverride(project(), files(), languagePath(), out, kept, error);
        });
        list_.invalidate();
        app().status(format(pfe::tr(L"Wrote the text of %ls"), widen(mods::slotName(m.slot)).c_str()));
    }

    // A change to files of the project, as a step of its history.
    bool writeFile(const std::wstring& name, const std::string& path, const std::function<bool(std::string&)>& run) {
        ProjectTab& t = *doc_.project;
        std::string error;
        const bool ok = t.history ? t.history->record(t.project, narrow(name), {path}, [&] { return run(error); }) : run(error);
        if (!ok && !error.empty()) {
            app().status(format(pfe::tr(L"Could not change %ls: %ls"), widen(path).c_str(), trText(error).c_str()), 2);
            return false;
        }
        if (app().main) app().main->invalidate();
        return true;
    }

    bool saveProject() {
        std::string error;
        if (project().save(error)) return true;
        message(pfe::tr(L"Campaign"), format(pfe::tr(L"Could not write %ls.\n\n%ls"), widen(utf8Of(project().projectPath)).c_str(), trText(error).c_str()), true);
        return false;
    }

    void setObjective(int v) {
        const Mission& m = mission();
        project().setObjective(m.slot, v <= 0 ? std::nullopt : std::optional<int>(ruleIds_[size_t(v - 1)]));
        if (saveProject()) app().status(format(pfe::tr(L"Set the rule of %ls"), widen(mods::slotName(m.slot)).c_str()));
        list_.invalidate();
    }

    void setTarget() {
        const Mission& m = mission();
        const std::wstring t = target_.text();
        std::optional<int> value;
        if (!t.empty()) {
            try {
                value = std::stoi(t);
            } catch (...) {
                return app().status(pfe::tr(L"Did not set the target: type a whole number"), 1);
            }
        }
        if (project().thresholdFor(m.slot) == value) return;
        project().setThreshold(m.slot, value);
        if (saveProject()) app().status(format(pfe::tr(L"Set the target of %ls"), widen(mods::slotName(m.slot)).c_str()));
    }

    void rulesChanged() {
        const Mission& m = mission();
        const mods::ScenarioRules& r = rules_.rules();
        project().setScenario(m.slot, r.isEmpty() ? nullptr : &r);
        saveProject();
        noteRule();
        list_.invalidate();
        app().later([this] { place(); });
    }

    void editMap() {
        const fs::path root = remasteredRoot();
        std::string error;
        // Copy on write: the game's copy goes in the project the first time, so the tab edits the project's.
        if (!project().hasOverride(mapPath_) &&
            !writeFile(format(L"Copy %ls", widen(mapPath_).c_str()), mapPath_, [&](std::string& e) { return project().seedFromGame(mapPath_, root, modVault(), e); }))
            return;
        fs::path full;
        if (!project().resolveContentPath(mapPath_, full, error)) return message(pfe::tr(L"Edit Map"), trText(error), true);
        app().openPath(utf8Of(full));
    }

    void replaceSpeech(const std::string& path) {
        static const std::vector<FileFilter> filters = {{"WAV recordings (*.wav)", "wav;WAV"}, {"All files", "*"}};
        const std::string file = openFileDialog(filters);
        if (file.empty()) return;
        if (writeFile(format(L"Replace %ls", widen(path).c_str()), path, [&](std::string& e) { return project().importOverride(path, pathOf(file), e); }))
            app().status(format(pfe::tr(L"Replaced %ls"), widen(path).c_str()));
        show(current_);
    }

    void resetMission() {
        writeText();
        const Mission& m = mission();
        std::string bytes;
        bool own = false;
        mods::readProjectOrStock(project(), files(), mapPath_, bytes, own);
        const std::vector<uint8_t> map(bytes.begin(), bytes.end());
        const mods::MissionResetPlan plan = mods::prepareMissionReset(project(), m.campaign, m.number, text_.s, stock_.s, own ? &map : nullptr);
        if (plan.empty()) return app().status(format(pfe::tr(L"Found nothing to reset in %ls"), widen(mods::slotName(m.slot)).c_str()));
        if (!confirm(pfe::tr(L"Reset Mission"),
                     format(pfe::tr(L"Put %ls back to the game's own?\n\nThis removes %ls. Undo brings the files back; the rule does not come back with it."),
                            widen(mods::slotName(m.slot)).c_str(), trText(plan.describe()).c_str()),
                     pfe::tr(L"&Reset")))
            return;
        std::vector<std::string> paths = plan.files;
        if (!plan.textKeys.empty()) paths.push_back(languagePath());
        ProjectTab& t = *doc_.project;
        std::string error;
        const auto run = [&] {
            if (!plan.files.empty() || plan.scenarioRule) mods::applyMissionReset(project(), m.campaign, m.number, plan, nullptr, nullptr, error);
            if (!error.empty()) return false;
            if (plan.textKeys.empty()) return true;
            mods::MissionResetPlan textOnly;
            textOnly.textKeys = plan.textKeys;
            mods::applyMissionReset(project(), m.campaign, m.number, textOnly, text_.s, stock_.s, error);
            size_t len = 0;
            uint8_t* out = pf_game_strings_bytes(text_.s, &len);
            const std::string written(reinterpret_cast<const char*>(out), len);
            pf_buffer_free(out);
            bool kept = false;
            return mods::writeOrDropOverride(project(), files(), languagePath(), written, kept, error);
        };
        if (!(t.history ? t.history->record(t.project, "Reset " + mods::slotName(m.slot), paths, run) : run()) && !error.empty())
            return message(pfe::tr(L"Reset Mission"), trText(error), true);
        saveProject();
        app().status(format(pfe::tr(L"Reset %ls to the game's own"), widen(mods::slotName(m.slot)).c_str()));
        loadStrings();
        show(current_);
    }

    void place() {
        const int W = width(), H = height(), lw = kit::px(kListW);
        list_.setFrame({0, 0, lw, H});
        scroll_.setFrame({lw + 1, 0, W, H});
        const int pw = std::max(kit::px(480), scroll_.viewportWidth() > 0 ? scroll_.viewportWidth() : W - lw - 1);
        const int pad = kit::px(16), x = pad + kit::px(kLabelW), right = pw - pad, rh = kit::px(kRowH), fh = kit::px(kit::kFieldH);
        const int bh = kit::px(kit::kButtonH);
        int y = pad;
        heading_.setFrame({pad, y, right, y + rh});
        y += rh;
        where_.setFrame({pad, y, right, y + kit::px(22)});
        y += kit::px(28);
        int bx = pad;
        for (kit::Button* b : {&editMap_, &test_, &reset_}) {
            const int bw = kit::px(b == &test_ ? 150 : 120);
            b->setFrame({bx, y, bx + bw, y + bh});
            bx += bw + kit::px(kit::kButtonGap);
        }
        y += bh + kit::px(16);
        labelsY_.clear();
        const auto row = [&](draw::View& v, int h, const wchar_t* label) {
            labelsY_.push_back({y, label});
            v.setFrame({x, y + (h == fh ? (rh - fh) / 2 : 0), right, y + (h == fh ? (rh - fh) / 2 + fh : h)});
            y += std::max(h, rh) + kit::px(4);
        };
        row(name_, fh, L"Name");
        row(objectives_, kit::px(72), L"Objectives");
        for (Page& p : pages_) {
            row(*p.text, kit::px(96), L"Briefing");
            const int rw = kit::px(110);
            p.sound->setFrame({x, y, right - rw - kit::px(8), y + rh});
            p.replace->setFrame({right - rw, y + (rh - bh) / 2, right, y + (rh - bh) / 2 + bh});
            y += rh + kit::px(8);
        }
        y += kit::px(8);
        row(objective_, fh, L"Game's rule");
        row(target_, fh, L"Target");
        ruleNote_.setFrame({x, y, right, y + kit::px(40)});
        y += kit::px(48);
        rules_.setFrame({pad, y, right, y + std::max(kit::px(100), rules_.neededHeight())});
        rules_.resized();
        rules_.setFrame({pad, y, right, y + rules_.neededHeight()});
        y += rules_.neededHeight() + pad;
        page_.setFrame({0, page_.frame().top, pw, page_.frame().top + y});
        page_.labels = labelsY_;
        page_.labelX = pad;
        scroll_.refresh();
    }

    // The right side, one mission as tall as it needs (the scroll view moves it): it paints the labels of its rows.
    struct Page_ : draw::View {
        std::vector<std::pair<int, const wchar_t*>> labels;
        int labelX = 0;
        void paint(draw::Canvas& c) override {
            const kit::Theme& t = kit::theme();
            for (const auto& [y, label] : labels)
                c.text({labelX, y, labelX + kit::px(kLabelW) - kit::px(8), y + kit::px(kRowH)}, pfe::tr(label), t.dim, draw::kMiddle | draw::kEllipsis);
        }
    };

    struct Page {
        int number = 0;
        std::string key, speech;
        std::wstring shown;
        std::unique_ptr<kit::TextField> text;
        std::unique_ptr<kit::Label> sound;
        std::unique_ptr<kit::Button> replace;
    };

    Document& doc_;
    std::vector<Mission> missions_;
    int current_ = -1;
    Strings text_, stock_;
    std::vector<uint16_t> stockObjectives_;
    std::vector<int> ruleIds_;
    std::string mapPath_;
    std::wstring shownName_, shownObjectives_;
    std::vector<std::pair<int, const wchar_t*>> labelsY_;
    kit::ListView list_;
    kit::ScrollView scroll_;
    Page_ page_;
    kit::Label heading_, where_, ruleNote_;
    kit::Button editMap_, test_, reset_;
    kit::TextField name_, objectives_, target_;
    kit::Dropdown objective_;
    std::vector<Page> pages_;
    RulesEditor rules_;
};

}  // namespace

std::unique_ptr<WorkspacePage> makeCampaignWorkspace(Document& d) { return std::make_unique<CampaignWorkspace>(d); }

}  // namespace pfapp

// The Campaign workspace (docs/MOD_PROJECTS.md 3.10; RuneFoundry's Campaign tab): the four campaigns at the left, each
// a row of its own above its missions. A mission shows its name, objectives and briefing text (the language file), a
// preview of the briefing over its act's splash, its briefing recordings, its map, the game's own victory rule or the
// mod's own rules, and Reset Mission. A campaign shows how much of it the mod replaces, the picture the campaign
// chooser shows, each act with its name, its missions and its three pictures (the card on the mission list, the title
// card, the briefing splash), and the closing screen's pages. A change is written when it is made (a text when its field
// is left), as the Files workspace does: files as steps of the project's history, the rules in the .w2proj.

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
#include "mods/campaign_art.h"
#include "mods/mission_reset.h"
#include "mods/mod_workspaces.h"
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

constexpr int kListW = 260, kLabelW = 130, kRowH = 34, kThumbW = 240, kSlotW = 220, kThumbH = 124;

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

// A row of the list: a campaign (mission -1), or one of its missions (an index into the missions).
struct Entry {
    int campaign = 0, mission = -1;
};

std::string missionKey(int c, int m, int which) {
    char key[96] = {};
    pf_w2r_mission_key(c, m, which, key, sizeof key);
    return key;
}

// "Human · Tides of Darkness"
std::wstring campaignName(int c) {
    return trText(pf_w2r_campaign_title(c) ? pf_w2r_campaign_title(c) : "") + L" · " + trText(pf_w2r_campaign_collection(c) ? pf_w2r_campaign_collection(c) : "");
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

// A text field bound to a key of the language file: written when it is left.
struct TextBind {
    std::string key;
    kit::TextField* field = nullptr;
    std::wstring shown;
};

// A briefing page or a closing screen's page: its text and its recording.
struct Page {
    int number = 0;
    std::string key, speech;
    std::unique_ptr<kit::TextField> text;
    std::unique_ptr<kit::Label> sound;
    std::unique_ptr<kit::Button> replace;
};

// One picture of the campaign page: where it is painted, and the buttons under it.
struct SlotUi {
    mods::CampaignArtSlot slot;
    mods::SlotView view;
    draw::Bitmap thumb, pairThumb;
    Rect box;  // the thumbnail's box (the page's coordinates)
    int textTop = 0;
    std::unique_ptr<kit::Button> replace, reset;
};

struct ActUi {
    mods::CampaignArtRow row;
    std::wstring coverage;
    Rect card;
    std::unique_ptr<kit::TextField> name;
    std::unique_ptr<kit::Button> resetAll;
    std::vector<size_t> slots;  // into slots_
};

class CampaignWorkspace : public WorkspacePage {
public:
    explicit CampaignWorkspace(Document& d) : doc_(d), missions_(allMissions()) {
        for (int c = 0, k = 0; c < pf_w2r_campaign_count(); ++c) {
            entries_.push_back({c, -1});
            for (int m = 1; m <= pf_w2r_campaign_mission_count(c); ++m) entries_.push_back({c, k++});
        }
        list_.label = [this](int i) { return rowLabel(i); };
        list_.paintRow = [this](draw::Canvas& c, int i, Rect r, kit::RowState s) { paintRow(c, i, r, s); };
        list_.setCount(int(entries_.size()));
        list_.setTip(pfe::tr(L"The campaigns and their missions: select one to change"));
        list_.onSelect = [this] { app().later([this] { show(list_.cursor()); }); };
        add(list_, {});
        add(scroll_, {});
        scroll_.setContent(&page_);

        heading_.setTone(kit::LabelTone::Normal);
        page_.add(heading_, {});
        where_.setTone(kit::LabelTone::Dim);
        where_.setPath(true);
        page_.add(where_, {});

        editMap_.setText(pfe::tr(L"Edit map"));
        editMap_.setTip(pfe::tr(L"Show the mission's map in the Map workspace: the game's copy goes in the project when it is first saved"));
        editMap_.onClick = [this] { app().later([this] { editMap(); }); };
        test_.setText(pfe::tr(L"Test this mission"));
        test_.setTone(kit::Tone::Primary);
        test_.setTip(commandTip("project.test"));
        test_.onClick = [] { app().later([] { app().run("project.test"); }); };
        reset_.setText(pfe::tr(L"Reset mission\x2026"));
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
        target_.setTip(pfe::tr(L"The count a counting rule waits for, or empty for the game's"));
        target_.setPlaceholder(pfe::tr(L"The game's"));
        target_.onFocusLost = [this] { setTarget(); };
        target_.onEnter = [this] { setTarget(); };
        page_.add(target_, {});
        ruleNote_.setWrap(true);
        ruleNote_.setTone(kit::LabelTone::Dim);
        page_.add(ruleNote_, {});

        rules_.onChange = [this] { rulesChanged(); };
        page_.add(rules_, {});

        // The campaign page's own lines.
        for (kit::Label* l : {&subtitle_, &coverage_, &artNote_, &epilogueNote_}) {
            l->setWrap(true);
            l->setTone(kit::LabelTone::Dim);
            campaignPage_.add(*l, {});
        }
        campaignHeading_.setFont(draw::FontDesc{draw::Face::Ui, kit::px(15), true});
        campaignPage_.add(campaignHeading_, {});
        epilogueHeading_.setFont(draw::FontDesc{draw::Face::Ui, kit::px(15), true});
        epilogueHeading_.setText(pfe::tr(L"Closing screen"));
        campaignPage_.add(epilogueHeading_, {});
        campaignPage_.owner = this;
        page_.owner = this;

        loadStrings();
        int first = 1;
        // (a snapshot case picks its row: "human05", or a campaign: "human")
        if (const char* at = app().settingsOff ? std::getenv("PUDFORGE_CAMPAIGN_SELECT") : nullptr)
            for (size_t k = 0; k < entries_.size(); ++k)
                if (entryId(entries_[k]) == at) first = int(k);
        list_.selectOnly(first);
        seen_ = doc_.project->revision;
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
        // An undo or another workspace changed the files: read them again.
        if (doc_.project->revision != seen_) {
            seen_ = doc_.project->revision;
            app().later([this] {
                loadStrings();
                forgetArt();
                show(current_);
            });
        }
    }

private:
    mods::ModProject& project() { return doc_.project->project; }
    mods::GameFiles files() const { return projectGameFiles(); }
    std::string languagePath() const {
        const std::string chosen = app().text("Mods/CampaignLocale");
        return chosen.empty() ? std::string("Strings/enUS.json") : chosen;
    }
    bool onMission() const { return current_ >= 0 && entries_[size_t(current_)].mission >= 0; }
    const Mission& mission() const { return missions_[size_t(entries_[size_t(current_)].mission)]; }
    int campaignIndex() const { return current_ >= 0 ? entries_[size_t(current_)].campaign : 0; }
    std::string entryId(const Entry& e) const { return e.mission >= 0 ? missions_[size_t(e.mission)].id : pf_w2r_campaign_id(e.campaign); }

    std::wstring rowLabel(int i) const {
        const Entry& e = entries_[size_t(i)];
        if (e.mission < 0) return campaignName(e.campaign);
        const Mission& m = missions_[size_t(e.mission)];
        const std::string name = text_.get(missionKey(m.campaign, m.number, PF_W2R_KEY_NAME));
        std::wstring l = widen(mods::slotName(m.slot));
        if (!name.empty()) l += L" · " + widen(name);
        if (doc_.project->project.scenarioFor(m.slot) || doc_.project->project.objectiveFor(m.slot)) l += L" · " + std::wstring(pfe::tr(L"rule"));
        return l;
    }

    // A campaign reads as the heading it was in RuneFoundry, and is a row like any other: one selection decides what the
    // right side shows.
    void paintRow(draw::Canvas& c, int i, Rect r, kit::RowState s) {
        const kit::Theme& t = kit::theme();
        if (s.selected) c.roundBox({r.left + 2, r.top + 1, r.right - 2, r.bottom - 1}, t.sel, t.sel, float(kit::px(6)));
        else if (s.hot) c.roundBox({r.left + 2, r.top + 1, r.right - 2, r.bottom - 1}, t.rowHot, t.rowHot, float(kit::px(6)));
        const bool head = entries_[size_t(i)].mission < 0;
        const draw::Font was = head ? c.setFont(c.font(draw::FontDesc{draw::Face::Ui, kit::px(13), true})) : draw::Font{};
        c.text({r.left + kit::px(head ? 8 : 20), r.top, r.right - kit::px(8), r.bottom}, rowLabel(i), head ? t.accent : t.text,
               draw::kMiddle | draw::kEllipsis);
        if (head) c.setFont(was);
        if (s.focused) c.frame(r, t.accent);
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
        if (i < 0 || i >= int(entries_.size())) return;
        writeText();
        current_ = i;
        binds_.clear();
        if (onMission()) {
            scroll_.setContent(&page_);
            showMission();
        } else {
            scroll_.setContent(&campaignPage_);
            showCampaign();
        }
        place();
        invalidate();
    }

    // A briefing page's widgets, made for a key and a recording.
    Page makePage(draw::View& parent, int number, const std::string& key, const std::string& speech, const std::wstring& tip) {
        Page p;
        p.number = number;
        p.key = key, p.speech = speech;
        p.text = std::make_unique<kit::TextField>();
        p.text->setMultiline(true), p.text->setWrap(true);
        p.text->setText(widen(text_.get(p.key)));
        p.text->setTip(tip);
        p.text->onFocusLost = [this] { writeText(); };
        p.sound = std::make_unique<kit::Label>();
        p.sound->setTone(kit::LabelTone::Dim);
        p.sound->setText(widen(p.speech) + L"  ·  " + (project().hasOverride(p.speech) ? pfe::tr(L"the project's") : pfe::tr(L"the game's")));
        const std::string speechPath = p.speech;
        p.replace = std::make_unique<kit::Button>(pfe::tr(L"Replace\x2026"), kit::Tone::Normal, [this, speechPath] {
            app().later([this, speechPath] { replaceSpeech(speechPath); });
        });
        p.replace->setTip(pfe::tr(L"Use a recording of your own for this page (WAV)"));
        parent.add(*p.text, {}), parent.add(*p.sound, {}), parent.add(*p.replace, {});
        binds_.push_back({p.key, p.text.get(), p.text->text()});
        return p;
    }

    void dropPages(draw::View& parent, std::vector<Page>& pages) {
        for (auto& p : pages) parent.remove(*p.text), parent.remove(*p.sound), parent.remove(*p.replace);
        pages.clear();
    }

    // ------------------------------------------------------------------ a mission

    void showMission() {
        const Mission& m = mission();
        doc_.project->testScenario = m.id;
        heading_.setText(widen(mods::slotName(m.slot)) + L" · " + widen(m.id));
        char map[260] = {};
        pf_w2r_mission_map_path(m.campaign, m.number, map, sizeof map);
        mapPath_ = map;
        where_.setText(widen(mapPath_) + L"  ·  " + (project().hasOverride(mapPath_) ? pfe::tr(L"the project's copy") : pfe::tr(L"the game's")));
        name_.setText(widen(text_.get(missionKey(m.campaign, m.number, PF_W2R_KEY_NAME))));
        objectives_.setText(widen(text_.get(missionKey(m.campaign, m.number, PF_W2R_KEY_OBJECTIVES))));
        binds_.push_back({missionKey(m.campaign, m.number, PF_W2R_KEY_NAME), &name_, name_.text()});
        binds_.push_back({missionKey(m.campaign, m.number, PF_W2R_KEY_OBJECTIVES), &objectives_, objectives_.text()});
        // The briefing pages: their text and recordings.
        dropPages(page_, pages_);
        int pageNumbers[16];
        const auto has = [](const char* key, void* ctx) { return pf_game_strings_get(static_cast<pf_game_strings*>(ctx), key) != nullptr ? 1 : 0; };
        const int n = pf_w2r_mission_pages(m.campaign, m.number, stock_.s ? +has : nullptr, stock_.s, pageNumbers, 16);
        for (int k = 0; k < std::min(n, 16); ++k) {
            char key[96] = {}, speech[260] = {};
            pf_w2r_mission_page_key(m.campaign, m.number, pageNumbers[k], key, sizeof key);
            pf_w2r_mission_speech_path(m.campaign, m.number, pageNumbers[k], speech, sizeof speech);
            pages_.push_back(makePage(page_, pageNumbers[k], key, speech, format(pfe::tr(L"Briefing page %d"), pageNumbers[k])));
        }
        loadPreview();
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
    }

    // The briefing preview: the act's splash, which the briefing shows behind its text, with the mission's name and
    // first page over it. Read once per act (the splash is a 1920 x 1080 PNG).
    void loadPreview() {
        const Mission& m = mission();
        const std::string id = pf_w2r_campaign_id(m.campaign);
        const int act = pf_w2r_act_of(id.c_str(), m.number);
        const std::string key = id + "/" + std::to_string(act);
        if (key == previewFor_) return;
        previewFor_ = key;
        preview_ = draw::Bitmap();
        for (const mods::CampaignArtRow& r : mods::campaignArtRows(id))
            if (r.act == act && r.slots.size() == 3) {
                mods::CampaignArtRow only = r;
                only.slots = {r.slots[2]};
                const std::vector<mods::SlotView> v = mods::readCampaignArt(project(), files(), {only}, kit::px(560));
                if (!v.empty() && v[0].thumb.width > 0) toBitmap(v[0].thumb, preview_);
            }
    }

    void paintPreview(draw::Canvas& c) {
        if (previewBox_.empty()) return;
        const kit::Theme& t = kit::theme();
        c.fill(previewBox_, t.ctl);
        c.frame(previewBox_, t.border);
        if (preview_.width() <= 0) {
            c.text(previewBox_, pfe::tr(L"No briefing splash in this build of the game"), t.dim, draw::kCenter | draw::kMiddle);
            return;
        }
        paintFitted(c, preview_, {previewBox_.left + 1, previewBox_.top + 1, previewBox_.right - 1, previewBox_.bottom - 1});
        // The text over it, in a shade that keeps it readable whatever the picture.
        const int pad = kit::px(12), w = previewBox_.width() * 11 / 20;
        const Rect panel{previewBox_.left + pad, previewBox_.top + pad, previewBox_.left + pad + w, previewBox_.bottom - pad};
        c.fill(panel, draw::rgb(0, 0, 0), 170);
        const draw::Font was = c.setFont(c.font(draw::FontDesc{draw::Face::Ui, kit::px(15), true}));
        c.text({panel.left + pad, panel.top + pad, panel.right - pad, panel.top + pad + kit::px(22)}, name_.text(), draw::rgb(236, 220, 170),
               draw::kMiddle | draw::kEllipsis);
        c.setFont(was);
        const std::wstring first = pages_.empty() ? std::wstring() : pages_.front().text->text();
        c.pushClip({panel.left, panel.top, panel.right, panel.bottom - pad});
        c.text({panel.left + pad, panel.top + pad + kit::px(30), panel.right - pad, panel.bottom - pad}, first, draw::rgb(230, 230, 230), draw::kWrap);
        c.popClip();
    }

    void noteRule() {
        const mods::ScenarioRules* rules = project().scenarioFor(mission().slot);
        ruleNote_.setText(rules && !rules->isEmpty() ? pfe::tr(L"The mod's own rules below decide this mission: the game's rule is set aside while they run.")
                                                     : pfe::tr(L"Rules of your own below replace the game's rule. They need the game's exact build and the "
                                                               L"player's permission when the mod is played."));
    }

    // ------------------------------------------------------------------ a campaign

    void showCampaign() {
        const int c = campaignIndex();
        const std::string id = pf_w2r_campaign_id(c);
        doc_.project->testScenario.clear();
        campaignHeading_.setText(campaignName(c));
        const int count = pf_w2r_campaign_mission_count(c);
        subtitle_.setText(format(pfe::tr(L"%d missions. The picture below is the one the campaign chooser shows. Below it, each act has its card "
                                         L"on the mission list, the title card the game holds while the act begins, and its briefing splash."),
                                 count));
        const std::vector<int> replaced = mods::replacedMissions(project(), c, stock_.s);
        coverage_.setText(trText(mods::campaignCoverage(pf_w2r_campaign_title(c) ? pf_w2r_campaign_title(c) : "", count, replaced)));
        artNote_.setText(pfe::tr(L"Each picture is replaced on its own. PUDForge scales what you select to the size shown beside it."));
        // The art: read once per campaign and change (the sheets are 27 and 28 MB).
        for (ActUi& a : acts_) {
            if (a.name) campaignPage_.remove(*a.name);
            if (a.resetAll) campaignPage_.remove(*a.resetAll);
        }
        for (SlotUi& s : slots_) campaignPage_.remove(*s.replace), campaignPage_.remove(*s.reset);
        acts_.clear();
        slots_.clear();
        const std::vector<mods::CampaignArtRow> rows = mods::campaignArtRows(id);
        if (artFor_ != c) {
            app().status(format(pfe::tr(L"Read the pictures of %ls"), campaignName(c).c_str()));
            art_ = mods::readCampaignArt(project(), files(), rows, kit::px(kThumbW));
            artFor_ = c;
        }
        size_t at = 0;
        for (const mods::CampaignArtRow& r : rows) {
            ActUi a;
            a.row = r;
            if (r.act > 0) {
                a.coverage = trText(mods::actCoverage(id, r.act, replaced));
                a.name = std::make_unique<kit::TextField>();
                a.name->setText(widen(text_.get(r.titleKey)));
                a.name->setTip(format(pfe::tr(L"Act %d's name: the game letters it over the title card"), r.act));
                a.name->setPlaceholder(pfe::tr(L"The act's name"));
                a.name->onFocusLost = [this] { writeText(); };
                a.name->onEnter = [this] { writeText(); };
                campaignPage_.add(*a.name, {});
                binds_.push_back({r.titleKey, a.name.get(), a.name->text()});
                const size_t ai = acts_.size();
                a.resetAll = std::make_unique<kit::Button>(pfe::tr(L"Reset all\x2026"), kit::Tone::Normal, [this, ai] {
                    app().later([this, ai] { resetAct(ai); });
                });
                a.resetAll->setTip(pfe::tr(L"Put every picture of this act back, and its name with them"));
                campaignPage_.add(*a.resetAll, {});
            }
            for (const mods::CampaignArtSlot& s : r.slots) {
                SlotUi u;
                u.slot = s;
                if (at < art_.size()) u.view = art_[at];
                ++at;
                if (u.view.thumb.width > 0) toBitmap(u.view.thumb, u.thumb);
                if (u.view.pairThumb.width > 0) toBitmap(u.view.pairThumb, u.pairThumb);
                const size_t si = slots_.size();
                u.replace = std::make_unique<kit::Button>(pfe::tr(L"Replace\x2026"), kit::Tone::Normal, [this, si] {
                    app().later([this, si] { replacePicture(si); });
                });
                u.replace->setTip(s.pair ? pfe::tr(L"Use a picture of yours: it is drawn as is where the pointer rests, and fainter beside it")
                                         : pfe::tr(L"Use a picture of yours, scaled to the size the game has"));
                u.replace->setEnabled(u.view.width > 0);
                u.reset = std::make_unique<kit::Button>(pfe::tr(L"Reset\x2026"), kit::Tone::Normal, [this, si] {
                    app().later([this, si] { resetPicture(si); });
                });
                u.reset->setTip(pfe::tr(L"Put the game's own picture back, and change nothing else in the act"));
                u.reset->setEnabled(u.view.changed);
                campaignPage_.add(*u.replace, {}), campaignPage_.add(*u.reset, {});
                a.slots.push_back(slots_.size());
                slots_.push_back(std::move(u));
            }
            if (a.resetAll) a.resetAll->setEnabled(actChanged(a));
            acts_.push_back(std::move(a));
        }
        // The closing screen: a briefing like any other, so edited like one.
        dropPages(campaignPage_, epilogue_);
        const std::vector<mods::EpiloguePage> ep = mods::epiloguePages(c, stock_.s);
        for (const mods::EpiloguePage& p : ep)
            epilogue_.push_back(makePage(campaignPage_, p.number, p.key, p.speech, format(pfe::tr(L"Closing screen page %d"), p.number)));
        epilogueHeading_.setVisible(!ep.empty());
        epilogueNote_.setVisible(!ep.empty());
        epilogueNote_.setText(ep.size() == 1 ? std::wstring(pfe::tr(L"The page the game shows when this campaign is won, before the ending movie."))
                                             : format(pfe::tr(L"The %d pages the game shows when this campaign is won, before the ending movie."), int(ep.size())));
    }

    // The pictures are read again at the next show (a write of art, an undo).
    void forgetArt() {
        artFor_ = -1;
        previewFor_.clear();
    }

    bool actChanged(const ActUi& a) const {
        for (size_t s : a.slots)
            if (slots_[s].view.changed) return true;
        if (a.row.titleKey.empty() || !doc_.project->project.hasOverride(languagePath())) return false;
        const char* mine = text_.s ? pf_game_strings_get(text_.s, a.row.titleKey.c_str()) : nullptr;
        const char* stock = stock_.s ? pf_game_strings_get(stock_.s, a.row.titleKey.c_str()) : nullptr;
        return (mine == nullptr) != (stock == nullptr) || (mine && stock && std::string(mine) != stock);
    }

    // The campaign page: the cards' frames and headings, the thumbnails and what is said under each.
    void paintCampaign(draw::Canvas& c) {
        const kit::Theme& t = kit::theme();
        for (const ActUi& a : acts_) {
            c.roundBox(a.card, t.panel, t.border, float(kit::px(6)));
            const int pad = kit::px(12);
            const draw::Font was = c.setFont(c.font(draw::FontDesc{draw::Face::Ui, kit::px(14), true}));
            c.text({a.card.left + pad, a.card.top + pad, a.card.right - kit::px(200), a.card.top + pad + kit::px(20)},
                   a.row.act ? format(pfe::tr(L"Act %d"), a.row.act) : std::wstring(pfe::tr(L"Campaign picture")), t.text, draw::kMiddle | draw::kEllipsis);
            c.setFont(was);
            if (!a.coverage.empty())
                c.text({a.card.left + pad, a.card.top + pad + kit::px(20), a.card.right - kit::px(200), a.card.top + pad + kit::px(38)}, a.coverage, t.dim,
                       draw::kMiddle | draw::kEllipsis);
        }
        for (SlotUi& s : slots_) {
            const bool sketch = s.slot.picture.frame.rfind("sketch", 0) == 0;
            // Dark line art needs something to be dark against; parchment does not.
            c.fill(s.box, sketch ? draw::rgb(206, 196, 172) : t.ctl);
            c.frame(s.box, t.border);
            const int cap = kit::px(16);
            if (s.pairThumb.width() > 0) {
                const int mid = (s.box.left + s.box.right) / 2;
                paintFitted(c, s.thumb, {s.box.left + 4, s.box.top + 4, mid - 2, s.box.bottom - cap});
                paintFitted(c, s.pairThumb, {mid + 2, s.box.top + 4, s.box.right - 4, s.box.bottom - cap});
                const draw::Color under = sketch ? draw::rgb(70, 60, 40) : t.dim;
                c.text({s.box.left, s.box.bottom - cap, mid, s.box.bottom}, pfe::tr(L"at rest"), under, draw::kCenter | draw::kMiddle);
                c.text({mid, s.box.bottom - cap, s.box.right, s.box.bottom}, pfe::tr(L"pointed at"), under, draw::kCenter | draw::kMiddle);
            } else if (s.thumb.width() > 0) {
                paintFitted(c, s.thumb, {s.box.left + 4, s.box.top + 4, s.box.right - 4, s.box.bottom - 4});
            } else {
                c.text(s.box, pfe::tr(L"Not in this build of the game"), t.dim, draw::kCenter | draw::kMiddle | draw::kWrap);
            }
            int y = s.textTop;
            const auto line = [&](const std::wstring& text, draw::Color col, int h, unsigned flags) {
                c.text({s.box.left, y, s.box.right, y + h}, text, col, flags);
                y += h;
            };
            const draw::Font was = c.setFont(c.font(draw::FontDesc{draw::Face::Ui, kit::px(13), true}));
            line(trText(s.slot.picture.label), t.text, kit::px(18), draw::kMiddle | draw::kEllipsis);
            c.setFont(was);
            line(s.view.width > 0 ? format(L"%d x %d", s.view.width, s.view.height) : std::wstring(pfe::tr(L"Not in this build")), t.dim, kit::px(16),
                 draw::kMiddle);
            line(s.view.changed ? std::wstring(pfe::tr(L"Replaced by this mod")) : std::wstring(pfe::tr(L"The game's own art")), s.view.changed ? t.good : t.dim,
                 kit::px(16), draw::kMiddle);
            if (!s.slot.note.empty()) line(trText(s.slot.note), t.dim, kit::px(34), draw::kWrap);
        }
    }

    // ------------------------------------------------------------------ writes

    // The text fields into the language file, when they changed.
    void writeText() {
        if (current_ < 0 || !text_.s) return;
        std::vector<std::pair<std::string, std::wstring>> changes;
        for (TextBind& b : binds_)
            if (b.field && b.field->text() != b.shown) changes.push_back({b.key, b.field->text()}), b.shown = b.field->text();
        if (changes.empty()) return;
        for (const auto& [key, value] : changes) pf_game_strings_set(text_.s, key.c_str(), narrow(value).c_str());
        size_t len = 0;
        uint8_t* bytes = pf_game_strings_bytes(text_.s, &len);
        const std::string out(reinterpret_cast<const char*>(bytes), len);
        pf_buffer_free(bytes);
        const std::wstring what = onMission() ? widen(mods::slotName(mission().slot)) : campaignName(campaignIndex());
        writeFile(format(L"Change %ls's text", what.c_str()), languagePath(), [&](std::string& error) {
            bool kept = false;
            return mods::writeOrDropOverride(project(), files(), languagePath(), out, kept, error);
        });
        seen_ = doc_.project->revision;  // (this page's own change: nothing to read again)
        list_.invalidate();
        for (ActUi& a : acts_)
            if (a.resetAll) a.resetAll->setEnabled(actChanged(a));
        app().status(format(pfe::tr(L"Wrote the text of %ls"), what.c_str()));
        campaignPage_.invalidate();
        page_.invalidate();
    }

    // A change to files of the project, as a step of its history.
    bool writeFile(const std::wstring& name, const std::string& path, const std::function<bool(std::string&)>& run) {
        return writeFiles(name, {path}, run);
    }
    bool writeFiles(const std::wstring& name, const std::vector<std::string>& paths, const std::function<bool(std::string&)>& run) {
        ProjectTab& t = *doc_.project;
        std::string error;
        const bool ok = t.history ? t.history->record(t.project, narrow(name), paths, [&] { return run(error); }) : run(error);
        if (!ok && !error.empty()) {
            app().status(format(pfe::tr(L"Could not change %ls: %ls"), widen(paths.empty() ? std::string() : paths.front()).c_str(), trText(error).c_str()), 2);
            return false;
        }
        if (ok) ++t.revision;
        seen_ = t.revision;
        if (app().main) app().main->invalidate();
        return ok;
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

    // The mission's map in the project tab's Map workspace; the game's copy goes in the project at its first save.
    void editMap() {
        writeText();
        showProjectMap(doc_, mapPath_);
    }

    void replaceSpeech(const std::string& path) {
        static const std::vector<FileFilter> filters = {{"WAV recordings (*.wav)", "wav;WAV"}, {"All files", "*"}};
        const std::string file = openFileDialog(filters);
        if (file.empty()) return;
        if (writeFile(format(L"Replace %ls", widen(path).c_str()), path, [&](std::string& e) { return project().importOverride(path, pathOf(file), e); }))
            app().status(format(pfe::tr(L"Replaced %ls"), widen(path).c_str()));
        show(current_);
    }

    void replacePicture(size_t si) {
        if (si >= slots_.size()) return;
        const mods::CampaignArtSlot slot = slots_[si].slot;
        static const std::vector<FileFilter> filters = {{"PNG pictures (*.png)", "png;PNG"}};
        const std::string file = openFileDialog(filters);
        if (file.empty()) return;
        std::string bytes, error;
        std::vector<mods::ArtWrite> writes;
        if (!mods::readFileBytes(pathOf(file), bytes) || !mods::replaceCampaignPicture(project(), files(), slot, bytes, writes, error))
            return app().status(format(pfe::tr(L"Could not replace %ls: %ls"), trText(slot.picture.label).c_str(),
                                       trText(error.empty() ? std::string("the file cannot be read") : error).c_str()),
                                1);
        std::vector<std::string> paths;
        for (const mods::ArtWrite& w : writes) paths.push_back(w.path);
        if (writeFiles(format(L"Replace %ls", trText(slot.picture.label).c_str()), paths, [&](std::string& e) { return mods::writeArt(project(), files(), writes, e); }))
            app().status(format(pfe::tr(L"Replaced %ls with %ls"), trText(slot.picture.label).c_str(), widen(utf8Of(pathOf(file).filename())).c_str()));
        forgetArt();
        show(current_);
    }

    void resetPicture(size_t si) {
        if (si >= slots_.size() || !slots_[si].view.changed) return;
        const mods::CampaignArtSlot slot = slots_[si].slot;
        if (!confirm(pfe::tr(L"Reset"), format(pfe::tr(L"Put the game's own %ls back? Nothing else in this act changes."), trText(slot.picture.label).c_str()),
                     pfe::tr(L"&Reset")))
            return;
        restore(format(L"Reset %ls", trText(slot.picture.label).c_str()), slot.all(), {});
    }

    void resetAct(size_t ai) {
        if (ai >= acts_.size()) return;
        const ActUi& a = acts_[ai];
        std::vector<mods::CampaignPicture> pictures;
        for (size_t s : a.slots)
            for (const mods::CampaignPicture& p : slots_[s].slot.all()) pictures.push_back(p);
        if (!confirm(pfe::tr(L"Reset"), format(pfe::tr(L"Put act %d back to the game's own? Its pictures and its name come back."), a.row.act), pfe::tr(L"&Reset")))
            return;
        restore(format(L"Reset act %d", a.row.act), pictures, a.row.titleKey);
    }

    // Pictures and, for an act, its name: one step.
    void restore(const std::wstring& name, const std::vector<mods::CampaignPicture>& pictures, const std::string& titleKey) {
        writeText();
        std::vector<mods::ArtWrite> writes;
        std::string error;
        if (!mods::restoreCampaignPictures(project(), files(), pictures, writes, error))
            return app().status(format(pfe::tr(L"Could not reset: %ls"), trText(error).c_str()), 1);
        std::vector<std::string> paths;
        for (const mods::ArtWrite& w : writes) paths.push_back(w.path);
        const bool title = !titleKey.empty() && mods::restoreTextKey(text_.s, stock_.s, titleKey);
        if (title) paths.push_back(languagePath());
        if (paths.empty()) return;
        if (writeFiles(name, paths, [&](std::string& e) {
                if (!mods::writeArt(project(), files(), writes, e)) return false;
                if (!title) return true;
                size_t len = 0;
                uint8_t* out = pf_game_strings_bytes(text_.s, &len);
                const std::string written(reinterpret_cast<const char*>(out), len);
                pf_buffer_free(out);
                bool kept = false;
                return mods::writeOrDropOverride(project(), files(), languagePath(), written, kept, e);
            }))
            app().status(format(pfe::tr(L"Put the game's own back: %ls"), name.c_str()));
        loadStrings();
        forgetArt();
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
        if (!confirm(pfe::tr(L"Reset mission"),
                     format(pfe::tr(L"Put %ls back to the game's own?\n\nThis removes %ls. Undo brings the files back, but not the rule."),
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
            return message(pfe::tr(L"Reset mission"), trText(error), true);
        ++t.revision;
        seen_ = t.revision;
        saveProject();
        app().status(format(pfe::tr(L"Reset %ls to the game's own"), widen(mods::slotName(m.slot)).c_str()));
        loadStrings();
        show(current_);
    }

    // ------------------------------------------------------------------ layout

    void place() {
        const int W = width(), H = height(), lw = kit::px(kListW);
        list_.setFrame({0, 0, lw, H});
        scroll_.setFrame({lw + 1, 0, W, H});
        const int pw = std::max(kit::px(480), scroll_.viewportWidth() > 0 ? scroll_.viewportWidth() : W - lw - 1);
        if (onMission()) placeMission(pw);
        else placeCampaign(pw);
        scroll_.refresh();
    }

    void placeMission(int pw) {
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
        // The briefing preview: as wide as the fields, at the splash's 16:9.
        labelsY_.push_back({y, L"Briefing preview"});
        const int prevW = std::min(right - x, kit::px(560));
        page_.previewBox = {x, y, x + prevW, y + prevW * 9 / 16};
        previewBox_ = page_.previewBox;
        y = page_.previewBox.bottom + kit::px(12);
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
    }

    void placeCampaign(int pw) {
        const int pad = kit::px(16), right = pw - pad, bh = kit::px(kit::kButtonH), fh = kit::px(kit::kFieldH), gap = kit::px(12);
        int y = pad;
        campaignHeading_.setFrame({pad, y, right, y + kit::px(26)});
        y += kit::px(30);
        subtitle_.setFrame({pad, y, right, y + kit::px(40)});
        y += kit::px(44);
        coverage_.setFrame({pad, y, right, y + kit::px(22)});
        y += kit::px(32);
        for (ActUi& a : acts_) {
            const int top = y, in = kit::px(12);
            y += in + kit::px(44);
            if (a.resetAll) a.resetAll->setFrame({right - in - kit::px(150), top + in, right - in, top + in + bh});
            if (a.name) {
                a.name->setFrame({pad + in, y, right - in, y + fh});
                y += fh + kit::px(10);
            }
            const int slotW = std::min(kit::px(kSlotW), (right - pad - 2 * in - 2 * gap) / 3);
            int x = pad + in, rowBottom = y;
            for (size_t si : a.slots) {
                SlotUi& s = slots_[si];
                s.box = {x, y, x + slotW, y + kit::px(kThumbH)};
                s.textTop = s.box.bottom + kit::px(6);
                int by = s.textTop + kit::px(18 + 16 + 16 + 4) + (s.slot.note.empty() ? 0 : kit::px(34));
                const int half = (slotW - kit::px(6)) / 2;
                s.replace->setFrame({x, by, x + half, by + bh});
                s.reset->setFrame({x + half + kit::px(6), by, x + slotW, by + bh});
                rowBottom = std::max(rowBottom, by + bh);
                x += slotW + gap;
            }
            y = rowBottom + in;
            a.card = {pad, top, right, y};
            y += kit::px(12);
        }
        artNote_.setFrame({pad, y, right, y + kit::px(22)});
        y += kit::px(34);
        if (epilogueHeading_.visible()) {
            const int x = pad + kit::px(kLabelW), rh = kit::px(kRowH);
            epilogueHeading_.setFrame({pad, y, right, y + kit::px(24)});
            y += kit::px(28);
            epilogueNote_.setFrame({pad, y, right, y + kit::px(22)});
            y += kit::px(30);
            for (Page& p : epilogue_) {
                p.text->setFrame({x, y, right, y + kit::px(96)});
                y += kit::px(100);
                const int rw = kit::px(110);
                p.sound->setFrame({x, y, right - rw - kit::px(8), y + rh});
                p.replace->setFrame({right - rw, y + (rh - bh) / 2, right, y + (rh - bh) / 2 + bh});
                y += rh + kit::px(8);
            }
        }
        y += pad;
        campaignPage_.setFrame({0, campaignPage_.frame().top, pw, campaignPage_.frame().top + y});
    }

    // The right side, one mission as tall as it needs (the scroll view moves it): it paints the labels of its rows and
    // the briefing preview.
    struct Page_ : draw::View {
        std::vector<std::pair<int, const wchar_t*>> labels;
        int labelX = 0;
        Rect previewBox;
        CampaignWorkspace* owner = nullptr;
        void paint(draw::Canvas& c) override {
            const kit::Theme& t = kit::theme();
            for (const auto& [y, label] : labels)
                c.text({labelX, y, labelX + kit::px(kLabelW) - kit::px(8), y + kit::px(kRowH)}, pfe::tr(label), t.dim, draw::kMiddle | draw::kEllipsis);
            if (owner) owner->paintPreview(c);
        }
    };

    // The right side for a campaign.
    struct CampaignPage_ : draw::View {
        CampaignWorkspace* owner = nullptr;
        void paint(draw::Canvas& c) override {
            if (owner) owner->paintCampaign(c);
        }
    };

    Document& doc_;
    std::vector<Mission> missions_;
    std::vector<Entry> entries_;
    int current_ = -1, seen_ = 0;
    Strings text_, stock_;
    std::vector<uint16_t> stockObjectives_;
    std::vector<int> ruleIds_;
    std::string mapPath_;
    std::vector<TextBind> binds_;
    std::vector<std::pair<int, const wchar_t*>> labelsY_;
    kit::ListView list_;
    kit::ScrollView scroll_;
    Page_ page_;
    CampaignPage_ campaignPage_;
    kit::Label heading_, where_, ruleNote_;
    kit::Button editMap_, test_, reset_;
    kit::TextField name_, objectives_, target_;
    kit::Dropdown objective_;
    std::vector<Page> pages_;
    RulesEditor rules_;
    // The briefing preview.
    draw::Bitmap preview_;
    std::string previewFor_;
    Rect previewBox_;
    // The campaign page.
    kit::Label campaignHeading_, subtitle_, coverage_, artNote_, epilogueHeading_, epilogueNote_;
    std::vector<ActUi> acts_;
    std::vector<SlotUi> slots_;
    std::vector<mods::SlotView> art_;
    int artFor_ = -1;
    std::vector<Page> epilogue_;
};

}  // namespace

std::unique_ptr<WorkspacePage> makeCampaignWorkspace(Document& d) { return std::make_unique<CampaignWorkspace>(d); }

}  // namespace pfapp

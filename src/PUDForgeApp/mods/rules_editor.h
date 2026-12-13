#pragma once
// A mission's own rules (docs/MOD_PROJECTS.md 3.10; RuneFoundry's CampaignView.Rules*): Won when and Lost when, each
// a list of conditions with all or any, and groups in brackets (O1 and (O2 or O3)); under them what the validator
// finds against the mission's map. A view of rows, as tall as it needs: the Campaign workspace scrolls it.

#include <functional>
#include <memory>
#include <vector>

#include "mods/scenario_engine.h"
#include "view.h"

namespace pfapp {

class RulesEditor : public ui::draw::View {
public:
    RulesEditor();
    ~RulesEditor() override;
    // After the user changed the rules.
    std::function<void()> onChange;
    void setRules(const pfe::mods::ScenarioRules& rules);
    const pfe::mods::ScenarioRules& rules() const { return rules_; }
    // The map the findings read the rules against; null: the rules alone.
    void setMap(std::shared_ptr<const pfe::mods::MapFacts> map);
    // The height its rows need at its width.
    int neededHeight() const { return needed_; }

    void paint(ui::draw::Canvas& c) override;
    void resized() override { place(); }

private:
    struct Row;
    void rebuild();
    void findings();
    void place();
    void changed(bool structure);
    pfe::mods::ConditionSet& setAt(int side, int group);

    pfe::mods::ScenarioRules rules_;
    std::shared_ptr<const pfe::mods::MapFacts> map_;
    std::vector<std::unique_ptr<Row>> rows_;
    std::vector<std::unique_ptr<ui::draw::View>> owned_;
    size_t rowsEdit_ = 0, ownedEdit_ = 0;  // where the findings' rows and views begin
    int needed_ = 0;
    bool rebuildQueued_ = false;
};

}  // namespace pfapp

// Add Wave (docs/MOD_PROJECTS.md 3.6; RuneFoundry's WaveWizard): one attack wave in the shape the game's own 480 use,
// by land, sea and air at once, building the units it then gathers (pf_ai_attack_wave; RF tests 103 and 143).

#include <algorithm>

#include "check_box.h"
#include "dialog_kit.h"
#include "dropdown.h"
#include "form.h"
#include "label.h"
#include "map_window_pages.h"
#include "mods/mod_workspaces.h"
#include "scroll_view.h"
#include "text.h"
#include "ui_text.h"

namespace pfapp {
namespace kit = ui::kit;

bool runWaveWizard(std::vector<pf_ai_instruction>& out) {
    struct Unit {
        uint8_t variable = 0;
        std::unique_ptr<mapwin::NumberField> count;
        std::unique_ptr<mapwin::Narrow> holder;
    };
    struct Domain {
        int id = 0;
        std::unique_ptr<kit::CheckBox> on;
        std::unique_ptr<mapwin::NumberField> party;
        std::unique_ptr<mapwin::Narrow> partyHolder;
        std::vector<Unit> units;
    };
    const std::pair<int, const wchar_t*> kinds[] = {{PF_AI_LAND, L"By land"}, {PF_AI_NAVAL, L"By sea"}, {PF_AI_AIR, L"By air"}};
    const int delays[] = {0, 30, 60, 90, 120, 180, 240, 300, 600};
    std::vector<kit::DropdownItem> delayItems;
    for (int s : delays) delayItems.push_back({s == 0 ? std::wstring(pfe::tr(L"At once")) : format(pfe::tr(L"After %d s"), s)});
    kit::Dropdown delay(delayItems, 4);
    delay.setTip(pfe::tr(L"How long the computer waits before it starts this wave"));

    kit::Form form;
    form.setLabelWidth(170);
    form.addRow(pfe::tr(L"Wait"), delay);
    std::vector<Domain> domains;
    for (const auto& [id, name] : kinds) {
        Domain d;
        d.id = id;
        d.on = std::make_unique<kit::CheckBox>(pfe::tr(name), id == PF_AI_LAND);
        d.party = std::make_unique<mapwin::NumberField>(1, 255);
        d.party->setValue(id == PF_AI_LAND ? 6 : 3);
        d.party->setTip(pfe::tr(L"How many units gather before the attack sets off"));
        d.partyHolder = std::make_unique<mapwin::Narrow>(*d.party, 90);
        uint8_t vars[16] = {};
        const int n = std::min(16, pf_ai_units_for(id, vars, 16));
        for (int k = 0; k < n; ++k) {
            Unit u;
            u.variable = vars[k];
            u.count = std::make_unique<mapwin::NumberField>(0, 255);
            u.count->setValue(0);
            u.count->setTip(pfe::tr(L"How many to build for this wave, or 0 for none"));
            u.holder = std::make_unique<mapwin::Narrow>(*u.count, 90);
            d.units.push_back(std::move(u));
        }
        domains.push_back(std::move(d));
    }
    for (Domain& d : domains) {
        form.addSection(L"");
        form.addRow(L"", *d.on);
        form.addRow(pfe::tr(L"Party size"), *d.partyHolder);
        for (Unit& u : d.units) {
            char name[128] = {};
            pf_ai_variable_name(u.variable, name, int(sizeof name));
            form.addRow(trEnglish(name), *u.holder);
        }
    }
    const int w = kit::px(460);
    form.setFrame({0, 0, w, 0});
    kit::ScrollView scroll;
    form.setSize(w, form.contentHeight());
    scroll.setContent(&form);
    kit::Dialog dlg;
    dlg.setContent(scroll);
    dlg.setResizable(true);
    dlg.setButtons({{pfe::tr(L"&Add wave"), 1, true}, {pfe::tr(L"Cancel"), 0, false, true}});
    if (runDialog(dlg, pfe::tr(L"Add wave"), w + kit::px(24), std::min(form.contentHeight(), kit::px(520))) != 1) return false;

    std::vector<pf_ai_wave_part> parts;
    for (const Domain& d : domains) {
        if (!d.on->on()) continue;
        pf_ai_wave_part p{};
        p.domain = d.id;
        p.party_size = uint8_t(std::clamp<int64_t>(d.party->value(), 1, 255));
        for (const Unit& u : d.units) {
            const int64_t n = u.count->value();
            if (n <= 0 || p.build_count >= 16) continue;
            p.build_unit[p.build_count] = u.variable;
            p.build_amount[p.build_count] = uint8_t(std::min<int64_t>(n, 255));
            ++p.build_count;
        }
        parts.push_back(p);
    }
    if (parts.empty()) {
        app().status(pfe::tr(L"Tick at least one of land, sea or air"), 1);
        return false;
    }
    const int delaySeconds = delays[std::clamp(delay.value(), 0, int(std::size(delays)) - 1)];
    const int n = pf_ai_attack_wave(parts.data(), int(parts.size()), delaySeconds, nullptr, 0);
    out.assign(size_t(std::max(0, n)), pf_ai_instruction{});
    if (n > 0) pf_ai_attack_wave(parts.data(), int(parts.size()), delaySeconds, out.data(), n);
    return n > 0;
}

}  // namespace pfapp

// The Units menu (every unit the editor places, by race and kind), Select > By Kind, Unit Properties, and the number
// keys that say which player the next unit, the paste or the selection is for.

#include <cwctype>
#include <string>
#include <vector>

#include "app_commands.h"
#include "main_window.h"
#include "text.h"
#include "ui_text.h"
#include "unit_icons.h"

namespace pfapp {

namespace {

// The kinds a race's units are split into, in the order they are shown: the palette's heading, the menu's.
struct Kind {
    int category;
    const wchar_t* heading;
    const char* menu;
};
const Kind kKinds[] = {
    {PF_CATEGORY_LAND, L"land units", "Land units"},
    {PF_CATEGORY_AIR, L"air units", "Air units"},
    {PF_CATEGORY_WATER, L"water units", "Water units"},
    {PF_CATEGORY_BUILDING, L"buildings", "Buildings"},
    {PF_CATEGORY_HERO, L"heroes", "Heroes"},
};

bool haveDoc() { return app().doc() != nullptr; }
Editor& E() { return *app().ed(); }

std::wstring whoIs(int owner) {
    const char* name = pf_player_name(owner);
    return name ? widen(name) : std::wstring(pfe::tr(L"that player"));
}

// The old client's number keys, in the order it read them. A paste still in hand answers first: its units are already
// chosen and only their owner is open. Then, with the placement tool in hand or nothing selected, the key says who the
// next unit is for; otherwise it gives the selection away.
void ownerKey(int owner) {
    Editor& e = E();
    const std::wstring who = whoIs(owner);
    if (e.pasting()) {
        const int n = e.RetargetClipboard(owner);
        if (n > 0) {
            app().status(format(n == 1 ? pfe::tr(L"%d pasted unit is for %ls") : pfe::tr(L"%d pasted units are for %ls"), n, who.c_str()));
            app().editorChanged();
            return;
        }
        // A fragment of terrain carries nobody, so the key falls through to its usual meaning.
    }
    if (e.tool() == Tool::kPlace || !e.HasSelection()) {
        e.placing_owner = owner;
        // With the race filter on, the armed unit becomes the new player's own.
        e.RetargetPlacingType();
        app().status(format(pfe::tr(L"Placing for %ls"), who.c_str()));
        app().editorChanged();
        return;
    }
    const int n = int(e.selected().size());
    if (!e.SetSelectedOwner(owner)) {
        if (!e.last_refusal.empty()) app().status(widen(e.last_refusal), 1);
        return;
    }
    app().status(format(n == 1 ? pfe::tr(L"Gave %d unit to %ls") : pfe::tr(L"Gave %d units to %ls"), n, who.c_str()));
    app().mapEdited();
    app().editorChanged();
}

void armUnit(int type) {
    Editor& e = E();
    // The item is the unit, so choosing one arms the tool and the next click on the map says where.
    e.placing_type = type;
    e.SetTool(Tool::kPlace);
    if (const char* n = pf_unit_name(type)) app().status(widen(n));
    app().editorChanged();
}

void addCommands() {
    // ---- Units: by race and kind, grouped by the core's race and category so the menu and the palette cannot come to
    // disagree about where a Dragon lives. Defined once for every type an editor may ever offer; the ones kept back
    // unless Options allows them sit in a submenu of their own that is greyed while it does not, since the menus are
    // built from a fixed table.
    auto placeIn = [](const std::string& menu, int type) {
        const char* name = pf_unit_name(type);
        defineCommand("units.place." + std::to_string(type), name ? name : std::to_string(type), menu, {}, [type] { armUnit(type); });
    };
    auto group = [&](const std::string& menu, auto belongs) {
        for (int id = 0; id < PF_UNIT_COUNT; ++id)
            if (Editor::ListsUnit(id, false) && belongs(pf_unit_race(id), pf_unit_category(id))) placeIn(menu, id);
    };
    for (const char race : {'h', 'o'})
        for (const Kind& k : kKinds)
            group(std::string("Units/") + (race == 'h' ? "Human " : "Orc ") + k.menu,
                  [&](char r, int c) { return r == race && c == k.category; });
    group("Units/Neutral", [](char r, int) { return r == 'n'; });
    group("Units/Markers", [](char r, int c) { return r != 'n' && c == PF_CATEGORY_SPECIAL; });
    for (int id = 0; id < PF_UNIT_COUNT; ++id)
        if (Editor::ListsUnit(id, true) && !Editor::ListsUnit(id, false)) {
            const char* name = pf_unit_name(id);
            defineCommand("units.place." + std::to_string(id), name ? name : std::to_string(id), "Units/Unused and special units", {},
                          [id] { armUnit(id); }, [] { return haveDoc() && E().offer_unused_units; });
        }

    // ---- Select > By Kind: one item per pf_unit_group, in the core's order.
    for (int g = 0; pf_unit_group_name(g); ++g)
        defineCommand("select.kind." + std::to_string(g), pf_unit_group_name(g), "Select/By &kind", {}, [g] {
            E().SetTool(Tool::kSelect);
            E().SelectGroup(g, false);
            app().editorChanged();
        });

    // ---- the inspector: a double click on a unit, Enter, the map's context menu.
    defineCommand("unit.properties", "Unit &properties…", "", {"Enter"}, [] {
        if (!E().HasSelection()) return app().status(L"Select a unit first", 1);
        app().main->showPanel("inspector");
    },
        [] { return haveDoc() && E().HasSelection(); }, {}, false, pfe::KeyScope::Map);

    // ---- 1 to 8: the player, as the old client's accelerators had it.
    for (int p = 0; p < 8; ++p)
        defineCommand("units.owner." + std::to_string(p), "Player " + std::to_string(p + 1), "", {std::to_string(p + 1)}, [p] { ownerKey(p); },
                      haveDocument, {}, false, pfe::KeyScope::Map);
}

MoreCommands reg(addCommands);

}  // namespace

// ---- the player menus (Edit > Assign to Player, Select > By Player)

void giveToPlayer(int owner) { ownerKey(owner); }

void selectByPlayer(int owner) {
    Editor& e = E();
    e.SetMode(Mode::kUnit), e.SetTool(Tool::kSelect);
    const int n = e.SelectOwner(owner, false);
    const std::wstring who = whoIs(owner);
    app().status(n == 0 ? format(pfe::tr(L"%ls owns nothing on this map"), who.c_str())
                        : format(pfe::tr(n == 1 ? L"%d unit owned by %ls" : L"%d units owned by %ls"), n, who.c_str()),
                 n == 0);
    app().editorChanged();
}

std::string playerMenuLabel(int owner) {
    const char* name = pf_player_name(owner);
    return name ? std::string(name) : narrow(format(pfe::tr(L"Player %d"), owner + 1));
}

// ---- shared with the panels

const std::vector<int>& playerSlots() {
    static const std::vector<int> slots = [] {
        std::vector<int> s;
        for (int i = 0; i < PF_PLAYER_COUNT; ++i)
            if (pf_player_is_supported(i)) s.push_back(i);
        return s;
    }();
    return slots;
}

std::wstring playerLabel(int slot, const pf_map* map) {
    const char* name = pf_player_name(slot);
    std::wstring label = name ? widen(name) : format(pfe::tr(L"Player %d"), slot + 1);
    if (!map) return label;
    const int race = pf_map_race(map, slot);
    const wchar_t* raceName = race == PF_RACE_HUMAN ? pfe::tr(L"Human") : race == PF_RACE_ORC ? pfe::tr(L"Orc") : pfe::tr(L"Neutral");
    // The core names a slot "Player 1 (Red)"; the race belongs inside those brackets, because both answer the same
    // question about the slot.
    if (!label.empty() && label.back() == L')') label.insert(label.size() - 1, std::wstring(L", ") + raceName);
    else if (label.find(raceName) == std::wstring::npos) label += std::wstring(L" ") + raceName;
    return label;
}

std::vector<int> unitsInPaletteOrder(char lead, bool withUnused) {
    std::vector<int> ids;
    const char first = lead == 'o' ? 'o' : 'h';
    const char second = first == 'h' ? 'o' : 'h';
    for (char race : {first, second})
        for (const Kind& k : kKinds)
            for (int id = 0; id < PF_UNIT_COUNT; ++id)
                if (Editor::ListsUnit(id, withUnused) && pf_unit_race(id) == race && pf_unit_category(id) == k.category) ids.push_back(id);
    // Everything neutral: critters, mines, oil, the buildings you rescue.
    for (int id = 0; id < PF_UNIT_COUNT; ++id)
        if (Editor::ListsUnit(id, withUnused) && pf_unit_race(id) == 'n') ids.push_back(id);
    // Then the markers, which the runs above deliberately did not take.
    for (int id = 0; id < PF_UNIT_COUNT; ++id)
        if (Editor::ListsUnit(id, withUnused) && pf_unit_race(id) != 'n' && pf_unit_category(id) == PF_CATEGORY_SPECIAL) ids.push_back(id);
    return ids;
}

std::wstring unitGroupHeading(int type) {
    const char race = pf_unit_race(type);
    const int kind = pf_unit_category(type);
    // The start locations carry a race but are markers, so they are their own group rather than the tail of their side's.
    if (kind == PF_CATEGORY_SPECIAL && race != 'n') return pfe::tr(L"Markers");
    if (race == 'n') return pfe::tr(L"Neutral");
    for (const Kind& k : kKinds)
        if (k.category == kind) return std::wstring(race == 'o' ? pfe::tr(L"Orc ") : pfe::tr(L"Human ")) + k.heading;
    return pfe::tr(L"Neutral");
}

std::wstring& unitPaletteSearch() {
    static std::wstring query;
    return query;
}

bool unitMatchesSearch(int type, const std::wstring& query) {
    if (query.empty()) return true;
    const char* n = pf_unit_name(type);
    if (!n) return false;
    auto lowered = [](std::wstring s) {
        for (wchar_t& ch : s) ch = wchar_t(std::towlower(ch));
        return s;
    };
    return lowered(widen(n)).find(lowered(query)) != std::wstring::npos;
}

int paletteOwner(int type, int placingOwner) {
    // A red gold mine in the palette would be a promise the map will not keep.
    const int forced = pf_unit_default_owner(type);
    return forced >= 0 ? forced : placingOwner;
}

}  // namespace pfapp

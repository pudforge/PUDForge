// The Units list (StarDraft's OBJ-34, units_list.inc): every unit placed on the map in the map's order, with a search
// by the words of type and owner. A pick selects the units on the map and the view goes to the first; Enter or a
// double click opens the unit's properties; Delete and the undo keys are the map's, so they work from the list. The
// rows and the search are PUDForgeEditor/unit_tools.* (tested); this only shows them.

#include <algorithm>

#include "list_view.h"
#include "main_window.h"
#include "panel.h"
#include "text.h"
#include "text_field.h"
#include "theme.h"
#include "ui_icons.h"
#include "ui_text.h"
#include "unit_tools.h"

namespace pfapp {
namespace kit = ui::kit;

namespace {

class UnitsListPanel : public Panel {
public:
    UnitsListPanel() {
        add(search_, {});
        add(list_, {});
        search_.setPlaceholder(pfe::tr(L"Search by unit or player"));
        search_.onChange = [this] { refresh(); };
        list_.setMode(kit::SelectMode::Multiple);
        list_.setColumns({{pfe::tr(L"Unit"), 0}, {pfe::tr(L"Player"), 0}, {L"X", 40, kit::ColAlign::Right}, {L"Y", 40, kit::ColAlign::Right}});
        list_.cell = [this](int i, size_t k) { return cell(i, k); };
        list_.setEmptyHint(pfe::tr(L"None"));
        list_.onSelect = [this] { picked(); };
        list_.onActivate = [](int) { app().run("unit.properties"); };
    }
    std::string id() const override { return "unitsList"; }
    std::wstring title() const override { return pfe::tr(L"Unit List"); }
    int icon() const override { return int(UiIcon::Units); }
    void resized() override {
        const int pad = kit::px(6), fh = kit::px(28);
        search_.setFrame({pad, pad, width() - pad, pad + fh});
        list_.setFrame({0, pad * 2 + fh, width(), height()});
    }
    void mapChanged(bool) override { refresh(); }
    void refresh() override {
        Document* d = app().doc();
        rows_ = d ? pfe::unitsListRows(d->map, narrow(search_.text())) : std::vector<int>{};
        list_.setCount(int(rows_.size()));
        // The map's selection, shown: a click on the map or Select All shows here too.
        list_.clearSelection();
        int first = -1;
        if (Editor* e = app().ed())
            for (size_t i = 0; i < rows_.size(); ++i)
                if (e->selected().count(rows_[i])) {
                    list_.toggle(int(i));
                    if (first < 0) first = int(i);
                }
        if (first >= 0 && !picking_) list_.ensureVisible(first);
        list_.setEmptyHint(!d ? pfe::tr(L"None") : search_.text().empty() ? pfe::tr(L"None") : pfe::tr(L"None"));
        invalidate();
    }

private:
    std::wstring cell(int i, size_t k) const {
        Document* d = app().doc();
        if (!d || i < 0 || i >= int(rows_.size())) return {};
        pf_unit u{};
        if (pf_map_unit(d->map, rows_[size_t(i)], &u) != PF_OK) return {};
        switch (k) {
        case 0: {
            const char* n = pf_unit_name(u.type);
            return n ? widen(n) : std::to_wstring(u.type);
        }
        case 1: return widen(pfe::unitsListOwner(u.owner));
        case 2: return std::to_wstring(u.x);
        default: return std::to_wstring(u.y);
        }
    }

    void picked() {
        Editor* e = app().ed();
        if (!e) return;
        std::vector<int> units;
        for (int i : list_.selection())
            if (i >= 0 && i < int(rows_.size())) units.push_back(rows_[size_t(i)]);
        // The Units mode's Select tool, so the frames show and Delete, the arrows and the menu act on the pick.
        e->SetMode(Mode::kUnit);
        e->SetTool(Tool::kSelect);
        e->SelectIndices(units);
        picking_ = true;
        app().editorChanged();
        picking_ = false;
        pf_unit u{};
        if (!units.empty() && pf_map_unit(e->map(), units.front(), &u) == PF_OK) {
            int fw = 1, fh = 1;
            pf_map_unit_footprint(e->map(), u.type, &fw, &fh);
            app().main->mapView().centreOn(u.x + fw / 2, u.y + fh / 2);
            app().viewChanged();
        }
    }

    kit::TextField search_;
    kit::ListView list_;
    std::vector<int> rows_;
    bool picking_ = false;
};

}  // namespace

std::unique_ptr<Panel> makeUnitsListPanel() { return std::make_unique<UnitsListPanel>(); }

}  // namespace pfapp

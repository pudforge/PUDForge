// The Locations panel: the map's locations by name, as the Units list has its units. A pick selects them on the map and
// the view goes to the first; a double click renames it. A press in the panel puts the map in Locations mode, as each
// palette does with its own.

#include <algorithm>
#include <cwctype>

#include "list_view.h"
#include "location_tool.h"
#include "main_window.h"
#include "panel.h"
#include "text.h"
#include "text_field.h"
#include "theme.h"
#include "tips.h"
#include "triggers_ui.h"
#include "ui_icons.h"
#include "ui_text.h"

namespace pfapp {
namespace kit = ui::kit;
namespace trig = pfe::triggers;

namespace {

class LocationsPanel : public Panel {
public:
    LocationsPanel() {
        add(search_, {});
        add(list_, {});
        search_.setPlaceholder(pfe::tr(L"Search locations"));
        search_.onChange = [this] { refresh(); };
        list_.setMode(kit::SelectMode::Multiple);
        list_.setColumns({{pfe::tr(L"Location"), 0}, {pfe::tr(L"Position"), 72, kit::ColAlign::Right}, {pfe::tr(L"Size"), 72, kit::ColAlign::Right}});
        list_.cell = [this](int i, size_t k) { return cell(i, k); };
        list_.setEmptyHint(pfe::tr(L"None"));
        list_.onSelect = [this] { picked(); };
        list_.onActivate = [](int) { app().run("unit.properties"); };  // (in Locations mode: the name)
        list_.onContext = [this](int, draw::Point at) {
            if (Document* d = app().doc()) contextMenu(list_, at, locationMenu(*d), pfe::tr(L"the location list"));
        };
    }
    std::string id() const override { return "locations"; }
    std::wstring title() const override { return pfe::tr(L"Locations"); }
    int icon() const override { return int(UiIcon::Locations); }
    void resized() override {
        const int pad = kit::px(6), fh = kit::px(28);
        search_.setFrame({pad, pad, width() - pad, pad + fh});
        list_.setFrame({0, pad * 2 + fh, width(), height()});
    }
    void refresh() override {
        Document* d = app().doc();
        const std::wstring want = lower(search_.text());
        rows_.clear();
        if (const auto doc = d ? mapTriggers(*d) : nullptr)
            for (const trig::Location& l : doc->locations)
                if (want.empty() || lower(widen(l.name)).find(want) != std::wstring::npos) rows_.push_back(l);
        list_.setCount(int(rows_.size()));
        list_.clearSelection();
        int first = -1;
        if (d)
            for (size_t i = 0; i < rows_.size(); ++i)
                if (selectedLocations(*d).count(rows_[i].id)) {
                    list_.toggle(int(i));
                    if (first < 0) first = int(i);
                }
        if (first >= 0 && !picking_) list_.ensureVisible(first);
        invalidate();
    }

private:
    static std::wstring lower(std::wstring s) {
        std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) { return wchar_t(std::towlower(wint_t(c))); });
        return s;
    }
    std::wstring cell(int i, size_t k) const {
        if (i < 0 || i >= int(rows_.size())) return {};
        const trig::Location& l = rows_[size_t(i)];
        if (k == 0) return widen(l.name);
        return k == 1 ? format(L"%d, %d", l.left, l.top) : format(L"%d x %d", l.right - l.left, l.bottom - l.top);
    }
    void picked() {
        Document* d = app().doc();
        if (!d) return;
        std::vector<trig::Location> picks;
        for (int i : list_.selection())
            if (i >= 0 && i < int(rows_.size())) picks.push_back(rows_[size_t(i)]);
        d->locations.clear();
        for (const trig::Location& l : picks) d->locations.insert(l.id);
        picking_ = true;
        d->ed->SetTool(Tool::kLocation);
        app().editorChanged();
        picking_ = false;
        if (picks.empty()) return;
        app().main->mapView().centreOn((picks[0].left + picks[0].right) / 2, (picks[0].top + picks[0].bottom) / 2);
        app().viewChanged();
    }

    kit::TextField search_;
    kit::ListView list_;
    std::vector<trig::Location> rows_;
    bool picking_ = false;
};

}  // namespace

std::unique_ptr<Panel> makeLocationsPanel() { return std::make_unique<LocationsPanel>(); }

}  // namespace pfapp

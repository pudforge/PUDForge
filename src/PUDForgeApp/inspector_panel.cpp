// The inspector: the selected unit up close (what it is, where it stands, whose it is, and the one number the format
// keeps per unit), or what a selection of several has in common; with nothing selected, the map (overview_card.h). Changes apply as they are made, each one undo step.

#include <algorithm>
#include <cwctype>
#include <set>

#include "map_window.h"
#include "overview_card.h"
#include "button.h"
#include "dropdown.h"
#include "form.h"
#include "panel.h"
#include "res/ui_icons.h"
#include "text.h"
#include "text_field.h"
#include "theme.h"
#include "ui_text.h"
#include "unit_icons.h"

namespace pfapp {
namespace kit = ui::kit;
using draw::Rect;

namespace {

constexpr int kIconSide = 48;

class InspectorPanel : public Panel {
public:
    InspectorPanel() {
        form_.setLabelWidth(64);
        owner_.onChange = [this](int row) { setOwner(row); };
        state_.setItems({{pfe::tr(L"Active")}, {pfe::tr(L"Passive")}});
        state_.onChange = [this](int row) { setActive(row == 0); };
        state_.setTip(pfe::tr(L"Active units act on their own, passive units wait"));
        owner_.setTip(pfe::tr(L"The player that owns the selected units"));
        owner_.setPlaceholder(pfe::tr(L"Mixed"));
        state_.setPlaceholder(pfe::tr(L"Mixed"));
        amount_.setTip(pfe::tr(L"The gold or oil that the selected mines and patches hold (Enter applies it)"));
        typeProps_.setTip(pfe::tr(L"The properties of every unit of this type, in Map Properties"));
        amount_.setFilter([](wchar_t ch) { return std::iswdigit(ch) != 0; });
        amount_.setMaxLength(7);
        amount_.onEnter = [this] { setAmount(); };
        amount_.onFocusLost = [this] { setAmount(); };
        // Leaves the inspector for the sheet about every unit of this type, so it is named after the type.
        typeProps_.onClick = [this] {
            const int type = first_.type;
            app().later([type] { showMapWindow(kPageUnits, type); });
        };
        add(form_, {});
        add(typeProps_, {});
        add(overview_, {});
    }

    std::string id() const override { return "inspector"; }
    std::wstring title() const override { return pfe::tr(L"Inspector"); }
    int icon() const override { return int(UiIcon::Info); }

    void resized() override { layout(); }
    void layout() {
        overview_.setFrame({0, 0, width(), height()});
        const int pad = kit::px(8);
        const int top = pad + kit::px(kIconSide) + pad;
        form_.setFrame({pad, top, std::max(pad, width() - pad), top + form_.contentHeight()});
        const int by = top + form_.contentHeight() + pad;
        typeProps_.setFrame({pad, by, std::max(pad, width() - pad), by + kit::px(kit::kButtonH)});
    }

    void paint(draw::Canvas& c) override {
        const kit::Theme& t = kit::theme();
        c.fill({0, 0, width(), height()}, t.panel);
        Editor* e = app().ed();
        const Rect all{0, 0, width(), height()};
        if (!e) return c.text(all, L"None", t.faint, draw::kCenter | draw::kMiddle);
        if (units_.empty()) return;  // (the overview covers it)
        form_.layout(c);
        layout();
        const int pad = kit::px(8), side = kit::px(kIconSide);
        const Rect box{pad, pad, pad + side, pad + side};
        c.fill(box, t.ctl);
        c.pushClip(box);
        drawUnitIcon(c, box, first_.type, first_.owner);
        c.popClip();
        const Rect text{box.right + pad, box.top, width() - pad, box.bottom};
        c.text({text.left, text.top, text.right, text.top + side / 2}, headline_, t.text, draw::kLeft | draw::kBottom | draw::kEllipsis);
        c.text({text.left, text.top + side / 2 + kit::px(2), text.right, text.bottom}, subline_, t.dim, draw::kLeft | draw::kEllipsis);
    }

    void refresh() override {
        Editor* e = app().ed();
        units_.clear();
        if (e && e->map())
            for (int i : e->selected()) {
                pf_unit u{};
                if (pf_map_unit(e->map(), i, &u) == PF_OK) units_.push_back({i, u});
            }
        form_.setVisible(!units_.empty());
        overview_.setVisible(units_.empty() && e && e->map());
        overview_.refresh();
        typeProps_.setVisible(false);
        if (units_.empty()) return invalidate();
        first_ = units_.front().u;
        const bool single = units_.size() == 1;

        // The one number the format keeps per unit is an amount on a resource and active or passive on anything else;
        // editing one as the other quietly wipes the oil, so the rows follow what is selected.
        const bool amount = single && pf_unit_value_is_amount(first_.type);
        const bool flags = std::any_of(units_.begin(), units_.end(), [](const Sel& s) { return !pf_unit_value_is_amount(s.u.type); });
        const int shape = (single ? 1 : 0) | (amount ? 2 : 0) | (flags ? 4 : 0);

        std::set<int> types, owners, states;
        for (const Sel& s : units_) {
            types.insert(s.u.type), owners.insert(s.u.owner);
            if (!pf_unit_value_is_amount(s.u.type)) states.insert(pf_unit_value_is_passive(s.u.value) ? 0 : 1);
        }
        const char* name = pf_unit_name(first_.type);
        if (single) {
            headline_ = name ? widen(name) : L"unknown";
            subline_ = format(pfe::tr(L"Standing at %d, %d"), first_.x, first_.y);
        } else {
            headline_ = plural(int(units_.size()), L"unit", L"units") + L" selected";
            subline_ = types.size() == 1 && name ? widen(name) : plural(int(types.size()), L"kind", L"kinds");
        }

        const pf_map* map = e->map();
        std::vector<int> races;
        for (int s : playerSlots()) races.push_back(pf_map_race(map, s));
        if (races != shownRaces_) {
            shownRaces_ = races;
            std::vector<kit::DropdownItem> items;
            for (int s : playerSlots()) {
                kit::DropdownItem it;
                it.label = playerLabel(s, map);
                const uint32_t rgb = pf_player_color(s);
                it.swatch = draw::rgb(int(rgb >> 16 & 255), int(rgb >> 8 & 255), int(rgb & 255));
                items.push_back(std::move(it));
            }
            owner_.setItems(std::move(items));
        }
        const auto& slots = playerSlots();
        const auto at = owners.size() == 1 ? std::find(slots.begin(), slots.end(), *owners.begin()) : slots.end();
        // A unit under a slot the game does not support still says so, rather than showing a player it is not.
        owner_.setValue(at == slots.end() ? -1 : int(at - slots.begin()));
        state_.setValue(states.size() == 1 ? (*states.begin() ? 0 : 1) : -1);
        if (amount && !amount_.hasFocus()) amount_.setText(std::to_wstring(pf_resource_amount(first_.value)));

        if (shape != shape_ || (amount && first_.type != amountType_)) {
            shape_ = shape, amountType_ = amount ? first_.type : -1;
            form_.clear();
            form_.addRow(pfe::tr(L"Player"), owner_);
            if (flags) form_.addRow(pfe::tr(L"State"), state_);
            if (amount) {
                // The game names it per resource ("Gold Left:"), which only answers with the game's strings installed.
                char label[64] = {};
                pf_resource_label(pf_unit_resource(first_.type), label, int(sizeof label));
                std::wstring l = label[0] ? widen(label) : std::wstring(pfe::tr(L"Amount"));
                if (!l.empty() && l.back() == L':') l.pop_back();
                form_.addRow(l, amount_);
                // In gold, as the game and the statistics count it; the file keeps it in 2,500s, which is why a typed
                // number can come back rounded, so the note says so before it happens.
                form_.addNote(format(pfe::tr(L"In steps of 2,500. Other amounts round to the nearest. A new one is placed with %lld."),
                                     (long long)pf_resource_amount(pf_unit_default_value(first_.type))));
            }
            if (!single && !flags) form_.addNote(pfe::tr(L"Resources keep their amounts. Select one at a time to change it."));
        }
        // One type: the button names it. Several: there is no one sheet row to name.
        typeProps_.setVisible(types.size() == 1 && app().commands.find("map.units") != nullptr);
        typeProps_.setText(format(pfe::tr(L"%ls unit properties"), name ? widen(name).c_str() : pfe::tr(L"Unknown")));
        layout();
        invalidate();
    }

private:
    struct Sel {
        int index;
        pf_unit u;
    };

    void updated(int index) {
        Editor* e = app().ed();
        pf_unit after{};
        if (index >= 0 && pf_map_unit(e->map(), index, &after) == PF_OK) {
            // The name the unit answers to now, which handing it to the other race may have changed.
            const char* n = pf_unit_name(after.type);
            app().status(format(pfe::tr(L"Updated %ls"), n ? widen(n).c_str() : L""));
        }
        app().mapEdited();
        app().editorChanged();
    }

    void setOwner(int row) {
        Editor* e = app().ed();
        const auto& slots = playerSlots();
        if (!e || units_.empty() || row < 0 || row >= int(slots.size())) return;
        const int owner = slots[size_t(row)];
        if (units_.size() == 1) {
            // Through the editor: giving a unit to a player of the other race can change what the unit is.
            return updated(e->SetUnitOwnerAndValue(units_[0].index, owner, units_[0].u.value));
        }
        const int n = int(units_.size());
        if (!e->SetSelectedOwner(owner)) {
            if (!e->last_refusal.empty()) app().status(widen(e->last_refusal), 1);
            return refresh();
        }
        const char* who = pf_player_name(owner);
        app().status(format(n == 1 ? pfe::tr(L"Gave %d unit to %ls") : pfe::tr(L"Gave %d units to %ls"), n, who ? widen(who).c_str() : pfe::tr(L"that player")));
        app().mapEdited();
        app().editorChanged();
    }

    void setActive(bool active) {
        Editor* e = app().ed();
        if (!e || units_.empty()) return;
        if (units_.size() == 1) return updated(e->SetUnitOwnerAndValue(units_[0].index, units_[0].u.owner, active ? PF_UNIT_ACTIVE : PF_UNIT_PASSIVE));
        // Resources are left alone: their value is an amount, not a flag.
        if (e->SetSelectedActivity(active ? 1 : 0)) {
            app().status(active ? pfe::tr(L"Set the units active") : pfe::tr(L"Set the units passive"));
            app().mapEdited();
            app().editorChanged();
        }
    }

    void setAmount() {
        Editor* e = app().ed();
        if (!e || units_.size() != 1 || !pf_unit_value_is_amount(units_[0].u.type)) return;
        const std::wstring& t = amount_.text();
        if (t.empty()) return refresh();
        const int value = std::clamp(pf_resource_value(std::stoll(t)), 0, 0xFFFF);
        if (value == units_[0].u.value) {
            // Rounded to the same step: show the amount the file will really hold.
            amount_.setText(std::to_wstring(pf_resource_amount(value)));
            return;
        }
        updated(e->SetUnitOwnerAndValue(units_[0].index, units_[0].u.owner, value));
        amount_.setText(std::to_wstring(pf_resource_amount(value)));
    }

    OverviewCard overview_;
    kit::Form form_;
    kit::Dropdown owner_, state_;
    kit::TextField amount_;
    kit::Button typeProps_{L"", kit::Tone::Normal, nullptr};
    std::vector<Sel> units_;
    pf_unit first_{};
    std::wstring headline_, subline_;
    std::vector<int> shownRaces_;
    int shape_ = -1, amountType_ = -1;
};

}  // namespace

std::unique_ptr<Panel> makeInspectorPanel() { return std::make_unique<InspectorPanel>(); }

}  // namespace pfapp

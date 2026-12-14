// The rules editor (rules_editor.h). Every row is rebuilt when the rules change shape (a condition added, removed or
// of another kind); a value changed in place changes only the rules. The rebuild waits for the event that asked for
// it to end, so a button never deletes itself while it is being clicked.

#include "mods/rules_editor.h"

#include <algorithm>

#include "app.h"
#include "button.h"
#include "check_box.h"
#include "dropdown.h"
#include "label.h"
#include "text.h"
#include "text_field.h"
#include "theme.h"
#include "ui_text.h"

namespace pfapp {
namespace mods = pfe::mods;
namespace kit = ui::kit;
using draw::Rect;

namespace {

std::wstring trText(const std::string& english) {
    const std::wstring en = widen(english);
    return pfe::tr(en.c_str());
}

constexpr int kRowH = 34, kIndent = 28;

const mods::ConditionKind kKinds[] = {mods::ConditionKind::OwnCount,  mods::ConditionKind::OwnUnits, mods::ConditionKind::EnemyHasNone,
                                      mods::ConditionKind::UnitAlive, mods::ConditionKind::PlayerEliminated, mods::ConditionKind::Kills,
                                      mods::ConditionKind::Razings,   mods::ConditionKind::Rescued,  mods::ConditionKind::Delivered,
                                      mods::ConditionKind::Resource};

const wchar_t* kindLabel(mods::ConditionKind k) {
    switch (k) {
    case mods::ConditionKind::OwnCount: return L"Owns (scoreboard count)";
    case mods::ConditionKind::OwnUnits: return L"Has alive";
    case mods::ConditionKind::EnemyHasNone: return L"No enemy owns any";
    case mods::ConditionKind::UnitAlive: return L"Has one alive";
    case mods::ConditionKind::PlayerEliminated: return L"Is out of the game";
    case mods::ConditionKind::Kills: return L"Has killed";
    case mods::ConditionKind::Razings: return L"Has razed";
    case mods::ConditionKind::Rescued: return L"Has rescued";
    case mods::ConditionKind::Delivered: return L"Brought to the Circle of Power";
    case mods::ConditionKind::Resource: return L"Holds";
    }
    return L"";
}

bool hasCounter(mods::ConditionKind k) {
    return k == mods::ConditionKind::OwnCount || k == mods::ConditionKind::OwnUnits || k == mods::ConditionKind::EnemyHasNone ||
           k == mods::ConditionKind::UnitAlive || k == mods::ConditionKind::Resource;
}
bool hasPlayer(mods::ConditionKind k) { return k != mods::ConditionKind::EnemyHasNone; }
bool hasCount(mods::ConditionKind k) {
    return k != mods::ConditionKind::EnemyHasNone && k != mods::ConditionKind::UnitAlive && k != mods::ConditionKind::PlayerEliminated;
}

const std::vector<mods::Counter>& countersFor(mods::ConditionKind k) {
    static const std::vector<mods::Counter> none;
    if (k == mods::ConditionKind::Resource) return mods::resourceCatalog();
    if (k == mods::ConditionKind::OwnUnits) return mods::unitTypeCatalog();
    return hasCounter(k) ? mods::counterCatalog() : none;
}

std::wstring numberText(int n) { return std::to_wstring(n); }

int parseCount(const std::wstring& t, int fallback) {
    try {
        size_t used = 0;
        const int v = std::stoi(t, &used);
        return used == t.size() ? v : fallback;
    } catch (...) {
        return fallback;
    }
}

}  // namespace

// One line of the editor: its views and where it is indented.
struct RulesEditor::Row {
    int indent = 0;
    int height = kRowH;
    std::vector<std::pair<draw::View*, int>> parts;  // a view and its width (0: the rest of the line)
    std::wstring heading;                              // a heading row: its text, painted
};

RulesEditor::RulesEditor() { rebuild(); }
RulesEditor::~RulesEditor() = default;

void RulesEditor::setRules(const mods::ScenarioRules& rules) {
    rules_ = rules;
    rebuild();
}

void RulesEditor::setMap(std::shared_ptr<const mods::MapFacts> map) {
    map_ = std::move(map);
    rebuild();
}

mods::ConditionSet& RulesEditor::setAt(int side, int group) {
    mods::ConditionSet& s = side == 0 ? rules_.victory : rules_.defeat;
    return group < 0 ? s : s.groups[size_t(group)];
}

void RulesEditor::changed(bool structure) {
    if (onChange) onChange();
    if (!structure) return findings();  // (the rows stay: the field being typed in keeps its focus)
    if (rebuildQueued_) return;
    rebuildQueued_ = true;
    app().later([this] {
        rebuildQueued_ = false;
        rebuild();
    });
}

void RulesEditor::rebuild() {
    for (auto& v : owned_) remove(*v);
    owned_.clear();
    rows_.clear();
    rowsEdit_ = ownedEdit_ = 0;
    const auto own = [this](std::unique_ptr<draw::View> v) {
        draw::View* raw = v.get();
        add(*raw, {});
        owned_.push_back(std::move(v));
        return raw;
    };
    const auto matchBox = [&](int side, int group) {
        auto d = std::make_unique<kit::Dropdown>(std::vector<kit::DropdownItem>{{pfe::tr(L"when all of these hold")}, {pfe::tr(L"when any of these holds")}},
                                                 setAt(side, group).match);
        d->setTip(pfe::tr(L"All: every condition must hold. Any: one is enough."));
        d->onChange = [this, side, group](int v) {
            setAt(side, group).match = v;
            changed(false);
        };
        return own(std::move(d));
    };

    for (int side = 0; side < 2; ++side) {
        auto head = std::make_unique<Row>();
        head->heading = side == 0 ? pfe::tr(L"Won when") : pfe::tr(L"Lost when");
        head->parts.push_back({matchBox(side, -1), 220});
        rows_.push_back(std::move(head));

        const auto conditionRows = [&](int group, int indent) {
            mods::ConditionSet& set = setAt(side, group);
            for (size_t i = 0; i < set.conditions.size(); ++i) {
                const mods::Condition& c = set.conditions[i];
                const auto kind = mods::ConditionKind(c.kind);
                auto row = std::make_unique<Row>();
                row->indent = indent;
                const auto at = [this, side, group, i]() -> mods::Condition& { return setAt(side, group).conditions[i]; };

                std::vector<kit::DropdownItem> kinds;
                int kindValue = 0;
                for (size_t k = 0; k < std::size(kKinds); ++k) {
                    kinds.push_back({pfe::tr(kindLabel(kKinds[k]))});
                    if (kKinds[k] == kind) kindValue = int(k);
                }
                auto kindBox = std::make_unique<kit::Dropdown>(kinds, kindValue);
                kindBox->onChange = [this, at](int v) {
                    mods::Condition& c = at();
                    c.kind = int(kKinds[size_t(v)]);
                    const auto& list = countersFor(mods::ConditionKind(c.kind));
                    if (list.empty()) c.counter.reset();
                    else if (!c.counter || !std::any_of(list.begin(), list.end(), [&](const mods::Counter& x) { return x.name == *c.counter; }))
                        c.counter = list.front().name;
                    changed(true);
                };
                row->parts.push_back({own(std::move(kindBox)), 230});

                if (hasPlayer(kind)) {
                    std::vector<kit::DropdownItem> players{{pfe::tr(L"You")}, {pfe::tr(L"Anyone")}};
                    for (int p = 0; p < 16; ++p) players.push_back({widen(mods::playerLabel(p))});
                    const int pv = !c.player ? 0 : c.isAnyPlayer() ? 1 : std::clamp(*c.player, 0, 15) + 2;
                    auto playerBox = std::make_unique<kit::Dropdown>(players, pv);
                    playerBox->setTip(pfe::tr(L"Whose: you, whoever it is, or one player by the color the game gives it"));
                    playerBox->onChange = [this, at](int v) {
                        mods::Condition& c = at();
                        if (v == 0) c.player.reset();
                        else c.player = v == 1 ? mods::Condition::kAnyPlayer : v - 2;
                        changed(false);
                    };
                    row->parts.push_back({own(std::move(playerBox)), 160});
                }
                if (hasCount(kind)) {
                    auto op = std::make_unique<kit::Dropdown>(
                        std::vector<kit::DropdownItem>{{pfe::tr(L"at least")}, {pfe::tr(L"at most")}, {pfe::tr(L"exactly")}}, c.op);
                    op->onChange = [this, at](int v) {
                        at().op = v;
                        changed(false);
                    };
                    row->parts.push_back({own(std::move(op)), 100});
                    auto count = std::make_unique<kit::TextField>();
                    count->setText(numberText(c.count));
                    count->setTip(pfe::tr(L"How many"));
                    kit::TextField* raw = count.get();
                    count->onChange = [this, at, raw] {
                        at().count = parseCount(raw->text(), at().count);
                        changed(false);
                    };
                    row->parts.push_back({own(std::move(count)), 64});
                }
                if (kind == mods::ConditionKind::Delivered) {
                    auto heroes = std::make_unique<kit::TextField>();
                    heroes->setText(numberText(c.heroes));
                    heroes->setTip(pfe::tr(L"How many of them must be heroes"));
                    kit::TextField* raw = heroes.get();
                    heroes->onChange = [this, at, raw] {
                        at().heroes = parseCount(raw->text(), at().heroes);
                        changed(false);
                    };
                    row->parts.push_back({own(std::move(heroes)), 64});
                }
                const auto& list = countersFor(kind);
                if (!list.empty()) {
                    std::vector<kit::DropdownItem> items;
                    std::vector<int> index;  // item -> catalogue entry (-1: a heading)
                    std::string section;
                    int value = -1;
                    for (size_t k = 0; k < list.size(); ++k) {
                        if (list[k].group != section && !list[k].group.empty()) {
                            section = list[k].group;
                            kit::DropdownItem h{trText(section)};
                            h.heading = true;
                            items.push_back(h), index.push_back(-1);
                        }
                        if (c.counter && list[k].name == *c.counter) value = int(items.size());
                        items.push_back({trText(list[k].label)}), index.push_back(int(k));
                    }
                    if (value < 0 && c.counter) {  // a counter this version does not know: kept, and shown as it is
                        value = int(items.size());
                        items.push_back({widen(*c.counter)}), index.push_back(-2);
                    }
                    auto counter = std::make_unique<kit::Dropdown>(items, value);
                    counter->searchable = true;
                    counter->onChange = [this, at, index, kind](int v) {
                        if (index[size_t(v)] < 0) return;
                        at().counter = countersFor(kind)[size_t(index[size_t(v)])].name;
                        changed(false);
                    };
                    row->parts.push_back({own(std::move(counter)), 0});
                }
                auto invert = std::make_unique<kit::CheckBox>(pfe::tr(L"Not"), c.invert, [this, at](bool on) {
                    at().invert = on;
                    changed(false);
                });
                invert->setTip(pfe::tr(L"The condition holds when this is not so"));
                row->parts.push_back({own(std::move(invert)), 64});
                auto drop = std::make_unique<kit::Button>(pfe::tr(L"Remove"), kit::Tone::Normal, [this, side, group, i] {
                    auto& list = setAt(side, group).conditions;
                    list.erase(list.begin() + std::ptrdiff_t(i));
                    changed(true);
                });
                drop->setTip(pfe::tr(L"Remove this condition"));
                row->parts.push_back({own(std::move(drop)), 84});
                rows_.push_back(std::move(row));
            }
            auto buttons = std::make_unique<Row>();
            buttons->indent = indent;
            auto addOne = std::make_unique<kit::Button>(pfe::tr(L"Add condition"), kit::Tone::Normal, [this, side, group] {
                mods::Condition c;
                c.kind = int(mods::ConditionKind::OwnCount);
                c.counter = mods::counterCatalog().front().name;
                setAt(side, group).conditions.push_back(c);
                changed(true);
            });
            addOne->setTip(side == 0 ? pfe::tr(L"Add a condition to winning") : pfe::tr(L"Add a condition to losing"));
            buttons->parts.push_back({own(std::move(addOne)), 130});
            if (group < 0) {
                auto addGroup = std::make_unique<kit::Button>(pfe::tr(L"Add group"), kit::Tone::Normal, [this, side] {
                    mods::ConditionSet& s = setAt(side, -1);
                    mods::ConditionSet g;
                    g.match = int(mods::Match::Any);
                    s.groups.push_back(g);
                    s.hasGroups = true;
                    changed(true);
                });
                addGroup->setTip(pfe::tr(L"Add conditions in brackets, with all or any of their own"));
                buttons->parts.push_back({own(std::move(addGroup)), 110});
            } else {
                auto dropGroup = std::make_unique<kit::Button>(pfe::tr(L"Remove group"), kit::Tone::Normal, [this, side, group] {
                    auto& groups = setAt(side, -1).groups;
                    groups.erase(groups.begin() + group);
                    changed(true);
                });
                dropGroup->setTip(pfe::tr(L"Remove these brackets and their conditions"));
                buttons->parts.push_back({own(std::move(dropGroup)), 130});
            }
            rows_.push_back(std::move(buttons));
        };
        conditionRows(-1, 0);
        for (size_t g = 0; g < setAt(side, -1).groups.size(); ++g) {
            auto gh = std::make_unique<Row>();
            gh->indent = kIndent;
            gh->heading = format(pfe::tr(L"Group %d, holds"), int(g) + 1);
            gh->parts.push_back({matchBox(side, int(g)), 220});
            rows_.push_back(std::move(gh));
            conditionRows(int(g), kIndent);
        }
    }

    rowsEdit_ = rows_.size(), ownedEdit_ = owned_.size();
    findings();
}

void RulesEditor::findings() {
    // What the validator finds, against the map when there is one: the rows after the editing ones, made again.
    for (size_t i = ownedEdit_; i < owned_.size(); ++i) remove(*owned_[i]);
    rows_.resize(rowsEdit_);
    owned_.resize(ownedEdit_);
    const auto own = [this](std::unique_ptr<draw::View> v) {
        draw::View* raw = v.get();
        add(*raw, {});
        owned_.push_back(std::move(v));
        return raw;
    };
    auto head = std::make_unique<Row>();
    head->heading = pfe::tr(L"Checked against the map");
    rows_.push_back(std::move(head));
    const std::vector<mods::Finding> findings = mods::validateRules(rules_, map_.get());
    const auto note = [&](const std::wstring& text, kit::LabelTone tone) {
        auto l = std::make_unique<kit::Label>();
        l->setText(text);
        l->setWrap(true);
        l->setTone(tone);
        auto row = std::make_unique<Row>();
        row->height = 22 * (1 + int(text.size()) / 110);
        row->parts.push_back({own(std::move(l)), 0});
        rows_.push_back(std::move(row));
    };
    if (!map_) note(pfe::tr(L"The mission's map could not be read, so only the rules themselves are checked."), kit::LabelTone::Dim);
    if (findings.empty()) note(pfe::tr(L"None"), kit::LabelTone::Dim);
    for (const mods::Finding& f : findings)
        note(trText(f.message), f.level == mods::FindingLevel::Problem ? kit::LabelTone::Bad : f.level == mods::FindingLevel::Warning ? kit::LabelTone::Warn
                                                                                                                                      : kit::LabelTone::Dim);
    place();
    invalidate();
}

void RulesEditor::place() {
    int y = 0;
    const int W = width(), gap = kit::px(8);
    for (auto& row : rows_) {
        const int h = kit::px(row->height);
        int x = kit::px(row->indent);
        if (!row->heading.empty()) x += kit::px(120);
        int fixed = 0;
        for (const auto& [v, w] : row->parts) fixed += kit::px(w) + gap;
        const int rest = std::max(kit::px(120), W - x - fixed);
        const int fh = kit::px(kit::kFieldH);
        for (const auto& [v, w] : row->parts) {
            const int pw = w ? kit::px(w) : rest;
            const bool text = dynamic_cast<kit::Label*>(v) != nullptr;
            v->setFrame(text ? Rect{x, y, x + pw, y + h} : Rect{x, y + (h - fh) / 2, x + pw, y + (h - fh) / 2 + fh});
            x += pw + gap;
        }
        y += h;
    }
    needed_ = y + kit::px(8);
}

void RulesEditor::paint(draw::Canvas& c) {
    const kit::Theme& t = kit::theme();
    int y = 0;
    for (auto& row : rows_) {
        const int h = kit::px(row->height);
        if (!row->heading.empty()) {
            const bool top = row->indent == 0;
            const draw::Font was = top ? c.setFont(c.font(draw::FontDesc{draw::Face::Ui, kit::px(14), true})) : draw::Font{};
            // (a heading with nothing beside it has the width)
            const int right = row->parts.empty() ? width() : kit::px(row->indent) + kit::px(116);
            c.text({kit::px(row->indent), y, right, y + h}, row->heading, top ? t.text : t.dim,
                   draw::kMiddle | draw::kEllipsis);
            if (top) c.setFont(was);
        }
        y += h;
    }
}

}  // namespace pfapp

// What a block looks like: its sentence, and the rows that edit it. Both come from the block's arguments
// (triggers_blocks.cpp), so a new condition or action needs nothing here.

#include <algorithm>

#include "pudforge/pudforge.h"
#include "triggers_schema.h"
#include "ui_text.h"

namespace pfe::triggers {

using namespace detail;
using Kind = Value::Kind;

namespace {

std::wstring wordText(const Words& w, std::string_view id) {
    for (const Word& x : w)
        if (id == x.id) return tr(x.name);
    return wide(id);
}
std::wstring unitText(int64_t type) {
    const char* name = type >= 0 && type < kUnitTypes ? pf_unit_name(int(type)) : nullptr;
    return name ? wide(name) : say(tr(L"Unit type %ls"), {std::to_wstring(type)});
}
std::wstring upgradeText(int64_t id) {
    const char* name = id >= 0 && id < kUpgrades ? pf_upgrade_name(int(id)) : nullptr;
    return name ? wide(name) : say(tr(L"Upgrade %ls"), {std::to_wstring(id)});
}
std::wstring locationText(const Names& n, int64_t id) {
    if (id == 0) return tr(L"Anywhere");
    const auto it = n.locations.find(int(id));
    return it != n.locations.end() ? wide(it->second) : say(tr(L"Location %ls"), {std::to_wstring(id)});
}
std::wstring switchText(const Names& n, int64_t id) {
    const auto it = n.switches.find(int(id));
    return it != n.switches.end() ? wide(it->second) : say(tr(L"Switch %ls"), {std::to_wstring(id)});
}
std::wstring nothing() { return tr(L"(not set)"); }

std::wstring valueText(const Names& n, const Arg& a, const Value& v);

std::wstring keyText(const Names& n, const std::vector<Arg>& args, const Value& v, const char* key) {
    for (const Arg& a : args)
        if (std::string_view(a.key) == key) {
            const Value* x = v.get(key);
            return x ? valueText(n, a, *x) : a.def ? valueText(n, a, defaultOf(a)) : nothing();
        }
    return {};
}

// A variable, or a unit variable, with its player: "score of Player 1".
std::wstring scopedText(const Names& n, const std::vector<Arg>& args, const Value& v) {
    const std::wstring name = keyText(n, args, v, "var"), who = keyText(n, args, v, "player");
    return who.empty() ? name : say(tr(L"%ls of %ls"), {name, who});
}

std::wstring selectionText(const Names& n, const std::vector<Arg>& args, const Value& v) {
    const Value* count = v.get("count");
    const Value* unit = v.get("unit");
    const bool all = !count || (count->integer() && *count->integer() == 0);
    // The groups read as part of the sentence: "all units", not "all Any unit".
    std::wstring what = keyText(n, args, v, "unit");
    if (unit && unit->is(Kind::String)) {
        static const Words kMany = {{"any", L"units"}, {"men", L"men"}, {"buildings", L"buildings"}, {"workers", L"workers"}};
        what = wordText(kMany, unit->text);
    }
    std::wstring out = say(tr(L"%ls %ls of %ls"), {all ? std::wstring(tr(L"all")) : keyText(n, args, v, "count"), what, keyText(n, args, v, "player")});
    if (const Value* l = v.get("location"); l && l->text != "0") out = say(tr(L"%ls at %ls"), {out, keyText(n, args, v, "location")});
    if (const Value* w = v.get("where"); w && !w->items.empty())
        out = say(w->items.size() == 1 ? tr(L"%ls with %ls filter") : tr(L"%ls with %ls filters"), {out, std::to_wstring(w->items.size())});
    return out;
}

std::wstring valueText(const Names& n, const Arg& a, const Value& v) {
    const auto inner = [&] {
        bool known = false;
        return argsIn(n, a, v, known);
    };
    const int64_t number = v.integer().value_or(0);
    switch (a.type) {
    case T::Choice: return wordText(*a.words, v.text);
    case T::Bool: return a.words ? wordText(*a.words, v.flag ? "true" : "false") : std::wstring();
    case T::Player:
    case T::Players: return playerText(v.text);
    case T::UnitFilter:
        if (v.is(Kind::String)) return wordText(kFilterWords, v.text);
        return unitText(number);
    case T::UnitType: return unitText(number);
    case T::Upgrade: return upgradeText(number);
    case T::Location: return number == 0 && a.lo > 0 ? nothing() : locationText(n, number);
    case T::Switch: return switchText(n, number);
    case T::Text:
    case T::Lines: {
        std::string one = v.text;
        std::replace(one.begin(), one.end(), '\n', ' ');
        return L"\x201C" + wide(one) + L"\x201D";
    }
    case T::Var:
    case T::UnitVar:
    case T::MapName: return v.text.empty() ? nothing() : wide(v.text);
    case T::Number:
    case T::UnitRef:
        if (v.is(Kind::Object)) return scopedText(n, inner(), v);
        return v.text.empty() ? nothing() : wide(v.text);
    case T::Units:
        if (!v.is(Kind::Object)) return nothing();
        return v.get("var") ? scopedText(n, inner(), v) : selectionText(n, inner(), v);
    case T::Range:
        if (v.items.size() != 2) return nothing();
        return say(tr(L"a random number from %ls to %ls"), {wide(v.items[0].text), wide(v.items[1].text)});
    case T::Source: {
        const std::vector<Arg> args = inner();
        if (v.get("var")) return scopedText(n, args, v);
        if (v.get("random")) return keyText(n, args, v, "random");
        if (v.get("mem")) return say(tr(L"%ls of %ls"), {keyText(n, args, v, "mem"), keyText(n, args, v, "player")});
        if (v.get("count")) return say(tr(L"the count of %ls"), {keyText(n, args, v, "count")});
        if (v.get("unit")) return say(tr(L"%ls of %ls"), {keyText(n, args, v, "field"), keyText(n, args, v, "unit")});
        return nothing();
    }
    default: return wide(v.text);
    }
}

// ------------------------------------------------------------------ rows

using Path = std::vector<std::string>;

Value* follow(Value& root, const Path& path) {
    Value* v = &root;
    for (const std::string& k : path) {
        if (!v) return nullptr;
        if (v->is(Kind::Array)) {
            const size_t i = size_t(std::stoi(k));
            v = i < v->items.size() ? &v->items[i] : nullptr;
        } else {
            v = v->get(k);
        }
    }
    return v;
}
// Sets the value at `path` + `key`; null: the argument goes.
std::function<void(Value&, const Value&)> setter(Path path, std::string key) {
    return [path = std::move(path), key = std::move(key)](Value& block, const Value& v) {
        Value* in = follow(block, path);
        if (!in) return;
        if (in->is(Kind::Array)) {
            const size_t i = size_t(std::stoi(key));
            if (i < in->items.size()) in->items[i] = v;
        } else if (v.is(Kind::Null)) {
            in->erase(key);
        } else {
            in->set(key, v);
        }
    };
}

Value objectOf(std::initializer_list<std::pair<const char*, Value>> kv) {
    Value v = Value::object();
    for (const auto& [k, x] : kv) v.set(k, x);
    return v;
}

struct Rows {
    const Names& n;
    std::vector<Field> out;

    Field& row(Field::Kind kind, const wchar_t* label, int indent, std::function<void(Value&, const Value&)> set) {
        Field f;
        f.kind = kind, f.label = tr(label), f.indent = indent, f.set = std::move(set);
        out.push_back(std::move(f));
        return out.back();
    }
    // The option whose value is `v` is the chosen one. What no option offers (a name that is gone) is shown, not
    // swapped for the first: the checker says what is wrong with it.
    static void choose(Field& f, const Value& v, const std::wstring& name) {
        for (size_t i = 0; i < f.options.size(); ++i)
            if (f.options[i].value == v) {
                f.chosen = int(i);
                return;
            }
        f.options.insert(f.options.begin(), {name.empty() ? nothing() : name, v, -1});
        f.chosen = 0;
    }
    static void words(Field& f, const Words& w) {
        for (const Word& x : w) f.options.push_back({tr(x.name), Value::string(x.id), -1});
    }

    void arguments(const std::vector<Arg>& args, const Value& object, const Path& path, int indent) {
        for (const Arg& a : args) {
            const Value* v = object.get(a.key);
            const Value value = v ? *v : a.def ? defaultOf(a) : Value{};
            argument(a, value, path, indent);
        }
    }
    void inside(const Arg& a, const Value& v, Path path, const std::string& key, int indent) {
        bool known = false;
        const std::vector<Arg> args = argsIn(n, a, v, known);
        path.push_back(key);
        arguments(args, v, path, indent);
    }

    void argument(const Arg& a, const Value& v, const Path& path, int indent) {
        const auto set = setter(path, a.key);
        const std::wstring now = v.is(Kind::Null) ? std::wstring() : valueText(n, a, v);
        switch (a.type) {
        case T::Choice: {
            Field& f = row(Field::Kind::Choice, a.label, indent, set);
            words(f, *a.words);
            choose(f, v, now);
            break;
        }
        case T::Bool:
            if (a.words) {
                Field& f = row(Field::Kind::Choice, a.label, indent, set);
                for (const Word& w : *a.words) f.options.push_back({tr(w.name), Value::boolean(std::string_view(w.id) == "true"), -1});
                choose(f, v, now);
            } else {
                row(Field::Kind::Check, a.label, indent, set).checked = v.flag;
            }
            break;
        case T::Player:
        case T::Players: {
            Field& f = row(Field::Kind::Choice, a.label, indent, set);
            f.options.push_back({playerText("Current"), Value::string("Current"), -1});
            if (a.type == T::Players) words(f, kGroupWords);
            for (int p = 0; p < 8; ++p) f.options.push_back({playerText(kPlayerWords[size_t(p)].id), Value::string(kPlayerWords[size_t(p)].id), p});
            if (!a.flag) f.options.push_back({playerText("Neutral"), Value::string("Neutral"), -1});
            choose(f, v, now);
            break;
        }
        case T::UnitType:
        case T::UnitFilter: {
            Field& f = row(Field::Kind::Choice, a.label, indent, set);
            if (a.type == T::UnitFilter) words(f, kFilterWords);
            for (int u = 0; u < kUnitTypes; ++u)
                if (!pf_unit_is_unused(u)) f.options.push_back({unitText(u), Value::number(u), -1});
            choose(f, v, now);
            break;
        }
        case T::Upgrade: {
            Field& f = row(Field::Kind::Choice, a.label, indent, set);
            for (int u = 0; u < kUpgrades; ++u)
                if (pf_upgrade_name(u)) f.options.push_back({upgradeText(u), Value::number(u), -1});
            choose(f, v, now);
            break;
        }
        case T::Location: {
            Field& f = row(Field::Kind::Choice, a.label, indent, set);
            if (a.lo == 0) f.options.push_back({locationText(n, 0), Value::number(0), -1});
            for (const auto& [id, name] : n.locations) f.options.push_back({wide(name), Value::number(id), -1});
            choose(f, v, now);
            break;
        }
        case T::Switch: {
            Field& f = row(Field::Kind::Choice, a.label, indent, set);
            for (int id = 1; id <= kMaxSwitches; ++id)
                if (n.switches.count(id)) f.options.push_back({switchText(n, id), Value::number(id), -1});
            // (the others have no name and work as well)
            for (int id = 1; id <= kMaxSwitches; ++id)
                if (!n.switches.count(id)) f.options.push_back({switchText(n, id), Value::number(id), -1});
            choose(f, v, now);
            break;
        }
        case T::Small: numberRow(a, a.label, v, set, indent); break;
        case T::Number: {
            const bool fixed = !v.is(Kind::Object);
            if (n.vars.empty() && fixed) {
                numberRow(a, a.label, v, set, indent);
                break;
            }
            Field& f = row(Field::Kind::Choice, a.label, indent, set);
            f.options.push_back({tr(L"Number"), fixed ? v : Value::number(std::max<int64_t>(1, a.lo)), -1});
            f.chosen = fixed ? 0 : -1;
            for (const std::string& name : n.varOrder) f.options.push_back({say(tr(L"Variable %ls"), {wide(name)}), objectOf({{"var", Value::string(name)}}), -1});
            if (fixed) {
                numberRow(a, L"Number", v, set, indent + 1);
                break;
            }
            for (size_t i = 0; i < f.options.size(); ++i)
                if (const Value* name = f.options[i].value.get("var"); name && v.get("var") && *name == *v.get("var")) f.chosen = int(i);
            if (f.chosen < 0) choose(f, v, now);
            scopeRow(a, v, path, a.key, indent + 1);
            break;
        }
        case T::Text:
        case T::Lines:
        case T::MapName: {
            Field& f = row(Field::Kind::Text, a.label, indent, nullptr);
            f.text = v.text;
            f.lines = a.type == T::Lines;
            // (room for a doubled brace or a long name: the checker measures what the game shows)
            f.maxLength = a.type == T::MapName ? 64 : f.lines ? kLinesMax * 2 : kTextMax * 2;
            const bool optional = a.optional;
            f.set = [set, optional](Value& b, const Value& x) { set(b, optional && x.text.empty() ? Value{} : x); };
            break;
        }
        case T::Var: {
            Field& f = row(Field::Kind::Choice, a.label, indent, set);
            for (const std::string& name : n.varOrder) f.options.push_back({wide(name), Value::string(name), -1});
            choose(f, v, now);
            break;
        }
        case T::UnitVar:
        case T::UnitRef: {
            Field& f = row(Field::Kind::Choice, a.label, indent, set);
            if (a.optional) f.options.push_back({tr(L"None"), Value{}, -1});
            for (const std::string& name : n.unitVarOrder) f.options.push_back({wide(name), Value::string(name), -1});
            const Value* inner = v.get("var");
            choose(f, inner ? *inner : v, now);
            if (a.type == T::UnitRef && !v.is(Kind::Null)) unitScopeRow(v, path, a.key, indent + 1);
            break;
        }
        case T::Units: {
            Field& f = row(Field::Kind::Choice, a.label, indent, set);
            const bool one = v.get("var") != nullptr;
            f.options.push_back({tr(L"Matching units"), one ? starter(n, a) : v, -1});
            for (const std::string& name : n.unitVarOrder) f.options.push_back({say(tr(L"Unit variable %ls"), {wide(name)}), objectOf({{"var", Value::string(name)}}), -1});
            f.chosen = one ? -1 : 0;
            for (size_t i = 1; one && i < f.options.size(); ++i)
                if (*f.options[i].value.get("var") == *v.get("var")) f.chosen = int(i);
            if (f.chosen < 0) choose(f, v, now);
            if (one) scopeRow(a, v, path, a.key, indent + 1);
            else inside(a, v, path, a.key, indent + 1);
            break;
        }
        case T::Filters: filterRows(a, v, path, indent); break;
        case T::Range: {
            Path in = path;
            in.push_back(a.key);
            for (size_t i = 0; i < 2 && i < v.items.size(); ++i) numberRow(a, i ? L"Highest" : L"Lowest", v.items[i], setter(in, std::to_string(i)), indent);
            break;
        }
        case T::Source: {
            Field& f = row(Field::Kind::Choice, a.label, indent, set);
            for (const auto& [key, name] : sourceKinds()) {
                const bool is = v.get(key) != nullptr;
                Value fresh = objectOf({{key, Value{}}});
                // What the kind needs, from its own arguments.
                bool known = false;
                const std::vector<Arg> args = argsIn(n, a, fresh, known);
                fresh = Value::object();
                for (const Arg& x : args)
                    if (!x.def) fresh.set(x.key, starter(n, x));
                f.options.push_back({tr(name), is ? v : fresh, -1});
                if (is) f.chosen = int(f.options.size()) - 1;
            }
            if (f.chosen < 0) choose(f, v, now);
            inside(a, v, path, a.key, indent + 1);
            break;
        }
        default: break;
        }
    }

    void numberRow(const Arg& a, const wchar_t* label, const Value& v, std::function<void(Value&, const Value&)> set, int indent) {
        Field& f = row(Field::Kind::Number, label, indent, std::move(set));
        f.number = v.integer().value_or(a.lo), f.lo = a.lo, f.hi = a.hi;
    }
    // The player of a variable that has a value for each one: the argument's object, less its variable.
    void scopeRow(const Arg& a, const Value& v, Path path, const std::string& key, int indent) {
        bool known = false;
        std::vector<Arg> args = argsIn(n, a, v, known);
        args.erase(std::remove_if(args.begin(), args.end(), [](const Arg& x) { return std::string_view(x.key) != "player"; }), args.end());
        path.push_back(key);
        arguments(args, v, path, indent);
    }
    // The same for a unit variable, which is only an object while its player is another one than the current.
    void unitScopeRow(const Value& v, const Path& path, const std::string& key, int indent) {
        const Value name = v.get("var") ? *v.get("var") : v;
        const auto it = n.unitVars.find(name.text);
        if (it == n.unitVars.end() || !it->second) return;
        Arg p;
        p.key = "player", p.type = T::Player, p.label = L"Player", p.flag = true;
        const Value* who = v.get("player");
        argument(p, who ? *who : Value::string("Current"), path, indent);
        const auto set = setter(path, key);
        out.back().set = [set, name](Value& b, const Value& x) { set(b, objectOf({{"var", name}, {"player", x}})); };
    }
    // Each filter's kind, with None to take it out, and one more row for the next.
    void filterRows(const Arg& a, const Value& v, const Path& path, int indent) {
        for (size_t i = 0; i <= v.items.size() && i < 8; ++i) {
            const bool next = i == v.items.size();
            const std::string key = a.key;
            Field& f = row(Field::Kind::Choice, L"Filter", indent, [path, key, i](Value& b, const Value& x) {
                Value* in = follow(b, path);
                if (!in) return;
                if (!in->get(key)) in->set(key, Value::array());
                std::vector<Value>& items = in->get(key)->items;
                if (x.is(Kind::Null)) {
                    if (i < items.size()) items.erase(items.begin() + std::ptrdiff_t(i));
                } else if (i < items.size()) {
                    items[i] = x;
                } else {
                    items.push_back(x);
                }
            });
            f.options.push_back({tr(L"None"), Value{}, -1});
            f.chosen = 0;
            for (const auto& [kind, name] : filterKinds()) {
                const bool is = !next && v.items[i].get(kind);
                Value fresh = objectOf({{kind, Value{}}});
                bool known = false;
                const std::vector<Arg> args = argsIn(n, a, fresh, known);
                fresh = Value::object();
                for (const Arg& x : args)
                    if (!x.def) fresh.set(x.key, starter(n, x));
                f.options.push_back({tr(name), is ? v.items[i] : fresh, -1});
                if (is) f.chosen = int(f.options.size()) - 1;
            }
            if (next) return;
            Path in = path;
            in.push_back(key);
            inside(a, v.items[i], in, std::to_string(i), indent + 1);
        }
    }
};

}  // namespace

std::wstring playerText(std::string_view player) {
    for (const Word& w : kPlayerWords)
        if (player == w.id) return tr(w.name);
    return wordText(kGroupWords, player);
}

std::vector<Part> sentence(const Document& d, const Value& block) {
    const Names n = namesOf(d);
    const Value* type = block.get("type");
    const Block* b = type ? blockOf(type->text) : nullptr;
    if (!b) return {{type ? wide(type->text) : std::wstring(), false}};
    const std::vector<Arg> args = argsOf(n, *b, block);
    const std::wstring says = tr(b->says);
    std::vector<Part> out;
    const auto words = [&out](const std::wstring& t) {
        if (t.empty()) return;
        if (!out.empty() && !out.back().value) out.back().text += t;
        else out.push_back({t, false});
    };
    const auto argument = [&](const std::wstring& key) -> const Arg* {
        for (const Arg& a : args)
            if (wide(a.key) == key) return &a;
        return nullptr;
    };
    std::wstring run;
    for (size_t i = 0; i < says.size(); ++i) {
        const wchar_t c = says[i];
        if (c == L'[') {
            // A part that goes when its argument is not there, or says what goes without saying.
            const size_t end = says.find(L']', i), from = says.find(L'{', i), to = says.find(L'}', i);
            if (end == std::wstring::npos || from == std::wstring::npos || to == std::wstring::npos || to > end) break;
            const Arg* a = argument(says.substr(from + 1, to - from - 1));
            const Value* v = a ? block.get(a->key) : nullptr;
            if (!a || (!v && (a->def || a->optional)) || (v && isDefault(*a, *v))) i = end;
            continue;
        }
        if (c == L']') continue;
        if (c != L'{') {
            run += c;
            continue;
        }
        const size_t end = says.find(L'}', i);
        if (end == std::wstring::npos) break;
        if (const Arg* a = argument(says.substr(i + 1, end - i - 1))) {
            const Value* v = block.get(a->key);
            const std::wstring t = v ? valueText(n, *a, *v) : a->def ? valueText(n, *a, defaultOf(*a)) : nothing();
            words(run);
            run.clear();
            if (!t.empty()) out.push_back({t, true});
        }
        i = end;
    }
    words(run);
    return out;
}

std::wstring sentenceText(const Document& d, const Value& block) {
    std::wstring out;
    for (const Part& p : sentence(d, block)) out += p.text;
    return out;
}

std::vector<Field> fields(const Document& d, const Value& block) {
    const Names n = namesOf(d);
    const Value* type = block.get("type");
    const Block* b = type ? blockOf(type->text) : nullptr;
    if (!b) return {};
    Rows rows{n, {}};
    const std::vector<Arg> args = argsOf(n, *b, block);
    for (const Arg& a : args) {
        // An attack goes to a place or to a unit: the row that says which comes before the one that says where.
        const Value* order = block.get("order");
        if (order && order->text == "attack" && (std::string_view(a.key) == "location" || std::string_view(a.key) == "target")) {
            const bool unit = std::string_view(a.key) == "target";
            Arg ref;
            ref.type = T::UnitRef;
            const Value hero = starter(n, ref);
            Field& f = rows.row(Field::Kind::Choice, L"Attack", 0, [hero](Value& v, const Value& x) {
                v.erase("location"), v.erase("target");
                if (x.flag) v.set("target", hero);
            });
            f.options = {{tr(L"Toward a location"), Value::boolean(false), -1}, {tr(L"A unit"), Value::boolean(true), -1}};
            f.chosen = unit ? 1 : 0;
        }
        const Value* v = block.get(a.key);
        rows.argument(a, v ? *v : a.def ? defaultOf(a) : Value{}, {}, 0);
        // A unit's number is no upgrade's: another kind starts with its first name.
        if (std::string_view(a.key) == "what") {
            const auto set = rows.out.back().set;
            rows.out.back().set = [set](Value& b, const Value& x) {
                const Value* was = b.get("what");
                if (!was || *was != x) b.erase("id");
                set(b, x);
            };
        }
    }
    return std::move(rows.out);
}

}  // namespace pfe::triggers

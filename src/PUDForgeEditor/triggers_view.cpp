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

using Parts = std::vector<Part>;

void append(Parts& out, Part p) {
    if (p.text.empty()) return;
    if (!p.value && !out.empty() && !out.back().value) out.back().text += p.text;
    else out.push_back(std::move(p));
}
Parts chip(std::wstring text, const std::string& path) { return {{std::move(text), true, path}}; }
// As say(), with parts in place of the texts.
Parts sayParts(const wchar_t* format, std::initializer_list<Parts> args) {
    Parts out;
    auto next = args.begin();
    for (const wchar_t* p = format; *p; ++p) {
        if (p[0] == L'%' && p[1] == L'l' && p[2] == L's') {
            if (next != args.end())
                for (const Part& x : *next++) append(out, x);
            p += 2;
        } else {
            append(out, {std::wstring(1, *p), false, {}});
        }
    }
    return out;
}

Parts valueParts(const Names& n, const Arg& a, const Value& v, const std::string& path);

Parts keyParts(const Names& n, const std::vector<Arg>& args, const Value& v, const char* key, const std::string& path) {
    for (const Arg& a : args)
        if (std::string_view(a.key) == key) {
            const std::string at = path + "/" + key;
            const Value* x = v.get(key);
            return x ? valueParts(n, a, *x, at) : a.def ? valueParts(n, a, defaultOf(a), at) : chip(nothing(), at);
        }
    return {};
}

// A variable, or a unit variable, with its player: "score of Player 1". `name`: what edits which variable it is.
Parts scopedParts(const Names& n, const std::vector<Arg>& args, const Value& v, const std::string& path, const std::string& name) {
    Parts var = keyParts(n, args, v, "var", path);
    for (Part& p : var) p.path = name;
    const Parts who = keyParts(n, args, v, "player", path);
    return who.empty() ? var : sayParts(tr(L"%ls of %ls"), {var, who});
}

Parts selectionParts(const Names& n, const std::vector<Arg>& args, const Value& v, const std::string& path) {
    const Value* count = v.get("count");
    const Value* unit = v.get("unit");
    const bool all = !count || (count->integer() && *count->integer() == 0);
    // The groups read as part of the sentence: "all units", not "all Any unit".
    Parts what = keyParts(n, args, v, "unit", path);
    if (unit && unit->is(Kind::String)) {
        static const Words kMany = {{"any", L"units"}, {"men", L"men"}, {"buildings", L"buildings"}, {"workers", L"workers"}};
        what = chip(wordText(kMany, unit->text), path + "/unit");
    }
    Parts out = sayParts(tr(L"%ls %ls of %ls"), {all ? chip(tr(L"all"), path + "/count") : keyParts(n, args, v, "count", path), what, keyParts(n, args, v, "player", path)});
    if (const Value* l = v.get("location"); l && l->text != "0") out = sayParts(tr(L"%ls at %ls"), {out, keyParts(n, args, v, "location", path)});
    if (const Value* w = v.get("where"); w && !w->items.empty())
        out = sayParts(w->items.size() == 1 ? tr(L"%ls with %ls filter") : tr(L"%ls with %ls filters"), {out, chip(std::to_wstring(w->items.size()), path + "/where")});
    return out;
}

// What an argument reads as: one value, or the values inside it with the words round them.
Parts valueParts(const Names& n, const Arg& a, const Value& v, const std::string& path) {
    const auto inner = [&] {
        bool known = false;
        return argsIn(n, a, v, known);
    };
    const int64_t number = v.integer().value_or(0);
    switch (a.type) {
    case T::Choice: return chip(wordText(*a.words, v.text), path);
    case T::Bool: return chip(a.words ? wordText(*a.words, v.flag ? "true" : "false") : std::wstring(), path);
    case T::Player:
    case T::Players: return chip(playerText(v.text), path);
    case T::UnitFilter: return chip(v.is(Kind::String) ? wordText(kFilterWords, v.text) : unitText(number), path);
    case T::UnitType: return chip(unitText(number), path);
    case T::Upgrade: return chip(upgradeText(number), path);
    case T::Location: return chip(number == 0 && a.lo > 0 ? nothing() : locationText(n, number), path);
    case T::Switch: return chip(switchText(n, number), path);
    case T::Text:
    case T::Lines: {
        std::string one = v.text;
        std::replace(one.begin(), one.end(), '\n', ' ');
        return chip(L"\x201C" + wide(one) + L"\x201D", path);
    }
    case T::Var:
    case T::UnitVar:
    case T::MapName: return chip(v.text.empty() ? nothing() : wide(v.text), path);
    case T::Number:
    case T::UnitRef:
        if (v.is(Kind::Object)) return scopedParts(n, inner(), v, path, path);
        return chip(v.text.empty() ? nothing() : wide(v.text), path);
    case T::Units:
        if (!v.is(Kind::Object)) return chip(nothing(), path);
        return v.get("var") ? scopedParts(n, inner(), v, path, path) : selectionParts(n, inner(), v, path);
    case T::Range:
        if (v.items.size() != 2) return chip(nothing(), path);
        return sayParts(tr(L"a random number from %ls to %ls"), {chip(wide(v.items[0].text), path + "/0"), chip(wide(v.items[1].text), path + "/1")});
    case T::Source: {
        const std::vector<Arg> args = inner();
        if (v.get("var")) return scopedParts(n, args, v, path, path + "/var");
        if (v.get("random")) return keyParts(n, args, v, "random", path);
        if (v.get("mem")) {
            if (!v.get("player")) return keyParts(n, args, v, "mem", path);  // (the current player's)
            return sayParts(tr(L"%ls of %ls"), {keyParts(n, args, v, "mem", path), keyParts(n, args, v, "player", path)});
        }
        if (v.get("count")) return sayParts(tr(L"the count of %ls"), {keyParts(n, args, v, "count", path)});
        if (v.get("unit")) return sayParts(tr(L"%ls of %ls"), {keyParts(n, args, v, "field", path), keyParts(n, args, v, "unit", path)});
        return chip(nothing(), path);
    }
    case T::AiScript: return chip(v.is(Kind::String) ? wordText(kAiScripts, v.text) : say(tr(L"number %ls"), {std::to_wstring(number)}), path);
    case T::Objectives:
        return chip(v.items.empty() ? nothing() : v.items.size() == 1 ? tr(L"1 objective") : say(tr(L"%ls objectives"), {std::to_wstring(v.items.size())}), path);
    case T::HudObjectives: {
        if (v.items.empty()) return chip(tr(L"none"), path);
        std::wstring all;
        for (const Value& x : v.items) all += (all.empty() ? L"\x201C" : L", \x201C") + wide(x.text) + L"\x201D";
        return chip(all, path);
    }
    default: return chip(wide(v.text), path);
    }
}
std::wstring valueText(const Names& n, const Arg& a, const Value& v) {
    std::wstring out;
    for (const Part& p : valueParts(n, a, v, {})) out += p.text;
    return out;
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

std::string joined(const Path& path, const std::string& key) {
    std::string out;
    for (const std::string& k : path) out += k + "/";
    return out + key;
}

struct Rows {
    const Names& n;
    std::vector<Field> out;
    std::string at;  // the path of the argument whose rows are made

    Field& row(Field::Kind kind, const wchar_t* label, int indent, std::function<void(Value&, const Value&)> set) {
        Field f;
        f.kind = kind, f.label = tr(label), f.path = at, f.indent = indent, f.set = std::move(set);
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
        at = joined(path, a.key);
        const auto set = setter(path, a.key);
        const std::wstring now = v.is(Kind::Null) ? std::wstring() : valueText(n, a, v);
        switch (a.type) {
        case T::Choice: {
            Field& f = row(Field::Kind::Choice, a.label, indent, set);
            if (a.optional) f.options.push_back({tr(L"(default)"), Value{}, -1});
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
                if (!pf_unit_is_unused(u) && (a.type != T::UnitType || !a.flag || pf_alow_unit_bit(u) >= 0)) f.options.push_back({unitText(u), Value::number(u), -1});
            choose(f, v, now);
            break;
        }
        case T::Upgrade: {
            Field& f = row(Field::Kind::Choice, a.label, indent, set);
            for (int u = 0; u < kUpgrades; ++u)
                if (pf_alow_upgrade_bit(u) >= 0) f.options.push_back({upgradeText(u), Value::number(u), -1});
            choose(f, v, now);
            break;
        }
        case T::Location: {
            Field& f = row(Field::Kind::Choice, a.label, indent, set);
            f.location = true;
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
        case T::AiScript: {
            Field& f = row(Field::Kind::Choice, a.label, indent, set);
            for (const Word& w : kAiScripts) f.options.push_back({tr(w.name), Value::string(w.id), -1});
            // (the scripts with a name are these numbers: the list has each script once)
            for (int i = 0; i <= 127; ++i)
                if (i != 0 && i != 1 && i != 0x19 && i != 0x1a) f.options.push_back({say(tr(L"Script %ls"), {std::to_wstring(i)}), Value::number(i), -1});
            choose(f, v, now);
            break;
        }
        case T::Objectives:
        case T::HudObjectives: {
            const bool hud = a.type == T::HudObjectives;
            Field& f = row(Field::Kind::Text, a.label, indent, nullptr);
            for (const Value& x : v.items) f.text += (f.text.empty() ? "" : "\n") + x.text;
            f.lines = true;
            f.maxLength = (kObjectiveMax * 2 + 1) * kObjectivesMax;
            // (act.objectives needs its list, an empty one too: that hides them)
            f.set = [set, hud](Value& b, const Value& x) {
                Value list = Value::array();
                size_t from = 0;
                while (from <= x.text.size()) {
                    const size_t end = std::min(x.text.find('\n', from), x.text.size());
                    if (end > from) list.items.push_back(Value::string(x.text.substr(from, end - from)));
                    from = end + 1;
                }
                set(b, list.items.empty() && !hud ? Value{} : list);
            };
            break;
        }
        case T::Sound:
        case T::Text:
        case T::Lines:
        case T::MapName: {
            Field& f = row(Field::Kind::Text, a.label, indent, nullptr);
            f.text = v.text;
            f.lines = a.type == T::Lines;
            // (room for a doubled brace or a long name: the checker measures what the game shows)
            f.maxLength = a.type == T::MapName || a.type == T::Sound ? 64 : f.lines ? kLinesMax * 2 : kTextMax * 2;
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
            for (size_t i = 0; i < 2 && i < v.items.size(); ++i) at = joined(in, std::to_string(i)), numberRow(a, i ? L"Highest" : L"Lowest", v.items[i], setter(in, std::to_string(i)), indent);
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
        out.back().path = joined(path, key) + "/player";
        const auto set = setter(path, key);
        out.back().set = [set, name](Value& b, const Value& x) { set(b, objectOf({{"var", name}, {"player", x}})); };
    }
    // Each filter's kind, with None to take it out, and one more row for the next.
    void filterRows(const Arg& a, const Value& v, const Path& path, int indent) {
        for (size_t i = 0; i <= v.items.size() && i < 8; ++i) {
            const bool next = i == v.items.size();
            const std::string key = a.key;
            at = joined(path, key);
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
    if (!b) return {{type ? wide(type->text) : std::wstring(), false, {}}};
    const std::vector<Arg> args = argsOf(n, *b, block);
    const std::wstring says = tr(b->says);
    std::vector<Part> out;
    const auto words = [&out](const std::wstring& t) { append(out, {t, false, {}}); };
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
            words(run);
            run.clear();
            for (Part& p : v ? valueParts(n, *a, *v, a->key) : a->def ? valueParts(n, *a, defaultOf(*a), a->key) : chip(nothing(), a->key)) append(out, std::move(p));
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
    Rows rows{n, {}, {}};
    const std::vector<Arg> args = argsOf(n, *b, block);
    for (const Arg& a : args) {
        // An attack goes to a place or to a unit: the row that says which comes before the one that says where.
        const Value* order = block.get("order");
        if (order && order->text == "attack" && (std::string_view(a.key) == "location" || std::string_view(a.key) == "target")) {
            const bool unit = std::string_view(a.key) == "target";
            Arg ref;
            ref.type = T::UnitRef;
            const Value hero = starter(n, ref);
            rows.at.clear();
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

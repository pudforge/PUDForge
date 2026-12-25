// What is wrong with a trigger document: the first failure the engine's load would report, in its order and with its
// codes (VAL-01), and the warnings that are only the editor's (EDT-03). It reads the parsed JSON, not the document the
// editor keeps, so a file from anywhere gets the engine's answer.

#include <algorithm>

#include "pudforge/pudforge.h"
#include "triggers_schema.h"
#include "ui_text.h"

namespace pfe::triggers {

using namespace detail;
using Kind = Value::Kind;

const char* codeName(Code c) {
    switch (c) {
    case Code::BadSection: return "bad_section";
    case Code::BadVersion: return "bad_version";
    case Code::TooLarge: return "too_large";
    case Code::NotJson: return "not_json";
    case Code::UnknownField: return "unknown_field";
    case Code::MissingField: return "missing_field";
    case Code::BadType: return "bad_type";
    case Code::BadValue: return "bad_value";
    case Code::UnknownBlock: return "unknown_block";
    case Code::UnknownName: return "unknown_name";
    case Code::TooMany: return "too_many";
    default: return "unsupported";
    }
}

namespace {

constexpr size_t kDocumentMax = size_t(1) << 20;

bool printable(std::string_view s) {
    return std::all_of(s.begin(), s.end(), [](char c) { return c >= 0x20 && c <= 0x7E; });
}
const Word* wordOf(const Words& w, std::string_view id) {
    for (const Word& x : w)
        if (id == x.id) return &x;
    return nullptr;
}
std::wstring num(int64_t n) { return std::to_wstring(n); }

struct Checker {
    Names n;
    int units = -1;
    std::optional<Problem> found;

    bool fail(Code code, const std::string& at, std::wstring text) {
        if (!found) found = Problem{code, at, std::move(text)};
        return false;
    }
    bool missing(const std::string& at, const std::wstring& label) { return fail(Code::MissingField, at, say(tr(L"%ls is missing"), {label})); }
    bool wrongType(const std::string& at, const std::wstring& label) {
        return fail(Code::BadType, at, say(tr(L"%ls holds another kind of value than it needs"), {label}));
    }
    bool noOthers(const Value& v, const std::vector<std::string_view>& known, const std::string& at) {
        for (const std::string& k : v.keys)
            if (std::find(known.begin(), known.end(), k) == known.end())
                return fail(Code::UnknownField, at + "/" + k, say(tr(L"\"%ls\" does not belong here"), {wide(k)}));
        return true;
    }

    // ---------------------------------------------------------------- values

    bool whole(const Value& v, int64_t lo, int64_t hi, const std::string& at, const std::wstring& label) {
        if (!v.is(Kind::Number)) return wrongType(at, label);
        const auto x = v.integer();
        if (!x || *x < lo || *x > hi) return fail(Code::BadValue, at, say(tr(L"%ls must be a whole number from %ls to %ls"), {label, num(lo), num(hi)}));
        return true;
    }
    bool bytes(const Value& v, size_t lo, size_t hi, bool ascii, const std::string& at, const std::wstring& label) {
        if (!v.is(Kind::String)) return wrongType(at, label);
        if (v.text.size() < lo) return fail(Code::BadValue, at, say(tr(L"%ls must not be empty"), {label}));
        if (v.text.size() > hi) return fail(Code::BadValue, at, say(tr(L"%ls can have %ls characters at most"), {label, num(int64_t(hi))}));
        if (ascii && !printable(v.text))
            return fail(Code::BadValue, at, say(tr(L"%ls can only have letters, digits and punctuation without accents"), {label}));
        return true;
    }
    bool player(const Value& v, bool groups, bool noNeutral, const std::string& at, const std::wstring& label) {
        if (!v.is(Kind::String)) return wrongType(at, label);
        if (!wordOf(kPlayerWords, v.text) && !(groups && wordOf(kGroupWords, v.text))) return fail(Code::BadValue, at, say(tr(L"%ls must be a player"), {label}));
        if (noNeutral && v.text == "Neutral") return fail(Code::BadValue, at, say(tr(L"%ls cannot be Neutral"), {label}));
        return true;
    }
    bool message(const Value& v, bool lines, const std::string& at, const std::wstring& label) {
        if (!v.is(Kind::String)) return wrongType(at, label);
        const bool clean = std::all_of(v.text.begin(), v.text.end(), [&](char c) { return (c >= 0x20 && c <= 0x7E) || (lines && c == '\n'); });
        if (!clean) return fail(Code::BadValue, at, say(tr(L"%ls can only have letters, digits and punctuation without accents"), {label}));
        std::vector<Placeholder> in;
        size_t shortest = 0, widest = 0;
        if (!placeholders(n, v.text, in, shortest, widest))
            return fail(Code::BadValue, at, say(tr(L"%ls has a brace without its pair. Write {{ or }} for a brace."), {label}));
        for (const Placeholder& p : in) {
            const auto it = n.vars.find(p.name);
            if (it == n.vars.end()) return fail(Code::UnknownName, at, say(tr(L"%ls names the variable \"%ls\", which does not exist"), {label, wide(p.name)}));
            if (p.player >= 0 && !it->second.perPlayer)
                return fail(Code::BadValue, at, say(tr(L"%ls names a player for \"%ls\", which has one value for all"), {label, wide(p.name)}));
        }
        const size_t most = lines ? kLinesMax : kTextMax;
        if (shortest > most) return fail(Code::BadValue, at, say(tr(L"%ls can have %ls characters at most"), {label, num(int64_t(most))}));
        return true;
    }

    bool objective(const Value& v, const std::string& at, const std::wstring& label) {
        if (!message(v, false, at, label)) return false;
        std::vector<Placeholder> in;
        size_t shortest = 0, widest = 0;
        placeholders(n, v.text, in, shortest, widest);
        if (shortest > kObjectiveMax) return fail(Code::BadValue, at, say(tr(L"%ls can have %ls characters at most"), {label, num(int64_t(kObjectiveMax))}));
        return true;
    }

    bool value(const Arg& a, const Value& v, const std::string& at) {
        const std::wstring label = tr(a.label);
        const bool isObject = v.is(Kind::Object);
        switch (a.type) {
        case T::Choice:
            if (!v.is(Kind::String)) return wrongType(at, label);
            if (!wordOf(*a.words, v.text)) return fail(Code::BadValue, at, say(tr(L"%ls cannot be \"%ls\" here"), {label, wide(v.text)}));
            return true;
        case T::Bool: return v.is(Kind::Bool) || wrongType(at, label);
        case T::Player: return player(v, false, a.flag, at, label);
        case T::Players: return player(v, true, a.flag, at, label);
        case T::UnitFilter:
            if (v.is(Kind::String)) return wordOf(kFilterWords, v.text) || fail(Code::BadValue, at, say(tr(L"%ls must be a unit type"), {label}));
            return whole(v, 0, kUnitTypes - 1, at, label);
        case T::UnitType:
            if (!whole(v, 0, kUnitTypes - 1, at, label)) return false;
            if (a.flag && pf_alow_unit_bit(int(*v.integer())) < 0)
                return fail(Code::BadValue, at, say(tr(L"The game cannot allow or forbid %ls"), {wide(pf_unit_name(int(*v.integer())))}));
            return true;
        case T::Upgrade:
            if (!whole(v, 0, kUpgrades - 1, at, label)) return false;
            // (the ids without a bit are the spells, 34 up)
            if (const int id = int(*v.integer()); pf_alow_upgrade_bit(id) < 0)
                return fail(Code::BadValue, at, say(tr(L"%ls is a spell. Set Kind to Spell."), {wide(pf_upgrade_name(id))}));
            return true;
        case T::Location:
            if (!whole(v, a.lo, a.hi, at, label)) return false;
            if (const int id = int(*v.integer()); id && !n.locations.count(id))
                return fail(Code::UnknownName, at, say(tr(L"Location %ls does not exist"), {num(id)}));
            return true;
        case T::Switch:
        case T::Small: return whole(v, a.lo, a.hi, at, label);
        case T::Number:
            if (!isObject) return whole(v, a.lo, a.hi, at, label);
            break;
        case T::Text: return message(v, false, at, label);
        case T::Lines: return message(v, true, at, label);
        case T::MapName: {
            if (!bytes(v, 1, 64, false, at, label)) return false;
            const std::string& s = v.text;
            const bool pud = s.size() > 4 && s.compare(s.size() - 4, 4, ".pud") == 0;
            if (!pud || s.find_first_of("/\\") != std::string::npos)
                return fail(Code::BadValue, at, say(tr(L"%ls must be a file name that ends in .pud, without a folder"), {label}));
            return true;
        }
        case T::Var:
            if (!v.is(Kind::String)) return wrongType(at, label);
            if (n.vars.count(v.text)) return true;
            return fail(Code::UnknownName, at, v.text.empty() ? say(tr(L"%ls is not set. Add a variable first."), {label}) : say(tr(L"The variable \"%ls\" does not exist"), {wide(v.text)}));
        case T::UnitVar: return unitVariable(v, at, label);
        case T::UnitRef:
            if (!isObject) return unitVariable(v, at, label);
            break;
        case T::Units:
        case T::Source:
            if (!isObject) return wrongType(at, label);
            break;
        case T::Filters: {
            if (!v.is(Kind::Array)) return wrongType(at, label);
            if (v.items.size() > 8) return fail(Code::TooMany, at, tr(L"A selection can have 8 filters at most"));
            for (size_t i = 0; i < v.items.size(); ++i) {
                const std::string here = at + "/" + std::to_string(i);
                if (!v.items[i].is(Kind::Object)) return wrongType(here, label);
                if (!nested(a, v.items[i], here, label)) return false;
            }
            return true;
        }
        case T::Range: {
            if (!v.is(Kind::Array)) return wrongType(at, label);
            if (v.items.size() != 2) return fail(Code::BadValue, at, say(tr(L"%ls needs a lowest and a highest number"), {label}));
            for (size_t i = 0; i < 2; ++i)
                if (!whole(v.items[i], a.lo, a.hi, at + "/" + std::to_string(i), label)) return false;
            if (*v.items[0].integer() > *v.items[1].integer())
                return fail(Code::BadValue, at, say(tr(L"%ls must start with its lowest number"), {label}));
            return true;
        }
        case T::AiScript:
            if (v.is(Kind::String)) return wordOf(kAiScripts, v.text) || fail(Code::BadValue, at, say(tr(L"%ls cannot be \"%ls\" here"), {label, wide(v.text)}));
            return whole(v, 0, 127, at, label);
        case T::Sound: return bytes(v, 1, 64, true, at, label);
        case T::Objectives: {
            if (!v.is(Kind::Array)) return wrongType(at, label);
            if (v.items.size() > kObjectivesMax) return fail(Code::TooMany, at, say(tr(L"A briefing can have %ls objectives at most"), {num(int64_t(kObjectivesMax))}));
            for (size_t i = 0; i < v.items.size(); ++i)
                if (!objective(v.items[i], at + "/" + std::to_string(i), label)) return false;
            return true;
        }
        case T::HudObjectives: {
            if (!v.is(Kind::Array)) return wrongType(at, label);
            if (v.items.size() > kObjectivesMax) return fail(Code::TooMany, at, say(tr(L"A player can have %ls objectives at most"), {num(int64_t(kObjectivesMax))}));
            for (size_t i = 0; i < v.items.size(); ++i) {
                const std::string here = at + "/" + std::to_string(i);
                if (!objective(v.items[i], here, label)) return false;
                // (an empty line would be no line on the screen)
                if (v.items[i].text.empty()) return fail(Code::BadValue, here, say(tr(L"%ls cannot have an empty line"), {label}));
            }
            return true;
        }
        default: return true;  // (the types that depend on the block are another one by here)
        }
        return nested(a, v, at, label);
    }
    bool unitVariable(const Value& v, const std::string& at, const std::wstring& label) {
        if (!v.is(Kind::String)) return wrongType(at, label);
        if (n.unitVars.count(v.text)) return true;
        return fail(Code::UnknownName, at, v.text.empty() ? say(tr(L"%ls is not set. Add a unit variable first."), {label})
                                                          : say(tr(L"The unit variable \"%ls\" does not exist"), {wide(v.text)}));
    }
    bool nested(const Arg& a, const Value& v, const std::string& at, const std::wstring& label) {
        bool known = false;
        const std::vector<Arg> args = argsIn(n, a, v, known);
        if (!known) return missing(at, label);
        return arguments(args, v, at, {});
    }
    bool arguments(const std::vector<Arg>& args, const Value& v, const std::string& at, std::vector<std::string_view> known) {
        for (const Arg& a : args) {
            known.push_back(a.key);
            const std::string here = at + "/" + a.key;
            const Value* x = v.get(a.key);
            if (x && a.feature && !n.features.count(a.feature)) return needsFeature(tr(a.label), a.feature, here);
            if (x && !value(a, *x, here)) return false;
            if (!x && !a.def && !a.optional) return missing(here, tr(a.label));
        }
        return noOthers(v, known, at);
    }

    // OPT-01: what a feature that is off has is bad_value.
    bool needsFeature(const std::wstring& what, std::string_view feature, const std::string& at) {
        for (const Feature& f : features())
            if (feature == f.id) return fail(Code::BadValue, at, say(tr(L"%ls needs the optional feature %ls, which is off in the Settings tab"), {what, tr(f.name)}));
        return fail(Code::BadValue, at, what);
    }

    // ---------------------------------------------------------------- the document

    bool block(const Value& v, bool action, const std::string& at) {
        if (!v.is(Kind::Object)) return wrongType(at, action ? tr(L"Action") : tr(L"Condition"));
        const Value* type = v.get("type");
        if (!type) return missing(at + "/type", tr(L"Type"));
        if (!type->is(Kind::String)) return wrongType(at + "/type", tr(L"Type"));
        const Block* b = blockOf(type->text);
        if (!b || b->info.action != action)
            return fail(Code::UnknownBlock, at + "/type", say(action ? tr(L"There is no action \"%ls\"") : tr(L"There is no condition \"%ls\""), {wide(type->text)}));
        if (b->info.feature && !n.features.count(b->info.feature)) return needsFeature(tr(b->info.name), b->info.feature, at + "/type");
        return arguments(argsOf(n, *b, v), v, at, {"type"});
    }

    // An object's own key: there and of its kind (`needed`), or null.
    const Value* key(const Value& v, const char* k, Kind kind, bool needed, const std::string& at, const std::wstring& label) {
        const Value* x = v.get(k);
        if (!x) {
            if (needed) missing(at + "/" + k, label);
            return nullptr;
        }
        if (!x->is(kind)) return wrongType(at + "/" + k, label), nullptr;
        return x;
    }
    template <class F>
    bool list(const Value& root, const char* k, const std::string& at, size_t most, const std::wstring& label, bool needed, F&& each) {
        const Value* a = key(root, k, Kind::Array, needed, at, label);
        if (found || !a) return !found;
        const std::string here = at + "/" + k;
        if (a->items.size() > most) return fail(Code::TooMany, here, say(tr(L"There can be %ls %ls at most"), {num(int64_t(most)), label}));
        for (size_t i = 0; i < a->items.size(); ++i)
            if (!each(a->items[i], here + "/" + std::to_string(i), i)) return false;
        return true;
    }
    bool name(const Value& v, std::set<std::string>& seen, const std::string& at) {
        const std::wstring label = tr(L"Name");
        const Value* x = key(v, "name", Kind::String, true, at, label);
        if (!x) return false;
        if (!goodName(x->text))
            return fail(Code::BadValue, at + "/name", say(tr(L"\"%ls\" cannot be a variable. Use letters, digits and _, 32 at most, and start with no digit."), {wide(x->text)}));
        if (!seen.insert(x->text).second) return fail(Code::BadValue, at + "/name", say(tr(L"Two variables have the name \"%ls\""), {wide(x->text)}));
        return true;
    }
    // "global" or "player"; `perPlayer` gets which.
    bool scope(const Value& v, const std::string& at, bool& perPlayer) {
        const Value* x = key(v, "scope", Kind::String, false, at, tr(L"Scope"));
        if (found) return false;
        perPlayer = x && x->text == "player";
        return !x || perPlayer || x->text == "global" || fail(Code::BadValue, at + "/scope", tr(L"Scope must be global or player"));
    }

    bool location(const Value& v, std::set<int64_t>& ids, const std::string& at) {
        if (!v.is(Kind::Object)) return wrongType(at, tr(L"Location"));
        const Value* id = key(v, "id", Kind::Number, true, at, tr(L"Number"));
        if (!id || !whole(*id, 1, kMaxLocations, at + "/id", tr(L"Number"))) return false;
        if (!ids.insert(*id->integer()).second) return fail(Code::BadValue, at + "/id", say(tr(L"Two locations have the number %ls"), {num(*id->integer())}));
        const Value* nm = key(v, "name", Kind::String, true, at, tr(L"Name"));
        if (!nm || !bytes(*nm, 1, 64, true, at + "/name", tr(L"Name"))) return false;
        const Value* r = key(v, "rect", Kind::Array, true, at, tr(L"Rectangle"));
        if (!r) return false;
        if (r->items.size() != 4) return fail(Code::BadValue, at + "/rect", tr(L"A rectangle has four sides"));
        for (size_t i = 0; i < 4; ++i)
            if (!whole(r->items[i], 0, 128, at + "/rect/" + std::to_string(i), tr(L"Rectangle"))) return false;
        if (*r->items[0].integer() >= *r->items[2].integer() || *r->items[1].integer() >= *r->items[3].integer())
            return fail(Code::BadValue, at + "/rect", tr(L"A location must be at least one tile wide and high"));
        const Value* layers = key(v, "layers", Kind::Array, false, at, tr(L"Layers"));
        if (found) return false;
        if (layers) {
            std::set<std::string> seen;
            if (layers->items.empty()) return fail(Code::BadValue, at + "/layers", tr(L"A location needs land, sea or air"));
            for (size_t i = 0; i < layers->items.size(); ++i) {
                const Value& x = layers->items[i];
                const std::string here = at + "/layers/" + std::to_string(i);
                if (!x.is(Kind::String)) return wrongType(here, tr(L"Layers"));
                if ((x.text != "land" && x.text != "sea" && x.text != "air") || !seen.insert(x.text).second)
                    return fail(Code::BadValue, here, tr(L"Layers must be land, sea or air, each once"));
            }
        }
        return noOthers(v, {"id", "name", "rect", "layers"}, at);
    }

    bool trigger(const Value& v, const std::string& at) {
        if (!v.is(Kind::Object)) return wrongType(at, tr(L"Trigger"));
        const Value* nm = key(v, "name", Kind::String, false, at, tr(L"Name"));
        if (found || (nm && !bytes(*nm, 0, 64, false, at + "/name", tr(L"Name")))) return false;
        const Value* note = key(v, "comment", Kind::String, false, at, tr(L"Comment"));
        if (found || (note && !bytes(*note, 0, 1024, false, at + "/comment", tr(L"Comment")))) return false;
        std::set<std::string> seen;
        if (!list(v, "players", at, 9, tr(L"Players"), true, [&](const Value& x, const std::string& here, size_t) {
                if (!x.is(Kind::String)) return wrongType(here, tr(L"Players"));
                const bool slot = x.text.size() == 2 && x.text[0] == 'P' && x.text[1] >= '1' && x.text[1] <= '8';
                if ((!slot && x.text != "All") || !seen.insert(x.text).second)
                    return fail(Code::BadValue, here, tr(L"The owners must be Player 1 to Player 8 or All players, each once"));
                return true;
            }))
            return false;
        if (seen.empty()) return fail(Code::BadValue, at + "/players", tr(L"The trigger has no owner. Select at least one player."));
        return list(v, "conditions", at, kMaxConditions, tr(L"conditions"), true,
                    [&](const Value& x, const std::string& here, size_t) { return block(x, false, here); }) &&
               list(v, "actions", at, kMaxActions, tr(L"actions"), true, [&](const Value& x, const std::string& here, size_t) { return block(x, true, here); }) &&
               noOthers(v, {"name", "comment", "players", "conditions", "actions"}, at);
    }

    bool document(const Value& root) {
        if (!root.is(Kind::Object)) return wrongType("", tr(L"The trigger data"));
        const Value* f = key(root, "format", Kind::String, true, "", tr(L"Format"));
        if (!f) return false;
        if (f->text != "war2-triggers") return fail(Code::BadValue, "/format", tr(L"The trigger data is not for Warcraft II"));
        const Value* c = key(root, "cycleTicks", Kind::Number, false, "", tr(L"Cycle length"));
        if (found || (c && !whole(*c, 1, 255, "/cycleTicks", tr(L"Cycle length")))) return false;
        const Value* g = key(root, "gameRules", Kind::String, false, "", tr(L"Game rules"));
        if (found) return false;
        if (g && g->text != "off" && g->text != "keep") return fail(Code::BadValue, "/gameRules", tr(L"Game rules must be off or keep"));
        const Value* b = key(root, "briefing", Kind::Object, false, "", tr(L"Briefing"));
        if (found) return false;
        if (b) {
            static const std::vector<Arg> kBriefing = [] {
                Arg title, text, back;
                title.key = "title", title.type = T::Text, title.label = L"Title", title.optional = true;
                text.key = "text", text.type = T::Lines, text.label = L"Text";
                back.key = "background", back.label = L"Background", back.words = &kBackgroundWords;
                Arg goals, music;
                goals.key = "objectives", goals.type = T::Objectives, goals.label = L"Objectives", goals.optional = true;
                music.key = "music", music.label = L"Music", music.words = &kSongWords, music.optional = true, music.feature = "music";
                return std::vector<Arg>{title, text, back, goals, music};
            }();
            if (!arguments(kBriefing, *b, "/briefing", {})) return false;
        }
        std::set<std::string> names;
        if (!list(root, "requires", "", features().size(), tr(L"optional features"), false, [&](const Value& x, const std::string& at, size_t) {
                if (!x.is(Kind::String)) return wrongType(at, tr(L"Optional feature"));
                if (std::none_of(features().begin(), features().end(), [&](const Feature& k) { return x.text == k.id; }))
                    return fail(Code::Unsupported, at, say(tr(L"The optional feature \"%ls\" is not known"), {wide(x.text)}));
                return names.insert(x.text).second || fail(Code::BadValue, at, tr(L"An optional feature is listed twice"));
            }))
            return false;
        // (the top-level keys come before the lists: VAL-01)
        if (!noOthers(root, {"format", "cycleTicks", "gameRules", "briefing", "requires", "locations", "switches", "vars", "unitVars", "triggers"}, "")) return false;
        std::set<int64_t> ids;
        if (!list(root, "locations", "", kMaxLocations, tr(L"locations"), false, [&](const Value& v, const std::string& at, size_t) { return location(v, ids, at); }))
            return false;
        ids.clear();
        if (!list(root, "switches", "", kMaxSwitches, tr(L"switches"), false, [&](const Value& v, const std::string& at, size_t) {
                if (!v.is(Kind::Object)) return wrongType(at, tr(L"Switch"));
                const Value* id = key(v, "id", Kind::Number, true, at, tr(L"Number"));
                if (!id || !whole(*id, 1, kMaxSwitches, at + "/id", tr(L"Number"))) return false;
                if (!ids.insert(*id->integer()).second) return fail(Code::BadValue, at + "/id", say(tr(L"Two switches have the number %ls"), {num(*id->integer())}));
                const Value* nm = key(v, "name", Kind::String, true, at, tr(L"Name"));
                return nm && bytes(*nm, 1, 64, false, at + "/name", tr(L"Name")) && noOthers(v, {"id", "name"}, at);
            }))
            return false;
        names.clear();
        if (!list(root, "vars", "", SIZE_MAX, tr(L"variables"), false, [&](const Value& v, const std::string& at, size_t) {
                if (!v.is(Kind::Object)) return wrongType(at, tr(L"Variable"));
                bool each = false;
                if (!name(v, names, at) || !scope(v, at, each)) return false;
                const Value* s = key(v, "signed", Kind::Bool, false, at, tr(L"Signed"));
                const Value* i = found ? nullptr : key(v, "initial", Kind::Number, false, at, tr(L"Initial value"));
                if (found) return false;
                const bool neg = s && s->flag;
                if (i && !whole(*i, neg ? kSignedMin : 0, neg ? kSignedMax : kUnsignedMax, at + "/initial", tr(L"Initial value"))) return false;
                return noOthers(v, {"name", "scope", "signed", "initial"}, at);
            }))
            return false;
        if (!list(root, "unitVars", "", SIZE_MAX, tr(L"unit variables"), false, [&](const Value& v, const std::string& at, size_t) {
                if (!v.is(Kind::Object)) return wrongType(at, tr(L"Unit variable"));
                bool each = false;
                if (!name(v, names, at) || !scope(v, at, each)) return false;
                const Value* p = key(v, "placed", Kind::Number, false, at, tr(L"Placed unit"));
                if (found) return false;
                if (p) {
                    const std::wstring who = wide(v.get("name")->text);
                    if (each) return fail(Code::BadValue, at + "/placed", say(tr(L"%ls has a value for each player, so it cannot start with a placed unit"), {who}));
                    const auto x = p->integer();
                    if (!x || *x < 0 || (units >= 0 && *x >= units) || *x >= kGonePlaced)
                        return fail(Code::BadValue, at + "/placed", say(tr(L"The placed unit of %ls is not on the map any more"), {who}));
                }
                return noOthers(v, {"name", "scope", "placed"}, at);
            }))
            return false;
        if (!list(root, "triggers", "", kMaxTriggers, tr(L"triggers"), true, [&](const Value& v, const std::string& at, size_t) { return trigger(v, at); })) return false;
        if (root.get("triggers")->items.empty()) return fail(Code::BadValue, "/triggers", tr(L"There are no triggers"));
        return true;
    }
};

}  // namespace

std::optional<Problem> check(std::string_view json, int units) {
    if (json.size() > kDocumentMax) return Problem{Code::TooLarge, "", tr(L"The triggers take more than 1 MB")};
    Value root;
    if (!parseJson(json, root)) return Problem{Code::NotJson, "", tr(L"The trigger data cannot be read as JSON")};
    Checker c;
    c.n = namesOf(root);
    c.units = units;
    c.document(root);
    return c.found;
}

std::optional<Problem> check(const Document& d, int units) { return check(write(d), units); }

std::vector<Warning> warnings(const Document& doc, int mapWidth, int mapHeight) {
    Document d = doc;
    const Names n = namesOf(d);
    std::vector<Warning> out;
    for (size_t i = 0; i < d.locations.size(); ++i) {
        const Location& l = d.locations[i];
        if (l.right > mapWidth || l.bottom > mapHeight || l.left < 0 || l.top < 0)
            out.push_back({"/locations/" + std::to_string(i), say(tr(L"The location %ls is partly or fully outside the map"), {wide(l.name)})});
    }
    for (size_t i = 0; i < d.triggers.size(); ++i) {
        Trigger& t = d.triggers[i];
        const std::string at = "/triggers/" + std::to_string(i);
        if (t.conditions.empty()) out.push_back({at, tr(L"The trigger has no conditions, so it does not run")});
        const bool several = t.players.size() > 1 || std::find(t.players.begin(), t.players.end(), "All") != t.players.end();
        for (size_t k = 0; k < t.actions.size(); ++k) {
            Value& b = t.actions[k];
            const std::string here = at + "/actions/" + std::to_string(k);
            const std::string type = b.get("type")->text;
            if (type == "act.wait" && several) out.push_back({here, tr(L"The trigger has several owners, and each one waits on its own")});
            if (type != "act.text") continue;
            const Value* text = b.get("text");
            std::vector<Placeholder> in;
            size_t shortest = 0, widest = 0;
            if (text && placeholders(n, text->text, in, shortest, widest) && shortest <= kTextMax && widest > kTextMax)
                out.push_back({here, tr(L"The message can be longer than 199 characters, and the game cuts it there")});
        }
    }
    return out;
}

}  // namespace pfe::triggers

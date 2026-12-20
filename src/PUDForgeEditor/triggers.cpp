// The trigger document as it is edited: read, written in its canonical form (DOC-04), repaired after a change, and the
// references between its parts. triggers_check.cpp says what is wrong with one, triggers_view.cpp what it looks like.

#include "triggers.h"

#include <algorithm>

#include "pudforge/pudforge.h"

#include "triggers_schema.h"

namespace pfe::triggers {

using namespace detail;
using Kind = Value::Kind;

namespace detail {

// ------------------------------------------------------------------ names

Names namesOf(const Document& d) {
    Names n;
    for (const Variable& v : d.vars) n.vars[v.name] = {v.perPlayer, v.isSigned}, n.varOrder.push_back(v.name);
    for (const UnitVariable& v : d.unitVars) n.unitVars[v.name] = v.perPlayer, n.unitVarOrder.push_back(v.name);
    for (const Location& l : d.locations) n.locations[l.id] = l.name;
    for (const SwitchName& s : d.switches) n.switches[s.id] = s.name;
    n.features.insert(d.features.begin(), d.features.end());
    return n;
}

Names namesOf(const Value& document) {
    Names n;
    const auto list = [&](const char* key) {
        const Value* v = document.get(key);
        return v && v->is(Kind::Array) ? v->items : std::vector<Value>{};
    };
    const auto text = [](const Value& v, const char* key) { return v.get(key) ? v.get(key)->text : std::string(); };
    for (const Value& v : list("vars")) {
        const Value* s = v.get("signed");
        n.vars[text(v, "name")] = {text(v, "scope") == "player", s && s->flag};
        n.varOrder.push_back(text(v, "name"));
    }
    for (const Value& v : list("unitVars")) n.unitVars[text(v, "name")] = text(v, "scope") == "player", n.unitVarOrder.push_back(text(v, "name"));
    for (const Value& v : list("locations"))
        if (const Value* id = v.get("id"); id && id->integer()) n.locations[int(*id->integer())] = text(v, "name");
    for (const Value& v : list("switches"))
        if (const Value* id = v.get("id"); id && id->integer()) n.switches[int(*id->integer())] = text(v, "name");
    for (const Value& v : list("requires")) n.features.insert(v.text);
    return n;
}

// ------------------------------------------------------------------ defaults and repair

Value defaultOf(const Arg& a) {
    Value v;
    if (a.def) parseJson(a.def, v);
    return v;
}
bool isDefault(const Arg& a, const Value& v) { return a.def && defaultOf(a) == v; }

Value starter(const Names& n, const Arg& a) {
    if (a.def) return defaultOf(a);
    switch (a.type) {
    case T::Choice: return Value::string(a.words->front().id);
    case T::Bool: return Value::boolean(true);
    case T::Player:
    case T::Players: return Value::string("Current");
    case T::UnitType:
    case T::Upgrade: return Value::number(0);
    case T::UnitFilter: return Value::string("any");
    case T::Location: return Value::number(n.locations.empty() ? a.lo : n.locations.begin()->first);
    case T::Switch: return Value::number(n.switches.empty() ? 1 : n.switches.begin()->first);
    case T::Small: return Value::number(a.lo);
    case T::Number: return Value::number(std::max<int64_t>(1, a.lo));
    case T::MapName: return Value::string("next.pud");
    case T::AiScript: return Value::string("passive");
    case T::Sound: return Value::string("chime");
    case T::Objectives:
    case T::HudObjectives: return Value::array();
    case T::Var: return Value::string(n.varOrder.empty() ? "" : n.varOrder.front());
    case T::UnitVar:
    case T::UnitRef: return Value::string(n.unitVarOrder.empty() ? "" : n.unitVarOrder.front());
    case T::Units: {
        Value v = Value::object();
        v.set("unit", Value::string("any"));
        v.set("player", Value::string("Current"));
        return v;
    }
    case T::Range: {
        Value v = Value::array();
        v.items = {Value::number(1), Value::number(6)};
        return v;
    }
    case T::Source: {
        Value v = Value::object();
        Arg range;
        range.type = T::Range;
        v.set("random", starter(n, range));
        return v;
    }
    default: return Value::string("");
    }
}

namespace {
// A nested argument's own keys: what `arrange` does to a block, one level down.
void arrangeValue(const Names& n, const Arg& a, Value& v, bool fix) {
    if (a.type == T::Filters && v.is(Kind::Array)) {
        for (Value& f : v.items) {
            bool known = false;
            const std::vector<Arg> args = argsIn(n, a, f, known);
            if (known) arrange(n, f, args, fix);
        }
        return;
    }
    if (!v.is(Kind::Object)) return;
    bool known = false;
    const std::vector<Arg> args = argsIn(n, a, v, known);
    if (!known) return;
    arrange(n, v, args, fix);
    // A unit variable with no player to name is written as its name alone.
    if (a.type == T::UnitRef && v.keys.size() == 1 && v.keys[0] == "var") {
        Value name = v.items[0];
        v = std::move(name);
    }
}
}  // namespace

void arrange(const Names& n, Value& object, const std::vector<Arg>& args, bool fix) {
    Value out = Value::object();
    for (const Arg& a : args) {
        Value* v = object.get(a.key);
        if (!v) {
            if (fix && !a.def && !a.optional) out.set(a.key, starter(n, a));
            continue;
        }
        arrangeValue(n, a, *v, fix);
        if (!isDefault(a, *v)) out.set(a.key, *v);
    }
    // What the engine does not know stays in sight of the checker, unless this is the repair of an edit.
    if (!fix)
        for (size_t i = 0; i < object.keys.size(); ++i) {
            const bool known = std::any_of(args.begin(), args.end(), [&](const Arg& a) { return object.keys[i] == a.key; });
            if (!known) out.set(object.keys[i], object.items[i]);
        }
    object = std::move(out);
}

void arrangeBlock(const Names& n, Value& block, bool fix) {
    const Value* t = block.get("type");
    const Block* b = t ? blockOf(t->text) : nullptr;
    if (!b) return;
    const Value type = *t;
    // Two rounds: the arguments a block has can hang on one that the first round put there (a spell's target).
    for (int round = 0; round < (fix ? 2 : 1); ++round) {
        const std::vector<Arg> args = argsOf(n, *b, block);
        block.erase("type");
        arrange(n, block, args, fix);
        block.keys.insert(block.keys.begin(), "type");
        block.items.insert(block.items.begin(), type);
    }
}

void visit(const Names& n, Value& block, const std::string& at, const Visitor& f) {
    const Value* t = block.get("type");
    const Block* b = t ? blockOf(t->text) : nullptr;
    if (!b) return;
    const std::function<void(const std::vector<Arg>&, Value&, const std::string&)> walk = [&](const std::vector<Arg>& args, Value& object,
                                                                                              const std::string& p) {
        for (const Arg& a : args) {
            Value* v = object.get(a.key);
            if (!v) continue;
            const std::string here = p + "/" + a.key;
            bool known = false;
            if (a.type == T::Filters) {
                for (size_t i = 0; i < v->items.size(); ++i) {
                    const std::vector<Arg> inner = argsIn(n, a, v->items[i], known);
                    walk(inner, v->items[i], here + "/" + std::to_string(i));
                }
            } else if (v->is(Kind::Object)) {
                const std::vector<Arg> inner = argsIn(n, a, *v, known);
                walk(inner, *v, here);
            } else {
                f(a, *v, here);
            }
        }
    };
    walk(argsOf(n, *b, block), block, at);
}

// ------------------------------------------------------------------ texts

bool placeholders(const Names& n, const std::string& text, std::vector<Placeholder>& out, size_t& shortest, size_t& widest) {
    out.clear();
    shortest = widest = 0;
    for (size_t i = 0; i < text.size();) {
        const char c = text[i];
        if (c != '{' && c != '}') {
            ++shortest, ++widest, ++i;
            continue;
        }
        if (i + 1 < text.size() && text[i + 1] == c) {
            ++shortest, ++widest, i += 2;
            continue;
        }
        const size_t end = text.find('}', i);
        if (c == '}' || end == std::string::npos) return false;
        Placeholder p;
        p.from = i, p.to = end + 1;
        p.name = text.substr(i + 1, end - i - 1);
        if (const size_t colon = p.name.find(':'); colon != std::string::npos) {
            const std::string who = p.name.substr(colon + 1);
            p.name.resize(colon);
            if (who.size() != 2 || who[0] != 'P' || who[1] < '1' || who[1] > '8') return false;
            p.player = who[1] - '1';
        }
        const auto it = n.vars.find(p.name);
        shortest += 1;
        widest += it != n.vars.end() && it->second.isSigned ? 11 : 10;  // "-2147483648", "4294967295"
        out.push_back(std::move(p));
        i = end + 1;
    }
    return true;
}

std::wstring wide(std::string_view s) {
    std::wstring out;
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        const size_t n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1;
        unsigned cp = n == 1 ? (c < 0x80 ? c : 0xFFFDu) : c & (0xFFu >> (n + 1));
        for (size_t k = 1; k < n && i + k < s.size(); ++k) cp = cp << 6 | (static_cast<unsigned char>(s[i + k]) & 0x3Fu);
        i += n;
        if (sizeof(wchar_t) == 2 && cp >= 0x10000) {
            cp -= 0x10000;
            out += wchar_t(0xD800 + (cp >> 10));
            out += wchar_t(0xDC00 + (cp & 0x3FF));
        } else {
            out += wchar_t(cp);
        }
    }
    return out;
}

std::wstring say(const wchar_t* format, std::initializer_list<std::wstring> args) {
    std::wstring out;
    auto next = args.begin();
    for (const wchar_t* p = format; *p; ++p) {
        if (p[0] == L'%' && p[1] == L'l' && p[2] == L's') {
            if (next != args.end()) out += *next++;
            p += 2;
        } else {
            out += *p;
        }
    }
    return out;
}

}  // namespace detail

// ------------------------------------------------------------------ the document

const Location* Document::location(int id) const {
    for (const Location& l : locations)
        if (l.id == id) return &l;
    return nullptr;
}
const Variable* Document::var(std::string_view name) const {
    for (const Variable& v : vars)
        if (v.name == name) return &v;
    return nullptr;
}
const UnitVariable* Document::unitVar(std::string_view name) const {
    for (const UnitVariable& v : unitVars)
        if (v.name == name) return &v;
    return nullptr;
}
bool Document::hasFeature(std::string_view id) const { return std::find(features.begin(), features.end(), id) != features.end(); }
bool Document::empty() const {
    return triggers.empty() && locations.empty() && switches.empty() && vars.empty() && unitVars.empty() && features.empty() && !briefing && cycleTicks == 1 &&
           !keepGameRules;
}

Place placeOf(const std::string& at) {
    Place p;
    constexpr std::string_view kTriggers = "/triggers/";
    if (at.compare(0, kTriggers.size(), kTriggers) != 0) return p;
    size_t i = kTriggers.size();
    const auto number = [&] {
        int n = -1;
        for (; i < at.size() && at[i] >= '0' && at[i] <= '9'; ++i) n = std::max(0, n) * 10 + (at[i] - '0');
        return n;
    };
    p.trigger = number();
    for (const auto& [word, action] : {std::pair<std::string_view, bool>{"/conditions/", false}, {"/actions/", true}})
        if (at.compare(i, word.size(), word) == 0) {
            i += word.size();
            p.action = action;
            p.index = number();
            break;
        }
    return p;
}

// ------------------------------------------------------------------ reading

namespace {

// An object of the document's own lists: its keys taken one by one, and no others left over.
struct Taker {
    const Value& v;
    bool ok = true;
    size_t taken = 0;
    explicit Taker(const Value& o) : v(o), ok(o.is(Kind::Object)) {}

    const Value* take(const char* key, Kind kind) {
        const Value* x = v.get(key);
        if (!x) return nullptr;
        ++taken;
        if (!x->is(kind)) return ok = false, nullptr;
        return x;
    }
    void text(const char* key, std::string& out) {
        if (const Value* x = take(key, Kind::String)) out = x->text;
    }
    void flag(const char* key, bool& out) {
        if (const Value* x = take(key, Kind::Bool)) out = x->flag;
    }
    template <class N>
    void number(const char* key, N& out) {
        const Value* x = take(key, Kind::Number);
        if (!x) return;
        const auto n = x->integer();
        // (what a rectangle or a number of this document can hold at all: the checker says more)
        if (!n || *n < kSignedMin || *n > kUnsignedMax) ok = false;
        else out = N(*n);
    }
    bool scope(const char* key) {
        std::string s = "global";
        text(key, s);
        if (s != "global" && s != "player") ok = false;
        return s == "player";
    }
    bool done() const { return ok && taken == v.keys.size(); }
};

bool readLocation(const Value& v, Location& l) {
    Taker t(v);
    t.number("id", l.id);
    t.text("name", l.name);
    if (const Value* r = t.take("rect", Kind::Array)) {
        int* at[4] = {&l.left, &l.top, &l.right, &l.bottom};
        if (r->items.size() != 4) return false;
        for (int i = 0; i < 4; ++i) {
            const auto n = r->items[size_t(i)].integer();
            if (!n || *n < -1000 || *n > 1000) return false;
            *at[i] = int(*n);
        }
    }
    if (const Value* a = t.take("layers", Kind::Array)) {
        l.layers = 0;
        for (const Value& x : a->items) {
            const unsigned bit = x.text == "land" ? kLand : x.text == "sea" ? kSea : x.text == "air" ? kAir : 0;
            if (!bit || (l.layers & bit)) return false;
            l.layers |= bit;
        }
    }
    return t.done();
}

bool readTrigger(const Value& v, Trigger& g) {
    Taker t(v);
    t.text("name", g.name);
    t.text("comment", g.comment);
    if (const Value* a = t.take("players", Kind::Array))
        for (const Value& x : a->items) {
            if (!x.is(Kind::String)) return false;
            g.players.push_back(x.text);
        }
    for (const auto& [key, list] : {std::pair<const char*, std::vector<Value>*>{"conditions", &g.conditions}, {"actions", &g.actions}})
        if (const Value* a = t.take(key, Kind::Array))
            for (const Value& x : a->items) {
                const Value* type = x.get("type");
                if (!type || !type->is(Kind::String)) return false;
                list->push_back(x);
            }
    return t.done();
}

bool readDocument(const Value& root, Document& d) {
    Taker t(root);
    std::string format, rules = "off";
    t.text("format", format);
    t.number("cycleTicks", d.cycleTicks);
    t.text("gameRules", rules);
    if (format != "war2-triggers" || (rules != "off" && rules != "keep")) return false;
    d.keepGameRules = rules == "keep";
    if (const Value* b = t.take("briefing", Kind::Object)) {
        d.briefing.emplace();
        Taker in(*b);
        in.text("title", d.briefing->title);
        in.text("text", d.briefing->text);
        in.text("background", d.briefing->background);
        if (const Value* o = in.take("objectives", Kind::Array))
            for (const Value& x : o->items) {
                if (!x.is(Kind::String)) return false;
                d.briefing->objectives.push_back(x.text);
            }
        in.text("music", d.briefing->music);
        if (!in.done()) return false;
    }
    if (const Value* a = t.take("requires", Kind::Array))
        for (const Value& x : a->items) {
            if (!x.is(Kind::String)) return false;
            d.features.push_back(x.text);
        }
    if (const Value* a = t.take("locations", Kind::Array))
        for (const Value& x : a->items)
            if (!readLocation(x, d.locations.emplace_back())) return false;
    if (const Value* a = t.take("switches", Kind::Array))
        for (const Value& x : a->items) {
            SwitchName& s = d.switches.emplace_back();
            Taker in(x);
            in.number("id", s.id);
            in.text("name", s.name);
            if (!in.done()) return false;
        }
    if (const Value* a = t.take("vars", Kind::Array))
        for (const Value& x : a->items) {
            Variable& r = d.vars.emplace_back();
            Taker in(x);
            in.text("name", r.name);
            r.perPlayer = in.scope("scope");
            in.flag("signed", r.isSigned);
            in.number("initial", r.initial);
            if (!in.done()) return false;
        }
    if (const Value* a = t.take("unitVars", Kind::Array))
        for (const Value& x : a->items) {
            UnitVariable& r = d.unitVars.emplace_back();
            Taker in(x);
            in.text("name", r.name);
            r.perPlayer = in.scope("scope");
            in.number("placed", r.placed);
            if (!in.done()) return false;
        }
    if (const Value* a = t.take("triggers", Kind::Array))
        for (const Value& x : a->items)
            if (!readTrigger(x, d.triggers.emplace_back())) return false;
    return t.done();
}

}  // namespace

bool read(std::string_view json, Document& out, Problem& why) {
    out = Document{};
    Value root;
    if (parseJson(json, root) && readDocument(root, out)) return true;
    out = Document{};
    if (const auto p = check(json)) why = *p;
    else why = {Code::BadValue, "", {}};
    return false;
}

// ------------------------------------------------------------------ writing

std::string write(const Document& d) {
    const Names n = namesOf(d);
    const auto text = [](const std::string& s) { return Value::string(s); };
    Value root = Value::object();
    root.set("format", text("war2-triggers"));
    if (d.cycleTicks != 1) root.set("cycleTicks", Value::number(d.cycleTicks));
    if (d.keepGameRules) root.set("gameRules", text("keep"));
    if (d.briefing) {
        Value b = Value::object();
        if (!d.briefing->title.empty()) b.set("title", text(d.briefing->title));
        b.set("text", text(d.briefing->text));
        b.set("background", text(d.briefing->background));
        if (!d.briefing->objectives.empty()) {
            Value o = Value::array();
            for (const std::string& s : d.briefing->objectives) o.items.push_back(text(s));
            b.set("objectives", std::move(o));
        }
        if (!d.briefing->music.empty()) b.set("music", text(d.briefing->music));
        root.set("briefing", std::move(b));
    }
    const auto list = [&root](const char* key, Value v) {
        if (!v.items.empty()) root.set(key, std::move(v));
    };
    Value a = Value::array();
    for (const std::string& f : d.features) a.items.push_back(text(f));
    list("requires", std::move(a));
    a = Value::array();
    for (const Location& l : d.locations) {
        Value v = Value::object(), rect = Value::array();
        v.set("id", Value::number(l.id));
        v.set("name", text(l.name));
        for (int x : {l.left, l.top, l.right, l.bottom}) rect.items.push_back(Value::number(x));
        v.set("rect", std::move(rect));
        if (l.layers != kAllLayers) {
            Value layers = Value::array();
            if (l.layers & kLand) layers.items.push_back(text("land"));
            if (l.layers & kSea) layers.items.push_back(text("sea"));
            if (l.layers & kAir) layers.items.push_back(text("air"));
            v.set("layers", std::move(layers));
        }
        a.items.push_back(std::move(v));
    }
    list("locations", std::move(a));
    a = Value::array();
    for (const SwitchName& s : d.switches) {
        Value v = Value::object();
        v.set("id", Value::number(s.id));
        v.set("name", text(s.name));
        a.items.push_back(std::move(v));
    }
    list("switches", std::move(a));
    a = Value::array();
    for (const Variable& r : d.vars) {
        Value v = Value::object();
        v.set("name", text(r.name));
        if (r.perPlayer) v.set("scope", text("player"));
        if (r.isSigned) v.set("signed", Value::boolean(true));
        if (r.initial) v.set("initial", Value::number(r.initial));
        a.items.push_back(std::move(v));
    }
    list("vars", std::move(a));
    a = Value::array();
    for (const UnitVariable& r : d.unitVars) {
        Value v = Value::object();
        v.set("name", text(r.name));
        if (r.perPlayer) v.set("scope", text("player"));
        if (r.placed >= 0) v.set("placed", Value::number(r.placed));
        a.items.push_back(std::move(v));
    }
    list("unitVars", std::move(a));
    a = Value::array();
    for (const Trigger& g : d.triggers) {
        Value v = Value::object(), players = Value::array();
        if (!g.name.empty()) v.set("name", text(g.name));
        if (!g.comment.empty()) v.set("comment", text(g.comment));
        for (const std::string& p : g.players) players.items.push_back(text(p));
        v.set("players", std::move(players));
        // (both lists are always there: the table gives them no default)
        for (const auto& [key, from] : {std::pair<const char*, const std::vector<Value>*>{"conditions", &g.conditions}, {"actions", &g.actions}}) {
            Value blocks = Value::array();
            for (Value b : *from) {
                arrangeBlock(n, b, false);
                blocks.items.push_back(std::move(b));
            }
            v.set(key, std::move(blocks));
        }
        a.items.push_back(std::move(v));
    }
    root.set("triggers", std::move(a));
    return writeJson(root);
}

// ------------------------------------------------------------------ edits

Value makeBlock(const Document& d, std::string_view type) {
    Value v = Value::object();
    v.set("type", Value::string(std::string(type)));
    arrangeBlock(namesOf(d), v, true);
    return v;
}

Value changeType(const Document& d, const Value& block, std::string_view type) {
    const Names n = namesOf(d);
    const Value* was = block.get("type");
    const Block *from = was ? blockOf(was->text) : nullptr, *to = blockOf(type);
    Value v = makeBlock(d, type);
    if (!from || !to) return v;
    const std::vector<Arg> old = argsOf(n, *from, block);
    // Twice: an argument can be there only after another one has its value (a variable's player).
    for (int pass = 0; pass < 2; ++pass) {
        for (const Arg& a : argsOf(n, *to, v))
            for (const Arg& b : old)
                if (const Value* x = block.get(b.key);
                    x && std::string_view(a.key) == b.key && a.type == b.type && a.words == b.words && a.lo == b.lo && a.hi == b.hi && a.flag == b.flag)
                    v.set(a.key, *x);
        arrangeBlock(n, v, true);
    }
    return v;
}

void applyField(const Document& d, Value& block, const Field& f, const Value& v) {
    if (f.set) f.set(block, v);
    arrangeBlock(namesOf(d), block, true);
}

namespace {
template <class F>
void eachBlock(Document& d, F&& f) {
    for (size_t t = 0; t < d.triggers.size(); ++t) {
        const std::string at = "/triggers/" + std::to_string(t);
        for (size_t i = 0; i < d.triggers[t].conditions.size(); ++i) f(d.triggers[t].conditions[i], at + "/conditions/" + std::to_string(i));
        for (size_t i = 0; i < d.triggers[t].actions.size(); ++i) f(d.triggers[t].actions[i], at + "/actions/" + std::to_string(i));
    }
}
bool hasPlaceholders(const Arg& a) { return a.type == T::Text || a.type == T::Lines; }
bool isObjectives(const Arg& a) { return a.type == T::Objectives || a.type == T::HudObjectives; }
}  // namespace

void repairAll(Document& d) {
    const Names n = namesOf(d);
    eachBlock(d, [&](Value& b, const std::string&) { arrangeBlock(n, b, true); });
}

std::vector<std::string> usesOf(const Document& doc, NameKind kind, const std::string& name) {
    Document d = doc;  // (visit hands out what it finds to change: here it is only looked at)
    const Names n = namesOf(d);
    std::vector<std::string> out;
    const auto inText = [&](const std::string& text) {
        std::vector<Placeholder> found;
        size_t lo = 0, hi = 0;
        placeholders(n, text, found, lo, hi);
        return std::any_of(found.begin(), found.end(), [&](const Placeholder& p) { return p.name == name; });
    };
    if (kind == NameKind::Feature && name == "music" && d.briefing && !d.briefing->music.empty()) out.push_back("/briefing");
    if (kind == NameKind::Variable && d.briefing &&
        (inText(d.briefing->text) || inText(d.briefing->title) || std::any_of(d.briefing->objectives.begin(), d.briefing->objectives.end(), inText)))
        out.push_back("/briefing");
    eachBlock(d, [&](Value& b, const std::string& at) {
        if (kind == NameKind::Feature) {
            const Block* block = blockOf(b.get("type")->text);
            if (!block) return;
            bool used = block->info.feature && name == block->info.feature;
            for (const Arg& a : block->args) used |= a.feature && name == a.feature && b.get(a.key);
            if (used) out.push_back(at);
            return;
        }
        bool used = false;
        visit(n, b, at, [&](const Arg& a, Value& v, const std::string&) {
            switch (kind) {
            case NameKind::Location: used |= a.type == T::Location && v.text == name; break;
            case NameKind::Switch: used |= a.type == T::Switch && v.text == name; break;
            case NameKind::Variable:
                used |= (a.type == T::Var && v.text == name) || (hasPlaceholders(a) && inText(v.text)) ||
                        (isObjectives(a) && std::any_of(v.items.begin(), v.items.end(), [&](const Value& x) { return inText(x.text); }));
                break;
            case NameKind::UnitVariable: used |= (a.type == T::UnitVar || a.type == T::UnitRef) && v.text == name; break;
            default: break;
            }
        });
        // (a selection that is a unit variable keeps its name one level down, as a UnitVar)
        if (used) out.push_back(at);
    });
    return out;
}

void rename(Document& d, NameKind kind, const std::string& from, const std::string& to) {
    const Names n = namesOf(d);
    const auto text = [&](std::string& s) {
        std::vector<Placeholder> found;
        size_t lo = 0, hi = 0;
        placeholders(n, s, found, lo, hi);
        for (auto p = found.rbegin(); p != found.rend(); ++p)
            if (p->name == from) s.replace(p->from + 1, from.size(), to);
    };
    const bool units = kind == NameKind::UnitVariable;
    if (!units && kind != NameKind::Variable) return;
    eachBlock(d, [&](Value& b, const std::string& at) {
        visit(n, b, at, [&](const Arg& a, Value& v, const std::string&) {
            if (units ? a.type == T::UnitVar || a.type == T::UnitRef : a.type == T::Var) {
                if (v.text == from) v.text = to;
            } else if (!units && hasPlaceholders(a)) {
                text(v.text);
            } else if (!units && isObjectives(a)) {
                for (Value& x : v.items) text(x.text);
            }
        });
    });
    if (!units && d.briefing) {
        text(d.briefing->title), text(d.briefing->text);
        for (std::string& s : d.briefing->objectives) text(s);
    }
    if (units) {
        for (UnitVariable& v : d.unitVars)
            if (v.name == from) v.name = to;
    } else {
        for (Variable& v : d.vars)
            if (v.name == from) v.name = to;
    }
}

void mapResized(pf_map* map, int dx, int dy) {
    size_t size = 0;
    uint8_t* text = pf_map_triggers(map, &size);
    if (!text) return;
    Document d;
    Problem why;
    const bool ok = read(std::string_view(reinterpret_cast<const char*>(text), size), d, why);
    pf_buffer_free(text);
    if (!ok || d.locations.empty()) return;
    const int w = pf_map_width(map), h = pf_map_height(map);
    for (Location& l : d.locations) {
        l.left = std::clamp(l.left + dx, 0, w - 1), l.right = std::clamp(l.right + dx, l.left + 1, w);
        l.top = std::clamp(l.top + dy, 0, h - 1), l.bottom = std::clamp(l.bottom + dy, l.top + 1, h);
    }
    const std::string json = write(d);
    pf_map_set_triggers(map, reinterpret_cast<const uint8_t*>(json.data()), json.size());
}

bool goodName(std::string_view s) {
    const auto letter = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; };
    if (s.empty() || s.size() > 32 || !letter(s[0])) return false;
    return std::all_of(s.begin(), s.end(), [&](char c) { return letter(c) || (c >= '0' && c <= '9'); });
}
bool nameTaken(const Document& d, std::string_view name) { return d.var(name) || d.unitVar(name); }
std::string freeName(const Document& d, const std::string& base) {
    std::string name = base;
    for (int i = 2; nameTaken(d, name); ++i) name = base + std::to_string(i);
    return name;
}
int freeLocation(const Document& d) {
    for (int id = 1; id <= kMaxLocations; ++id)
        if (!d.location(id)) return id;
    return 0;
}
int freeSwitch(const Document& d) {
    for (int id = 1; id <= kMaxSwitches; ++id)
        if (std::none_of(d.switches.begin(), d.switches.end(), [id](const SwitchName& s) { return s.id == id; })) return id;
    return 0;
}

}  // namespace pfe::triggers

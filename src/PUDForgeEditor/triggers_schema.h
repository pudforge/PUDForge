#pragma once

// The inside of triggers.h: what each block's arguments are. One description of an argument serves the checker
// (triggers_check.cpp), the canonical writer, the repair after an edit, and the sentences and rows the workspace shows
// (triggers_view.cpp).

#include <initializer_list>
#include <map>
#include <set>
#include <utility>

#include "triggers.h"

namespace pfe::triggers::detail {

// A value the document writes as a word, and what a person reads.
struct Word {
    const char* id;
    const wchar_t* name;
};
using Words = std::vector<Word>;

enum class T {
    Choice,       // one of `words`
    Bool,         // `words`, if any: what true and false read as
    Player,       // `flag`: Neutral is refused (PLY-02)
    Players,
    UnitType,     // `flag`: only one the game has an allowed bit for (act.allow)
    UnitFilter,
    Upgrade,      // one with an allowed bit: the researches, not the spells
    Location,     // from `lo`: 0 allows Anywhere
    Switch,
    Small,        // a whole number lo to hi, never a variable
    Number,       // a whole number lo to hi, or a variable's value (NUM-01)
    Text,         // one line, with placeholders, 199 bytes
    Lines,        // a briefing's text: newlines, 2,000 bytes
    MapName,
    Var,
    UnitVar,
    UnitRef,      // "Hero", or {"var", "player"}
    Units,        // a selection, or a unit variable
    Filters,      // a selection's `where`
    Range,        // [lo, hi]
    Source,       // act.var.copy's `from`
    ScopedPlayer, // Player or Players by the block, there only when the variable is one for each player (VAR-03)
    OrderPlace, OrderTarget, SpellPlace, SpellTarget,  // there by the order, by the spell
    AllowId,      // a unit type, an upgrade or a spell, by `what`
    AiScript,     // one of the game's AI scripts: a name the stock ones go by, or its number 0 to 127
    Sound,        // a sound's name, printable ASCII, 1 to 64 bytes
    Objectives,   // a briefing's objectives: up to 8 texts of 120 bytes
    HudObjectives,  // act.objectives: a briefing's limits, none empty; the list may be empty (it clears them)
};

struct Arg {
    const char* key = "";
    T type = T::Choice;
    const wchar_t* label = L"";
    const char* def = nullptr;  // the default, as JSON; null: there is none
    bool optional = false;      // may be left out with no default
    int64_t lo = 0, hi = 0;
    const Words* words = nullptr;
    bool flag = false;
    const char* feature = nullptr;  // the optional feature the argument needs (OPT-01): without it, it is not offered
};

struct Names {
    struct Var {
        bool perPlayer = false, isSigned = false;
    };
    std::map<std::string, Var, std::less<>> vars;
    std::map<std::string, bool, std::less<>> unitVars;  // whether one for each player
    std::map<int, std::string> locations, switches;
    std::vector<std::string> varOrder, unitVarOrder;
    std::set<std::string, std::less<>> features;
};
Names namesOf(const Document& d);
// From the document as it was read, whatever is wrong with it: VAL-01 resolves names against all of it.
Names namesOf(const Value& document);

struct Block {
    BlockInfo info;
    const wchar_t* says;  // the sentence: {key} is an argument, [...] goes when its argument is left out or the default
    std::vector<Arg> args;
};
const std::vector<Block>& schema();
const Block* blockOf(std::string_view type);

// The arguments a block has as it stands, in the order it is written, each with its final type.
std::vector<Arg> argsOf(const Names& n, const Block& b, const Value& v);
// The same for an argument that is an object; `known` false: no shape has those keys.
std::vector<Arg> argsIn(const Names& n, const Arg& a, const Value& v, bool& known);
// A selection's filters, and a copied value's sources, by the key that tells them apart.
using Kinds = std::vector<std::pair<const char*, const wchar_t*>>;
const Kinds& filterKinds();
const Kinds& sourceKinds();

bool isDefault(const Arg& a, const Value& v);
Value defaultOf(const Arg& a);
// The value a new argument starts with.
Value starter(const Names& n, const Arg& a);
// Puts an object's arguments right: what does not belong goes, what is needed comes, in order, defaults left out.
// `fix` false: only the order and the defaults (the canonical form of what is there).
void arrange(const Names& n, Value& object, const std::vector<Arg>& args, bool fix);
void arrangeBlock(const Names& n, Value& block, bool fix);

// Calls `f` for each argument that holds something, nested ones too, with its pointer.
using Visitor = std::function<void(const Arg&, Value&, const std::string&)>;
void visit(const Names& n, Value& block, const std::string& at, const Visitor& f);

extern const Words kPlayerWords, kGroupWords, kFilterWords, kSpellWords, kBackgroundWords, kAiScripts, kSongWords;
int spellTarget(std::string_view spell);  // 0 none, 1 a unit, 2 a location, -1 no such spell

// The {placeholders} of a text (TXT-01): the variable and the player it names (-1: none). False: its braces do not
// match. `shortest` and `widest`: its length with every number at one digit, and at its widest.
struct Placeholder {
    size_t from = 0, to = 0;  // in the text, the braces too
    std::string name;
    int player = -1;
};
bool placeholders(const Names& n, const std::string& text, std::vector<Placeholder>& out, size_t& shortest, size_t& widest);

// `format` with each %ls filled in turn (the library has no printf of its own, and a translation may be longer).
std::wstring say(const wchar_t* format, std::initializer_list<std::wstring> args);
std::wstring wide(std::string_view utf8);

constexpr int kUnitTypes = 110, kUpgrades = 52;
constexpr size_t kTextMax = 199, kLinesMax = 2000, kObjectivesMax = 8, kObjectiveMax = 120;
constexpr int64_t kUnsignedMax = 4294967295LL, kSignedMin = -2147483648LL, kSignedMax = 2147483647LL;

}  // namespace pfe::triggers::detail

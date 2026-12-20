#pragma once

// A map's triggers: the JSON document in the PUD's TRIG section (the w2r SDK's docs/map-triggers.md; its rule names, as
// VAL-01, are the ones in the comments here). The core keeps the section's bytes; everything that knows what they mean
// is here, without a window: the strict reader, the checker the engine's load repeats, the canonical writer, what each
// condition and action takes (one table drives the checker, the writer, the sentences and the inspector's fields, so
// none of them can disagree about a block), and the edits that keep references right.

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

struct pf_map;

namespace pfe::triggers {

// ------------------------------------------------------------------ JSON

// A JSON value. A number keeps its text: "1", "1.0" and "1e0" are three numbers here, and only the first is an integer.
struct Value {
    enum class Kind : uint8_t { Null, Bool, Number, String, Array, Object };
    Kind kind = Kind::Null;
    bool flag = false;
    std::string text;                // a string's text (UTF-8), or a number as written
    std::vector<Value> items;        // an array's, or an object's values
    std::vector<std::string> keys;   // an object's, one for each item, in the order written

    static Value boolean(bool b);
    static Value number(int64_t n);
    static Value string(std::string s);
    static Value array();
    static Value object();

    bool is(Kind k) const { return kind == k; }
    const Value* get(std::string_view key) const;
    Value* get(std::string_view key);
    void set(std::string_view key, Value v);  // (a new key goes last)
    void erase(std::string_view key);
    // The whole number it is; none when it is no integer or does not fit.
    std::optional<int64_t> integer() const;
    bool operator==(const Value& o) const;
    bool operator!=(const Value& o) const { return !(*this == o); }
};

// DOC-01: no byte order mark, no duplicate key, no lone surrogate, valid UTF-8, at most 32 levels. Empty: it is JSON.
bool parseJson(std::string_view text, Value& out);
// DOC-04: no whitespace, only ", \ and control characters escaped.
std::string writeJson(const Value& v);

// ------------------------------------------------------------------ what is wrong with a document

enum class Code { BadSection, BadVersion, TooLarge, NotJson, UnknownField, MissingField, BadType, BadValue, UnknownBlock, UnknownName, TooMany, Unsupported };
const char* codeName(Code c);  // "bad_value"

struct Problem {
    Code code = Code::BadValue;
    std::string at;      // a JSON pointer: "/triggers/3/actions/0/units"
    std::wstring text;   // what is needed, for a person
};

// Where a pointer is: a trigger's condition or action (index -1: the trigger itself; trigger -1: not in a trigger).
struct Place {
    int trigger = -1;
    bool action = false;
    int index = -1;
    bool operator==(const Place& o) const { return trigger == o.trigger && action == o.action && index == o.index; }
};
Place placeOf(const std::string& pointer);

// The first failure in VAL-01's order, none when the engine would take the document. `units`: how many units the map
// places (-1: not known), for a unit variable's placed unit.
std::optional<Problem> check(std::string_view json, int units = -1);

// ------------------------------------------------------------------ the document

constexpr unsigned kLand = 1, kSea = 2, kAir = 4, kAllLayers = 7;
constexpr int kMaxTriggers = 2048, kMaxConditions = 16, kMaxActions = 64, kMaxLocations = 255, kMaxSwitches = 256;
constexpr int kGonePlaced = 65535;  // the core's number for a placed unit that is gone

struct Location {
    int id = 0;
    std::string name;
    int left = 0, top = 0, right = 1, bottom = 1;  // tiles; right and bottom are past the last one
    unsigned layers = kAllLayers;
};
struct SwitchName {
    int id = 0;
    std::string name;
};
struct Variable {
    std::string name;
    bool perPlayer = false, isSigned = false;
    int64_t initial = 0;
};
struct UnitVariable {
    std::string name;
    bool perPlayer = false;
    int placed = -1;  // the unit's index; -1: none
};
struct Trigger {
    std::string name, comment;
    std::vector<std::string> players;  // "P1" to "P8", "All"
    std::vector<Value> conditions, actions;
};
struct Briefing {
    std::string title, text, background = "human";
    std::vector<std::string> objectives;  // up to 8
    std::string music;                    // one of the game's songs (feature music); empty: the war room song for the background
};
struct Document {
    int cycleTicks = 1;
    bool keepGameRules = false;
    std::optional<Briefing> briefing;
    std::vector<std::string> features;  // the optional ones it uses ("requires")
    std::vector<Location> locations;
    std::vector<SwitchName> switches;
    std::vector<Variable> vars;
    std::vector<UnitVariable> unitVars;
    std::vector<Trigger> triggers;

    const Location* location(int id) const;
    const Variable* var(std::string_view name) const;
    const UnitVariable* unitVar(std::string_view name) const;
    bool hasFeature(std::string_view id) const;
    // Nothing a map would keep: no section is written for it.
    bool empty() const;
};

// Reads a document to edit. Its blocks can be ones the engine would refuse (they show, and can be put right); false when
// the lists themselves cannot be read, with why.
bool read(std::string_view json, Document& out, Problem& why);
// DOC-04's canonical text.
std::string write(const Document& d);
std::optional<Problem> check(const Document& d, int units = -1);

// EDT-03: what the engine takes and the map maker likely did not mean.
struct Warning {
    std::string at;
    std::wstring text;
};
std::vector<Warning> warnings(const Document& d, int mapWidth, int mapHeight);

// ------------------------------------------------------------------ blocks

// An optional feature (OPT-01): its blocks are offered only in a map that turns it on.
struct Feature {
    const char* id;
    const wchar_t* name;
    const wchar_t* why;  // why it does not fit Warcraft II (OPT-03)
};
const std::vector<Feature>& features();
// The songs a briefing can play (feature music), by their id in the document, and what a person reads.
struct Song {
    const char* id;
    const wchar_t* name;
};
const std::vector<Song>& songs();

struct BlockInfo {
    const char* type;  // "cond.command"
    bool action;
    const wchar_t* group;  // the menu it is in, in English, as the next two
    const wchar_t* name;
    const wchar_t* help;
    const char* feature;  // null: every engine has it
};
// Every condition, then every action, in the order the menus show them.
const std::vector<BlockInfo>& blocks();
const BlockInfo* blockInfo(std::string_view type);

// A new block with every argument it needs, the document's own names first.
Value makeBlock(const Document& d, std::string_view type);

// The block as one of another type: what both have keeps its value.
Value changeType(const Document& d, const Value& block, std::string_view type);

// A block as a sentence: its words, and its arguments (`value`: the view shows it as a chip).
struct Part {
    std::wstring text;
    bool value = false;
    std::string path;  // a value's: the Field with the same path edits it
};
std::vector<Part> sentence(const Document& d, const Value& block);
std::wstring sentenceText(const Document& d, const Value& block);

// The rows that edit a block. A row's value goes in with applyField, which also puts right what depends on it: a
// variable that is one for each player gets its player, an order that needs no place loses it.
struct Option {
    std::wstring name;
    Value value;      // null: the argument is left out
    int player = -1;  // 0 to 7: a player's color
};
struct Field {
    enum class Kind { Choice, Number, Text, Check };
    Kind kind = Kind::Choice;
    std::wstring label;
    std::string path;  // the argument it edits ("units/player"); two rows can share one (a number, or a variable)
    int indent = 0;
    std::vector<Option> options;  // Choice
    bool location = false;        // a Choice of a location: it can be selected on the map too
    int chosen = -1;
    int64_t number = 0, lo = 0, hi = 0;  // Number
    std::string text;                    // Text
    size_t maxLength = 0;
    bool lines = false;  // a text of several lines
    bool checked = false;
    std::function<void(Value& block, const Value& v)> set;
};
std::vector<Field> fields(const Document& d, const Value& block);
void applyField(const Document& d, Value& block, const Field& f, const Value& v);

// ------------------------------------------------------------------ references

enum class NameKind { Location, Switch, Variable, UnitVariable, Feature };
// Where a name is used, as pointers: what is used cannot be deleted. `name`: a location's or switch's number, or a name.
std::vector<std::string> usesOf(const Document& d, NameKind kind, const std::string& name);
// Gives a variable or a unit variable another name everywhere it is used, texts too.
void rename(Document& d, NameKind kind, const std::string& from, const std::string& to);
// After a variable's scope changed: every block that names it gets or loses its player.
void repairAll(Document& d);

// DOC-03's names: a letter or _, then letters, digits and _, at most 32. `taken`: whether another variable has it.
bool goodName(std::string_view name);
bool nameTaken(const Document& d, std::string_view name);
std::string freeName(const Document& d, const std::string& base);
// The lowest number no location (switch) has; 0: all are taken.
int freeLocation(const Document& d);
int freeSwitch(const Document& d);

// After the map was resized with its content moved by (dx, dy) tiles: the locations move with the ground, and stop at the
// map's edge (one that is off the map whole keeps a tile there, for the triggers that name it).
void mapResized(pf_map* map, int dx, int dy);

// "Player 1", "All players".
std::wstring playerText(std::string_view player);

}  // namespace pfe::triggers

// Every condition and action and what it takes (the w2r SDK's docs/map-triggers.md, sections 3, 8 and 9), as one table.
// A name, a help text or a sentence is English here and translated where it is shown.

#include "triggers_schema.h"

namespace pfe::triggers {

const std::vector<Feature>& features() {
    static const std::vector<Feature> f = {
        {"timer", L"Countdown timer", L"The game has no countdown timer. The trigger engine draws it over the game."},
        {"invincible", L"Invincible units", L"The game has no invincible units. An engine can leave this out."},
        {"commandMost", L"Most units", L"Controlling the most units is a StarCraft rule, rare in Warcraft II maps."},
        {"terrain", L"Terrain changes", L"Removing trees, rocks or walls changes the paths of every unit. An engine can leave this out."},
        {"score", L"Score", L"The game has no score that a map can change. The trigger engine keeps one."},
        {"cues", L"View and sound cues", L"Centering the view, minimap pings and sounds come from the trigger engine, not from the game's own triggers."},
        {"pause", L"Pause", L"A map cannot pause the game in Warcraft II."},
        {"aiScripts", L"AI scripts", L"Starting a computer player on another AI script is not a StarCraft action. The trigger engine adds it."},
        {"objectives", L"Objectives", L"The game shows no objectives during a match. The trigger engine keeps them for each player and shows them in the top-left corner."},
        {"music", L"Briefing music", L"A map cannot choose the song that plays during its briefing. The trigger engine plays it."},
    };
    return f;
}

namespace detail {

// The document's words for the players, and what a person reads.
const Words kPlayerWords = {{"P1", L"Player 1"}, {"P2", L"Player 2"}, {"P3", L"Player 3"}, {"P4", L"Player 4"}, {"P5", L"Player 5"},
                            {"P6", L"Player 6"}, {"P7", L"Player 7"}, {"P8", L"Player 8"}, {"Neutral", L"Neutral"}, {"Current", L"Current player"}};
const Words kGroupWords = {
    {"All", L"All players"}, {"Allies", L"Allies"}, {"Foes", L"Enemies"}, {"Humans", L"Human players"}, {"Computers", L"Computer players"}};
const Words kFilterWords = {{"any", L"Any unit"}, {"men", L"Men"}, {"buildings", L"Buildings"}, {"workers", L"Workers"}};
const Words kBackgroundWords = {{"human", L"Human"}, {"orc", L"Orc"}, {"humanExpansion", L"Human expansion"}, {"orcExpansion", L"Orc expansion"}};
const Words kSpellWords = {{"holyVision", L"Holy Vision"}, {"healing", L"Healing"}, {"exorcism", L"Exorcism"}, {"flameShield", L"Flame Shield"},
                           {"slow", L"Slow"}, {"invisibility", L"Invisibility"}, {"polymorph", L"Polymorph"}, {"blizzard", L"Blizzard"},
                           {"eyeOfKilrogg", L"Eye of Kilrogg"}, {"bloodlust", L"Bloodlust"}, {"runes", L"Runes"}, {"deathCoil", L"Death Coil"},
                           {"haste", L"Haste"}, {"raiseDead", L"Raise Dead"}, {"whirlwind", L"Whirlwind"}, {"unholyArmor", L"Unholy Armor"},
                           {"deathAndDecay", L"Death and Decay"}, {"fireball", L"Fireball"}};
// The stock AI scripts that have a name (Rez\ai.bin); the others go by their number.
// The game's songs (w2r-triggers SONGS): a briefing's music.
const Words kSongWords = {{"human1", L"Human 1"}, {"human2", L"Human 2"}, {"human3", L"Human 3"}, {"human4", L"Human 4"},
                          {"human5", L"Human 5"}, {"human6", L"Human 6"}, {"orc1", L"Orc 1"}, {"orc2", L"Orc 2"}, {"orc3", L"Orc 3"},
                          {"orc4", L"Orc 4"}, {"orc5", L"Orc 5"}, {"orc6", L"Orc 6"}, {"human_war_room", L"Human war room"},
                          {"orc_war_room", L"Orc war room"}, {"human_victory", L"Human victory"}, {"orc_victory", L"Orc victory"},
                          {"human_defeat", L"Human defeat"}, {"orc_defeat", L"Orc defeat"}, {"disco", L"Disco"}, {"silence", L"Silence"}};
}  // namespace detail

const std::vector<Song>& songs() {
    static const std::vector<Song> s = [] {
        std::vector<Song> out;
        for (const detail::Word& w : detail::kSongWords) out.push_back({w.id, w.name});
        return out;
    }();
    return s;
}

namespace detail {

const Words kAiScripts = {{"landAttack", L"Land attack"}, {"passive", L"Passive"}, {"sea", L"Sea attack"}, {"air", L"Air attack"}};

int spellTarget(std::string_view spell) {
    for (const char* s : {"eyeOfKilrogg", "raiseDead"})
        if (spell == s) return 0;
    for (const char* s : {"holyVision", "blizzard", "runes", "whirlwind", "deathAndDecay", "fireball"})
        if (spell == s) return 2;
    for (const Word& w : kSpellWords)
        if (spell == w.id) return 1;
    return -1;
}

namespace {

const Words kCmp = {{"atLeast", L"at least"}, {"atMost", L"at most"}, {"exactly", L"exactly"}};
const Words kModAll = {{"set", L"set to"}, {"add", L"add"}, {"subtract", L"subtract"},
                       {"multiply", L"multiply by"}, {"divide", L"divide by"}, {"mod", L"remainder of division by"}};
const Words kMod = {{"set", L"set to"}, {"add", L"add"}, {"subtract", L"subtract"}};
const Words kResource = {{"gold", L"gold"}, {"lumber", L"lumber"}, {"oil", L"oil"}, {"all", L"all resources"}};
const Words kSetWords = {{"true", L"set"}, {"false", L"cleared"}};
const Words kAliveWords = {{"true", L"alive"}, {"false", L"gone"}};
const Words kAllowWords = {{"true", L"allowed"}, {"false", L"not allowed"}};
const Words kFinishedWords = {{"true", L"finished"}, {"false", L"under construction"}};
const Words kKillsOf = {{"units", L"units"}, {"buildings", L"buildings"}, {"both", L"units and buildings"}};
const Words kTextColor = {{"default", L"the default color"}, {"yellow", L"yellow"}};
const Words kSwitchDo = {{"set", L"set"}, {"clear", L"clear"}, {"toggle", L"toggle"}, {"random", L"set at random"}};
const Words kOrder = {{"stop", L"stop"}, {"stand", L"stand ground"}, {"move", L"move"}, {"patrol", L"patrol"}, {"attack", L"attack"}, {"follow", L"follow"}, {"board", L"board"}, {"unload", L"unload"}};
const Words kOnOff = {{"on", L"on"}, {"off", L"off"}, {"toggle", L"toggle"}};
const Words kPick = {{"first", L"the first"}, {"random", L"a random one"}, {"nearest", L"the nearest"},
                     {"mostHp", L"the one with the most hit points"}, {"leastHp", L"the one with the fewest hit points"}};
const Words kAllyDo = {{"ally", L"allied with"}, {"enemy", L"enemies of"}};
const Words kVisionDo = {{"share", L"shared"}, {"unshare", L"not shared"}};
const Words kAllowWhat = {{"unit", L"Unit"}, {"upgrade", L"Upgrade"}, {"spell", L"Spell"}};
const Words kRemove = {{"trees", L"trees"}, {"rocks", L"rocks"}, {"walls", L"walls"}};
const Words kCargo = {{"gold", L"gold"}, {"lumber", L"lumber"}, {"any", L"anything"}, {"none", L"nothing"}};
const Words kUnitField = {{"hp", L"hit points"}, {"mana", L"mana"}, {"x", L"column"}, {"y", L"row"}, {"type", L"unit type"}, {"owner", L"owner"}};
const Words kMemory = {{"gold", L"gold"}, {"lumber", L"lumber"}, {"oil", L"oil"},
                       {"goldMined", L"gold mined"}, {"lumberMined", L"lumber harvested"}, {"oilMined", L"oil collected"},
                       {"unitsAlive", L"units alive"}, {"buildingsStanding", L"buildings standing"}, {"unitsLost", L"units lost"}, {"buildingsLost", L"buildings lost"},
                       {"kills", L"units killed"}, {"razings", L"buildings destroyed"}, {"rescued", L"units rescued"}, {"delivered", L"units delivered"},
                       {"race", L"race"}, {"controller", L"controller"}};
const Words kMemoryWrite = {{"gold", L"gold"}, {"lumber", L"lumber"}, {"oil", L"oil"}};
const Words kRankOf = {{"kills", L"units killed"}, {"razings", L"buildings destroyed"}, {"both", L"units and buildings destroyed"},
                       {"custom", L"score"}, {"gold", L"gold"}, {"lumber", L"lumber"}, {"oil", L"oil"}};
const Words kRank = {{"most", L"the most"}, {"least", L"the least"}};

constexpr int64_t kTicksMax = 2147483647LL;

Arg choice(const char* key, const wchar_t* label, const Words& w, const char* def = nullptr) { return {key, T::Choice, label, def, false, 0, 0, &w}; }
Arg yes(const char* key, const wchar_t* label, const char* def = nullptr, const Words* w = nullptr) { return {key, T::Bool, label, def, false, 0, 0, w}; }
Arg number(const wchar_t* label = L"Amount") { return {"n", T::Number, label, nullptr, false, 0, kUnsignedMax}; }
Arg ticks() { return {"n", T::Number, L"Game ticks", nullptr, false, 0, kTicksMax}; }
Arg cmp() { return choice("cmp", L"Comparison", kCmp); }
Arg mod() { return choice("mod", L"Change", kMod); }
Arg one(const char* key, const wchar_t* label, bool noNeutral = false, bool optional = false) {
    return {key, T::Player, label, nullptr, optional, 0, 0, nullptr, noNeutral};
}
Arg many(const char* key, const wchar_t* label, bool noNeutral = false, bool optional = false) {
    return {key, T::Players, label, nullptr, optional, 0, 0, nullptr, noNeutral};
}
// Left out: the current player (PLY-02).
Arg current(const char* key, const wchar_t* label, bool groups) { return groups ? many(key, label, true, true) : one(key, label, true, true); }
Arg place(const char* def = nullptr, int64_t lo = 0) { return {"location", T::Location, L"Location", def, false, lo, 255}; }
Arg ref(const char* key, const wchar_t* label, bool optional = false) { return {key, T::UnitRef, label, nullptr, optional}; }
Arg units(const char* key = "units", const wchar_t* label = L"Units") { return {key, T::Units, label}; }
Arg text(const char* key, const wchar_t* label, T type = T::Text, bool optional = false) { return {key, type, label, nullptr, optional}; }
Arg kind(const char* key, const wchar_t* label) { return {key, T::UnitFilter, label}; }
Arg type(const char* key, const wchar_t* label) { return {key, T::UnitType, label}; }
Arg aSwitch() { return {"switch", T::Switch, L"Switch", nullptr, false, 1, 256}; }
Arg var() { return {"var", T::Var, L"Variable"}; }
Arg scoped() { return {"player", T::ScopedPlayer, L"Player"}; }
Arg percent() { return yes("percent", L"Percent of maximum", "false"); }
Arg mutual(const char* def) { return yes("mutual", L"Both directions", def); }
// Left out: the war room song for the background.
Arg music() { return {"music", T::Choice, L"Music", nullptr, true, 0, 0, &kSongWords, false, "music"}; }

const wchar_t* const kGeneral = L"General";
const wchar_t* const kPlayersG = L"Players";
const wchar_t* const kUnitsG = L"Units";
const wchar_t* const kUnitVars = L"Unit variables";
const wchar_t* const kVars = L"Variables and switches";
const wchar_t* const kShow = L"Messages";
const wchar_t* const kEnd = L"Game end";

void addConditions(std::vector<Block>& s) {
    const auto add = [&s](const char* t, const wchar_t* group, const wchar_t* name, const wchar_t* says, const wchar_t* help, std::vector<Arg> args,
                          const char* feature = nullptr) { s.push_back({{t, false, group, name, help, feature}, says, std::move(args)}); };
    const Arg ofUnit = ref("unit", L"Unit variable");

    add("cond.always", kGeneral, L"Always", L"Always", L"Always true", {});
    add("cond.never", kGeneral, L"Never", L"Never", L"Never true, so the trigger does not run", {});
    add("cond.elapsed", kGeneral, L"Elapsed time", L"The game has run for {cmp} {n} ticks", L"The time since the start of the game, in game ticks",
        {cmp(), ticks()});
    add("cond.timer", kGeneral, L"Countdown timer", L"The countdown timer is at {cmp} {n} ticks", L"The time left on the countdown timer, in game ticks",
        {cmp(), ticks()}, "timer");

    add("cond.command", kPlayersG, L"Units controlled", L"{player} controls {cmp} {n} of {unit}[ at {location}]",
        L"The finished units of these players. Units under construction do not count.",
        {many("player", L"Players"), cmp(), number(L"Count"), kind("unit", L"Unit type"), place("0")});
    add("cond.commandMost", kPlayersG, L"Most units controlled", L"The current player controls the most of {unit}[ at {location}]",
        L"The current player has more of these units than each other player. A tie does not count.", {kind("unit", L"Unit type"), place("0")}, "commandMost");
    add("cond.commandLeast", kPlayersG, L"Fewest units controlled", L"The current player controls the fewest of {unit}[ at {location}]",
        L"The current player has fewer of these units than each other player. A tie does not count.", {kind("unit", L"Unit type"), place("0")}, "commandMost");
    add("cond.score", kPlayersG, L"Score", L"Score of {player} is {cmp} {n}", L"The score that the Change score action keeps for each player",
        {one("player", L"Player"), cmp(), number()}, "score");
    add("cond.rank", kPlayersG, L"Rank", L"The current player has {rank} {of}", L"The current player is ahead of, or behind, each other player. A tie does not count.",
        {choice("of", L"Counted", kRankOf), choice("rank", L"Rank", kRank)}, "score");
    add("cond.accumulate", kPlayersG, L"Resources", L"{player} has {cmp} {n} {resource}", L"The resources these players have stored, added together",
        {many("player", L"Players"), cmp(), number(), choice("resource", L"Resource", kResource)});
    add("cond.kills", kPlayersG, L"Kills", L"{player} destroyed {cmp} {n} {of}", L"The units killed and buildings destroyed by these players, added together",
        {many("player", L"Players"), cmp(), number(L"Count"), choice("of", L"Counted", kKillsOf)});
    add("cond.opponents", kPlayersG, L"Opponents left", L"{player} has {cmp} {n} opponents left",
        L"The players still in the game that are not allied with this player", {one("player", L"Player"), cmp(), number(L"Count")});
    add("cond.allied", kPlayersG, L"Alliance", L"{player} is allied with {with}[ in both directions{mutual}]",
        L"This player treats each of the other players as an ally", {one("player", L"Player"), many("with", L"Other players"), mutual("false")});
    add("cond.mem", kPlayersG, L"Game statistic", L"{value}[ of {player}] is {cmp} {n}", L"A number that the game keeps for each player",
        {choice("value", L"Statistic", kMemory), current("player", L"Player", false), cmp(), number()});

    add("cond.switch", kVars, L"Switch", L"{switch} is {set}", L"The switch is set or cleared", {aSwitch(), yes("set", L"State", nullptr, &kSetWords)});
    add("cond.var", kVars, L"Variable", L"{var}[ of {player}] is {cmp} {n}", L"The value of a variable", {var(), scoped(), cmp(), number()});

    add("cond.unit.alive", kUnitVars, L"Unit alive", L"{unit} is {alive}", L"The unit variable holds a living unit, or none",
        {ofUnit, yes("alive", L"State", nullptr, &kAliveWords)});
    add("cond.unit.in", kUnitVars, L"Unit at location", L"{unit} is at {location}", L"The unit in the variable is in the location", {ofUnit, place()});
    add("cond.unit.type", kUnitVars, L"Unit type", L"{unit} is of type {is}", L"The unit in the variable is of this type", {ofUnit, kind("is", L"Unit type")});
    add("cond.unit.owner", kUnitVars, L"Unit owner", L"{unit} belongs to {player}", L"The unit in the variable belongs to one of these players",
        {ofUnit, many("player", L"Players")});
    add("cond.unit.hp", kUnitVars, L"Unit hit points", L"{unit} has {cmp} {n}[ percent of its{percent}] hit points", L"The hit points of the unit in the variable",
        {ofUnit, cmp(), number(), percent()});
    add("cond.unit.mana", kUnitVars, L"Unit mana", L"{unit} has {cmp} {n} mana", L"The mana of the unit in the variable", {ofUnit, cmp(), number()});
    add("cond.unit.same", kUnitVars, L"Same unit", L"{unit} and {other} are the same unit", L"Both variables hold the same unit",
        {ofUnit, ref("other", L"Other variable")});
}

void addActions(std::vector<Block>& s) {
    const auto add = [&s](const char* t, const wchar_t* group, const wchar_t* name, const wchar_t* says, const wchar_t* help, std::vector<Arg> args,
                          const char* feature = nullptr) { s.push_back({{t, true, group, name, help, feature}, says, std::move(args)}); };
    const Arg ofUnit = ref("var", L"Unit variable");

    add("act.preserve", kGeneral, L"Preserve trigger", L"Preserve the trigger", L"The trigger runs again each time its conditions are true", {});
    add("act.wait", kGeneral, L"Wait", L"Wait {n} ticks", L"The next actions run after this time, in game ticks", {ticks()});
    add("act.comment", kGeneral, L"Comment", L"Comment: {text}", L"A note for map makers. It does nothing in the game.", {text("text", L"Comment")});
    add("act.location", kGeneral, L"Move location", L"Move {location} to {to}", L"Centers the location on the first of these units, for the rest of the game",
        {place(nullptr, 1), units("to", L"Unit")});
    add("act.terrain", kGeneral, L"Remove terrain", L"Remove {remove} at {location}", L"Clears the terrain in the location, as if it was harvested or destroyed",
        {place(), choice("remove", L"Terrain", kRemove)}, "terrain");
    add("act.timer", kGeneral, L"Change countdown", L"Countdown timer: {mod} {n} ticks", L"Changes the time on the countdown timer. The timer stops at 0.",
        {mod(), ticks()}, "timer");
    add("act.timer.pause", kGeneral, L"Pause countdown", L"Pause the countdown timer", L"Stops the countdown timer until it is resumed", {}, "timer");
    add("act.timer.resume", kGeneral, L"Resume countdown", L"Resume the countdown timer", L"Starts the countdown timer again", {}, "timer");
    add("act.pause", kGeneral, L"Pause game", L"Pause the game", L"Pauses the game, as a player does", {}, "pause");
    add("act.center", kShow, L"Center view", L"Center the view of {player} on {location}", L"Moves the view of these players to the location",
        {many("player", L"Players"), place()}, "cues");
    add("act.ping", kShow, L"Ping minimap", L"Ping {location} on the minimap of {player}", L"Marks the location on the minimap of these players",
        {many("player", L"Players"), place()}, "cues");
    add("act.sound", kShow, L"Play sound", L"Play {sound} for {player}", L"Plays a sound for these players", {many("player", L"Players"), {"sound", T::Sound, L"Sound"}},
        "cues");

    add("act.victory", kEnd, L"Victory", L"Victory", L"The current player wins. Players with no result lose.", {});
    add("act.defeat", kEnd, L"Defeat", L"Defeat", L"The current player loses", {});
    add("act.nextScenario", kEnd, L"Set next map", L"After a victory, load {map}", L"The map, in the same folder, that a single-player game loads after a victory",
        {text("map", L"File name", T::MapName)});

    add("act.text", kShow, L"Show message", L"Show {text}[ in {colour}][ for {seconds} seconds]",
        L"Shows a message to the current player. A variable's name in braces shows its value.",
        {text("text", L"Message"), choice("colour", L"Color", kTextColor, "\"default\""), {"seconds", T::Small, L"Seconds", "8", false, 1, 60}});
    add("act.briefing", kShow, L"Show briefing", L"Show the briefing {text}", L"Shows a briefing screen and pauses the game, in single-player games only",
        {text("title", L"Title", T::Text, true), text("text", L"Text", T::Lines), choice("background", L"Background", kBackgroundWords),
         {"objectives", T::Objectives, L"Objectives", nullptr, true}, music()});
    add("act.objectives", kShow, L"Set objectives", L"Objectives: {objectives}",
        L"Sets the objectives of the current player. The first 3 show in the top-left corner of the screen, and a briefing with no objectives shows them.",
        {{"objectives", T::HudObjectives, L"Objectives"}}, "objectives");

    add("act.switch", kVars, L"Change switch", L"{switch}: {do}", L"Sets, clears or toggles a switch", {aSwitch(), choice("do", L"Change", kSwitchDo)});
    add("act.var", kVars, L"Change variable", L"{var}[ of {player}]: {mod} {n}", L"Changes the value of a variable",
        {var(), scoped(), choice("mod", L"Change", kModAll), number()});
    add("act.var.copy", kVars, L"Copy to variable", L"Set {var}[ of {player}] to {from}",
        L"Sets a variable to a random number, a statistic, a unit count or a value of a unit", {var(), scoped(), {"from", T::Source, L"Value"}});

    add("act.resources", kPlayersG, L"Change resources", L"{resource} of {player}: {mod} {n}", L"Changes the resources these players have stored",
        {many("player", L"Players"), mod(), number(), choice("resource", L"Resource", kResource)});
    add("act.mem", kPlayersG, L"Change statistic", L"{value}[ of {player}]: {mod} {n}", L"Changes a number that the game keeps for each player",
        {choice("value", L"Statistic", kMemoryWrite), current("player", L"Players", true), mod(), number()});
    add("act.score", kPlayersG, L"Change score", L"Score[ of {player}]: {mod} {n}", L"Changes the score of these players, the current player when none is set",
        {current("player", L"Players", true), mod(), number()}, "score");
    add("act.ai", kPlayersG, L"Run AI script", L"Run the AI script {script} for {player}", L"Starts these computer players again on one of the game's AI scripts",
        {many("player", L"Players"), {"script", T::AiScript, L"Script"}}, "aiScripts");
    add("act.alliance", kPlayersG, L"Change alliance", L"Make {player} {do} {with}[ in one direction only{mutual}]", L"Sets how these players treat the other players",
        {many("player", L"Players"), many("with", L"Other players"), choice("do", L"Alliance", kAllyDo), mutual("true")});
    add("act.vision", kPlayersG, L"Change shared vision", L"Vision of {player} is {do} with {with}[ in one direction only{mutual}]",
        L"Sets what the other players see of the map", {many("player", L"Players"), many("with", L"Other players"), choice("do", L"Vision", kVisionDo), mutual("true")});
    add("act.reveal", kPlayersG, L"Reveal location", L"Reveal {location} to {players}", L"Explores the location and shows it for a moment",
        {many("players", L"Players"), place()});
    add("act.allow", kPlayersG, L"Allow or forbid", L"{id} is {allow} for {player}", L"Sets what these players can build, research or cast",
        {many("player", L"Players"), choice("what", L"Kind", kAllowWhat), {"id", T::AllowId, L"Name"}, yes("allow", L"State", nullptr, &kAllowWords)});

    add("act.create", kUnitsG, L"Create units", L"Create {count} {unit} at {location} for {player}[, keep the first as {keep}]",
        L"Creates units at the center of the location. Fewer appear when there is no room.",
        {{"count", T::Number, L"Count", nullptr, false, 1, 255}, type("unit", L"Unit type"), place(), one("player", L"Player", true),
         ref("keep", L"Keep first as", true)});
    add("act.kill", kUnitsG, L"Kill units", L"Kill {units}", L"Kills the units as in combat", {units()});
    add("act.remove", kUnitsG, L"Remove units", L"Remove {units}", L"Removes the units without a death", {units()});
    add("act.give", kUnitsG, L"Give units", L"Give {units} to {to}", L"Changes the owner of the units", {units(), one("to", L"New owner")});
    add("act.move", kUnitsG, L"Teleport units", L"Teleport {units} to {location}", L"Moves the units to the free tiles nearest the center of the location",
        {units(), place()});
    add("act.order", kUnitsG, L"Order units", L"Order {units} to {order}[ at {location}][ {target}]", L"Gives each unit an order, as a player does",
        {units(), choice("order", L"Order", kOrder), {"location", T::OrderPlace, L"Location", nullptr, false, 0, 255}, {"target", T::OrderTarget, L"Target"}});
    add("act.cast", kUnitsG, L"Cast spell", L"{caster} casts {spell}[ on {target}][ at {location}][ for free{free}]",
        L"The unit casts a spell. Without the mana or the research, nothing happens.",
        {ref("caster", L"Caster"), choice("spell", L"Spell", kSpellWords), {"target", T::SpellTarget, L"Target"},
         {"location", T::SpellPlace, L"Location", nullptr, false, 0, 255}, yes("free", L"No mana or research", "false")});
    add("act.hp", kUnitsG, L"Change hit points", L"Hit points of {units}: {mod} {n}[ percent{percent}]", L"Changes the hit points, from 1 to the maximum",
        {units(), mod(), number(), percent()});
    add("act.mana", kUnitsG, L"Change mana", L"Mana of {units}: {mod} {n}", L"Changes the mana of units that have mana", {units(), mod(), number()});
    add("act.mine", kUnitsG, L"Change mine contents", L"Contents of {units}: {mod} {n}", L"Changes the gold or oil left in Gold Mines, Oil Patches and oil platforms",
        {units(), mod(), number()});
    add("act.transform", kUnitsG, L"Transform units", L"Transform {units} into {to}", L"Changes the type of the units. They keep their owner and place.",
        {units(), type("to", L"New unit type")});
    add("act.invincible", kUnitsG, L"Change invincibility", L"Invincibility of {units}: {do}", L"Turns invincibility on or off for the units",
        {units(), choice("do", L"Change", kOnOff)}, "invincible");

    add("act.uvar.set", kUnitVars, L"Set unit variable", L"Set {var} to {pick} of {units}", L"Puts one of these units in the variable, or empties it when there is none",
        {ofUnit, choice("pick", L"Unit", kPick), units()});
    add("act.uvar.copy", kUnitVars, L"Copy unit variable", L"Set {var} to {from}", L"Puts the unit of another variable in this one", {ofUnit, ref("from", L"Other variable")});
    add("act.uvar.clear", kUnitVars, L"Clear unit variable", L"Clear {var}", L"Empties the variable. The unit stays in the game.", {ofUnit});
}

std::string_view textOf(const Value& v, const char* key) {
    const Value* t = v.get(key);
    return t && t->is(Value::Kind::String) ? std::string_view(t->text) : std::string_view();
}

}  // namespace

const std::vector<Block>& schema() {
    static const std::vector<Block> s = [] {
        std::vector<Block> all;
        addConditions(all);
        addActions(all);
        return all;
    }();
    return s;
}

const Block* blockOf(std::string_view t) {
    for (const Block& b : schema())
        if (t == b.info.type) return &b;
    return nullptr;
}

// ------------------------------------------------------------------ the arguments of a block as it stands

std::vector<Arg> argsOf(const Names& n, const Block& b, const Value& v) {
    const auto named = n.vars.find(textOf(v, "var"));
    const bool isSigned = named != n.vars.end() && named->second.isSigned;
    std::vector<Arg> out;
    for (Arg a : b.args) {
        // (an argument of a feature that is off is still there when the block has it: the checker says what is wrong)
        if (a.feature && !n.features.count(a.feature) && !v.get(a.key)) continue;
        switch (a.type) {
        case T::ScopedPlayer:
            if (named == n.vars.end() || !named->second.perPlayer) continue;
            a.type = b.info.action ? T::Players : T::Player;
            a.flag = true;
            if (b.info.action) a.label = L"Players";
            break;
        case T::OrderPlace: {
            const std::string_view order = textOf(v, "order");
            // (an attack has the one of the two that is there; with neither, the place is what is missing)
            if (order != "move" && order != "patrol" && !(order == "attack" && !v.get("target"))) continue;
            a.type = T::Location;
            break;
        }
        case T::OrderTarget: {
            const std::string_view order = textOf(v, "order");
            if (order != "follow" && order != "board" && !(order == "attack" && v.get("target"))) continue;
            a.type = T::UnitRef;
            break;
        }
        case T::SpellPlace:
            if (spellTarget(textOf(v, "spell")) != 2) continue;
            a.type = T::Location;
            break;
        case T::SpellTarget:
            if (spellTarget(textOf(v, "spell")) != 1) continue;
            a.type = T::UnitRef;
            break;
        case T::AllowId: {
            const std::string_view what = textOf(v, "what");
            if (what == "spell") a.type = T::Choice, a.words = &kSpellWords, a.label = L"Spell";
            else if (what == "upgrade") a.type = T::Upgrade, a.label = L"Upgrade";
            else a.type = T::UnitType, a.label = L"Unit type", a.flag = true;
            break;
        }
        // (the numbers a variable is compared with or changed by are in its own range; a source's random range too)
        case T::Number:
            if (isSigned) a.lo = kSignedMin, a.hi = kSignedMax;
            break;
        case T::Source: a.flag = isSigned; break;
        default: break;
        }
        out.push_back(a);
    }
    return out;
}

const Kinds& filterKinds() {
    static const Kinds k = {{"hp", L"Hit points"}, {"mana", L"Mana"}, {"finished", L"Construction"}, {"carrying", L"Cargo"}, {"type", L"Unit type"}};
    return k;
}

const Kinds& sourceKinds() {
    static const Kinds k = {{"random", L"Random number"}, {"var", L"Variable"}, {"mem", L"Game statistic"}, {"count", L"Unit count"}, {"unit", L"Unit value"}};
    return k;
}

std::vector<Arg> argsIn(const Names& n, const Arg& a, const Value& v, bool& known) {
    known = true;
    const auto scopedVar = [&] {
        std::vector<Arg> out{var()};
        const auto it = n.vars.find(textOf(v, "var"));
        if (it != n.vars.end() && it->second.perPlayer) out.push_back(one("player", L"Player", true));
        return out;
    };
    const auto unitVar = [&] {
        std::vector<Arg> out{{"var", T::UnitVar, L"Unit variable"}};
        const auto it = n.unitVars.find(textOf(v, "var"));
        // (UV-02: without a player it is the current one's)
        if (it != n.unitVars.end() && it->second) {
            Arg p = one("player", L"Player", true);
            p.def = "\"Current\"";
            out.push_back(p);
        }
        return out;
    };
    switch (a.type) {
    case T::Number: return scopedVar();
    case T::UnitRef: return unitVar();
    case T::Units:
        if (v.get("var")) return unitVar();
        return {{"count", T::Number, L"Count", "0", false, 0, 255}, kind("unit", L"Unit type"), many("player", L"Players"), place("0"),
                {"where", T::Filters, L"Filters", "[]"}};
    case T::Filters:
        if (v.get("hp")) return {choice("hp", L"Comparison", kCmp), number(), percent()};
        if (v.get("mana")) return {choice("mana", L"Comparison", kCmp), number()};
        if (v.get("finished")) return {yes("finished", L"State", nullptr, &kFinishedWords)};
        if (v.get("carrying")) return {choice("carrying", L"Cargo", kCargo)};
        if (v.get("type")) return {kind("type", L"Unit type")};
        break;
    case T::Source:
        if (v.get("var")) return scopedVar();
        if (v.get("random")) return {{"random", T::Range, L"Range", nullptr, false, a.flag ? kSignedMin : 0, a.flag ? kSignedMax : kUnsignedMax}};
        if (v.get("mem")) return {choice("mem", L"Statistic", kMemory), current("player", L"Player", false)};
        if (v.get("count")) return {units("count")};
        if (v.get("unit")) return {ref("unit", L"Unit variable"), choice("field", L"Value", kUnitField)};
        break;
    default: break;
    }
    known = false;
    return {};
}

}  // namespace detail

const std::vector<BlockInfo>& blocks() {
    static const std::vector<BlockInfo> all = [] {
        std::vector<BlockInfo> out;
        for (const detail::Block& b : detail::schema()) out.push_back(b.info);
        return out;
    }();
    return all;
}

const BlockInfo* blockInfo(std::string_view t) {
    const detail::Block* b = detail::blockOf(t);
    return b ? &b->info : nullptr;
}

}  // namespace pfe::triggers

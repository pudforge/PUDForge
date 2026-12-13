#include "mods/scenario_engine.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <memory>

#include "json.h"
#include "pudforge/pudforge.h"

namespace pfe::mods {
namespace {

uint32_t addr(const char* name) {
    const int64_t v = pf_w2r_address(name);
    return v < 0 ? 0u : uint32_t(v);
}

bool sameName(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); i++)
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
    return true;
}

const Counter* findIn(const std::vector<Counter>& list, const std::string& name) {
    for (const Counter& c : list)
        if (sameName(c.name, name)) return &c;
    return nullptr;
}

Counter make(const char* name, const char* label, uint32_t total, std::optional<uint32_t> active, std::vector<uint8_t> types,
             bool building) {
    Counter c;
    c.name = name, c.label = label, c.total = total, c.active = active, c.unitTypes = std::move(types), c.isBuilding = building;
    return c;
}

bool compare(int actual, int op, int wanted) {
    switch (Compare(op)) {
    case Compare::AtLeast: return actual >= wanted;
    case Compare::AtMost: return actual <= wanted;
    default: return actual == wanted;
    }
}

}  // namespace

// ------------------------------------------------------------------ addresses

const GameAddresses& gameAddresses() {
    static const GameAddresses a = [] {
        GameAddresses g{};
        g.gameState = addr("GameState"), g.missionSlot = addr("MissionSlot"), g.gameMode = addr("GameMode");
        g.customGame = addr("CustomGame"), g.localPlayer = addr("LocalPlayer"), g.flags = addr("Flags");
        g.resolvedBit = addr("ResolvedBit"), g.objectiveState = addr("ObjectiveState"), g.victoryFunction = addr("VictoryFunction");
        g.countdown = addr("Countdown"), g.winTerminal = addr("WinTerminal"), g.loseTerminal = addr("LoseTerminal");
        g.inertTerminal = addr("InertTerminal"), g.conditionsLow = addr("ConditionsLow"), g.conditionsHigh = addr("ConditionsHigh");
        g.inertObjective = uint16_t(addr("InertObjective"));
        g.gold = addr("Gold"), g.lumber = addr("Lumber"), g.oil = addr("Oil"), g.kills = addr("Kills"), g.razings = addr("Razings");
        g.rescued = addr("Rescued"), g.delivered = addr("Delivered"), g.heroWeight = addr("HeroWeight");
        g.unitsAlive = addr("UnitsAlive"), g.buildingsAlive = addr("BuildingsAlive"), g.tankers = addr("Tankers");
        g.transports = addr("Transports"), g.flyers = addr("Flyers"), g.unitArray = addr("UnitArray"), g.unitCount = addr("UnitCount");
        g.unitStride = addr("UnitStride"), g.unitTypeOffset = addr("UnitTypeOffset"), g.unitOwnerOffset = addr("UnitOwnerOffset");
        g.unitStateOffset = addr("UnitStateOffset"), g.unitDyingMask = addr("UnitDyingMask"), g.unitListHeads = addr("UnitListHeads");
        g.unitNextOffset = addr("UnitNextOffset"), g.maxUnits = addr("MaxUnits"), g.playerCount = int(addr("PlayerCount"));
        return g;
    }();
    return a;
}

// ------------------------------------------------------------------ catalogues

const std::vector<Counter>& counterCatalog() {
    // Generated from the game's table at 0x008C0B80, which maps a unit type to the counter it increments. The labels
    // name every type that feeds a counter: asking for Knights also counts Ogres, Paladins, Ogre-Mages, Dentarg and
    // Turalyon, and an author who cannot see that writes a rule that fires early.
    static const std::vector<Counter> all = {
        make("units", "Any unit", 0x0091B38C, {}, {}, false),
        make("buildings", "Any building", 0x0091B3AC, {}, {}, true),
        make("oilplatform", "Oil Platform", 0x0091B3EC, {}, {0x56, 0x57}, true),
        make("tower", "Scout Tower / Watch Tower / Guard Tower / Cannon Tower", 0x0091B40C, {}, {0x40, 0x41, 0x60, 0x61, 0x62, 0x63}, true),
        make("lumbermill", "Elven Lumber Mill / Troll Lumber Mill", 0x0091B42C, {}, {0x4C, 0x4D}, true),
        make("blacksmith", "Blacksmith", 0x0091B44C, {}, {0x52, 0x53}, true),
        make("stables", "Stables / Ogre Mound", 0x0091B46C, {}, {0x42, 0x43}, true),
        make("farm", "Farm / Pig Farm", 0x0091B48C, {}, {0x3A, 0x3B}, true),
        make("altar", "Church / Altar of Storms", 0x0091B4AC, {}, {0x3E, 0x3F}, true),
        make("barracks", "Barracks", 0x0091B4CC, {}, {0x3C, 0x3D}, true),
        make("townhall", "Town Hall / Great Hall", 0x0091B52C, {}, {0x4A, 0x4B}, true),
        make("keep", "Keep / Stronghold", 0x0091B54C, {}, {0x58, 0x59}, true),
        make("castle", "Castle / Fortress", 0x0091B56C, {}, {0x5A, 0x5B}, true),
        make("refinery", "Refinery", 0x0091B58C, {}, {0x54, 0x55}, true),
        make("foundry", "Foundry", 0x0091B5AC, {}, {0x4E, 0x4F}, true),
        make("inventor", "Gnomish Inventor / Goblin Alchemist", 0x0091B5CC, {}, {0x44, 0x45}, true),
        make("aviary", "Gryphon Aviary / Dragon Roost", 0x0091B5EC, {}, {0x46, 0x47}, true),
        make("shipyard", "Shipyard", 0x0091B60C, {}, {0x48, 0x49}, true),
        make("portal", "Dark Portal", 0x0091B62C, {}, {0x65}, true),
        make("runestone", "Runestone", 0x0091B64C, {}, {0x66}, true),
        make("peon", "Peasant / Peon", 0x0091B66C, {}, {0x02, 0x03, 0x10, 0x11}, false),
        make("tanker", "Oil Tanker", 0x0091B68C, {}, {0x1A, 0x1B}, false),
        make("npc", "Skeleton / Daemon / Critter", 0x0091B6AC, {}, {0x37, 0x38, 0x39}, false),
        make("magus", "Mage / Death Knight / Teron Gorefiend / Khadgar", 0x0091B6CC, 0x0091B96C, {0x0A, 0x0B, 0x15, 0x18}, false),
        make("grunt", "Footman / Grunt / Grommash Hellscream / Danath / Kargath Bladefist", 0x0091B6EC, 0x0091B86C, {0x00, 0x01, 0x19, 0x2E, 0x2F}, false),
        make("archer", "Elven Archer / Troll Axethrower / Alleria", 0x0091B70C, 0x0091B88C, {0x08, 0x09, 0x14}, false),
        make("ranger", "Ranger / Berserker", 0x0091B72C, {}, {0x12, 0x13}, false),
        make("knight", "Knight / Ogre / Paladin / Ogre-Mage / Dentarg / Turalyon", 0x0091B74C, 0x0091B8CC, {0x06, 0x07, 0x0C, 0x0D, 0x17, 0x2C}, false),
        make("catapult", "Ballista / Catapult", 0x0091B76C, 0x0091B8AC, {0x04, 0x05}, false),
        make("transport", "Transport", 0x0091B78C, 0x0091B90C, {0x1C, 0x1D}, false),
        make("destroyer", "Elven Destroyer / Troll Destroyer", 0x0091B7AC, 0x0091B8EC, {0x1E, 0x1F}, false),
        make("battleship", "Battleship / Ogre Juggernaught", 0x0091B7CC, 0x0091B92C, {0x20, 0x21}, false),
        make("submarine", "Gnomish Submarine / Giant Turtle", 0x0091B7EC, 0x0091B94C, {0x26, 0x27}, false),
        make("flyer", "Flying Machine / Goblin Zeppelin", 0x0091B80C, 0x0091B98C, {0x28, 0x29}, false),
        make("dragon", "Kurdran and Sky'ree / Deathwing / Gryphon Rider / Dragon", 0x0091B82C, 0x0091B9CC, {0x16, 0x23, 0x2A, 0x2B}, false),
        make("sappers", "Dwarven Demo Squad / Goblin Sappers", 0x0091B84C, 0x0091B9AC, {0x0E, 0x0F}, false),
    };
    return all;
}

const std::vector<Counter>& resourceCatalog() {
    static const std::vector<Counter> all = {
        make("gold", "Gold", 0x00919128, {}, {}, false),
        make("lumber", "Lumber", 0x009190E8, {}, {}, false),
        make("oil", "Oil", 0x00919168, {}, {}, false),
    };
    return all;
}

const std::vector<Counter>& unitTypeCatalog() {
    // Every unit by its own name (the key is the type id in decimal), then every counter as a group of types: one
    // walk counts both. A group keeps the counter's name, so a rule written against a counter kind keeps its key.
    static const std::vector<Counter> all = [] {
        std::vector<Counter> list;
        std::vector<uint8_t> everything;
        for (int id = 0; id < 110; id++) {
            const char* name = pf_unit_name(id);
            if (!name || !*name || pf_unit_is_unused(id)) continue;
            const std::string n = name;
            if (n.rfind("Unit ", 0) == 0 || n[0] == '(') continue;
            Counter c = make("", name, 0, {}, {uint8_t(id)}, false);
            c.name = std::to_string(id);
            c.group = "Units";
            c.race = id == 55 || id == 56 || id == 57 ? "Neutral" : id % 2 == 0 ? "Human" : "Orc";
            list.push_back(std::move(c));
            everything.push_back(uint8_t(id));
        }
        std::set<uint8_t> buildings;
        for (const Counter& c : counterCatalog())
            if (c.isBuilding) buildings.insert(c.unitTypes.begin(), c.unitTypes.end());
        for (const Counter& c : counterCatalog()) {
            Counter g = c;
            g.total = 0, g.active.reset(), g.group = "Groups";
            if (g.unitTypes.empty()) {
                // The two aggregates: every building, and everything that is not one.
                for (uint8_t t : everything)
                    if ((buildings.count(t) != 0) == (c.name == "buildings")) g.unitTypes.push_back(t);
            }
            list.push_back(std::move(g));
        }
        return list;
    }();
    return all;
}

const Counter* findCounter(const std::string& name) { return findIn(counterCatalog(), name); }
const Counter* findResource(const std::string& name) { return findIn(resourceCatalog(), name); }
const Counter* findUnitType(const std::string& name) { return findIn(unitTypeCatalog(), name); }

std::string describeCounter(const std::string& name) {
    if (const Counter* c = findCounter(name)) return c->label;
    return name;
}

std::string playerColour(int slot) {
    static const char* const colours[] = {"Red", "Blue", "Green", "Violet", "Orange", "Black", "White", "Yellow"};
    return slot >= 0 && slot < 8 ? colours[slot] : "";
}

std::string playerLabel(int slot) {
    const std::string colour = playerColour(slot);
    return "Player " + std::to_string(slot + 1) + (colour.empty() ? "" : " (" + colour + ")");
}

// ------------------------------------------------------------------ the fake game

FakeSnapshot::FakeSnapshot() {
    objective = gameAddresses().inertObjective;
    victory = gameAddresses().inertTerminal;
}

FakeSnapshot& FakeSnapshot::set(uint32_t array, int player, int value) {
    counters_[{array, player}] = uint16_t(value);
    unreadable_.erase({array, player});
    return *this;
}

FakeSnapshot& FakeSnapshot::setResource(uint32_t array, int player, uint32_t value) {
    resources_[{array, player}] = value;
    unreadable_.erase({array, player});
    return *this;
}

FakeSnapshot& FakeSnapshot::unreadable(uint32_t array, int player) {
    counters_.erase({array, player});
    resources_.erase({array, player});
    unreadable_.insert({array, player});
    return *this;
}

FakeSnapshot& FakeSnapshot::addUnit(uint8_t type, int player, bool dying) {
    units_.push_back({type, player, dying});
    return *this;
}

FakeSnapshot& FakeSnapshot::clearUnits() {
    units_.clear();
    return *this;
}

std::optional<uint16_t> FakeSnapshot::counter(uint32_t array, int player) const {
    if (unreadable_.count({array, player})) return std::nullopt;
    if (auto it = counters_.find({array, player}); it != counters_.end()) return it->second;
    return missingCountersAreZero ? std::optional<uint16_t>(uint16_t(0)) : std::nullopt;
}

std::optional<uint32_t> FakeSnapshot::resource(uint32_t array, int player) const {
    if (unreadable_.count({array, player})) return std::nullopt;
    if (auto it = resources_.find({array, player}); it != resources_.end()) return it->second;
    return missingCountersAreZero ? std::optional<uint32_t>(0) : std::nullopt;
}

std::optional<int> FakeSnapshot::unitsOfTypes(const std::vector<uint8_t>& types, std::optional<int> player) const {
    if (unitsUnreadable) return std::nullopt;
    int n = 0;
    for (const Unit& u : units_)
        if (!u.dying && std::find(types.begin(), types.end(), u.type) != types.end() && (!player || u.player == *player)) n++;
    return n;
}

// ------------------------------------------------------------------ the evaluator

namespace {

std::optional<int> countOf(const Condition& c, const GameSnapshot& game, int player) {
    // Always the plain tally. The game's second table does not mean "finished": it exists only for the combat types,
    // so no building has one, and against a live game it reads zero while footmen stand on the map. The cost is that
    // a building counts from its foundation, which beats a rule that never fires.
    const Counter* counter = c.counter ? findCounter(*c.counter) : nullptr;
    if (!counter) return std::nullopt;
    if (auto v = game.counter(counter->total, player)) return int(*v);
    return std::nullopt;
}

// The game's own test for a player being out (0x004F4316): no buildings, and nothing that counts as an army once
// flyers, transports and tankers are taken off. Mirrored, so a rule and the game's own defeat never disagree.
std::optional<bool> eliminated(const GameSnapshot& game, int player) {
    const GameAddresses& a = gameAddresses();
    const auto buildings = game.counter(a.buildingsAlive, player), units = game.counter(a.unitsAlive, player);
    const auto flyers = game.counter(a.flyers, player), transports = game.counter(a.transports, player);
    const auto tankers = game.counter(a.tankers, player);
    if (!buildings || !units || !flyers || !transports || !tankers) return std::nullopt;
    if (*buildings > 0) return false;
    return int(*units) - int(*flyers) - int(*transports) - int(*tankers) <= 0;
}

std::optional<bool> test(const Condition& c, const GameSnapshot& game, int localPlayer) {
    const GameAddresses& a = gameAddresses();
    const int player = c.player ? *c.player : localPlayer;
    switch (ConditionKind(c.kind)) {
    case ConditionKind::OwnCount: {
        const auto held = countOf(c, game, player);
        if (!held) return std::nullopt;
        return compare(*held, c.op, c.count);
    }
    case ConditionKind::UnitAlive: {
        const auto alive = countOf(c, game, player);
        if (!alive) return std::nullopt;
        return *alive > 0;
    }
    case ConditionKind::EnemyHasNone:
        // Every player but the local one and the neutral slot; one unreadable is exactly the one that might hold some.
        for (int other = 0; other < a.playerCount; other++) {
            if (other == localPlayer || other == kNeutralPlayer) continue;
            const auto held = countOf(c, game, other);
            if (!held) return std::nullopt;
            if (*held > 0) return false;
        }
        return true;
    case ConditionKind::PlayerEliminated: return eliminated(game, player);
    case ConditionKind::Delivered: {
        // A delivery adds one and a Hero a further 0x1000, so both counts sit in one word.
        const auto packed = game.counter(a.delivered, player);
        if (!packed) return std::nullopt;
        const int delivered = *packed & 0xFFF, heroes = int(*packed / a.heroWeight);
        return compare(delivered, c.op, c.count) && heroes >= c.heroes;
    }
    case ConditionKind::Rescued:
    case ConditionKind::Kills:
    case ConditionKind::Razings: {
        const uint32_t array = ConditionKind(c.kind) == ConditionKind::Rescued ? a.rescued : ConditionKind(c.kind) == ConditionKind::Kills ? a.kills : a.razings;
        const auto v = game.counter(array, player);
        if (!v) return std::nullopt;
        return compare(*v, c.op, c.count);
    }
    case ConditionKind::Resource: {
        const Counter* r = c.counter ? findResource(*c.counter) : nullptr;
        if (!r) return std::nullopt;
        const auto held = game.resource(r->total, player);
        if (!held) return std::nullopt;
        return compare(int(std::min<uint32_t>(*held, 0x7fffffffu)), c.op, c.count);
    }
    case ConditionKind::OwnUnits: {
        const Counter* u = c.counter ? findUnitType(*c.counter) : nullptr;
        if (!u) return std::nullopt;
        const auto alive = game.unitsOfTypes(u->unitTypes, player);
        if (!alive) return std::nullopt;
        return compare(*alive, c.op, c.count);
    }
    }
    return std::nullopt;
}

// A player nobody could read only matters when nobody else answered yes.
std::optional<bool> forAnyone(const Condition& c, const GameSnapshot& game, int localPlayer) {
    bool unknown = false;
    for (int p = 0; p < gameAddresses().playerCount; p++) {
        Condition one = c;
        one.player = p;
        const auto met = test(one, game, localPlayer);
        if (!met) unknown = true;
        else if (*met) return true;
    }
    if (unknown) return std::nullopt;
    return false;
}

}  // namespace

std::optional<bool> evaluate(const Condition& condition, const GameSnapshot& game, int localPlayer) {
    const auto met = condition.isAnyPlayer() ? forAnyone(condition, game, localPlayer) : test(condition, game, localPlayer);
    if (!met) return std::nullopt;
    return *met != condition.invert;
}

std::optional<bool> evaluate(const ConditionSet& set, const GameSnapshot& game, int localPlayer, const std::set<int>* latched) {
    if (set.isEmpty()) return false;
    const bool all = Match(set.match) == Match::All;
    bool unknown = false;
    for (size_t i = 0; i < set.conditions.size(); i++) {
        if (latched && latched->count(int(i))) {
            if (!all) return true;
            continue;
        }
        const auto met = evaluate(set.conditions[i], game, localPlayer);
        if (!met) {
            unknown = true;
            continue;
        }
        if (all && !*met) return false;
        if (!all && *met) return true;
    }
    // A group answers as a condition would; an empty one is skipped, so a group left half written does not make an
    // All set impossible.
    for (const ConditionSet& group : set.groups) {
        if (group.isEmpty()) continue;
        const auto met = evaluate(group, game, localPlayer);
        if (!met) {
            unknown = true;
            continue;
        }
        if (all && !*met) return false;
        if (!all && *met) return true;
    }
    if (unknown) return std::nullopt;
    return all;
}

// ------------------------------------------------------------------ the engine

ScenarioEngine::ScenarioEngine(std::map<int, ScenarioRules> rules, Look look, Write write, Poke poke)
    : rules_(std::move(rules)), look_(std::move(look)), write_(std::move(write)), poke_(std::move(poke)) {}

void ScenarioEngine::resetVerdicts() {
    firedThisEpisode_ = false;
    firedTerminal_.reset();
    firedTerminalSeen_ = false;
    victoryHeld_ = defeatHeld_ = 0;
}

void ScenarioEngine::poll() {
    const GameSnapshot* game = look_ ? look_() : nullptr;
    if (!game) {
        endEpisode("The game has closed.");
        state_ = ScenarioState::Idle;
        return;
    }
    // The episode: one run at one mission. Restart, quitting to the menu and loading all pass through a state that
    // is not 3.
    if (game->gameState() != std::optional<uint16_t>(uint16_t(3))) {
        endEpisode("No mission is being played.");
        state_ = ScenarioState::Watching;
        return;
    }
    if (!inEpisode_) {
        inEpisode_ = true;
        resetVerdicts();
        episodeSlot_ = game->missionSlot() ? int(*game->missionSlot()) : -1;
    } else if (const auto slot = game->missionSlot(); slot && int(*slot) != episodeSlot_) {
        // A new mission without leaving state 3: nothing latched carries into it.
        resetVerdicts();
        episodeSlot_ = int(*slot);
    }

    // A mission replayed in one process can slip between polls and never leave state 3. What cannot be missed is the
    // game moving the victory pointer off the terminal we wrote when the mission reloads; until the pointer has shown
    // our write, "different" only means the write is in flight.
    if (firedThisEpisode_) {
        const auto pointer = game->victoryFunction();
        if (pointer && firedTerminal_ && *pointer == *firedTerminal_) firedTerminalSeen_ = true;
        if (firedTerminalSeen_ && pointer && firedTerminal_ && *pointer != *firedTerminal_) resetVerdicts();
        else return;
    }

    if (const auto refusal = guard(*game)) {
        if (state_ != ScenarioState::Refused || detail_ != *refusal) {
            state_ = ScenarioState::Refused;
            detail_ = *refusal;
            armedSlot_.reset();
            if (onRefused) onRefused(*refusal);
        }
        return;
    }

    const ScenarioRules& rules = rules_.at(episodeSlot_);
    const int local = game->localPlayer() ? int(*game->localPlayer()) : 0;
    if (state_ != ScenarioState::Armed || armedSlot_ != episodeSlot_) {
        state_ = ScenarioState::Armed;
        armedSlot_ = episodeSlot_;
        detail_.clear();
        if (onArmed) onArmed(episodeSlot_);
    }
    // Nothing is judged before the map's units load: on a replay the watcher arms on the first load frame, when every
    // count is zero and an "owns exactly 0" rule would fire on the empty map.
    if (game->mapLoaded() != std::optional<bool>(true)) return;

    // Defeat first: a mission won and lost on one tick was written badly, and losing is the safer reading.
    defeatHeld_ = evaluate(rules.defeat, *game, local) == std::optional<bool>(true) ? defeatHeld_ + 1 : 0;
    if (defeatHeld_ >= kDebounce) return fireOnce(false);
    victoryHeld_ = evaluate(rules.victory, *game, local) == std::optional<bool>(true) ? victoryHeld_ + 1 : 0;
    if (victoryHeld_ >= kDebounce) fireOnce(true);
}

std::optional<std::string> ScenarioEngine::guard(const GameSnapshot& game) {
    const GameAddresses& a = gameAddresses();
    if (game.isCampaign() != std::optional<bool>(true)) return std::string("Rules apply in the single-player campaign only.");
    if (game.isCustomGame() != std::optional<bool>(false)) return std::string("This is a custom or multiplayer game, so rules are off.");
    if (game.isResolved() == std::optional<bool>(true)) return std::string("The game has already decided this mission.");
    if (episodeSlot_ < 0 || !rules_.count(episodeSlot_)) return std::string("This mission has no rules of its own.");
    // The objective has to be the inert one. A straight-to-mission launch can load the mission and install the game's
    // own objective before the launch-time write lands; then take it over, but only once the pointer is a real
    // condition function, which also keeps this from seizing mid-load.
    const auto pointer = game.victoryFunction();
    if (game.objectiveState() != std::optional<uint16_t>(a.inertObjective)) {
        if (write_ && poke_ && pointer && *pointer >= a.conditionsLow && *pointer < a.conditionsHigh) {
            poke_(a.objectiveState, a.inertObjective);
            write_(a.victoryFunction, a.inertTerminal);
            return std::string("Taking this mission over from the game's own rule.");
        }
        return std::string("This mission is using one of the game's own rules, so PUDForge is standing back.");
    }
    if (!pointer) return std::string("PUDForge cannot read the game's mission state.");
    if (*pointer < a.conditionsLow || *pointer >= a.conditionsHigh) return std::string("The game's mission state is not where PUDForge expects it.");
    return std::nullopt;
}

void ScenarioEngine::fireOnce(bool win) {
    if (firedThisEpisode_) return;
    const GameAddresses& a = gameAddresses();
    firedThisEpisode_ = true;
    const uint32_t terminal = win ? a.winTerminal : a.loseTerminal;
    firedTerminal_ = terminal;
    firedTerminalSeen_ = false;
    if (write_) {
        write_(a.victoryFunction, terminal);
        // The game checks its victory function once every 50 ticks; a countdown of one makes it the next tick. After
        // the pointer, so the check finds it in place.
        if (poke_) poke_(a.countdown, 1);
    }
    state_ = ScenarioState::Fired;
    detail_ = win ? "The mission was won by your rules." : "The mission was lost by your rules.";
    if (onFired) onFired(win);
}

void ScenarioEngine::endEpisode(const std::string& why) {
    if (!inEpisode_) return;
    inEpisode_ = false;
    episodeSlot_ = -1;
    resetVerdicts();
    armedSlot_.reset();
    detail_ = why;
    if (onDisarmed) onDisarmed(why);
}

void ScenarioEngine::stop() {
    endEpisode("Stopped watching.");
    state_ = ScenarioState::Idle;
}

// ------------------------------------------------------------------ the session record

namespace {

// Days from 1970-01-01 of a civil date, and back (Howard Hinnant's algorithms).
int64_t daysFromCivil(int64_t y, unsigned m, unsigned d) {
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = unsigned(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + int64_t(doe) - 719468;
}

void civilFromDays(int64_t z, int64_t& y, unsigned& m, unsigned& d) {
    z += 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = unsigned(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    y = int64_t(yoe) + era * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp < 10 ? mp + 3 : mp - 9;
    y += m <= 2;
}

}  // namespace

std::string sessionToJson(const ScenarioSession& s) {
    // .NET's shape: indented, and the time as ISO 8601 in UTC with seven decimals.
    const int64_t ms = s.startedUtcMs;
    int64_t days = ms >= 0 ? ms / 86400000 : -((-ms + 86399999) / 86400000);
    int64_t rest = ms - days * 86400000;
    int64_t y = 0;
    unsigned m = 0, d = 0;
    civilFromDays(days, y, m, d);
    char when[64];
    std::snprintf(when, sizeof when, "%04lld-%02u-%02uT%02lld:%02lld:%02lld.%03lld0000Z", (long long)y, m, d, (long long)(rest / 3600000),
                  (long long)(rest / 60000 % 60), (long long)(rest / 1000 % 60), (long long)(rest % 1000));
    std::string slots;
    for (size_t i = 0; i < s.slots.size(); i++) slots += (i ? ",\r\n    " : "\r\n    ") + std::to_string(s.slots[i]);
    return "{\r\n  \"pid\": " + std::to_string(s.pid) + ",\r\n  \"startedUtc\": \"" + when + "\",\r\n  \"modId\": " + quote(s.modId) +
           ",\r\n  \"slots\": [" + (slots.empty() ? "]" : slots + "\r\n  ]") + "\r\n}";
}

bool sessionFromJson(const std::string& text, ScenarioSession& out) {
    JsonParser parser{text};
    const Json j = parser.value();
    if (!parser.ok || j.type != Json::Type::Object) return false;
    out = ScenarioSession{};
    out.pid = j.integer("pid", 0);
    out.modId = j.str("modId");
    if (const Json* slots = j.get("slots"); slots && slots->type == Json::Type::Array)
        for (const Json& v : slots->items)
            if (v.type == Json::Type::Number) out.slots.push_back(int(v.n));
    const std::string when = j.str("startedUtc");
    int y = 0, mo = 0, d = 0, h = 0, mi = 0;
    double sec = 0;
    if (std::sscanf(when.c_str(), "%d-%d-%dT%d:%d:%lf", &y, &mo, &d, &h, &mi, &sec) != 6) return false;
    out.startedUtcMs = (daysFromCivil(y, unsigned(mo), unsigned(d)) * 86400 + h * 3600 + mi * 60) * 1000 + int64_t(sec * 1000 + 0.5);
    return out.pid != 0;
}

bool sessionIsOurs(const ScenarioSession& session, int pid, int64_t startedUtcMs) {
    return session.pid == pid && std::llabs(session.startedUtcMs - startedUtcMs) < 2000;
}

// ------------------------------------------------------------------ the validator

bool mapFactsOf(const std::vector<uint8_t>& pud, MapFacts& out) {
    pf_status status = PF_OK;
    std::unique_ptr<pf_map, void (*)(pf_map*)> map(pf_map_open(pud.data(), pud.size(), &status), pf_map_free);
    if (!map) return false;
    out = MapFacts{};
    for (int p = 0; p < 16; p++) out.owners.push_back(pf_map_owner(map.get(), p));
    const int n = pf_map_unit_count(map.get());
    for (int i = 0; i < n; i++) {
        pf_unit u{};
        if (pf_map_unit(map.get(), i, &u) == PF_OK) out.units.emplace_back(u.type, int(u.owner));
    }
    return true;
}

namespace {

constexpr uint8_t kCircleOfPower = 0x64;

std::set<uint8_t> buildingTypes() {
    std::set<uint8_t> types;
    for (const Counter& c : counterCatalog())
        if (c.isBuilding) types.insert(c.unitTypes.begin(), c.unitTypes.end());
    // Not a counter of its own, but it stands like a building: counting it can only make the check quieter.
    types.insert(kCircleOfPower);
    return types;
}

bool needsCounter(int kind) {
    switch (ConditionKind(kind)) {
    case ConditionKind::OwnCount:
    case ConditionKind::EnemyHasNone:
    case ConditionKind::UnitAlive:
    case ConditionKind::Resource:
    case ConditionKind::OwnUnits: return true;
    default: return false;
    }
}

bool contains(const std::vector<uint8_t>& v, uint8_t t) { return std::find(v.begin(), v.end(), t) != v.end(); }

void reachable(std::vector<Finding>& out, const Condition& c, const MapFacts& map, const std::string& where) {
    const std::string name = c.counter ? *c.counter : std::string();
    if (ConditionKind(c.kind) == ConditionKind::OwnUnits) {
        // Only for one exact unit: a group can be built later, and a note on every Farm rule would be noise. A hero
        // cannot be trained, so a map without one is worth saying.
        const Counter* unit = findUnitType(name);
        if (!unit || unit->unitTypes.size() != 1) return;
        bool present = false;
        for (const auto& [type, owner] : map.units)
            if (type == unit->unitTypes[0] && (!c.player || c.isAnyPlayer() || owner == *c.player)) present = true;
        if (!present) out.push_back({FindingLevel::Note, where + " counts " + unit->label + ", and the map does not start with one."});
        return;
    }
    const Counter* counter = findCounter(name);
    if (ConditionKind(c.kind) == ConditionKind::Delivered) {
        // A delivery counts at a Circle of Power; a map without one leaves the counter at zero all mission.
        bool circle = false;
        for (const auto& u : map.units) circle |= u.first == kCircleOfPower;
        if (!circle)
            out.push_back({FindingLevel::Problem, where + " waits for units brought to a Circle of Power, and this map has none. Place one in the "
                                                          "map, or use a different rule."});
        return;
    }
    if (!counter || counter->unitTypes.empty()) return;
    if (ConditionKind(c.kind) == ConditionKind::UnitAlive) {
        int alive = 0;
        for (const auto& [type, owner] : map.units)
            if (contains(counter->unitTypes, type) && (!c.player || owner == *c.player)) alive++;
        if (alive == 0) out.push_back({FindingLevel::Problem, where + " watches a " + counter->label + ", and the map has none to watch."});
    }
}

void checkOne(std::vector<Finding>& out, const Condition& c, const MapFacts* map, const std::string& where) {
    const std::string name = c.counter ? *c.counter : std::string();
    if (needsCounter(c.kind)) {
        // A counter this build does not know: a newer program's mod, or a typo.
        const bool known = ConditionKind(c.kind) == ConditionKind::Resource   ? findResource(name) != nullptr
                           : ConditionKind(c.kind) == ConditionKind::OwnUnits ? findUnitType(name) != nullptr
                                                                              : findCounter(name) != nullptr;
        if (!known) {
            out.push_back({FindingLevel::Problem, where + " counts \"" + name + "\", which this version does not know."});
            return;
        }
    }
    if (c.count < 0) out.push_back({FindingLevel::Problem, where + " asks for a count below zero."});
    if (ConditionKind(c.kind) == ConditionKind::Delivered && c.heroes > c.count)
        out.push_back({FindingLevel::Problem, where + " wants " + std::to_string(c.heroes) + " heroes among " + std::to_string(c.count) + " delivered."});
    if (c.player && !c.isAnyPlayer() && (*c.player < 0 || *c.player > kNeutralPlayer))
        out.push_back({FindingLevel::Problem, where + " names " + playerLabel(*c.player) + ". The game has players 1 to 16."});
    if (map) reachable(out, c, *map, where);
}

void checkSet(std::vector<Finding>& out, const ConditionSet& set, const MapFacts* map, const std::string& what) {
    for (size_t i = 0; i < set.conditions.size(); i++) {
        const std::string where = set.conditions.size() == 1 && set.groups.empty() ? "The " + what + " rule"
                                                                                    : "The " + what + " rule " + std::to_string(i + 1);
        checkOne(out, set.conditions[i], map, where);
    }
    // Each group as itself, so a fault inside brackets is reported where it is.
    for (size_t i = 0; i < set.groups.size(); i++) checkSet(out, set.groups[i], map, what + " group " + std::to_string(i + 1) + "'s");
}

// Every condition function calls the game's defeat check first, and the inert objective is a jump to it: so "you are
// out" stays live under custom rules. A side that starts with no buildings and nothing that counts as an army loses
// about a second in, which looks exactly like the rules never running. Only with exactly one human slot: guessing it
// wrong would cry wolf over a sound mission.
void openingSurvives(std::vector<Finding>& out, const MapFacts& map) {
    std::vector<int> humans;
    for (size_t p = 0; p < map.owners.size(); p++)
        if (map.owners[p] == PF_OWNER_HUMAN) humans.push_back(int(p));
    if (humans.size() != 1) return;
    static const std::set<uint8_t> buildings = buildingTypes();
    static const std::set<uint8_t> uncounted = {0x28, 0x29, 0x1C, 0x1D, 0x1A, 0x1B};  // flyers, transports, tankers
    int mine = 0;
    bool building = false, army = false;
    for (const auto& [type, owner] : map.units) {
        if (owner != humans[0]) continue;
        mine++;
        building |= buildings.count(type) != 0;
        army |= uncounted.count(type) == 0;
    }
    if (mine == 0) {
        out.push_back({FindingLevel::Problem, "This map gives your side nothing to start with, so the game calls the mission lost about a second "
                                              "in, before any rule here is looked at."});
        return;
    }
    if (building || army) return;
    out.push_back({FindingLevel::Problem, "Your side starts with no buildings, and transports, tankers and flying machines do not count as an "
                                          "army. The game's own defeat check still runs under custom rules, so it ends this mission about a "
                                          "second in. Give your side a building, or any one other unit."});
}

}  // namespace

std::vector<Finding> validateRules(const ScenarioRules& rules, const MapFacts* map, int /*localPlayer*/) {
    std::vector<Finding> out;
    if (rules.victory.isEmpty())
        out.push_back({FindingLevel::Problem, "This mission has no way to be won. Add a victory condition, or use one of the game's own rules."});
    checkSet(out, rules.victory, map, "victory");
    checkSet(out, rules.defeat, map, "defeat");
    if (map) openingSurvives(out, *map);
    return out;
}

bool missionOfSlot(int slot, int& campaign, int& mission) {
    for (int c = 0; c < pf_w2r_campaign_count(); c++)
        for (int m = 1; m <= pf_w2r_campaign_mission_count(c); m++)
            if (pf_w2r_mission_exe_slot(c, m) == slot) return campaign = c, mission = m, true;
    return false;
}

std::string slotName(int slot) {
    int c = 0, m = 0;
    if (!missionOfSlot(slot, c, m)) return "Mission slot " + std::to_string(slot);
    // (both releases have a Human and an Orc campaign: the expansion's says so)
    const std::string id = pf_w2r_campaign_id(c);
    return std::string(pf_w2r_campaign_title(c)) + " " + std::to_string(m) +
           (!id.empty() && id[0] == 'x' ? " (" + std::string(pf_w2r_campaign_collection(c)) + ")" : "");
}

std::vector<std::string> rulesProblems(const SlotRules& rules, const std::function<std::vector<uint8_t>(const std::string&)>& mapOf) {
    std::vector<std::string> out;
    for (const auto& [slot, set] : rules) {
        MapFacts facts;
        bool haveMap = false;
        int c = 0, m = 0;
        char path[260];
        if (mapOf && missionOfSlot(slot, c, m) && pf_w2r_mission_map_path(c, m, path, sizeof path) > 0) {
            const std::vector<uint8_t> bytes = mapOf(path);
            haveMap = !bytes.empty() && mapFactsOf(bytes, facts);
        }
        for (const Finding& f : validateRules(set, haveMap ? &facts : nullptr))
            if (f.level == FindingLevel::Problem) out.push_back(slotName(slot) + ": " + f.message);
    }
    return out;
}

}  // namespace pfe::mods

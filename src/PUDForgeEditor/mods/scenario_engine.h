#pragma once

// A mission's own rules against a running game (RuneFoundry's Scenarios: CounterCatalog, GameSnapshot, FakeSnapshot,
// ScenarioEvaluator, ScenarioEngine, ScenarioValidator, PlayerColors), window-free so every state is tested against a
// scripted game (Tests/test_scenario.cpp). docs/MOD_PROJECTS.md 3.10.
//
// The design in one paragraph, RuneFoundry's: at launch the mod's slots get an inert objective, so the game stops
// deciding those missions itself and waits; this looks at the game a few times a second, and when a rule set holds it
// points the game's victory function at the game's own WIN or LOSE routine. Nothing is injected and nothing on disk
// changes. It refuses far more often than it acts, and every refusal says why.
//
// Every address is the core's (pf_w2r_address, overrides/w2r_addresses.cpp), so a new build is one table.

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "mods/scenario_rules.h"

namespace pfe::mods {

// ------------------------------------------------------------------ addresses

// The runtime addresses the engine reads and writes, from the core's table: virtual, from base 0x00400000.
struct GameAddresses {
    uint32_t gameState, missionSlot, gameMode, customGame, localPlayer, flags, resolvedBit;
    uint32_t objectiveState, victoryFunction, countdown, winTerminal, loseTerminal, inertTerminal;
    uint32_t conditionsLow, conditionsHigh;
    uint16_t inertObjective;
    uint32_t gold, lumber, oil, kills, razings, rescued, delivered, heroWeight;
    uint32_t unitsAlive, buildingsAlive, tankers, transports, flyers;
    uint32_t unitArray, unitCount, unitStride, unitTypeOffset, unitOwnerOffset, unitStateOffset, unitDyingMask;
    uint32_t unitListHeads, unitNextOffset, maxUnits;
    int playerCount;
};
const GameAddresses& gameAddresses();

// ------------------------------------------------------------------ what a rule can count

// One counted thing and where the game keeps its tally: a word[16] per owner on a 0x20 stride (written at 0x004B5300).
struct Counter {
    std::string name;   // the key a mod stores: stable, a rename breaks saved rules
    std::string label;  // English; names every type that feeds it, since several share one
    uint32_t total = 0;                  // everything owned, a building from its foundation
    std::optional<uint32_t> active;      // the game's second tally, where it keeps one (never read: see the evaluator)
    std::vector<uint8_t> unitTypes;
    bool isBuilding = false;
    std::string group;  // OwnUnits: "Units" or "Groups"
    std::string race;   // OwnUnits units: "Human", "Orc", "Neutral"
};

// The counters (Any unit and Any building first, then the game's type table at 0x008C0B80), the resources, and every
// unit and group OwnUnits can walk for. One list each, read by the editor and the evaluator alike.
const std::vector<Counter>& counterCatalog();
const std::vector<Counter>& resourceCatalog();
const std::vector<Counter>& unitTypeCatalog();
// By stored name, without case; null when unknown.
const Counter* findCounter(const std::string& name);
const Counter* findResource(const std::string& name);
const Counter* findUnitType(const std::string& name);
// The label for a stored name, or the name itself.
std::string describeCounter(const std::string& name);

// "Player 7 (White)" for a zero-based slot (no colour past the eight the game paints); the colour alone, or empty.
std::string playerLabel(int slot);
std::string playerColour(int slot);

// ------------------------------------------------------------------ one look at the game

// What the evaluator sees: never a process. Each value is empty when it could not be read, and empty is never zero:
// a rule must be shown to hold, not merely fail to be shown false.
class GameSnapshot {
public:
    virtual ~GameSnapshot() = default;
    virtual std::optional<uint16_t> gameState() const = 0;  // 3 while a mission is played
    virtual std::optional<uint16_t> missionSlot() const = 0;
    virtual std::optional<bool> isCampaign() const = 0;
    virtual std::optional<bool> isCustomGame() const = 0;
    virtual std::optional<uint8_t> localPlayer() const = 0;
    virtual std::optional<bool> isResolved() const = 0;
    virtual std::optional<uint16_t> objectiveState() const = 0;
    virtual std::optional<uint32_t> victoryFunction() const = 0;  // as an address in the executable
    virtual std::optional<uint16_t> counter(uint32_t array, int player) const = 0;
    virtual std::optional<uint32_t> resource(uint32_t array, int player) const = 0;
    // Any player owns a unit or a building: false in the load window, when every count is zero.
    virtual std::optional<bool> mapLoaded() const = 0;
    // Units of these types alive, for one player or (none) everybody, by walking the units: the counters lump a hero
    // in with the unit he is built on.
    virtual std::optional<int> unitsOfTypes(const std::vector<uint8_t>& types, std::optional<int> player) const = 0;
};

// A game that is not running, for tests: a loaded campaign mission at slot 0 by default, every counter not set zero.
class FakeSnapshot : public GameSnapshot {
public:
    std::optional<uint16_t> state = uint16_t(3), slot = uint16_t(0), objective;  // (objective and victory: the inert ones)
    std::optional<bool> campaign = true, custom = false, resolved = false, loaded = true;
    std::optional<uint8_t> local = uint8_t(0);
    std::optional<uint32_t> victory;
    bool missingCountersAreZero = true;
    bool unitsUnreadable = false;

    FakeSnapshot();
    FakeSnapshot& set(uint32_t array, int player, int value);
    FakeSnapshot& setResource(uint32_t array, int player, uint32_t value);
    FakeSnapshot& unreadable(uint32_t array, int player);
    FakeSnapshot& addUnit(uint8_t type, int player, bool dying = false);
    FakeSnapshot& clearUnits();

    std::optional<uint16_t> gameState() const override { return state; }
    std::optional<uint16_t> missionSlot() const override { return slot; }
    std::optional<bool> isCampaign() const override { return campaign; }
    std::optional<bool> isCustomGame() const override { return custom; }
    std::optional<uint8_t> localPlayer() const override { return local; }
    std::optional<bool> isResolved() const override { return resolved; }
    std::optional<uint16_t> objectiveState() const override { return objective; }
    std::optional<uint32_t> victoryFunction() const override { return victory; }
    std::optional<uint16_t> counter(uint32_t array, int player) const override;
    std::optional<uint32_t> resource(uint32_t array, int player) const override;
    std::optional<bool> mapLoaded() const override { return loaded; }
    std::optional<int> unitsOfTypes(const std::vector<uint8_t>& types, std::optional<int> player) const override;

private:
    std::map<std::pair<uint32_t, int>, uint16_t> counters_;
    std::map<std::pair<uint32_t, int>, uint32_t> resources_;
    std::set<std::pair<uint32_t, int>> unreadable_;
    struct Unit {
        uint8_t type;
        int player;
        bool dying;
    };
    std::vector<Unit> units_;
};

// ------------------------------------------------------------------ the evaluator

// Pure: a snapshot in, a verdict out (empty: unknown, never true). For All, one unknown makes the set unknown; for
// Any, one readable yes is enough. An empty set is never met; an empty group is skipped. `latched`: conditions already
// met and held.
std::optional<bool> evaluate(const ConditionSet& set, const GameSnapshot& game, int localPlayer, const std::set<int>* latched = nullptr);
std::optional<bool> evaluate(const Condition& condition, const GameSnapshot& game, int localPlayer);

// ------------------------------------------------------------------ the engine

enum class ScenarioState {
    Idle,      // attached to nothing
    Watching,  // looking, and no mission of ours is played
    Armed,     // this mission has rules and they are tested every poll
    Fired,     // the rules decided the mission
    Refused,   // not acting, and `detail` says why
};

// Watches through `look` (empty: the game has closed) and decides through `write` (a code pointer at an address, as
// the executable's address) and `poke` (a word). No writes are given when the memory may not be written (the exact
// build and the consent; game_memory.h): the engine then only reports.
class ScenarioEngine {
public:
    // How many polls in a row a rule must hold: one read can catch the game mid-update.
    static constexpr int kDebounce = 2;
    // How often the app polls.
    static constexpr int kPollMs = 250;

    using Look = std::function<const GameSnapshot*()>;
    using Write = std::function<void(uint32_t address, uint32_t value)>;
    using Poke = std::function<void(uint32_t address, uint16_t value)>;

    ScenarioEngine(std::map<int, ScenarioRules> rules, Look look, Write write = {}, Poke poke = {});

    // One look at the game and everything that follows from it.
    void poll();
    // Ends the episode (the watcher stops).
    void stop();

    ScenarioState state() const { return state_; }
    // Why it refused, how the mission ended, or why it disarmed; English.
    const std::string& detail() const { return detail_; }
    std::optional<int> armedSlot() const { return armedSlot_; }

    std::function<void(int slot)> onArmed;
    std::function<void(const std::string& why)> onDisarmed;
    std::function<void(bool won)> onFired;
    std::function<void(const std::string& why)> onRefused;

private:
    std::optional<std::string> guard(const GameSnapshot& game);
    void fireOnce(bool win);
    void endEpisode(const std::string& why);
    void resetVerdicts();

    std::map<int, ScenarioRules> rules_;
    Look look_;
    Write write_;
    Poke poke_;
    bool inEpisode_ = false;
    int episodeSlot_ = -1;
    bool firedThisEpisode_ = false;
    std::optional<uint32_t> firedTerminal_;
    bool firedTerminalSeen_ = false;
    int victoryHeld_ = 0, defeatHeld_ = 0;
    ScenarioState state_ = ScenarioState::Idle;
    std::string detail_;
    std::optional<int> armedSlot_;
};

// ------------------------------------------------------------------ the session record

// What a watcher set up, so after a crash it resumes only against its own game: a pid is reused within minutes, the
// pid and the start time together are not. RuneFoundry's scenario-session.json, the same shape and place
// (%ProgramData%\RuneFoundry), so the two programs recognise each other's.
struct ScenarioSession {
    int pid = 0;
    int64_t startedUtcMs = 0;  // milliseconds since 1970, UTC
    std::string modId;
    std::vector<int> slots;
};
std::string sessionToJson(const ScenarioSession& session);
bool sessionFromJson(const std::string& text, ScenarioSession& out);
// Within two seconds, as RuneFoundry.
bool sessionIsOurs(const ScenarioSession& session, int pid, int64_t startedUtcMs);

// ------------------------------------------------------------------ the validator

enum class FindingLevel { Note, Warning, Problem };
struct Finding {
    FindingLevel level = FindingLevel::Note;
    std::string message;  // English
};

// What the validator knows of the map: who plays each slot (OWNR) and the starting units. Read from a .pud's bytes.
struct MapFacts {
    std::vector<int> owners;  // 16
    std::vector<std::pair<uint8_t, int>> units;  // type, player
};
bool mapFactsOf(const std::vector<uint8_t>& pud, MapFacts& out);

// A mission's rules read against the map it will run on (null: no map, only the rules), when they are written and
// again at build: a rule met at the first tick looks exactly like a mission that is broken.
constexpr int kNeutralPlayer = 15;
std::vector<Finding> validateRules(const ScenarioRules& rules, const MapFacts* map, int localPlayer = 0);

// The campaign mission an executable slot is (its campaign and its number from 1), false for none.
bool missionOfSlot(int slot, int& campaign, int& mission);
// "Human 3" for a slot; "Mission slot 31" for one no campaign has.
std::string slotName(int slot);
// Build's rule check (RuneFoundry's ProblemsInRules): every Problem of every slot's rules, each read against the
// mission's map as the mod will ship it ("Human 3: ..."). `mapOf` gives a map's bytes by its game path (the project's
// copy, else the game's); empty: checked without the map, which still catches the worst of it.
std::vector<std::string> rulesProblems(const SlotRules& rules, const std::function<std::vector<uint8_t>(const std::string&)>& mapOf);

}  // namespace pfe::mods

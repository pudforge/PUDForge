// A mission's own rules against a running game (docs/MOD_PROJECTS.md, phase 7): the counters, the evaluator, the
// engine, the session record, the validator, resetting a mission, and the memory gate. Everything runs against a
// scripted game (FakeSnapshot) or a byte buffer (BufferProcess): nothing here opens a process, and nothing writes to
// the game folder or the vault.
//
// RuneFoundry's tests ported by their number in its Program.cs ("RF 128").

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <set>
#include <fstream>
#include <random>

#include "harness.hpp"

#include "mods/game_memory.h"
#include "mods/mission_reset.h"
#include "mods/mod_package.h"
#include "mods/mod_project.h"
#include "mods/scenario_engine.h"
#include "pudforge/pudforge.h"

TEST_GROUP("scenario")

namespace fs = std::filesystem;
using namespace pfe::mods;
using pft::skip;

namespace {

const std::optional<bool> kTrue = true, kFalse = false, kUnknown = std::nullopt;

Condition cond(ConditionKind kind, const char* counter = nullptr, int count = 1, Compare op = Compare::AtLeast) {
  Condition c;
  c.kind = int(kind);
  if (counter) c.counter = std::string(counter);
  c.count = count;
  c.op = int(op);
  return c;
}

Condition forPlayer(Condition c, std::optional<int> player) {
  c.player = player;
  return c;
}

ConditionSet setOf(Match match, std::vector<Condition> conditions, std::vector<ConditionSet> groups = {}) {
  ConditionSet s;
  s.match = int(match);
  s.conditions = std::move(conditions);
  s.groups = std::move(groups);
  s.hasGroups = !s.groups.empty();
  return s;
}

ScenarioRules rulesOf(ConditionSet victory, ConditionSet defeat = {}) {
  ScenarioRules r;
  r.victory = std::move(victory);
  r.defeat = std::move(defeat);
  return r;
}

uint32_t total(const char* name) { return findCounter(name)->total; }

const GameAddresses& A() { return gameAddresses(); }

struct Recorder {
  std::vector<std::pair<uint32_t, uint32_t>> writes;
  std::vector<std::pair<uint32_t, uint16_t>> pokes;
  ScenarioEngine::Write write() {
    return [this](uint32_t a, uint32_t v) { writes.emplace_back(a, v); };
  }
  ScenarioEngine::Poke poke() {
    return [this](uint32_t a, uint16_t v) { pokes.emplace_back(a, v); };
  }
};

struct Sandbox {
  fs::path root;
  Sandbox() {
    std::random_device rd;
    std::error_code ec;
    root = fs::temp_directory_path(ec) / ("pf-scenario-" + std::to_string(rd()) + std::to_string(rd()));
    fs::create_directories(root, ec);
  }
  ~Sandbox() {
    std::error_code ec;
    fs::remove_all(root, ec);
  }
};

bool read_file(const fs::path& path, std::vector<uint8_t>& out) {
  std::error_code ec;
  if (!fs::is_regular_file(path, ec)) return false;
  std::ifstream in(path, std::ios::binary);
  out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  return true;
}

// The install's x86/Data folder (reference/w2r, or two above reference/war2_hd), read only.
fs::path data_dir() {
  std::error_code ec;
  const fs::path direct = fs::path(pft::g_root) / "reference" / "w2r";
  if (fs::is_directory(direct / "Rez", ec)) return direct;
  if (pft::hd_art_dir().empty()) return {};
  const fs::path hd = fs::canonical(fs::u8path(pft::hd_art_dir()), ec);
  if (ec) return {};
  const fs::path derived = hd.parent_path().parent_path();
  return fs::is_directory(derived / "Rez", ec) ? derived : fs::path();
}

// RuneFoundry's StockFile: the vault's original when it holds one, else the game's. Read only.
bool stock_bytes(const std::string& relative, std::vector<uint8_t>& out) {
  if (const char* shared = std::getenv("ProgramData"))
    if (read_file(fs::path(shared) / "RuneFoundry" / "originals" / fs::u8path(relative), out)) return true;
  const fs::path data = data_dir();
  return !data.empty() && read_file(data / fs::u8path(relative), out);
}

std::string lower(std::string s) {
  for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

bool anyFinding(const std::vector<Finding>& findings, FindingLevel level, const char* text = "") {
  for (const Finding& f : findings)
    if (f.level == level && f.message.find(text) != std::string::npos) return true;
  return false;
}

}  // namespace

// ------------------------------------------------------------------ the catalogue

TEST(every_counter_in_the_catalogue_is_usable) {   // RF 123
  std::set<std::string> names;
  for (const Counter& c : counterCatalog()) {
    CHECK(names.insert(lower(c.name)).second);  // no two share a name
    CHECK(c.total >= 0x00900000u && c.total <= 0x00A00000u);
    CHECK(findCounter(c.name) == &c);
    CHECK(findCounter(lower(c.name)) == &c);
    CHECK(!c.label.empty());
    if (c.total >= 0x0091B38Cu) CHECK_EQ((c.total - 0x0091B380u) % 0x20u, 0xCu);  // on the counter grid
  }
  CHECK_EQ(counterCatalog().size(), size_t(36));
  CHECK(findCounter("zeppelin_factory") == nullptr);
  CHECK(describeCounter("knight").find("Paladin") != std::string::npos);
  CHECK(describeCounter("unknown_thing") == "unknown_thing");
  CHECK(findResource("Gold") && findResource("gold")->total == 0x00919128u);
}

TEST(a_player_is_named_by_its_warcraft_ii_colour) {   // RF 131
  CHECK(playerLabel(0) == "Player 1 (Red)");
  CHECK(playerLabel(6) == "Player 7 (White)");
  CHECK(playerLabel(7) == "Player 8 (Yellow)");
  CHECK(playerLabel(8) == "Player 9");
  CHECK(playerColour(6) == "White");
  CHECK(playerColour(8).empty());
}

TEST(the_runtime_addresses_all_come_from_the_core_table) {
  const GameAddresses& a = A();
  for (uint32_t v : {a.gameState, a.missionSlot, a.objectiveState, a.victoryFunction, a.countdown, a.winTerminal, a.loseTerminal,
                     a.inertTerminal, a.conditionsLow, a.conditionsHigh, a.kills, a.delivered, a.unitListHeads})
    CHECK(v != 0);
  CHECK_EQ(a.winTerminal, 0x004F4100u);
  CHECK_EQ(a.loseTerminal, 0x004F40C0u);
  CHECK_EQ(a.inertTerminal, 0x004F43E0u);
  CHECK_EQ(int(a.inertObjective), 0x3F);
  CHECK_EQ(a.playerCount, 16);
  CHECK(a.inertTerminal >= a.conditionsLow && a.inertTerminal < a.conditionsHigh);
  CHECK_EQ(pf_w2r_address("ObjectiveTable"), int64_t(0x008C1BB8));
  CHECK_EQ(pf_w2r_address("ThresholdTable"), int64_t(0x008C1C20));
}

// ------------------------------------------------------------------ the evaluator

TEST(every_condition_kind_reads_what_it_claims_to) {   // RF 124
  FakeSnapshot game;
  game.set(total("farm"), 0, 4);
  CHECK(evaluate(cond(ConditionKind::OwnCount, "farm", 4), game, 0) == kTrue);
  CHECK(evaluate(cond(ConditionKind::OwnCount, "farm", 5), game, 0) == kFalse);
  CHECK(evaluate(cond(ConditionKind::OwnCount, "farm", 4, Compare::AtMost), game, 0) == kTrue);
  CHECK(evaluate(cond(ConditionKind::OwnCount, "farm", 4, Compare::Exactly), game, 0) == kTrue);
  Condition inverted = cond(ConditionKind::OwnCount, "farm", 5);
  inverted.invert = true;
  CHECK(evaluate(inverted, game, 0) == kTrue);

  FakeSnapshot enemies;
  enemies.set(total("refinery"), 3, 1);
  CHECK(evaluate(cond(ConditionKind::EnemyHasNone, "refinery"), enemies, 0) == kFalse);
  CHECK(evaluate(cond(ConditionKind::EnemyHasNone, "refinery"), enemies, 3) == kTrue);  // ours does not count
  FakeSnapshot neutral;
  neutral.set(total("refinery"), kNeutralPlayer, 2);
  CHECK(evaluate(cond(ConditionKind::EnemyHasNone, "refinery"), neutral, 0) == kTrue);

  FakeSnapshot delivered;
  delivered.set(A().delivered, 0, int(5 + 2 * A().heroWeight));
  Condition five = cond(ConditionKind::Delivered, nullptr, 5);
  five.heroes = 2;
  CHECK(evaluate(five, delivered, 0) == kTrue);
  five.heroes = 3;
  CHECK(evaluate(five, delivered, 0) == kFalse);

  FakeSnapshot scored;
  scored.set(A().kills, 0, 12).set(A().razings, 0, 3).set(A().rescued, 0, 1).setResource(A().gold, 0, 2400);
  CHECK(evaluate(cond(ConditionKind::Kills, nullptr, 10), scored, 0) == kTrue);
  CHECK(evaluate(cond(ConditionKind::Razings, nullptr, 3), scored, 0) == kTrue);
  CHECK(evaluate(cond(ConditionKind::Rescued, nullptr, 1), scored, 0) == kTrue);
  CHECK(evaluate(cond(ConditionKind::Resource, "gold", 2000), scored, 0) == kTrue);
  CHECK(evaluate(cond(ConditionKind::Resource, "gold", 5000), scored, 0) == kFalse);

  // The plain tally, whatever an old rule asked: the second table is not "finished".
  const Counter* knight = findCounter("knight");
  FakeSnapshot half;
  half.set(knight->total, 0, 3).set(*knight->active, 0, 1);
  CHECK(evaluate(cond(ConditionKind::OwnCount, "knight", 3), half, 0) == kTrue);
  Condition finished = cond(ConditionKind::OwnCount, "knight", 3);
  finished.finishedOnly = true;
  CHECK(evaluate(finished, half, 0) == kTrue);
}

TEST(elimination_matches_the_games_own_arithmetic) {   // RF 125
  const Condition out = forPlayer(cond(ConditionKind::PlayerEliminated), 2);
  FakeSnapshot onlyFlyer;
  onlyFlyer.set(A().unitsAlive, 2, 1).set(A().flyers, 2, 1);
  CHECK(evaluate(out, onlyFlyer, 0) == kTrue);
  FakeSnapshot oneFootman;
  oneFootman.set(A().unitsAlive, 2, 1);
  CHECK(evaluate(out, oneFootman, 0) == kFalse);
  FakeSnapshot justAFarm;
  justAFarm.set(A().buildingsAlive, 2, 1);
  CHECK(evaluate(out, justAFarm, 0) == kFalse);
  FakeSnapshot tankerAndTransport;
  tankerAndTransport.set(A().unitsAlive, 2, 2).set(A().tankers, 2, 1).set(A().transports, 2, 1);
  CHECK(evaluate(out, tankerAndTransport, 0) == kTrue);
}

TEST(own_units_counts_a_named_set_of_types_by_walking_the_records) {   // RF 126
  const Counter* grom = findUnitType("25");
  CHECK(grom != nullptr);
  if (!grom) return;
  CHECK(grom->label == "Grom Hellscream");
  CHECK(grom->group == "Units");
  const Counter* farms = findUnitType("farm");
  CHECK(farms && farms->group == "Groups");
  CHECK(farms && farms->unitTypes == std::vector<uint8_t>({58, 59}));
  const Counter* buildings = findUnitType("buildings");
  const auto has = [](const Counter* c, uint8_t t) { return std::find(c->unitTypes.begin(), c->unitTypes.end(), t) != c->unitTypes.end(); };
  CHECK(has(buildings, 58) && !has(buildings, 0));
  const Counter* units = findUnitType("units");
  CHECK(has(units, 0) && !has(units, 58));

  const Condition alive = cond(ConditionKind::OwnUnits, "25", 1);
  const Condition fallen = cond(ConditionKind::OwnUnits, "25", 0, Compare::AtMost);
  FakeSnapshot grunts;
  grunts.addUnit(0x01, 0).addUnit(0x01, 0).set(total("grunt"), 0, 3);
  CHECK(evaluate(alive, grunts, 0) == kFalse);  // two grunts are not Grom, whatever the counter says
  CHECK(evaluate(fallen, grunts, 0) == kTrue);
  FakeSnapshot withGrom;
  withGrom.addUnit(0x01, 0).addUnit(0x19, 0);
  CHECK(evaluate(alive, withGrom, 0) == kTrue);
  CHECK(evaluate(fallen, withGrom, 0) == kFalse);
  FakeSnapshot twoFarms;
  twoFarms.addUnit(58, 0).addUnit(59, 0).addUnit(0x19, 0);
  CHECK(evaluate(cond(ConditionKind::OwnUnits, "farm", 2), twoFarms, 0) == kTrue);
  CHECK(evaluate(cond(ConditionKind::OwnUnits, "units", 1), twoFarms, 0) == kTrue);
  CHECK(evaluate(cond(ConditionKind::OwnUnits, "units", 2), twoFarms, 0) == kFalse);
  FakeSnapshot dying;
  dying.addUnit(0x19, 0, true);
  CHECK(evaluate(alive, dying, 0) == kFalse);
  FakeSnapshot theirs;
  theirs.addUnit(0x19, 3);
  CHECK(evaluate(alive, theirs, 0) == kFalse);
  CHECK(evaluate(forPlayer(alive, Condition::kAnyPlayer), theirs, 0) == kTrue);
  FakeSnapshot blind;
  blind.unitsUnreadable = true;
  CHECK(evaluate(alive, blind, 0) == kUnknown);
  CHECK(evaluate(fallen, blind, 0) == kUnknown);
  static_assert(ScenarioRules::kVersion >= 2, "the rule format version covers the kind");
}

TEST(a_value_that_cannot_be_read_never_satisfies_a_rule) {   // RF 127
  FakeSnapshot blind;
  blind.unreadable(total("farm"), 0);
  CHECK(evaluate(cond(ConditionKind::OwnCount, "farm"), blind, 0) == kUnknown);
  Condition inverted = cond(ConditionKind::OwnCount, "farm");
  inverted.invert = true;
  CHECK(evaluate(inverted, blind, 0) == kUnknown);
  const ConditionSet both = setOf(Match::All, {cond(ConditionKind::OwnCount, "barracks"), cond(ConditionKind::OwnCount, "farm")});
  FakeSnapshot mixed;
  mixed.set(total("barracks"), 0, 1).unreadable(total("farm"), 0);
  CHECK(evaluate(both, mixed, 0) == kUnknown);
  FakeSnapshot known;
  known.set(total("barracks"), 0, 0).unreadable(total("farm"), 0);
  CHECK(evaluate(both, known, 0) == kFalse);
  const ConditionSet either = setOf(Match::Any, both.conditions);
  CHECK(evaluate(either, mixed, 0) == kTrue);
  CHECK(evaluate(ConditionSet{}, mixed, 0) == kFalse);
  // A counter this build does not know is unknown too, never a yes.
  CHECK(evaluate(cond(ConditionKind::OwnCount, "zeppelin_factory", 0, Compare::Exactly), mixed, 0) == kUnknown);
}

TEST(a_rule_can_ask_about_anyone_rather_than_one_player) {   // RF 139
  const Condition anyone = forPlayer(cond(ConditionKind::OwnCount, "farm", 4), Condition::kAnyPlayer);
  FakeSnapshot few;
  few.set(total("farm"), 0, 1).set(total("farm"), 3, 2);
  CHECK(evaluate(anyone, few, 0) == kFalse);
  FakeSnapshot one;
  one.set(total("farm"), 5, 4);
  CHECK(evaluate(anyone, one, 0) == kTrue);
  FakeSnapshot mine;
  mine.set(total("farm"), 0, 4);
  CHECK(evaluate(anyone, mine, 0) == kTrue);
  FakeSnapshot blind;
  blind.unreadable(total("farm"), 7);
  CHECK(evaluate(anyone, blind, 0) == kUnknown);
  FakeSnapshot yesAndBlind;
  yesAndBlind.set(total("farm"), 2, 9).unreadable(total("farm"), 7);
  CHECK(evaluate(anyone, yesAndBlind, 0) == kTrue);
  const auto findings = validateRules(rulesOf(setOf(Match::All, {anyone})), nullptr);
  for (const Finding& f : findings) CHECK(f.message.find("names Player") == std::string::npos);
}

TEST(a_rule_can_bracket_a_group_o1_and_o2_or_o3) {   // RF 140
  const Condition o1 = cond(ConditionKind::OwnCount, "farm"), o2 = cond(ConditionKind::OwnCount, "barracks"),
                  o3 = cond(ConditionKind::OwnCount, "shipyard");
  const ConditionSet rule = setOf(Match::All, {o1}, {setOf(Match::Any, {o2, o3})});
  FakeSnapshot farmOnly;
  farmOnly.set(total("farm"), 0, 1);
  CHECK(evaluate(rule, farmOnly, 0) == kFalse);
  FakeSnapshot withBarracks;
  withBarracks.set(total("farm"), 0, 1).set(total("barracks"), 0, 1);
  CHECK(evaluate(rule, withBarracks, 0) == kTrue);
  FakeSnapshot withShipyard;
  withShipyard.set(total("farm"), 0, 1).set(total("shipyard"), 0, 1);
  CHECK(evaluate(rule, withShipyard, 0) == kTrue);
  FakeSnapshot bracketOnly;
  bracketOnly.set(total("barracks"), 0, 1);
  CHECK(evaluate(rule, bracketOnly, 0) == kFalse);
  FakeSnapshot blind;
  blind.set(total("farm"), 0, 1).unreadable(total("barracks"), 0).unreadable(total("shipyard"), 0);
  CHECK(evaluate(rule, blind, 0) == kUnknown);
  const ConditionSet halfWritten = setOf(Match::All, {o1}, {setOf(Match::Any, {})});
  CHECK(evaluate(halfWritten, farmOnly, 0) == kTrue);

  // And it survives the project file.
  Sandbox box;
  ModProject project;
  std::string error;
  CHECK(ModProject::create(box.root / "bracket" / "bracket.w2proj", "Bracket", project, error));
  const ScenarioRules rules = rulesOf(rule);
  project.setScenario(2, &rules);
  CHECK(project.save(error));
  ModProject back;
  CHECK(ModProject::load(project.projectPath, back, error));
  const ScenarioRules* read = back.scenarioFor(2);
  CHECK(read != nullptr);
  if (read) {
    CHECK_EQ(read->victory.conditions.size(), size_t(1));
    CHECK_EQ(read->victory.groups.size(), size_t(1));
    CHECK(Match(read->victory.groups[0].match) == Match::Any);
    CHECK_EQ(read->victory.groups[0].conditions.size(), size_t(2));
    CHECK(*read == rules);
  }
}

// ------------------------------------------------------------------ the engine

TEST(the_engine_seizes_a_mission_the_game_armed_for_itself) {   // RF 128
  std::map<int, ScenarioRules> rules{{1, rulesOf(setOf(Match::All, {forPlayer(cond(ConditionKind::OwnUnits, "peon", 0, Compare::Exactly), 6)}))}};
  FakeSnapshot game;
  game.slot = uint16_t(1), game.objective = uint16_t(0), game.victory = A().winTerminal;
  game.addUnit(0x03, 6);
  Recorder r;
  ScenarioEngine engine(rules, [&] { return &game; }, r.write(), r.poke());
  engine.poll();
  CHECK(std::count(r.pokes.begin(), r.pokes.end(), std::make_pair(A().objectiveState, A().inertObjective)) == 1);
  CHECK(std::count(r.writes.begin(), r.writes.end(), std::make_pair(A().victoryFunction, A().inertTerminal)) == 1);
  game.objective = A().inertObjective, game.victory = A().inertTerminal;
  engine.poll();
  CHECK(engine.state() == ScenarioState::Armed);

  // Without the means to write, it only stands back: nothing is seized by a watcher that may not write.
  FakeSnapshot own;
  own.slot = uint16_t(1), own.objective = uint16_t(0), own.victory = A().winTerminal;
  ScenarioEngine reportOnly(rules, [&] { return &own; });
  reportOnly.poll();
  CHECK(reportOnly.state() == ScenarioState::Refused);
}

TEST(the_engine_does_not_judge_a_mission_until_the_map_has_loaded) {   // RF 129
  std::map<int, ScenarioRules> rules{{1, rulesOf(setOf(Match::All, {forPlayer(cond(ConditionKind::OwnUnits, "peon", 0, Compare::Exactly), 6)}),
                                                 setOf(Match::Any, {cond(ConditionKind::OwnUnits, "buildings", 0, Compare::Exactly)}))}};
  int fired = 0;
  FakeSnapshot loading;
  loading.slot = uint16_t(1), loading.loaded = false;
  ScenarioEngine engine(rules, [&] { return &loading; });
  engine.onFired = [&](bool) { fired++; };
  engine.poll(), engine.poll(), engine.poll();
  CHECK_EQ(fired, 0);
  FakeSnapshot loaded;
  loaded.slot = uint16_t(1);
  loaded.addUnit(58, 0).addUnit(0x03, 6);
  ScenarioEngine engine2(rules, [&] { return &loaded; });
  engine2.onFired = [&](bool) { fired++; };
  engine2.poll(), engine2.poll();
  CHECK_EQ(fired, 0);
}

TEST(the_engine_re_arms_when_a_won_mission_is_replayed_in_one_process) {   // RF 130
  std::map<int, ScenarioRules> rules{{1, rulesOf(setOf(Match::All, {forPlayer(cond(ConditionKind::OwnUnits, "peon", 0, Compare::Exactly), 6)}))}};
  FakeSnapshot game;
  game.slot = uint16_t(1);
  game.addUnit(0x03, 6).addUnit(58, 0);
  int fired = 0;
  ScenarioEngine engine(rules, [&] { return &game; }, [&](uint32_t a, uint32_t v) {
    if (a == A().victoryFunction) game.victory = v;
  });
  engine.onFired = [&](bool) { fired++; };
  engine.poll();
  game.clearUnits().addUnit(58, 0);
  engine.poll(), engine.poll();
  CHECK_EQ(fired, 1);
  CHECK(game.victory == std::optional<uint32_t>(A().winTerminal));
  engine.poll();
  CHECK_EQ(fired, 1);  // not twice while the win stands
  game.victory = A().inertTerminal;  // the mission reloads
  game.clearUnits().addUnit(0x03, 6).addUnit(58, 0);
  engine.poll();
  game.clearUnits().addUnit(58, 0);
  engine.poll(), engine.poll();
  CHECK_EQ(fired, 2);
}

TEST(the_engine_arms_on_a_mission_and_disarms_when_it_ends) {   // RF 132
  std::map<int, ScenarioRules> rules{{6, rulesOf(setOf(Match::All, {cond(ConditionKind::OwnCount, "farm", 4)}))}};
  FakeSnapshot game;
  game.slot = uint16_t(6);
  std::vector<int> armed;
  std::vector<std::string> disarmed;
  int wins = 0;
  ScenarioEngine engine(rules, [&] { return &game; });
  engine.onArmed = [&](int slot) { armed.push_back(slot); };
  engine.onDisarmed = [&](const std::string& why) { disarmed.push_back(why); };
  engine.onFired = [&](bool) { wins++; };
  engine.poll();
  CHECK(engine.state() == ScenarioState::Armed);
  CHECK(engine.armedSlot() == std::optional<int>(6));
  CHECK_EQ(armed.size(), size_t(1));
  engine.poll();
  CHECK_EQ(armed.size(), size_t(1));
  game.state = uint16_t(1);
  engine.poll();
  CHECK(engine.state() == ScenarioState::Watching);
  CHECK_EQ(disarmed.size(), size_t(1));
  game.state = uint16_t(3);
  engine.poll();
  CHECK(engine.state() == ScenarioState::Armed);
  CHECK_EQ(wins, 0);
  // The game closing ends it.
  ScenarioEngine closing(rules, [] { return static_cast<const GameSnapshot*>(nullptr); });
  closing.poll();
  CHECK(closing.state() == ScenarioState::Idle);
}

TEST(a_rule_has_to_hold_twice_before_the_engine_acts) {   // RF 133
  std::map<int, ScenarioRules> rules{{6, rulesOf(setOf(Match::All, {cond(ConditionKind::OwnCount, "farm", 4)}))}};
  FakeSnapshot game;
  game.slot = uint16_t(6);
  Recorder r;
  std::vector<bool> fired;
  ScenarioEngine engine(rules, [&] { return &game; }, r.write());
  engine.onFired = [&](bool win) { fired.push_back(win); };
  engine.poll();
  CHECK(r.writes.empty());
  game.set(total("farm"), 0, 4);
  engine.poll();
  CHECK(r.writes.empty());
  engine.poll();
  CHECK_EQ(r.writes.size(), size_t(1));
  if (!r.writes.empty()) {
    CHECK_EQ(r.writes[0].first, A().victoryFunction);
    CHECK_EQ(r.writes[0].second, A().winTerminal);
  }
  CHECK(fired.size() == 1 && fired[0]);
  CHECK(engine.state() == ScenarioState::Fired);
  engine.poll(), engine.poll();
  CHECK_EQ(r.writes.size(), size_t(1));

  FakeSnapshot flicker;
  flicker.slot = uint16_t(6);
  Recorder second;
  ScenarioEngine engine2(rules, [&] { return &flicker; }, second.write());
  flicker.set(total("farm"), 0, 4);
  engine2.poll();
  flicker.set(total("farm"), 0, 3);
  engine2.poll();
  flicker.set(total("farm"), 0, 4);
  engine2.poll();
  CHECK(second.writes.empty());

  // With a poke, the countdown goes to one after the pointer, so the game checks on its next tick.
  FakeSnapshot quick;
  quick.slot = uint16_t(6);
  quick.set(total("farm"), 0, 4);
  Recorder third;
  ScenarioEngine engine3(rules, [&] { return &quick; }, third.write(), third.poke());
  engine3.poll(), engine3.poll();
  CHECK(third.pokes.size() == 1 && third.pokes[0] == std::make_pair(A().countdown, uint16_t(1)));
}

TEST(defeat_is_read_before_victory) {   // RF 134
  std::map<int, ScenarioRules> rules{
      {6, rulesOf(setOf(Match::All, {cond(ConditionKind::Kills)}), setOf(Match::All, {cond(ConditionKind::Razings)}))}};
  FakeSnapshot game;
  game.slot = uint16_t(6);
  game.set(A().kills, 0, 5).set(A().razings, 0, 5);
  Recorder r;
  ScenarioEngine engine(rules, [&] { return &game; }, r.write());
  engine.poll(), engine.poll();
  CHECK_EQ(r.writes.size(), size_t(1));
  if (!r.writes.empty()) CHECK_EQ(r.writes[0].second, A().loseTerminal);
}

TEST(the_engine_refuses_everything_it_is_not_sure_about) {   // RF 135
  std::map<int, ScenarioRules> rules{{6, rulesOf(setOf(Match::All, {cond(ConditionKind::Kills)}))}};
  const auto refuses = [&](const std::function<void(FakeSnapshot&)>& breakIt) {
    FakeSnapshot game;
    game.slot = uint16_t(6);
    game.set(A().kills, 0, 9);
    breakIt(game);
    Recorder r;
    ScenarioEngine engine(rules, [&] { return &game; }, r.write());
    std::string why;
    engine.onRefused = [&](const std::string& w) { why = w; };
    engine.poll(), engine.poll(), engine.poll();
    CHECK(r.writes.empty());
    CHECK(engine.state() == ScenarioState::Refused);
    CHECK(!why.empty() && why == engine.detail());
  };
  refuses([](FakeSnapshot& g) { g.custom = true; });
  refuses([](FakeSnapshot& g) { g.campaign = false; });
  refuses([](FakeSnapshot& g) { g.resolved = true; });
  refuses([](FakeSnapshot& g) { g.objective = uint16_t(0x0008); });
  refuses([](FakeSnapshot& g) { g.victory = 0x00401000u; });
  refuses([](FakeSnapshot& g) { g.victory = std::nullopt; });
  refuses([](FakeSnapshot& g) { g.custom = std::nullopt; });  // unreadable is not "no"

  FakeSnapshot other;
  other.slot = uint16_t(7);
  other.set(A().kills, 0, 9);
  Recorder quiet;
  ScenarioEngine idle(rules, [&] { return &other; }, quiet.write(), quiet.poke());
  idle.poll(), idle.poll();
  CHECK(quiet.writes.empty() && quiet.pokes.empty());
}

TEST(a_new_mission_drops_what_the_last_one_latched) {   // RF 136
  std::map<int, ScenarioRules> rules{{6, rulesOf(setOf(Match::All, {cond(ConditionKind::Kills)}))},
                                     {7, rulesOf(setOf(Match::All, {cond(ConditionKind::Kills)}))}};
  FakeSnapshot game;
  game.slot = uint16_t(6);
  game.set(A().kills, 0, 4);
  Recorder r;
  ScenarioEngine engine(rules, [&] { return &game; }, r.write());
  engine.poll(), engine.poll();
  CHECK_EQ(r.writes.size(), size_t(1));
  game.slot = uint16_t(7);
  engine.poll(), engine.poll();
  CHECK_EQ(r.writes.size(), size_t(2));
}

// ------------------------------------------------------------------ the session record

TEST(a_crashed_session_is_only_resumed_against_the_game_it_set_up) {   // RF 137
  ScenarioSession s;
  s.pid = 4242, s.startedUtcMs = 1765000000123, s.modId = "test", s.slots = {6, 31};
  CHECK(sessionIsOurs(s, 4242, 1765000000123));
  CHECK(sessionIsOurs(s, 4242, 1765000001500));   // within two seconds
  CHECK(!sessionIsOurs(s, 4242, 1765000000123 - 3 * 3600 * 1000));  // a reused pid
  CHECK(!sessionIsOurs(s, 4243, 1765000000123));
  // RuneFoundry's file and ours are one shape, so each recognises the other's.
  const std::string text = sessionToJson(s);
  CHECK(text.find("\"startedUtc\": \"2025-12-06T05:46:40.1230000Z\"") != std::string::npos);
  ScenarioSession back;
  CHECK(sessionFromJson(text, back));
  CHECK_EQ(back.pid, 4242);
  CHECK_EQ(back.startedUtcMs, int64_t(1765000000123));
  CHECK(back.modId == "test");
  CHECK(back.slots == std::vector<int>({6, 31}));
  ScenarioSession fromRf;
  CHECK(sessionFromJson("{\"pid\":77,\"startedUtc\":\"2026-01-02T03:04:05.6789012Z\",\"modId\":\"m\",\"slots\":[1]}", fromRf));
  CHECK_EQ(fromRf.pid, 77);
  CHECK(sessionIsOurs(fromRf, 77, 1767323045679));
  CHECK(!sessionFromJson("not json", fromRf));
}

// ------------------------------------------------------------------ the validator

TEST(the_validator_reads_a_rule_against_the_map_it_will_run_on) {   // RF 122
  // Without a map: only the rules.
  CHECK(anyFinding(validateRules(ScenarioRules{}, nullptr), FindingLevel::Problem));
  CHECK(anyFinding(validateRules(rulesOf(setOf(Match::All, {cond(ConditionKind::OwnCount, "zeppelin_factory")})), nullptr), FindingLevel::Problem,
                   "does not know"));
  CHECK(anyFinding(validateRules(rulesOf(setOf(Match::All, {cond(ConditionKind::Kills, nullptr, -1)})), nullptr), FindingLevel::Problem,
                   "below zero"));
  Condition heroes = cond(ConditionKind::Delivered, nullptr, 1);
  heroes.heroes = 2;
  CHECK(anyFinding(validateRules(rulesOf(setOf(Match::All, {heroes})), nullptr), FindingLevel::Problem, "heroes"));
  CHECK(anyFinding(validateRules(rulesOf(setOf(Match::All, {forPlayer(cond(ConditionKind::Kills), 16)})), nullptr), FindingLevel::Problem,
                   "Player 17"));
  CHECK(validateRules(rulesOf(setOf(Match::All, {cond(ConditionKind::Kills)})), nullptr).empty());
  // A fault inside brackets is reported where it is.
  CHECK(anyFinding(validateRules(rulesOf(setOf(Match::All, {cond(ConditionKind::Kills)}),
                                         setOf(Match::Any, {}, {setOf(Match::All, {cond(ConditionKind::OwnCount, "nope")})})),
                                 nullptr),
                   FindingLevel::Problem, "defeat group 1"));

  // A made-up map: one human side with only a transport, and no Circle of Power.
  MapFacts made;
  made.owners.assign(16, 0);
  made.owners[1] = PF_OWNER_HUMAN;
  made.units = {{uint8_t(0x1C), 1}, {uint8_t(0x02), 2}};
  CHECK(anyFinding(validateRules(rulesOf(setOf(Match::All, {cond(ConditionKind::Kills)})), &made), FindingLevel::Problem, "no buildings"));
  made.units.push_back({uint8_t(0x3A), 1});
  CHECK(validateRules(rulesOf(setOf(Match::All, {cond(ConditionKind::Kills)})), &made).empty());
  CHECK(anyFinding(validateRules(rulesOf(setOf(Match::All, {cond(ConditionKind::Delivered, nullptr, 1)})), &made), FindingLevel::Problem,
                   "Circle of Power"));
  CHECK(anyFinding(validateRules(rulesOf(setOf(Match::All, {cond(ConditionKind::UnitAlive, "dragon")})), &made), FindingLevel::Problem,
                   "none to watch"));
  CHECK(anyFinding(validateRules(rulesOf(setOf(Match::All, {cond(ConditionKind::OwnUnits, "25")})), &made), FindingLevel::Note, "Grom"));
  MapFacts empty = made;
  empty.units = {{uint8_t(0x02), 2}};
  CHECK(anyFinding(validateRules(rulesOf(setOf(Match::All, {cond(ConditionKind::Kills)})), &empty), FindingLevel::Problem, "nothing to start"));

  // And against Human 1 as the game ships it, read only.
  std::vector<uint8_t> bytes;
  if (!stock_bytes("Campaign/Human/HUMAN01.PUD", bytes)) { skip("no HUMAN01.PUD"); return; }
  MapFacts human1;
  CHECK(mapFactsOf(bytes, human1));
  CHECK(anyFinding(validateRules(ScenarioRules{}, &human1), FindingLevel::Problem));
  int refineries = 0, dragons = 0;
  for (const auto& [type, owner] : human1.units) {
    refineries += type == 0x54 || type == 0x55;
    dragons += type == 0x2A || type == 0x2B;
  }
  CHECK(!human1.units.empty());
  CHECK_EQ(dragons, 0);
  // A rule already true at the start is left alone, because the map can change.
  const auto noRefinery = validateRules(rulesOf(setOf(Match::All, {cond(ConditionKind::EnemyHasNone, "refinery")})), &human1);
  if (refineries == 0) CHECK(noRefinery.empty());
  CHECK(anyFinding(validateRules(rulesOf(setOf(Match::All, {cond(ConditionKind::UnitAlive, "dragon")})), &human1), FindingLevel::Problem));
}

TEST(build_names_each_rule_problem_by_its_mission) {
  SlotRules rules;
  const int human3 = pf_w2r_mission_exe_slot(pf_w2r_campaign_find("human"), 3);
  setSlot(rules, human3, ScenarioRules{});
  setSlot(rules, 0, rulesOf(setOf(Match::All, {cond(ConditionKind::Kills)})));
  CHECK(slotName(human3) == "Human 3");
  CHECK(slotName(99) == "Mission slot 99");
  CHECK(slotName(pf_w2r_mission_exe_slot(pf_w2r_campaign_find("xorc"), 2)) == "Orc 2 (Beyond the Dark Portal)");
  std::vector<std::string> asked;
  const auto problems = rulesProblems(rules, [&](const std::string& path) {
    asked.push_back(path);
    return std::vector<uint8_t>();
  });
  CHECK_EQ(problems.size(), size_t(1));  // the slot with no way to win; the other is sound
  if (!problems.empty()) CHECK(problems[0].rfind("Human 3: ", 0) == 0);
  CHECK_EQ(asked.size(), size_t(2));  // each read against its own map
}

// ------------------------------------------------------------------ resetting a mission

TEST(resetting_one_mission_puts_back_everything_it_is_made_of_and_nothing_else) {   // RF 150
  Sandbox box;
  ModProject project;
  std::string error;
  CHECK(ModProject::create(box.root / "reset" / "reset.w2proj", "Reset", project, error));
  const int human = pf_w2r_campaign_find("human");
  CHECK(human >= 0);
  const std::vector<std::string> files = missionFiles(human, 1, nullptr), next = missionFiles(human, 2, nullptr);
  CHECK(files.size() >= 2);
  const int slot = pf_w2r_mission_exe_slot(human, 1), nextSlot = pf_w2r_mission_exe_slot(human, 2);
  CHECK(project.writeOverride(files[0], std::string("\x01\x02\x03", 3), error));
  for (size_t i = 1; i < files.size(); i++) CHECK(project.writeOverride(files[i], "\x04", error));
  project.setObjective(slot, 0x0100);
  project.setThreshold(slot, 4);
  CHECK(project.writeOverride(next[0], "\x09", error));
  project.setObjective(nextSlot, 8);

  const std::string stockText = "{\"human_1_name\":\"Hillsbrad\",\"human_2_name\":\"Ambush\"}";
  const std::string modText = "{\"human_1_name\":\"Mine\",\"human_2_name\":\"Ambush\"}";
  pf_status status = PF_OK;
  pf_game_strings* stock = pf_game_strings_open_memory(reinterpret_cast<const uint8_t*>(stockText.data()), stockText.size(), &status);
  pf_game_strings* mod = pf_game_strings_open_memory(reinterpret_cast<const uint8_t*>(modText.data()), modText.size(), &status);
  CHECK(stock && mod);
  if (!stock || !mod) return;
  char pageKey[64];
  pf_w2r_mission_page_key(human, 1, 1, pageKey, sizeof pageKey);
  pf_game_strings_set(mod, pageKey, "invented");

  const MissionResetPlan plan = prepareMissionReset(project, human, 1, mod, nullptr);
  CHECK(plan.textKeys.empty());  // no stock file, no text
  const MissionResetPlan full = prepareMissionReset(project, human, 1, mod, stock);
  CHECK(!full.empty());
  CHECK_EQ(full.files.size(), files.size());  // the map and every briefing recording
  CHECK_EQ(full.textKeys.size(), size_t(2));
  CHECK(full.scenarioRule);
  CHECK(full.describe().find("the map") != std::string::npos);
  CHECK(full.describe().find("2 text entries") != std::string::npos);
  CHECK(applyMissionReset(project, human, 1, full, mod, stock, error));
  CHECK(!project.hasOverride(files[0]));
  for (const std::string& f : files) CHECK(!project.hasOverride(f));
  CHECK(!project.objectiveFor(slot) && !project.thresholdFor(slot));
  CHECK(std::string(pf_game_strings_get(mod, "human_1_name")) == "Hillsbrad");
  CHECK(pf_game_strings_get(mod, pageKey) == nullptr);  // dropped, not blanked
  CHECK(project.hasOverride(next[0]));
  CHECK(project.objectiveFor(nextSlot) == std::optional<int>(8));
  CHECK(std::string(pf_game_strings_get(mod, "human_2_name")) == "Ambush");
  CHECK(prepareMissionReset(project, human, 1, mod, stock).empty());

  // Custom rules are the mission's rule too.
  const ScenarioRules rules = rulesOf(setOf(Match::All, {cond(ConditionKind::Kills)}));
  project.setScenario(slot, &rules);
  CHECK(prepareMissionReset(project, human, 1, mod, stock).scenarioRule);
  CHECK(!applyMissionReset(project, human, 1, prepareMissionReset(project, human, 1, mod, stock), mod, stock, error));
  CHECK(project.scenarioFor(slot) == nullptr);

  // A map carrying restrictions says so.
  std::vector<uint8_t> map;
  if (stock_bytes("Campaign/Human/HUMAN01.PUD", map)) {
    uint32_t arrays[PF_W2R_ALOW_VALUES];
    pf_w2r_campaign_alow(0, 0, 0, 1u << 1, arrays);
    const std::vector<uint8_t> withAllow = writeAllow(map, arrays);
    CHECK(project.writeOverride(files[0], std::string(withAllow.begin(), withAllow.end()), error));
    CHECK(prepareMissionReset(project, human, 1, mod, stock, &withAllow).describe().find("build restrictions") != std::string::npos);
  }
  pf_game_strings_free(stock);
  pf_game_strings_free(mod);
}

TEST(every_scenario_rule_can_be_told_apart_in_a_dropdown) {   // RF 152
  std::set<std::string> labels;
  std::set<int> ids;
  for (int i = 0; i < pf_w2r_objective_rule_count(); i++) {
    pf_w2r_objective_rule rule{};
    CHECK(pf_w2r_objective_rule_at(i, &rule) == PF_OK);
    char text[256];
    pf_w2r_objective_describe(rule.id, text, sizeof text);
    CHECK(labels.insert(text).second);
    CHECK(ids.insert(rule.id).second);
  }
  char grom[256], portal[256], four[256], promoted[256];
  pf_w2r_objective_describe(11, grom, sizeof grom);
  CHECK(std::string(grom).find("Death Knight") != std::string::npos);
  CHECK(std::string(grom).find("Grom") != std::string::npos);
  CHECK(std::string(grom).find("Circle of Power") == std::string::npos);
  pf_w2r_objective_describe(8, portal, sizeof portal);
  CHECK(std::string(portal) == "Destroy the Dark Portal");
  pf_w2r_objective_describe(4, four, sizeof four);
  pf_w2r_objective_describe(0x0200, promoted, sizeof promoted);
  CHECK(std::string(four) == promoted);
  CHECK(ids.count(4) == 0);
}

TEST(a_destroy_all_choice_survives_into_the_built_mod) {   // RF 158
  Sandbox box;
  ModProject project;
  std::string error;
  const fs::path path = box.root / "test" / "test.w2proj";
  CHECK(ModProject::create(path, "Test", project, error));
  const int slot = pf_w2r_mission_exe_slot(pf_w2r_campaign_find("human"), 1);
  CHECK(!project.wantsDestroyAll(slot));
  CHECK(project.setDestroyAll(slot, true));
  CHECK(!project.setDestroyAll(slot, true));
  CHECK(project.wantsDestroyAll(slot));
  CHECK(project.save(error));
  ModProject reopened;
  CHECK(ModProject::load(path, reopened, error));
  CHECK(reopened.wantsDestroyAll(slot));
  const ModManifest manifest = reopened.buildManifest(nullptr, nullptr);
  CHECK(findSlot(manifest.objectives, slot) == std::optional<int>(0x0100));
  CHECK(reopened.setObjective(slot, 8));
  CHECK(reopened.objectiveFor(slot) == std::optional<int>(8));
  CHECK(reopened.setObjective(slot, std::nullopt));
  CHECK(reopened.buildManifest(nullptr, nullptr).objectives.empty());
}

// ------------------------------------------------------------------ the memory gate

TEST(memory_is_written_only_with_the_exact_build_and_the_players_consent) {
  MemoryWants wants;
  CHECK(!memoryPermission(wants, "", Consent::Allow).wanted);
  wants.objectives[0] = 0x0100;
  // The build overrides/w2r_addresses.cpp was checked against; a prefix of it is not a build.
  const std::string known = "1a396a77b123bbae46c6a2d92adc2ec6714134c24023ed8218f7a160a80ec162";
  CHECK(pf_w2r_build_known(known.c_str()));
  CHECK(!memoryPermission(wants, known.substr(0, 8), Consent::Allow).allowed);
  const std::string other(64, '0');
  CHECK(!memoryPermission(wants, other, Consent::Allow).allowed);
  CHECK(!memoryPermission(wants, other, Consent::Allow).knownBuild);
  CHECK(!memoryPermission(wants, other, Consent::Allow).why.empty());
  // An unknown build never asks: nobody is asked about a risk not taken.
  CHECK(!memoryPermission(wants, other, Consent::Ask).mustAsk);
  // The known build: Ask asks, Skip declines with a reason, Allow allows. Neither lock implies the other.
  const MemoryPermission ask = memoryPermission(wants, known, Consent::Ask);
  CHECK(ask.mustAsk && !ask.allowed);
  const MemoryPermission skipIt = memoryPermission(wants, known, Consent::Skip);
  CHECK(!skipIt.mustAsk && !skipIt.allowed && !skipIt.why.empty());
  CHECK(memoryPermission(wants, known, Consent::Allow).allowed);
  // A mod with nothing for the running game wants nothing, and is never asked about.
  CHECK(!memoryPermission(MemoryWants{}, known, Consent::Ask).mustAsk);
  MemoryWants rulesOnly;
  rulesOnly.rules[3] = rulesOf(setOf(Match::All, {cond(ConditionKind::Kills)}));
  CHECK(memoryPermission(rulesOnly, known, Consent::Ask).mustAsk);
  // Consent is PUDForge's own words, never a default of yes.
  CHECK(consentFromText("") == Consent::Ask);
  CHECK(consentFromText("Allow") == Consent::Allow);
  CHECK(consentFromText("skip") == Consent::Skip);
  CHECK(consentFromText("yes") == Consent::Ask);
  CHECK(consentText(Consent::Allow) == "allow" && consentText(Consent::Ask).empty());
}

TEST(a_write_without_permission_never_reaches_the_process) {
  BufferProcess process;
  process.putDword(A().victoryFunction, A().inertTerminal);
  MemoryPermission no;
  MemoryWrites writes(process, no);
  CHECK(!writes.codePointer(A().victoryFunction, A().winTerminal));
  CHECK(!writes.word(A().countdown, 1));
  CHECK_EQ(writes.refused(), 2);
  CHECK(process.writes.empty());
  // And the engine, given these writes, changes nothing in the game.
  std::map<int, ScenarioRules> rules{{0, rulesOf(setOf(Match::All, {cond(ConditionKind::Kills)}))}};
  FakeSnapshot game;
  game.set(A().kills, 0, 3);
  ScenarioEngine engine(rules, [&] { return &game; }, engineWrite(writes), enginePoke(writes));
  engine.poll(), engine.poll();
  CHECK(engine.state() == ScenarioState::Fired);
  CHECK(process.writes.empty());
  CHECK_EQ(writes.refused(), 4);
}

TEST(a_live_snapshot_reads_the_game_through_its_slide) {
  const int64_t slide = 0x00100000;
  BufferProcess p(slide);
  const GameAddresses& a = A();
  p.putWord(a.gameState, 3);
  p.putWord(a.missionSlot, 6);
  p.place(a.gameMode, {1});
  p.place(a.customGame, {0});
  p.place(a.localPlayer, {1});
  p.putDword(a.flags, 0);
  p.putWord(a.objectiveState, a.inertObjective);
  p.putDword(a.victoryFunction, uint32_t(a.inertTerminal + slide));
  // Kills, and the alive counters for every player, as word[16].
  for (uint32_t array : {a.kills, a.unitsAlive, a.buildingsAlive, a.flyers, a.transports, a.tankers}) p.place(array, std::vector<uint8_t>(32, 0));
  p.place(a.kills + 2, {7, 0});
  p.place(a.buildingsAlive + 2, {1, 0});
  LiveSnapshot live(p);
  CHECK(live.gameState() == std::optional<uint16_t>(uint16_t(3)));
  CHECK(live.missionSlot() == std::optional<uint16_t>(uint16_t(6)));
  CHECK(live.isCampaign() == kTrue);
  CHECK(live.isCustomGame() == kFalse);
  CHECK(live.localPlayer() == std::optional<uint8_t>(uint8_t(1)));
  CHECK(live.isResolved() == kFalse);
  CHECK(live.victoryFunction() == std::optional<uint32_t>(a.inertTerminal));  // as the executable's address
  CHECK(live.counter(a.kills, 1) == std::optional<uint16_t>(uint16_t(7)));
  CHECK(!live.counter(a.kills, 16));
  CHECK(!live.counter(a.razings, 0));  // not mapped: unknown, never zero
  CHECK(live.mapLoaded() == kTrue);
  CHECK(!live.resource(a.gold, 0));

  // The unit lists: two records of player 1, one dying, one of player 2; a heap of three.
  const uint32_t heap = 0x02000000, stride = a.unitStride;
  std::vector<uint8_t> records(3 * stride, 0);
  const auto put = [&](int i, uint8_t type, uint8_t owner, uint8_t state, uint32_t next) {
    uint8_t* r = records.data() + size_t(i) * stride;
    r[a.unitTypeOffset] = type, r[a.unitOwnerOffset] = owner, r[a.unitStateOffset] = state;
    std::memcpy(r + a.unitNextOffset, &next, 4);
  };
  put(0, 0x19, 1, 0, heap + stride);
  put(1, 0x19, 1, uint8_t(a.unitDyingMask), 0);
  put(2, 0x00, 2, 0, 0);
  p.place(heap, records, true);
  p.putDword(a.unitArray, heap);
  p.putDword(a.unitCount, 3);
  std::vector<uint8_t> heads(64, 0);
  const uint32_t first = heap, third = heap + 2 * stride;
  std::memcpy(heads.data() + 4, &first, 4);
  std::memcpy(heads.data() + 8, &third, 4);
  p.place(a.unitListHeads, heads);
  CHECK(live.unitsOfTypes({0x19}, 1) == std::optional<int>(1));  // the dying one is not alive
  CHECK(live.unitsOfTypes({0x19}, std::nullopt) == std::optional<int>(1));
  CHECK(live.unitsOfTypes({0x00, 0x19}, std::nullopt) == std::optional<int>(2));
  CHECK(live.unitsOfTypes({0x00}, 1) == std::optional<int>(0));
  p.closed = true;
  CHECK(!live.gameState() && !live.unitsOfTypes({0x19}, 1));
}

TEST(the_campaign_tables_are_written_slot_by_slot_only_where_they_match_the_file) {
  std::vector<uint8_t> exe;
  const fs::path data = data_dir();
  if (data.empty() || !read_file(data.parent_path() / "Warcraft II.exe", exe)) { skip("no Warcraft II.exe"); return; }
  std::vector<uint16_t> objectives(PF_W2R_EXE_SLOTS), thresholds(PF_W2R_EXE_SLOTS);
  char error[256];
  CHECK(pf_w2r_exe_objectives(exe.data(), exe.size(), objectives.data(), error, sizeof error) == PF_OK);
  CHECK(pf_w2r_exe_thresholds(exe.data(), exe.size(), thresholds.data(), error, sizeof error) == PF_OK);
  const auto table = [](const std::vector<uint16_t>& v) {
    std::vector<uint8_t> b;
    for (uint16_t x : v) b.push_back(uint8_t(x)), b.push_back(uint8_t(x >> 8));
    return b;
  };
  BufferProcess p(0x00200000);
  p.place(uint32_t(pf_w2r_address("ObjectiveTable")), table(objectives));
  p.place(uint32_t(pf_w2r_address("ThresholdTable")), table(thresholds));
  MemoryWants wants;
  wants.objectives[0] = 0x0100;
  wants.objectives[1] = objectives[1];  // already so: not written
  wants.thresholds[5] = 9;
  MemoryPermission allowed;
  allowed.allowed = true;
  MemoryWrites writes(p, allowed);
  const TablesResult done = applyCampaignTables(writes, p, exe, wants);
  CHECK(done.applied);
  CHECK_EQ(done.changed, 1 + (thresholds[5] != 9 ? 1 : 0));
  CHECK_EQ(p.writes.size(), size_t(done.changed));
  for (const auto& w : p.writes) CHECK_EQ(w.bytes.size(), size_t(2));
  CHECK(p.bytesAt(uint32_t(pf_w2r_address("ObjectiveTable")), 2) == std::vector<uint8_t>({0x00, 0x01}));

  // A table that does not match the file is left alone.
  BufferProcess moved;
  std::vector<uint8_t> wrong = table(objectives);
  wrong[20] ^= 0xFF;
  moved.place(uint32_t(pf_w2r_address("ObjectiveTable")), wrong);
  MemoryWrites w2(moved, allowed);
  const TablesResult refused = applyCampaignTables(w2, moved, exe, wants);
  CHECK(!refused.applied && !refused.message.empty());
  CHECK(moved.writes.empty());

  // A write that does not stick is reported.
  BufferProcess stuck;
  stuck.place(uint32_t(pf_w2r_address("ObjectiveTable")), table(objectives));
  stuck.failWrites = true;
  MemoryWrites w3(stuck, allowed);
  CHECK(!applyCampaignTables(w3, stuck, exe, wants).applied);

  // Without permission nothing is even read.
  MemoryWrites none(p, MemoryPermission{});
  p.writes.clear();
  CHECK(!applyCampaignTables(none, p, exe, wants).applied);
  CHECK(p.writes.empty());
}

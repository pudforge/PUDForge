// A map's triggers: the TRIG section in the PUD (the core's part), and the document in it (PUDForgeEditor/triggers*),
// by the w2r SDK's docs/map-triggers.md. The rule a test holds is named in it.

#include "harness.hpp"

#include <set>
#include <algorithm>
#include <functional>

#include "../PUDForgeEditor/triggers.h"
#include "location_edit.h"
#include "png.hpp"

TEST_GROUP("triggers")

#define CHECK_SAME(a, b) CHECK((a) == (b))

namespace trig = pfe::triggers;
using trig::Code;
using trig::Value;

namespace {

// The specification's own example (4.3), less its whitespace.
const char* const kExample =
    R"({"format":"war2-triggers","cycleTicks":1,"gameRules":"off","requires":[],"locations":[)"
    R"({"id":1,"name":"Gate","rect":[10,20,14,24],"layers":["land"]},{"id":2,"name":"Castle","rect":[40,8,46,14]}],)"
    R"("switches":[{"id":1,"name":"Gate opened"}],"vars":[{"name":"score","scope":"player"}],"unitVars":[{"name":"Hero","placed":12}],)"
    R"("triggers":[{"name":"Open the gate","players":["P1"],"conditions":[)"
    R"({"type":"cond.command","player":"P1","cmp":"atLeast","n":1,"unit":"men","location":1}],"actions":[)"
    R"({"type":"act.uvar.set","var":"Hero","pick":"first","units":{"unit":0,"player":"P1","location":1}},)"
    R"({"type":"act.order","units":{"var":"Hero"},"order":"move","location":2},)"
    R"({"type":"act.var","var":"score","player":"P1","mod":"add","n":10},)"
    R"({"type":"act.text","text":"The gate is open. Score: {score:P1}","colour":"yellow"},{"type":"act.preserve"}]}]})";

// A document around one condition or action, with one of each thing to name.
std::string around(const std::string& block, const std::string& features = "") {
  const bool action = block.find("\"act.") != std::string::npos;
  return R"({"format":"war2-triggers",)" + (features.empty() ? std::string() : "\"requires\":[\"" + features + "\"],") +
         R"("locations":[{"id":1,"name":"Gate","rect":[0,0,4,4]}],"vars":[{"name":"score","scope":"player"},{"name":"wave"},{"name":"debt","signed":true}],)"
         R"("unitVars":[{"name":"Hero"},{"name":"Scout","scope":"player"}],"triggers":[{"players":["P1"],"conditions":[)" +
         (action ? std::string() : block) + "],\"actions\":[" + (action ? block : std::string()) + "]}]}";
}

// The failure's code and where, "ok" for none.
std::string verdict(const std::string& json, int units = -1) {
  const auto p = trig::check(json, units);
  return p ? std::string(trig::codeName(p->code)) + " " + p->at : "ok";
}
std::string blockVerdict(const std::string& block, const std::string& features = "") {
  std::string v = verdict(around(block, features));
  const std::string at = block.find("\"act.") != std::string::npos ? "/triggers/0/actions/0" : "/triggers/0/conditions/0";
  if (const size_t i = v.find(at); i != std::string::npos) v.erase(i, at.size());
  return v;
}

trig::Document documentOf(const std::string& json) {
  trig::Document d;
  trig::Problem why;
  CHECK(trig::read(json, d, why));
  return d;
}

struct Map {
  pf_map* m = nullptr;
  Map() {
    pf_status st = PF_OK;
    m = pf_map_create(64, 64, 0, &st);
  }
  explicit Map(const std::vector<uint8_t>& bytes) {
    pf_status st = PF_OK;
    m = pf_map_open(bytes.data(), bytes.size(), &st);
  }
  ~Map() { pf_map_free(m); }
  Map(const Map&) = delete;
  std::vector<uint8_t> save() const {
    size_t n = 0;
    pf_status st = PF_OK;
    uint8_t* p = pf_map_save(m, &n, &st);
    std::vector<uint8_t> out(p, p + n);
    pf_buffer_free(p);
    return out;
  }
  std::string triggers() const {
    size_t n = 0;
    uint8_t* p = pf_map_triggers(m, &n);
    std::string out(reinterpret_cast<const char*>(p ? p : reinterpret_cast<const uint8_t*>("")), n);
    pf_buffer_free(p);
    return out;
  }
  void set(const std::string& json) { pf_map_set_triggers(m, reinterpret_cast<const uint8_t*>(json.data()), json.size()); }
};

std::vector<std::string> tagsOf(const std::vector<uint8_t>& pud) {
  std::vector<std::string> out;
  for (size_t i = 0; i + 8 <= pud.size();) {
    out.emplace_back(pud.begin() + std::ptrdiff_t(i), pud.begin() + std::ptrdiff_t(i + 4));
    i += 8 + (size_t(pud[i + 4]) | size_t(pud[i + 5]) << 8 | size_t(pud[i + 6]) << 16 | size_t(pud[i + 7]) << 24);
  }
  return out;
}
size_t sectionAt(const std::vector<uint8_t>& pud, const std::string& tag) {
  for (size_t i = 0; i + 8 <= pud.size();) {
    if (std::string(pud.begin() + std::ptrdiff_t(i), pud.begin() + std::ptrdiff_t(i + 4)) == tag) return i;
    i += 8 + (size_t(pud[i + 4]) | size_t(pud[i + 5]) << 8 | size_t(pud[i + 6]) << 16 | size_t(pud[i + 7]) << 24);
  }
  return pud.size();
}

std::string refersTo(int unit) {
  return R"({"format":"war2-triggers","unitVars":[{"name":"placed","placed": )" + std::to_string(unit) +
         R"(}],"triggers":[{"name":"say \"placed\": 1","players":["P1"],"conditions":[],"actions":[]}]})";
}

const trig::Field* fieldNamed(const std::vector<trig::Field>& f, const std::wstring& label) {
  for (const trig::Field& x : f)
    if (x.label == label) return &x;
  return nullptr;
}
void choose(const trig::Document& d, Value& block, const std::wstring& label, const std::wstring& option) {
  const std::vector<trig::Field> rows = trig::fields(d, block);
  const trig::Field* f = fieldNamed(rows, label);
  CHECK(f != nullptr);
  if (!f) return;
  for (const trig::Option& o : f->options)
    if (o.name == option) return trig::applyField(d, block, *f, o.value);
  CHECK(!"the option exists");
}

}  // namespace

// ------------------------------------------------------------------ the section

TEST(pud_01_triggers_and_the_version_come_and_go_together) {
  Map map;
  CHECK_EQ(pf_map_triggers_state(map.m), int(PF_TRIGGERS_NONE));
  CHECK_EQ(pf_map_version(map.m), 0x13);
  const std::vector<uint8_t> plain = map.save();

  map.set(kExample);
  CHECK_EQ(pf_map_version(map.m), 0x14);
  const std::vector<uint8_t> with = map.save();
  const std::vector<std::string> tags = tagsOf(with);
  CHECK(std::find(tags.begin(), tags.end(), "UNIT") < std::find(tags.begin(), tags.end(), "TRIG"));
  CHECK_EQ(int(std::count(tags.begin(), tags.end(), std::string("TRIG"))), 1);
  // PUD-02: "W2TR", version 1, no flags, the length, the document.
  const size_t at = sectionAt(with, "TRIG") + 8;
  CHECK(std::memcmp(&with[at], "W2TR\x01\x00\x00\x00", 8) == 0);
  CHECK_EQ(int(with[at + 8] | with[at + 9] << 8), int(std::strlen(kExample)));

  Map again(with);
  CHECK_EQ(pf_map_triggers_state(again.m), int(PF_TRIGGERS_OK));
  CHECK_SAME(again.triggers(), std::string(kExample));
  CHECK(again.save() == with);

  again.set("");
  CHECK_EQ(pf_map_version(again.m), 0x13);
  CHECK(again.save() == plain);
}

TEST(pud_02_a_broken_section_is_told_apart_and_kept) {
  Map map;
  map.set(kExample);
  const std::vector<uint8_t> good = map.save();
  const size_t at = sectionAt(good, "TRIG") + 8, ver = sectionAt(good, "VER ") + 8;
  const auto state = [&](const std::function<void(std::vector<uint8_t>&)>& change) {
    std::vector<uint8_t> bytes = good;
    change(bytes);
    Map m(bytes);
    CHECK(m.save() == bytes);  // PUD-05: whatever it is, it is not ours to change
    return pf_map_triggers_state(m.m);
  };
  CHECK_EQ(state([&](auto& b) { b[at] = 'X'; }), int(PF_TRIGGERS_BAD_SECTION));
  CHECK_EQ(state([&](auto& b) { b[at + 6] = 1; }), int(PF_TRIGGERS_BAD_SECTION));
  CHECK_EQ(state([&](auto& b) { b[at + 8]++; }), int(PF_TRIGGERS_BAD_SECTION));
  CHECK_EQ(state([&](auto& b) { b.insert(b.end(), good.begin() + std::ptrdiff_t(at - 8), good.end()); }), int(PF_TRIGGERS_BAD_SECTION));
  CHECK_EQ(state([&](auto& b) { b.resize(at - 8); }), int(PF_TRIGGERS_BAD_SECTION));
  CHECK_EQ(state([&](auto& b) { b.resize(at - 8), b[ver] = 0x13; }), int(PF_TRIGGERS_NONE));
  CHECK_EQ(state([&](auto& b) { b[at + 4] = 2; }), int(PF_TRIGGERS_NEWER));
}

namespace {
// A map whose TRIG section holds `stream` with these flags (the section's own length kept right).
std::vector<uint8_t> withTrig(const std::vector<uint8_t>& stream, int flags) {
  Map map;
  map.set(kExample);
  std::vector<uint8_t> pud = map.save();
  const size_t at = sectionAt(pud, "TRIG");
  pud.resize(at);
  std::vector<uint8_t> s = {'W', '2', 'T', 'R', 1, 0, uint8_t(flags), 0};
  for (int i = 0; i < 4; ++i) s.push_back(uint8_t(stream.size() >> (8 * i)));
  s.insert(s.end(), stream.begin(), stream.end());
  const char tag[] = "TRIG";
  pud.insert(pud.end(), tag, tag + 4);
  for (int i = 0; i < 4; ++i) pud.push_back(uint8_t(s.size() >> (8 * i)));
  pud.insert(pud.end(), s.begin(), s.end());
  return pud;
}
std::vector<uint8_t> packed(const std::string& json) { return pf::zlib_compress(reinterpret_cast<const uint8_t*>(json.data()), json.size()); }
}  // namespace

TEST(pud_03_a_compressed_document_is_read_and_stays_compressed) {
  const std::vector<uint8_t> bytes = withTrig(packed(kExample), 1);
  Map map(bytes);
  CHECK_EQ(pf_map_triggers_state(map.m), int(PF_TRIGGERS_OK));
  CHECK_SAME(map.triggers(), std::string(kExample));
  CHECK(map.save() == bytes);  // (unchanged: its own stream, byte for byte)

  // A change is written compressed too.
  const std::string next = refersTo(0);
  map.set(next);
  const std::vector<uint8_t> saved = map.save();
  const size_t at = sectionAt(saved, "TRIG") + 8;
  CHECK_EQ(int(saved[at + 6]), 1);
  CHECK_SAME(Map(saved).triggers(), next);
  // A new map's document is plain.
  Map fresh;
  fresh.set(next);
  const std::vector<uint8_t> plain = fresh.save();
  CHECK_EQ(int(plain[sectionAt(plain, "TRIG") + 8 + 6]), 0);
}

TEST(pud_03_a_compressed_document_that_is_wrong_is_a_broken_section) {
  std::vector<uint8_t> z = packed(kExample);
  CHECK_EQ(pf_map_triggers_state(Map(withTrig(z, 2)).m), int(PF_TRIGGERS_BAD_SECTION));  // (an unknown flag)
  std::vector<uint8_t> sum = z;
  sum.back() ^= 1;
  CHECK_EQ(pf_map_triggers_state(Map(withTrig(sum, 1)).m), int(PF_TRIGGERS_BAD_SECTION));
  z.resize(z.size() / 2);
  CHECK_EQ(pf_map_triggers_state(Map(withTrig(z, 1)).m), int(PF_TRIGGERS_BAD_SECTION));
  CHECK_EQ(pf_map_triggers_state(Map(withTrig(std::vector<uint8_t>(kExample, kExample + 20), 1)).m), int(PF_TRIGGERS_BAD_SECTION));
  // A small stream that unpacks to more than any map has.
  CHECK_EQ(pf_map_triggers_state(Map(withTrig(packed(std::string((1u << 20) + 1, ' ')), 1)).m), int(PF_TRIGGERS_BAD_SECTION));
}

TEST(edt_04_a_placed_unit_is_followed_when_the_list_moves) {
  Map map;
  for (int i = 0; i < 4; ++i) pf_map_add_unit(map.m, 4 + i * 4, 8, 0, 0, 0);
  map.set(refersTo(2));
  CHECK_SAME(map.triggers(), refersTo(2));

  pf_map_remove_unit(map.m, 0);
  CHECK_SAME(map.triggers(), refersTo(1));
  // The trigger named like a key keeps its name, and the file has the number the list has.
  CHECK_SAME(Map(map.save()).triggers(), refersTo(1));

  // A unit that changes sides is a new record for the same unit.
  const int now = pf_map_convert_unit(map.m, 1, 1, 1, 0);
  CHECK_EQ(now, 2);
  CHECK_SAME(map.triggers(), refersTo(2));
  pf_map_add_unit(map.m, 30, 30, 0, 0, 0);
  CHECK_SAME(map.triggers(), refersTo(2));
}

TEST(edt_04_a_placed_unit_that_goes_is_an_error_until_undo) {
  Map map;
  for (int i = 0; i < 3; ++i) pf_map_add_unit(map.m, 4 + i * 4, 8, 0, 0, 0);
  map.set(refersTo(2));
  pf_map_checkpoint(map.m);
  pf_map_remove_unit(map.m, 2);
  // A unit placed after it takes its index, and is not it.
  pf_map_add_unit(map.m, 30, 30, 0, 0, 0);
  CHECK_SAME(map.triggers(), refersTo(trig::kGonePlaced));
  CHECK_SAME(verdict(map.triggers(), 3), std::string("bad_value /unitVars/0/placed"));
  pf_map_undo(map.m);
  CHECK_SAME(map.triggers(), refersTo(2));
  pf_map_redo(map.m);
  CHECK_SAME(map.triggers(), refersTo(trig::kGonePlaced));
}

TEST(undo_takes_the_triggers_with_the_rest_of_the_map) {
  Map map;
  pf_map_checkpoint(map.m);
  map.set(kExample);
  pf_map_undo(map.m);
  CHECK_EQ(pf_map_triggers_state(map.m), int(PF_TRIGGERS_NONE));
  CHECK_EQ(pf_map_version(map.m), 0x13);
  pf_map_redo(map.m);
  CHECK_SAME(map.triggers(), std::string(kExample));
}

// ------------------------------------------------------------------ the JSON

TEST(doc_01_the_json_is_strict) {
  const auto parses = [](const std::string& s) {
    Value v;
    return trig::parseJson(s, v);
  };
  for (const char* good : {"{}", " [1, -0, 1.5e3, \"a\\u00e5\\ud83d\\ude00\", true, null] ", "\"\xC3\xA5\""}) CHECK(parses(good));
  for (const char* bad : {"", "\xEF\xBB\xBF{}", "{\"a\":1,\"a\":2}", "[1,]", "{\"a\":1,}", "01", "+1", "1.", ".5", "NaN", "'a'", "\"\\ud800\"", "\"\\udc00\"",
                          "\"\t\"", "\"\xC0\x80\"", "\"\xED\xA0\x80\"", "{} x", "// a\n1", "\"a"})
    CHECK(!parses(bad));
  // The root is level 1, and 32 levels are the most.
  CHECK(parses(std::string(32, '[') + std::string(32, ']')));
  CHECK(!parses(std::string(33, '[') + std::string(33, ']')));
}

TEST(a_number_is_whole_only_as_digits) {
  Value v;
  trig::parseJson("[7,7.0,7e0,-3,99999999999999999999]", v);
  CHECK(v.items[0].integer() == std::optional<int64_t>(7));
  CHECK(!v.items[1].integer());
  CHECK(!v.items[2].integer());
  CHECK(v.items[3].integer() == std::optional<int64_t>(-3));
  CHECK(!v.items[4].integer());
}

TEST(doc_04_the_document_is_written_canonically) {
  CHECK_SAME(verdict(kExample), std::string("ok"));
  const std::string canonical = trig::write(documentOf(kExample));
  // The defaults go; nothing else moves in the example, whose keys are in order.
  std::string want = kExample;
  want.erase(want.find("\"cycleTicks\""), std::strlen("\"cycleTicks\":1,\"gameRules\":\"off\",\"requires\":[],"));
  CHECK_SAME(canonical, want);
  CHECK_SAME(trig::write(documentOf(canonical)), canonical);

  // Keys in any order, defaults and whitespace come out the same.
  const std::string loose = around(R"({ "location": 0, "unit": "any", "n": 1, "cmp": "atLeast", "player": "All", "type": "cond.command" })");
  CHECK(trig::write(documentOf(loose)).find(R"({"type":"cond.command","player":"All","cmp":"atLeast","n":1,"unit":"any"})") != std::string::npos);
  const std::string unit = around(R"({"type":"cond.unit.alive","unit":{"var":"Scout","player":"Current"},"alive":true})");
  CHECK(trig::write(documentOf(unit)).find(R"("unit":"Scout")") != std::string::npos);

  trig::Document d = documentOf(kExample);
  d.triggers[0].comment = "a\n\"b\" \\ \xC3\xA5";
  CHECK(trig::write(d).find("\"comment\":\"a\\u000a\\\"b\\\" \\\\ \xC3\xA5\"") != std::string::npos);
}

// ------------------------------------------------------------------ the checker

TEST(val_01_the_document_is_checked_with_the_engines_codes) {
  const auto with = [](const std::string& from, const std::string& to) {
    std::string s = kExample;
    const size_t at = s.find(from);
    CHECK(at != std::string::npos);
    return verdict(s.replace(at, from.size(), to));
  };
  CHECK_SAME(verdict("{"), std::string("not_json "));
  CHECK_SAME(verdict(std::string((1 << 20) + 1, ' ')), std::string("too_large "));
  CHECK_SAME(with("war2-triggers", "sc"), std::string("bad_value /format"));
  CHECK_SAME(with("\"cycleTicks\":1", "\"cycleTicks\":0"), std::string("bad_value /cycleTicks"));
  CHECK_SAME(with("\"cycleTicks\":1", "\"cycleTicks\":\"1\""), std::string("bad_type /cycleTicks"));
  CHECK_SAME(with("\"cycleTicks\":1", "\"speed\":1"), std::string("unknown_field /speed"));
  CHECK_SAME(with("\"requires\":[]", "\"requires\":[\"portraits\"]"), std::string("unsupported /requires/0"));
  CHECK_SAME(with("\"id\":2", "\"id\":1"), std::string("bad_value /locations/1/id"));
  CHECK_SAME(with("\"id\":2", "\"id\":256"), std::string("bad_value /locations/1/id"));
  CHECK_SAME(with("[40,8,46,14]", "[46,8,46,14]"), std::string("bad_value /locations/1/rect"));
  CHECK_SAME(with("[\"land\"]", "[]"), std::string("bad_value /locations/0/layers"));
  CHECK_SAME(with("\"name\":\"Hero\"", "\"name\":\"score\""), std::string("bad_value /unitVars/0/name"));
  CHECK_SAME(with("{\"name\":\"score\"", "{\"name\":\"1st\""), std::string("bad_value /vars/0/name"));
  CHECK_SAME(with("\"name\":\"Hero\",\"placed\"", "\"name\":\"Hero\",\"scope\":\"player\",\"placed\""), std::string("bad_value /unitVars/0/placed"));
  CHECK_SAME(with("\"players\":[\"P1\"]", "\"players\":[]"), std::string("bad_value /triggers/0/players"));
  CHECK_SAME(with("\"players\":[\"P1\"]", "\"players\":[\"P1\",\"P1\"]"), std::string("bad_value /triggers/0/players/1"));
  CHECK_SAME(with("\"players\":[\"P1\"],", ""), std::string("missing_field /triggers/0/players"));
  CHECK_SAME(with("cond.command", "cond.bring"), std::string("unknown_block /triggers/0/conditions/0/type"));
  CHECK_SAME(with("cond.command", "act.preserve"), std::string("unknown_block /triggers/0/conditions/0/type"));
  // The whole document is read before names are resolved, and the first failure in order is the one told.
  CHECK_SAME(with("\"id\":2", "\"id\":3"), std::string("unknown_name /triggers/0/actions/1/location"));
  CHECK_SAME(verdict(R"({"format":"war2-triggers","triggers":[]})"), std::string("bad_value /triggers"));
  CHECK_SAME(verdict(R"({"format":"war2-triggers"})"), std::string("missing_field /triggers"));
}

TEST(val_01_there_is_a_most_of_everything) {
  trig::Document d = documentOf(kExample);
  while (int(d.triggers[0].actions.size()) < trig::kMaxActions) d.triggers[0].actions.push_back(trig::makeBlock(d, "act.preserve"));
  CHECK(!trig::check(d));
  d.triggers[0].actions.push_back(trig::makeBlock(d, "act.preserve"));
  CHECK_SAME(verdict(trig::write(d)), std::string("too_many /triggers/0/actions"));
}

TEST(a_blocks_arguments_are_checked) {
  const auto is = [](const char* block, const char* want) {
    const std::string got = blockVerdict(block);
    if (got != want) std::fprintf(stderr, "    %s\n    got: %s\n", block, got.c_str());
    CHECK_SAME(got, std::string(want));
  };
  is(R"({"type":"cond.switch","switch":256,"set":false})", "ok");
  is(R"({"type":"cond.switch","switch":257,"set":false})", "bad_value /switch");
  is(R"({"type":"cond.switch","switch":1,"set":1})", "bad_type /set");
  is(R"({"type":"cond.elapsed","cmp":"atLeast","n":2147483648})", "bad_value /n");
  is(R"({"type":"cond.elapsed","cmp":"moreThan","n":1})", "bad_value /cmp");
  // VAR-03: a player for a variable that has one value each, and only for that.
  is(R"({"type":"cond.var","var":"wave","cmp":"exactly","n":1})", "ok");
  is(R"({"type":"cond.var","var":"wave","player":"P1","cmp":"exactly","n":1})", "unknown_field /player");
  is(R"({"type":"cond.var","var":"score","cmp":"exactly","n":1})", "missing_field /player");
  is(R"({"type":"cond.var","var":"score","player":"All","cmp":"exactly","n":1})", "bad_value /player");
  is(R"({"type":"act.var","var":"score","player":"All","mod":"multiply","n":2})", "ok");
  is(R"({"type":"act.var","var":"nope","mod":"set","n":2})", "unknown_name /var");
  // The range is the variable's own.
  is(R"({"type":"cond.var","var":"debt","cmp":"atMost","n":-5})", "ok");
  is(R"({"type":"cond.var","var":"wave","cmp":"atMost","n":-5})", "bad_value /n");
  is(R"({"type":"cond.var","var":"wave","cmp":"atMost","n":4294967295})", "ok");
  is(R"({"type":"cond.var","var":"debt","cmp":"atMost","n":4294967295})", "bad_value /n");
  // NUM-01: a variable in place of a number. PLY-02: not Neutral's.
  is(R"({"type":"cond.accumulate","player":"P1","cmp":"atLeast","n":{"var":"score","player":"P2"},"resource":"all"})", "ok");
  is(R"({"type":"cond.accumulate","player":"P1","cmp":"atLeast","n":{"var":"score","player":"Neutral"},"resource":"all"})", "bad_value /n/player");
  is(R"({"type":"cond.mem","value":"kills","player":"Neutral","cmp":"atLeast","n":1})", "bad_value /player");
  // VAR-02: multiply is a variable's alone. 9.4: what can be written.
  is(R"({"type":"act.resources","player":"P1","mod":"multiply","n":2,"resource":"gold"})", "bad_value /mod");
  is(R"({"type":"act.mem","value":"kills","player":"P1","mod":"set","n":2})", "bad_value /value");
  // An order's place or target.
  is(R"({"type":"act.order","units":{"var":"Hero"},"order":"stop"})", "ok");
  is(R"({"type":"act.order","units":{"var":"Hero"},"order":"stop","location":1})", "unknown_field /location");
  is(R"({"type":"act.order","units":{"var":"Hero"},"order":"attack","location":1})", "ok");
  is(R"({"type":"act.order","units":{"var":"Hero"},"order":"attack","target":"Scout"})", "ok");
  is(R"({"type":"act.order","units":{"var":"Hero"},"order":"attack"})", "missing_field /location");
  is(R"({"type":"act.order","units":{"var":"Hero"},"order":"attack","location":1,"target":"Scout"})", "unknown_field /location");
  is(R"({"type":"act.order","units":{"var":"Hero"},"order":"follow"})", "missing_field /target");
  is(R"({"type":"act.order","units":{"var":"Hero"},"order":"board","target":"Scout"})", "ok");
  is(R"({"type":"act.order","units":{"var":"Hero"},"order":"board"})", "missing_field /target");
  is(R"({"type":"act.order","units":{"var":"Hero"},"order":"unload"})", "ok");
  is(R"({"type":"act.order","units":{"var":"Hero"},"order":"unload","location":1})", "unknown_field /location");
  // A spell's.
  is(R"({"type":"act.cast","caster":"Hero","spell":"raiseDead"})", "ok");
  is(R"({"type":"act.cast","caster":"Hero","spell":"healing","target":{"var":"Scout","player":"P2"},"free":true})", "ok");
  is(R"({"type":"act.cast","caster":"Hero","spell":"healing","location":1})", "missing_field /target");
  is(R"({"type":"act.cast","caster":"Hero","spell":"blizzard","location":1})", "ok");
  is(R"({"type":"act.cast","caster":{"var":"Hero","player":"P2"},"spell":"raiseDead"})", "unknown_field /caster/player");
  // Selections and their filters.
  is(R"({"type":"act.kill","units":{"count":2,"unit":"men","player":"Foes","location":1,"where":[{"hp":"atMost","n":50,"percent":true},{"carrying":"gold"}]}})", "ok");
  is(R"({"type":"act.kill","units":{"unit":110,"player":"Foes"}})", "bad_value /units/unit");
  is(R"({"type":"act.kill","units":{"unit":"men","player":"Foes","where":[{"armor":1}]}})", "missing_field /units/where/0");
  is(R"({"type":"act.kill","units":{"unit":"men","player":"Foes","where":[{"hp":"atMost","n":5,"mana":"atMost"}]}})", "unknown_field /units/where/0/mana");
  is(R"({"type":"act.kill","units":{"player":"Foes"}})", "missing_field /units/unit");
  is(R"({"type":"act.create","count":0,"unit":0,"location":1,"player":"P1"})", "bad_value /count");
  is(R"({"type":"act.create","count":1,"unit":0,"location":1,"player":"Neutral"})", "bad_value /player");
  is(R"({"type":"act.location","location":0,"to":{"var":"Hero"}})", "bad_value /location");
  // A copied value's five sources.
  is(R"({"type":"act.var.copy","var":"wave","from":{"random":[1,6]}})", "ok");
  is(R"({"type":"act.var.copy","var":"wave","from":{"random":[6,1]}})", "bad_value /from/random");
  is(R"({"type":"act.var.copy","var":"wave","from":{"random":[-1,6]}})", "bad_value /from/random/0");
  is(R"({"type":"act.var.copy","var":"debt","from":{"random":[-1,6]}})", "ok");
  is(R"({"type":"act.var.copy","var":"wave","from":{"count":{"unit":"any","player":"All"}}})", "ok");
  is(R"({"type":"act.var.copy","var":"wave","from":{"unit":"Hero","field":"hp"}})", "ok");
  is(R"({"type":"act.var.copy","var":"wave","from":{"mem":"race","player":"P3"}})", "ok");
  is(R"({"type":"act.var.copy","var":"wave","from":{}})", "missing_field /from");
  is(R"({"type":"act.allow","player":"P1","what":"upgrade","id":33,"allow":false})", "ok");
  is(R"({"type":"act.allow","player":"P1","what":"upgrade","id":34,"allow":false})", "bad_value /id");  // a spell
  is(R"({"type":"act.allow","player":"P1","what":"upgrade","id":52,"allow":false})", "bad_value /id");
  is(R"({"type":"act.allow","player":"P1","what":"spell","id":"bloodlust","allow":false})", "ok");
  is(R"({"type":"act.allow","player":"P1","what":"unit","id":103,"allow":false})", "ok");  // the wall
  for (const char* id : {"57", "96", "98", "110"})  // a critter, a guard tower, a cannon tower, no unit
    is((std::string(R"({"type":"act.allow","player":"P1","what":"unit","id":)") + id + R"(,"allow":false})").c_str(), "bad_value /id");
  is(R"({"type":"act.nextScenario","map":"two.pud"})", "ok");
  is(R"({"type":"act.nextScenario","map":"..\\two.pud"})", "bad_value /map");
}

TEST(txt_01_placeholders_name_variables) {
  const auto says = [](const std::string& text) { return blockVerdict(R"({"type":"act.text","text":")" + text + "\"}"); };
  CHECK_SAME(says("{wave} {score} {score:P8} {{x}}"), std::string("ok"));
  CHECK_SAME(says("{nope}"), std::string("unknown_name /text"));
  CHECK_SAME(says("{score:P9}"), std::string("bad_value /text"));
  CHECK_SAME(says("{wave:P1}"), std::string("bad_value /text"));
  CHECK_SAME(says("{wave"), std::string("bad_value /text"));
  CHECK_SAME(says("wave}"), std::string("bad_value /text"));
  CHECK_SAME(says("\xC3\xA5"), std::string("bad_value /text"));
  CHECK_SAME(says(std::string(199, 'a')), std::string("ok"));
  CHECK_SAME(says(std::string(200, 'a')), std::string("bad_value /text"));
}

TEST(opt_01_a_feature_is_turned_on_before_its_blocks) {
  const char* timer = R"({"type":"cond.timer","cmp":"exactly","n":0})";
  CHECK_SAME(blockVerdict(timer), std::string("bad_value /type"));
  CHECK_SAME(blockVerdict(timer, "timer"), std::string("ok"));
}

// The blocks the engine added after draft 1 (w2r-triggers 0.8 to 0.14), as its own maps write them.
TEST(the_engines_later_blocks_are_read_as_it_reads_them) {
  const auto is = [](const std::string& block, const char* features, const std::string& want) { CHECK_SAME(blockVerdict(block, features), want); };
  is(R"({"type":"act.ping","player":"P1","location":1})", "cues", "ok");
  is(R"({"type":"act.center","player":"All","location":1})", "cues", "ok");
  is(R"({"type":"act.sound","player":"P2","sound":"alert"})", "cues", "ok");
  is(R"({"type":"act.sound","player":"P2","sound":""})", "cues", "bad_value /sound");
  is(R"({"type":"act.ping","player":"P1","location":1})", "timer", "bad_value /type");  // (its feature is off)
  is(R"({"type":"act.pause"})", "pause", "ok");
  is(R"({"type":"act.ai","player":"P2","script":"passive"})", "aiScripts", "ok");
  is(R"({"type":"act.ai","player":"P2","script":42})", "aiScripts", "ok");
  is(R"({"type":"act.ai","player":"P2","script":128})", "aiScripts", "bad_value /script");
  is(R"({"type":"act.ai","player":"P2","script":"rush"})", "aiScripts", "bad_value /script");
  is(R"({"type":"act.score","mod":"add","n":5})", "score", "ok");
  is(R"({"type":"act.score","player":"P3","mod":"multiply","n":5})", "score", "bad_value /mod");
  is(R"({"type":"cond.score","player":"P1","cmp":"atLeast","n":100})", "score", "ok");
  is(R"({"type":"cond.rank","of":"custom","rank":"most"})", "score", "ok");
  is(R"({"type":"cond.rank","of":"wood","rank":"most"})", "score", "bad_value /of");
  is(R"({"type":"cond.commandLeast","unit":"men"})", "commandMost", "ok");
  is(R"({"type":"cond.mem","value":"gold","cmp":"atLeast","n":1})", "", "ok");
  is(R"({"type":"act.mem","value":"lumber","mod":"set","n":0})", "", "ok");
  is(R"({"type":"act.var.copy","var":"wave","from":{"mem":"gold"}})", "", "ok");
  is(R"({"type":"act.cast","caster":"Hero","spell":"fireball","location":1})", "", "ok");
  is(R"({"type":"act.briefing","text":"Go","background":"orc","objectives":["Hold the gate","Score {wave}"]})", "", "ok");
  is(R"({"type":"act.briefing","text":"Go","background":"orc","objectives":["a","b","c","d","e","f","g","h","i"]})", "", "too_many /objectives");
  is(R"({"type":"act.briefing","text":"Go","background":"orc","objectives":[")" + std::string(121, 'a') + R"("]})", "", "bad_value /objectives/0");
}

TEST(a_briefing_keeps_its_objectives) {
  const std::string json = R"({"format":"war2-triggers","briefing":{"title":"Bob","text":"Run","background":"human","objectives":["Keep Bob alive","Kill the last wave"]},)"
                           R"("triggers":[{"players":["P1"],"conditions":[{"type":"cond.always"}],"actions":[{"type":"act.victory"}]}]})";
  CHECK(!trig::check(json));
  const trig::Document d = documentOf(json);
  CHECK_EQ(d.briefing->objectives.size(), size_t(2));
  CHECK_SAME(trig::write(d), json);
}

// w2r-triggers 0.14: objectives on the screen, and a briefing's music.
TEST(the_objectives_on_the_screen_and_a_briefings_music) {
  const auto is = [](const std::string& block, const char* features, const std::string& want) { CHECK_SAME(blockVerdict(block, features), want); };
  is(R"({"type":"act.objectives","objectives":["Hold the gate","Wave {wave}","Score {score:P1}"]})", "objectives", "ok");
  is(R"({"type":"act.objectives","objectives":[]})", "objectives", "ok");  // (it hides them)
  is(R"({"type":"act.objectives","objectives":["a"]})", "", "bad_value /type");
  is(R"({"type":"act.objectives"})", "objectives", "missing_field /objectives");
  is(R"({"type":"act.objectives","objectives":["a","b","c","d","e","f","g","h"]})", "objectives", "ok");  // (a briefing's limits)
  is(R"({"type":"act.objectives","objectives":["a","b","c","d","e","f","g","h","i"]})", "objectives", "too_many /objectives");
  is(R"({"type":"act.objectives","objectives":["a",""]})", "objectives", "bad_value /objectives/1");
  is(R"({"type":"act.objectives","objectives":[")" + std::string(120, 'a') + R"("]})", "objectives", "ok");
  is(R"({"type":"act.objectives","objectives":[")" + std::string(121, 'a') + R"("]})", "objectives", "bad_value /objectives/0");
  is(R"({"type":"act.objectives","objectives":["{nope}"]})", "objectives", "unknown_name /objectives/0");
  is(R"({"type":"act.objectives","objectives":["a"],"player":"P1"})", "objectives", "unknown_field /player");
  is(R"({"type":"act.briefing","text":"Go","background":"orc","music":"orc3"})", "music", "ok");
  is(R"({"type":"act.briefing","text":"Go","background":"orc","music":"orc3"})", "", "bad_value /music");
  is(R"({"type":"act.briefing","text":"Go","background":"orc","music":"orc7"})", "music", "bad_value /music");

  const std::string json =
      R"({"format":"war2-triggers","briefing":{"text":"Run","background":"orc","objectives":["Keep Bob alive"],"music":"disco"},)"
      R"("requires":["objectives","music"],"vars":[{"name":"wave"}],"triggers":[{"players":["P1"],"conditions":[{"type":"cond.always"}],"actions":[)"
      R"({"type":"act.objectives","objectives":["Survive wave {wave}","Keep {{Bob}} alive"]},{"type":"act.objectives","objectives":[]},)"
      R"({"type":"act.briefing","text":"Next","background":"human","music":"human_victory"}]}]})";
  CHECK(!trig::check(json));
  trig::Document d = documentOf(json);
  CHECK_SAME(d.briefing->music, std::string("disco"));
  CHECK_SAME(trig::write(d), json);
  // A song needs its feature, in the document's briefing too; what uses a feature keeps it on.
  CHECK_SAME(verdict(R"({"format":"war2-triggers","briefing":{"text":"Run","background":"orc","music":"disco"},)"
                     R"("triggers":[{"players":["P1"],"conditions":[{"type":"cond.always"}],"actions":[{"type":"act.victory"}]}]})"),
             std::string("bad_value /briefing/music"));
  CHECK_EQ(int(trig::usesOf(d, trig::NameKind::Feature, "music").size()), 2);
  CHECK_EQ(int(trig::usesOf(d, trig::NameKind::Feature, "objectives").size()), 2);
  CHECK_EQ(int(trig::usesOf(d, trig::NameKind::Variable, "wave").size()), 1);
  trig::rename(d, trig::NameKind::Variable, "wave", "round");
  CHECK_SAME(d.triggers[0].actions[0].get("objectives")->items[0].text, std::string("Survive wave {round}"));
  CHECK_EQ(int(trig::songs().size()), 20);
}

TEST(the_music_is_offered_with_its_feature_and_left_out_by_default) {
  trig::Document d = documentOf(around(""));
  const auto rowOf = [&](const Value& block, const char* path) -> const trig::Field* {
    static std::vector<trig::Field> f;
    f = trig::fields(d, block);
    for (const trig::Field& x : f)
      if (x.path == path) return &x;
    return nullptr;
  };
  Value b = trig::makeBlock(d, "act.briefing");
  CHECK(!rowOf(b, "music"));
  d.features.push_back("music");
  const trig::Field* music = rowOf(b, "music");
  CHECK(music && music->chosen == 0 && music->options.size() == 21);
  if (!music) return;
  const trig::Field row = *music;
  trig::applyField(d, b, row, row.options[3].value);
  CHECK_SAME(b.get("music")->text, std::string("human3"));
  trig::applyField(d, b, row, row.options[0].value);
  CHECK(!b.get("music"));

  d.features.push_back("objectives");
  Value o = trig::makeBlock(d, "act.objectives");
  CHECK(o.get("objectives") && o.get("objectives")->items.empty());
  const trig::Field* goals = rowOf(o, "objectives");
  CHECK(goals != nullptr);
  if (!goals) return;
  const trig::Field g = *goals;
  trig::applyField(d, o, g, Value::string("One\n\nTwo"));
  CHECK_EQ(int(o.get("objectives")->items.size()), 2);
  trig::applyField(d, o, g, Value::string(""));
  CHECK(o.get("objectives") && o.get("objectives")->items.empty());
}

TEST(edt_03_what_the_engine_takes_can_still_be_a_mistake) {
  trig::Document d = documentOf(kExample);
  CHECK(trig::warnings(d, 64, 64).empty());
  CHECK_EQ(int(trig::warnings(d, 32, 32).size()), 1);  // (the castle)
  d.triggers[0].conditions.clear();
  d.triggers[0].players = {"All"};
  d.triggers[0].actions = {trig::makeBlock(d, "act.wait"), trig::makeBlock(d, "act.text")};
  d.triggers[0].actions[1].set("text", Value::string(std::string(190, 'a') + "{score}"));
  const std::vector<trig::Warning> w = trig::warnings(d, 64, 64);
  CHECK_EQ(int(w.size()), 3);
  CHECK_SAME(w[0].at, std::string("/triggers/0"));
  CHECK_SAME(w[1].at, std::string("/triggers/0/actions/0"));
  CHECK_SAME(w[2].at, std::string("/triggers/0/actions/1"));
}

// ------------------------------------------------------------------ editing

TEST(every_new_block_is_one_the_engine_takes) {
  trig::Document d = documentOf(kExample);
  for (const trig::Feature& f : trig::features()) d.features.push_back(f.id);
  CHECK_EQ(int(trig::blocks().size()), 67);
  for (const trig::BlockInfo& b : trig::blocks()) {
    d.triggers[0].conditions.clear(), d.triggers[0].actions.clear();
    (b.action ? d.triggers[0].actions : d.triggers[0].conditions).push_back(trig::makeBlock(d, b.type));
    const auto p = trig::check(d);
    if (p) std::fprintf(stderr, "    %s: %s %s\n", b.type, trig::codeName(p->code), p->at.c_str());
    CHECK(!p);
    const std::wstring says = trig::sentenceText(d, trig::makeBlock(d, b.type));
    CHECK(!says.empty());
    CHECK(says.find_first_of(L"{}[]") == std::wstring::npos);
  }
}

TEST(every_option_of_every_row_gives_a_block_the_engine_takes) {
  trig::Document d = documentOf(around(""));
  for (const trig::Feature& f : trig::features()) d.features.push_back(f.id);
  for (const trig::BlockInfo& b : trig::blocks()) {
    const Value fresh = trig::makeBlock(d, b.type);
    const auto try_ = [&](const Value& from, const trig::Field& f, const Value& v) {
      Value block = from;
      trig::applyField(d, block, f, v);
      d.triggers[0].conditions.clear(), d.triggers[0].actions.clear();
      (b.action ? d.triggers[0].actions : d.triggers[0].conditions).push_back(block);
      const auto p = trig::check(d);
      if (p) std::fprintf(stderr, "    %s: %s %s  %s\n", b.type, trig::codeName(p->code), p->at.c_str(), trig::writeJson(block).c_str());
      CHECK(!p);
      return block;
    };
    for (const trig::Field& f : trig::fields(d, fresh))
      for (const trig::Option& o : f.options) {
        // One level further: the rows that the option brought.
        const Value next = try_(fresh, f, o.value);
        if (f.options.size() > 20) continue;
        for (const trig::Field& g : trig::fields(d, next)) {
          if (g.kind == trig::Field::Kind::Choice) CHECK(g.chosen >= 0 && g.chosen < int(g.options.size()));
          if (g.options.size() <= 20)
            for (const trig::Option& q : g.options) try_(next, g, q.value);
        }
      }
  }
}

TEST(a_block_reads_as_a_sentence) {
  const trig::Document d = documentOf(kExample);
  const trig::Trigger& t = d.triggers[0];
  CHECK_SAME(trig::sentenceText(d, t.conditions[0]), std::wstring(L"Player 1 controls at least 1 of Men at Gate"));
  CHECK_SAME(trig::sentenceText(d, t.actions[0]), std::wstring(L"Set Hero to the first of all Footman of Player 1 at Gate"));
  CHECK_SAME(trig::sentenceText(d, t.actions[1]), std::wstring(L"Order Hero to move at Castle"));
  CHECK_SAME(trig::sentenceText(d, t.actions[2]), std::wstring(L"score of Player 1: add 10"));
  CHECK_SAME(trig::sentenceText(d, t.actions[3]), std::wstring(L"Show \x201CThe gate is open. Score: {score:P1}\x201D in yellow"));
  const std::vector<trig::Part> parts = trig::sentence(d, t.conditions[0]);
  CHECK(parts[0].value && !parts[1].value && parts[2].value);
}

// A click on a value edits it: each value of each sentence, what its rows can bring too, has a row of its own path.
TEST(each_value_of_a_sentence_has_its_row) {
  const trig::Document d = documentOf(around(""));
  int seen = 0;
  const auto all = [&](const Value& block) {
    const std::vector<trig::Field> rows = trig::fields(d, block);
    for (const trig::Part& p : trig::sentence(d, block)) {
      if (!p.value) continue;
      ++seen;
      const bool has = std::any_of(rows.begin(), rows.end(), [&](const trig::Field& f) { return f.path == p.path; });
      if (!has) std::fprintf(stderr, "    \"%s\"  %s\n", p.path.c_str(), trig::writeJson(block).c_str());
      CHECK(has);
    }
  };
  for (const trig::BlockInfo& b : trig::blocks()) {
    const Value fresh = trig::makeBlock(d, b.type);
    all(fresh);
    for (const trig::Field& f : trig::fields(d, fresh))
      for (const trig::Option& o : f.options) {
        Value next = fresh;
        trig::applyField(d, next, f, o.value);
        all(next);
      }
  }
  CHECK(seen > 200);
}

TEST(another_type_keeps_what_both_have) {
  const trig::Document d = documentOf(around(""));
  Value b = trig::makeBlock(d, "act.kill");
  choose(d, b, L"Players", L"Player 3");
  b = trig::changeType(d, b, "act.remove");
  CHECK_SAME(b.get("type")->text, std::string("act.remove"));
  CHECK_SAME(b.get("units")->get("player")->text, std::string("P3"));
  // The score's player goes with a variable that has one value for all.
  for (const trig::BlockInfo& from : trig::blocks())
    for (const trig::BlockInfo& to : trig::blocks()) {
      if (from.action != to.action) continue;
      trig::Document e = d;
      e.features.clear();
      for (const trig::Feature& f : trig::features()) e.features.push_back(f.id);
      e.triggers.resize(1);
      e.triggers[0].players = {"All"};
      e.triggers[0].conditions = {trig::makeBlock(e, "cond.always")};
      e.triggers[0].actions.clear();
      (to.action ? e.triggers[0].actions : e.triggers[0].conditions).assign(1, trig::changeType(e, trig::makeBlock(e, from.type), to.type));
      const auto p = trig::check(e);
      if (p) std::fprintf(stderr, "    %s to %s: %s\n", from.type, to.type, trig::codeName(p->code));
      CHECK(!p);
    }
}

TEST(allow_offers_what_the_game_has_a_bit_for) {
  const trig::Document d = documentOf(around(""));
  Value b = trig::makeBlock(d, "act.allow");
  const auto ids = [&] {
    std::set<int64_t> out;
    for (const trig::Field& f : trig::fields(d, b))
      if (f.path == "id")
        for (const trig::Option& o : f.options) out.insert(o.value.integer().value_or(-1));
    return out;
  };
  const std::set<int64_t> units = ids();
  CHECK_EQ(int(units.size()), 62);  // 31 bits, two races
  CHECK(units.count(103) && units.count(104) && !units.count(57) && !units.count(96));
  choose(d, b, L"Kind", L"Upgrade");
  const std::set<int64_t> upgrades = ids();
  CHECK_EQ(int(upgrades.size()), 34);
  CHECK(!upgrades.empty() && *upgrades.begin() == 0 && *upgrades.rbegin() == 33);
}

TEST(a_changed_row_puts_right_what_hangs_on_it) {
  const trig::Document d = documentOf(around(""));
  Value b = trig::makeBlock(d, "act.order");
  choose(d, b, L"Order", L"stop");
  CHECK(!b.get("location"));
  choose(d, b, L"Order", L"attack");
  CHECK(b.get("location") && !b.get("target"));
  choose(d, b, L"Attack", L"A unit");
  CHECK(!b.get("location") && b.get("target"));
  b = trig::makeBlock(d, "act.cast");
  choose(d, b, L"Spell", L"Healing");
  CHECK(b.get("target") && !b.get("location"));

  // One value each needs a player, and one for all has none.
  b = trig::makeBlock(d, "cond.var");
  CHECK(b.get("player") != nullptr);
  choose(d, b, L"Variable", L"wave");
  CHECK(!b.get("player"));
  choose(d, b, L"Amount", L"Variable score");
  CHECK_SAME(trig::writeJson(*b.get("n")), std::string(R"({"var":"score","player":"Current"})"));

  b = trig::makeBlock(d, "act.kill");
  choose(d, b, L"Filter", L"Hit points");
  CHECK_EQ(int(b.get("units")->get("where")->items.size()), 1);
  choose(d, b, L"Filter", L"None");
  CHECK(!b.get("units")->get("where"));
  b = trig::makeBlock(d, "cond.unit.alive");
  choose(d, b, L"Unit variable", L"Scout");
  choose(d, b, L"Player", L"Player 2");
  CHECK_SAME(trig::writeJson(*b.get("unit")), std::string(R"({"var":"Scout","player":"P2"})"));
  choose(d, b, L"Player", L"Current player");
  CHECK_SAME(trig::writeJson(*b.get("unit")), std::string("\"Scout\""));
}

TEST(a_name_is_found_and_changed_wherever_it_is_used) {
  trig::Document d = documentOf(kExample);
  CHECK_EQ(int(trig::usesOf(d, trig::NameKind::Variable, "score").size()), 2);
  CHECK_EQ(int(trig::usesOf(d, trig::NameKind::UnitVariable, "Hero").size()), 2);
  CHECK_EQ(int(trig::usesOf(d, trig::NameKind::Location, "1").size()), 2);
  CHECK_EQ(int(trig::usesOf(d, trig::NameKind::Switch, "1").size()), 0);
  trig::rename(d, trig::NameKind::Variable, "score", "points");
  trig::rename(d, trig::NameKind::UnitVariable, "Hero", "Leader");
  CHECK(!trig::check(d));
  CHECK(trig::write(d).find("score") == std::string::npos);
  CHECK(trig::write(d).find("{points:P1}") != std::string::npos);

  // A variable that stops having one value each takes its players out of the blocks.
  d.vars[0].perPlayer = false;
  trig::repairAll(d);
  CHECK(!d.triggers[0].actions[2].get("player"));
}

TEST(a_location_moves_with_the_ground_when_the_map_is_resized) {
  Map map;
  map.set(kExample);
  pf_status st = PF_OK;
  CHECK(pf_map_resize(map.m, 32, 32, -8, -8, &st) >= 0);
  trig::mapResized(map.m, -8, -8);
  const trig::Document d = documentOf(map.triggers());
  CHECK(d.locations[0].left == 2 && d.locations[0].top == 12 && d.locations[0].right == 6 && d.locations[0].bottom == 16);
  // The castle is off the map: a tile at the edge keeps it for the action that names it.
  CHECK(d.locations[1].left == 31 && d.locations[1].right == 32 && d.locations[1].top == 0 && d.locations[1].bottom == 6);
}

TEST(a_document_with_a_refused_block_still_opens_to_be_put_right) {
  trig::Document d = documentOf(around(R"({"type":"act.later","x":1})"));
  CHECK_SAME(verdict(trig::write(d)), std::string("unknown_block /triggers/0/actions/0/type"));
  CHECK(trig::write(d).find(R"({"type":"act.later","x":1})") != std::string::npos);
  trig::Problem why;
  CHECK(!trig::read(R"({"format":"war2-triggers","speed":1,"triggers":[]})", d, why));
  CHECK_SAME(why.at, std::string("/speed"));
  const trig::Place p = trig::placeOf("/triggers/12/actions/3/units");
  CHECK(p.trigger == 12 && p.action && p.index == 3);
  CHECK_EQ(trig::placeOf("/vars/0").trigger, -1);
}

// ------------------------------------------------------------------ locations on the map

namespace {
trig::Document twoLocations() {
  trig::Document d;
  d.locations = {{1, "Base", 10, 10, 30, 30}, {2, "Gate", 12, 14, 16, 17}};
  return d;
}
}  // namespace

TEST(a_press_takes_the_smallest_location_or_its_edge) {
  using G = trig::LocationGrip;
  const trig::Document d = twoLocations();
  CHECK_EQ(trig::locationAt(d, 13, 15), 2);
  CHECK_EQ(trig::locationAt(d, 16, 15), 1);  // (right and bottom are past the last tile)
  CHECK_EQ(trig::locationAt(d, 5, 5), 0);
  const trig::Location& base = d.locations[0];
  CHECK(trig::gripAt(base, 10.2, 20, 0.5) == G::Left);
  CHECK(trig::gripAt(base, 29.8, 30.3, 0.5) == G::BottomRight);
  CHECK(trig::gripAt(base, 20, 9.7, 0.5) == G::Top);
  CHECK(trig::gripAt(base, 20, 20, 0.5) == G::None);
  CHECK(trig::gripAt(base, 9, 20, 0.5) == G::None);
  // Seen from far, the reach is more than the location: its middle still moves it.
  CHECK(trig::gripAt(d.locations[1], 14, 15.5, 3) == G::None);
}

TEST(a_location_resizes_to_a_tile_and_to_the_maps_edge) {
  using G = trig::LocationGrip;
  const trig::Location l{1, "Gate", 12, 14, 16, 17};
  const trig::LocationRoom room{64, 64};
  trig::Location r = trig::resized(l, G::Left, 40, 0, room);
  CHECK_EQ(r.left, 15);
  CHECK_EQ(r.right, 16);
  CHECK_EQ(r.top, 14);
  r = trig::resized(l, G::BottomRight, 900, 900, room);
  CHECK_EQ(r.right, 64);
  CHECK_EQ(r.bottom, 64);
  CHECK_EQ(r.left, 12);
  r = trig::resized(l, G::TopLeft, -5, -5, room);
  CHECK_EQ(r.left, 0);
  CHECK_EQ(r.top, 0);
}

TEST(locations_move_as_one_and_stop_at_the_edge) {
  trig::Document d = twoLocations();
  CHECK(trig::moveLocations(d, {1, 2}, -50, 5, {64, 64}));
  CHECK_EQ(d.locations[0].left, 0);
  CHECK_EQ(d.locations[1].left, 2);
  CHECK_EQ(d.locations[1].top, 19);
  CHECK(!trig::moveLocations(d, {1, 2}, -1, 0, {64, 64}));
  CHECK(!trig::moveLocations(d, {}, 1, 1, {64, 64}));
  CHECK(trig::locationsIn(d, 0, 0, 1, 64) == std::set<int>{1});
  CHECK(trig::locationsIn(d, 0, 0, 2, 64) == (std::set<int>{1, 2}));
}

TEST(a_copied_location_is_whole_and_has_its_own_name) {
  trig::Document d = twoLocations();
  d.locations[1].layers = trig::kAir;
  const std::set<int> made = trig::addCopies(d, {d.locations[1]}, 1, 1, {64, 64});
  CHECK(made == std::set<int>{3});
  CHECK_SAME(d.location(3)->name, std::string("Gate copy"));
  CHECK_EQ(d.location(3)->left, 13);
  CHECK_EQ(d.location(3)->layers, unsigned(trig::kAir));
  CHECK_SAME(trig::copyName(d, "Gate"), std::string("Gate copy 2"));
  // A name of 64 bytes whose cut would fall in the middle of a letter.
  const std::string full = trig::copyName(d, std::string(58, 'a') + "\xC3\xA9\xC3\xA9\xC3\xA9");
  CHECK_SAME(full, std::string(58, 'a') + " copy");
  // From a bigger map.
  CHECK(trig::addCopies(d, {{9, "Far", 100, 100, 120, 120}}, 0, 0, {32, 32}) == std::set<int>{4});
  CHECK_EQ(d.location(4)->right, 32);
  // No room for both: none.
  while (d.locations.size() < size_t(trig::kMaxLocations) - 1) trig::addCopies(d, {d.locations[0]}, 0, 0, {64, 64});
  const size_t before = d.locations.size();
  CHECK(trig::addCopies(d, {d.locations[0], d.locations[1]}, 0, 0, {64, 64}).empty());
  CHECK_EQ(d.locations.size(), before);
}

TEST(a_location_that_a_trigger_uses_is_not_deleted) {
  trig::Document d = twoLocations();
  trig::Trigger t;
  t.players = {"All"};
  t.conditions = {trig::makeBlock(d, "cond.always")};
  Value order = trig::makeBlock(d, "act.order");
  order.set("order", Value::string("move"));  // (a stop has no location)
  order.set("location", Value::number(2));
  t.actions.push_back(order);
  d.triggers.push_back(t);
  CHECK(trig::deleteLocations(d, {1, 2}) == std::set<int>{2});
  CHECK_EQ(d.locations.size(), size_t(1));
}

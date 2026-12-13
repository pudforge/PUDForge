// The command table's window-free rules: a gray command's reason (StarDraft's UX-41, SHL-22) and the default two-key
// shortcuts every menu command with no key gets (SHL-32), with no key that means two things.

#include "harness.hpp"

#include <set>

#include "../PUDForgeEditor/commands.h"

TEST_GROUP("commands")

#define CHECK_SAME(a, b) CHECK((a) == (b))

namespace {

pfe::Command cmd(const std::string& id, const std::string& label, const std::string& menu, bool can = true) {
  pfe::Command c;
  c.id = id;
  c.label = label;
  c.menu = menu;
  c.run = [] {};
  c.enabled = [can] { return can; };
  return c;
}

// A table shaped as the program's: a few keyed commands, many with no key, a submenu, one in no menu.
struct Table {
  pfe::Commands commands;
  std::vector<pfe::KeyCommand> keys;
  void add(pfe::Command c, std::vector<std::string> defaults = {}, pfe::KeyScope scope = pfe::KeyScope::Everywhere) {
    pfe::KeyCommand k;
    k.id = c.id;
    k.scope = scope;
    for (const auto& t : defaults)
      if (auto s = pfe::parseKeys(t)) k.defaults.push_back(*s);
    keys.push_back(k);
    commands.add(std::move(c));
  }
};

const std::vector<pfe::ChordFirst> kFirsts = {{"View", "Ctrl+K"},       {"File", "Ctrl+Shift+K"}, {"Tools", "Ctrl+Shift+K"},
                                              {"Help", "Ctrl+Shift+K"}, {"Edit", "Ctrl+Shift+L"}, {"Select", "Ctrl+Shift+L"},
                                              {"Map", "Ctrl+Shift+J"},  {"Units", "Ctrl+Shift+J"}};

}  // namespace

TEST(a_gray_command_gives_its_reason_and_a_runnable_one_none) {
  pfe::Command c = cmd("edit.cut", "Cu&t", "Edit", false);
  c.whyNot = [] { return std::string("Select units first"); };
  CHECK(!c.canRun());
  CHECK_SAME(c.reason(), std::string("Select units first"));
  c.enabled = [] { return true; };
  CHECK(c.reason().empty());
  pfe::Command none = cmd("edit.copy", "&Copy", "Edit", false);
  CHECK(none.reason().empty());
}

TEST(every_menu_command_with_no_key_gets_a_two_key_shortcut_with_no_clash) {
  Table t;
  t.add(cmd("file.new", "&New Map", "File"), {"Ctrl+N"});
  t.add(cmd("file.archive", "Open from an &Archive...", "File"));
  t.add(cmd("file.exit", "E&xit", "File"), {"Alt+F4"});
  t.add(cmd("view.grid", "Tile &Grid", "View"), {"G"}, pfe::KeyScope::Map);
  t.add(cmd("view.special", "Mark &Resources and Start Locations", "View"));
  t.add(cmd("view.water", "Animate the &Water", "View"));
  t.add(cmd("view.history", "Show the Undo &History", "View/&Panels"));
  t.add(cmd("tool.rect", "Select tiles", ""));  // in no menu: no key
  t.add(cmd("help.about", "&About PUDForge...", "Help"));
  t.add(cmd("tools.data", "Select Warcraft II &Data...", "Tools"));
  t.add(cmd("odd.one", "&Odd", "Window"));  // a menu with no first key: none
  // More Edit commands than one first key has second keys: the rest go to the next first keys.
  for (int i = 0; i < 50; ++i) t.add(cmd("edit.assign." + std::to_string(i), "Player &" + std::to_string(i % 10), "Edit/&Assign to Player"));
  // A first key that is a single key of some command is never a first key.
  t.add(cmd("edit.mirrorClip", "&Mirror", "Edit"), {"Ctrl+Shift+J"});

  pfe::addChordDefaults(t.keys, t.commands, kFirsts);
  pfe::Keymap km;
  km.setCommands(t.keys);

  auto keysOf = [&](const std::string& id) { return km.keys(id); };
  CHECK_SAME(pfe::keysText(keysOf("file.archive").at(0)), std::string("Ctrl+Shift+K, A"));
  CHECK_SAME(pfe::keysText(keysOf("view.special").at(0)), std::string("Ctrl+K, R"));
  CHECK_SAME(pfe::keysText(keysOf("view.water").at(0)), std::string("Ctrl+K, W"));
  CHECK_SAME(pfe::keysText(keysOf("view.history").at(0)), std::string("Ctrl+K, H"));
  CHECK_SAME(pfe::keysText(keysOf("help.about").at(0)), std::string("Ctrl+Shift+K, P"));  // (A is the archive's)
  CHECK(keysOf("tool.rect").empty());
  CHECK(keysOf("odd.one").empty());
  CHECK_SAME(pfe::keysText(keysOf("file.new").at(0)), std::string("Ctrl+N"));  // its own key stays its only one
  CHECK_SAME(keysOf("file.new").size(), size_t(1));

  std::set<std::string> seen;
  for (const pfe::KeyCommand& k : km.commands()) {
    const pfe::Command* c = t.commands.find(k.id);
    if (!c->menu.empty() && c->menu.substr(0, c->menu.find('/')) != "Window") CHECK(!km.keys(k.id).empty());
    for (const pfe::KeySeq& s : km.keys(k.id)) {
      // No key means two things: not the same keys twice, not a single key that starts a two-key one.
      CHECK(km.clashes(s, k.scope, k.id).empty());
      CHECK(seen.insert(pfe::keysText(s)).second);
      if (s.second) {
        CHECK(!(s.first == *pfe::parseShortcut("Ctrl+Shift+J")));
        CHECK(!s.second->ctrl && !s.second->shift && !s.second->alt);
      }
    }
  }
  // The keys a user sees are the ones that run: the second key finds its command.
  const auto k = keysOf("view.water").at(0);
  CHECK(km.isPrefix(k.first));
  CHECK_SAME(km.second(k.first, *k.second).size(), size_t(1));
}

TEST(the_same_table_gives_the_same_keys) {
  auto make = [] {
    Table t;
    t.add(cmd("a", "&Alpha", "View"));
    t.add(cmd("b", "&Again", "View"));
    t.add(cmd("c", "&Zeta", "Tools"));
    pfe::addChordDefaults(t.keys, t.commands, kFirsts);
    std::vector<std::string> out;
    for (const auto& k : t.keys) out.push_back(pfe::keysText(k.defaults.at(0)));
    return out;
  };
  const auto a = make();
  CHECK(a == make());
  CHECK_SAME(a[0], std::string("Ctrl+K, A"));
  CHECK_SAME(a[1], std::string("Ctrl+K, G"));  // (A taken: the label's next letter)
  CHECK_SAME(a[2], std::string("Ctrl+Shift+K, Z"));
}

TEST(the_list_picker_matches_every_typed_word_in_any_order_and_case) {
  CHECK(pfe::matchesWords(L"Coast_Bay_Left", L""));
  CHECK(pfe::matchesWords(L"Coast_Bay_Left", L"  "));
  CHECK(pfe::matchesWords(L"Coast_Bay_Left", L"left coast"));
  CHECK(pfe::matchesWords(L"Coast_Bay_Left", L"BAY"));
  CHECK(!pfe::matchesWords(L"Coast_Bay_Left", L"bay right"));
  CHECK(!pfe::matchesWords(L"", L"a"));
}

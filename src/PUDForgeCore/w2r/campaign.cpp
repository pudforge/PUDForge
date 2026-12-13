// The four campaigns: where each mission's map, briefing text and speech
// are, how its acts fall, and the pictures that belong to it.
//
// The campaigns name their files a little differently each — the expansion
// drops the underscore from its speech and prefixes its maps with 2X — which
// is exactly what nobody should have to work out to replace a mission.

#include <cstdio>

#include "w2r_art.hpp"

namespace pf {
namespace w2r {

const std::vector<Campaign>& campaigns() {
  // exe_slot_base: where mission 1 sits in the executable's 52-slot table,
  // which interleaves the races (Human01, Orc01, Human02, ...).
  static const std::vector<Campaign> kAll = {
      {"human", "Human", "Tides of Darkness", "human", 14, 2, 0},
      {"orc", "Orc", "Tides of Darkness", "orc", 14, 2, 1},
      {"xhuman", "Human", "Beyond the Dark Portal", "xhuman", 12, 3, 28},
      {"xorc", "Orc", "Beyond the Dark Portal", "xorc", 12, 3, 29},
  };
  return kAll;
}

const Campaign* find_campaign(const std::string& id) {
  for (const Campaign& c : campaigns()) {
    if (id == c.id) return &c;
  }
  return nullptr;
}

std::string mission_map_path(const Campaign& c, int mission) {
  char buf[64];
  const std::string id = c.id;
  if (id == "human") std::snprintf(buf, sizeof buf, "Campaign/Human/HUMAN%02d.PUD", mission);
  else if (id == "orc") std::snprintf(buf, sizeof buf, "Campaign/Orc/ORC%02d.PUD", mission);
  else if (id == "xhuman") std::snprintf(buf, sizeof buf, "Campaign/XHuman/2XHUM%02d.PUD", mission);
  else std::snprintf(buf, sizeof buf, "Campaign/XOrc/2XORC%02d.PUD", mission);
  return buf;
}

std::string mission_speech_path(const Campaign& c, int mission, int page) {
  char buf[64];
  const std::string id = c.id;
  if (id == "human") std::snprintf(buf, sizeof buf, "Speech/Hum_%d_%d.wav", mission, page);
  else if (id == "orc") std::snprintf(buf, sizeof buf, "Speech/Orc_%d_%d.wav", mission, page);
  else if (id == "xhuman") std::snprintf(buf, sizeof buf, "Speech/War2x/Hum%d_%d.wav", mission, page);
  else std::snprintf(buf, sizeof buf, "Speech/War2x/Orc%d_%d.wav", mission, page);
  return buf;
}

std::string mission_page_key(const Campaign& c, int mission, int page) {
  return std::string(c.key_prefix) + "_" + std::to_string(mission) + "_" + std::to_string(page);
}

int mission_exe_slot(const Campaign& c, int mission) { return c.exe_slot_base + (mission - 1) * 2; }

std::string mission_name_key(const Campaign& c, int mission) {
  return std::string(c.key_prefix) + "_" + std::to_string(mission) + "_name";
}

std::string mission_objectives_key(const Campaign& c, int mission) {
  return std::string(c.key_prefix) + "_" + std::to_string(mission) + "_objectives";
}

// The one-paragraph recap on the mission list, not in the briefing.
std::string mission_summary_key(const Campaign& c, int mission) {
  return std::string(c.key_prefix) + "_" + std::to_string(mission) + "_summary";
}

// Which pages exist is read from the language file, not assumed: Human 6 has
// one page where Human 5 has two, and an empty second page invites text the
// game will never show.
std::vector<int> mission_pages(const Campaign& c, int mission, HasKey has, void* context) {
  std::vector<int> pages;
  for (int page = 1; page <= c.max_pages; page++) {
    if (has && !has(mission_page_key(c, mission, page).c_str(), context)) continue;
    pages.push_back(page);
  }
  return pages;
}

// Kept beside each other so anything that needs to know what a mission is
// made of asks here rather than keeping its own list that quietly drifts.
std::vector<std::string> mission_files(const Campaign& c, int mission, HasKey has, void* context) {
  std::vector<std::string> out = {mission_map_path(c, mission)};
  for (int page : mission_pages(c, mission, has, context)) {
    out.push_back(mission_speech_path(c, mission, page));
  }
  return out;
}

std::vector<std::string> mission_text_keys(const Campaign& c, int mission, HasKey has,
                                           void* context) {
  std::vector<std::string> out = {mission_name_key(c, mission), mission_objectives_key(c, mission),
                                  mission_summary_key(c, mission)};
  for (int page : mission_pages(c, mission, has, context)) {
    out.push_back(mission_page_key(c, mission, page));
  }
  return out;
}

// Built at 0x52ab81: prefix + "_finale_" + a page counting from one, walking
// up until a key is missing.
std::string epilogue_key(const Campaign& c, int page) {
  return std::string(c.key_prefix) + "_finale_" + std::to_string(page);
}

// Two schemes rather than one with a parameter: Tides of Darkness has one
// unnumbered recording per race, the expansion numbers them from one. The
// page and recording counts agree one to one.
std::string epilogue_speech_path(const Campaign& c, int page) {
  const std::string prefix = c.key_prefix;
  const bool orc = prefix.size() >= 3 && prefix.compare(prefix.size() - 3, 3, "orc") == 0;
  const std::string race = orc ? "Orc" : "Hum";
  if (!prefix.empty() && prefix[0] == 'x') {
    return "Speech/War2x/" + race + "vict" + std::to_string(page) + ".wav";
  }
  return "Speech/" + race + "vict.wav";
}

int epilogue_pages(const Campaign& c, HasKey has, void* context) {
  // Nothing in the game reads more than three, and an unbounded walk over a
  // file a mod can write is not one to leave open.
  constexpr int kMaxEpiloguePages = 8;
  if (!has) return 0;
  int pages = 0;
  for (int page = 1; page <= kMaxEpiloguePages; page++) {
    if (!has(epilogue_key(c, page).c_str(), context)) break;
    pages = page;
  }
  return pages;
}

// ------------------------------------------------------------------ acts

namespace {

// The table at 0x8caec0, which the act screen (0x5470a0) indexes by
// expansion + race * 2. Its four rows are two pairs: human and orc split a
// release's acts alike. The split is uneven — Tides gives act 1 four
// missions and act 2 three — which is why it is read, not guessed.
const int kTidesActs[kCampaignMissions] = {1, 1, 1, 1, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4};
const int kPortalActs[kCampaignMissions] = {1, 1, 1, 2, 2, 2, 3, 3, 3, 4, 4, 4, 4, 4};

const int* act_table(const std::string& campaign) {
  return !campaign.empty() && campaign[0] == 'x' ? kPortalActs : kTidesActs;
}

}  // namespace

int act_of(const std::string& campaign, int mission) {
  return mission >= 1 && mission <= kCampaignMissions ? act_table(campaign)[mission - 1] : 0;
}

std::vector<int> missions_in_act(const std::string& campaign, int act) {
  std::vector<int> out;
  for (int m = 1; m <= kCampaignMissions; m++) {
    if (act_table(campaign)[m - 1] == act) out.push_back(m);
  }
  return out;
}

std::string act_range(const std::string& campaign, int act) {
  const std::vector<int> m = missions_in_act(campaign, act);
  if (m.empty()) return "no missions";
  if (m.size() == 1) return "mission " + std::to_string(m[0]);
  return "missions " + std::to_string(m.front()) + " to " + std::to_string(m.back());
}

// Note the underscore the frame names do not have: the map is human_act1 and
// its title human_act_1.
std::string act_title_key(const std::string& campaign, int act) {
  return campaign + "_act_" + std::to_string(act);
}

// -------------------------------------------------------------- pictures

namespace {

// Not what the numbering suggests. sketch_human1 is Lothar over fallen orcs
// (Tides) and sketch_human2 Khadgar casting (the expansion), but the orc pair
// runs the other way: sketch_orc1 is an orc enthroned (the expansion). Found
// by looking at the eight frames after the numbering alone got it backwards;
// nothing in the executable names a campaign beside a frame.
const char* sketch_stem(const std::string& campaign) {
  if (campaign == "human") return "sketch_human1";
  if (campaign == "xhuman") return "sketch_human2";
  if (campaign == "orc") return "sketch_orc2";
  if (campaign == "xorc") return "sketch_orc1";
  return nullptr;
}

// Loose 3840x2160 RGB files, on a naming scheme of their own.
const char* background_stem(const std::string& campaign) {
  if (campaign == "human") return "umaact";
  if (campaign == "orc") return "orcact";
  if (campaign == "xhuman") return "2xhact";
  if (campaign == "xorc") return "2xoact";
  return nullptr;
}

}  // namespace

bool sketch_picture(const std::string& campaign, Picture& out) {
  const char* stem = sketch_stem(campaign);
  if (!stem) return false;
  out = {"Campaign picture", kSketchImage, stem, kSketchAtlas};
  return true;
}

// A different drawing, not a tint, so replacing one and not the other shows.
bool sketch_hovered_picture(const std::string& campaign, Picture& out) {
  const char* stem = sketch_stem(campaign);
  if (!stem) return false;
  out = {"Campaign picture (pointed at)", kSketchImage, std::string(stem) + "_hovered",
         kSketchAtlas};
  return true;
}

bool act_picture(const std::string& campaign, int act, Picture& out) {
  if (act < 1 || act > kActs) return false;
  out = {"Campaign mission list card", kMapsImage, campaign + "_act" + std::to_string(act),
         kMapsAtlas};
  return true;
}

bool act_background_picture(const std::string& campaign, int act, Picture& out) {
  const char* stem = background_stem(campaign);
  if (act < 1 || act > kActs || !stem) return false;
  out = {"Act title card", "Backgrounds/" + std::string(stem) + std::to_string(act) + ".png", "",
         ""};
  return true;
}

// Only eight ship, per race and act, so the two campaigns of a race share
// them: the human act 1 splash is Tides' and the expansion's alike.
bool briefing_picture(const std::string& campaign, int act, Picture& out) {
  if (act < 1 || act > kActs) return false;
  std::string race;
  if (campaign == "human" || campaign == "xhuman") race = "human";
  else if (campaign == "orc" || campaign == "xorc") race = "orc";
  else return false;
  char buf[64];
  std::snprintf(buf, sizeof buf, "Backgrounds/splash_briefing_%s%02d.png", race.c_str(), act);
  out = {"Briefing splash", buf, "", ""};
  return true;
}

std::vector<Picture> campaign_pictures(const std::string& campaign) {
  std::vector<Picture> all;
  Picture p;
  if (sketch_picture(campaign, p)) all.push_back(p);
  if (sketch_hovered_picture(campaign, p)) all.push_back(p);
  for (int act = 1; act <= kActs; act++) {
    if (act_picture(campaign, act, p)) all.push_back(p);
    if (act_background_picture(campaign, act, p)) all.push_back(p);
    if (briefing_picture(campaign, act, p)) all.push_back(p);
  }
  return all;
}

}  // namespace w2r
}  // namespace pf

// The movies, cues and music the game plays, the pictures it shows outside
// any campaign, and which file answers a sound name.

#include <algorithm>
#include <cctype>
#include <map>

#include "w2r_art.hpp"

namespace pf {
namespace w2r {

namespace {

std::string lower(std::string s) {
  for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

bool ends_with(const std::string& s, const std::string& tail) {
  return s.size() >= tail.size() && s.compare(s.size() - tail.size(), tail.size(), tail) == 0;
}

std::string race_of(const std::string& campaign) {
  return ends_with(campaign, "orc") ? "orc" : "human";
}

bool expansion(const std::string& campaign) { return !campaign.empty() && campaign[0] == 'x'; }

MediaFile video(const std::string& path) { return {"Movie", path}; }
MediaFile audio(const std::string& path) { return {"Sound", path}; }

}  // namespace

bool MediaFile::audio() const { return ends_with(lower(path), ".wav"); }

// The act screen (0x524760) holds its card in a loop (0x4f8820) while any of
// the eight audio channels is busy, so the card is not on a timer: it stays
// exactly as long as this plays. A shorter Sfx/Hact.wav makes every human act
// card flick past, and nothing about the picture explains it.
MediaCue fanfare_cue(const std::string& campaign) {
  const std::string race = race_of(campaign);
  return {"Act fanfare",
          "Plays over every act title card in the " + race +
              " campaigns. The game holds the card until this finishes, so a shorter clip "
              "makes the card flick past and a longer one holds it. Shared with the other " +
              race + " campaigns.",
          {audio(race == "orc" ? "Sfx/Oact.wav" : "Sfx/Hact.wav")}};
}

// Intros are per release, not per campaign: both races open on one movie.
MediaCue intro_cue(const std::string& campaign) {
  const bool x = expansion(campaign);
  return {"Opening movie",
          std::string("Plays when ") + (x ? "Beyond the Dark Portal" : "Tides of Darkness") +
              " starts. Shared with the other campaign of that release, since both races open "
              "on the same movie.",
          {video(std::string("Movies/") + (x ? "xintro" : "intro") + ".webm")}};
}

MediaCue finale_cue(const std::string& campaign) {
  return {"Ending movie", "Plays when this campaign is won. This one belongs to this campaign alone.",
          {video("Movies/" + campaign + "_finale.webm")}};
}

// Act one opens on its title card alone; only acts two to four have a movie.
bool act_cinematic_cue(const std::string& campaign, int act, MediaCue& out) {
  if (act < kFirstActWithCinematic || act > kActs) return false;
  const std::string race = race_of(campaign);
  const std::string n = std::to_string(act);
  out = {"Act " + n + " cinematic",
         "Plays after act " + n + "'s title card. Shared with the other " + race + " campaigns.",
         {video("Movies/" + race + "_act_" + n + ".webm")}};
  return true;
}

std::vector<MediaCue> campaign_cues(const std::string& campaign) {
  std::vector<MediaCue> cues = {intro_cue(campaign), fanfare_cue(campaign)};
  for (int act = kFirstActWithCinematic; act <= kActs; act++) {
    MediaCue cue;
    if (act_cinematic_cue(campaign, act, cue)) cues.push_back(cue);
  }
  cues.push_back(finale_cue(campaign));
  return cues;
}

std::vector<MediaCue> global_cues() {
  return {{"Startup movie",
           "The logo that plays before the main menu, in every campaign and in skirmish.",
           {video("Movies/logo.webm")}}};
}

// The table at 0x8418bc, joined to Music\%s; capitals as on disk, because a
// mod's file has to sit where the game looks. Every track ships as _r (the
// remastered orchestration) and _opl (the 1995 Adlib), picked by a setting,
// except these five, which play the remastered one whatever is chosen.
std::vector<MediaCue> music_cues() {
  struct Track {
    const char* stem;
    const char* label;
    bool adlib;
  };
  static const Track kTracks[] = {
      {"HUMAN1", "Human 1", false},        {"HUMAN2", "Human 2", true},
      {"HUMAN3", "Human 3", true},         {"HUMAN4", "Human 4", true},
      {"HUMAN5", "Human 5", true},         {"HUMAN6", "Human 6", false},
      {"HWARROOM", "Human briefing room", true}, {"HVICTORY", "Human victory", true},
      {"HDEFEAT", "Human defeat", true},   {"ORC1", "Orc 1", false},
      {"ORC2", "Orc 2", true},             {"ORC3", "Orc 3", true},
      {"ORC4", "Orc 4", true},             {"ORC5", "Orc 5", true},
      {"ORC6", "Orc 6", false},            {"OWARROOM", "Orc briefing room", true},
      {"OVICTORY", "Orc victory", true},   {"ODEFEAT", "Orc defeat", true},
      {"DISCOWC", "Credits", false},
  };
  std::vector<MediaCue> out;
  for (const Track& t : kTracks) {
    MediaCue cue;
    cue.label = t.label;
    cue.note = t.adlib
                   ? "Ships twice. Which one plays depends on the music setting, so replace both."
                   : "Ships once. This plays whichever music setting is chosen.";
    cue.files.push_back({"Remastered", std::string("Music/") + t.stem + "_r.wav"});
    if (t.adlib) cue.files.push_back({"Adlib", std::string("Music/") + t.stem + "_opl.wav"});
    out.push_back(cue);
  }
  return out;
}

// Belonging to no campaign: these change the game, every campaign and
// skirmish alike. Logo.png and ratings-kr.png (a legal marque) are left off
// the list, though still replaceable as files like any other.
std::vector<Picture> game_pictures() {
  return {
      {"Loading screen", "Backgrounds/loadscreen.png", "", ""},
      {"Menu backdrop", "Backgrounds/main_background.png", "", ""},
      {"Menu characters", "Backgrounds/main_background_characters.png", "", ""},
      {"Victory, Human", "Backgrounds/victory_human.png", "", ""},
      {"Victory, Orc", "Backgrounds/victory_orc.png", "", ""},
      {"Defeat, Human", "Backgrounds/defeat_human.png", "", ""},
      {"Defeat, Orc", "Backgrounds/defeat_orc.png", "", ""},
  };
}

// ------------------------------------------------------------ SoundLibrary

// Every candidate first, then one decision per name: picking during the walk
// would make the answer depend on the order directories are handed over.
SoundLibrary::SoundLibrary(const std::vector<std::string>& paths) {
  static const char* const kRoots[] = {"gamesfx/", "sfx/", "sound/"};
  struct Candidate {
    int root;
    int depth;
    std::string path;
  };
  std::map<std::string, std::vector<Candidate>> candidates;
  std::map<std::string, std::string> spelled;

  for (const std::string& raw : paths) {
    std::string path = raw;
    std::replace(path.begin(), path.end(), '\\', '/');
    const std::string low = lower(path);
    if (!ends_with(low, ".wav")) continue;
    int root = -1;
    for (int r = 0; r < 3; r++) {
      if (low.rfind(kRoots[r], 0) == 0) root = r;
    }
    if (root < 0) continue;
    const size_t slash = path.rfind('/');
    const std::string name = path.substr(slash + 1);
    const int depth = int(std::count(path.begin(), path.end(), '/'));
    candidates[lower(name)].push_back({root, depth, path});
    spelled.emplace(lower(name), name);
  }

  for (auto& entry : candidates) {
    std::vector<Candidate>& list = entry.second;
    std::sort(list.begin(), list.end(), [](const Candidate& a, const Candidate& b) {
      if (a.root != b.root) return a.root < b.root;
      if (a.depth != b.depth) return a.depth < b.depth;
      return a.path < b.path;
    });
    by_name_[entry.first] = list[0].path;
    if (list.size() == 1) continue;
    SoundCollision collision;
    collision.file = spelled[entry.first];
    collision.chosen = list[0].path;
    for (size_t i = 1; i < list.size(); i++) collision.ignored.push_back(list[i].path);
    collision.ambiguous = list[1].root == list[0].root && list[1].depth == list[0].depth;
    collisions_.push_back(std::move(collision));
  }
}

std::string SoundLibrary::find(const std::string& file) const {
  const auto it = by_name_.find(lower(file));
  return it == by_name_.end() ? std::string() : it->second;
}

}  // namespace w2r
}  // namespace pf

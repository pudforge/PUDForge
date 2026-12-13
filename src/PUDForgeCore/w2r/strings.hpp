// `Data/Strings/<locale>.json`, the remaster's string table.
//
// A flat object of about 1600 string pairs, which supersedes the Rez .tbl
// files for the remaster and is better keyed: unit_<id> and upgrade_<id> use
// the .dat tables' own ids, spell_<group> the upgrade table's group, and
// <campaign>_<n>_name / _objectives / _<page> carry the missions.
//
// Written back in the shape it was read so a mod's copy differs from retail
// only on the lines it changed. The shipped files disagree on that shape:
// enUS.json was written by System.Text.Json's default encoder, which escapes
// apostrophes, ampersands and everything past ASCII; every other locale keeps
// its umlauts, Cyrillic and kanji raw. The file that came in decides which.

#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace pf {
namespace w2r {

class GameStrings {
 public:
  /// Null with a reason when the text is not a flat object of strings.
  static std::unique_ptr<GameStrings> parse(const uint8_t* data, size_t size, std::string* error);

  int count() const { return int(keys_.size()); }
  const std::string& key(int index) const { return keys_[size_t(index)]; }
  /// Null when the key is absent; missing keys are ordinary.
  const std::string* get(const std::string& key) const;
  /// Appends a new key at the end so the existing order survives. Line ends
  /// become a bare newline: a Windows text box ends lines with CR LF, the game
  /// draws the CR as a missing glyph, and none of the 1,614 shipped strings
  /// holds one.
  void set(const std::string& key, const std::string& value);
  bool remove(const std::string& key);

  /// UTF-8, no byte order mark, as the game ships them.
  std::string to_json() const;

  static const char* const kKnownLocales[];
  static const int kKnownLocaleCount;

 private:
  std::vector<std::string> keys_;
  std::vector<std::string> values_;
  std::unordered_map<std::string, int> index_;
  bool relaxed_ = false;
  bool crlf_ = true;

  int find(const std::string& key) const;
};

}  // namespace w2r
}  // namespace pf

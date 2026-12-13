// Art/hd/sprites.json. The engine still asks for classic paths
// (art/unit/human/knight.grp) and this file says which atlas group and frame
// prefix answer each one. Which sprite a unit uses is compiled in; what a
// sprite reads from is this file, and that is a mod's way in. The group name
// is the same in all four eras, so a swap holds in every season by itself.

#include <algorithm>

#include "w2r_art.hpp"

namespace pf {
namespace w2r {

std::unique_ptr<SpriteIndex> SpriteIndex::parse(const char* json, size_t length,
                                                std::string* error) {
  JsonPtr doc = parse_json(json, length);
  if (!doc || !doc->is_object()) {
    if (error) *error = "Not a sprite index: the file is not a JSON object.";
    return nullptr;
  }
  JsonPtr sprites = doc->get("sprites");
  if (!sprites || !sprites->is_object()) {
    if (error) *error = "Not a sprite index: it has no \"sprites\".";
    return nullptr;
  }
  auto index = std::unique_ptr<SpriteIndex>(new SpriteIndex());
  index->doc_ = doc;
  index->sprites_ = sprites;
  for (const auto& field : sprites->fields()) index->paths_.push_back(field.first);
  std::sort(index->paths_.begin(), index->paths_.end());
  return index;
}

std::unique_ptr<SpriteIndex> SpriteIndex::clone() const {
  auto copy = std::unique_ptr<SpriteIndex>(new SpriteIndex());
  copy->doc_ = doc_->clone();
  copy->sprites_ = copy->doc_->get("sprites");
  copy->paths_ = paths_;
  return copy;
}

bool SpriteIndex::source(const std::string& path, SpriteSource& out) const {
  const JsonPtr entry = sprites_->get(path);
  if (!entry || !entry->is_object()) return false;
  const JsonPtr atlas = entry->get("atlas");
  const JsonPtr prefix = entry->get("prefix");
  if (!atlas || !prefix || !atlas->is_string() || !prefix->is_string()) return false;
  out.atlas = atlas->text();
  out.prefix = prefix->text();
  return true;
}

bool SpriteIndex::remap(const std::string& path, const std::string& from,
                        const SpriteIndex* stock) {
  const JsonPtr source = (stock ? stock : this)->sprites_->get(from);
  const JsonPtr target = sprites_->get(path);
  if (!source || !source->is_object() || !target || !target->is_object()) return false;
  sprites_->set(path, source->clone());
  return true;
}

bool SpriteIndex::restore_from(const SpriteIndex& stock, const std::string& path) {
  const JsonPtr was = stock.sprites_->get(path);
  const JsonPtr mine = sprites_->get(path);
  if (!was || !was->is_object() || !mine || !mine->is_object()) return false;
  if (JsonValue::equal(was.get(), mine.get())) return false;
  sprites_->set(path, was->clone());
  return true;
}

std::vector<std::string> SpriteIndex::changed_from(const SpriteIndex& stock) const {
  std::vector<std::string> out;
  for (const std::string& path : paths_) {
    const JsonPtr was = stock.sprites_->get(path);
    const JsonPtr mine = sprites_->get(path);
    if (was && was->is_object() && mine && mine->is_object() &&
        !JsonValue::equal(was.get(), mine.get())) {
      out.push_back(path);
    }
  }
  return out;
}

bool SpriteIndex::era_files(const std::string& era, const std::string& group,
                            const char* json_key, const char* image_key, std::string& json,
                            std::string& image) const {
  const JsonPtr eras = doc_->get("eras");
  const JsonPtr one = eras ? eras->get(era) : nullptr;
  const JsonPtr files = one ? one->get(group) : nullptr;
  if (!files || !files->is_object()) return false;
  const JsonPtr j = files->get(json_key);
  const JsonPtr i = files->get(image_key);
  if (!j || !i || !j->is_string() || !i->is_string()) return false;
  json = j->text();
  image = i->text();
  return true;
}

bool SpriteIndex::atlas(const std::string& era, const std::string& group, std::string& json,
                        std::string& image) const {
  return era_files(era, group, "atlas", "atlas_texture", json, image);
}

// Player colour comes from a parallel greyscale sheet with `_team` frames.
// Seventeen of the eighteen units in the human sheet have one, so it is the
// usual case but not universal.
bool SpriteIndex::mask_atlas(const std::string& era, const std::string& group, std::string& json,
                             std::string& image) const {
  return era_files(era, group, "atlas_mask", "atlas_mask_texture", json, image);
}

std::vector<std::string> SpriteIndex::eras() const {
  std::vector<std::string> out;
  const JsonPtr eras = doc_->get("eras");
  if (eras && eras->is_object()) {
    for (const auto& field : eras->fields()) out.push_back(field.first);
  }
  return out;
}

namespace {

std::string stem_of(const std::string& prefix) {
  if (prefix.rfind("s_", 0) == 0 || prefix.rfind("x_", 0) == 0) return prefix.substr(2);
  return prefix;
}

}  // namespace

std::vector<std::string> SpriteIndex::family(const std::string& path) const {
  std::vector<std::string> out;
  SpriteSource mine;
  if (!source(path, mine)) return out;
  const std::string stem = stem_of(mine.prefix);
  // The same group as well as the same name: the human and orc Knights both
  // file under knight_ and are two units from two atlases, not one in two
  // seasons. Nothing in the file links twins, so the name is all there is.
  for (const std::string& other : paths_) {
    if (other == path) continue;
    SpriteSource theirs;
    if (source(other, theirs) && theirs.atlas == mine.atlas && stem_of(theirs.prefix) == stem) {
      out.push_back(other);
    }
  }
  return out;
}

std::string SpriteIndex::to_json() const { return write_json(*doc_); }

std::string SpriteIndex::describe(const std::string& path) {
  std::vector<std::string> parts;
  std::string part;
  for (char c : path) {
    if (c == '/' || c == '\\') {
      parts.push_back(part);
      part.clear();
    } else {
      part += c;
    }
  }
  parts.push_back(part);
  std::string file = parts.back();
  const size_t dot = file.rfind('.');
  if (dot != std::string::npos && dot > 0) file.erase(dot);
  const std::string folder = parts.size() >= 2 ? parts[parts.size() - 2] : std::string();
  if (folder.empty()) return file;
  std::string upper = folder;
  if (upper[0] >= 'a' && upper[0] <= 'z') upper[0] = char(upper[0] - 'a' + 'A');
  return upper + " / " + file;
}

}  // namespace w2r
}  // namespace pf

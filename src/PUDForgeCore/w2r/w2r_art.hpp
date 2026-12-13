// The Remastered edition's art and media, as a mod reads and rewrites them.
//
// The C++ half of w2r_atlas.h, w2r_media.h and w2r_campaign.h. Everything
// here is ported from RuneFoundry (SpriteAtlas, SheetSpace, SpriteIndex,
// IconAtlas, IconNames, SpriteSheetIO, AtlasImage, WaveFile, PcxFile,
// Palette, GameMedia, GameMusic, GameArt, CampaignArt, Campaigns, UnitSounds,
// BuildingSounds, SoundLibrary); where it differs, the comment at the
// difference says why. Bytes in and bytes out: nothing here opens a file.

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "art_json.hpp"

namespace pf {

struct HdAtlas;

namespace w2r {

struct Rect {
  int x = 0, y = 0, w = 0, h = 0;
  bool operator==(const Rect& o) const { return x == o.x && y == o.y && w == o.w && h == o.h; }
  bool operator!=(const Rect& o) const { return !(*this == o); }
};

// ---------------------------------------------------------------- pictures

/// Pixels in the shape the file had. A team-colour mask ships as 8-bit grey
/// (529 KB against the face sheet's 20 MB) and the act backdrops as RGB, so
/// widening everything to RGBA would change what the game is handed back.
struct Image {
  int width = 0;
  int height = 0;
  int channels = 4;              ///< 1 grey, 3 RGB, 4 RGBA (straight alpha)
  std::vector<uint8_t> px;

  bool empty() const { return width <= 0 || height <= 0; }
  size_t stride() const { return size_t(width) * size_t(channels); }
  static Image blank(int width, int height, int channels);
};

/// Decode a PNG. Grey stays grey and RGB stays RGB; anything else is RGBA.
bool decode_image(const uint8_t* png, size_t length, Image& out);
/// Width and height from the header, without decoding: enough to ask "this
/// is a different shape, is that alright?" before the slow part starts.
bool measure_png(const uint8_t* png, size_t length, int& width, int& height);
std::vector<uint8_t> encode_image(const Image& image);

Image convert_image(const Image& image, int channels);
/// Resampled to exactly `width` by `height`, in premultiplied alpha.
Image scale_image(const Image& image, int width, int height);
Image cut_image(const Image& image, const Rect& area);
/// Copy a rectangle across; anything off either edge is skipped.
void draw_image(Image& to, const Image& from, int sx, int sy, int w, int h, int dx, int dy);
/// The smallest rectangle holding everything visible, or an empty one. Alpha
/// decides for colour; for grey any non-zero value is visible, since a mask
/// has no alpha and zero means no team colour.
Rect content_bounds(const Image& image, int ox, int oy, int w, int h);

/// Several pictures into one sheet, in one pass: writing the pair of a
/// campaign picture as two separate rewrites kept only the second.
void replace_frames(Image& sheet, const std::vector<std::pair<const Image*, Rect>>& parts);
/// Paint frames one shade, which is how a team-colour mask is cleared.
void fill_frames(Image& sheet, uint8_t shade, const std::vector<Rect>& frames);
/// The same picture with its alpha scaled, for the chooser's unlit copy.
Image fade_image(const Image& image, double alpha);
bool image_fits(int image_w, int image_h, int frame_w, int frame_h);
bool same_area(const Image& a, const Image& b, const Rect& area);

// ------------------------------------------------------------ frame tables

/// One frame of a TexturePacker sheet, with everything needed to put it
/// back: the trimmed rectangle, where it sat on its canvas, and the canvas.
struct AtlasFrame {
  std::string name;
  Rect rect;
  int offset_x = 0, offset_y = 0;
  int canvas_w = 0, canvas_h = 0;
  bool trimmed() const {
    return rect.w != canvas_w || rect.h != canvas_h || offset_x != 0 || offset_y != 0;
  }
};

/// A sheet's frame table, read and rewritten. The engine reads every frame's
/// rectangle, trim and canvas from it and nothing about the packing is
/// compiled in, so a mod may lay a sheet out as it likes.
class SpriteAtlas {
 public:
  static std::unique_ptr<SpriteAtlas> parse(const char* json, size_t length, std::string* error);
  std::unique_ptr<SpriteAtlas> clone() const;

  int width() const;
  int height() const;
  size_t frame_count() const { return frames_->fields().size(); }
  const std::string& frame_name(size_t index) const { return frames_->fields()[index].first; }
  /// The frame at a position in file order, when it is one.
  bool frame_at(size_t index, AtlasFrame& out) const;
  bool frame(const std::string& name, AtlasFrame& out) const;
  bool has(const std::string& name) const { return index_.count(name) != 0; }
  std::vector<AtlasFrame> frames() const;
  /// Every name, ordinal order (FrameAtlas.Names).
  std::vector<std::string> sorted_names() const;

  /// A sprite's frames in play order — prefix0, prefix1, ... to the first gap —
  /// each followed by the extra drawings it carries (`rock_0_f0` to `_f4`).
  std::vector<AtlasFrame> sequence(const std::string& prefix, const std::string& suffix = "") const;

  void write(const AtlasFrame& frame);
  void resize(int width, int height);
  std::string to_json() const;

  /// The same table as hd_art.cpp's reader gives it.
  void to_hd(HdAtlas& out) const;

  // For the icon functions, which edit entries whole.
  JsonPtr entry(const std::string& name) const;
  void set_entry(const std::string& name, JsonPtr value);

 private:
  bool read(const JsonPtr& entry, const std::string& name, AtlasFrame& out) const;
  JsonPtr doc_;
  JsonPtr frames_;
  std::unordered_map<std::string, size_t> index_;
};

/// Room for new frames on a sheet that is mostly full. Everything not being
/// edited stays where it is; only the edited sprite's frames are placed, into
/// the space its old ones leave. Tracked on a 4 px grid: the game's packing
/// leaves gaps of about two pixels, and a coarser grid rounds those away.
class SheetSpace {
 public:
  static constexpr int kCell = 4;
  static constexpr int kPadding = 2;

  SheetSpace(int width, int height, const std::vector<Rect>& occupied);
  int width() const { return width_; }
  int height() const { return rows_ * kCell; }
  /// A rectangle for a frame of this size. The sheet grows downwards rather
  /// than failing; false only when the frame is wider than the sheet.
  bool place(int width, int height, Rect& out);

 private:
  void take(const Rect& rect);
  bool find(int need_columns, int need_rows, int& column, int& row) const;
  void grow(int extra_rows);
  int width_;
  int columns_;
  int rows_;
  std::vector<uint8_t> taken_;
};

/// Frames placed differently in one table than in another; importing always
/// repacks, so this is what says a sprite's art was replaced.
std::vector<std::string> changed_frames(const SpriteAtlas& mine, const SpriteAtlas& stock);

// ------------------------------------------------------------ sprite index

struct SpriteSource {
  std::string atlas;    ///< the atlas group
  std::string prefix;   ///< "peon_", underscore and all
};

/// Art/hd/sprites.json: which atlas group and prefix each classic sprite
/// path draws from, and the atlas files behind each group in each era.
class SpriteIndex {
 public:
  static constexpr const char* kPath = "Art/hd/sprites.json";

  static std::unique_ptr<SpriteIndex> parse(const char* json, size_t length, std::string* error);
  std::unique_ptr<SpriteIndex> clone() const;

  const std::vector<std::string>& paths() const { return paths_; }
  bool source(const std::string& path, SpriteSource& out) const;
  /// Draw `path` with `from`'s art, taken from `stock` (the game's own copy)
  /// so choosing a sprite's own name always puts it back.
  bool remap(const std::string& path, const std::string& from, const SpriteIndex* stock);
  bool restore_from(const SpriteIndex& stock, const std::string& path);
  std::vector<std::string> changed_from(const SpriteIndex& stock) const;

  bool atlas(const std::string& era, const std::string& group, std::string& json,
             std::string& image) const;
  bool mask_atlas(const std::string& era, const std::string& group, std::string& json,
                  std::string& image) const;
  std::vector<std::string> eras() const;
  /// The seasonal twins: `rock` is forest and swamp, `s_rock` winter,
  /// `x_rock` the expansion swamp. Same group, same name less the marker.
  std::vector<std::string> family(const std::string& path) const;
  std::string to_json() const;

  /// "Human / knight" for "art/unit/human/knight.grp".
  static std::string describe(const std::string& path);

 private:
  bool era_files(const std::string& era, const std::string& group, const char* json_key,
                 const char* image_key, std::string& json, std::string& image) const;
  JsonPtr doc_;
  JsonPtr sprites_;
  std::vector<std::string> paths_;
};

// ---------------------------------------------------------------- icons

/// The tileset prefixes of the portrait sheet, in the game's order.
extern const char* const kIconTilesets[4];
constexpr const char* kIconTeamSuffix = "_team";
constexpr const char* kIconFacePath = "Art/hd/HUD/Portrait-face.json";
constexpr const char* kIconFaceImagePath = "Art/hd/HUD/Portrait-face.png";
constexpr const char* kIconMaskPath = "Art/hd/HUD/Portrait-mask.json";
constexpr const char* kIconMaskImagePath = "Art/hd/HUD/Portrait-mask.png";

/// Every icon id in a portrait sheet, ascending. `suffix` is "_team" for the
/// mask, whose every frame name carries it.
std::vector<int> icon_ids(const SpriteAtlas& atlas, const std::string& suffix);
std::string icon_frame_name(const std::string& tileset, int id, const std::string& suffix);
bool icon_rect(const SpriteAtlas& atlas, const std::string& suffix, const std::string& tileset,
               int id, Rect& out);
/// Make icon `id` draw icon `from`'s art in every tileset. Frames written.
int icon_remap(SpriteAtlas& atlas, const std::string& suffix, int id, int from,
               const SpriteAtlas* stock);
int icon_restore(SpriteAtlas& atlas, const std::string& suffix, const SpriteAtlas& stock, int id);
std::vector<int> icon_changed(const SpriteAtlas& atlas, const std::string& suffix,
                              const SpriteAtlas& stock);

/// The icon a unit draws, word[0x008C6308 + type * 16] of build 1.0.2.2818;
/// -1 outside the table.
int icon_for_unit(int unit);
int icon_unit_count();
constexpr uint32_t kIconTableAddress = 0x008C6308;
constexpr int kIconTableStride = 16;

// ------------------------------------------------------------ sprite grid

constexpr int kGridFacings = 5;
constexpr const char* kGridMaskSuffix = "_team";

/// A row per facing when the count divides by five, else one row.
void grid_shape(int frames, int& columns, int& rows);

struct GridExport {
  Image grid;
  int columns = 0, rows = 0, frames = 0;
  int canvas_w = 0, canvas_h = 0;
};

/// Draw a sprite's frames untrimmed into a grid, each on its canvas, so what
/// lines up in the file lines up in the game. `canvas_w`/`canvas_h` of 0 take
/// the canvas from the frames; a mask passes the sprite's.
bool export_grid(const Image& sheet, const SpriteAtlas& atlas, const std::string& prefix,
                 const std::string& suffix, int canvas_w, int canvas_h, GridExport& out,
                 std::string& error);

struct PackResult {
  Image sheet;
  int frames = 0;
  int width = 0, height = 0;
  bool grew = false;
};

/// Read an edited grid back: each cell trimmed, packed into the space the
/// sprite's old frames leave, and the table rewritten to match. `grid_name`
/// is only for the message when the grid changed size.
bool import_grid(SpriteAtlas& atlas, const Image& sheet, const Image& grid,
                 const std::string& prefix, const std::string& suffix,
                 const std::string& grid_name, PackResult& out, std::string& error);

/// Put one sprite's stock art back, packed afresh, leaving every other
/// sprite in the sheet where it is.
bool restore_sprite(SpriteAtlas& atlas, const Image& sheet, const SpriteAtlas& stock,
                    const Image& stock_sheet, const std::string& prefix,
                    const std::string& suffix, PackResult& out, std::string& error);

// ------------------------------------------------------------------- WAV

struct WaveFormat {
  int channels = 1;
  int sample_rate = 22050;
  int bits_per_sample = 16;
  int data_bytes = 0;
  int bytes_per_second() const { return sample_rate * channels * bits_per_sample / 8; }
  double duration() const {
    return bytes_per_second() == 0 ? 0.0 : double(data_bytes) / bytes_per_second();
  }
};

/// The format of a plain-PCM .wav, or false. `whole_length` is how long the
/// file really is when only its head was read; -1 means `length` is all.
bool describe_wav(const uint8_t* wav, size_t length, long long whole_length, WaveFormat& out);
std::vector<uint8_t> wav_rebuilt(const WaveFormat& format, const uint8_t* samples, size_t count);
std::vector<uint8_t> wav_trimmed(const std::vector<uint8_t>& wav);
std::vector<uint8_t> wav_held_for(const std::vector<uint8_t>& wav, double seconds);
/// Silence of a length; `like` null means the game's own shape, mono 22,050 Hz
/// 16-bit.
std::vector<uint8_t> wav_silence(double seconds, const WaveFormat* like);
std::vector<uint8_t> wav_silence_like(const std::vector<uint8_t>& original);

// ---------------------------------------------------------- PCX, palette

/// A 768-byte palette, VGA's 0-63 values scaled up when that is what it holds.
bool palette_from_bytes(const uint8_t* data, size_t length, uint8_t rgb[768]);

struct Pcx {
  int width = 0, height = 0;
  std::vector<uint8_t> indices;
  bool has_palette = false;
  uint8_t palette[768] = {};
};

/// 8-bit single-plane RLE PCX, the only shape the game has.
bool decode_pcx(const uint8_t* data, size_t length, Pcx& out, std::string& error);
bool looks_like_pcx(const uint8_t* data, size_t length);
/// The reverse, with the palette trailer: RuneFoundry only read PCX, and a
/// mod replacing one needs to write it.
std::vector<uint8_t> encode_pcx(int width, int height, const uint8_t* indices,
                                const uint8_t palette[768]);

// ----------------------------------------------------- media, pictures

struct MediaFile {
  std::string label;
  std::string path;
  bool audio() const;
};

struct MediaCue {
  std::string label;
  std::string note;
  std::vector<MediaFile> files;
};

constexpr int kFirstActWithCinematic = 2;
constexpr double kLongestActHold = 30.0;

MediaCue fanfare_cue(const std::string& campaign);
MediaCue intro_cue(const std::string& campaign);
MediaCue finale_cue(const std::string& campaign);
bool act_cinematic_cue(const std::string& campaign, int act, MediaCue& out);
std::vector<MediaCue> campaign_cues(const std::string& campaign);
std::vector<MediaCue> global_cues();
std::vector<MediaCue> music_cues();

/// One replaceable picture: a frame in a sheet, or a file of its own when
/// `frame` and `atlas` are empty.
struct Picture {
  std::string label;
  std::string image;
  std::string frame;
  std::string atlas;
  bool in_sheet() const { return !frame.empty() && !atlas.empty(); }
};

constexpr const char* kSketchAtlas = "skins/Modern_Graphics.json";
constexpr const char* kSketchImage = "skins/Modern_Graphics.png";
constexpr const char* kMapsAtlas = "skins/Maps.json";
constexpr const char* kMapsImage = "skins/Maps.png";
constexpr int kActs = 4;
constexpr int kCampaignMissions = 14;

bool sketch_picture(const std::string& campaign, Picture& out);
bool sketch_hovered_picture(const std::string& campaign, Picture& out);
bool act_picture(const std::string& campaign, int act, Picture& out);
bool act_background_picture(const std::string& campaign, int act, Picture& out);
bool briefing_picture(const std::string& campaign, int act, Picture& out);
std::vector<Picture> campaign_pictures(const std::string& campaign);
std::vector<Picture> game_pictures();

int act_of(const std::string& campaign, int mission);
std::vector<int> missions_in_act(const std::string& campaign, int act);
std::string act_range(const std::string& campaign, int act);
std::string act_title_key(const std::string& campaign, int act);

// ------------------------------------------------------------ campaigns

struct Campaign {
  const char* id;
  const char* title;
  const char* collection;
  const char* key_prefix;
  int mission_count;
  int max_pages;
  int exe_slot_base;
};

const std::vector<Campaign>& campaigns();
const Campaign* find_campaign(const std::string& id);
std::string mission_map_path(const Campaign& c, int mission);
std::string mission_speech_path(const Campaign& c, int mission, int page);
std::string mission_page_key(const Campaign& c, int mission, int page);
int mission_exe_slot(const Campaign& c, int mission);
std::string mission_name_key(const Campaign& c, int mission);
std::string mission_objectives_key(const Campaign& c, int mission);
std::string mission_summary_key(const Campaign& c, int mission);

/// Asked whether the language file has a key; null means "assume it does".
using HasKey = int (*)(const char* key, void* context);
std::vector<int> mission_pages(const Campaign& c, int mission, HasKey has, void* context);
/// The game files and the language keys one mission is made of.
std::vector<std::string> mission_files(const Campaign& c, int mission, HasKey has, void* context);
std::vector<std::string> mission_text_keys(const Campaign& c, int mission, HasKey has,
                                           void* context);
std::string epilogue_key(const Campaign& c, int page);
std::string epilogue_speech_path(const Campaign& c, int page);
int epilogue_pages(const Campaign& c, HasKey has, void* context);

// ----------------------------------------------------------------- sounds

enum class SoundKind { Ready, Acknowledge, Select, Annoyed, WorkDone, Help, Death };

struct UnitSound {
  SoundKind kind;
  const char* file;
};

struct Voice {
  const char* name;
  const char* folder;    ///< under Gamesfx/
  std::vector<const char*> lists[7];   ///< by SoundKind
};

const std::vector<Voice>& voices();
std::vector<UnitSound> unit_sounds(int unit);
bool unit_sound_known(int unit);
/// The speaker a unit answers in, or null.
const Voice* voice_of(int unit);

struct BuildingSound {
  const char* file;
  int sound_id;          ///< in the registry at 0x008C1FFC; orc sits 0x163 above human
  const char* label;
};

constexpr int kFirstBuildingType = 58;
const BuildingSound* building_sound(int unit);
/// Every distinct building sound, in registry order.
std::vector<BuildingSound> building_sounds();

struct SoundCollision {
  std::string file;
  std::string chosen;
  std::vector<std::string> ignored;
  bool ambiguous = false;
};

/// Which file the game plays for a sound name, decided once by a stated
/// rule rather than by directory order: the first of Gamesfx, Sfx, Sound;
/// then the shallowest path; then by path, marked as a guess.
class SoundLibrary {
 public:
  /// `paths` are under the data folder, with forward slashes.
  explicit SoundLibrary(const std::vector<std::string>& paths);
  /// The game path for a name, empty when the game has none. No case.
  std::string find(const std::string& file) const;
  size_t count() const { return by_name_.size(); }
  const std::vector<SoundCollision>& collisions() const { return collisions_; }

 private:
  std::unordered_map<std::string, std::string> by_name_;   ///< lowercased name
  std::vector<SoundCollision> collisions_;
};

}  // namespace w2r
}  // namespace pf

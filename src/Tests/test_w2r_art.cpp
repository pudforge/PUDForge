// The Remastered edition's art and media: frame tables, the sprite index,
// icons, the export grid, sounds, music, PCX, and the campaigns' files.
//
// Ported from RuneFoundry's end-to-end tests (numbered in its runner's order;
// each test names its number). The ones that need the game read it through
// the reference/war2_hd junction, from the install's x86/Data, and skip
// without it.

#include <cmath>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <random>
#include <set>

#include "harness.hpp"
#include "hd_art.hpp"
#include "w2r/w2r_art.hpp"
#include "../PUDForgeEditor/mods/sprite_folder.h"

TEST_GROUP("w2r_art")

using namespace pft;
using namespace pf::w2r;
namespace fs = std::filesystem;

#define CHECK_STR(a, b)                                                                  \
  do {                                                                                   \
    ::pft::g_checks++;                                                                   \
    const std::string va_ = (a);                                                         \
    const std::string vb_ = (b);                                                         \
    if (va_ != vb_)                                                                      \
      ::pft::fail(__FILE__, __LINE__, std::string(#a " == " #b "  (\"") + va_ +          \
                                          "\" vs \"" + vb_ + "\")");                     \
  } while (0)

namespace {

/// x86/Data of the Remastered install, or empty. Found through the same
/// junction the HD artwork tests use, two folders up from Art/hd.
std::string data_root() {
  const std::string hd = hd_art_dir();
  if (hd.empty()) return {};
  std::error_code ec;
  const fs::path root = fs::canonical(fs::path(hd), ec).parent_path().parent_path();
  if (ec || !fs::exists(root / "Art/hd/sprites.json", ec)) return {};
  return root.generic_string();
}

bool read_bytes(const std::string& path, std::vector<uint8_t>& out) {
  return pf::read_file(path, out);
}

std::string read_text(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

/// The file as the game shipped it. With a mod applied, the install holds the
/// mod's copy and RuneFoundry's vault the original, which is what these tests
/// are about (an applied mod renamed the first human act on the machine this
/// was written on). Machine-wide, as RuneFoundry keeps it.
std::string game_file(const std::string& root, const std::string& relative) {
  if (const char* shared = std::getenv("ProgramData")) {
    for (const char* folder : {"RuneFoundry", "War2ModLoader"}) {
      const fs::path original = fs::path(shared) / folder / "originals" / relative;
      std::error_code ec;
      if (fs::is_regular_file(original, ec)) return original.generic_string();
    }
  }
  return root + "/" + relative;
}

std::unique_ptr<SpriteAtlas> load_atlas(const std::string& path) {
  const std::string text = read_text(path);
  return text.empty() ? nullptr : SpriteAtlas::parse(text.data(), text.size(), nullptr);
}

std::unique_ptr<SpriteIndex> load_index(const std::string& root) {
  const std::string text = read_text(game_file(root, SpriteIndex::kPath));
  return text.empty() ? nullptr : SpriteIndex::parse(text.data(), text.size(), nullptr);
}

bool load_image(const std::string& path, Image& out) {
  std::vector<uint8_t> bytes;
  return read_bytes(path, bytes) && decode_image(bytes.data(), bytes.size(), out);
}

/// The language file, for "does the game have this key". Read here rather
/// than through the text reader, which is another part's.
struct Strings {
  JsonPtr doc;
  bool load(const std::string& root) {
    const std::string text = read_text(game_file(root, "Strings/enUS.json"));
    doc = parse_json(text.data(), text.size());
    return doc && doc->is_object();
  }
  bool has(const std::string& key) const { return doc && doc->get(key) != nullptr; }
  std::string get(const std::string& key) const { return doc ? doc->get_string(key) : ""; }
  static int has_key(const char* key, void* self) {
    return static_cast<const Strings*>(self)->has(key) ? 1 : 0;
  }
};

/// Every .wav under the data folder, relative and with forward slashes.
std::vector<std::string> wav_paths(const std::string& root) {
  std::vector<std::string> out;
  std::error_code ec;
  for (fs::recursive_directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
    if (!it->is_regular_file(ec)) continue;
    std::string ext = it->path().extension().string();
    for (char& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
    if (ext == ".wav") out.push_back(fs::relative(it->path(), root, ec).generic_string());
  }
  std::sort(out.begin(), out.end());
  return out;
}

/// A scratch folder of our own, removed on the way out.
struct TempDir {
  fs::path path;
  TempDir() {
    std::random_device rd;
    path = fs::temp_directory_path() / ("pf-w2r-art-" + std::to_string(rd()));
    fs::create_directories(path);
  }
  ~TempDir() {
    std::error_code ec;
    fs::remove_all(path, ec);
  }
};

/// A frame as the engine puts it on its canvas. Not a comparison of
/// rectangles: the game's packing keeps a transparent pixel or two around
/// each frame, and trimming tighter changes every rectangle and offset while
/// changing nothing anybody can see.
std::vector<uint8_t> on_canvas(const Image& sheet, const AtlasFrame& f) {
  const size_t ch = size_t(sheet.channels);
  std::vector<uint8_t> canvas(size_t(f.canvas_w) * size_t(f.canvas_h) * ch, 0);
  for (int row = 0; row < f.rect.h; row++) {
    const int sy = f.rect.y + row, dy = f.offset_y + row;
    if (sy < 0 || sy >= sheet.height || dy < 0 || dy >= f.canvas_h) continue;
    for (int col = 0; col < f.rect.w; col++) {
      const int sx = f.rect.x + col, dx = f.offset_x + col;
      if (sx < 0 || sx >= sheet.width || dx < 0 || dx >= f.canvas_w) continue;
      std::memcpy(&canvas[(size_t(dy) * size_t(f.canvas_w) + size_t(dx)) * ch],
                  &sheet.px[size_t(sy) * sheet.stride() + size_t(sx) * ch], ch);
    }
  }
  return canvas;
}

bool same_frame(const Image& a, const AtlasFrame& fa, const Image& b, const AtlasFrame& fb) {
  return fa.canvas_w == fb.canvas_w && fa.canvas_h == fb.canvas_h && a.channels == b.channels &&
         on_canvas(a, fa) == on_canvas(b, fb);
}

pfe::SheetFiles sheet_files(const std::string& root, const std::string& json, const std::string& png) {
  pfe::SheetFiles files;
  files.atlasJson = read_text(game_file(root, json));
  files.sheetPng = read_text(game_file(root, png));
  return files;
}

Image solid(int w, int h, uint8_t r, uint8_t g, uint8_t b) {
  Image image = Image::blank(w, h, 4);
  for (size_t i = 0; i < image.px.size(); i += 4) {
    image.px[i] = r;
    image.px[i + 1] = g;
    image.px[i + 2] = b;
    image.px[i + 3] = 255;
  }
  return image;
}

std::vector<uint8_t> grp_frame(const std::vector<std::vector<uint8_t>>& rows) {
  // A uint16 offset per row, relative to the frame's start, then the rows.
  size_t size = rows.size() * 2;
  for (const auto& r : rows) size += r.size();
  std::vector<uint8_t> frame(size);
  size_t cursor = rows.size() * 2;
  for (size_t i = 0; i < rows.size(); i++) {
    frame[i * 2] = uint8_t(cursor);
    frame[i * 2 + 1] = uint8_t(cursor >> 8);
    std::copy(rows[i].begin(), rows[i].end(), frame.begin() + std::ptrdiff_t(cursor));
    cursor += rows[i].size();
  }
  return frame;
}

std::vector<uint8_t> grp_file(int width, int height, const std::vector<uint8_t>& frame) {
  const size_t header = 6 + 8;
  std::vector<uint8_t> file(header + frame.size(), 0);
  file[0] = 1;
  file[2] = uint8_t(width);
  file[4] = uint8_t(height);
  file[8] = uint8_t(width);
  file[9] = uint8_t(height);
  file[10] = uint8_t(header);
  std::copy(frame.begin(), frame.end(), file.begin() + std::ptrdiff_t(header));
  return file;
}

/// A virtual address in a PE image as a file offset, for reading a table
/// the executable was built with.
bool pe_offset(const std::vector<uint8_t>& exe, uint32_t address, size_t& out) {
  auto u16 = [&](size_t at) { return uint32_t(exe[at]) | (uint32_t(exe[at + 1]) << 8); };
  auto u32 = [&](size_t at) { return u16(at) | (u16(at + 2) << 16); };
  if (exe.size() < 0x40 || exe[0] != 'M' || exe[1] != 'Z') return false;
  const size_t pe = u32(0x3C);
  if (pe + 24 > exe.size() || std::memcmp(&exe[pe], "PE\0\0", 4) != 0) return false;
  const uint32_t sections = u16(pe + 6);
  const size_t optional = pe + 24;
  const uint32_t image_base = u32(optional + 28);
  size_t table = optional + u16(pe + 20);
  const uint32_t rva = address - image_base;
  for (uint32_t i = 0; i < sections; i++, table += 40) {
    if (table + 40 > exe.size()) return false;
    const uint32_t size = std::max(u32(table + 8), u32(table + 16));
    const uint32_t start = u32(table + 12);
    if (rva >= start && rva < start + size) {
      out = size_t(u32(table + 20)) + (rva - start);
      return out < exe.size();
    }
  }
  return false;
}

double seconds_of(const std::vector<uint8_t>& wav) {
  WaveFormat f;
  return describe_wav(wav.data(), wav.size(), -1, f) ? f.duration() : -1.0;
}

double rounded(double v, int places) {
  const double scale = std::pow(10.0, places);
  return std::nearbyint(v * scale) / scale;
}

}  // namespace

// ------------------------------------------------------------ palette, GRP

// RF 4: the classic sprite decoder reads the run-length rows a mod's GRP has.
TEST(grp_decodes_a_hand_built_rle_frame) {
  // 4x2: row 0 a literal run of 4, row 1 skips 2 then repeats one index twice.
  const auto frame = grp_frame({{0x04, 10, 11, 12, 13}, {0x82, 0x42, 99}});
  std::unique_ptr<pf::Sprite> sprite(pf::Sprite::open_bytes(grp_file(4, 2, frame)));
  CHECK(sprite != nullptr);
  if (!sprite) return;
  CHECK_EQ(sprite->width(), 4);
  uint32_t palette[256];
  for (uint32_t i = 0; i < 256; i++) palette[i] = 0xff000000u | i;
  std::vector<uint32_t> out(8, 0);
  CHECK(sprite->draw_frame(0, palette, out.data()));
  CHECK_EQ(out[0] & 0xff, 10u);
  CHECK_EQ(out[3] & 0xff, 13u);
  CHECK_EQ(out[4], 0u);   // skipped: transparent
  CHECK_EQ(out[5], 0u);
  CHECK_EQ(out[6] & 0xff, 99u);
  CHECK_EQ(out[7] & 0xff, 99u);
}

// RF 5: a .ppl holds VGA values, and read as 8-bit they made every sprite dark.
TEST(a_six_bit_palette_is_scaled_to_full_brightness) {
  uint8_t vga[768] = {};
  vga[3] = 63;
  vga[4] = 32;
  uint8_t rgb[768];
  CHECK(palette_from_bytes(vga, sizeof vga, rgb));
  CHECK_EQ(int(rgb[3]), 255);
  CHECK_EQ(int(rgb[4]), 129);
  CHECK_EQ(int(rgb[5]), 0);
  CHECK(!palette_from_bytes(vga, 767, rgb));
}

// RF 6.
TEST(a_palette_that_is_already_eight_bit_is_left_alone) {
  uint8_t raw[768] = {};
  raw[3] = 200;
  raw[4] = 64;
  raw[5] = 10;
  uint8_t rgb[768];
  CHECK(pf_w2r_palette_from_bytes(raw, sizeof raw, rgb) == 1);
  CHECK_EQ(int(rgb[3]), 200);
  CHECK_EQ(int(rgb[4]), 64);
  CHECK_EQ(int(rgb[5]), 10);
}

// Not in RuneFoundry, which only read PCX: a mod replacing one has to write it.
TEST(a_pcx_written_reads_back_the_same) {
  const int w = 5, h = 3;   // odd, so the padded line is exercised
  std::vector<uint8_t> indices(size_t(w * h));
  for (size_t i = 0; i < indices.size(); i++) indices[i] = uint8_t(i < 6 ? 0xC5 : i * 17);
  uint8_t palette[768];
  for (int i = 0; i < 768; i++) palette[i] = uint8_t(255 - i % 256);
  const std::vector<uint8_t> file = encode_pcx(w, h, indices.data(), palette);
  CHECK(looks_like_pcx(file.data(), file.size()));

  Pcx pcx;
  std::string error;
  CHECK(decode_pcx(file.data(), file.size(), pcx, error));
  CHECK_EQ(pcx.width, w);
  CHECK_EQ(pcx.height, h);
  CHECK(pcx.indices == indices);
  CHECK(pcx.has_palette);
  CHECK(std::memcmp(pcx.palette, palette, 768) == 0);

  // Through the ABI, the pixels come out through the palette, opaque.
  char message[128] = {};
  pf_pcx* opened = pf_pcx_open(file.data(), file.size(), message, sizeof message);
  CHECK(opened != nullptr);
  std::vector<uint32_t> rgba(size_t(w * h));
  CHECK_EQ(pf_pcx_to_rgba(opened, nullptr, rgba.data(), rgba.size()), w * h);
  const uint8_t k = indices[7];
  CHECK_EQ(rgba[7], 0xff000000u | palette[k * 3] | (uint32_t(palette[k * 3 + 1]) << 8) |
                        (uint32_t(palette[k * 3 + 2]) << 16));
  pf_pcx_free(opened);

  const uint8_t junk[200] = {0x0A, 5, 0, 8};
  CHECK(!decode_pcx(junk, sizeof junk, pcx, error));
  CHECK(error.find("RLE") != std::string::npos);
}

// --------------------------------------------------------------- sounds

// RF 15: every name the table holds is a file in the game, and the Knight's
// lists have their known shape.
TEST(every_unit_sound_names_a_file_the_game_actually_has) {
  // The shape check needs no game.
  const auto knight = unit_sounds(6);
  auto count = [&](SoundKind kind) {
    return int(std::count_if(knight.begin(), knight.end(), [&](const UnitSound& s) { return s.kind == kind; }));
  };
  CHECK_EQ(count(SoundKind::Ready), 1);
  CHECK_EQ(count(SoundKind::Acknowledge), 4);
  CHECK_EQ(count(SoundKind::Select), 4);
  CHECK_EQ(count(SoundKind::Annoyed), 3);
  CHECK(std::any_of(knight.begin(), knight.end(), [](const UnitSound& s) {
    return s.kind == SoundKind::Acknowledge && std::string(s.file) == "Knyessr1.wav";
  }));

  const std::string root = data_root();
  if (root.empty()) return skip("no Remastered install");
  const SoundLibrary library(wav_paths(root));
  if (library.count() == 0) return skip("no sound files");

  int counted = 0;
  std::vector<std::string> missing;
  for (int unit = 0; unit < 58; unit++) {
    for (const UnitSound& s : unit_sounds(unit)) {
      counted++;
      if (library.find(s.file).empty()) missing.push_back(std::to_string(unit) + ": " + s.file);
    }
  }
  CHECK_EQ(missing.size(), size_t(0));
  for (size_t i = 0; i < missing.size() && i < 6; i++) std::printf("    missing %s\n", missing[i].c_str());
  CHECK(counted > 250);
}

// RF 88: the unit map, read as the game plays it, and the shapes that used
// to be missing.
TEST(every_sound_the_unit_map_names_is_a_file_the_game_ships) {
  const auto footman = unit_sounds(0);
  for (SoundKind kind : {SoundKind::Ready, SoundKind::Acknowledge, SoundKind::Select, SoundKind::Annoyed,
                         SoundKind::Help, SoundKind::Death}) {
    CHECK(std::any_of(footman.begin(), footman.end(), [&](const UnitSound& s) { return s.kind == kind; }));
  }
  const auto peasant = unit_sounds(2);
  CHECK(std::any_of(peasant.begin(), peasant.end(), [](const UnitSound& s) { return s.kind == SoundKind::WorkDone; }));

  // Race decides the file: the registry keeps two banks 0x163 apart.
  std::set<std::string> footman_files, grunt_files;
  for (const auto& s : footman) footman_files.insert(s.file);
  for (const auto& s : unit_sounds(1)) grunt_files.insert(s.file);
  CHECK(!grunt_files.empty());
  for (const auto& f : grunt_files) {
    CHECK(!footman_files.count(f));
    CHECK(f[0] == 'O');
  }

  CHECK_STR(voice_of(0x0C)->name, "Paladin");
  CHECK(voice_of(0x34) == voice_of(0x0C));   // Uther shares it
  CHECK(voice_of(0x32) == voice_of(0x06));   // Lothar rides a Knight
  CHECK_EQ(unit_sounds(4).size(), size_t(1));
  CHECK_STR(unit_sounds(4)[0].file, "Catyessr.wav");
  CHECK(!unit_sound_known(0x22));

  // The same through the ABI.
  CHECK_STR(pf_w2r_unit_voice(0x0C), "Paladin");
  CHECK_STR(pf_w2r_unit_voice_folder(0x1A), "Ships");
  CHECK_EQ(pf_w2r_unit_sound_count(4), 1);
  CHECK_EQ(pf_w2r_unit_sound_kind(0x37, 1), int(PF_W2R_SOUND_DEATH));

  const std::string root = data_root();
  if (root.empty()) return skip("no Remastered install");
  const SoundLibrary library(wav_paths(root));
  int total = 0;
  std::vector<std::string> missing;
  for (int unit = 0; unit < 110; unit++) {
    for (const auto& s : unit_sounds(unit)) {
      total++;
      if (library.find(s.file).empty()) missing.push_back(s.file);
    }
  }
  std::printf("    (%d sounds across %zu voices)\n", total, voices().size());
  CHECK_EQ(missing.size(), size_t(0));
}

// RF 89.
TEST(each_building_names_its_own_noise_and_the_races_differ) {
  CHECK(!unit_sound_known(kFirstBuildingType));
  CHECK(unit_sound_known(kFirstBuildingType - 1));
  CHECK_STR(building_sound(0x3A)->file, "Hfarm.wav");
  CHECK_STR(building_sound(0x5C)->file, "Mine.wav");
  for (int silent : {0x3C, 0x3D, 0x4A, 0x4B, 0x58, 0x5A, 0x64, 0x65, 0x66, 0x67, 0}) {
    CHECK(building_sound(silent) == nullptr);
  }
  CHECK_STR(building_sound(0x3B)->file, "Ofarm.wav");
  CHECK_EQ(building_sound(0x3B)->sound_id, 0x196);
  CHECK_EQ(building_sound(0x3B)->sound_id - building_sound(0x3A)->sound_id, 0x163);
  const std::pair<int, int> banks[] = {{0x3E, 0x3F}, {0x42, 0x43}, {0x44, 0x45}, {0x46, 0x47}, {0x50, 0x51}};
  for (const auto& pair : banks) {
    CHECK_EQ(building_sound(pair.second)->sound_id - building_sound(pair.first)->sound_id, 0x163);
  }
  CHECK_STR(building_sound(0x48)->file, building_sound(0x49)->file);
  CHECK_EQ(pf_w2r_building_sound_id(0x3B), 0x196);

  // The classic edition's path, from the same table.
  CHECK_STR(pf::unit_sound_path(0x3B, pf::kSoundReady, 0), "gamesfx/bldg/ofarm.wav");

  const std::string root = data_root();
  if (root.empty()) return skip("no Remastered install");
  const SoundLibrary library(wav_paths(root));
  std::set<std::string> named;
  for (const auto& s : building_sounds()) {
    CHECK(!library.find(s.file).empty());
    std::string low = s.file;
    for (char& c : low) c = char(std::tolower(static_cast<unsigned char>(c)));
    named.insert(low);
  }
  std::error_code ec;
  int on_disk = 0;
  for (fs::directory_iterator it(fs::path(root) / "Gamesfx/Bldg", ec), end; !ec && it != end; it.increment(ec)) {
    std::string name = it->path().filename().string();
    for (char& c : name) c = char(std::tolower(static_cast<unsigned char>(c)));
    if (name.size() < 4 || name.substr(name.size() - 4) != ".wav") continue;
    on_disk++;
    CHECK(named.count(name) == 1);   // every file in Gamesfx/Bldg belongs to a building
  }
  std::printf("    (%d files in Gamesfx/Bldg, %zu mapped)\n", on_disk, building_sounds().size());
}

// RF 118: every voiced unit asks only for files the game has.
TEST(every_unit_the_game_gives_a_voice_has_one_here) {
  const std::string root = data_root();
  if (root.empty()) return skip("no Remastered install");
  const SoundLibrary library(wav_paths(root));
  int silent = 0;
  for (int unit = 0; unit < 0x3A; unit++) {
    const auto named = unit_sounds(unit);
    for (const auto& s : named) CHECK(!library.find(s.file).empty());
    if (named.empty()) silent++;
  }
  std::printf("    (%d unit ids with no sound)\n", silent);
}

// RF 119: the two were swapped, which left Gamesfx/DeathWng unreachable and
// the Skeleton saying "yes, my lord".
TEST(deathwing_speaks_and_the_skeleton_does_not) {
  const auto deathwing = unit_sounds(0x23);
  CHECK(!deathwing.empty());
  for (const auto& s : deathwing) CHECK(std::string(s.file).rfind("De", 0) == 0);
  const auto skeleton = unit_sounds(0x37);
  CHECK_EQ(skeleton.size(), size_t(2));
  CHECK(std::any_of(skeleton.begin(), skeleton.end(),
                    [](const UnitSound& s) { return std::string(s.file) == "Skeleton Move.wav"; }));
  CHECK(std::any_of(skeleton.begin(), skeleton.end(), [](const UnitSound& s) {
    return std::string(s.file) == "Skeleton Death.wav" && s.kind == SoundKind::Death;
  }));
  // The classic path follows the same table: Deathwing's folder, not the Death Knight's.
  CHECK_STR(pf::unit_sound_path(0x23, pf::kSoundSelected, 0), "gamesfx/deathwng/dewhat1.wav");
}

// RF 151: the game ships duplicate names, so which one plays is a stated rule.
TEST(a_duplicated_sound_name_resolves_by_a_stated_rule) {
  const SoundLibrary sounds({
      "Sfx/Knwhat1.wav",
      "Gamesfx/Knight/a/Knwhat1.wav",
      "Gamesfx/Knight/Knwhat1.wav",
      "Gamesfx/Bravo/Tie.wav",
      "Gamesfx/Alpha/Tie.wav",
      "Art/hd/Ignored.wav",
  });
  CHECK_STR(sounds.find("Knwhat1.wav"), "Gamesfx/Knight/Knwhat1.wav");
  CHECK_STR(sounds.find("KNWHAT1.WAV"), "Gamesfx/Knight/Knwhat1.wav");
  CHECK_STR(sounds.find("Tie.wav"), "Gamesfx/Alpha/Tie.wav");
  CHECK(sounds.find("Ignored.wav").empty());
  int ambiguous = 0;
  for (const auto& c : sounds.collisions()) {
    if (c.file == "Knwhat1.wav") {
      CHECK_EQ(c.ignored.size(), size_t(2));
      CHECK(!c.ambiguous);
    }
    if (c.ambiguous) ambiguous++;
  }
  CHECK_EQ(ambiguous, 1);

  // The same through the ABI.
  const char* paths[] = {"Gamesfx/Bravo/Tie.wav", "Gamesfx/Alpha/Tie.wav"};
  pf_w2r_sound_library* lib = pf_w2r_sound_library_create(paths, 2);
  char found[64];
  CHECK(pf_w2r_sound_library_find(lib, "tie.WAV", found, sizeof found) > 0);
  CHECK_STR(found, "Gamesfx/Alpha/Tie.wav");
  CHECK_EQ(pf_w2r_sound_collision_ambiguous(lib, 0), 1);
  pf_w2r_sound_library_free(lib);

  const std::string root = data_root();
  if (root.empty()) return skip("no Remastered install");
  const SoundLibrary real(wav_paths(root));
  int real_ambiguous = 0;
  for (const auto& c : real.collisions()) {
    if (c.ambiguous) {
      real_ambiguous++;
      std::printf("    ambiguous: %s\n", c.file.c_str());
    }
    CHECK(c.chosen.find("/a/") == std::string::npos && c.chosen.find("New folder") == std::string::npos);
  }
  std::printf("    (%zu names, %zu duplicated)\n", real.count(), real.collisions().size());
  CHECK_EQ(real_ambiguous, 0);
}

// ------------------------------------------------------------------ WAV

// RF 34: the preview's Play button depends on every clip being plain PCM.
TEST(every_wav_the_game_ships_is_playable_pcm) {
  const std::string root = data_root();
  if (root.empty()) return skip("no Remastered install");
  int checked = 0;
  for (const std::string& rel : wav_paths(root)) {
    std::vector<uint8_t> data;
    CHECK(read_bytes(game_file(root, rel), data));
    CHECK(data.size() > 44);
    if (data.size() <= 44) continue;
    CHECK(std::memcmp(data.data(), "RIFF", 4) == 0);
    CHECK(std::memcmp(data.data() + 8, "WAVE", 4) == 0);
    CHECK(std::memcmp(data.data() + 12, "fmt ", 4) == 0);
    CHECK_EQ(int(data[20]) | (int(data[21]) << 8), 1);
    pf_wav_format format;
    const bool ok = pf_wav_describe(data.data(), data.size(), -1, &format) == 1;
    if (!ok) std::printf("    not describable: %s\n", rel.c_str());
    CHECK(ok);
    checked++;
  }
  std::printf("    (%d WAVs verified)\n", checked);
  CHECK(checked > 0);
}

// RF 90.
TEST(a_silent_clip_matches_the_one_it_replaces_and_the_games_format) {
  const auto silence = wav_silence(2.0, nullptr);
  WaveFormat f;
  CHECK(describe_wav(silence.data(), silence.size(), -1, f));
  CHECK_EQ(f.channels, 1);
  CHECK_EQ(f.sample_rate, 22050);
  CHECK_EQ(f.bits_per_sample, 16);
  CHECK(rounded(f.duration(), 3) == 2.0);
  CHECK_EQ(silence.size(), size_t(44 + 2 * 22050 * 2));
  CHECK(std::all_of(silence.begin() + 44, silence.end(), [](uint8_t b) { return b == 0; }));

  WaveFormat eight;
  eight.sample_rate = 11025;
  eight.bits_per_sample = 8;
  const auto eight_bit = wav_silence(1.0, &eight);
  CHECK(std::all_of(eight_bit.begin() + 44, eight_bit.end(), [](uint8_t b) { return b == 0x80; }));

  const auto none = wav_silence(0.0, nullptr);
  CHECK(describe_wav(none.data(), none.size(), -1, f) && f.data_bytes > 0);

  const std::string root = data_root();
  if (root.empty()) return skip("no Remastered install");
  std::vector<uint8_t> original;
  if (!read_bytes(game_file(root, "Speech/Hum_11_1.wav"), original)) return skip("no Speech/Hum_11_1.wav");
  WaveFormat shape, quiet_shape;
  CHECK(describe_wav(original.data(), original.size(), -1, shape));
  const auto quiet = wav_silence_like(original);
  CHECK(describe_wav(quiet.data(), quiet.size(), -1, quiet_shape));
  CHECK(rounded(shape.duration(), 1) == rounded(quiet_shape.duration(), 1));
  CHECK_EQ(shape.sample_rate, quiet_shape.sample_rate);
  CHECK_EQ(shape.channels, quiet_shape.channels);
  CHECK_EQ(shape.bits_per_sample, quiet_shape.bits_per_sample);

  int undescribable = 0;
  std::error_code ec;
  for (fs::directory_iterator it(fs::path(root) / "Speech", ec), end; !ec && it != end; it.increment(ec)) {
    if (it->path().extension() != ".wav") continue;
    std::vector<uint8_t> clip;
    read_bytes(it->path().string(), clip);
    if (!describe_wav(clip.data(), clip.size(), -1, f)) undescribable++;
  }
  CHECK_EQ(undescribable, 0);
}

// RF 93: a header read on its own showed a six-second fanfare as 0:00.
TEST(a_clip_read_header_only_still_reports_its_true_length) {
  WaveFormat format;
  format.bits_per_sample = 8;
  const auto clip = wav_silence(6.4, &format);
  CHECK(rounded(seconds_of(clip), 2) == 6.4);
  WaveFormat f;
  CHECK(describe_wav(clip.data(), 4096, (long long)clip.size(), f));
  CHECK(rounded(f.duration(), 2) == 6.4);
  CHECK(describe_wav(clip.data(), 4096, -1, f));
  CHECK(f.duration() < 1.0);
}

// RF 112.
TEST(a_silenced_clip_keeps_the_shape_of_what_it_replaced) {
  const std::string root = data_root();
  if (root.empty()) return skip("no Remastered install");
  std::string first;
  for (const auto& rel : wav_paths(root)) {
    if (rel.rfind("Sfx/", 0) == 0) {
      first = rel;
      break;
    }
  }
  if (first.empty()) return skip("no Sfx clips");
  std::vector<uint8_t> original;
  read_bytes(game_file(root, first), original);
  const auto quiet = wav_silence_like(original);
  CHECK(seconds_of(original) >= 0);
  CHECK(std::fabs(seconds_of(quiet) - seconds_of(original)) < 0.1);
  CHECK(std::all_of(quiet.begin() + 44, quiet.end(), [](uint8_t b) { return b == 0 || b == 128; }));
}

// RF 148.
TEST(holding_a_clip_longer_pads_it_and_never_cuts_it_short) {
  WaveFormat format;
  format.bits_per_sample = 8;
  auto tone = wav_silence(2.0, &format);
  for (size_t i = 44; i < 44 + 22050; i++) tone[i] = uint8_t(i % 2 == 0 ? 0x20 : 0xE0);
  CHECK(rounded(seconds_of(tone), 2) == 2.0);
  CHECK(rounded(seconds_of(wav_trimmed(tone)), 2) == 1.0);
  const auto held = wav_held_for(tone, 8.0);
  CHECK(rounded(seconds_of(held), 2) == 8.0);
  CHECK(rounded(seconds_of(wav_held_for(held, 5.0)), 2) == 5.0);
  CHECK(rounded(seconds_of(wav_held_for(tone, 0.25)), 2) == 1.0);
  CHECK(std::all_of(held.end() - 100, held.end(), [](uint8_t b) { return b == 0x80; }));

  // Through the ABI.
  size_t length = 0;
  uint8_t* out = pf_wav_held_for(tone.data(), tone.size(), 3.0, &length);
  pf_wav_format described;
  CHECK(pf_wav_describe(out, length, -1, &described) == 1);
  CHECK(rounded(pf_wav_duration(&described), 2) == 3.0);
  pf_buffer_free(out);
}

// RF 149: the game holds the act card while the fanfare plays.
TEST(the_act_fanfare_can_be_held_longer_to_keep_the_title_card_up) {
  const std::string root = data_root();
  if (root.empty()) return skip("no Remastered install");
  for (const char* campaign : {"human", "orc"}) {
    const MediaCue cue = fanfare_cue(campaign);
    std::vector<uint8_t> original;
    if (!read_bytes(game_file(root, cue.files[0].path), original)) return skip("no fanfare");
    WaveFormat shape, held_shape;
    CHECK(describe_wav(original.data(), original.size(), -1, shape));
    const auto held = wav_held_for(original, 9.0);
    CHECK(describe_wav(held.data(), held.size(), -1, held_shape));
    std::printf("    (%s: %.1fs -> %.1fs)\n", cue.files[0].path.c_str(), shape.duration(), held_shape.duration());
    CHECK(rounded(held_shape.duration(), 1) == 9.0);
    CHECK_EQ(shape.sample_rate, held_shape.sample_rate);
    CHECK_EQ(shape.bits_per_sample, held_shape.bits_per_sample);
    CHECK(seconds_of(wav_trimmed(original)) <= shape.duration());
  }
}

// RF 97: a track left out of the list is a track nobody can replace.
TEST(every_music_track_names_a_file_the_game_ships) {
  const auto cues = music_cues();
  CHECK_EQ(cues.size(), size_t(19));
  std::vector<std::string> named;
  for (const auto& cue : cues) {
    for (const auto& file : cue.files) named.push_back(file.path);
  }
  CHECK_EQ(named.size(), size_t(33));

  const std::string root = data_root();
  if (root.empty()) return skip("no Remastered install");
  for (const auto& path : named) CHECK(file_exists(game_file(root, path)));
  std::error_code ec;
  int on_disk = 0;
  for (fs::directory_iterator it(fs::path(root) / "Music", ec), end; !ec && it != end; it.increment(ec)) {
    if (it->path().extension() != ".wav") continue;
    on_disk++;
    const std::string rel = "Music/" + it->path().filename().string();
    const bool listed = std::any_of(named.begin(), named.end(), [&](const std::string& n) {
      return n.size() == rel.size() && std::equal(n.begin(), n.end(), rel.begin(), [](char a, char b) {
               return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
             });
    });
    if (!listed) std::printf("    left out: %s\n", rel.c_str());
    CHECK(listed);
  }
  CHECK_EQ(on_disk, 33);
}

// ------------------------------------------------------------ campaigns

// RF 76: the naming differs between the base game and the expansion, so it
// is checked against disk.
TEST(every_campaign_mission_points_at_files_that_exist) {
  CHECK_STR(mission_map_path(*find_campaign("xorc"), 3), "Campaign/XOrc/2XORC03.PUD");
  CHECK_STR(mission_speech_path(*find_campaign("xhuman"), 2, 1), "Speech/War2x/Hum2_1.wav");
  CHECK_STR(mission_speech_path(*find_campaign("orc"), 12, 2), "Speech/Orc_12_2.wav");
  CHECK_EQ(mission_exe_slot(*find_campaign("orc"), 2), 3);
  CHECK_EQ(mission_exe_slot(*find_campaign("xhuman"), 1), 28);

  const std::string root = data_root();
  if (root.empty()) return skip("no Remastered install");
  Strings strings;
  if (!strings.load(root)) return skip("no Strings/enUS.json");
  int missions = 0, pages = 0;
  for (const Campaign& c : campaigns()) {
    for (int m = 1; m <= c.mission_count; m++) {
      missions++;
      CHECK(file_exists(game_file(root, mission_map_path(c, m))));
      CHECK(strings.has(mission_name_key(c, m)));
      CHECK(strings.has(mission_objectives_key(c, m)));
      CHECK(strings.has(mission_summary_key(c, m)));
      const auto page_list = mission_pages(c, m, &Strings::has_key, &strings);
      CHECK(!page_list.empty());
      for (int p : page_list) {
        pages++;
        const std::string speech = mission_speech_path(c, m, p);
        if (!file_exists(game_file(root, speech))) std::printf("    no speech: %s\n", speech.c_str());
        CHECK(file_exists(game_file(root, speech)));
      }
    }
  }
  CHECK_EQ(missions, 52);
  std::printf("    (%d missions, %d briefing pages)\n", missions, pages);
}

// RF 95: Tides gives act 1 four missions and act 2 three; the table was read,
// not guessed.
TEST(acts_cover_every_mission_in_the_uneven_split_the_game_uses) {
  for (const char* campaign : {"human", "orc", "xhuman", "xorc"}) {
    std::vector<int> covered;
    for (int act = 1; act <= kActs; act++) {
      const auto missions = missions_in_act(campaign, act);
      CHECK(!missions.empty());
      for (size_t i = 1; i < missions.size(); i++) CHECK_EQ(missions[i - 1] + 1, missions[i]);
      covered.insert(covered.end(), missions.begin(), missions.end());
    }
    CHECK_EQ(covered.size(), size_t(kCampaignMissions));
    CHECK_EQ(covered.front(), 1);
    CHECK_EQ(covered.back(), kCampaignMissions);
  }
  CHECK_EQ(missions_in_act("human", 1).size(), size_t(4));
  CHECK_EQ(missions_in_act("human", 2).size(), size_t(3));
  CHECK_EQ(missions_in_act("xhuman", 1).size(), size_t(3));
  CHECK_EQ(missions_in_act("xhuman", 4).size(), size_t(5));
  CHECK_STR(act_range("human", 2), "missions 5 to 7");
  char range[32];
  CHECK(pf_w2r_act_range("human", 2, range, sizeof range) > 0);
  CHECK_STR(range, "missions 5 to 7");
  CHECK_EQ(pf_w2r_act_of("xorc", 14), 4);
}

// RF 96: read out of 0x52ab81, prefix + "_finale_" + page, counting up.
TEST(a_campaigns_closing_screen_is_found_text_and_speech_together) {
  const std::string root = data_root();
  if (root.empty()) return skip("no Remastered install");
  Strings strings;
  if (!strings.load(root)) return skip("no Strings/enUS.json");
  const std::map<std::string, int> expected = {{"human", 1}, {"orc", 1}, {"xhuman", 2}, {"xorc", 3}};
  for (const Campaign& c : campaigns()) {
    const int pages = epilogue_pages(c, &Strings::has_key, &strings);
    CHECK_EQ(pages, expected.at(c.id));
    for (int p = 1; p <= pages; p++) {
      CHECK(strings.has(epilogue_key(c, p)));
      CHECK(file_exists(game_file(root, epilogue_speech_path(c, p))));
    }
  }
}

// RF 85: the sketch sheet numbers a race's two campaigns rather than naming
// them, and the act title key is spelled unlike the frame.
TEST(every_campaigns_artwork_and_act_names_are_where_we_say) {
  const std::string root = data_root();
  if (root.empty()) return skip("no Remastered install");
  const auto sketches = load_atlas(game_file(root, kSketchAtlas));
  const auto maps = load_atlas(game_file(root, kMapsAtlas));
  Strings strings;
  if (!sketches || !maps || !strings.load(root)) return skip("no campaign sheets");
  for (const Campaign& c : campaigns()) {
    Picture sketch, hovered;
    CHECK(sketch_picture(c.id, sketch) && sketch_hovered_picture(c.id, hovered));
    AtlasFrame plain, lit;
    CHECK(sketches->frame(sketch.frame, plain));
    CHECK(sketches->frame(hovered.frame, lit));
    CHECK_EQ(plain.rect.w, 720);
    CHECK_EQ(plain.rect.h, 1200);
    CHECK_EQ(lit.rect.w, plain.rect.w);
    CHECK_EQ(lit.rect.h, plain.rect.h);
    for (int act = 1; act <= kActs; act++) {
      Picture map;
      CHECK(act_picture(c.id, act, map));
      AtlasFrame frame;
      CHECK(maps->frame(map.frame, frame));
      CHECK_EQ(frame.rect.w, 1500);
      CHECK_EQ(frame.rect.h, 1100);
      const std::string key = act_title_key(c.id, act);
      CHECK(strings.has(key));
      CHECK(!strings.get(key).empty());

      // The whole-file pictures, while here.
      Picture background, briefing;
      CHECK(act_background_picture(c.id, act, background) && !background.in_sheet());
      CHECK(file_exists(game_file(root, background.image)));
      CHECK(briefing_picture(c.id, act, briefing));
      CHECK(file_exists(game_file(root, briefing.image)));
    }
  }
  CHECK_STR(strings.get(act_title_key("human", 1)), "The Shores of Lordaeron");
  CHECK(strings.get(act_title_key("orc", 1)) != strings.get(act_title_key("human", 1)));
  for (const Picture& p : game_pictures()) CHECK(file_exists(game_file(root, p.image)));
}

// RF 99: the orc pair is numbered the other way to the human pair.
TEST(each_campaigns_picture_is_its_own_frame) {
  const std::map<std::string, std::string> expected = {
      {"human", "sketch_human1"}, {"xhuman", "sketch_human2"}, {"orc", "sketch_orc2"}, {"xorc", "sketch_orc1"}};
  std::set<std::string> used;
  for (const auto& [campaign, frame] : expected) {
    Picture sketch, lit;
    CHECK(sketch_picture(campaign, sketch));
    CHECK(sketch_hovered_picture(campaign, lit));
    CHECK_STR(sketch.frame, frame);
    CHECK_STR(lit.frame, frame + "_hovered");
    used.insert(sketch.frame);
    used.insert(lit.frame);
  }
  CHECK_EQ(used.size(), size_t(8));

  const std::string root = data_root();
  if (root.empty()) return skip("no Remastered install");
  const auto atlas = load_atlas(game_file(root, kSketchAtlas));
  if (!atlas) return skip("no sketch sheet");
  for (const auto& frame : used) CHECK(atlas->has(frame));
}

// RF 113: replacing one half alone leaves the author's art in one state and
// the game's in the other.
TEST(a_campaign_picture_comes_as_a_pair) {
  for (const char* campaign : {"human", "orc", "xhuman", "xorc"}) {
    Picture plain, lit;
    CHECK(sketch_picture(campaign, plain) && sketch_hovered_picture(campaign, lit));
    CHECK(plain.frame != lit.frame);
    CHECK_STR(lit.frame, plain.frame + "_hovered");
    CHECK_STR(plain.image, lit.image);
    CHECK_STR(plain.atlas, lit.atlas);
  }
  pf_w2r_pictures* pictures = pf_w2r_pictures_campaign("xorc");
  CHECK(pictures != nullptr);
  CHECK_EQ(pf_w2r_pictures_count(pictures), 2 + 3 * kActs);
  CHECK_STR(pf_w2r_picture_frame(pictures, 0), "sketch_orc1");
  pf_w2r_pictures_free(pictures);
  CHECK(pf_w2r_pictures_campaign("elves") == nullptr);
}

// RF 116: what the card draws is a 240 pixel thumbnail, and that is what
// used to be exported.
TEST(campaign_art_comes_out_at_the_size_the_game_has_it) {
  const std::string root = data_root();
  if (root.empty()) return skip("no Remastered install");
  const auto atlas = load_atlas(game_file(root, kSketchAtlas));
  Image sheet;
  if (!atlas || !load_image(game_file(root, kSketchImage), sheet)) return skip("no sketch sheet");
  Picture picture;
  sketch_picture("human", picture);
  AtlasFrame frame;
  CHECK(atlas->frame(picture.frame, frame));
  CHECK(frame.rect.w > 240);
  const Image cut = cut_image(sheet, frame.rect);
  const auto png = encode_image(cut);
  Image back;
  CHECK(decode_image(png.data(), png.size(), back));
  CHECK_EQ(back.width, frame.rect.w);
  CHECK_EQ(back.height, frame.rect.h);
  CHECK(back.px == cut.px);
}

// RF 117: composing the two halves separately gave two sheets, each with one
// change, and writing both to one path kept only the second.
TEST(both_halves_of_a_campaign_picture_survive_being_written) {
  const std::string root = data_root();
  if (root.empty()) return skip("no Remastered install");
  const auto atlas = load_atlas(game_file(root, kSketchAtlas));
  Image sheet;
  if (!atlas || !load_image(game_file(root, kSketchImage), sheet)) return skip("no sketch sheet");
  Picture plain, lit;
  sketch_picture("human", plain);
  sketch_hovered_picture("human", lit);
  AtlasFrame one, two;
  CHECK(atlas->frame(plain.frame, one) && atlas->frame(lit.frame, two));

  Image after = sheet;
  const Image red = solid(16, 16, 255, 0, 0), blue = solid(16, 16, 0, 0, 255);
  replace_frames(after, {{&red, one.rect}, {&blue, two.rect}});
  const auto png = encode_image(after);
  Image written;
  CHECK(decode_image(png.data(), png.size(), written));
  CHECK_EQ(written.width, sheet.width);
  CHECK_EQ(written.height, sheet.height);
  CHECK(!same_area(sheet, written, one.rect));
  CHECK(!same_area(sheet, written, two.rect));
  int checked = 0;
  for (const auto& f : atlas->frames()) {
    if (f.name == plain.frame || f.name == lit.frame) continue;
    if (f.rect.x + f.rect.w > sheet.width || f.rect.y + f.rect.h > sheet.height) continue;
    CHECK(same_area(sheet, written, f.rect));
    if (++checked == 20) break;
  }
  std::printf("    (2 frames written, %d others untouched)\n", checked);
}

// ------------------------------------------------------- sprite index

// RF 18: which sprite a unit uses is compiled in; where a sprite's art comes
// from is this file.
TEST(a_sprite_can_be_pointed_at_another_sprites_art_and_put_back) {
  CHECK_STR(SpriteIndex::describe("art/unit/human/knight.grp"), "Human / knight");
  const std::string root = data_root();
  if (root.empty()) return skip("no Remastered install");
  const auto stock = load_index(root);
  if (!stock) return skip("no sprites.json");
  const auto mine = stock->clone();
  CHECK(mine->paths().size() > 100);
  CHECK(mine->changed_from(*stock).empty());

  const std::string knight = "art/unit/human/knight.grp", ogre = "art/unit/orc/knight.grp";
  SpriteSource before, other, now;
  CHECK(mine->source(knight, before) && mine->source(ogre, other));
  CHECK(before.atlas != other.atlas || before.prefix != other.prefix);
  CHECK(mine->remap(knight, ogre, nullptr));
  CHECK(mine->source(knight, now));
  CHECK(now.atlas == other.atlas && now.prefix == other.prefix);
  const auto changed = mine->changed_from(*stock);
  CHECK_EQ(changed.size(), size_t(1));
  if (!changed.empty()) CHECK_STR(changed[0], knight);
  CHECK(mine->restore_from(*stock, knight));
  CHECK(mine->source(knight, now));
  CHECK(now.atlas == before.atlas && now.prefix == before.prefix);
  CHECK(mine->changed_from(*stock).empty());
  std::string json, image;
  CHECK(mine->atlas("forest", "human_common", json, image));

  // An untouched index writes back to the same document.
  const std::string text = stock->to_json();
  const auto again = SpriteIndex::parse(text.data(), text.size(), nullptr);
  CHECK(again && again->changed_from(*stock).empty());
}

// RF 17: picking a sprite means its own art, not whatever its entry points
// at now; and chaining an icon swap must not carry the previous one along.
TEST(a_swap_is_always_made_from_the_games_own_art) {
  const std::string root = data_root();
  if (root.empty()) return skip("no Remastered install");
  const auto stock = load_index(root);
  if (!stock) return skip("no sprites.json");
  const auto mine = stock->clone();
  const std::string knight = "art/unit/human/knight.grp", ogre = "art/unit/orc/knight.grp";
  SpriteSource knight_art, ogre_art, now;
  stock->source(knight, knight_art);
  stock->source(ogre, ogre_art);
  mine->remap(knight, ogre, stock.get());
  CHECK(mine->source(knight, now) && now.prefix == ogre_art.prefix);
  mine->remap(knight, knight, stock.get());
  CHECK(mine->source(knight, now) && now.prefix == knight_art.prefix && now.atlas == knight_art.atlas);
  CHECK(mine->changed_from(*stock).empty());

  const auto face_stock = load_atlas(game_file(root, kIconFacePath));
  if (!face_stock) return skip("no portrait sheet");
  const auto face = face_stock->clone();
  Rect two, nine;
  CHECK(icon_rect(*face_stock, "", "forest", 2, two));
  icon_remap(*face, "", 2, 9, face_stock.get());
  icon_remap(*face, "", 9, 2, face_stock.get());
  CHECK(icon_rect(*face, "", "forest", 9, nine));
  CHECK(nine == two);
}

// RF 141: the rock is forest and swamp; winter and the expansion swamp are
// separate sprites, which is the usual first surprise.
TEST(a_sprite_knows_its_seasonal_twins) {
  const std::string root = data_root();
  if (root.empty()) return skip("no Remastered install");
  const auto index = load_index(root);
  if (!index) return skip("no sprites.json");
  const auto family = index->family("art/unit/other/rock.grp");
  auto has = [](const std::vector<std::string>& v, const char* p) { return std::find(v.begin(), v.end(), p) != v.end(); };
  CHECK(has(family, "art/unit/other/s_rock.grp"));
  CHECK(has(family, "art/unit/other/x_rock.grp"));
  CHECK(has(index->family("art/unit/other/s_rock.grp"), "art/unit/other/rock.grp"));
  CHECK(index->family("art/unit/human/knight.grp").empty());
  int families = 0;
  for (const auto& p : index->paths()) families += index->family(p).empty() ? 0 : 1;
  std::printf("    (%d of %zu sprites have twins)\n", families, index->paths().size());
  CHECK(families > 0);
}

// RF 105: counting alone found one of the runestone's six frames.
TEST(a_frames_extra_drawings_come_with_it) {
  const std::string root = data_root();
  if (root.empty()) return skip("no Remastered install");
  const auto atlas = load_atlas(game_file(root, "Art/hd/unit/units_common_forest_sprites.json"));
  if (!atlas) return skip("no units_common_forest_sprites.json");
  const auto rock = atlas->sequence("rock_");
  CHECK_EQ(rock.size(), size_t(6));
  if (rock.size() != 6) return;
  CHECK_STR(rock[0].name, "rock_0");
  CHECK(std::any_of(rock.begin(), rock.end(), [](const AtlasFrame& f) { return f.name == "rock_0_f4"; }));
  const auto again = atlas->sequence("rock_");
  for (size_t i = 0; i < rock.size(); i++) CHECK_STR(again[i].name, rock[i].name);
  const auto plain = atlas->sequence("cannon_");
  CHECK(plain.size() > 1);
  for (const auto& f : plain) CHECK(f.name.find("_f") == std::string::npos);

  // The C ABI gives the same run, as indices.
  pf_w2r_atlas* handle = nullptr;
  {
    const std::string text = read_text(game_file(root, "Art/hd/unit/units_common_forest_sprites.json"));
    handle = pf_w2r_atlas_open(text.data(), text.size(), nullptr);
  }
  int indices[16];
  CHECK_EQ(pf_w2r_atlas_sequence(handle, "rock_", nullptr, indices, 16), 6);
  CHECK_STR(pf_w2r_atlas_frame_name(handle, indices[0]), "rock_0");
  pf_w2r_atlas_free(handle);
}

// The hd_art reader and the writer's table describe every frame alike, so
// the classic renderer and a mod's rewrite never disagree about a frame.
TEST(the_frame_table_matches_the_hd_readers_view_and_survives_writing) {
  const std::string root = data_root();
  if (root.empty()) return skip("no Remastered install");
  const std::string path = game_file(root, "Art/hd/unit/units_common_forest_sprites.json");
  const std::string text = read_text(path);
  const auto atlas = SpriteAtlas::parse(text.data(), text.size(), nullptr);
  pf::HdAtlas theirs, ours;
  if (!atlas || !pf::parse_hd_atlas(text.data(), text.size(), theirs)) return skip("no atlas");
  atlas->to_hd(ours);
  CHECK_EQ(ours.width, theirs.width);
  CHECK_EQ(ours.height, theirs.height);
  CHECK_EQ(ours.frames.size(), theirs.frames.size());
  std::map<std::string, const pf::HdFrame*> by_key;
  for (const auto& f : theirs.frames) by_key[f.key] = &f;
  int differ = 0;
  for (const auto& f : ours.frames) {
    const auto it = by_key.find(f.key);
    if (it == by_key.end() || it->second->x != f.x || it->second->y != f.y || it->second->w != f.w ||
        it->second->h != f.h || it->second->offset_x != f.offset_x || it->second->offset_y != f.offset_y ||
        it->second->source_w != f.source_w || it->second->source_h != f.source_h) {
      differ++;
    }
  }
  CHECK_EQ(differ, 0);

  // Written and read back, every frame is where it was.
  const std::string written = atlas->to_json();
  const auto back = SpriteAtlas::parse(written.data(), written.size(), nullptr);
  CHECK(back != nullptr);
  if (!back) return;
  CHECK(changed_frames(*back, *atlas).empty());
  CHECK_EQ(back->width(), atlas->width());
  CHECK(written.find("\r\n  \"frames\": {") != std::string::npos);
}

// ------------------------------------------------------------- icons

// RF 16: the portrait code reads word[0x008C6308 + type * 16]. If a patch
// moves or changes the table, this is what says so.
TEST(the_unit_to_icon_table_still_says_what_we_think) {
  CHECK_EQ(icon_for_unit(0), 2);   // the Footman wears the helmet
  CHECK_EQ(icon_for_unit(2), 0);   // not the Peasant
  const std::string root = data_root();
  if (root.empty()) return skip("no Remastered install");
  std::vector<uint8_t> exe;
  if (!read_bytes((fs::path(root).parent_path() / "Warcraft II.exe").string(), exe)) return skip("no executable");
  size_t offset = 0;
  if (!pe_offset(exe, kIconTableAddress, offset)) return skip("table address not in the executable");
  int mismatches = 0;
  for (int unit = 0; unit < icon_unit_count(); unit++) {
    const size_t at = offset + size_t(unit) * kIconTableStride;
    if (at + 2 > exe.size()) break;
    const int live = int(exe[at]) | (int(exe[at + 1]) << 8);
    if (live != icon_for_unit(unit)) {
      mismatches++;
      std::printf("    unit %d: exe %d, ours %d\n", unit, live, icon_for_unit(unit));
    }
  }
  CHECK_EQ(mismatches, 0);
}

// RF 19: a portrait is swapped by changing what a frame reads from.
TEST(an_icon_can_be_pointed_at_another_icons_art_and_put_back) {
  const std::string root = data_root();
  if (root.empty()) return skip("no Remastered install");
  const auto stock = load_atlas(game_file(root, kIconFacePath));
  if (!stock) return skip("no portrait sheet");
  const auto mine = stock->clone();
  CHECK(icon_ids(*mine, "").size() > 100);
  CHECK(icon_changed(*mine, "", *stock).empty());
  Rect peasant, ogre, now, swamp2, swamp9;
  CHECK(icon_rect(*mine, "", "forest", 2, peasant) && icon_rect(*mine, "", "forest", 9, ogre));
  CHECK(peasant != ogre);
  CHECK_EQ(icon_remap(*mine, "", 2, 9, nullptr), 4);
  CHECK(icon_rect(*mine, "", "forest", 2, now) && now == ogre);
  CHECK(icon_rect(*mine, "", "swamp", 2, swamp2) && icon_rect(*mine, "", "swamp", 9, swamp9) && swamp2 == swamp9);
  const auto changed = icon_changed(*mine, "", *stock);
  CHECK_EQ(changed.size(), size_t(1));
  if (!changed.empty()) CHECK_EQ(changed[0], 2);
  icon_restore(*mine, "", *stock, 2);
  CHECK(icon_rect(*mine, "", "forest", 2, now) && now == peasant);
  CHECK(icon_changed(*mine, "", *stock).empty());
  CHECK(icon_rect(*mine, "", "forest", 117, now));   // Upgrade Swords' icon
}

// RF 86: read without the suffix every mask frame parsed as id "team", so the
// sheet came back empty and swaps silently left the mask alone.
TEST(the_team_colour_mask_is_addressable_and_stays_greyscale) {
  const std::string root = data_root();
  if (root.empty()) return skip("no Remastered install");
  const auto mask = load_atlas(game_file(root, kIconMaskPath));
  const auto face = load_atlas(game_file(root, kIconFacePath));
  Image sheet;
  if (!mask || !face || !load_image(game_file(root, kIconMaskImagePath), sheet)) return skip("no mask sheet");
  CHECK(icon_ids(*mask, "").empty());
  const auto ids = icon_ids(*mask, kIconTeamSuffix);
  CHECK(!ids.empty());
  CHECK(icon_ids(*face, "").size() > ids.size());
  Rect shape;
  CHECK(icon_rect(*mask, kIconTeamSuffix, kIconTilesets[0], ids[0], shape));
  CHECK_EQ(shape.w, 207);
  CHECK_EQ(shape.h, 171);
  CHECK_EQ(sheet.channels, 1);

  // A mask swap really moves the mask's frames: the fix over RuneFoundry.
  const auto swapped = mask->clone();
  if (ids.size() > 1) {
    CHECK_EQ(icon_remap(*swapped, kIconTeamSuffix, ids[0], ids[1], mask.get()), 4);
    Rect a, b;
    CHECK(icon_rect(*swapped, kIconTeamSuffix, kIconTilesets[0], ids[0], a));
    CHECK(icon_rect(*mask, kIconTeamSuffix, kIconTilesets[0], ids[1], b));
    CHECK(a == b);
  }

  fill_frames(sheet, 0, {shape});
  const auto png = encode_image(sheet);
  Image after;
  CHECK(decode_image(png.data(), png.size(), after));
  CHECK_EQ(after.width, sheet.width);
  CHECK_EQ(after.height, sheet.height);
  CHECK_EQ(after.channels, 1);
  bool black = true;
  for (int y = shape.y; y < shape.y + shape.h; y++) {
    for (int x = shape.x; x < shape.x + shape.w; x++) black = black && after.px[size_t(y) * after.stride() + size_t(x)] == 0;
  }
  CHECK(black);
}

// RF 87: a picture of the wrong size and shape, into one sheet that has to
// keep its size.
TEST(importing_a_picture_leaves_the_sheet_the_size_the_game_expects) {
  const std::string root = data_root();
  if (root.empty()) return skip("no Remastered install");
  const auto atlas = load_atlas(game_file(root, kIconFacePath));
  Image sheet;
  if (!atlas || !load_image(game_file(root, kIconFaceImagePath), sheet)) return skip("no portrait sheet");
  const auto ids = icon_ids(*atlas, "");
  std::vector<Rect> frames;
  for (const char* tileset : kIconTilesets) {
    Rect r;
    if (icon_rect(*atlas, "", tileset, ids[0], r)) frames.push_back(r);
  }
  CHECK_EQ(frames.size(), size_t(4));
  CHECK(!image_fits(64, 64, frames[0].w, frames[0].h));
  const Image red = solid(64, 64, 255, 0, 0);
  Image after = sheet;
  std::vector<std::pair<const Image*, Rect>> parts;
  for (const Rect& r : frames) parts.emplace_back(&red, r);
  replace_frames(after, parts);
  const auto png = encode_image(after);
  Image written;
  CHECK(decode_image(png.data(), png.size(), written));
  CHECK_EQ(written.width, sheet.width);
  CHECK_EQ(written.height, sheet.height);
  Rect other;
  CHECK(icon_rect(*atlas, "", kIconTilesets[0], ids[1], other));
  CHECK(!same_area(sheet, written, frames[0]));
  CHECK(same_area(sheet, written, other));
}

// ------------------------------------------------------- the export grid

namespace {

struct PeonSheets {
  std::string root, era, prefix, atlas_group, json, png;
  std::unique_ptr<SpriteIndex> index;
};

bool find_sprite(const std::string& root, const char* tail, const char* era_wanted, PeonSheets& out) {
  out.index = load_index(root);
  if (!out.index) return false;
  for (const auto& p : out.index->paths()) {
    if (p.size() >= std::strlen(tail) && p.compare(p.size() - std::strlen(tail), std::strlen(tail), tail) == 0) {
      SpriteSource s;
      if (!out.index->source(p, s)) return false;
      out.root = root;
      out.prefix = s.prefix;
      out.atlas_group = s.atlas;
      out.era = era_wanted ? era_wanted : out.index->eras().front();
      if (!out.index->atlas(out.era, s.atlas, out.json, out.png)) return false;
      return file_exists(game_file(root, out.json)) && file_exists(game_file(root, out.png));
    }
  }
  return false;
}

}  // namespace

TEST(the_grid_is_a_row_per_facing_where_the_count_allows) {
  int c = 0, r = 0;
  grid_shape(65, c, r);
  CHECK(c == 13 && r == 5);
  grid_shape(5, c, r);
  CHECK(c == 5 && r == 1);
  grid_shape(6, c, r);
  CHECK(c == 6 && r == 1);
  CHECK_STR(pfe::spriteStem("peon_"), "peon");

  // The sidecar as RuneFoundry's System.Text.Json wrote it, escapes and all.
  const std::string json = pfe::spriteSidecarJson("art/unit/orc/peon.grp", "orc_common", "peon_", 72, 72, 13, 5, 65,
                                                  "peon.png", std::nullopt, 0);
  CHECK(json.rfind("{\r\n  \"sprite\": \"art/unit/orc/peon.grp\",\r\n", 0) == 0);
  CHECK(json.find("  \"canvas\": {\r\n    \"w\": 72,\r\n    \"h\": 72\r\n  },\r\n") != std::string::npos);
  CHECK(json.find("\"mask\": null,") != std::string::npos);
  CHECK(json.find("Straight (non-premultiplied) alpha.\"\r\n}") != std::string::npos);
  CHECK(pfe::spriteSidecarJson("a'b+c", "", "", 0, 0, 0, 0, 0, "\xC3\xA9", std::string("x"), 0)
            .find("\"a\\u0027b\\u002Bc\"") != std::string::npos);
}

// RF 91: whatever the round trip does to the pixels, untouched it must do
// nothing at all.
TEST(a_unit_exported_to_a_grid_and_imported_back_is_the_same_unit) {
  const std::string root = data_root();
  if (root.empty()) return skip("no Remastered install");
  PeonSheets peon;
  if (!find_sprite(root, "peon.grp", nullptr, peon)) return skip("no peon sheet");
  const pfe::SheetFiles files = sheet_files(root, peon.json, peon.png);
  TempDir folder;
  pfe::SpriteExport exported;
  std::string error;
  CHECK(pfe::exportSpriteFolder(folder.path, "art/unit/orc/peon.grp", peon.atlas_group, peon.prefix, files, exported,
                                error));
  if (!error.empty()) std::printf("    %s\n", error.c_str());
  CHECK_EQ(exported.frames, 65);
  CHECK_EQ(exported.columns, 13);
  CHECK_EQ(exported.rows, 5);
  CHECK(fs::exists(exported.sheet));

  pfe::SpriteImport imported;
  CHECK(pfe::importSpriteFolder(folder.path, peon.prefix, files, imported, error));
  std::printf("    (repacked to %d x %d, %s)\n", imported.width, imported.height, imported.grew ? "grown" : "no growth");
  CHECK_EQ(imported.frames, 65);
  CHECK_EQ(imported.width, 8076);
  CHECK(imported.height <= 8192);

  const auto before = SpriteAtlas::parse(files.atlasJson.data(), files.atlasJson.size(), nullptr);
  const auto after = SpriteAtlas::parse(imported.atlasJson.data(), imported.atlasJson.size(), nullptr);
  Image old_sheet, new_sheet;
  CHECK(decode_image(reinterpret_cast<const uint8_t*>(files.sheetPng.data()), files.sheetPng.size(), old_sheet));
  CHECK(decode_image(reinterpret_cast<const uint8_t*>(imported.sheetPng.data()), imported.sheetPng.size(), new_sheet));
  int moved = 0, compared = 0;
  for (const AtlasFrame& was : before->sequence(peon.prefix)) {
    AtlasFrame now;
    CHECK(after->frame(was.name, now));
    if (now.rect != was.rect) moved++;
    CHECK_EQ(now.canvas_w, was.canvas_w);
    CHECK(now.rect.w <= was.rect.w && now.rect.h <= was.rect.h);
    if (!same_frame(old_sheet, was, new_sheet, now)) std::printf("    %s does not survive\n", was.name.c_str());
    else compared++;
  }
  std::printf("    (%d frames identical, %d moved in the sheet)\n", compared, moved);
  CHECK_EQ(compared, 65);
  CHECK(moved > 0);
}

// RF 92: dropping the file to get one unit back would throw away the other
// seventeen, so the game's art is packed in afresh.
TEST(one_units_art_goes_back_without_disturbing_the_sheet_it_shares) {
  const std::string root = data_root();
  if (root.empty()) return skip("no Remastered install");
  PeonSheets peon;
  if (!find_sprite(root, "human/peon.grp", nullptr, peon)) return skip("no peasant sheet");
  const pfe::SheetFiles stock = sheet_files(root, peon.json, peon.png);
  TempDir folder;
  pfe::SpriteExport exported;
  pfe::SpriteImport imported;
  std::string error;
  CHECK(pfe::exportSpriteFolder(folder.path, "art/unit/human/peon.grp", peon.atlas_group, peon.prefix, stock,
                                exported, error));
  CHECK(pfe::importSpriteFolder(folder.path, peon.prefix, stock, imported, error));

  const auto stock_atlas = SpriteAtlas::parse(stock.atlasJson.data(), stock.atlasJson.size(), nullptr);
  const auto mod_atlas = SpriteAtlas::parse(imported.atlasJson.data(), imported.atlasJson.size(), nullptr);
  const auto changed = changed_frames(*mod_atlas, *stock_atlas);
  CHECK(!changed.empty());
  for (const auto& name : changed) CHECK(name.rfind(peon.prefix, 0) == 0);

  pfe::SheetFiles mine;
  mine.atlasJson = imported.atlasJson;
  mine.sheetPng = imported.sheetPng;
  pfe::SpriteImport restored;
  CHECK(pfe::restoreSprite(peon.prefix, mine, stock, restored, error));
  const auto after = SpriteAtlas::parse(restored.atlasJson.data(), restored.atlasJson.size(), nullptr);
  Image old_sheet, new_sheet;
  CHECK(decode_image(reinterpret_cast<const uint8_t*>(stock.sheetPng.data()), stock.sheetPng.size(), old_sheet));
  CHECK(decode_image(reinterpret_cast<const uint8_t*>(restored.sheetPng.data()), restored.sheetPng.size(), new_sheet));
  int wrong = 0, others = 0;
  for (const AtlasFrame& was : stock_atlas->frames()) {
    AtlasFrame now;
    if (!after->frame(was.name, now) || !same_frame(old_sheet, was, new_sheet, now)) wrong++;
    if (was.name.rfind(peon.prefix, 0) != 0) others++;
  }
  std::printf("    (restored %d frames, %d other frames left alone)\n", restored.frames, others);
  CHECK_EQ(wrong, 0);
  CHECK(others > 500);
}

// RF 109: all six of the runestone's pictures, not just the numbered one.
TEST(sprite_art_survives_export_and_import) {
  const std::string root = data_root();
  if (root.empty()) return skip("no Remastered install");
  PeonSheets rock;
  if (!find_sprite(root, "art/unit/other/rock.grp", "forest", rock)) return skip("no rock sheet");
  const pfe::SheetFiles files = sheet_files(root, rock.json, rock.png);
  TempDir folder;
  pfe::SpriteExport written;
  std::string error;
  CHECK(pfe::exportSpriteFolder(folder.path, "art/unit/other/rock.grp", rock.atlas_group, rock.prefix, files, written,
                                error));
  CHECK_EQ(written.frames, 6);
  CHECK(fs::exists(folder.path / pfe::kSpriteSidecar));
  pfe::SpriteImport result;
  CHECK(pfe::importSpriteFolder(folder.path, rock.prefix, files, result, error));
  CHECK_EQ(result.frames, 6);
  CHECK(!result.sheetPng.empty());
  const auto rebuilt = SpriteAtlas::parse(result.atlasJson.data(), result.atlasJson.size(), nullptr);
  CHECK(rebuilt && rebuilt->sequence(rock.prefix).size() == 6);
}

// RF 110: the prefix is the only link back to the sprite a folder came from,
// so the refusal says which sprite and what the prefix is.
TEST(importing_onto_the_wrong_sprite_explains_itself) {
  const std::string root = data_root();
  if (root.empty()) return skip("no Remastered install");
  PeonSheets rock, peon;
  if (!find_sprite(root, "art/unit/other/rock.grp", "forest", rock)) return skip("no rock sheet");
  if (!find_sprite(root, "art/unit/orc/peon.grp", nullptr, peon)) return skip("no peon");
  const pfe::SheetFiles files = sheet_files(root, rock.json, rock.png);
  TempDir folder;
  pfe::SpriteExport written;
  std::string error;
  CHECK(pfe::exportSpriteFolder(folder.path, "art/unit/other/rock.grp", rock.atlas_group, rock.prefix, files, written,
                                error));
  pfe::SpriteImport result;
  CHECK(!pfe::importSpriteFolder(folder.path, peon.prefix, files, result, error));
  std::printf("    (%s)\n", error.c_str());
  CHECK(error.find("art/unit/other/rock.grp") != std::string::npos);
  CHECK(error.find("prefix") != std::string::npos);

  TempDir empty;
  CHECK(!pfe::importSpriteFolder(empty.path, peon.prefix, files, result, error));
  CHECK(error.find("frames.json is not in that folder") == 0);
}

// RF 142: the rock's group names a different sheet in each season, and is
// drawn in some of them only.
TEST(art_exported_once_is_imported_into_every_season) {
  const std::string root = data_root();
  if (root.empty()) return skip("no Remastered install");
  const auto index = load_index(root);
  if (!index) return skip("no sprites.json");
  SpriteSource source;
  CHECK(index->source("art/unit/other/rock.grp", source));
  CHECK_STR(source.prefix, "rock_");
  std::set<std::string> jsons;
  std::vector<std::string> images;
  int with_art = 0;
  for (const auto& era : index->eras()) {
    std::string json, image;
    if (!index->atlas(era, source.atlas, json, image)) continue;
    jsons.insert(json);
    images.push_back(image);
    const auto atlas = load_atlas(game_file(root, json));
    if (atlas && !atlas->sequence(source.prefix).empty()) with_art++;
  }
  CHECK(jsons.size() > 1);
  CHECK_EQ(std::set<std::string>(images.begin(), images.end()).size(), images.size());
  CHECK(with_art > 0 && with_art < int(index->eras().size()));
  std::printf("    (%d of %zu seasons draw the rock)\n", with_art, index->eras().size());

  TempDir root_dir;
  { std::ofstream(root_dir.path / pfe::kSpriteSidecar) << "{}"; }
  for (const auto& era : index->eras()) {
    const auto found = pfe::spriteArtFolder(root_dir.path, era, int(jsons.size()));
    CHECK(found && *found == root_dir.path);
  }
  fs::create_directories(root_dir.path / "winter");
  { std::ofstream(root_dir.path / "winter" / pfe::kSpriteSidecar) << "{}"; }
  CHECK(pfe::spriteArtFolder(root_dir.path, "winter", int(jsons.size())) == root_dir.path / "winter");
  CHECK(pfe::spriteArtFolder(root_dir.path, "forest", int(jsons.size())) == root_dir.path);
}

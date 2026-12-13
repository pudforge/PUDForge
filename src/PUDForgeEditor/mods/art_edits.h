#pragma once

// What the Icons, Sprites and Media workspaces write (docs/MOD_PROJECTS.md 3.6; RuneFoundry's IconsView, SpritesView,
// GameArtView and MediaListView): each action reads the project's copy of a sheet or a file (the game's when the project
// has none), changes it in memory with the core's pixel and frame-table code (w2r_atlas.h, w2r_media.h), and gives back
// the files to write. The workspace writes them as one step of the project's history, so this half has no window and
// no history in it, and has tests.
//
// C++17: compiled into pf_tests as well as the editor library.

#include <filesystem>
#include <string>
#include <vector>

#include "mods/mod_project.h"
#include "mods/project_data.h"
#include "pudforge/pudforge.h"

namespace pfe::mods {

// A file an action writes into the project.
struct ArtWrite {
    std::string path;   // game path
    std::string bytes;
};

// Writes them (a file that is the game's own again is dropped, DAT-88). False with `error` at the first that fails.
bool writeArt(ModProject& project, const GameFiles& game, const std::vector<ArtWrite>& writes, std::string& error);

// A picture as RGBA (straight alpha, red first), the way the app draws it.
struct RgbaPicture {
    int width = 0, height = 0;
    std::vector<uint32_t> pixels;  // red in the low byte
};
bool pictureFromImage(const pf_w2r_image* image, RgbaPicture& out);

// ------------------------------------------------------------------ icons

// The icons the game's portrait sheet has, in number order.
std::vector<int> iconIds(const ModProject& project, const GameFiles& game);
// "Peasant, Peon": the units that draw the icon; empty when none does.
std::string iconUnits(int id);
// The icon whose art icon `id` now draws (itself unless swapped), by the face sheet's frames.
int iconDrawnBy(const ModProject& project, const GameFiles& game, int id);
// The project's icons that differ from the game's (a swap, or new pixels).
std::vector<int> changedIcons(const ModProject& project, const GameFiles& game);

// Icon `id` draws icon `from`'s art in all four tilesets, face and team colour.
bool iconUseArt(const ModProject& project, const GameFiles& game, int id, int from, std::vector<ArtWrite>& out, std::string& error);
// Icon `id` back to the game's: its frames, and the game's pixels where it stands.
bool iconRestore(const ModProject& project, const GameFiles& game, int id, std::vector<ArtWrite>& out, std::string& error);
// A picture (PNG bytes) drawn into icon `id`'s own place in every tileset; `mask` the team-colour sheet (grey).
bool iconReplacePicture(const ModProject& project, const GameFiles& game, int id, const std::string& png, bool mask, std::vector<ArtWrite>& out,
                        std::string& error);
// The portrait sheets as the project has them, read once (the face sheet is a 20 MB PNG), to cut icons out of.
class IconSheets {
  public:
    IconSheets() = default;
    ~IconSheets();
    IconSheets(const IconSheets&) = delete;
    IconSheets& operator=(const IconSheets&) = delete;
    bool load(const ModProject& project, const GameFiles& game, std::string& error);
    bool loaded() const { return face_ && faceImage_; }
    // Icon `id` as it draws now in one tileset (0 forest to 3 the expansion's swamp), face or team colour.
    bool picture(int id, int tileset, bool mask, RgbaPicture& out) const;

  private:
    void clear();
    pf_w2r_atlas *face_ = nullptr, *mask_ = nullptr;
    pf_w2r_image *faceImage_ = nullptr, *maskImage_ = nullptr;
};

// ------------------------------------------------------------------ sprites

struct SpriteEntry {
    std::string path;   // the classic path, "art/unit/orc/peon.grp"
    std::string label;  // "Orc / peon"
    std::string group, prefix;
};
// Every sprite Art/hd/sprites.json lists (the project's copy, else the game's), in its order.
std::vector<SpriteEntry> listSprites(const ModProject& project, const GameFiles& game);
// The seasons ("forest", "winter", ...).
std::vector<std::string> spriteEras(const ModProject& project, const GameFiles& game);
// The four files of a sprite's group in an era (json, png, mask json, mask png); empty paths where there are none.
std::vector<std::string> spriteFiles(const ModProject& project, const GameFiles& game, const SpriteEntry& sprite, const std::string& era);
// The sprite's frames as the grid an export writes, from the project's sheets, in one era. False: no art there.
bool spriteGrid(const ModProject& project, const GameFiles& game, const SpriteEntry& sprite, const std::string& era, RgbaPicture& out, int& frames);
// The sprite's art differs from the game's in some era.
bool spriteChanged(const ModProject& project, const GameFiles& game, const SpriteEntry& sprite);

// Export art: the grid of one era into `folder` (with frames.json). `written`: what it holds, English.
bool exportSprite(const ModProject& project, const GameFiles& game, const SpriteEntry& sprite, const std::string& era,
                  const std::filesystem::path& folder, std::string& written, std::string& error);
// Import art: an exported folder into every era that draws the sprite (each era's own subfolder first). `report`: what
// went where, English.
bool importSprite(const ModProject& project, const GameFiles& game, const SpriteEntry& sprite, const std::filesystem::path& folder,
                  std::vector<ArtWrite>& out, std::vector<std::string>& report, std::string& error);
// The game's art back, in every era, leaving the sheet's other sprites alone.
bool restoreSprite(const ModProject& project, const GameFiles& game, const SpriteEntry& sprite, std::vector<ArtWrite>& out, std::string& error);

// ------------------------------------------------------------------ media

enum class MediaKind { Picture, Movie, Music, Sound };

struct MediaItem {
    MediaKind kind = MediaKind::Picture;
    std::string group;  // English: "Game pictures", "Music", "Human campaign"
    std::string label;  // English
    std::string note;   // English; empty: none
    std::string path;   // the file a replacement writes (for a picture in a sheet: the sheet)
    std::string frame, atlas;  // a picture in a sheet: its frame, and the frame table; empty: a whole file
};
// What a mod can replace: the game's pictures, movies, music (each recording its own row) and the campaigns' sound
// cues.
std::vector<MediaItem> listMedia();
// The project has its own copy of the item's file.
bool mediaChanged(const ModProject& project, const MediaItem& item);
// A picture as it shows now (cut out of its sheet).
bool mediaPicture(const ModProject& project, const GameFiles& game, const MediaItem& item, RgbaPicture& out);
// A replacement from a file the user chose: a picture scaled to the size and format the game has it (into its sheet
// frame when it is one), a sound or a movie copied as it is (a sound must be plain PCM WAV, all the game plays).
bool mediaReplace(const ModProject& project, const GameFiles& game, const MediaItem& item, const std::filesystem::path& source,
                  std::vector<ArtWrite>& out, std::string& error);
// For a picture in a sheet the game's pixels back into the project's sheet; for a whole file nothing to write (the
// workspace removes the override).
bool mediaRestore(const ModProject& project, const GameFiles& game, const MediaItem& item, std::vector<ArtWrite>& out, std::string& error);

}  // namespace pfe::mods

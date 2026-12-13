#pragma once

// A .w2mod (RuneFoundry's ModPackage): an ordinary zip holding
//   mod.json         the manifest
//   preview.png      the cover, if there is one
//   files/<path>     the payload, mirroring x86/Data
// Renaming one to .zip and looking inside is a supported thing to do. The zip and the hashes are the core's
// (w2r_zip.h, w2r_hash.h); this reads and writes the files.

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "mods/format_release.h"
#include "mods/mod_manifest.h"
#include "mods/mod_project.h"

struct pf_zip;

namespace pfe::mods {

bool readWholeFile(const std::filesystem::path& file, std::vector<uint8_t>& out);
std::string sha256Hex(const uint8_t* data, size_t length);
// A file's hash a piece at a time, so a large movie is not held whole. False when it cannot be read.
bool sha256File(const std::filesystem::path& file, std::string& hex);

// A shipped .pud decides its own tech tree, so it leaves the build carrying an ALOW section whether or not it
// arrived with one; without it the map takes the build restrictions of whichever campaign mission it replaces, which
// belong to another map. A map that has one is shipped exactly as it is, unless it is RuneFoundry's own open section,
// which locks everything (overrides/w2r_alow_fanout.cpp). The section added is what the game's fanout seeds a game
// that is no campaign with: everything allowed (RuneFoundry's PudFile.EnsureAllow, with its blocks put right).
bool isMapPath(std::string_view relativePath);
std::vector<uint8_t> ensureAllow(const std::vector<uint8_t>& pud);
// A map's ALOW section on its bytes, the rest of the file untouched (RuneFoundry's PudFile.ReadAllow, WriteAllow,
// RemoveAllow): the six blocks of 16 players in pf_map_allow's order. Read is false without a section of the size the
// game takes; write replaces one in place or adds it after UDTA; remove gives back the map as it was without one.
bool readAllow(const std::vector<uint8_t>& pud, uint32_t arrays[96]);
std::vector<uint8_t> writeAllow(const std::vector<uint8_t>& pud, const uint32_t arrays[96]);
std::vector<uint8_t> removeAllow(const std::vector<uint8_t>& pud);
// The players a person plays (OWNR 5), in order: the ones a mission's restrictions are lifted for.
std::vector<int> humanPlayers(const std::vector<uint8_t>& pud);

struct ModPackage {
    static constexpr const char* kExtension = ".w2mod";
    static constexpr const char* kManifestEntry = "mod.json";
    static constexpr const char* kPreviewEntry = "preview.png";
    static constexpr const char* kFilePrefix = "files/";
    // One payload file at most, so a malformed or hostile package cannot fill the disk.
    static constexpr long long kMaxEntrySize = 2LL * 1024 * 1024 * 1024;

    ModManifest manifest;
    std::filesystem::path sourcePath;

    // Opens and validates (a mod from a newer release is refused here, with the reason).
    static bool open(const std::filesystem::path& file, ModPackage& out, std::string& error);
    static bool openMemory(const uint8_t* bytes, size_t length, ModPackage& out, std::string& error);

    bool hasPreview() const;
    bool readPreview(std::vector<uint8_t>& out) const;
    // One payload file to `destination`, its hash checked before it takes the destination's place, so a failure
    // cannot leave a half-written file where the game expects real content.
    bool extractFile(const ModFileEntry& file, const std::filesystem::path& destination, std::string& error) const;
    // Every payload against its manifest size and hash, writing nothing.
    std::vector<std::string> verifyPayload() const;

  private:
    int entryIndex(const std::string& name) const;
    std::shared_ptr<pf_zip> zip_;
};

// Writes a package from (game path, file on disk) pairs. Hashes and sizes are taken here, of the bytes written, so
// the manifest and the payload cannot disagree; `manifest` comes back as written. `release` is the stamp
// ("builtWith"), kModFormatRelease but in tests.
bool writeModPackage(const std::filesystem::path& destination, ModManifest& manifest,
                     const std::vector<std::pair<std::string, std::filesystem::path>>& files, const std::vector<uint8_t>* preview,
                     std::string& error, const std::function<void(const std::string&)>& progress = nullptr,
                     const std::string& release = kModFormatRelease);

// Builds a project's .w2mod (RuneFoundry's ModProject.Build). `gameRoot` and `vault` fill the stock hashes; pass the
// vault whenever there is one, because after Save & test the game folder holds this mod's own files.
bool buildModPackage(const ModProject& project, const std::filesystem::path& destination, const std::filesystem::path* gameRoot,
                     const Vault* vault, ModManifest& built, std::string& error,
                     const std::function<void(const std::string&)>& progress = nullptr, const std::string& release = kModFormatRelease);

}  // namespace pfe::mods

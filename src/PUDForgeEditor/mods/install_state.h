#pragma once

// state.json in the vault: what the loader believes is in the game folder (RuneFoundry's InstallState). Shared with
// RuneFoundry while both are installed, so it is read and written in RuneFoundry's shape, schema 1, key for key.
// Load order is the list order: later mods win, as the list reads top to bottom.

#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace pfe::mods {

struct AppliedFile {
    std::string path;
    std::string moddedSha256;                    // what the mod wrote; a different file on disk means something else changed it
    std::optional<std::string> originalSha256;   // the stock file displaced; none when the mod added the file
    bool hadOriginal = false;                    // false: removing the mod deletes the file rather than restoring it
};

struct InstalledMod {
    std::string id;
    std::string name;
    std::string version;
    std::string author;
    std::string description;
    std::string builtWith;  // empty for mods from 0.6.2 and earlier
    std::string addedUtc;   // as .NET wrote the DateTime
    bool enabled = true;    // a disabled mod keeps its package and writes nothing
    std::vector<std::string> providedPaths;
};

struct InstallState {
    static constexpr int kCurrentSchema = 1;

    int schema = kCurrentSchema;
    std::string gameRoot;
    std::vector<InstalledMod> mods;
    // Keyed by game path, compared without case (Windows paths), kept in file order.
    std::vector<std::pair<std::string, AppliedFile>> applied;
    std::vector<std::pair<std::string, std::string>> owners;  // path -> mod id

    InstalledMod* find(std::string_view id);
    const AppliedFile* appliedFile(std::string_view path) const;
    const std::string* owner(std::string_view path) const;

    std::string toJson() const;
    // False with `error` when the text is not a state file; the vault's originals are still there to repair from.
    static bool fromJson(std::string_view text, InstallState& out, std::string& error);

    // A missing file is a fresh state; an unreadable one is an error, never silently a fresh state, because it is the
    // only record of what to restore.
    static bool load(const std::filesystem::path& file, InstallState& out, std::string& error);
    // Through a new file beside it ("state.json.tmp"), so a crash mid-save cannot lose the record. On Windows the new
    // file replaces the old one's contents (RuneFoundry's File.Replace): the file keeps its permissions, so a state the
    // elevated helper saved stays one the ordinary program can save. A save that fails says so and leaves no temp file.
    bool save(const std::filesystem::path& file, std::string& error) const;
};

}  // namespace pfe::mods

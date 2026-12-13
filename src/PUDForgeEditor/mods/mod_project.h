#pragma once

// A mod project: a .w2proj file and its content folder (RuneFoundry's ModProject).
//
// The project is a folder, not a database. Beside the .w2proj is a content folder that mirrors the game's x86/Data;
// a file in it is an override. So the project diffs, syncs and edits with ordinary tools: a PNG dropped in with the
// file manager is in the mod. Rules, objectives and thresholds are in the .w2proj.
//
// Versioning (RuneFoundry's rule, kept): a .w2proj from an older release opens, is upgraded in memory, and is written
// only after the author agrees (commitUpgrade keeps "<name>.w2proj.<old>.bak"); one from a newer release is refused
// and left untouched. The text written is RuneFoundry 0.6.5's for the same project, plus "writtenBy", with the stamp
// kModFormatRelease. Keys this build does not know are kept on save in a current-format file (StarDraft's PRJ-5) and
// dropped from an older one, as RuneFoundry dropped them.

#include <filesystem>
#include <map>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "json.h"
#include "mods/mod_manifest.h"
#include "mods/project_migrations.h"
#include "mods/scenario_rules.h"
#include "mods/vault.h"

namespace pfe::mods {

// The install's x86/Data, given the install's root (the folder with x86 in it, RuneFoundry's GameInstall.Root).
std::filesystem::path gameDataFolder(const std::filesystem::path& gameRoot);

struct ModProject {
    static constexpr int kCurrentSchema = 1;
    static constexpr const char* kExtension = ".w2proj";
    static constexpr int kDestroyAll = 0x0100;  // the game's objective "destroy every enemy"

    int schema = kCurrentSchema;
    // The release that last saved the file, as the file says until it is saved here. Empty: 0.6.2 or earlier.
    std::string editorVersion;
    std::string id;
    std::string name;
    std::string version = "1.0.0";
    std::string author;
    std::string description;
    std::string website;
    std::string contentFolder = "content";  // relative to the project file
    std::string previewImage;               // the cover picture, relative to the project file
    std::string lastGameRoot;               // so reopening does not mean finding the game again
    // Campaign slots (the executable's numbers, 0-51) and the game's objective id each should use instead of its own.
    SlotNumbers objectives;
    // Threshold words by slot, for a counter objective.
    SlotNumbers thresholds;
    // The author's own rules by mission slot. Beside objectives, not in them: a slot with both decides twice, which
    // the editor stops.
    SlotRules scenarios;
    // Keys this build does not read, kept from a current-format file.
    std::vector<JsonField> otherFields;

    std::filesystem::path projectPath;  // absolute

    std::filesystem::path projectDirectory() const { return projectPath.parent_path(); }
    std::filesystem::path contentRoot() const;

    // A new project at `projectPath` (made absolute), with a content folder of its own, "<stem>-content": every
    // project used to share "content" beside itself, so a second project in one folder opened holding the first one's
    // files. Writes the file and makes the folder.
    static bool create(const std::filesystem::path& projectPath, const std::string& name, ModProject& out, std::string& error);
    // What opening a file would involve, writing nothing.
    static bool checkUpgrade(const std::filesystem::path& projectPath, ProjectUpgradeCheck& out, std::string& error);
    // Opens a project of any earlier release, upgraded in memory; nothing is written. A caller that asks first calls
    // checkUpgrade, then this, then commitUpgrade. A project from a newer release is refused.
    static bool load(const std::filesystem::path& projectPath, ModProject& out, std::string& error);

    // Writes an upgraded project, keeping the file as it was beside it ("name.w2proj.0.6.2-or-earlier.bak") so the
    // older program can still open the copy.
    bool commitUpgrade(std::filesystem::path& backup, std::string& error);
    // Stamps the project with kModFormatRelease and writes it. (RuneFoundry saved inside setScenario; here the
    // document decides when, with the save question.)
    bool save(std::string& error);
    std::string toJson() const;

    std::optional<int> objectiveFor(int slot) const { return findSlot(objectives, slot); }
    bool setObjective(int slot, std::optional<int> objective);  // true when it changed anything
    std::optional<int> thresholdFor(int slot) const { return findSlot(thresholds, slot); }
    bool setThreshold(int slot, std::optional<int> threshold);
    const ScenarioRules* scenarioFor(int slot) const { return findSlot(scenarios, slot); }
    // Nothing, or empty rules, removes the slot's rules.
    bool setScenario(int slot, const ScenarioRules* rules);
    bool wantsDestroyAll(int slot) const { return objectiveFor(slot) == kDestroyAll; }
    bool setDestroyAll(int slot, bool on) { return setObjective(slot, on ? std::optional<int>(kDestroyAll) : std::nullopt); }

    // A game path's file in the content folder; false with `error` when the path is not safe.
    bool resolveContentPath(std::string_view relativePath, std::filesystem::path& full, std::string& error) const;
    bool hasOverride(std::string_view relativePath) const;
    // Every override as a game path, sorted without case.
    std::vector<std::string> enumerateOverrides() const;
    bool importOverride(std::string_view relativePath, const std::filesystem::path& source, std::string& error);
    bool writeOverride(std::string_view relativePath, const std::string& bytes, std::string& error);
    // Removes the file and the folders it leaves empty, up to the content folder.
    bool removeOverride(std::string_view relativePath, std::string& error);

    // Takes the game's own copy of a file into the project. The vault's original comes first: while a mod is
    // applied, the game folder holds that mod's version, and starting from it builds one mod on another's work.
    bool seedFromGame(std::string_view relativePath, const std::filesystem::path& gameRoot, const Vault* vault, std::string& error);

    // Overrides whose bytes are the game's own, which change nothing. Compared with the vault's original where there
    // is one, never with what the game folder holds now: once a mod is applied that is the mod's file, and every
    // override would look identical to stock. A file applied with no original was added by a mod, so it is not stock.
    std::vector<std::string> findUnchangedOverrides(const std::filesystem::path& gameRoot, const Vault* vault,
                                                    const std::set<std::string>* appliedPaths = nullptr) const;

    // The manifest a build starts from: identity, rules, and a file entry per override with its stock hash (from the
    // vault where it has the file) or isNew. Hashes and sizes of the payload are the build's. With no game, the
    // entries carry neither and "builtAgainst" is lastGameRoot.
    ModManifest buildManifest(const std::filesystem::path* gameRoot, const Vault* vault) const;

  private:
    // Hashes already taken, by path, size and write time: the overrides list asks again on every redraw, and hashing
    // a 5 MB image to say "identical to stock" is most of that work.
    struct CachedHash {
        uintmax_t size = 0;
        std::filesystem::file_time_type written;
        std::string sha;
    };
    std::string hashOf(const std::filesystem::path& file) const;
    mutable std::map<std::filesystem::path, CachedHash> hashes_;
};

}  // namespace pfe::mods

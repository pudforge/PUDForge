#pragma once

// The reconcile, as a plan (RuneFoundry's ModInstaller.Apply, the deciding half).
//
// Installing and uninstalling are not two operations: the plan works out which mod should own every file given the
// enabled mods, compares that with what the state says is on disk, and lists the difference. Enabling, disabling,
// switching, adding and removing a mod are then all the same operation, which is what keeps the "removing a mod
// restores the original bytes exactly" promise simple enough to be sure of. One mod is enabled at a time
// (Installer::setOnlyEnabled): with several, which one owns a file depends on what else is on and in what order.
//
// The plan reads the disk only through PlanFacts, so it is the same in the program, in the elevated helper and in a
// test; install_apply.* carries it out.

#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "mods/install_state.h"
#include "mods/mod_manifest.h"

namespace pfe::mods {

// A game path an enabled mod provides, and the file it wants there.
struct DesiredFile {
    std::string modId;
    ModFileEntry entry;
};
using DesiredFiles = std::vector<std::pair<std::string, DesiredFile>>;  // by normalised game path, sorted without case

// What the enabled mods (in load order: a later one wins a path) want on disk. `manifests` are the enabled mods'
// packages by mod id; a mod with none is left out (its package went missing: the caller warns).
DesiredFiles desiredFiles(const InstallState& state, const std::vector<std::pair<std::string, const ModManifest*>>& manifests);

// What the disk holds, asked by game path.
struct PlanFacts {
    std::function<bool(const std::string& path)> gameHas;                       // a file at that game path
    std::function<std::optional<std::string>(const std::string& path)> gameSha;  // its hash (only for pathsToHash's)
    std::function<bool(const std::string& path)> vaultHas;                       // the vault keeps the stock copy
};

enum class PlanAction {
    Restore,     // no enabled mod claims it and the game had a file there: the kept stock copy goes back
    Delete,      // no enabled mod claims it and a mod added it: it goes
    KeepModded,  // a restore with no kept copy: the modded file stays rather than deleting game content (a warning)
    Write,       // an enabled mod's file goes in
};

struct PlanStep {
    PlanAction action = PlanAction::Write;
    std::string path;  // the game path, as the state keys it
    // Write:
    std::string modId;
    ModFileEntry entry;
    bool hadOriginal = false;                // the game had a file there before any mod
    bool storeOriginal = false;              // the file there now is stock and goes to the vault first
    std::optional<std::string> originalSha;  // the stock hash, when an earlier apply recorded it (else the vault's)
    bool drifted = false;                    // the stock file is not the one the mod was built against
};

struct InstallPlan {
    std::vector<PlanStep> steps;  // the restores and deletes first, then the writes, each by path
    int upToDate = 0;             // desired files already on disk as the mod wrote them
};

// The game paths whose hashes the plan asks for: a file that may be up to date already, and a stock file to check
// against the hash its mod was built against. Hashed before planning, all at once (hashing.h).
std::vector<std::string> pathsToHash(const InstallState& state, const DesiredFiles& desired, const std::function<bool(const std::string&)>& gameHas);

InstallPlan planInstall(const InstallState& state, const DesiredFiles& desired, const PlanFacts& facts);

}  // namespace pfe::mods

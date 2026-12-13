#pragma once

// The mod library and the game folder (RuneFoundry's GameInstall, ModInstaller and ElevatedApply): adding a package,
// carrying out the reconcile's plan (install_plan.h) on a folder with rollback, Verify, and the request file the
// elevated helper works from. The same code runs in the program, in `PUDForge --mod-apply` and in the tests, which
// use a fake game folder and a vault in a temporary folder.
//
// An apply either finishes or puts everything back. Each game file it replaces or deletes is first moved aside
// beside itself ("<name>.pudforge-undo"); a stock file stored in the vault by this apply is dropped again; a kept
// original that a restore made unnecessary is deleted only after the state is saved. So a failure, a cancel or a
// state that cannot be saved leaves the game folder, the vault and state.json as they were.

#include <atomic>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "mods/install_plan.h"
#include "mods/install_state.h"
#include "mods/vault.h"

namespace pfe::mods {

// A Warcraft II Remastered install. The moddable content is the loose files under <root>/x86/Data; <root>/Data is
// Battle.net's storage, never touched.
struct GameFolder {
    std::filesystem::path root;

    std::filesystem::path dataRoot() const { return root / "x86" / "Data"; }
    std::filesystem::path executable() const { return root / "x86" / "Warcraft II.exe"; }

    // The install's root, x86 or x86/Data (made the root). False with the reason when it is not an install.
    static bool open(const std::filesystem::path& folder, GameFolder& out, std::string& error);
    // A game path's file; false when the path is not safe.
    bool resolve(std::string_view relativePath, std::filesystem::path& full, std::string& error) const;
    // Writing into Program Files needs rights the program does not hold; tried for real (a file made and deleted in
    // x86/Data), because an install's permissions can go either way.
    bool canWrite(std::string& error) const;
};

struct ApplyProgress {
    int done = 0, total = 0;
    std::string path;
};

struct ApplyResult {
    bool succeeded = true;
    bool cancelled = false;
    std::string failureMessage;
    int filesWritten = 0, filesRestored = 0, filesDeleted = 0;
    std::vector<std::string> warnings;
    bool didNothing() const { return filesWritten == 0 && filesRestored == 0 && filesDeleted == 0; }
};

class Installer {
public:
    Installer(GameFolder game, Vault vault) : game_(std::move(game)), vault_(std::move(vault)) {}

    // Reads state.json (none yet is an empty library). False with the reason when it is unreadable: it is the only
    // record of what to restore, so it is never quietly taken as empty.
    bool load(std::string& error);
    // Again from disk: after the elevated helper, a different process, applied something.
    bool reload(std::string& error) { return load(error); }
    bool save(std::string& error) const;

    const GameFolder& game() const { return game_; }
    const Vault& vault() const { return vault_; }
    const InstallState& state() const { return state_; }
    InstallState& state() { return state_; }

    // Takes a package into the library: checked whole (manifest and every payload's hash) before anything is copied,
    // then copied into the vault. Touches no game file: apply() does that. Adding a mod again keeps whether it is on.
    bool addPackage(const std::filesystem::path& package, std::string& modId, std::string& error);
    // Drops a mod from the library; its files come off the game folder at the next apply.
    void removeMod(std::string_view modId);
    // One mod on, or none (vanilla).
    void setOnlyEnabled(const std::string* modId);
    // The mod on now, or null: vanilla.
    const InstalledMod* activeMod() const;

    // Brings the game folder in line with the enabled mod. `cancel` is read between files.
    ApplyResult apply(const std::function<void(const ApplyProgress&)>& progress = nullptr, const std::atomic<bool>* cancel = nullptr);
    // Every mod off, then apply. The library stays.
    ApplyResult restoreVanilla(const std::function<void(const ApplyProgress&)>& progress = nullptr) {
        setOnlyEnabled(nullptr);
        return apply(progress);
    }
    // What on disk no longer matches what was written (a game patch, a hand edit, a missing vault copy).
    std::vector<std::string> verify() const;

private:
    GameFolder game_;
    Vault vault_;
    InstallState state_;
};

// The elevated helper's request and its answer (RuneFoundry's ElevatedApply). The request goes in a file rather than
// on the command line: paths carry quotes, and an argument is visible to anything that lists processes.
struct ApplyRequest {
    std::string gameRoot, vaultRoot;
    // Who asked: usually the helper's own account, but not when a standard user elevates with an administrator's
    // password, and it is the caller who must be able to write the vault afterwards.
    std::optional<std::string> callerSid;
    std::optional<std::string> modId;  // the mod to make the only one on; none: vanilla

    std::string toJson() const;
    static bool fromJson(std::string_view text, ApplyRequest& out, std::string& error);
};

struct ApplyResponse {
    bool succeeded = false;
    std::string failureMessage;
    int filesWritten = 0, filesRestored = 0, filesDeleted = 0;
    std::vector<std::string> warnings;

    static ApplyResponse of(const ApplyResult& r);
    ApplyResult toResult() const;
    std::string toJson() const;
    static bool fromJson(std::string_view text, ApplyResponse& out, std::string& error);
};

// "<request>.result".
std::filesystem::path responsePathFor(const std::filesystem::path& request);

// The helper's work: reads the request, makes the vault writable for the caller (`repairVault`, Windows' ACLs; may be
// null), applies, writes the response beside the request. The exit code: 0 succeeded, 1 not. The vault lock is the
// caller's: it holds it across the elevation, so the helper must not wait for it.
int executeApplyRequest(const std::filesystem::path& requestFile,
                        const std::function<void(const std::filesystem::path& vaultRoot, const std::string& callerSid)>& repairVault = nullptr);

// The response the helper left, or a failure that says it left none ("may be half-written").
ApplyResponse readApplyResponse(const std::filesystem::path& requestFile);

}  // namespace pfe::mods
